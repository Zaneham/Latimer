/**
 * @file Main-thread `LatimerWorkerClient` managing Web Worker lifecycle, RPC correlation,
 * cancellation/restart on traps or user aborts, and policy-blocked fallback diagnostics.
 * @module worker/client
 */

import { err, errorDetailFromUnknown, ok } from '../error.js';
import type { LatimerWebError, Result } from '../error.js';
import type {
  ExecutionReport,
  GuestInputMode,
  HostBackendId,
  LaunchConfig,
} from '../types.js';
import type {
  AssemblePayload,
  InitPayload,
  InspectPayload,
  LaneSnapshotPayload,
  TranslatePayload,
  WorkerRequest,
  WorkerResponse,
} from './protocol.js';

/** Minimal browser `Worker` interface supporting message passing and termination. */
export interface WorkerLike {
  /** Handler invoked when the worker posts a `WorkerResponse`. */
  onmessage: ((event: MessageEvent<unknown>) => void) | null;
  /** Handler invoked on an unhandled worker error event. */
  onerror: ((event: { readonly message?: string }) => void) | null;
  /**
   * Send a `WorkerRequest` to the background worker thread.
   *
   * @param message Outgoing request message.
   */
  postMessage(message: WorkerRequest): void;
  /** Immediately terminate the worker thread. */
  terminate(): void;
}

/** Factory function creating a `WorkerLike` instance or returning a `WorkerProtocolError`. */
export type WorkerFactory = (scriptUrl: string) => Result<WorkerLike>;

/** In-flight promise resolver awaiting a correlated `WorkerResponse`. */
interface PendingEntry {
  /** Resolver completing the caller's promise when `requestId` arrives. */
  readonly resolve: (resp: WorkerResponse) => void;
}

/**
 * Default browser `Worker` factory creating an ES module Web Worker.
 *
 * @param scriptUrl URL to `worker/latimer.worker.js`.
 * @returns `WorkerLike` wrapper or `WorkerProtocolError` if blocked by browser policy.
 */
export function createBrowserWorker(scriptUrl: string): Result<WorkerLike> {
  if (typeof Worker === 'undefined' || typeof WebAssembly === 'undefined') {
    return err({
      kind: 'WorkerProtocolError',
      requestId: 0,
      reason: 'unsupported',
      detail: 'Web Workers or WebAssembly are disabled in this browser environment.',
    });
  }
  try {
    const worker = new Worker(scriptUrl, { type: 'module' });
    return ok(worker as unknown as WorkerLike);
  } catch (cause: unknown) {
    return err({
      kind: 'WorkerProtocolError',
      requestId: 0,
      reason: 'unsupported',
      detail: errorDetailFromUnknown(cause),
    });
  }
}

/** Strongly typed asynchronous client communicating with `latimer.worker.ts`. */
export class LatimerWorkerClient {
  /** URL of the ES module worker script. */
  private readonly scriptUrl: string;
  /** URL of `latimer.wasm` passed during `init`. */
  private readonly wasmUrl: string;
  /** Factory creating the underlying `WorkerLike` instance. */
  private readonly factory: WorkerFactory;
  /** Live worker handle, or `null` when unspawned/terminated. */
  private worker: WorkerLike | null;
  /** Next monotonic request identifier. */
  private nextId: number;
  /** Map of in-flight `requestId`s awaiting a `WorkerResponse`. */
  private readonly pending: Map<number, PendingEntry>;

  /**
   * Create a `LatimerWorkerClient`.
   *
   * @param scriptUrl URL to the worker module script (`./worker/latimer.worker.js`).
   * @param wasmUrl URL to `latimer.wasm` (`./latimer.wasm`).
   * @param factory Optional `WorkerFactory` override for in-memory testing.
   */
  public constructor(
    scriptUrl: string = './worker/latimer.worker.js',
    wasmUrl: string = './latimer.wasm',
    factory: WorkerFactory = createBrowserWorker,
  ) {
    this.scriptUrl = scriptUrl;
    this.wasmUrl = wasmUrl;
    this.factory = factory;
    this.worker = null;
    this.nextId = 1;
    this.pending = new Map();
  }

  /**
   * Spawn the worker and run the `init` handshake loading `latimer.wasm`.
   *
   * @returns `InitPayload` containing version, `LT_OPT`, and `why` catalogues.
   */
  public async init(): Promise<Result<InitPayload>> {
    const wasmUrl =
      typeof location === 'undefined' ? this.wasmUrl : new URL(this.wasmUrl, location.href).href;
    return this.request({ kind: 'init', requestId: this.allocId(), wasmUrl }, 'init');
  }

  /**
   * Inspect an ELF64 container, PTX text, raw Tensix stream, or fatbin archive.
   *
   * @param bytes Input file/buffer bytes.
   * @param mode Guest input mode hint.
   * @returns `InspectPayload` or typed error.
   */
  public async inspectContainer(
    bytes: Uint8Array,
    mode: GuestInputMode,
  ): Promise<Result<InspectPayload>> {
    return this.request(
      { kind: 'inspectContainer', requestId: this.allocId(), bytes, mode },
      'inspectContainer',
    );
  }

  /**
   * Extract a single cubin/PTX member from a fatbin payload.
   *
   * @param bytes Raw fatbin container bytes.
   * @param memberIndex Zero-based member index.
   * @returns Unpacked member bytes or typed error.
   */
  public async extractFatbin(bytes: Uint8Array, memberIndex: number): Promise<Result<Uint8Array>> {
    return this.request(
      { kind: 'extractFatbin', requestId: this.allocId(), bytes, memberIndex },
      'extractFatbin',
    );
  }

  /**
   * Assemble SASS or AMDGCN source text and run round-trip bit-diff verification.
   *
   * @param isa Assembler ISA (`'sass'` or `'gcn'`).
   * @param source Assembly source lines.
   * @param target Optional SM or GFX target ordinal.
   * @returns `AssemblePayload` or typed error.
   */
  public async assemble(
    isa: 'sass' | 'gcn',
    source: string,
    target: number = 0,
  ): Promise<Result<AssemblePayload>> {
    return this.request(
      { kind: 'assemble', requestId: this.allocId(), isa, source, target },
      'assemble',
    );
  }

  /**
   * Lower a guest kernel into Lingua IR and emit the selected primary (and optional comparison) host.
   *
   * @param params Translation parameters.
   * @returns `TranslatePayload` or structured `TranslationRefusedError` / `AssemblerSyntaxError`.
   */
  public async translate(params: {
    readonly bytes: Uint8Array;
    readonly sourceText: string;
    readonly isBinary: boolean;
    readonly mode: GuestInputMode;
    readonly kernelIndex: number;
    readonly optSpec: string;
    readonly host: HostBackendId;
    readonly hostSubtarget: number;
    readonly compareHost: HostBackendId | null;
  }): Promise<Result<TranslatePayload>> {
    return this.request({ kind: 'translate', requestId: this.allocId(), ...params }, 'translate');
  }

  /**
   * Execute or single-step the lowered Lingua block via `lt_ivm`.
   *
   * @param launch Launch configuration (grid/local dimensions, seed, trace classes, overrides).
   * @param budget Step budget (`< 0` runs full kernel).
   * @param breakpointOp Breakpoint IR op index (`< 0` disables).
   * @param inspectLane Lane index to sample SSA slots from.
   * @param nval Number of SSA value slots in the lowered block.
   * @returns `ExecutionReport` or `ExecutionError`.
   */
  public async execute(
    launch: LaunchConfig,
    budget: number,
    breakpointOp: number,
    inspectLane: number,
    nval: number,
  ): Promise<Result<ExecutionReport>> {
    return this.request(
      {
        kind: 'execute',
        requestId: this.allocId(),
        launch,
        budget,
        breakpointOp,
        inspectLane,
        nval,
      },
      'execute',
    );
  }

  /**
   * Sample SSA value slots and active wave mask for `lane` after a run or step.
   *
   * @param lane Linear lane index.
   * @param nval Number of SSA value slots.
   * @returns `LaneSnapshotPayload` or typed error.
   */
  public async inspectLane(lane: number, nval: number): Promise<Result<LaneSnapshotPayload>> {
    return this.request(
      { kind: 'inspectLane', requestId: this.allocId(), lane, nval },
      'inspectLane',
    );
  }

  /**
   * Reset arenas inside the worker, or recreate the worker cleanly if desired.
   *
   * @returns `ok(null)` or typed error.
   */
  public async reset(): Promise<Result<null>> {
    return this.request({ kind: 'reset', requestId: this.allocId() }, 'reset');
  }

  /**
   * Abort all pending worker calls immediately, terminate the worker, and spawn a fresh one.
   *
   * @returns `InitPayload` from the freshly restarted worker.
   */
  public async abortAndRestart(): Promise<Result<InitPayload>> {
    this.terminate();
    return this.init();
  }

  /**
   * Terminate the underlying Web Worker and cancel all in-flight requests cleanly.
   */
  public terminate(): void {
    if (this.worker !== null) {
      this.worker.terminate();
      this.worker = null;
    }
    for (const [id, entry] of this.pending.entries()) {
      entry.resolve({
        kind: 'error',
        requestId: id,
        ok: false,
        error: {
          kind: 'WorkerProtocolError',
          requestId: id,
          reason: 'cancelled',
          detail: 'operation cancelled by user',
        },
      });
    }
    this.pending.clear();
  }

  /**
   * Allocate the next monotonic request ID.
   *
   * @returns Positive integer request ID.
   */
  private allocId(): number {
    const id = this.nextId;
    this.nextId += 1;
    return id;
  }

  /**
   * Ensure a live `WorkerLike` instance is attached.
   *
   * @returns Active `WorkerLike` or `WorkerProtocolError`.
   */
  private ensureWorker(): Result<WorkerLike> {
    if (this.worker !== null) {
      return ok(this.worker);
    }
    const created = this.factory(this.scriptUrl);
    if (!created.ok) {
      return created;
    }
    const w = created.value;
    w.onmessage = (event: MessageEvent<unknown>): void => {
      const msg = event.data;
      if (
        typeof msg !== 'object' ||
        msg === null ||
        typeof (msg as { readonly requestId?: unknown }).requestId !== 'number'
      ) {
        return;
      }
      const resp = msg as WorkerResponse;
      const entry = this.pending.get(resp.requestId);
      if (entry !== undefined) {
        this.pending.delete(resp.requestId);
        entry.resolve(resp);
      }
    };
    w.onerror = (event: { readonly message?: string }): void => {
      const detail = event.message ?? 'unhandled worker runtime error';
      for (const [id, entry] of this.pending.entries()) {
        entry.resolve({
          kind: 'error',
          requestId: id,
          ok: false,
          error: {
            kind: 'WorkerProtocolError',
            requestId: id,
            reason: 'malformed',
            detail,
          },
        });
      }
      this.pending.clear();
    };
    this.worker = w;
    return ok(w);
  }

  /**
   * Post `req` to the worker and await its correlated `WorkerResponse`.
   *
   * @param req Outgoing `WorkerRequest`.
   * @returns Correlated `WorkerResponse`.
   */
  private send(req: WorkerRequest): Promise<WorkerResponse> {
    const ensured = this.ensureWorker();
    if (!ensured.ok) {
      return Promise.resolve({
        kind: 'error',
        requestId: req.requestId,
        ok: false,
        error: ensured.error,
      });
    }
    return new Promise<WorkerResponse>((resolve) => {
      this.pending.set(req.requestId, { resolve });
      ensured.value.postMessage(req);
    });
  }

  /**
   * Send `req` and validate that the response matches `expectedKind`, or decode its error.
   *
   * @param req Outgoing `WorkerRequest`.
   * @param expectedKind Expected `WorkerResponse['kind']` discriminant.
   * @returns Typed payload `Result`.
   */
  private async request<T>(
    req: WorkerRequest,
    expectedKind: Exclude<WorkerResponse, { readonly kind: 'error' }>['kind'],
  ): Promise<Result<T>> {
    const resp = await this.send(req);
    if (resp.kind === expectedKind) {
      return ok((resp as unknown as { readonly value: T }).value);
    }
    return this.extractError(resp, req.requestId);
  }

  /**
   * Extract a typed error from a non-matching `WorkerResponse`, restarting the worker
   * automatically if `latimer.wasm` trapped so subsequent requests recover cleanly.
   *
   * @param resp Received `WorkerResponse`.
   * @param requestId Expected request ID.
   * @returns Failed `Result` carrying `LatimerWebError`.
   */
  private async extractError(
    resp: WorkerResponse,
    requestId: number,
  ): Promise<Result<never, LatimerWebError>> {
    if (resp.kind === 'error') {
      if (resp.error.kind === 'WasmTrapError') {
        await this.abortAndRestart();
      }
      return err(resp.error);
    }
    return err({
      kind: 'WorkerProtocolError',
      requestId,
      reason: 'malformed',
      detail: `unexpected response kind "${resp.kind}"`,
    });
  }
}
