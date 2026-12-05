/**
 * @file Off-main-thread Web Worker executing `latimer.wasm` calls asynchronously.
 * @module worker/latimer.worker
 */

import { andThenResult, mapResult, ok } from '../error.js';
import type { LatimerWebError, Result } from '../error.js';
import type { RoundTripReport } from '../types.js';
import {
  LT_ISA_ORDINAL,
  LatimerWasmBridge,
  loadLatimerWasm,
  parseTensixHexWords,
} from '../wasm/bindings.js';
import type {
  TranslatePayload,
  TranslateWorkerRequest,
  WorkerRequest,
  WorkerResponse,
} from './protocol.js';

/** Minimal DedicatedWorkerGlobalScope interface decoupled from DOM `Window` globals. */
export interface WorkerMessageScope {
  /** Incoming message handler assigned by `attachWorkerScope`. */
  onmessage: ((event: MessageEvent<unknown>) => void) | null;
  /**
   * Post a `WorkerResponse` back to the main UI thread.
   *
   * @param message Outgoing response payload.
   */
  postMessage(message: WorkerResponse): void;
}

/**
 * Check whether `bytes` contains the 4-byte NVIDIA fatbin magic `0xba55ed50` (little-endian).
 *
 * @param bytes Input binary buffer to scan.
 * @returns `true` if a fatbin header is found within the first 64 KiB.
 */
export function hasFatbinMagic(bytes: Uint8Array): boolean {
  for (let at = 0; at + 16 <= Math.min(bytes.byteLength, 65536); at += 4) {
    if (
      bytes[at] === 0x50 &&
      bytes[at + 1] === 0xed &&
      bytes[at + 2] === 0x55 &&
      bytes[at + 3] === 0xba
    ) {
      return true;
    }
  }
  return false;
}

/**
 * Check whether `bytes` begins with the 4-byte ELF64 magic `\x7fELF`.
 *
 * @param bytes Input binary buffer to inspect.
 * @returns `true` if `bytes` starts with `\x7fELF`.
 */
export function hasElfMagic(bytes: Uint8Array): boolean {
  return (
    bytes.byteLength >= 4 &&
    bytes[0] === 0x7f &&
    bytes[1] === 0x45 &&
    bytes[2] === 0x4c &&
    bytes[3] === 0x46
  );
}

/**
 * Convert a typed `Result` into a correlated `WorkerResponse` envelope.
 *
 * @param kind Success response discriminant.
 * @param requestId Monotonic request ID from the caller.
 * @param res Operation `Result`.
 * @returns Serializable `WorkerResponse`.
 */
function toWorkerResponse<K extends Exclude<WorkerResponse['kind'], 'error'>>(
  kind: K,
  requestId: number,
  res: Result<Extract<WorkerResponse, { readonly kind: K }>['value']>,
): WorkerResponse {
  return res.ok
    ? ({ kind, requestId, ok: true, value: res.value } as WorkerResponse)
    : { kind: 'error', requestId, ok: false, error: res.error };
}

/** Stateful request dispatcher wrapping `LatimerWasmBridge` inside a worker context. */
export class LatimerWorkerRuntime {
  /** Active WebAssembly bridge instance once `init` succeeds. */
  private bridge: LatimerWasmBridge | null;
  /** Optional preloaded `latimer.wasm` binary bytes for in-process testing. */
  private readonly preloadedWasm: Uint8Array | null;
  /** Fetch implementation used to load `latimer.wasm` when `preloadedWasm` is `null`. */
  private readonly fetchImpl: typeof fetch;

  /**
   * Create a worker runtime with optional preloaded Wasm bytes for testing.
   *
   * @param preloadedWasm Optional `latimer.wasm` bytes bypassing HTTP `fetch`.
   * @param fetchImpl Optional `fetch` implementation override.
   */
  public constructor(preloadedWasm: Uint8Array | null = null, fetchImpl: typeof fetch = fetch) {
    this.bridge = null;
    this.preloadedWasm = preloadedWasm;
    this.fetchImpl = fetchImpl;
  }

  /**
   * Handle a single `WorkerRequest` and produce a serializable `WorkerResponse`.
   *
   * @param req Incoming `WorkerRequest` message.
   * @returns Resolved `WorkerResponse` message with matching `requestId`.
   */
  public async handle(req: WorkerRequest): Promise<WorkerResponse> {
    if (req.kind === 'init') {
      const src: Uint8Array | string = this.preloadedWasm ?? req.wasmUrl;
      const loaded = await loadLatimerWasm(src, this.fetchImpl);
      const initRes = andThenResult(loaded, (bridge) => {
        this.bridge = bridge;
        return andThenResult(bridge.getVersionInfo(), (version) =>
          andThenResult(bridge.getOptCatalogue(), (opts) =>
            mapResult(bridge.getWhyCatalogue(), (whys) => ({ version, opts, whys })),
          ),
        );
      });
      return toWorkerResponse('init', req.requestId, initRes);
    }

    if (this.bridge === null) {
      return {
        kind: 'error',
        requestId: req.requestId,
        ok: false,
        error: {
          kind: 'WasmLoadError',
          stage: 'instantiate',
          detail: 'worker has not been initialized yet',
        },
      };
    }

    const activeBridge = this.bridge;
    switch (req.kind) {
      case 'reset':
        return toWorkerResponse('reset', req.requestId, mapResult(activeBridge.reset(), () => null));

      case 'inspectContainer': {
        if (!hasElfMagic(req.bytes) && hasFatbinMagic(req.bytes)) {
          return toWorkerResponse(
            'inspectContainer',
            req.requestId,
            mapResult(activeBridge.inspectFatbin(req.bytes), (fatbinMembers) => ({
              container: null,
              fatbinMembers,
            })),
          );
        }
        const hint = req.mode === 'ttx-hex' ? LT_ISA_ORDINAL.ttx : 0;
        const payload =
          req.mode === 'ttx-hex'
            ? parseTensixHexWords(new TextDecoder().decode(req.bytes))
            : req.bytes;
        return toWorkerResponse(
          'inspectContainer',
          req.requestId,
          mapResult(activeBridge.inspectContainer(payload, hint, 0), (container) => ({
            container,
            fatbinMembers: [],
          })),
        );
      }

      case 'extractFatbin':
        return toWorkerResponse(
          'extractFatbin',
          req.requestId,
          activeBridge.extractFatbinMember(req.bytes, req.memberIndex),
        );

      case 'assemble':
        return toWorkerResponse(
          'assemble',
          req.requestId,
          andThenResult(activeBridge.assemble(req.isa, req.source, req.target), (asm) =>
            mapResult(activeBridge.verifyRoundTrip(req.isa, asm.bytes, req.target), (roundTrip) => ({
              bytes: asm.bytes,
              listing: asm.listing,
              roundTrip,
            })),
          ),
        );

      case 'translate':
        return toWorkerResponse(
          'translate',
          req.requestId,
          this.runTranslatePipeline(activeBridge, req),
        );

      case 'execute':
        return toWorkerResponse(
          'execute',
          req.requestId,
          activeBridge.executeOrStep(
            req.launch,
            req.budget,
            req.breakpointOp,
            req.inspectLane,
            req.nval,
          ),
        );

      case 'inspectLane':
        return toWorkerResponse(
          'inspectLane',
          req.requestId,
          activeBridge.readLaneSnapshot(req.lane, req.nval),
        );
    }
  }

  /**
   * Execute the full guest -> Lingua IR -> multi-host translation pipeline.
   *
   * @param bridge Active `LatimerWasmBridge`.
   * @param req Translation parameters from UI.
   * @returns `TranslatePayload` or structured `LatimerWebError`.
   */
  private runTranslatePipeline(
    bridge: LatimerWasmBridge,
    req: TranslateWorkerRequest,
  ): Result<TranslatePayload, LatimerWebError> {
    let payloadBytes = req.isBinary ? req.bytes : new TextEncoder().encode(req.sourceText);
    let guestHint = 0;
    let guestDisassembly = req.sourceText;
    let roundTrip: RoundTripReport | null = null;

    if (!req.isBinary && (req.mode === 'sass-asm' || req.mode === 'gcn-asm')) {
      const isa = req.mode === 'sass-asm' ? 'sass' : 'gcn';
      const asm = bridge.assemble(isa, req.sourceText, 0);
      if (!asm.ok) return asm;
      const rt = bridge.verifyRoundTrip(isa, asm.value.bytes, 0);
      if (rt.ok) {
        roundTrip = rt.value;
      }
      guestDisassembly = asm.value.listing;
      payloadBytes = asm.value.bytes;
      guestHint = isa === 'sass' ? LT_ISA_ORDINAL.sass : LT_ISA_ORDINAL.gcn;
    } else if (!req.isBinary && req.mode === 'ttx-hex') {
      payloadBytes = parseTensixHexWords(req.sourceText);
      guestHint = LT_ISA_ORDINAL.ttx;
    } else if (req.isBinary && hasElfMagic(payloadBytes)) {
      const insp = bridge.inspectContainer(payloadBytes, 0, 0);
      if (insp.ok && (insp.value.isa === 'sass' || insp.value.isa === 'gcn')) {
        const dis = bridge.disassemble(insp.value.isa, payloadBytes, 0);
        if (dis.ok) {
          guestDisassembly = dis.value;
        }
      }
    }

    return andThenResult(bridge.setOptSpec('0'), () =>
      andThenResult(bridge.lowerToIr(payloadBytes, req.kernelIndex, guestHint, 0), (baseIr) =>
        andThenResult(bridge.setOptSpec(req.optSpec), () => {
          const irRes =
            req.optSpec === '0' || req.optSpec === ''
              ? ok(baseIr)
              : bridge.lowerToIr(payloadBytes, req.kernelIndex, guestHint, 0);
          return andThenResult(irRes, (ir) =>
            andThenResult(bridge.emitHost(req.host, req.hostSubtarget), (primaryHost) => {
              const cmpRes =
                req.compareHost !== null ? bridge.emitHost(req.compareHost, 0) : ok(null);
              return mapResult(cmpRes, (compareHost) => ({
                bundle: {
                  ir,
                  baselineIrCount: baseIr.nins,
                  baselineValCount: baseIr.nval,
                  primaryHost,
                  compareHost,
                  guestDisassembly,
                },
                roundTrip,
              }));
            }),
          );
        }),
      ),
    );
  }
}

/**
 * Bind a `LatimerWorkerRuntime` onto a DedicatedWorker-compatible message scope.
 *
 * @param scope Worker global or message-port scope implementing `onmessage` / `postMessage`.
 * @param runtime Worker runtime instance to attach.
 */
export function attachWorkerScope(
  scope: WorkerMessageScope,
  runtime: LatimerWorkerRuntime = new LatimerWorkerRuntime(),
): void {
  scope.onmessage = (event: MessageEvent<unknown>): void => {
    const data = event.data;
    if (
      typeof data !== 'object' ||
      data === null ||
      typeof (data as { readonly kind?: unknown }).kind !== 'string' ||
      typeof (data as { readonly requestId?: unknown }).requestId !== 'number'
    ) {
      scope.postMessage({
        kind: 'error',
        requestId: 0,
        ok: false,
        error: {
          kind: 'WorkerProtocolError',
          requestId: 0,
          reason: 'malformed',
          detail: 'invalid WorkerRequest envelope',
        },
      });
      return;
    }
    void runtime.handle(data as WorkerRequest).then((resp) => {
      scope.postMessage(resp);
    });
  };
}

/**
 * Detect whether `g` is a browser `DedicatedWorkerGlobalScope` (has `postMessage` and no `document`).
 *
 * @param g Global object to inspect.
 * @returns `true` when executing inside a Dedicated Web Worker.
 */
export function isDedicatedWorkerGlobal(g: unknown): g is WorkerMessageScope {
  if (typeof g !== 'object' || g === null) {
    return false;
  }
  const rec = g as Record<string, unknown>;
  return typeof rec['postMessage'] === 'function' && typeof rec['document'] === 'undefined';
}

/**
 * Auto-attach a `LatimerWorkerRuntime` when executing inside a Dedicated Web Worker global.
 *
 * @param g Global scope candidate (defaults to `globalThis`).
 * @returns `true` if `attachWorkerScope` was bound onto `g`.
 */
export function bootWorkerIfDedicated(g: unknown = globalThis): boolean {
  if (isDedicatedWorkerGlobal(g)) {
    attachWorkerScope(g);
    return true;
  }
  return false;
}

bootWorkerIfDedicated();
