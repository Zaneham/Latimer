/**
 * @file Serializable discriminated-union RPC protocol between the UI thread and Web Worker.
 * @module worker/protocol
 */

import type { LatimerWebError } from '../error.js';
import type {
  ContainerInspection,
  ExecutionReport,
  FatbinMember,
  GuestInputMode,
  HostBackendId,
  LatimerVersionInfo,
  LaunchConfig,
  OptCatalogue,
  RoundTripReport,
  TranslationBundle,
  WhyCatalogue,
} from '../types.js';

/** Protocol schema version for UI <-> Web Worker RPC messages. */
export const WORKER_PROTOCOL_VERSION = 1;

/** Initialize `latimer.wasm` and return build version, `LT_OPT`, and `why` catalogues. */
export interface InitWorkerRequest {
  /** Request discriminant (`'init'`). */
  readonly kind: 'init';
  /** Monotonic correlation ID. */
  readonly requestId: number;
  /** URL to `latimer.wasm`. */
  readonly wasmUrl: string;
}

/** Inspect an ELF64 container, PTX module, raw Tensix stream, or fatbin payload. */
export interface InspectContainerRequest {
  /** Request discriminant (`'inspectContainer'`). */
  readonly kind: 'inspectContainer';
  /** Monotonic correlation ID. */
  readonly requestId: number;
  /** Raw container or source bytes. */
  readonly bytes: Uint8Array;
  /** Active guest input mode hint. */
  readonly mode: GuestInputMode;
}

/** Unpack a single member from an NVIDIA fatbin archive. */
export interface ExtractFatbinRequest {
  /** Request discriminant (`'extractFatbin'`). */
  readonly kind: 'extractFatbin';
  /** Monotonic correlation ID. */
  readonly requestId: number;
  /** Raw fatbin container bytes. */
  readonly bytes: Uint8Array;
  /** Zero-based embedded member index to extract. */
  readonly memberIndex: number;
}

/** Assemble or disassemble SASS / AMDGCN instructions and run round-trip verification. */
export interface AssembleRequest {
  /** Request discriminant (`'assemble'`). */
  readonly kind: 'assemble';
  /** Monotonic correlation ID. */
  readonly requestId: number;
  /** Target guest assembler ISA (`'sass'` or `'gcn'`). */
  readonly isa: 'sass' | 'gcn';
  /** Newline-separated assembly text. */
  readonly source: string;
  /** Target SM or GFX ordinal (`0` selects default). */
  readonly target: number;
}

/** Translate guest input into Lingua IR (with `LT_OPT`) and emit primary + optional comparison host. */
export interface TranslateWorkerRequest {
  /** Request discriminant (`'translate'`). */
  readonly kind: 'translate';
  /** Monotonic correlation ID. */
  readonly requestId: number;
  /** Raw binary input bytes when `isBinary` is `true`. */
  readonly bytes: Uint8Array;
  /** UTF-8 guest source text when `isBinary` is `false`. */
  readonly sourceText: string;
  /** Whether input is binary container data vs editable text. */
  readonly isBinary: boolean;
  /** Guest input mode selector. */
  readonly mode: GuestInputMode;
  /** Kernel entrypoint index within container. */
  readonly kernelIndex: number;
  /** `LT_OPT` specification string. */
  readonly optSpec: string;
  /** Primary target host backend ID. */
  readonly host: HostBackendId;
  /** Subtarget ordinal for primary host backend. */
  readonly hostSubtarget: number;
  /** Optional secondary comparison host backend ID. */
  readonly compareHost: HostBackendId | null;
}

/** Execute or single-step the lowered Lingua block via `lt_ivm` + `lt_dbg` + `lt_obs`. */
export interface ExecuteWorkerRequest {
  /** Request discriminant (`'execute'`). */
  readonly kind: 'execute';
  /** Monotonic correlation ID. */
  readonly requestId: number;
  /** Bounded grid/lane dimensions, seed mode, trace classes, and arg overrides. */
  readonly launch: LaunchConfig;
  /** Step budget (`< 0` runs whole kernel). */
  readonly budget: number;
  /** Breakpoint IR op index (`< 0` disables). */
  readonly breakpointOp: number;
  /** Lane index to sample SSA slots for. */
  readonly inspectLane: number;
  /** Total SSA value slot count in the lowered block. */
  readonly nval: number;
}

/** Read SSA value slots and active wave mask for another lane without re-running. */
export interface InspectLaneWorkerRequest {
  /** Request discriminant (`'inspectLane'`). */
  readonly kind: 'inspectLane';
  /** Monotonic correlation ID. */
  readonly requestId: number;
  /** Linear lane index to inspect. */
  readonly lane: number;
  /** Total SSA value slot count in the lowered block. */
  readonly nval: number;
}

/** Reset static arenas inside the Wasm instance. */
export interface ResetWorkerRequest {
  /** Request discriminant (`'reset'`). */
  readonly kind: 'reset';
  /** Monotonic correlation ID. */
  readonly requestId: number;
}

/** Discriminated union of all requests sent from `WorkerClient` to `latimer.worker.ts`. */
export type WorkerRequest =
  | InitWorkerRequest
  | InspectContainerRequest
  | ExtractFatbinRequest
  | AssembleRequest
  | TranslateWorkerRequest
  | ExecuteWorkerRequest
  | InspectLaneWorkerRequest
  | ResetWorkerRequest;

/** Payload returned on successful `init` response. */
export interface InitPayload {
  /** Build version and supported guests/hosts metadata. */
  readonly version: LatimerVersionInfo;
  /** `spec/cfg/flags.spec` optimisation catalogue. */
  readonly opts: OptCatalogue;
  /** `spec/why/codes.spec` refusal and provenance catalogue. */
  readonly whys: WhyCatalogue;
}

/** Payload returned on successful `inspectContainer` response. */
export interface InspectPayload {
  /** Parsed ELF64/PTX/Tensix container summary, or `null` when fatbin. */
  readonly container: ContainerInspection | null;
  /** Embedded fatbin members when input is an NVIDIA fatbin archive. */
  readonly fatbinMembers: readonly FatbinMember[];
}

/** Payload returned on successful `assemble` response. */
export interface AssemblePayload {
  /** Assembled machine instruction bytes. */
  readonly bytes: Uint8Array;
  /** Formatted assembly + hex word listing. */
  readonly listing: string;
  /** Round-trip decode/print/reassemble verification summary. */
  readonly roundTrip: RoundTripReport;
}

/** Payload returned on successful `translate` response. */
export interface TranslatePayload {
  /** Lowered Lingua IR block and emitted primary/comparison host outputs. */
  readonly bundle: TranslationBundle;
  /** Optional round-trip verification report when input is SASS/AMDGCN assembly. */
  readonly roundTrip: RoundTripReport | null;
}

/** Payload returned on successful `inspectLane` response. */
export interface LaneSnapshotPayload {
  /** Low 32 bits of the 64-lane wave active execution mask. */
  readonly activeMaskLo: number;
  /** High 32 bits of the 64-lane wave active execution mask. */
  readonly activeMaskHi: number;
  /** Low 32-bit words of per-slot SSA values for the inspected lane. */
  readonly laneSlotsLo: readonly number[];
  /** High 32-bit words of per-slot SSA values for the inspected lane. */
  readonly laneSlotsHi: readonly number[];
}

/** Discriminated union of all responses posted from `latimer.worker.ts` back to `WorkerClient`. */
export type WorkerResponse =
  | { readonly kind: 'init'; readonly requestId: number; readonly ok: true; readonly value: InitPayload }
  | { readonly kind: 'inspectContainer'; readonly requestId: number; readonly ok: true; readonly value: InspectPayload }
  | { readonly kind: 'extractFatbin'; readonly requestId: number; readonly ok: true; readonly value: Uint8Array }
  | { readonly kind: 'assemble'; readonly requestId: number; readonly ok: true; readonly value: AssemblePayload }
  | { readonly kind: 'translate'; readonly requestId: number; readonly ok: true; readonly value: TranslatePayload }
  | { readonly kind: 'execute'; readonly requestId: number; readonly ok: true; readonly value: ExecutionReport }
  | { readonly kind: 'inspectLane'; readonly requestId: number; readonly ok: true; readonly value: LaneSnapshotPayload }
  | { readonly kind: 'reset'; readonly requestId: number; readonly ok: true; readonly value: null }
  | { readonly kind: 'error'; readonly requestId: number; readonly ok: false; readonly error: LatimerWebError };
