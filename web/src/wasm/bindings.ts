/**
 * @file Strongly typed WebAssembly linear-memory bindings for `latimer.wasm`.
 * @module wasm/bindings
 */

import {
  andThenResult,
  err,
  errorDetailFromUnknown,
  mapResult,
  ok,
  parseJsonSafe,
} from '../error.js';
import type { Result } from '../error.js';
import { HOST_ORDINAL } from '../types.js';
import type {
  ContainerInspection,
  ExecutionReport,
  FatbinMember,
  HostBackendId,
  HostEmitOutput,
  HostMetrics,
  IrBlockView,
  LatimerVersionInfo,
  LaunchConfig,
  OptCatalogue,
  RoundTripReport,
  ScratchDiffRow,
  SlotFormat,
  WhyCatalogue,
  WhyRecord,
  WhySnapshot,
} from '../types.js';

/** Guest ISA enum ordinals matching `lt_isa_t` in `include/lt.h`. */
export const LT_ISA_ORDINAL = {
  unk: 0,
  gcn: 1,
  sass: 2,
  ptx: 3,
  ttx: 4,
} as const;

/** Observation class bitmasks matching `tables/obs_ids.h`. */
export const LT_OBS_CLASS = {
  mod: 1,
  mem: 2,
  run: 4,
  lane: 8,
  why: 16,
  all: 127,
} as const;

/** Raw C ABI exports expected on a valid `latimer.wasm` instance. */
export interface LatimerWasmExports {
  /** Linear memory exported by `latimer.wasm`. */
  readonly memory: WebAssembly.Memory;
  /** Base address of static input buffer `IBUF`. */
  ltw_ibuf(): number;
  /** Byte capacity of static input buffer `IBUF`. */
  ltw_icap(): number;
  /** Base address of UTF-8 output buffer `OBUF`. */
  ltw_obuf(): number;
  /** Byte capacity of UTF-8 output buffer `OBUF`. */
  ltw_ocap(): number;
  /** Active UTF-8 byte length written in `OBUF`. */
  ltw_olen(): number;
  /** Base address of binary artefact buffer `BBUF`. */
  ltw_bbuf(): number;
  /** Byte capacity of binary artefact buffer `BBUF`. */
  ltw_bcap(): number;
  /** Active binary byte length written in `BBUF`. */
  ltw_blen(): number;
  /** Base address of 1 MiB scratch execution buffer `SCR`. */
  ltw_sbuf(): number;
  /** Base address of 1 MiB reference seed buffer `SEED`. */
  ltw_seed_ptr(): number;
  /** Byte capacity of `SCR` and `SEED`. */
  ltw_scap(): number;
  /** Byte offset in `SCR` where kernel parameter buffers start. */
  ltw_head(): number;
  /** Number of parameter buffers allocated in the last launch. */
  ltw_nbuf(): number;
  /** Byte stride between parameter buffers in the last launch. */
  ltw_gap(): number;
  /** Reset all static arenas, translation store, debugger, and `why` state. */
  ltw_reset(): void;
  /**
   * Apply `LT_OPT` string stored in `IBUF[0..len)`.
   *
   * @param len Byte length in `IBUF`.
   */
  ltw_cset(len: number): number;
  /**
   * Set runtime knob `id` from `IBUF[0..len)`.
   *
   * @param id Knob ordinal.
   * @param len Byte length in `IBUF`.
   */
  ltw_cput(id: number, len: number): number;
  /** Return active `LT_OPT` bitmask. */
  ltw_copt(): number;
  /** Write version and catalogue counts JSON into `OBUF`. */
  ltw_ver(): number;
  /** Write `LT_OPT` flags and knobs JSON into `OBUF`. */
  ltw_opts(): number;
  /** Write 318 `why` codes and provenance JSON into `OBUF`. */
  ltw_whys(): number;
  /**
   * Inspect fatbin archive in `IBUF[0..len)`.
   *
   * @param len Input byte length.
   */
  ltw_fatn(len: number): number;
  /**
   * Unpack fatbin member `idx` from `IBUF[0..len)` into `BBUF`.
   *
   * @param len Input byte length.
   * @param idx Fatbin member index.
   */
  ltw_fatx(len: number, idx: number): number;
  /**
   * Inspect container or PTX module in `IBUF[0..len)`.
   *
   * @param len Input byte length.
   * @param ghint Optional `lt_isa_t` hint.
   * @param ahint Optional architecture hint.
   */
  ltw_insp(len: number, ghint: number, ahint: number): number;
  /**
   * Assemble SASS text in `IBUF[0..len)` for target `sm`.
   *
   * @param len Input byte length.
   * @param sm SASS target ordinal.
   */
  ltw_sasm(len: number, sm: number): number;
  /**
   * Disassemble cubin or raw SASS words in `IBUF[0..len)`.
   *
   * @param len Input byte length.
   * @param sm SASS target ordinal.
   */
  ltw_sdis(len: number, sm: number): number;
  /**
   * Assemble AMDGCN text in `IBUF[0..len)` for target `gt`.
   *
   * @param len Input byte length.
   * @param gt AMDGCN target ordinal.
   */
  ltw_gasm(len: number, gt: number): number;
  /**
   * Disassemble hsaco or raw AMDGCN words in `IBUF[0..len)`.
   *
   * @param len Input byte length.
   * @param gt AMDGCN target ordinal.
   */
  ltw_gdis(len: number, gt: number): number;
  /**
   * Run `decode -> print -> re-assemble -> bit-diff` on `IBUF[0..len)`.
   *
   * @param isa Guest ISA ordinal.
   * @param len Input byte length.
   * @param tgt Target ordinal.
   */
  ltw_rtrip(isa: number, len: number, tgt: number): number;
  /**
   * Lower guest kernel in `IBUF[0..len)` into Lingua IR.
   *
   * @param len Input byte length.
   * @param kidx Kernel index.
   * @param ghint Optional `lt_isa_t` hint.
   * @param ahint Optional target ordinal hint.
   */
  ltw_xlat(len: number, kidx: number, ghint: number, ahint: number): number;
  /** Serialize lowered Lingua IR block JSON into `OBUF`. */
  ltw_ir(): number;
  /**
   * Emit host backend `host` (with `sub` target) from the lowered block.
   *
   * @param host Host ordinal (`0..7`).
   * @param sub Subtarget ordinal.
   */
  ltw_emit(host: number, sub: number): number;
  /** Serialize metrics JSON for the last emitted host into `OBUF`. */
  ltw_hmeta(): number;
  /** Serialize active `lt_why` refusal records JSON into `OBUF`. */
  ltw_why(): number;
  /**
   * Format Booth-compatible abend dump into `OBUF`.
   *
   * @param host Host ordinal.
   */
  ltw_abd(host: number): number;
  /**
   * Seed `SEED` and `SCR` buffers according to `mode`.
   *
   * @param mode Seed mode (`0` ltrun, `1` doctor, `2` zero).
   */
  ltw_seed(mode: number): void;
  /** Clear all explicit kernel argument overrides. */
  ltw_clra(): void;
  /**
   * Set explicit override for kernel argument `idx`.
   *
   * @param idx Argument index.
   * @param lo Low 32-bit word.
   * @param hi High 32-bit word (`0xFFFFFFFF` for buffer-relative).
   */
  ltw_sarg(idx: number, lo: number, hi: number): void;
  /**
   * Execute whole kernel via `lt_ivm`.
   *
   * @param blocks Grid X dimension.
   * @param lx Work-group X dimension.
   * @param ly Work-group Y dimension.
   * @param lz Work-group Z dimension.
   * @param obsCls Observation class bitmask.
   */
  ltw_run(blocks: number, lx: number, ly: number, lz: number, obsCls: number): number;
  /**
   * Step kernel up to `budget` ops or `brkOp` breakpoint via `lt_ivm`.
   *
   * @param blocks Grid X dimension.
   * @param lx Work-group X dimension.
   * @param ly Work-group Y dimension.
   * @param lz Work-group Z dimension.
   * @param budget Step budget.
   * @param brkOp Breakpoint IR op index.
   * @param obsCls Observation class bitmask.
   */
  ltw_step(
    blocks: number,
    lx: number,
    ly: number,
    lz: number,
    budget: number,
    brkOp: number,
    obsCls: number,
  ): number;
  /**
   * Read low 32 bits of SSA slot `v` for `lane`.
   *
   * @param lane Linear lane index.
   * @param v SSA value slot index.
   */
  ltw_slot_lo(lane: number, v: number): number;
  /**
   * Read high 32 bits of SSA slot `v` for `lane`.
   *
   * @param lane Linear lane index.
   * @param v SSA value slot index.
   */
  ltw_slot_hi(lane: number, v: number): number;
  /**
   * Read low 32 bits of active wave mask starting at `base`.
   *
   * @param base Base lane index.
   */
  ltw_msk_lo(base: number): number;
  /**
   * Read high 32 bits of active wave mask starting at `base`.
   *
   * @param base Base lane index.
   */
  ltw_msk_hi(base: number): number;
  /** Read low 32 bits of FNV-1a scratch digest. */
  ltw_fnv_lo(): number;
  /** Read high 32 bits of FNV-1a scratch digest. */
  ltw_fnv_hi(): number;
  /** Serialize `lt_obs` event ring JSON into `OBUF`. */
  ltw_obs(): number;
  /** Return pointer to NUL-terminated assertion panic string in linear memory. */
  ltw_panic_msg(): number;
}

/** Required `ltw_*` C ABI function export names validated at load time. */
const REQUIRED_FN_EXPORTS: readonly string[] = [
  'ltw_ibuf',
  'ltw_icap',
  'ltw_obuf',
  'ltw_olen',
  'ltw_bbuf',
  'ltw_blen',
  'ltw_sbuf',
  'ltw_seed_ptr',
  'ltw_scap',
  'ltw_head',
  'ltw_reset',
  'ltw_cset',
  'ltw_ver',
  'ltw_opts',
  'ltw_whys',
  'ltw_fatn',
  'ltw_fatx',
  'ltw_insp',
  'ltw_sasm',
  'ltw_sdis',
  'ltw_gasm',
  'ltw_gdis',
  'ltw_rtrip',
  'ltw_xlat',
  'ltw_ir',
  'ltw_emit',
  'ltw_hmeta',
  'ltw_why',
  'ltw_abd',
  'ltw_seed',
  'ltw_clra',
  'ltw_sarg',
  'ltw_run',
  'ltw_step',
  'ltw_slot_lo',
  'ltw_slot_hi',
  'ltw_msk_lo',
  'ltw_msk_hi',
  'ltw_panic_msg',
];

/**
 * Verify that `rawExports` exposes `memory` and every required `ltw_*` function.
 *
 * @param rawExports Raw `WebAssembly.Exports` record from instantiation.
 * @returns Validated `LatimerWasmExports` or `WasmLoadError`.
 */
export function validateWasmExports(rawExports: WebAssembly.Exports): Result<LatimerWasmExports> {
  const mem = rawExports['memory'];
  if (!(mem instanceof WebAssembly.Memory)) {
    return err({
      kind: 'WasmLoadError',
      stage: 'exports',
      detail: 'missing WebAssembly.Memory export "memory"',
    });
  }
  for (const name of REQUIRED_FN_EXPORTS) {
    if (typeof rawExports[name] !== 'function') {
      return err({
        kind: 'WasmLoadError',
        stage: 'exports',
        detail: `missing function export "${name}"`,
      });
    }
  }
  return ok(rawExports as unknown as LatimerWasmExports);
}

/**
 * Instantiate `latimer.wasm` from raw bytes or a fetch URL.
 *
 * @param source Raw Wasm binary `Uint8Array` or URL string to fetch.
 * @param fetchImpl Optional `fetch` function override for deterministic testing.
 * @returns Initialized `LatimerWasmBridge` or `WasmLoadError`.
 */
export async function loadLatimerWasm(
  source: Uint8Array | string,
  fetchImpl: typeof fetch = fetch,
): Promise<Result<LatimerWasmBridge>> {
  let bytes: Uint8Array;
  if (typeof source === 'string') {
    let response: Response;
    try {
      response = await fetchImpl(source);
    } catch (cause: unknown) {
      return err({
        kind: 'WasmLoadError',
        stage: 'fetch',
        detail: errorDetailFromUnknown(cause),
      });
    }
    if (!response.ok) {
      return err({
        kind: 'WasmLoadError',
        stage: 'fetch',
        detail: `HTTP ${response.status} loading ${source}`,
      });
    }
    const ct = response.headers.get('content-type');
    if (ct !== null && ct !== '' && !ct.includes('wasm') && !ct.includes('octet-stream')) {
      return err({
        kind: 'WasmLoadError',
        stage: 'mime',
        detail: `unexpected Content-Type "${ct}"`,
      });
    }
    const ab = await response.arrayBuffer();
    bytes = new Uint8Array(ab);
  } else {
    bytes = source;
  }

  let instance: WebAssembly.Instance;
  try {
    const copy = new Uint8Array(bytes.byteLength);
    copy.set(bytes);
    const mod = await WebAssembly.compile(copy);
    instance = await WebAssembly.instantiate(mod, {});
  } catch (cause: unknown) {
    return err({
      kind: 'WasmLoadError',
      stage: 'instantiate',
      detail: errorDetailFromUnknown(cause),
    });
  }

  return andThenResult(validateWasmExports(instance.exports), (exports) => {
    const bridge = new LatimerWasmBridge(exports);
    return mapResult(bridge.reset(), () => bridge);
  });
}

/**
 * Format a 64-bit `(lo, hi)` unsigned 32-bit word pair according to `format`.
 *
 * @param lo Unsigned low 32-bit word.
 * @param hi Unsigned high 32-bit word.
 * @param format Requested `SlotFormat` representation.
 * @returns Human-readable formatted value string.
 */
export function formatSlotValue(lo: number, hi: number, format: SlotFormat): string {
  const ulo = lo >>> 0;
  const uhi = hi >>> 0;
  const buf = new ArrayBuffer(8);
  const dv = new DataView(buf);
  dv.setUint32(0, ulo, true);
  dv.setUint32(4, uhi, true);

  switch (format) {
    case 'hex':
      return uhi === 0
        ? `0x${ulo.toString(16).padStart(8, '0')}`
        : `0x${uhi.toString(16).padStart(8, '0')}${ulo.toString(16).padStart(8, '0')}`;
    case 'u32':
      return String(ulo);
    case 'i32':
      return String(dv.getInt32(0, true));
    case 'u64':
      return String(dv.getBigUint64(0, true));
    case 'f32':
      return dv.getFloat32(0, true).toPrecision(6);
    case 'f64':
      return dv.getFloat64(0, true).toPrecision(10);
  }
}

/**
 * Parse hex words (e.g. `0x74000000 0x7c000000`) into little-endian 32-bit Tensix bytes.
 *
 * @param text Raw Tensix hex word source text.
 * @returns Packed little-endian `Uint8Array` of 32-bit words.
 */
export function parseTensixHexWords(text: string): Uint8Array {
  const cleaned = text.replace(/\/\/[^\n]*/g, ' ').replace(/;[^\n]*/g, ' ');
  const tokens = cleaned.trim().split(/[\s,]+/).filter((t) => t.length > 0);
  const words: number[] = [];
  for (const tok of tokens) {
    const normalized = tok.startsWith('0x') || tok.startsWith('0X') ? tok.slice(2) : tok;
    const val = Number.parseInt(normalized, 16);
    if (Number.isFinite(val)) {
      words.push(val >>> 0);
    }
  }
  const out = new Uint8Array(words.length * 4);
  const dv = new DataView(out.buffer);
  for (let i = 0; i < words.length; i++) {
    dv.setUint32(i * 4, words[i] as number, true);
  }
  return out;
}

/** High-level strongly typed wrapper around a `LatimerWasmExports` instance. */
export class LatimerWasmBridge {
  /** Validated raw C ABI exports from `latimer.wasm`. */
  private readonly ex: LatimerWasmExports;
  /** Reusable UTF-8 encoder for staging text inputs into `IBUF`. */
  private readonly encoder: TextEncoder;
  /** Reusable UTF-8 decoder for reading `OBUF` and `PANIC_BUF`. */
  private readonly decoder: TextDecoder;

  /**
   * Construct a bridge over validated `LatimerWasmExports`.
   *
   * @param exports Validated WebAssembly exports table.
   */
  public constructor(exports: LatimerWasmExports) {
    this.ex = exports;
    this.encoder = new TextEncoder();
    this.decoder = new TextDecoder('utf-8', { fatal: false });
  }

  /**
   * Execute a Wasm export call safely, converting any `WebAssembly.RuntimeError`
   * trap into a structured `WasmTrapError` carrying `ltw_panic_msg()`.
   *
   * @param fn Callback invoking one or more raw Wasm exports.
   * @returns `Result` wrapping the return value or `WasmTrapError`.
   */
  public guardTrap<T>(fn: () => T): Result<T> {
    try {
      return ok(fn());
    } catch (cause: unknown) {
      const panic = this.readPanicMessage();
      return err({
        kind: 'WasmTrapError',
        panicMessage: panic,
        detail: errorDetailFromUnknown(cause),
      });
    }
  }

  /**
   * Read the NUL-terminated panic string written by `__lt_wasm_assert_fail`.
   *
   * @returns Captured assertion string or empty string when clean.
   */
  public readPanicMessage(): string {
    const ptr = this.ex.ltw_panic_msg() >>> 0;
    const mem = new Uint8Array(this.ex.memory.buffer, ptr, 512);
    let end = 0;
    while (end < mem.length && mem[end] !== 0) {
      end++;
    }
    return this.decoder.decode(mem.subarray(0, end));
  }

  /**
   * Copy `bytes` into `IBUF` after verifying capacity against `ltw_icap()`.
   *
   * @param bytes Input payload bytes to stage.
   * @returns Written byte length or `ArenaCapacityError`.
   */
  public writeInputBytes(bytes: Uint8Array): Result<number> {
    const cap = this.ex.ltw_icap() >>> 0;
    if (bytes.byteLength > cap) {
      return err({
        kind: 'ArenaCapacityError',
        byteLength: bytes.byteLength,
        maxCapacity: cap,
      });
    }
    const ptr = this.ex.ltw_ibuf() >>> 0;
    new Uint8Array(this.ex.memory.buffer, ptr, bytes.byteLength).set(bytes);
    return ok(bytes.byteLength);
  }

  /**
   * Encode UTF-8 `text` into `IBUF`.
   *
   * @param text UTF-8 string to write into `IBUF`.
   * @returns Written UTF-8 byte length or `ArenaCapacityError`.
   */
  public writeInputText(text: string): Result<number> {
    return this.writeInputBytes(this.encoder.encode(text));
  }

  /**
   * Decode the current UTF-8 text slice `OBUF[0 .. ltw_olen())`.
   *
   * @returns Decoded UTF-8 string from `OBUF`.
   */
  public readOutputText(): string {
    const ptr = this.ex.ltw_obuf() >>> 0;
    const len = this.ex.ltw_olen() >>> 0;
    return this.decoder.decode(new Uint8Array(this.ex.memory.buffer, ptr, len));
  }

  /**
   * Copy the current binary output slice `BBUF[0 .. ltw_blen())` into a detached `Uint8Array`.
   *
   * @returns Detached `Uint8Array` copy of `BBUF`.
   */
  public readBinaryOutput(): Uint8Array {
    const ptr = this.ex.ltw_bbuf() >>> 0;
    const len = this.ex.ltw_blen() >>> 0;
    return new Uint8Array(this.ex.memory.buffer.slice(ptr, ptr + len));
  }

  /**
   * Reset all Wasm static arenas, translation store, `why` records, and `LT_OPT`.
   *
   * @returns `ok(undefined)` or `WasmTrapError`.
   */
  public reset(): Result<void> {
    return this.guardTrap(() => {
      this.ex.ltw_reset();
    });
  }

  /**
   * Invoke `fn()` inside `guardTrap` and parse the UTF-8 `OBUF` JSON result as `T`.
   *
   * @param fn Callback invoking a Wasm metadata/JSON writer.
   * @returns Parsed `T` or `WasmTrapError` / `WorkerProtocolError`.
   */
  private callJson<T>(fn: () => void): Result<T> {
    return andThenResult(
      this.guardTrap(() => {
        fn();
        return this.readOutputText();
      }),
      (raw) => mapResult(parseJsonSafe(raw), (val) => val as T),
    );
  }

  /**
   * Query Latimer build version, supported guests/hosts, and table counts.
   *
   * @returns Parsed `LatimerVersionInfo` or error.
   */
  public getVersionInfo(): Result<LatimerVersionInfo> {
    return this.callJson<LatimerVersionInfo>(() => {
      this.ex.ltw_ver();
    });
  }

  /**
   * Query all `spec/cfg/flags.spec` optimisation levels, switches, and knobs.
   *
   * @returns Parsed `OptCatalogue` or error.
   */
  public getOptCatalogue(): Result<OptCatalogue> {
    return this.callJson<OptCatalogue>(() => {
      this.ex.ltw_opts();
    });
  }

  /**
   * Query all 318 `spec/why/codes.spec` refusal definitions and `lt_prov` citations.
   *
   * @returns Parsed `WhyCatalogue` or error.
   */
  public getWhyCatalogue(): Result<WhyCatalogue> {
    return this.callJson<WhyCatalogue>(() => {
      this.ex.ltw_whys();
    });
  }

  /**
   * Read the active `lt_why` refusal records from the most recent operation.
   *
   * @returns Active `WhyRecord[]` list.
   */
  public readWhyRecords(): readonly WhyRecord[] {
    const res = this.callJson<WhySnapshot>(() => {
      this.ex.ltw_why();
    });
    return res.ok ? res.value.records : [];
  }

  /**
   * Format a Booth-compatible abend dump (`lt_abd`) for the current state.
   *
   * @param hostOrdinal Numeric host backend ordinal (`0..7` or `255` for VM).
   * @returns Formatted abend dump string.
   */
  public readAbendDump(hostOrdinal: number): string {
    const call = this.guardTrap(() => {
      this.ex.ltw_abd(hostOrdinal >>> 0);
      return this.readOutputText();
    });
    return call.ok ? call.value : '';
  }

  /**
   * Apply an `LT_OPT` optimisation specification string in memory (`lt_cfset`).
   *
   * @param optSpec Optimisation string (e.g. `"0"`, `"2"`, `"1,+dce"`).
   * @returns Active `LT_OPT` bitmask or refusal error.
   */
  public setOptSpec(optSpec: string): Result<number> {
    return andThenResult(this.writeInputText(optSpec), (len) =>
      andThenResult(
        this.guardTrap(() => this.ex.ltw_cset(len)),
        (rc) =>
          rc !== 0
            ? err({
                kind: 'TranslationRefusedError',
                stage: 'lower',
                rc,
                why: this.readWhyRecords(),
                abendDump: this.readAbendDump(255),
              })
            : ok(this.ex.ltw_copt() >>> 0),
      ),
    );
  }

  /**
   * Inspect an NVIDIA fatbin container (or fatbin-bearing binary) and list its members.
   *
   * @param bytes Raw fatbin or `.dll`/`.so` bytes.
   * @returns Array of `FatbinMember` entries or error.
   */
  public inspectFatbin(bytes: Uint8Array): Result<readonly FatbinMember[]> {
    return andThenResult(this.writeInputBytes(bytes), (len) =>
      andThenResult(
        this.guardTrap(() => this.ex.ltw_fatn(len)),
        (rc) =>
          rc < 0
            ? err({
                kind: 'ContainerDecodeError',
                rc,
                why: this.readWhyRecords(),
                detail: 'no valid NVIDIA fatbin header found',
              })
            : mapResult(parseJsonSafe(this.readOutputText()), (v) => v as readonly FatbinMember[]),
      ),
    );
  }

  /**
   * Decompress and extract member `memberIndex` from a fatbin payload.
   *
   * @param bytes Raw fatbin bytes.
   * @param memberIndex Zero-based member index from `inspectFatbin`.
   * @returns Unpacked `.cubin` or `.ptx` bytes, or `ContainerDecodeError`.
   */
  public extractFatbinMember(bytes: Uint8Array, memberIndex: number): Result<Uint8Array> {
    return andThenResult(this.writeInputBytes(bytes), (len) =>
      andThenResult(
        this.guardTrap(() => this.ex.ltw_fatx(len, memberIndex >>> 0)),
        (rc) =>
          rc !== 0
            ? err({
                kind: 'ContainerDecodeError',
                rc,
                why: this.readWhyRecords(),
                detail: `failed to unpack fatbin member #${memberIndex}`,
              })
            : ok(this.readBinaryOutput()),
      ),
    );
  }

  /**
   * Inspect an ELF64 `.cubin`/`.hsaco`, PTX source, or raw Tensix instruction stream.
   *
   * @param bytes Input container or UTF-8 source bytes.
   * @param guestHint Optional `LT_ISA_*` hint (`4` for raw Tensix words, `0` for auto).
   * @param archHint Optional sub-architecture ordinal hint.
   * @returns Structured `ContainerInspection` or `ContainerDecodeError`.
   */
  public inspectContainer(
    bytes: Uint8Array,
    guestHint: number = 0,
    archHint: number = 0,
  ): Result<ContainerInspection> {
    return andThenResult(this.writeInputBytes(bytes), (len) =>
      andThenResult(
        this.guardTrap(() => this.ex.ltw_insp(len, guestHint >>> 0, archHint >>> 0)),
        (rc) =>
          rc !== 0
            ? err({
                kind: 'ContainerDecodeError',
                rc,
                why: this.readWhyRecords(),
                detail: 'container header or PTX module parse failed',
              })
            : mapResult(parseJsonSafe(this.readOutputText()), (v) => v as ContainerInspection),
      ),
    );
  }

  /**
   * Assemble SASS (`isa === 'sass'`) or AMDGCN (`isa === 'gcn'`) source lines into machine bytes.
   *
   * @param isa Assembler target ISA (`'sass'` or `'gcn'`).
   * @param source Newline-separated assembly text.
   * @param target SM or GFX target ordinal (`0` selects default target).
   * @returns Assembled machine bytes + formatted listing, or `AssemblerSyntaxError`.
   */
  public assemble(
    isa: 'sass' | 'gcn',
    source: string,
    target: number = 0,
  ): Result<{ readonly bytes: Uint8Array; readonly listing: string }> {
    return andThenResult(this.writeInputText(source), (len) =>
      andThenResult(
        this.guardTrap(() =>
          isa === 'sass' ? this.ex.ltw_sasm(len, target >>> 0) : this.ex.ltw_gasm(len, target >>> 0),
        ),
        (rc) => {
          if (rc !== 0) {
            const parsed = parseJsonSafe(this.readOutputText());
            const info =
              parsed.ok && typeof parsed.value === 'object' && parsed.value !== null
                ? (parsed.value as { readonly line?: number; readonly source?: string })
                : {};
            return err({
              kind: 'AssemblerSyntaxError',
              isa,
              line: info.line ?? 1,
              source: info.source ?? '',
              why: this.readWhyRecords(),
            });
          }
          return ok({
            bytes: this.readBinaryOutput(),
            listing: this.readOutputText(),
          });
        },
      ),
    );
  }

  /**
   * Disassemble a `.cubin`/`.hsaco` container or raw machine-code bytes into assembly source.
   *
   * @param isa Guest ISA (`'sass'` or `'gcn'`).
   * @param bytes Container or raw instruction word bytes.
   * @param target Optional SM or GFX target ordinal (`0` auto-detects).
   * @returns Disassembled source listing or `ContainerDecodeError`.
   */
  public disassemble(isa: 'sass' | 'gcn', bytes: Uint8Array, target: number = 0): Result<string> {
    return andThenResult(this.writeInputBytes(bytes), (len) =>
      andThenResult(
        this.guardTrap(() =>
          isa === 'sass' ? this.ex.ltw_sdis(len, target >>> 0) : this.ex.ltw_gdis(len, target >>> 0),
        ),
        (rc) =>
          rc !== 0
            ? err({
                kind: 'ContainerDecodeError',
                rc,
                why: this.readWhyRecords(),
                detail: `${isa.toUpperCase()} disassembly failed`,
              })
            : ok(this.readOutputText()),
      ),
    );
  }

  /**
   * Run `decode -> print -> re-assemble -> bit-diff` verification (`ltas -r`).
   *
   * @param isa Guest ISA (`'sass'` or `'gcn'`).
   * @param bytes Raw assembled instruction bytes.
   * @param target Optional SM or GFX target ordinal.
   * @returns `RoundTripReport` summary or error.
   */
  public verifyRoundTrip(
    isa: 'sass' | 'gcn',
    bytes: Uint8Array,
    target: number = 0,
  ): Result<RoundTripReport> {
    const isaOrd = isa === 'sass' ? LT_ISA_ORDINAL.sass : LT_ISA_ORDINAL.gcn;
    return andThenResult(this.writeInputBytes(bytes), (len) =>
      andThenResult(
        this.guardTrap(() => this.ex.ltw_rtrip(isaOrd, len, target >>> 0)),
        (rc) =>
          rc !== 0
            ? err({
                kind: 'ContainerDecodeError',
                rc,
                why: this.readWhyRecords(),
                detail: 'round-trip verification failed',
              })
            : mapResult(parseJsonSafe(this.readOutputText()), (v) => v as RoundTripReport),
      ),
    );
  }

  /**
   * Lower a guest kernel (`PTX`, `SASS`, `AMDGCN`, or `Tensix`) into a Lingua IR block.
   *
   * @param bytes Guest container or source bytes.
   * @param kernelIndex Entrypoint index within the container (`0` for first kernel).
   * @param guestHint Optional `LT_ISA_*` hint (`4` for raw Tensix words, `0` for auto).
   * @param archHint Optional target architecture ordinal hint.
   * @returns Structured `IrBlockView` or `TranslationRefusedError`.
   */
  public lowerToIr(
    bytes: Uint8Array,
    kernelIndex: number = 0,
    guestHint: number = 0,
    archHint: number = 0,
  ): Result<IrBlockView> {
    return andThenResult(this.writeInputBytes(bytes), (len) =>
      andThenResult(
        this.guardTrap(() =>
          this.ex.ltw_xlat(len, kernelIndex >>> 0, guestHint >>> 0, archHint >>> 0),
        ),
        (rc) => {
          if (rc !== 0) {
            return err({
              kind: 'TranslationRefusedError',
              stage: 'lower',
              rc,
              why: this.readWhyRecords(),
              abendDump: this.readAbendDump(255),
            });
          }
          const listing = this.readOutputText();
          return mapResult(
            this.callJson<Omit<IrBlockView, 'listing'>>(() => {
              this.ex.ltw_ir();
            }),
            (rawIr) => ({ ...rawIr, listing }),
          );
        },
      ),
    );
  }

  /**
   * Emit a host backend (`x86-64`, `aarch64`, `rv64`, `z`, `spv`, `amd`, `nv`, `sfpu`)
   * from the currently lowered Lingua IR block.
   *
   * @param host Target host backend identifier.
   * @param subtarget Optional subtarget ordinal (`gfx942`/`gfx1100`, `wormhole`/`blackhole`).
   * @returns `HostEmitOutput` with text listing, downloadable binary, and metrics.
   */
  public emitHost(host: HostBackendId, subtarget: number = 0): Result<HostEmitOutput> {
    const ord = HOST_ORDINAL[host];
    return andThenResult(
      this.guardTrap(() => this.ex.ltw_emit(ord, subtarget >>> 0)),
      (rc) => {
        if (rc !== 0) {
          return err({
            kind: 'TranslationRefusedError',
            stage: 'emit',
            rc,
            why: this.readWhyRecords(),
            abendDump: this.readAbendDump(ord),
          });
        }
        const text = this.readOutputText();
        const binary = this.readBinaryOutput();
        return mapResult(
          this.callJson<Record<string, unknown>>(() => {
            this.ex.ltw_hmeta();
          }),
          (rawObj) => {
            const details: Record<string, number | string | Readonly<Record<string, number>>> = {};
            for (const [k, v] of Object.entries(rawObj)) {
              if (k === 'host' || k === 'ext' || k === 'codeBytes' || k === 'artefactBytes') {
                continue;
              }
              if (typeof v === 'number' || typeof v === 'string') {
                details[k] = v;
              } else if (typeof v === 'object' && v !== null) {
                details[k] = v as Readonly<Record<string, number>>;
              }
            }
            const metrics: HostMetrics = {
              host,
              ext: rawObj['ext'] as string,
              codeBytes: rawObj['codeBytes'] as number,
              artefactBytes: rawObj['artefactBytes'] as number,
              details,
            };
            return { host, subtarget, text, binary, metrics };
          },
        );
      },
    );
  }

  /**
   * Execute or single-step the currently lowered Lingua IR block via `lt_ivm`.
   *
   * @param launch Bounded grid/block dimensions, seed mode, trace classes, and arg overrides.
   * @param budget Step budget (`< 0` runs the whole kernel).
   * @param breakpointOp Optional IR instruction index breakpoint (`< 0` disables).
   * @param inspectLane Lane index whose SSA slots should be sampled (`0 .. lanes - 1`).
   * @param nval Number of SSA value slots in the lowered block.
   * @returns Complete `ExecutionReport` or `ExecutionError`.
   */
  public executeOrStep(
    launch: LaunchConfig,
    budget: number = -1,
    breakpointOp: number = -1,
    inspectLane: number = 0,
    nval: number = 0,
  ): Result<ExecutionReport> {
    const seedOrd = launch.seedMode === 'doctor' ? 1 : launch.seedMode === 'zero' ? 2 : 0;
    const gx = Math.max(1, Math.min(256, Math.trunc(launch.gx)));
    const lx = Math.max(1, Math.min(1024, Math.trunc(launch.lx)));
    const ly = Math.max(1, Math.min(1024, Math.trunc(launch.ly)));
    const lz = Math.max(1, Math.min(1024, Math.trunc(launch.lz)));

    return andThenResult(
      this.guardTrap(() => {
        this.ex.ltw_seed(seedOrd);
        this.ex.ltw_clra();
        for (const ov of launch.argOverrides) {
          this.ex.ltw_sarg(ov.index >>> 0, ov.lo >>> 0, ov.hi >>> 0);
        }
        return budget < 0 && breakpointOp < 0
          ? this.ex.ltw_run(gx, lx, ly, lz, launch.obsMask >>> 0)
          : this.ex.ltw_step(gx, lx, ly, lz, budget, breakpointOp, launch.obsMask >>> 0);
      }),
      (runRc) =>
        andThenResult(parseJsonSafe(this.readOutputText()), (parsedVal) => {
          const raw = parsedVal as {
            readonly rc: number;
            readonly digest: string;
            readonly ran: number;
            readonly hit: number;
            readonly wild: number;
            readonly lane: number;
            readonly op: number;
            readonly nbuf: number;
            readonly gap: number;
            readonly obsTotal: number;
            readonly obsKept: number;
            readonly obsLost: number;
            readonly events: readonly {
              readonly ev: string;
              readonly lane: number;
              readonly at: number;
              readonly a: number;
              readonly b: number;
            }[];
          };

          if (runRc !== 0) {
            return err({
              kind: 'ExecutionError',
              rc: runRc,
              wildFence: raw.wild !== 0,
              lane: raw.lane,
              op: raw.op,
              why: this.readWhyRecords(),
              abendDump: this.readAbendDump(255),
            });
          }

          const slotCount = Math.min(nval, 512);
          const laneSlotsLo: number[] = [];
          const laneSlotsHi: number[] = [];
          for (let v = 0; v < slotCount; v++) {
            laneSlotsLo.push(this.ex.ltw_slot_lo(inspectLane >>> 0, v) >>> 0);
            laneSlotsHi.push(this.ex.ltw_slot_hi(inspectLane >>> 0, v) >>> 0);
          }

          const waveBase = (inspectLane >>> 0) & ~63;
          const activeMaskLo = this.ex.ltw_msk_lo(waveBase) >>> 0;
          const activeMaskHi = this.ex.ltw_msk_hi(waveBase) >>> 0;
          const { diffs, totalChangedBytes } = this.collectScratchDiffs(raw.nbuf, raw.gap);

          return ok({
            rc: raw.rc,
            digest: raw.digest,
            ran: raw.ran,
            hit: raw.hit !== 0,
            wild: raw.wild !== 0,
            lane: raw.lane,
            op: raw.op,
            nbuf: raw.nbuf,
            gap: raw.gap,
            activeMaskLo,
            activeMaskHi,
            laneSlotsLo,
            laneSlotsHi,
            diffs,
            totalChangedBytes,
            obsTotal: raw.obsTotal,
            obsKept: raw.obsKept,
            obsLost: raw.obsLost,
            events: raw.events,
          });
        }),
    );
  }

  /**
   * Read SSA slots and wave execution mask for `lane` without re-running the kernel.
   *
   * @param lane Linear lane index to inspect.
   * @param nval Number of SSA slots in the block.
   * @returns Slot arrays and 64-bit active mask words.
   */
  public readLaneSnapshot(
    lane: number,
    nval: number,
  ): Result<{
    readonly activeMaskLo: number;
    readonly activeMaskHi: number;
    readonly laneSlotsLo: readonly number[];
    readonly laneSlotsHi: readonly number[];
  }> {
    return this.guardTrap(() => {
      const slotCount = Math.min(nval, 512);
      const laneSlotsLo: number[] = [];
      const laneSlotsHi: number[] = [];
      for (let v = 0; v < slotCount; v++) {
        laneSlotsLo.push(this.ex.ltw_slot_lo(lane >>> 0, v) >>> 0);
        laneSlotsHi.push(this.ex.ltw_slot_hi(lane >>> 0, v) >>> 0);
      }
      const waveBase = (lane >>> 0) & ~63;
      return {
        activeMaskLo: this.ex.ltw_msk_lo(waveBase) >>> 0,
        activeMaskHi: this.ex.ltw_msk_hi(waveBase) >>> 0,
        laneSlotsLo,
        laneSlotsHi,
      };
    });
  }

  /**
   * Compare `SCR` against `SEED` in 16-byte rows and extract up to 64 changed rows.
   *
   * @param nbuf Number of parameter buffers allocated at `SCR + HEAD`.
   * @param gap Byte stride per parameter buffer.
   * @returns Changed 16-byte rows and total modified byte count.
   */
  private collectScratchDiffs(
    nbuf: number,
    gap: number,
  ): { readonly diffs: readonly ScratchDiffRow[]; readonly totalChangedBytes: number } {
    const scrPtr = this.ex.ltw_sbuf() >>> 0;
    const seedPtr = this.ex.ltw_seed_ptr() >>> 0;
    const cap = this.ex.ltw_scap() >>> 0;
    const head = this.ex.ltw_head() >>> 0;
    const scr = new Uint8Array(this.ex.memory.buffer, scrPtr, cap);
    const seed = new Uint8Array(this.ex.memory.buffer, seedPtr, cap);
    const diffs: ScratchDiffRow[] = [];
    let totalChangedBytes = 0;

    for (let off = 0; off + 16 <= cap; off += 16) {
      let rowChanged = false;
      for (let k = 0; k < 16; k++) {
        if (scr[off + k] !== seed[off + k]) {
          totalChangedBytes++;
          rowChanged = true;
        }
      }
      if (rowChanged && diffs.length < 64) {
        const bufferIndex =
          off >= head && gap > 0 && nbuf > 0 ? Math.min(nbuf - 1, Math.floor((off - head) / gap)) : -1;
        diffs.push({
          offset: off,
          bufferIndex,
          beforeBytes: new Uint8Array(seed.slice(off, off + 16)),
          afterBytes: new Uint8Array(scr.slice(off, off + 16)),
        });
      }
    }
    return { diffs, totalChangedBytes };
  }
}
