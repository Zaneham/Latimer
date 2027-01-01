/**
 * @file End-to-end WebAssembly bridge & Worker RPC tests (`web/tests/wasm-bridge.test.ts`)
 * executing the real `web/dist/latimer.wasm` binary in Node.js across PTX, SASS, AMDGCN,
 * Tensix, fatbin, all 8 host backends, `lt_ivm` FNV-1a verification against `./ltrun --host cpu`,
 * `lt_dbg` single-stepping, `lt_obs` trace events, round-trip assemblers, and `why`/`lt_abd`.
 * @module tests/wasm-bridge.test
 */

import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import * as fs from 'node:fs';
import * as path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import { ok } from '../dist/error.js';
import type { HostBackendId } from '../dist/types.js';
import {
  LT_ISA_ORDINAL,
  LT_OBS_CLASS,
  LatimerWasmBridge,
  formatSlotValue,
  loadLatimerWasm,
  parseTensixHexWords,
  validateWasmExports,
} from '../dist/wasm/bindings.js';
import type { LatimerWasmExports } from '../dist/wasm/bindings.js';
import {
  LatimerWorkerClient,
  createBrowserWorker,
} from '../dist/worker/client.js';
import type { WorkerLike } from '../dist/worker/client.js';
import {
  LatimerWorkerRuntime,
  attachWorkerScope,
  bootWorkerIfDedicated,
  hasElfMagic,
  hasFatbinMagic,
  isDedicatedWorkerGlobal,
} from '../dist/worker/latimer.worker.js';
import type { WorkerMessageScope } from '../dist/worker/latimer.worker.js';
import { WORKER_PROTOCOL_VERSION } from '../dist/worker/protocol.js';
import type { WorkerRequest, WorkerResponse } from '../dist/worker/protocol.js';
import { buildUncompressedFatbin } from './dom-harness.ts';

const TEST_DIR = path.dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = path.resolve(TEST_DIR, '..', '..');
const WASM_PATH = path.join(REPO_ROOT, 'web', 'dist', 'latimer.wasm');
const KERNELS_DIR = path.join(REPO_ROOT, 'tests', 'kernels');

const WASM_BYTES = new Uint8Array(fs.readFileSync(WASM_PATH));

const VALID_SASS_SRC =
  '@PT nop {delay=0x0 yld=0x0 wrb=0x7 rdb=0x7 wtm=0x0 reuse=0x0}\n' +
  '@PT exit kr=0x0 na=0x0 ps=PT pn=0x0 {delay=0x5 yld=0x1 wrb=0x7 rdb=0x7 wtm=0x0 reuse=0x0}\n';
const VALID_GCN_SRC = 's_nop simm=0x0\ns_endpgm simm=0x0\n';

test('Wasm loader, export validation, fetch error modes, and formatSlotValue cover all branches', async () => {
  assert.equal(WORKER_PROTOCOL_VERSION, 1);
  assert.equal(validateWasmExports({}).ok, false);
  const memOnly = { memory: new WebAssembly.Memory({ initial: 1 }) };
  assert.equal(validateWasmExports(memOnly).ok, false);

  // Fetch failure, HTTP 404, bad MIME, and valid fetch load
  const failFetch = (async () => {
    throw new Error('network down');
  }) as unknown as typeof fetch;
  assert.equal((await loadLatimerWasm('http://x/latimer.wasm', failFetch)).ok, false);

  const notFoundFetch = (async () =>
    new Response('missing', { status: 404 })) as unknown as typeof fetch;
  assert.equal((await loadLatimerWasm('http://x/latimer.wasm', notFoundFetch)).ok, false);

  const htmlMimeFetch = (async () =>
    new Response('<html>', {
      status: 200,
      headers: { 'content-type': 'text/html' },
    })) as unknown as typeof fetch;
  assert.equal((await loadLatimerWasm('http://x/latimer.wasm', htmlMimeFetch)).ok, false);

  const validFetch = (async () =>
    new Response(WASM_BYTES, {
      status: 200,
      headers: { 'content-type': 'application/wasm' },
    })) as unknown as typeof fetch;
  const loadedViaFetch = await loadLatimerWasm('http://x/latimer.wasm', validFetch);
  assert.equal(loadedViaFetch.ok, true);

  // Corrupt Wasm bytes
  const corrupt = await loadLatimerWasm(new Uint8Array([0, 1, 2, 3]));
  assert.equal(corrupt.ok, false);

  // Slot value formatters
  assert.equal(formatSlotValue(0x2a, 0, 'hex'), '0x0000002a');
  assert.equal(formatSlotValue(2, 1, 'hex'), '0x0000000100000002');
  assert.equal(formatSlotValue(42, 0, 'u32'), '42');
  assert.equal(formatSlotValue(0xffffffff, 0xffffffff, 'i32'), '-1');
  assert.equal(formatSlotValue(1, 0, 'u64'), '1');
  assert.ok(formatSlotValue(0x3fc00000, 0, 'f32').startsWith('1.5'));
  assert.ok(formatSlotValue(0, 0x3ff80000, 'f64').startsWith('1.5'));

  const ttxBytes = parseTensixHexWords('0x74000000 // SFPNOP\n; comment\n74000000');
  assert.equal(ttxBytes.byteLength, 8);
});

test('tri_vadd.{ptx,cubin,hsaco}, all 8 hosts, lt_ivm FNV-1a vs native ltrun, stepping, assemblers, fatbin, and why/abd', async () => {
  const loaded = await loadLatimerWasm(WASM_BYTES);
  assert.equal(loaded.ok, true);
  if (!loaded.ok) return;
  const bridge = loaded.value;

  const ver = bridge.getVersionInfo();
  assert.equal(ver.ok, true);
  if (ver.ok) {
    assert.equal(ver.value.hosts.length, 8);
  }
  assert.equal(bridge.getOptCatalogue().ok, true);
  const why = bridge.getWhyCatalogue();
  assert.equal(why.ok, true);
  if (ver.ok && why.ok) {
    assert.ok(ver.value.whyCount > 0);
    assert.equal(ver.value.whyCount, why.value.codes.length);
  }

  // Arena capacity overflow check
  const huge = new Uint8Array(9 * 1024 * 1024);
  const capErr = bridge.writeInputBytes(huge);
  assert.equal(capErr.ok, false);

  // Query native `./ltrun --host cpu tests/kernels/tri_vadd.ptx` digest for bit-exact verification
  const ltrunBin = path.join(REPO_ROOT, 'ltrun');
  const nativeOut = execFileSync(ltrunBin, ['--host', 'cpu', path.join(KERNELS_DIR, 'tri_vadd.ptx')], {
    encoding: 'utf8',
  });
  const digestMatch = /scratch\s+([0-9a-f]{16})/.exec(nativeOut);
  assert.notEqual(digestMatch, null);
  const nativeDigest = digestMatch?.[1] ?? '';

  const baseLaunch = {
    gx: 1,
    gy: 1,
    gz: 1,
    lx: 64,
    ly: 1,
    lz: 1,
    seedMode: 'ltrun' as const,
    obsMask: LT_OBS_CLASS.all,
    argOverrides: [],
  };

  // Inspect, lower, and execute tri_vadd.ptx, tri_vadd.cubin, and tri_vadd.hsaco
  for (const file of ['tri_vadd.ptx', 'tri_vadd.cubin', 'tri_vadd.hsaco']) {
    const raw = new Uint8Array(fs.readFileSync(path.join(KERNELS_DIR, file)));
    const insp = bridge.inspectContainer(raw);
    assert.equal(insp.ok, true);

    const ir = bridge.lowerToIr(raw, 0, 0, 0);
    assert.equal(ir.ok, true);
    if (!ir.ok) continue;
    assert.ok(ir.value.nins > 10);

    const exec = bridge.executeOrStep(baseLaunch, -1, -1, 0, ir.value.nval);
    assert.equal(exec.ok, true);
    if (exec.ok) {
      assert.equal(exec.value.digest, nativeDigest);
      assert.ok(exec.value.diffs.length > 0);
      assert.ok(exec.value.events.length > 0);
    }
  }

  // Emit 7 general hosts on tri_vadd.ptx, plus Tensix SFPU on a Tensix SFPU block -> ALL 8 HOSTS!
  const ptxBytes = new Uint8Array(fs.readFileSync(path.join(KERNELS_DIR, 'tri_vadd.ptx')));
  const ptxIr = bridge.lowerToIr(ptxBytes, 0, 0, 0);
  assert.equal(ptxIr.ok, true);

  const sevenHosts: readonly HostBackendId[] = ['x86-64', 'aarch64', 'rv64', 'z', 'spv', 'amd', 'nv'];
  for (const h of sevenHosts) {
    const emitted = bridge.emitHost(h, 0);
    assert.equal(emitted.ok, true, `Expected host ${h} to emit cleanly`);
    if (emitted.ok) {
      assert.ok(emitted.value.text.length > 20);
      assert.ok(emitted.value.binary.byteLength > 0);
    }
  }

  // Host 8 (sfpu): first verify structured refusal on pointer-heavy tri_vadd, then succeed on pure SFPU!
  const sfpuRefused = bridge.emitHost('sfpu', 0);
  assert.equal(sfpuRefused.ok, false);
  if (!sfpuRefused.ok && sfpuRefused.error.kind === 'TranslationRefusedError') {
    assert.ok(sfpuRefused.error.why.length > 0);
    assert.ok(sfpuRefused.error.abendDump.includes('ABEND'));
    assert.ok(sfpuRefused.error.abendDump.includes('END OF DUMP'));
  }

  const sfpNopBytes = parseTensixHexWords('0x8f000000'); // Wormhole SFPNOP
  assert.equal(bridge.inspectContainer(sfpNopBytes, LT_ISA_ORDINAL.ttx, 0).ok, true);
  const ttxIr = bridge.lowerToIr(sfpNopBytes, 0, LT_ISA_ORDINAL.ttx, 0);
  assert.equal(ttxIr.ok, true);
  const sfpuEmitted = bridge.emitHost('sfpu', 0);
  assert.equal(sfpuEmitted.ok, true);

  // Single-stepping tri_vadd.ptx with budgets 1, 2, 5, breakpoint, doctor/zero seeds, and lane snapshot
  const reIr = bridge.lowerToIr(ptxBytes, 0, 0, 0);
  assert.equal(reIr.ok, true);
  const nval = reIr.ok ? reIr.value.nval : 16;

  for (const bud of [1, 2, 5]) {
    const stp = bridge.executeOrStep(baseLaunch, bud, -1, 0, nval);
    assert.equal(stp.ok, true);
    if (stp.ok) {
      assert.equal(stp.value.hit, true);
      assert.equal(stp.value.ran, bud);
      assert.ok(stp.value.laneSlotsLo.length > 0);
      assert.ok(stp.value.events.length >= bud);
    }
  }

  const bpRun = bridge.executeOrStep(
    { ...baseLaunch, seedMode: 'doctor', argOverrides: [{ index: 0, lo: 0, hi: 0xffffffff }] },
    -1,
    3,
    1,
    nval,
  );
  assert.equal(bpRun.ok, true);
  assert.equal(
    bridge.executeOrStep({ ...baseLaunch, seedMode: 'zero' }, 2, -1, 0, nval).ok,
    true,
  );
  assert.equal(bridge.readLaneSnapshot(2, nval).ok, true);

  // Out-of-bounds wild pointer triggers clean memory fence ExecutionError + Booth abend dump
  const wildExec = bridge.executeOrStep(
    { ...baseLaunch, argOverrides: [{ index: 0, lo: 0xdead0000, hi: 0 }] },
    -1,
    -1,
    0,
    nval,
  );
  assert.equal(wildExec.ok, false);
  if (!wildExec.ok && wildExec.error.kind === 'ExecutionError') {
    assert.equal(wildExec.error.wildFence, true);
  }

  // SASS & AMDGCN disassembly, assembly, round-trip verification, and syntax error handling
  const cubinBytes = new Uint8Array(fs.readFileSync(path.join(KERNELS_DIR, 'tri_vadd.cubin')));
  const hsacoBytes = new Uint8Array(fs.readFileSync(path.join(KERNELS_DIR, 'tri_vadd.hsaco')));
  assert.equal(bridge.disassemble('sass', cubinBytes).ok, true);
  assert.equal(bridge.disassemble('gcn', hsacoBytes).ok, true);
  assert.equal(bridge.disassemble('sass', new Uint8Array(0)).ok, false);

  const sassAsm = bridge.assemble('sass', VALID_SASS_SRC);
  assert.equal(sassAsm.ok, true);
  if (sassAsm.ok) {
    assert.equal(bridge.disassemble('sass', sassAsm.value.bytes).ok, true);
    const rt = bridge.verifyRoundTrip('sass', sassAsm.value.bytes);
    assert.equal(rt.ok, true);
    if (rt.ok) assert.equal(rt.value.mismatches, 0);
  }

  const gcnAsm = bridge.assemble('gcn', VALID_GCN_SRC);
  assert.equal(gcnAsm.ok, true);
  if (gcnAsm.ok) {
    assert.equal(bridge.disassemble('gcn', gcnAsm.value.bytes).ok, true);
    const rt = bridge.verifyRoundTrip('gcn', gcnAsm.value.bytes);
    assert.equal(rt.ok, true);
  }

  assert.equal(bridge.assemble('sass', 'NOT_AN_INSTRUCTION R0').ok, false);
  assert.equal(bridge.verifyRoundTrip('sass', new Uint8Array(0)).ok, false);

  // Fatbin inspection & extraction
  const fatbin = buildUncompressedFatbin(cubinBytes, 2, 89);
  assert.equal(hasFatbinMagic(fatbin), true);
  assert.equal(hasElfMagic(cubinBytes), true);
  const fbList = bridge.inspectFatbin(fatbin);
  assert.equal(fbList.ok, true);
  if (fbList.ok) {
    assert.equal(fbList.value.length, 1);
  }
  const fbExtracted = bridge.extractFatbinMember(fatbin, 0);
  assert.equal(fbExtracted.ok, true);
  if (fbExtracted.ok) {
    assert.equal(fbExtracted.value.byteLength, cubinBytes.byteLength);
  }
  assert.equal(bridge.inspectFatbin(new Uint8Array([1, 2, 3])).ok, false);
  assert.equal(bridge.extractFatbinMember(fatbin, 99).ok, false);

  // LT_OPT valid & invalid strings
  assert.equal(bridge.setOptSpec('2').ok, true);
  assert.equal(bridge.setOptSpec('nosuchflag').ok, false);
  assert.equal(bridge.inspectContainer(new Uint8Array([1, 2, 3])).ok, false);
  assert.equal(bridge.lowerToIr(new Uint8Array([1, 2, 3])).ok, false);

  // Trap guard & panic message extraction on synthetic trapping mock export
  const panicMem = new WebAssembly.Memory({ initial: 1 });
  new TextEncoder().encode('assert(0) at test.c:9\0').forEach((b, i) => {
    new Uint8Array(panicMem.buffer)[16 + i] = b;
  });
  const mockExports = {
    memory: panicMem,
    ltw_panic_msg: () => 16,
    ltw_reset: () => {
      throw new WebAssembly.RuntimeError('unreachable');
    },
    ltw_ver: () => 0,
    ltw_opts: () => 0,
    ltw_whys: () => 0,
    ltw_why: () => 0,
    ltw_abd: () => {
      throw new WebAssembly.RuntimeError('abd trap');
    },
    ltw_icap: () => 1024,
    ltw_ibuf: () => 128,
    ltw_sasm: () => -1,
    ltw_obuf: () => 64,
    ltw_olen: () => 1, // invalid JSON `{`
  } as unknown as LatimerWasmExports;
  new Uint8Array(panicMem.buffer)[64] = 123;
  const trapBridge = new LatimerWasmBridge(mockExports);
  const trapped = trapBridge.reset();
  assert.equal(trapped.ok, false);
  if (!trapped.ok && trapped.error.kind === 'WasmTrapError') {
    assert.equal(trapped.error.panicMessage, 'assert(0) at test.c:9');
  }
  assert.equal(trapBridge.getVersionInfo().ok, false);
  assert.deepEqual(trapBridge.readWhyRecords(), []);
  assert.equal(trapBridge.readAbendDump(0), '');
  assert.equal(trapBridge.assemble('sass', 'BAD').ok, false);

  // Zero-param PTX kernel with modified scratch byte before HEAD covers bufferIndex === -1
  const zeroParamPtx = new TextEncoder().encode(
    '.version 8.0\n.target sm_89\n.address_size 64\n.visible .entry nop_k() {\n  ret;\n}\n',
  );
  assert.equal(bridge.lowerToIr(zeroParamPtx, 0, 0, 0).ok, true);
  const mockZeroBufMem = new WebAssembly.Memory({ initial: 1 });
  const u8 = new Uint8Array(mockZeroBufMem.buffer);
  u8[256] = 0xaa; // SCR differs from SEED at offset 0 (< HEAD 16)
  const outJson = new TextEncoder().encode(
    '{"rc":0,"digest":"0000000000000000","ran":1,"hit":0,"wild":0,"lane":0,"op":0,"nbuf":0,"gap":0,"obsTotal":0,"obsKept":0,"obsLost":0,"events":[]}',
  );
  u8.set(outJson, 512);
  const scratchMockBridge = new LatimerWasmBridge({
    memory: mockZeroBufMem,
    ltw_seed: () => {},
    ltw_clra: () => {},
    ltw_sarg: () => {},
    ltw_run: () => 0,
    ltw_obuf: () => 512,
    ltw_olen: () => outJson.byteLength,
    ltw_msk_lo: () => 1,
    ltw_msk_hi: () => 0,
    ltw_sbuf: () => 256,
    ltw_seed_ptr: () => 288,
    ltw_scap: () => 32,
    ltw_head: () => 16,
  } as unknown as LatimerWasmExports);
  const scratchRes = scratchMockBridge.executeOrStep(baseLaunch, -1, -1, 0, 0);
  assert.equal(scratchRes.ok, true);
  if (scratchRes.ok) {
    assert.equal(scratchRes.value.diffs[0]?.bufferIndex, -1);
  }
});

test('LatimerWorkerRuntime, attachWorkerScope, createBrowserWorker, and LatimerWorkerClient cover full RPC', async () => {
  assert.equal(isDedicatedWorkerGlobal(null), false);
  assert.equal(isDedicatedWorkerGlobal({ postMessage: () => {} }), true);
  assert.equal(isDedicatedWorkerGlobal({ postMessage: () => {}, document: {} }), false);

  // Uninitialized runtime returns WasmLoadError
  const uninitRt = new LatimerWorkerRuntime(WASM_BYTES);
  const preInitResp = await uninitRt.handle({ kind: 'reset', requestId: 1 });
  assert.equal(preInitResp.ok, false);

  // Create in-memory worker pair using attachWorkerScope
  const makeWorkerFactory = () => {
    return () => {
      const runtime = new LatimerWorkerRuntime(WASM_BYTES);
      let clientSide: WorkerLike | null = null;
      const scope: WorkerMessageScope = {
        onmessage: null,
        postMessage: (resp: WorkerResponse) => {
          clientSide?.onmessage?.({ data: resp } as MessageEvent<unknown>);
        },
      };
      attachWorkerScope(scope, runtime);
      const worker: WorkerLike = {
        onmessage: null,
        onerror: null,
        postMessage: (req: WorkerRequest) => {
          scope.onmessage?.({ data: req } as MessageEvent<unknown>);
        },
        terminate: () => {},
      };
      clientSide = worker;
      return ok(worker);
    };
  };

  // Test malformed message on scope directly
  const rawResponses: WorkerResponse[] = [];
  const rawScope: WorkerMessageScope = {
    onmessage: null,
    postMessage: (m) => rawResponses.push(m),
  };
  attachWorkerScope(rawScope, new LatimerWorkerRuntime(WASM_BYTES));
  rawScope.onmessage?.({ data: 'not-an-object' } as MessageEvent<unknown>);
  assert.equal(rawResponses[0]?.ok, false);

  const client = new LatimerWorkerClient('./worker.js', './latimer.wasm', makeWorkerFactory());
  const initRes = await client.init();
  assert.equal(initRes.ok, true);

  const ptxText = fs.readFileSync(path.join(KERNELS_DIR, 'tri_vadd.ptx'), 'utf8');
  const ptxBytes = new TextEncoder().encode(ptxText);
  assert.equal((await client.inspectContainer(ptxBytes, 'ptx')).ok, true);
  assert.equal((await client.inspectContainer(new Uint8Array([0x30, 0x78, 0x37, 0x34, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30]), 'ttx-hex')).ok, true);

  const cubinBytes = new Uint8Array(fs.readFileSync(path.join(KERNELS_DIR, 'tri_vadd.cubin')));
  const fatbinBytes = buildUncompressedFatbin(cubinBytes);
  const fbInsp = await client.inspectContainer(fatbinBytes, 'auto');
  assert.equal(fbInsp.ok, true);
  assert.equal((await client.extractFatbin(fatbinBytes, 0)).ok, true);

  assert.equal((await client.assemble('sass', VALID_SASS_SRC, 0)).ok, true);
  assert.equal((await client.assemble('sass', 'INVALID_OP', 0)).ok, false);

  // Translate PTX, binary cubin, SASS assembly, AMDGCN assembly, and Tensix hex with O2 + compareHost
  const trPtx = await client.translate({
    bytes: ptxBytes,
    sourceText: ptxText,
    isBinary: false,
    mode: 'ptx',
    kernelIndex: 0,
    optSpec: '2',
    host: 'x86-64',
    hostSubtarget: 0,
    compareHost: 'spv',
  });
  assert.equal(trPtx.ok, true);

  assert.equal(
    (
      await client.translate({
        bytes: cubinBytes,
        sourceText: '',
        isBinary: true,
        mode: 'auto',
        kernelIndex: 0,
        optSpec: '0',
        host: 'aarch64',
        hostSubtarget: 0,
        compareHost: null,
      })
    ).ok,
    true,
  );

  assert.equal(
    (
      await client.translate({
        bytes: new Uint8Array(0),
        sourceText: VALID_SASS_SRC,
        isBinary: false,
        mode: 'sass-asm',
        kernelIndex: 0,
        optSpec: '0',
        host: 'x86-64',
        hostSubtarget: 0,
        compareHost: null,
      })
    ).ok,
    true,
  );

  assert.equal(
    (
      await client.translate({
        bytes: new Uint8Array(0),
        sourceText: '0x8f000000',
        isBinary: false,
        mode: 'ttx-hex',
        kernelIndex: 0,
        optSpec: '0',
        host: 'sfpu',
        hostSubtarget: 0,
        compareHost: null,
      })
    ).ok,
    true,
  );

  // Execute, inspectLane, reset, abortAndRestart
  await client.translate({
    bytes: ptxBytes,
    sourceText: ptxText,
    isBinary: false,
    mode: 'ptx',
    kernelIndex: 0,
    optSpec: '0',
    host: 'x86-64',
    hostSubtarget: 0,
    compareHost: null,
  });
  const exRes = await client.execute(
    {
      gx: 1,
      gy: 1,
      gz: 1,
      lx: 64,
      ly: 1,
      lz: 1,
      seedMode: 'ltrun',
      obsMask: 0,
      argOverrides: [],
    },
    -1,
    -1,
    0,
    34,
  );
  assert.equal(exRes.ok, true);
  assert.equal((await client.inspectLane(0, 8)).ok, true);
  assert.equal((await client.reset()).ok, true);
  assert.equal((await client.abortAndRestart()).ok, true);
  client.terminate();

  assert.equal(bootWorkerIfDedicated({ onmessage: null, postMessage: () => {} }), true);
  assert.equal(bootWorkerIfDedicated({ document: {} }), false);

  // Worker runtime init failure when fetch fails
  const failRuntime = new LatimerWorkerRuntime(null, (async () =>
    new Response('err', { status: 500 })) as unknown as typeof fetch);
  assert.equal((await failRuntime.handle({ kind: 'init', requestId: 1, wasmUrl: './bad.wasm' })).ok, false);

  // Oversized input triggers ArenaCapacityError
  const overCap = new Uint8Array(9 * 1024 * 1024);
  const loadedCheck = await loadLatimerWasm(WASM_BYTES);
  if (loadedCheck.ok) {
    assert.equal(loadedCheck.value.writeInputBytes(overCap).ok, false);
  }

  // Exercise createBrowserWorker (no global Worker, valid global Worker, throwing global Worker)
  // plus worker cancellation, onerror, and trap auto-restart
  assert.equal(createBrowserWorker('./w.js').ok, false);
  const gRec = globalThis as Record<string, unknown>;
  gRec['Worker'] = class {
    public constructor() {}
    public postMessage(): void {}
    public terminate(): void {}
  };
  assert.equal(createBrowserWorker('./w.js').ok, true);
  gRec['Worker'] = class {
    public constructor() {
      throw new Error('CSP blocked');
    }
  };
  assert.equal(createBrowserWorker('./w.js').ok, false);
  delete gRec['Worker'];

  // Pending cancellation, ignored non-object worker message, onerror, and WasmTrapError restart
  let hookWorker: WorkerLike | null = null;
  let trapNext = true;
  const customClient = new LatimerWorkerClient('./w.js', './l.wasm', () => {
    const w: WorkerLike = {
      onmessage: null,
      onerror: null,
      postMessage: (req) => {
        if (req.kind === 'reset' && trapNext) {
          trapNext = false;
          w.onmessage?.({
            data: {
              kind: 'error',
              requestId: req.requestId,
              ok: false,
              error: { kind: 'WasmTrapError', panicMessage: 'trap', detail: 'trap' },
            },
          } as MessageEvent<unknown>);
          return;
        }
        if (req.kind === 'init') {
          w.onmessage?.({ data: 'ignore-non-object' } as MessageEvent<unknown>);
          w.onmessage?.({
            data: {
              kind: 'init',
              requestId: req.requestId,
              ok: true,
              value: initRes.ok ? initRes.value : null,
            },
          } as MessageEvent<unknown>);
        }
      },
      terminate: () => {},
    };
    hookWorker = w;
    return ok(w);
  });
  await customClient.init();
  const trapRes = await customClient.reset();
  assert.equal(trapRes.ok, false);

  const pendingErrPromise = customClient.inspectLane(0, 1);
  const activeW = hookWorker as WorkerLike | null;
  activeW?.onerror?.({});
  assert.equal((await pendingErrPromise).ok, false);

  // Mismatched response kind branch + failing factory send branch
  let mismatchW: WorkerLike | null = null;
  const mismatchClient = new LatimerWorkerClient('./w.js', './l.wasm', () => {
    const w: WorkerLike = {
      onmessage: null,
      onerror: null,
      postMessage: (req) => {
        w.onmessage?.({
          data: { kind: 'reset', requestId: req.requestId, ok: true, value: null },
        } as MessageEvent<unknown>);
      },
      terminate: () => {},
    };
    mismatchW = w;
    return ok(w);
  });
  assert.equal((await mismatchClient.inspectLane(0, 1)).ok, false);
  assert.notEqual(mismatchW, null);

  const blockedClient = new LatimerWorkerClient('./w.js', './l.wasm', () => ({
    ok: false,
    error: { kind: 'WorkerProtocolError', requestId: 0, reason: 'unsupported', detail: 'blocked' },
  }));
  assert.equal((await blockedClient.reset()).ok, false);

  const pendingCancelPromise = customClient.inspectLane(0, 1);
  customClient.terminate();
  assert.equal((await pendingCancelPromise).ok, false);
});
