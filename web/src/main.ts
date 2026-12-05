/**
 * @file Main browser entrypoint mounting and coordinating the zero-framework Latimer Web Workbench.
 * @module main
 */

import {
  LiveAnnouncer,
  ModalController,
  bindAccessibleSplitter,
  bindAriaTablist,
} from './a11y/widgets.js';
import { err, errorDetailFromUnknown, formatLatimerError, ok, parseJsonSafe } from './error.js';
import type { LatimerWebError, Result } from './error.js';
import { SyntaxHighlighter, guestToHighlightLanguage } from './highlight/index.js';
import { WorkbenchStore, createInitialState } from './state.js';
import type {
  GuestInputMode,
  GuestSubTab,
  HostBackendId,
  HostSubTab,
  MobilePaneTab,
  RunnerSubTab,
  SampleEntry,
  SeedMode,
  SlotFormat,
  ThemeMode,
  WhyRecord,
} from './types.js';
import { CodeEditorController } from './ui/code-editor.js';
import {
  detectUploadedFormat,
  populateKernelSelect,
  populateSampleSelect,
  renderElfInspector,
  renderFatbinInspector,
  renderRoundTripBadge,
} from './ui/guest-pane.js';
import { renderHostPane } from './ui/host-pane.js';
import { renderIrPane, renderOptControls } from './ui/ir-pane.js';
import {
  parseArgOverrides,
  renderExecutionSummary,
  renderLaneInspector,
  renderMemoryDiffTable,
  renderObsTrace,
} from './ui/runner-drawer.js';
import { renderRefusalCatalogue, renderWhyPanel } from './ui/why-panel.js';
import {
  decodeUrlState,
  encodeUrlState,
  loadPreferences,
  savePreferences,
} from './url-state.js';
import type { StorageLike } from './url-state.js';
import { LatimerWorkerClient } from './worker/client.js';

/** Host environment dependencies injectable into `mountWorkbench` for 100% deterministic testing. */
export interface WorkbenchEnv {
  /** Root HTML `Document` containing the workbench shell. */
  readonly doc: Document;
  /** Asynchronous Web Worker client bound to `latimer.wasm`. */
  readonly client: LatimerWorkerClient;
  /** Optional `localStorage`-compatible preference store. */
  readonly storage: StorageLike | null;
  /** HTTP `fetch` adapter used to load `samples.json` and sample artefacts. */
  readonly fetchImpl: typeof fetch;
  /** Getter reading `window.location.hash`. */
  readonly getLocationHash: () => string;
  /** Setter updating `window.location.hash` via `history.replaceState`. */
  readonly setLocationHash: (hash: string) => void;
  /** Clipboard writer returning `true` when copied cleanly. */
  readonly copyText: (text: string) => Promise<boolean>;
  /** Binary file downloader saving `bytes` as `fileName`. */
  readonly downloadBytes: (fileName: string, bytes: Uint8Array) => void;
}

/** Mounted workbench controller handle returned by `mountWorkbench`. */
export interface MountedWorkbench {
  /** Observable UI state store. */
  readonly store: WorkbenchStore;
  /** Re-run translation on the current guest input immediately. */
  translateNow(): Promise<void>;
  /**
   * Execute or step the lowered kernel via `lt_ivm`.
   *
   * @param budget Step budget (`< 0` runs full kernel).
   * @param breakpointOp Breakpoint IR op index (`< 0` disables).
   */
  runKernel(budget: number, breakpointOp: number): Promise<void>;
  /**
   * Fetch and load a curated sample kernel by ID.
   *
   * @param sampleId Sample identifier from `samples.json`.
   */
  loadSampleById(sampleId: string): Promise<void>;
  /**
   * Load raw uploaded container or source bytes into the workbench.
   *
   * @param fileName Uploaded filename.
   * @param bytes Raw payload bytes.
   */
  loadUploadedBytes(fileName: string, bytes: Uint8Array): Promise<void>;
  /** Unsubscribe listeners, clear timers, and terminate the Web Worker. */
  dispose(): void;
}

/**
 * Look up a required element by ID inside `doc`, returning `DomMountError` if absent.
 *
 * @param doc Owning `Document`.
 * @param id Element ID without `#`.
 * @returns Found `HTMLElement` cast to `T` or `DomMountError`.
 */
export function requireElement<T extends HTMLElement>(doc: Document, id: string): Result<T> {
  const el = doc.getElementById(id);
  if (el === null) {
    return err({ kind: 'DomMountError', selector: `#${id}` });
  }
  return ok(el as T);
}

/**
 * Parse a decimal integer string, returning `fallback` when empty or NaN/0.
 *
 * @param raw Raw input string.
 * @param fallback Fallback integer when parsed result is non-finite or zero.
 * @returns Parsed integer or `fallback`.
 */
function parseIntOr(raw: string, fallback: number): number {
  const n = Number.parseInt(raw, 10);
  return Number.isFinite(n) && n !== 0 ? n : fallback;
}

/**
 * Extract refusal records and optional abend dump from a `LatimerWebError`.
 *
 * @param error Typed `LatimerWebError`.
 * @returns `{ records, abend }` pair.
 */
export function extractRefusalDetails(
  error: LatimerWebError,
): { readonly records: readonly WhyRecord[]; readonly abend: string } {
  switch (error.kind) {
    case 'TranslationRefusedError':
    case 'ExecutionError':
      return { records: error.why, abend: error.abendDump };
    case 'ContainerDecodeError':
    case 'AssemblerSyntaxError':
      return { records: error.why, abend: '' };
    default:
      return { records: [], abend: '' };
  }
}

/**
 * Mount the Latimer Web Workbench onto `env.doc` and initialize `latimer.wasm`.
 *
 * @param env Browser or test host environment adapters.
 * @returns `MountedWorkbench` controller or `DomMountError`.
 */
export async function mountWorkbench(env: WorkbenchEnv): Promise<Result<MountedWorkbench>> {
  const { doc, client } = env;
  const requiredIds = [
    'app-shell',
    'workbench-main',
    'live-status',
    'live-alert',
    'guest-editor-textarea',
    'guest-backdrop-pre',
    'guest-backdrop-code',
    'guest-gutter',
    'btn-tab-mode',
  ] as const;
  for (const id of requiredIds) {
    const check = requireElement<HTMLElement>(doc, id);
    if (!check.ok) return check;
  }

  const getEl = <T extends HTMLElement>(id: string): T => doc.getElementById(id) as T;
  const shell = getEl('app-shell');
  const mainGrid = getEl('workbench-main');
  const announcer = new LiveAnnouncer(getEl('live-status'), getEl('live-alert'));
  const highlighter = new SyntaxHighlighter();

  const prefs = loadPreferences(env.storage);
  const rawHash = env.getLocationHash();
  const urlDecoded = decodeUrlState(rawHash);
  const initial = createInitialState();
  const store = new WorkbenchStore(
    urlDecoded.ok
      ? {
          ...initial,
          prefs: {
            ...prefs,
            theme: rawHash.includes('t=') ? urlDecoded.value.theme : prefs.theme,
          },
          selectedSampleId: urlDecoded.value.sampleId,
          sourceText: urlDecoded.value.inlineSource,
          inputMode: urlDecoded.value.mode,
          host: urlDecoded.value.host,
          compareEnabled: urlDecoded.value.compareHost !== '',
          compareHost:
            urlDecoded.value.compareHost !== '' ? urlDecoded.value.compareHost : initial.compareHost,
          optSpec: urlDecoded.value.optSpec,
          mobileTab: urlDecoded.value.activeTab,
          launch: { ...initial.launch, lx: urlDecoded.value.lanes },
        }
      : { ...initial, prefs },
  );
  const sampleSelect = getEl<HTMLSelectElement>('sample-select');
  const fileUpload = getEl<HTMLInputElement>('file-upload-input');
  const btnTranslate = getEl<HTMLButtonElement>('btn-translate');
  const btnRun = getEl<HTMLButtonElement>('btn-run');
  const btnOptDrawer = getEl<HTMLButtonElement>('btn-opt-drawer');
  const btnCatalogue = getEl<HTMLButtonElement>('btn-catalogue');
  const themeSelect = getEl<HTMLSelectElement>('theme-select');
  const fontScaleSelect = getEl<HTMLSelectElement>('font-scale-select');
  const btnShareUrl = getEl<HTMLButtonElement>('btn-share-url');
  const btnShortcuts = getEl<HTMLButtonElement>('btn-shortcuts');

  const guestModeSelect = getEl<HTMLSelectElement>('guest-mode-select');
  const kernelSelect = getEl<HTMLSelectElement>('kernel-select');
  const autoToggle = getEl<HTMLInputElement>('auto-translate-toggle');
  const guestBadge = getEl<HTMLElement>('guest-format-badge');
  const roundTripBadge = getEl<HTMLElement>('roundtrip-badge');

  const hostSelect = getEl<HTMLSelectElement>('host-select');
  const compareToggle = getEl<HTMLInputElement>('compare-host-toggle');
  const comparePair = getEl<HTMLElement>('compare-host-pair');
  const compareHostSelect = getEl<HTMLSelectElement>('compare-host-select');
  const btnCopyIr = getEl<HTMLButtonElement>('btn-copy-ir');
  const btnCopyHost = getEl<HTMLButtonElement>('btn-copy-host');
  const btnDownloadHost = getEl<HTMLButtonElement>('btn-download-host');

  const irClassFilter = getEl<HTMLSelectElement>('ir-class-filter');
  const irSearchInput = getEl<HTMLInputElement>('ir-search-input');

  const gridXInput = getEl<HTMLInputElement>('grid-x-input');
  const lanesXInput = getEl<HTMLInputElement>('lanes-x-input');
  const seedSelect = getEl<HTMLSelectElement>('seed-mode-select');
  const argInput = getEl<HTMLInputElement>('arg-overrides-input');
  const btnExecAll = getEl<HTMLButtonElement>('btn-exec-all');
  const btnStep1 = getEl<HTMLButtonElement>('btn-step-1');
  const btnStep16 = getEl<HTMLButtonElement>('btn-step-16');
  const bpInput = getEl<HTMLInputElement>('breakpoint-op-input');
  const btnRunToBp = getEl<HTMLButtonElement>('btn-run-to-bp');
  const btnResetDbg = getEl<HTMLButtonElement>('btn-reset-dbg');
  const btnPinDigest = getEl<HTMLButtonElement>('btn-pin-digest');
  const btnToggleRunner = getEl<HTMLButtonElement>('btn-toggle-runner');
  const inspectLaneInput = getEl<HTMLInputElement>('inspect-lane-input');
  const slotFormatSelect = getEl<HTMLSelectElement>('slot-format-select');

  const btnJumpRefusal = getEl<HTMLButtonElement>('btn-jump-refusal');
  const btnViewAbend = getEl<HTMLButtonElement>('btn-view-abend');
  const btnCopyAbend = getEl<HTMLButtonElement>('btn-copy-abend');
  const btnDownloadAbend = getEl<HTMLButtonElement>('btn-download-abend');

  let debounceTimer: ReturnType<typeof setTimeout> | null = null;

  const applyThemeAndPrefs = (): void => {
    const st = store.getState();
    doc.documentElement.setAttribute('data-theme', st.prefs.theme);
    doc.documentElement.style.setProperty(
      '--code-font-scale',
      String(st.prefs.fontScalePercent / 100),
    );
    doc.documentElement.style.setProperty('--guest-col', `${st.prefs.guestSplitPercent}%`);
    doc.documentElement.style.setProperty('--ir-col', `${st.prefs.irSplitPercent}%`);
    themeSelect.value = st.prefs.theme;
    fontScaleSelect.value = String(st.prefs.fontScalePercent);
    autoToggle.checked = st.prefs.autoTranslate;
    savePreferences(env.storage, st.prefs);
  };

  const editor = new CodeEditorController({
    doc,
    textarea: getEl<HTMLTextAreaElement>('guest-editor-textarea'),
    backdropPre: getEl('guest-backdrop-pre'),
    backdropCode: getEl('guest-backdrop-code'),
    gutter: getEl('guest-gutter'),
    tabModeBtn: getEl('btn-tab-mode'),
    highlighter,
    callbacks: {
      onChange: (nextText: string): void => {
        store.patch({ isBinaryInput: false, sourceText: nextText, selectedSampleId: '' });
        if (store.getState().prefs.autoTranslate) {
          if (debounceTimer !== null) clearTimeout(debounceTimer);
          debounceTimer = setTimeout(() => {
            void translateNow();
          }, 180);
        }
      },
      onSubmitShortcut: (): void => {
        void translateNow();
      },
      onToggleTabMode: (indent: boolean): void => {
        const cur = store.getState().prefs;
        store.patch({ prefs: { ...cur, tabIndentMode: indent } });
        savePreferences(env.storage, store.getState().prefs);
      },
      onCursorLineChange: (lineNumber: number): void => {
        store.patch({ selectedGuestLine: lineNumber, selectedIrIndex: null });
      },
    },
  });
  editor.setTabIndentMode(store.getState().prefs.tabIndentMode);

  // Bind WAI-ARIA Tablists
  const activateMobileTab = bindAriaTablist(doc, getEl('mobile-tablist'), (tabId) => {
    store.patch({ mobileTab: tabId as MobilePaneTab });
  });
  const activateGuestTab = bindAriaTablist(doc, getEl('guest-tablist'), (tabId) => {
    store.patch({ guestTab: tabId as GuestSubTab });
  });
  bindAriaTablist(doc, getEl('host-tablist'), (tabId) => {
    store.patch({ hostTab: tabId as HostSubTab });
  });
  const activateRunnerTab = bindAriaTablist(doc, getEl('runner-tablist'), (tabId) => {
    store.patch({ runnerTab: tabId as RunnerSubTab });
  });

  // Bind Accessible Splitters
  bindAccessibleSplitter(getEl('splitter-guest-ir'), {
    min: 15,
    max: 70,
    initial: store.getState().prefs.guestSplitPercent,
    orientation: 'vertical',
    onChange: (pct) => {
      const p = store.getState().prefs;
      store.patch({ prefs: { ...p, guestSplitPercent: pct } });
      applyThemeAndPrefs();
    },
  });
  bindAccessibleSplitter(getEl('splitter-ir-host'), {
    min: 15,
    max: 70,
    initial: store.getState().prefs.irSplitPercent,
    orientation: 'vertical',
    onChange: (pct) => {
      const p = store.getState().prefs;
      store.patch({ prefs: { ...p, irSplitPercent: pct } });
      applyThemeAndPrefs();
    },
  });
  bindAccessibleSplitter(getEl('splitter-runner'), {
    min: 18,
    max: 75,
    initial: store.getState().prefs.runnerHeightPercent,
    orientation: 'horizontal',
    onChange: (pct) => {
      const p = store.getState().prefs;
      store.patch({ prefs: { ...p, runnerHeightPercent: pct } });
      savePreferences(env.storage, store.getState().prefs);
    },
  });

  // Bind Modals
  const optModal = new ModalController(
    getEl<HTMLDialogElement>('opt-dialog'),
    getEl('btn-close-opt'),
  );
  const catalogueModal = new ModalController(
    getEl<HTMLDialogElement>('catalogue-dialog'),
    getEl('btn-close-catalogue'),
  );
  const shortcutsModal = new ModalController(
    getEl<HTMLDialogElement>('shortcuts-dialog'),
    getEl('btn-close-shortcuts'),
  );

  btnOptDrawer.addEventListener('click', () => optModal.open(btnOptDrawer));
  btnCatalogue.addEventListener('click', () => catalogueModal.open(btnCatalogue));
  btnShortcuts.addEventListener('click', () => shortcutsModal.open(btnShortcuts));

  const translateNow = async (): Promise<void> => {
    const st = store.getState();
    if (!st.ready) return;
    if (!st.isBinaryInput && st.sourceText.trim() === '') return;

    store.patch({ busy: true, activeError: null, whyRecords: [], abendDump: '' });
    const res = await client.translate({
      bytes: st.inputBytes,
      sourceText: st.sourceText,
      isBinary: st.isBinaryInput,
      mode: st.inputMode,
      kernelIndex: st.kernelIndex,
      optSpec: st.optSpec,
      host: st.host,
      hostSubtarget: st.hostSubtarget,
      compareHost: st.compareEnabled ? st.compareHost : null,
    });

    if (!res.ok) {
      const { records, abend } = extractRefusalDetails(res.error);
      store.patch({
        busy: false,
        activeError: res.error,
        whyRecords: records,
        abendDump: abend,
      });
      announcer.announceAlert(formatLatimerError(res.error));
      return;
    }

    const { bundle, roundTrip } = res.value;
    if (st.isBinaryInput) {
      const detectedIsa = st.container !== null ? st.container.isa : '';
      editor.setContent(
        bundle.guestDisassembly,
        guestToHighlightLanguage(st.inputMode, detectedIsa),
        true,
      );
    }
    store.patch({
      busy: false,
      translation: bundle,
      roundTrip,
      activeError: null,
      whyRecords: [],
      abendDump: '',
    });
    announcer.announcePolite(
      `Lowered ${bundle.ir.name} to ${bundle.ir.nins} Lingua ops; emitted ${bundle.primaryHost.metrics.codeBytes} bytes of ${bundle.primaryHost.host}.`,
    );
  };

  const runKernel = async (budget: number, breakpointOp: number): Promise<void> => {
    const st = store.getState();
    if (st.translation === null) {
      await translateNow();
    }
    const after = store.getState();
    if (after.translation === null) return;

    let obsMask = 0;
    for (const id of ['obs-mod', 'obs-mem', 'obs-run', 'obs-lane', 'obs-why']) {
      const chk = getEl<HTMLInputElement>(id);
      if (chk.checked) {
        obsMask |= Number(chk.getAttribute('data-obs'));
      }
    }

    const launch = {
      gx: parseIntOr(gridXInput.value, 1),
      gy: 1,
      gz: 1,
      lx: parseIntOr(lanesXInput.value, 64),
      ly: 1,
      lz: 1,
      seedMode: seedSelect.value as SeedMode,
      obsMask,
      argOverrides: parseArgOverrides(argInput.value),
    };

    const prevExec = after.execution;
    const res = await client.execute(
      launch,
      budget,
      breakpointOp,
      after.selectedLane,
      after.translation.ir.nval,
    );
    if (!res.ok) {
      const { records, abend } = extractRefusalDetails(res.error);
      store.patch({
        activeError: res.error,
        whyRecords: records,
        abendDump: abend,
      });
      announcer.announceAlert(formatLatimerError(res.error));
      return;
    }

    store.patch({
      launch,
      stepBudget: budget < 0 ? 0 : budget,
      execution: res.value,
      previousSlotsLo: prevExec !== null ? prevExec.laneSlotsLo : [],
      previousSlotsHi: prevExec !== null ? prevExec.laneSlotsHi : [],
      runnerCollapsed: false,
    });
    announcer.announcePolite(
      res.value.hit
        ? `Paused at IR op #${res.value.op} on lane ${res.value.lane} after ${res.value.ran} ops.`
        : `Completed ${res.value.ran} ops; FNV-1a digest ${res.value.digest}.`,
    );
  };

  const loadUploadedBytes = async (fileName: string, bytes: Uint8Array): Promise<void> => {
    const fmt = detectUploadedFormat(fileName, bytes);
    guestBadge.textContent = fmt.badgeLabel;
    guestModeSelect.value = fmt.mode;

    const insp = await client.inspectContainer(bytes, fmt.mode);
    const container = insp.ok ? insp.value.container : null;
    const fatbinMembers = insp.ok ? insp.value.fatbinMembers : [];

    if (fatbinMembers.length > 0 && container === null) {
      store.patch({
        fileName,
        inputBytes: bytes,
        isBinaryInput: true,
        inputMode: fmt.mode,
        container: null,
        fatbinMembers,
        kernelIndex: 0,
        guestTab: 'fatbin',
      });
      activateGuestTab('fatbin');
      announcer.announcePolite(`Found ${fatbinMembers.length} embedded members in ${fileName}.`);
      return;
    }

    const sourceText = fmt.isBinary ? '' : new TextDecoder().decode(bytes);
    if (!fmt.isBinary) {
      editor.setContent(sourceText, guestToHighlightLanguage(fmt.mode), false);
    }

    populateKernelSelect(doc, kernelSelect, container !== null ? container.kernels : [], 0);
    store.patch({
      fileName,
      inputBytes: bytes,
      isBinaryInput: fmt.isBinary,
      sourceText,
      inputMode: fmt.mode,
      container,
      fatbinMembers: [],
      kernelIndex: 0,
      execution: null,
    });
    await translateNow();
  };

  const loadSampleById = async (sampleId: string): Promise<void> => {
    const sample = store.getState().samples.find((s) => s.id === sampleId);
    const url = sample !== undefined ? sample.url : `./samples/${sampleId}`;
    try {
      const resp = await env.fetchImpl(url);
      if (!resp.ok) return;
      const ab = await resp.arrayBuffer();
      store.patch({ selectedSampleId: sampleId });
      await loadUploadedBytes(sampleId, new Uint8Array(ab));
    } catch {
      // Sample fetch unavailable; leave editor ready for direct input
    }
  };

  const selectAndInspectLane = async (ln: number): Promise<void> => {
    inspectLaneInput.value = String(ln);
    const st = store.getState();
    if (st.translation !== null && st.execution !== null) {
      const snap = await client.inspectLane(ln, st.translation.ir.nval);
      const curExec = store.getState().execution;
      if (snap.ok && curExec !== null) {
        store.patch({ selectedLane: ln, execution: { ...curExec, ...snap.value } });
      }
    }
  };
  const unsubscribe = store.subscribe((st) => {
    shell.setAttribute('data-mobile-tab', st.mobileTab);
    mainGrid.setAttribute('data-compare', st.compareEnabled ? 'true' : 'false');
    if (st.compareEnabled) {
      comparePair.removeAttribute('hidden');
    } else {
      comparePair.setAttribute('hidden', '');
    }
    btnOptDrawer.textContent = `LT_OPT (${st.optSpec === '0' ? 'O0' : st.optSpec})`;

    const runnerSec = getEl('runner-section');
    runnerSec.setAttribute('data-collapsed', st.runnerCollapsed ? 'true' : 'false');
    btnToggleRunner.setAttribute('aria-expanded', st.runnerCollapsed ? 'false' : 'true');
    btnToggleRunner.textContent = st.runnerCollapsed ? 'Expand' : 'Collapse';

    renderRoundTripBadge(roundTripBadge, st.roundTrip);
    renderElfInspector(doc, getEl('elf-inspector-content'), st.container);
    renderFatbinInspector(doc, getEl('fatbin-inspector-content'), st.fatbinMembers, (idx) => {
      void client.extractFatbin(st.inputBytes, idx).then((unpacked) => {
        if (unpacked.ok) {
          activateGuestTab('source');
          store.patch({ guestTab: 'source' });
          void loadUploadedBytes(`fatbin_${idx}.cubin`, unpacked.value);
        }
      });
    });

    const activeStepOp =
      st.execution !== null && st.execution.hit ? st.execution.op : null;
    const refusalLine =
      st.activeError?.kind === 'AssemblerSyntaxError'
        ? st.activeError.line
        : st.whyRecords[0] !== undefined && st.whyRecords[0].at > 0
          ? st.whyRecords[0].at
          : null;

    const stepGuestLine =
      activeStepOp !== null && st.translation !== null && activeStepOp < st.translation.ir.ops.length
        ? (st.translation.ir.ops[activeStepOp] as { readonly line: number }).line
        : null;

    editor.setDecorations({
      refusalLine,
      stepLine: stepGuestLine,
      provenanceLine: st.selectedGuestLine,
    });

    renderIrPane(
      doc,
      getEl('ir-op-list'),
      getEl('ir-summary-badge'),
      getEl('ir-diff-badge'),
      highlighter,
      st.translation !== null ? st.translation.ir : null,
      {
        filterClass: st.irFilterClass,
        searchQuery: st.irSearchQuery,
        baselineIrCount: st.translation !== null ? st.translation.baselineIrCount : 0,
        baselineValCount: st.translation !== null ? st.translation.baselineValCount : 0,
        activeStepOp,
        selectedGuestLine: st.selectedGuestLine,
        selectedIrIndex: st.selectedIrIndex,
        onSelectOp: (irIdx, guestLn) => {
          store.patch({ selectedIrIndex: irIdx, selectedGuestLine: guestLn });
        },
      },
    );

    renderHostPane({
      doc,
      summaryBadge: getEl('host-summary-badge'),
      compareGrid: getEl('host-compare-grid'),
      primaryCodeEl: getEl('host-primary-code'),
      comparePreEl: getEl('host-compare-pre'),
      compareCodeEl: getEl('host-compare-code'),
      hexCodeEl: getEl('host-hex-code'),
      statsContainer: getEl('host-stats-content'),
      highlighter,
      primary: st.translation !== null ? st.translation.primaryHost : null,
      compare: st.translation !== null ? st.translation.compareHost : null,
      compareEnabled: st.compareEnabled,
    });

    renderExecutionSummary({
      doc,
      summaryBox: getEl('runner-summary-box'),
      digestBadge: getEl('digest-badge'),
      matchBadge: getEl('digest-match-badge'),
      report: st.execution,
      pinnedDigest: st.pinnedDigest,
      pinnedLabel: st.pinnedLabel,
    });

    renderLaneInspector({
      doc,
      maskGrid: getEl('wave-mask-grid'),
      slotsContainer: getEl('lane-slots-container'),
      report: st.execution,
      prevSlotsLo: st.previousSlotsLo,
      prevSlotsHi: st.previousSlotsHi,
      selectedLane: st.selectedLane,
      totalLanes: st.launch.lx,
      format: st.slotFormat,
      onSelectLane: (ln) => {
        void selectAndInspectLane(ln);
      },
    });

    renderMemoryDiffTable(
      doc,
      getEl('memory-diff-container'),
      st.execution !== null ? st.execution.diffs : [],
    );

    renderObsTrace(
      doc,
      getEl('obs-events-container'),
      getEl('obs-counters-badge'),
      st.execution,
    );

    renderWhyPanel({
      doc,
      bannerEl: getEl('refusal-banner'),
      bannerTitle: getEl('refusal-banner-title'),
      bannerDetail: getEl('refusal-banner-detail'),
      recordsContainer: getEl('why-records-container'),
      abendCodeEl: getEl('abend-dump-code'),
      highlighter,
      activeError: st.activeError,
      records: st.whyRecords,
      abendDump: st.abendDump,
      whyCatalogue: st.whyCatalogue,
    });

    renderOptControls(
      doc,
      getEl('opt-flags-list'),
      getEl<HTMLSelectElement>('opt-level-select'),
      st.optCatalogue,
      st.translation !== null ? st.translation.ir.optMask : 0,
      (nextSpec) => {
        store.patch({ optSpec: nextSpec });
        void translateNow();
      },
    );
  });

  // Wire UI control events
  sampleSelect.addEventListener('change', () => {
    void loadSampleById(sampleSelect.value);
  });

  fileUpload.addEventListener('change', () => {
    const file = fileUpload.files?.[0];
    if (file === undefined) return;
    void file.arrayBuffer().then(
      (ab) => loadUploadedBytes(file.name, new Uint8Array(ab)),
      (cause: unknown) => {
        const readErr: LatimerWebError = {
          kind: 'FileReadError',
          fileName: file.name,
          detail: errorDetailFromUnknown(cause),
        };
        store.patch({ activeError: readErr });
        announcer.announceAlert(formatLatimerError(readErr));
      },
    );
  });

  const guestPane = getEl('pane-guest');
  guestPane.addEventListener('dragover', (ev: DragEvent) => {
    ev.preventDefault();
  });
  guestPane.addEventListener('drop', (ev: DragEvent) => {
    ev.preventDefault();
    const file = ev.dataTransfer?.files?.[0];
    if (file !== undefined) {
      void file.arrayBuffer().then((ab) => loadUploadedBytes(file.name, new Uint8Array(ab)));
    }
  });

  btnTranslate.addEventListener('click', () => {
    void translateNow();
  });
  btnRun.addEventListener('click', () => {
    activateRunnerTab('runner');
    void runKernel(-1, -1);
  });
  btnExecAll.addEventListener('click', () => {
    void runKernel(-1, -1);
  });
  btnStep1.addEventListener('click', () => {
    const nextBud = store.getState().stepBudget + 1;
    void runKernel(nextBud, -1);
  });
  btnStep16.addEventListener('click', () => {
    const nextBud = store.getState().stepBudget + 16;
    void runKernel(nextBud, -1);
  });
  btnRunToBp.addEventListener('click', () => {
    const bp = Number.parseInt(bpInput.value, 10);
    if (Number.isFinite(bp) && bp >= 0) {
      void runKernel(-1, bp);
    }
  });
  btnResetDbg.addEventListener('click', () => {
    store.patch({ execution: null, stepBudget: 0, previousSlotsLo: [], previousSlotsHi: [] });
    announcer.announcePolite('Debugger state reset.');
  });

  btnPinDigest.addEventListener('click', () => {
    const st = store.getState();
    if (st.execution !== null) {
      store.patch({
        pinnedDigest: st.execution.digest,
        pinnedLabel: st.fileName || 'kernel',
      });
      announcer.announcePolite(`Pinned digest ${st.execution.digest} from ${st.fileName}.`);
    }
  });

  btnToggleRunner.addEventListener('click', () => {
    store.patch({ runnerCollapsed: !store.getState().runnerCollapsed });
  });

  themeSelect.addEventListener('change', () => {
    const p = store.getState().prefs;
    store.patch({ prefs: { ...p, theme: themeSelect.value as ThemeMode } });
    applyThemeAndPrefs();
  });

  fontScaleSelect.addEventListener('change', () => {
    const scale = parseIntOr(fontScaleSelect.value, 100);
    const p = store.getState().prefs;
    store.patch({ prefs: { ...p, fontScalePercent: scale } });
    applyThemeAndPrefs();
  });

  autoToggle.addEventListener('change', () => {
    const p = store.getState().prefs;
    store.patch({ prefs: { ...p, autoTranslate: autoToggle.checked } });
    savePreferences(env.storage, store.getState().prefs);
  });

  guestModeSelect.addEventListener('change', () => {
    const mode = guestModeSelect.value as GuestInputMode;
    store.patch({ inputMode: mode });
    if (!store.getState().isBinaryInput) {
      editor.setContent(store.getState().sourceText, guestToHighlightLanguage(mode), false);
    }
    void translateNow();
  });

  kernelSelect.addEventListener('change', () => {
    store.patch({ kernelIndex: parseIntOr(kernelSelect.value, 0) });
    void translateNow();
  });

  hostSelect.addEventListener('change', () => {
    store.patch({ host: hostSelect.value as HostBackendId });
    void translateNow();
  });

  compareToggle.addEventListener('change', () => {
    store.patch({ compareEnabled: compareToggle.checked });
    void translateNow();
  });

  compareHostSelect.addEventListener('change', () => {
    store.patch({ compareHost: compareHostSelect.value as HostBackendId });
    void translateNow();
  });

  irClassFilter.addEventListener('change', () => {
    store.patch({ irFilterClass: irClassFilter.value });
  });
  irSearchInput.addEventListener('input', () => {
    store.patch({ irSearchQuery: irSearchInput.value });
  });

  inspectLaneInput.addEventListener('change', () => {
    const ln = Math.max(0, parseIntOr(inspectLaneInput.value, 0));
    void selectAndInspectLane(ln);
  });

  slotFormatSelect.addEventListener('change', () => {
    store.patch({ slotFormat: slotFormatSelect.value as SlotFormat });
  });

  getEl<HTMLSelectElement>('opt-level-select').addEventListener('change', (ev: Event) => {
    const sel = ev.target as HTMLSelectElement;
    store.patch({ optSpec: sel.value });
    void translateNow();
  });

  getEl<HTMLInputElement>('catalogue-search-input').addEventListener('input', (ev: Event) => {
    const inp = ev.target as HTMLInputElement;
    const st = store.getState();
    renderRefusalCatalogue(
      doc,
      getEl('catalogue-table-wrap'),
      st.whyCatalogue,
      st.optCatalogue,
      inp.value,
    );
  });

  btnShareUrl.addEventListener('click', () => {
    const st = store.getState();
    const hash = encodeUrlState({
      sampleId: st.selectedSampleId,
      inlineSource: st.isBinaryInput ? '' : st.sourceText,
      mode: st.inputMode,
      host: st.host,
      compareHost: st.compareEnabled ? st.compareHost : '',
      optSpec: st.optSpec,
      lanes: st.launch.lx,
      theme: st.prefs.theme,
      activeTab: st.mobileTab,
    });
    env.setLocationHash(hash);
    void env.copyText(hash).then((copied) => {
      announcer.announcePolite(
        copied ? 'Shareable permalink URL copied to clipboard.' : 'Updated URL permalink hash.',
      );
    });
  });

  btnCopyIr.addEventListener('click', () => {
    const listing = store.getState().translation?.ir.listing ?? '';
    void env.copyText(listing).then(() => {
      announcer.announcePolite('Copied Lingua IR listing to clipboard.');
    });
  });

  btnCopyHost.addEventListener('click', () => {
    const txt = store.getState().translation?.primaryHost.text ?? '';
    void env.copyText(txt).then(() => {
      announcer.announcePolite('Copied host backend output to clipboard.');
    });
  });

  btnDownloadHost.addEventListener('click', () => {
    const primary = store.getState().translation?.primaryHost;
    if (primary !== undefined) {
      const base = (store.getState().fileName || 'kernel').replace(/\.[^.]+$/, '');
      env.downloadBytes(`${base}_${primary.host}${primary.metrics.ext}`, primary.binary);
      announcer.announcePolite(`Downloaded ${base}_${primary.host}${primary.metrics.ext}.`);
    }
  });

  btnJumpRefusal.addEventListener('click', () => {
    const st = store.getState();
    const ln =
      st.activeError?.kind === 'AssemblerSyntaxError'
        ? st.activeError.line
        : (st.whyRecords[0]?.at ?? 1);
    activateMobileTab('guest');
    activateGuestTab('source');
    editor.focusLine(Math.max(1, ln));
    announcer.announcePolite(`Jumped to guest line ${Math.max(1, ln)}.`);
  });

  btnViewAbend.addEventListener('click', () => {
    activateRunnerTab('why');
    store.patch({ runnerCollapsed: false, runnerTab: 'why' });
  });

  btnCopyAbend.addEventListener('click', () => {
    void env.copyText(store.getState().abendDump).then(() => {
      announcer.announcePolite('Copied abend dump to clipboard.');
    });
  });

  btnDownloadAbend.addEventListener('click', () => {
    const dump = store.getState().abendDump;
    if (dump !== '') {
      env.downloadBytes('latimer_abend.dump', new TextEncoder().encode(dump));
    }
  });

  applyThemeAndPrefs();
  activateMobileTab(store.getState().mobileTab);
  hostSelect.value = store.getState().host;
  compareToggle.checked = store.getState().compareEnabled;
  compareHostSelect.value = store.getState().compareHost;
  lanesXInput.value = String(store.getState().launch.lx);

  // Boot Wasm worker & load samples manifest
  const initRes = await client.init();
  const footerStatus = getEl('footer-status');
  if (!initRes.ok) {
    footerStatus.textContent = formatLatimerError(initRes.error);
    store.patch({ activeError: initRes.error });
    announcer.announceAlert(formatLatimerError(initRes.error));
  } else {
    getEl('version-badge').textContent = `v${initRes.value.version.version}`;
    footerStatus.textContent = `Latimer v${initRes.value.version.version} WebAssembly ready (${initRes.value.version.irOps} Lingua ops, ${initRes.value.version.whyCount} refusal codes).`;
    store.patch({
      ready: true,
      version: initRes.value.version.version,
      optCatalogue: initRes.value.opts,
      whyCatalogue: initRes.value.whys,
    });
    renderRefusalCatalogue(
      doc,
      getEl('catalogue-table-wrap'),
      initRes.value.whys,
      initRes.value.opts,
      '',
    );

    // Fetch samples manifest
    try {
      const sResp = await env.fetchImpl('./samples/samples.json');
      if (sResp.ok) {
        const sJson = parseJsonSafe(await sResp.text());
        if (sJson.ok && typeof sJson.value === 'object' && sJson.value !== null) {
          const list = (sJson.value as { readonly samples?: readonly SampleEntry[] }).samples ?? [];
          store.patch({ samples: list });
          populateSampleSelect(doc, sampleSelect, list, store.getState().selectedSampleId);
        }
      }
    } catch {
      // Offline / custom host without samples.json
    }

    if (store.getState().sourceText !== '') {
      editor.setContent(
        store.getState().sourceText,
        guestToHighlightLanguage(store.getState().inputMode),
        false,
      );
      await translateNow();
    } else if (store.getState().selectedSampleId !== '') {
      await loadSampleById(store.getState().selectedSampleId);
    }
  }

  return ok({
    store,
    translateNow,
    runKernel,
    loadSampleById,
    loadUploadedBytes,
    /** Unsubscribe listeners, clear timers, and terminate the Web Worker. */
    dispose(): void {
      if (debounceTimer !== null) clearTimeout(debounceTimer);
      unsubscribe();
      client.terminate();
    },
  });
}

/**
 * Create the default browser `WorkbenchEnv` using `window`, `document`, `navigator.clipboard`,
 * and Blob object URLs.
 *
 * @param doc Browser `Document`.
 * @param win Browser `Window`.
 * @returns Configured `WorkbenchEnv`.
 */
export function createBrowserEnv(doc: Document, win: Window): WorkbenchEnv {
  let safeStorage: StorageLike | null = null;
  try {
    safeStorage = win.localStorage;
  } catch {
    safeStorage = null;
  }

  return {
    doc,
    client: new LatimerWorkerClient(),
    storage: safeStorage,
    fetchImpl: win.fetch.bind(win),
    getLocationHash: () => win.location.hash,
    setLocationHash: (hash: string) => {
      win.history.replaceState(null, '', hash);
    },
    copyText: async (text: string): Promise<boolean> => {
      if (win.navigator.clipboard !== undefined) {
        try {
          await win.navigator.clipboard.writeText(text);
          return true;
        } catch {
          return false;
        }
      }
      return false;
    },
    downloadBytes: (fileName: string, bytes: Uint8Array): void => {
      const copy = new Uint8Array(bytes.byteLength);
      copy.set(bytes);
      const blob = new Blob([copy], { type: 'application/octet-stream' });
      const url = URL.createObjectURL(blob);
      const a = doc.createElement('a');
      a.href = url;
      a.download = fileName;
      doc.body.appendChild(a);
      a.click();
      a.remove();
      URL.revokeObjectURL(url);
    },
  };
}

/**
 * Auto-mount the workbench when loaded inside a browser document containing `#workbench-main`.
 *
 * @param g Browser global scope candidate (defaults to `globalThis`).
 * @returns `true` if `mountWorkbench` was initiated.
 */
export function bootWorkbenchIfBrowser(
  g: { readonly document?: Document; readonly window?: Window } = globalThis as {
    readonly document?: Document;
    readonly window?: Window;
  },
): boolean {
  if (
    g.document !== undefined &&
    g.window !== undefined &&
    g.document.getElementById('workbench-main') !== null
  ) {
    void mountWorkbench(createBrowserEnv(g.document, g.window));
    return true;
  }
  return false;
}

bootWorkbenchIfBrowser();
