/**
 * @file Exhaustive discriminated-union error type `LatimerWebError` and total `Result` combinators.
 * @module error
 *
 * Replaces raw `throw` and untyped string errors with a single typed error union
 * covering every WebAssembly, container, translation, assembler, execution,
 * worker, DOM, URL-state, and file-upload failure domain.
 */

import type { WhyRecord } from './types.js';

/** Failure while fetching, compiling, or instantiating `latimer.wasm`. */
export interface WasmLoadError {
  /** Discriminant tag identifying a WebAssembly load failure. */
  readonly kind: 'WasmLoadError';
  /** Pipeline stage within Wasm loading that failed. */
  readonly stage: 'fetch' | 'mime' | 'instantiate' | 'exports';
  /** Human-readable diagnostic message describing the load failure. */
  readonly detail: string;
}

/** Unreachable or C `assert()` trap encountered inside `latimer.wasm`. */
export interface WasmTrapError {
  /** Discriminant tag identifying a WebAssembly trap. */
  readonly kind: 'WasmTrapError';
  /** Captured C `assert()` expression and source location from `PANIC_BUF`. */
  readonly panicMessage: string;
  /** Underlying `WebAssembly.RuntimeError` message string. */
  readonly detail: string;
}

/** Input binary or source exceeds static Wasm linear-memory arena capacity. */
export interface ArenaCapacityError {
  /** Discriminant tag identifying an arena capacity overflow. */
  readonly kind: 'ArenaCapacityError';
  /** Byte length of the rejected input payload. */
  readonly byteLength: number;
  /** Maximum capacity in bytes of the target static Wasm arena. */
  readonly maxCapacity: number;
}

/** ELF64, PTX, or fatbin container header/decompression failure. */
export interface ContainerDecodeError {
  /** Discriminant tag identifying a container decode failure. */
  readonly kind: 'ContainerDecodeError';
  /** Negative `lt_res_t` status code returned by the C container layer. */
  readonly rc: number;
  /** Structured refusal records recorded by `lt_why`. */
  readonly why: readonly WhyRecord[];
  /** Human-readable fallback summary when `why` is empty. */
  readonly detail: string;
}

/** Guest lowering or host backend emission refusal with structured `why` records. */
export interface TranslationRefusedError {
  /** Discriminant tag identifying a translation refusal. */
  readonly kind: 'TranslationRefusedError';
  /** Translation pipeline stage (`'lower'` or `'emit'`) that refused. */
  readonly stage: 'lower' | 'emit';
  /** Negative `lt_res_t` status code returned by Latimer. */
  readonly rc: number;
  /** Structured refusal records from `spec/why/codes.spec`. */
  readonly why: readonly WhyRecord[];
  /** Booth-compatible formatted abend dump (`lt_abd`). */
  readonly abendDump: string;
}

/** SASS (`lt_sasm`) or AMDGCN (`lt_gasm`) assembler line syntax error. */
export interface AssemblerSyntaxError {
  /** Discriminant tag identifying an assembler syntax error. */
  readonly kind: 'AssemblerSyntaxError';
  /** Guest assembler ISA (`'sass'` or `'gcn'`). */
  readonly isa: 'sass' | 'gcn';
  /** 1-based source line number that failed to assemble. */
  readonly line: number;
  /** Raw source text of the offending assembly line. */
  readonly source: string;
  /** Structured refusal records explaining why assembly stopped. */
  readonly why: readonly WhyRecord[];
}

/** Kernel execution trap, out-of-bounds memory fence hit, or invalid launch. */
export interface ExecutionError {
  /** Discriminant tag identifying a kernel execution failure. */
  readonly kind: 'ExecutionError';
  /** Negative `lt_res_t` status code returned by `lt_ivrun`. */
  readonly rc: number;
  /** Whether execution halted due to an out-of-bounds memory fence violation. */
  readonly wildFence: boolean;
  /** Linear lane index that triggered the trap or fence stop. */
  readonly lane: number;
  /** Lingua IR instruction index where execution stopped. */
  readonly op: number;
  /** Structured refusal records recorded during execution. */
  readonly why: readonly WhyRecord[];
  /** Booth-compatible abend dump captured at the fault point. */
  readonly abendDump: string;
}

/** Malformed worker RPC payload, cancelled request, or unsupported Worker API. */
export interface WorkerProtocolError {
  /** Discriminant tag identifying a worker RPC or lifecycle error. */
  readonly kind: 'WorkerProtocolError';
  /** Correlated request identifier (`0` when unassociated). */
  readonly requestId: number;
  /** Categorized protocol failure reason. */
  readonly reason: 'unsupported' | 'cancelled' | 'malformed' | 'json';
  /** Human-readable explanation of the worker error. */
  readonly detail: string;
}

/** Missing required HTML landmark or control element when mounting the UI. */
export interface DomMountError {
  /** Discriminant tag identifying a missing DOM mount element. */
  readonly kind: 'DomMountError';
  /** CSS selector of the missing required element. */
  readonly selector: string;
}

/** Malformed or oversized `#...` URL permalink hash payload. */
export interface UrlStateDecodeError {
  /** Discriminant tag identifying a URL hash decode error. */
  readonly kind: 'UrlStateDecodeError';
  /** Human-readable reason explaining why the hash was rejected. */
  readonly detail: string;
}

/** Browser file upload read failure or oversized payload. */
export interface FileReadError {
  /** Discriminant tag identifying a file upload read failure. */
  readonly kind: 'FileReadError';
  /** Name of the uploaded file that failed to read. */
  readonly fileName: string;
  /** Underlying I/O error detail string. */
  readonly detail: string;
}

/** Single exhaustive discriminated-union error type across the web workbench. */
export type LatimerWebError =
  | WasmLoadError
  | WasmTrapError
  | ArenaCapacityError
  | ContainerDecodeError
  | TranslationRefusedError
  | AssemblerSyntaxError
  | ExecutionError
  | WorkerProtocolError
  | DomMountError
  | UrlStateDecodeError
  | FileReadError;

/** Successful `Result` branch carrying `value`. */
export interface OkResult<T> {
  /** Discriminant flag (`true` on success). */
  readonly ok: true;
  /** Unwrapped success payload. */
  readonly value: T;
}

/** Failed `Result` branch carrying typed `error`. */
export interface ErrResult<E> {
  /** Discriminant flag (`false` on failure). */
  readonly ok: false;
  /** Typed failure value. */
  readonly error: E;
}

/** Total result union banning unchecked `unwrap()` calls. */
export type Result<T, E = LatimerWebError> = OkResult<T> | ErrResult<E>;

/**
 * Construct a successful `Result` wrapping `value`.
 *
 * @param value Resolved value.
 * @returns `OkResult<T>` wrapper.
 */
export function ok<T>(value: T): Result<T, never> {
  return { ok: true, value };
}

/**
 * Construct a failed `Result` wrapping `error`.
 *
 * @param error Typed error value.
 * @returns `ErrResult<E>` wrapper.
 */
export function err<E = LatimerWebError>(error: E): Result<never, E> {
  return { ok: false, error };
}

/**
 * Transform the `ok` value of `res` using `fn`, leaving `err` untouched.
 *
 * @param res Input `Result`.
 * @param fn Pure mapping function applied when `res.ok` is `true`.
 * @returns Mapped `Result<U, E>`.
 */
export function mapResult<T, U, E>(res: Result<T, E>, fn: (value: T) => U): Result<U, E> {
  if (!res.ok) {
    return res;
  }
  return ok(fn(res.value));
}

/**
 * Chain a fallible computation `fn` onto `res`.
 *
 * @param res Input `Result`.
 * @param fn Continuation returning `Result<U, E>` when `res.ok` is `true`.
 * @returns Chained `Result<U, E>`.
 */
export function andThenResult<T, U, E>(
  res: Result<T, E>,
  fn: (value: T) => Result<U, E>,
): Result<U, E> {
  if (!res.ok) {
    return res;
  }
  return fn(res.value);
}

/**
 * Format an unknown caught value (`Error` or non-Error primitive) into a clean message string.
 *
 * @param cause Unknown caught exception value.
 * @returns Extracted message string.
 */
export function errorDetailFromUnknown(cause: unknown): string {
  return cause instanceof Error ? cause.message : String(cause);
}

/**
 * Safely parse a JSON string into `Result<unknown, LatimerWebError>` without throwing.
 *
 * This is the sole permitted `JSON.parse` boundary in `web/src/`, enforced by
 * `tools/webchk.mjs`.
 *
 * @param raw UTF-8 JSON text to parse.
 * @returns Parsed JSON value on success, or `WorkerProtocolError` on syntax error.
 */
export function parseJsonSafe(raw: string): Result<unknown, LatimerWebError> {
  try {
    const parsed: unknown = JSON.parse(raw);
    return ok(parsed);
  } catch (cause: unknown) {
    return err({
      kind: 'WorkerProtocolError',
      requestId: 0,
      reason: 'json',
      detail: errorDetailFromUnknown(cause),
    });
  }
}

/**
 * Format any `LatimerWebError` variant into a concise, human-readable message
 * suitable for ARIA alert announcements and diagnostic banners.
 *
 * @param error Exhaustive `LatimerWebError` instance.
 * @returns Concise diagnostic summary string.
 */
export function formatLatimerError(error: LatimerWebError): string {
  switch (error.kind) {
    case 'WasmLoadError':
      return `WebAssembly load failed (${error.stage}): ${error.detail}`;
    case 'WasmTrapError':
      return error.panicMessage !== ''
        ? `WebAssembly trap (${error.panicMessage}): ${error.detail}`
        : `WebAssembly trap: ${error.detail}`;
    case 'ArenaCapacityError':
      return `Input size (${error.byteLength} bytes) exceeds Wasm arena limit (${error.maxCapacity} bytes).`;
    case 'ContainerDecodeError': {
      const first = error.why[0];
      return first !== undefined
        ? `Container refused [${first.name}]: ${first.text}`
        : `Container decode failed (rc=${error.rc}): ${error.detail}`;
    }
    case 'TranslationRefusedError': {
      const first = error.why[0];
      return first !== undefined
        ? `Refused during ${error.stage} [${first.name} #${first.code}] at +${first.at}: ${first.text}`
        : `Translation refused during ${error.stage} (rc=${error.rc}).`;
    }
    case 'AssemblerSyntaxError':
      return `${error.isa.toUpperCase()} assembler error on line ${error.line}: "${error.source}"`;
    case 'ExecutionError':
      return error.wildFence
        ? `Memory fence caught out-of-bounds access on lane ${error.lane} at IR op #${error.op}.`
        : `Kernel execution halted (rc=${error.rc}) on lane ${error.lane} at IR op #${error.op}.`;
    case 'WorkerProtocolError':
      return `Worker ${error.reason} error (req #${error.requestId}): ${error.detail}`;
    case 'DomMountError':
      return `Missing required workbench DOM element: ${error.selector}`;
    case 'UrlStateDecodeError':
      return `Invalid shareable URL hash: ${error.detail}`;
    case 'FileReadError':
      return `Could not read "${error.fileName}": ${error.detail}`;
  }
}
