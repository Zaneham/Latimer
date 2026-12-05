/**
 * @file Reactive, immutable state container for the Latimer web workbench.
 * @module state
 */

import type { LatimerWebError } from './error.js';
import { DEFAULT_PREFERENCES } from './url-state.js';
import type {
  ContainerInspection,
  ExecutionReport,
  FatbinMember,
  GuestInputMode,
  GuestSubTab,
  HostBackendId,
  HostSubTab,
  LaunchConfig,
  MobilePaneTab,
  OptCatalogue,
  RoundTripReport,
  RunnerSubTab,
  SampleEntry,
  SlotFormat,
  TranslationBundle,
  UiPreferences,
  WhyCatalogue,
  WhyRecord,
} from './types.js';

/** Complete immutable snapshot of the Latimer workbench UI state. */
export interface WorkbenchState {
  /** Loaded `LT_VERSION` string from `latimer.wasm`. */
  readonly version: string;
  /** Whether the WebAssembly worker has completed initialization. */
  readonly ready: boolean;
  /** Whether an asynchronous translation or run is currently in flight. */
  readonly busy: boolean;
  /** Staged sample kernel manifest entries from `samples.json`. */
  readonly samples: readonly SampleEntry[];
  /** Loaded `spec/cfg/flags.spec` optimisation levels, switches, and knobs. */
  readonly optCatalogue: OptCatalogue | null;
  /** Loaded `spec/why/codes.spec` refusal definitions and provenance rows. */
  readonly whyCatalogue: WhyCatalogue | null;
  /** Active sample identifier (or `''` when editing custom/uploaded input). */
  readonly selectedSampleId: string;
  /** Display filename of the active input buffer. */
  readonly fileName: string;
  /** Raw binary bytes when `isBinaryInput` is `true`. */
  readonly inputBytes: Uint8Array;
  /** Whether the active guest payload is binary (ELF64/fatbin) vs editable text. */
  readonly isBinaryInput: boolean;
  /** Editable guest source text when `isBinaryInput` is `false`. */
  readonly sourceText: string;
  /** Selected guest input mode (`auto`, `ptx`, `sass-asm`, `gcn-asm`, `ttx-hex`). */
  readonly inputMode: GuestInputMode;
  /** Selected kernel entrypoint ordinal within multi-kernel containers. */
  readonly kernelIndex: number;
  /** Active `LT_OPT` specification string passed to `lt_cfset`. */
  readonly optSpec: string;
  /** Primary target host backend identifier. */
  readonly host: HostBackendId;
  /** Optional subtarget ordinal for the primary host backend. */
  readonly hostSubtarget: number;
  /** Whether side-by-side Compare Two Hosts mode is enabled. */
  readonly compareEnabled: boolean;
  /** Secondary comparison host backend identifier. */
  readonly compareHost: HostBackendId;
  /** Inspected ELF64/PTX/Tensix container metadata, if available. */
  readonly container: ContainerInspection | null;
  /** Embedded cubin/PTX members when an NVIDIA fatbin archive is loaded. */
  readonly fatbinMembers: readonly FatbinMember[];
  /** Latest assembler round-trip bit-diff verification report, if applicable. */
  readonly roundTrip: RoundTripReport | null;
  /** Latest lowered Lingua IR and emitted host bundle. */
  readonly translation: TranslationBundle | null;
  /** Active Lingua IR opcode class filter (`'all'` or `op.cls`). */
  readonly irFilterClass: string;
  /** Search substring filtering the Lingua IR instruction list. */
  readonly irSearchQuery: string;
  /** Selected 1-based guest source line for cross-pane provenance highlighting. */
  readonly selectedGuestLine: number | null;
  /** Selected 0-based Lingua IR instruction index for provenance highlighting. */
  readonly selectedIrIndex: number | null;
  /** Kernel launch grid/lane dimensions, seed mode, trace mask, and overrides. */
  readonly launch: LaunchConfig;
  /** Latest `lt_ivm` execution or single-step report. */
  readonly execution: ExecutionReport | null;
  /** Low 32-bit SSA slot words from the preceding debugger step for write-delta highlighting. */
  readonly previousSlotsLo: readonly number[];
  /** High 32-bit SSA slot words from the preceding debugger step for write-delta highlighting. */
  readonly previousSlotsHi: readonly number[];
  /** Linear lane index currently inspected in the SSA slot table. */
  readonly selectedLane: number;
  /** Active display format for SSA value slots (`hex`, `u32`, `i32`, `u64`, `f32`, `f64`). */
  readonly slotFormat: SlotFormat;
  /** Cumulative single-step budget during interactive debugging. */
  readonly stepBudget: number;
  /** Optional Lingua IR instruction index breakpoint. */
  readonly breakpointOp: number | null;
  /** Pinned 16-hex-digit 64-bit FNV-1a digest for cross-vendor comparison. */
  readonly pinnedDigest: string;
  /** Source label associated with `pinnedDigest`. */
  readonly pinnedLabel: string;
  /** Active structured error when the most recent operation failed or refused. */
  readonly activeError: LatimerWebError | null;
  /** Active `lt_why` refusal records from the most recent refusal. */
  readonly whyRecords: readonly WhyRecord[];
  /** Formatted Booth-compatible abend dump string. */
  readonly abendDump: string;
  /** Active sub-tab in the Guest Input pane. */
  readonly guestTab: GuestSubTab;
  /** Active sub-tab in the Host Output pane. */
  readonly hostTab: HostSubTab;
  /** Active sub-tab in the bottom Runner & Diagnostics drawer. */
  readonly runnerTab: RunnerSubTab;
  /** Active primary pane tab on narrow/mobile viewports. */
  readonly mobileTab: MobilePaneTab;
  /** Whether the bottom Runner & Diagnostics drawer is collapsed. */
  readonly runnerCollapsed: boolean;
  /** Persisted visual and layout preferences. */
  readonly prefs: UiPreferences;
}

/** Listener callback invoked whenever `WorkbenchStore` transitions to a new state. */
export type StateListener = (state: WorkbenchState) => void;

/**
 * Create the initial clean `WorkbenchState` prior to Wasm worker initialization.
 *
 * @returns Default `WorkbenchState` snapshot.
 */
export function createInitialState(): WorkbenchState {
  return {
    version: '0.1.0',
    ready: false,
    busy: false,
    samples: [],
    optCatalogue: null,
    whyCatalogue: null,
    selectedSampleId: 'tri_vadd.ptx',
    fileName: 'tri_vadd.ptx',
    inputBytes: new Uint8Array(0),
    isBinaryInput: false,
    sourceText: '',
    inputMode: 'auto',
    kernelIndex: 0,
    optSpec: '0',
    host: 'x86-64',
    hostSubtarget: 0,
    compareEnabled: false,
    compareHost: 'amd',
    container: null,
    fatbinMembers: [],
    roundTrip: null,
    translation: null,
    irFilterClass: 'all',
    irSearchQuery: '',
    selectedGuestLine: null,
    selectedIrIndex: null,
    launch: {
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
    execution: null,
    previousSlotsLo: [],
    previousSlotsHi: [],
    selectedLane: 0,
    slotFormat: 'hex',
    stepBudget: 0,
    breakpointOp: null,
    pinnedDigest: '',
    pinnedLabel: '',
    activeError: null,
    whyRecords: [],
    abendDump: '',
    guestTab: 'source',
    hostTab: 'code',
    runnerTab: 'runner',
    mobileTab: 'guest',
    runnerCollapsed: false,
    prefs: DEFAULT_PREFERENCES,
  };
}

/** Deterministic observable store holding the current `WorkbenchState`. */
export class WorkbenchStore {
  /** Current immutable state snapshot. */
  private current: WorkbenchState;
  /** Registered subscriber callbacks notified on `patch()`. */
  private readonly listeners: Set<StateListener>;

  /**
   * Initialize the store with an optional starting state.
   *
   * @param initial Initial `WorkbenchState` snapshot.
   */
  public constructor(initial: WorkbenchState = createInitialState()) {
    this.current = initial;
    this.listeners = new Set();
  }

  /**
   * Read the current immutable state snapshot.
   *
   * @returns Current `WorkbenchState`.
   */
  public getState(): WorkbenchState {
    return this.current;
  }

  /**
   * Apply a partial update to the store and notify all active subscribers.
   *
   * @param patch Partial `WorkbenchState` fields to merge.
   */
  public patch(patch: Partial<WorkbenchState>): void {
    this.current = { ...this.current, ...patch };
    for (const listener of this.listeners) {
      listener(this.current);
    }
  }

  /**
   * Subscribe to state updates, returning an unsubscribe callback.
   *
   * @param listener Callback invoked on each `patch()`.
   * @returns Disposer function removing `listener`.
   */
  public subscribe(listener: StateListener): () => void {
    this.listeners.add(listener);
    return () => {
      this.listeners.delete(listener);
    };
  }
}
