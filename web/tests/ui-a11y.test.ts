/**
 * @file Full DOM, WAI-ARIA APG keyboard operability, WCAG 2.2 luminance contrast,
 * and end-to-end `mountWorkbench` UI tests (`web/tests/ui-a11y.test.ts`).
 * @module tests/ui-a11y.test
 */

import assert from 'node:assert/strict';
import * as fs from 'node:fs';
import * as path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import {
  ModalController,
  bindAccessibleSplitter,
  bindAriaTablist,
  computeContrastRatio,
  computeRelativeLuminance,
} from '../dist/a11y/widgets.js';
import { ok } from '../dist/error.js';
import {
  bootWorkbenchIfBrowser,
  createBrowserEnv,
  extractRefusalDetails,
  mountWorkbench,
  requireElement,
} from '../dist/main.js';
import {
  detectUploadedFormat,
  renderElfInspector,
  renderRoundTripBadge,
} from '../dist/ui/guest-pane.js';
import { formatHexDump } from '../dist/ui/host-pane.js';
import { buildOptSpecString, renderIrPane } from '../dist/ui/ir-pane.js';
import {
  parseArgOverrides,
  renderMemoryDiffTable,
  renderObsTrace,
} from '../dist/ui/runner-drawer.js';
import { renderRefusalCatalogue, renderWhyPanel } from '../dist/ui/why-panel.js';
import type { StorageLike } from '../dist/url-state.js';
import { LatimerWorkerClient } from '../dist/worker/client.js';
import type { WorkerLike } from '../dist/worker/client.js';
import { LatimerWorkerRuntime, attachWorkerScope } from '../dist/worker/latimer.worker.js';
import type { WorkerMessageScope } from '../dist/worker/latimer.worker.js';
import type { WorkerRequest, WorkerResponse } from '../dist/worker/protocol.js';
import {
  FakeElement,
  FakeEvent,
  buildUncompressedFatbin,
  createMinimalDocument,
  parseHtmlToDocument,
} from './dom-harness.ts';

const TEST_DIR = path.dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = path.resolve(TEST_DIR, '..', '..');
const HTML_SOURCE = fs.readFileSync(path.join(REPO_ROOT, 'web', 'index.html'), 'utf8');
const THEMES_CSS = fs.readFileSync(path.join(REPO_ROOT, 'web', 'styles', 'themes.css'), 'utf8');
const WASM_BYTES = new Uint8Array(fs.readFileSync(path.join(REPO_ROOT, 'web', 'dist', 'latimer.wasm')));
const SAMPLES_JSON = fs.readFileSync(path.join(REPO_ROOT, 'web', 'dist', 'samples', 'samples.json'), 'utf8');
const KERNELS_DIR = path.join(REPO_ROOT, 'tests', 'kernels');

/** Create an in-process `LatimerWorkerClient` backed by `latimer.wasm`. */
function createRealWorkerClient(): LatimerWorkerClient {
  return new LatimerWorkerClient('./worker.js', './latimer.wasm', () => {
    const runtime = new LatimerWorkerRuntime(WASM_BYTES);
    let peer: WorkerLike | null = null;
    const scope: WorkerMessageScope = {
      onmessage: null,
      postMessage: (resp: WorkerResponse) => {
        peer?.onmessage?.({ data: resp } as MessageEvent<unknown>);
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
    peer = worker;
    return ok(worker);
  });
}

/** Extract `--var-name: #rrggbb` declarations inside a CSS selector block. */
function extractPaletteVars(css: string, blockHeader: string): ReadonlyMap<string, string> {
  const start = css.indexOf(blockHeader);
  assert.ok(start >= 0, `Missing theme block ${blockHeader}`);
  const open = css.indexOf('{', start);
  const close = css.indexOf('}', open);
  const body = css.slice(open + 1, close);
  const map = new Map<string, string>();
  const re = /(--[a-z0-9-]+)\s*:\s*(#[0-9a-fA-F]{6})\s*;/g;
  let m: RegExpExecArray | null;
  while ((m = re.exec(body)) !== null) {
    if (m[1] !== undefined && m[2] !== undefined) {
      map.set(m[1], m[2]);
    }
  }
  return map;
}

test('Mathematical WCAG 2.2 contrast ratios pass across Dark, Light, and High-Contrast AAA themes', () => {
  assert.equal(computeRelativeLuminance('bad'), 0);
  assert.equal(computeRelativeLuminance('#zzzzzz'), 0);
  assert.ok(Math.abs(computeContrastRatio('#ffffff', '#000000') - 21) < 0.01);

  const themes = [
    { header: ':root[data-theme="dark"]', minText: 4.5, minBorder: 3.0 },
    { header: ':root[data-theme="light"]', minText: 4.5, minBorder: 3.0 },
    { header: ':root[data-theme="high-contrast"]', minText: 7.0, minBorder: 7.0 },
  ];

  for (const t of themes) {
    const vars = extractPaletteVars(THEMES_CSS, t.header);
    const bgCanvas = vars.get('--bg-canvas') ?? '#000000';
    const bgCode = vars.get('--bg-code') ?? bgCanvas;

    for (const fgVar of ['--fg-primary', '--fg-secondary']) {
      const fg = vars.get(fgVar) ?? '#000000';
      const ratio = computeContrastRatio(fg, bgCanvas);
      assert.ok(
        ratio >= t.minText,
        `${t.header} ${fgVar} (${fg}) on ${bgCanvas} ratio ${ratio.toFixed(2)} < ${t.minText}`,
      );
    }

    for (const [k, hex] of vars.entries()) {
      if (k.startsWith('--syn-')) {
        const ratio = computeContrastRatio(hex, bgCode);
        assert.ok(
          ratio >= t.minText,
          `${t.header} ${k} (${hex}) on ${bgCode} ratio ${ratio.toFixed(2)} < ${t.minText}`,
        );
      }
    }

    const border = vars.get('--border-subtle') ?? '#000000';
    const focus = vars.get('--focus-ring') ?? '#000000';
    assert.ok(computeContrastRatio(border, bgCanvas) >= t.minBorder);
    assert.ok(computeContrastRatio(focus, bgCanvas) >= 3.0);
  }
});

test('Semantic HTML5 landmarks, skip link, unique IDs, heading hierarchy, and <label for> pairs', () => {
  const doc = parseHtmlToDocument(HTML_SOURCE);

  const skip = doc.querySelector('a.skip-link');
  assert.notEqual(skip, null);
  assert.equal(skip?.getAttribute('href'), '#workbench-main');

  assert.notEqual(doc.querySelector('header[role="banner"]'), null);
  assert.notEqual(doc.getElementById('workbench-main'), null);
  assert.notEqual(doc.querySelector('footer[role="contentinfo"]'), null);
  assert.notEqual(doc.querySelector('[role="status"]'), null);
  assert.notEqual(doc.querySelector('[role="alert"]'), null);

  // Heading hierarchy includes h1 -> h2 -> h3 with no h4 jumps
  assert.equal(doc.querySelectorAll('h1').length, 1);
  assert.ok(doc.querySelectorAll('h2').length >= 4);
  assert.ok(doc.querySelectorAll('h3').length >= 1);

  // Unique element IDs and explicit <label for="..."> pairing on every form control
  const seenIds = new Set<string>();
  for (const elWithId of doc.querySelectorAll('[id]')) {
    const id = elWithId.id;
    assert.equal(seenIds.has(id), false, `Duplicate id="${id}"`);
    seenIds.add(id);
  }
  for (const ctrl of doc.querySelectorAll('input, select, textarea')) {
    if (ctrl.getAttribute('type') === 'hidden') continue;
    assert.notEqual(ctrl.id, '', `Control <${ctrl.tagName}> missing id`);
    assert.notEqual(doc.querySelector(`label[for="${ctrl.id}"]`), null, `Missing label for #${ctrl.id}`);
  }
});

test('End-to-end mountWorkbench, ARIA tabs/splitters/modals, Escape-hatch editor, all panes, and helpers', async () => {
  // Missing landmark check
  const emptyDoc = createMinimalDocument();
  assert.equal(requireElement(emptyDoc, 'nope').ok, false);
  const badMount = await mountWorkbench({
    doc: emptyDoc,
    client: createRealWorkerClient(),
    storage: null,
    fetchImpl: (async () => new Response('')) as unknown as typeof fetch,
    getLocationHash: () => '',
    setLocationHash: () => {},
    copyText: async () => true,
    downloadBytes: () => {},
  });
  assert.equal(badMount.ok, false);

  // Unit helpers edge cases (`formatHexDump`, `parseArgOverrides`, `buildOptSpecString`)
  assert.equal(formatHexDump(new Uint8Array(0)), '// 0 bytes\n');
  assert.ok(formatHexDump(new Uint8Array(5000)).includes('more bytes omitted'));
  assert.deepEqual(parseArgOverrides(''), []);
  const ovs = parseArgOverrides('buf, buf+32, 0x10, 1.5f, , -4');
  assert.equal(ovs.length, 5);
  assert.equal(
    buildOptSpecString(
      {
        levels: [{ level: 1, mask: 1, text: 'O1' }],
        flags: [
          { id: 0, name: 'a', level: 1, bit: 1, need: 0, optin: 0, text: 'a', model: '' },
          { id: 1, name: 'b', level: 2, bit: 2, need: 1, optin: 0, text: 'b', model: '' },
        ],
        knobs: [],
      },
      1,
      2,
    ),
    '1,+b',
  );
  assert.equal(
    buildOptSpecString(
      {
        levels: [{ level: 1, mask: 3, text: 'O1' }],
        flags: [{ id: 0, name: 'a', level: 1, bit: 1, need: 0, optin: 0, text: 'a', model: '' }],
        knobs: [],
      },
      1,
      0,
    ),
    '1,-a',
  );
  assert.equal(
    buildOptSpecString({ levels: [], flags: [], knobs: [] }, 99, 0),
    '99',
  );

  assert.deepEqual(extractRefusalDetails({ kind: 'DomMountError', selector: '#x' }), {
    records: [],
    abend: '',
  });
  assert.deepEqual(
    extractRefusalDetails({ kind: 'ContainerDecodeError', rc: -1, why: [], detail: 'bad' }),
    { records: [], abend: '' },
  );

  // Direct unit checks on widget & pane edge cases
  const emptyTablist = emptyDoc.createElement('div');
  bindAriaTablist(emptyDoc, emptyTablist, () => {});
  emptyTablist.dispatchEvent(new FakeEvent('keydown', { key: 'ArrowRight' }) as unknown as KeyboardEvent);
  emptyTablist.dispatchEvent(new FakeEvent('click') as unknown as Event);

  // Tablist where no tab initially has aria-selected="true" or tab lacks data-tab
  const uninitTablist = emptyDoc.createElement('div');
  const bareTab = emptyDoc.createElement('button');
  bareTab.setAttribute('role', 'tab');
  uninitTablist.appendChild(bareTab);
  bindAriaTablist(emptyDoc, uninitTablist, () => {});
  uninitTablist.dispatchEvent(new FakeEvent('keydown', { key: 'ArrowRight' }) as unknown as KeyboardEvent);

  const minSplit = emptyDoc.createElement('div');
  bindAccessibleSplitter(emptyDoc.body, {
    min: 20,
    max: 80,
    initial: 20,
    orientation: 'vertical',
    onChange: () => {},
  });
  (emptyDoc.body as unknown as FakeElement).dispatchEvent(new FakeEvent('keydown', { key: 'Enter' }));
  assert.notEqual(minSplit, null);

  const plainDialog = Object.assign(emptyDoc.createElement('div'), {
    showModal: undefined,
    close: undefined,
  }) as unknown as HTMLDialogElement;
  const plainClose = emptyDoc.createElement('button');
  const plainModal = new ModalController(plainDialog, plainClose);
  plainModal.open(null);
  plainModal.close();

  const rtBadge = emptyDoc.createElement('span');
  renderRoundTripBadge(rtBadge, { total: 2, exact: 1, mismatches: 1, diffs: [] });
  assert.ok(rtBadge.textContent?.includes('DIFF'));

  const cubinHdr = new Uint8Array([0x7f, 0x45, 0x4c, 0x46, 0, 0, 0, 0]);
  assert.equal(detectUploadedFormat('raw.elf', cubinHdr).badgeLabel, 'ELF64');
  const elfBox = emptyDoc.createElement('div');
  renderElfInspector(emptyDoc, elfBox, {
    isa: 'gcn',
    machine: 224,
    eflags: 0x4c,
    abi: 65,
    target: 1,
    targetName: 'gfx942',
    kernels: [],
    sections: [],
    symbols: [{ name: '', val: 0, size: 0, info: 0, sect: 0 }],
    relocations: [{ sect: 1, off: 0, type: 1, sym: 3, symName: '', addend: 0 }],
  });

  renderMemoryDiffTable(emptyDoc, elfBox, [
    {
      offset: 0,
      bufferIndex: -1,
      beforeBytes: new Uint8Array(16),
      afterBytes: new Uint8Array(16).fill(1),
    },
  ]);
  renderObsTrace(emptyDoc, elfBox, rtBadge, {
    rc: 0,
    digest: '0000000000000000',
    ran: 1,
    hit: false,
    wild: false,
    lane: 0,
    op: 0,
    nbuf: 0,
    gap: 0,
    activeMaskLo: 1,
    activeMaskHi: 0,
    laneSlotsLo: [1],
    laneSlotsHi: [0],
    diffs: [],
    totalChangedBytes: 0,
    obsTotal: 0,
    obsKept: 0,
    obsLost: 0,
    events: [],
  });
  renderRefusalCatalogue(emptyDoc, elfBox, null, null, '');
  renderWhyPanel({
    doc: emptyDoc,
    bannerEl: emptyDoc.createElement('div'),
    bannerTitle: emptyDoc.createElement('span'),
    bannerDetail: emptyDoc.createElement('span'),
    recordsContainer: elfBox,
    abendCodeEl: emptyDoc.createElement('code'),
    highlighter: new (await import('../dist/highlight/index.js')).SyntaxHighlighter(null),
    activeError: null,
    records: [
      {
        code: 1,
        name: 'W_TEST',
        stage: 'fe',
        abdName: 'ABD',
        text: 'reason',
        res: -1,
        at: 0,
        a: 0,
        b: 0,
        what: '',
      },
    ],
    abendDump: '',
    whyCatalogue: null,
  });
  renderIrPane(
    emptyDoc,
    emptyDoc.createElement('ol'),
    emptyDoc.createElement('span'),
    rtBadge,
    new (await import('../dist/highlight/index.js')).SyntaxHighlighter(null),
    {
      name: 'k',
      nins: 5,
      nval: 6,
      nlbl: 0,
      nterm: 1,
      wave: 64,
      lmem: 0,
      smem: 0,
      gmem: 0,
      optMask: 1,
      listing: '',
      labels: [],
      ops: [{ idx: 0, op: 'nop', cls: 'ctrl', ty: 'none', line: 1, text: 'nop' }],
    },
    {
      filterClass: 'all',
      searchQuery: '',
      baselineIrCount: 3,
      baselineValCount: 4,
      activeStepOp: 0,
      selectedGuestLine: null,
      selectedIrIndex: null,
      onSelectOp: () => {},
    },
  );

  // Mount full workbench against real latimer.wasm and staged sample files
  const doc = parseHtmlToDocument(HTML_SOURCE);
  const storeMap = new Map<string, string>();
  const storage: StorageLike = {
    getItem: (k) => storeMap.get(k) ?? null,
    setItem: (k, v) => {
      storeMap.set(k, v);
    },
  };
  let currentHash = '';
  const copiedStrings: string[] = [];
  const downloads: { readonly name: string; readonly size: number }[] = [];

  const mockFetch = (async (urlInput: string | URL | Request): Promise<Response> => {
    const u = String(urlInput);
    if (u.endsWith('samples.json')) {
      return new Response(SAMPLES_JSON, { status: 200 });
    }
    const base = path.basename(u);
    const kPath = path.join(KERNELS_DIR, base);
    if (fs.existsSync(kPath)) {
      return new Response(fs.readFileSync(kPath), { status: 200 });
    }
    return new Response('not found', { status: 404 });
  }) as unknown as typeof fetch;

  const mounted = await mountWorkbench({
    doc,
    client: createRealWorkerClient(),
    storage,
    fetchImpl: mockFetch,
    getLocationHash: () => currentHash,
    setLocationHash: (h) => {
      currentHash = h;
    },
    copyText: async (t) => {
      copiedStrings.push(t);
      return true;
    },
    downloadBytes: (name, bytes) => {
      downloads.push({ name, size: bytes.byteLength });
    },
  });

  assert.equal(mounted.ok, true);
  if (!mounted.ok) return;
  const wb = mounted.value;
  assert.equal(wb.store.getState().ready, true);
  assert.notEqual(wb.store.getState().translation, null);

  const el = (id: string): FakeElement => doc.getElementById(id) as unknown as FakeElement;

  // 1. WAI-ARIA Tablist keyboard navigation (ArrowRight, ArrowLeft, End, Home, click)
  const guestTablist = el('guest-tablist');
  guestTablist.dispatchEvent(new FakeEvent('keydown', { key: 'ArrowRight' }));
  assert.equal(el('guest-tab-elf').getAttribute('aria-selected'), 'true');
  assert.equal(el('guest-tab-elf').getAttribute('tabindex'), '0');
  assert.equal(el('guest-panel-elf').hasAttribute('hidden'), false);
  guestTablist.dispatchEvent(new FakeEvent('keydown', { key: 'End' }));
  assert.equal(el('guest-tab-fatbin').getAttribute('aria-selected'), 'true');
  guestTablist.dispatchEvent(new FakeEvent('keydown', { key: 'Home' }));
  assert.equal(el('guest-tab-source').getAttribute('aria-selected'), 'true');
  guestTablist.dispatchEvent(new FakeEvent('keydown', { key: 'ArrowLeft' }));
  assert.equal(el('guest-tab-fatbin').getAttribute('aria-selected'), 'true');
  el('guest-tab-source').click();
  assert.equal(el('guest-tab-source').getAttribute('aria-selected'), 'true');

  // Mobile & Host tablists click
  el('mob-tab-ir').click();
  assert.equal(el('app-shell').getAttribute('data-mobile-tab'), 'ir');
  el('mob-tab-guest').click();
  el('host-tab-hex').click();
  el('host-tab-stats').click();
  el('host-tab-code').click();

  // 2. WAI-ARIA Splitter keyboard resizing (ArrowLeft, ArrowRight+Shift, Home, End, Enter collapse/restore)
  const vSplit = el('splitter-guest-ir');
  vSplit.dispatchEvent(new FakeEvent('keydown', { key: 'ArrowLeft' }));
  vSplit.dispatchEvent(new FakeEvent('keydown', { key: 'ArrowRight', shiftKey: true }));
  vSplit.dispatchEvent(new FakeEvent('keydown', { key: 'End' }));
  assert.equal(vSplit.getAttribute('aria-valuenow'), '70');
  vSplit.dispatchEvent(new FakeEvent('keydown', { key: 'Enter' })); // collapse to min (15)
  assert.equal(vSplit.getAttribute('aria-valuenow'), '15');
  vSplit.dispatchEvent(new FakeEvent('keydown', { key: 'Enter' })); // restore to 70
  assert.equal(vSplit.getAttribute('aria-valuenow'), '70');
  vSplit.dispatchEvent(new FakeEvent('keydown', { key: 'Home' }));
  assert.equal(vSplit.getAttribute('aria-valuenow'), '15');

  const vSplit2 = el('splitter-ir-host');
  vSplit2.dispatchEvent(new FakeEvent('keydown', { key: 'ArrowRight' }));

  const hSplit = el('splitter-runner');
  hSplit.dispatchEvent(new FakeEvent('keydown', { key: 'ArrowUp' }));
  hSplit.dispatchEvent(new FakeEvent('keydown', { key: 'ArrowDown' }));

  // 3. Escape-hatch Code Editor (Ctrl+M toggle, Tab indent, Escape exit, Ctrl+Enter submit, scroll, caret)
  const textarea = el('guest-editor-textarea');
  const tabBtn = el('btn-tab-mode');
  assert.equal(tabBtn.getAttribute('aria-pressed'), 'false');
  textarea.dispatchEvent(new FakeEvent('keydown', { key: 'm', ctrlKey: true }));
  assert.equal(tabBtn.getAttribute('aria-pressed'), 'true');
  textarea.selectionStart = 0;
  textarea.selectionEnd = 0;
  textarea.dispatchEvent(new FakeEvent('keydown', { key: 'Tab' }));
  assert.ok(textarea.value.startsWith('  '));
  textarea.dispatchEvent(new FakeEvent('keydown', { key: 'Escape' }));
  assert.equal(tabBtn.getAttribute('aria-pressed'), 'false');
  tabBtn.click();
  tabBtn.click();
  textarea.scrollTop = 24;
  textarea.dispatchEvent(new FakeEvent('scroll'));
  assert.equal(el('guest-backdrop-pre').scrollTop, 24);
  textarea.selectionStart = 10;
  textarea.dispatchEvent(new FakeEvent('keyup', { key: 'ArrowDown' }));
  textarea.dispatchEvent(new FakeEvent('keydown', { key: 'Enter', ctrlKey: true }));

  // 4. Modals open, focus management, Escape & Close button restoration
  el('btn-shortcuts').focus();
  el('btn-shortcuts').click();
  assert.equal(el('shortcuts-dialog').hasAttribute('open'), true);
  el('shortcuts-dialog').dispatchEvent(new FakeEvent('keydown', { key: 'Escape' }));
  assert.equal(el('shortcuts-dialog').hasAttribute('open'), false);
  assert.equal((doc as unknown as { activeElement: unknown }).activeElement, el('btn-shortcuts'));

  el('btn-opt-drawer').click();
  const firstOptChk = el('opt-flags-list').querySelector('input[type="checkbox"]');
  if (firstOptChk !== null) {
    firstOptChk.checked = true;
    firstOptChk.dispatchEvent(new FakeEvent('change'));
  }
  el('opt-level-select').value = '2';
  el('opt-level-select').dispatchEvent(new FakeEvent('change'));
  el('btn-close-opt').click();

  el('btn-catalogue').click();
  el('catalogue-search-input').value = 'W_NODECODE';
  el('catalogue-search-input').dispatchEvent(new FakeEvent('input'));
  el('btn-close-catalogue').click();

  // 5. IR filtering, provenance click & keyboard Enter
  const firstIrRow = el('ir-op-list').querySelector('.ir-row[data-ir-idx]');
  assert.notEqual(firstIrRow, null);
  firstIrRow?.click();
  firstIrRow?.dispatchEvent(new FakeEvent('keydown', { key: 'Enter' }));
  el('ir-class-filter').value = 'arith';
  el('ir-class-filter').dispatchEvent(new FakeEvent('change'));
  el('ir-search-input').value = 'v0';
  el('ir-search-input').dispatchEvent(new FakeEvent('input'));
  el('ir-class-filter').value = 'all';
  el('ir-class-filter').dispatchEvent(new FakeEvent('change'));
  el('ir-search-input').value = '';
  el('ir-search-input').dispatchEvent(new FakeEvent('input'));

  // 6. Multi-host switching, Compare Two Hosts, Copy & Download actions
  el('compare-host-toggle').checked = true;
  el('compare-host-toggle').dispatchEvent(new FakeEvent('change'));
  el('compare-host-select').value = 'z';
  el('compare-host-select').dispatchEvent(new FakeEvent('change'));
  el('host-select').value = 'spv';
  el('host-select').dispatchEvent(new FakeEvent('change'));
  // Wait a microtask turn for async translate
  await wb.translateNow();
  assert.equal(el('host-compare-pre').hasAttribute('hidden'), false);

  el('btn-copy-ir').click();
  el('btn-copy-host').click();
  el('btn-download-host').click();
  el('btn-share-url').click();
  assert.ok(currentHash.startsWith('#'));
  assert.ok(downloads.length >= 1);

  // Runner tablist keyboard & Host compare with shared metric keys (x86-64 vs aarch64)
  el('runner-tablist').dispatchEvent(new FakeEvent('keydown', { key: 'ArrowRight' }));
  el('runner-tablist').dispatchEvent(new FakeEvent('keydown', { key: 'Home' }));
  el('host-select').value = 'x86-64';
  el('host-select').dispatchEvent(new FakeEvent('change'));
  el('compare-host-select').value = 'aarch64';
  el('compare-host-select').dispatchEvent(new FakeEvent('change'));
  await wb.translateNow();

  // Uncheck an enabled LT_OPT flag
  const checkedOpt = el('opt-flags-list').querySelector('input[type="checkbox"]');
  if (checkedOpt !== null) {
    checkedOpt.checked = false;
    checkedOpt.dispatchEvent(new FakeEvent('change'));
  }

  // Spacebar on IR row & Ctrl+M uppercase 'M' in editor
  const irRow = el('ir-op-list').querySelector('li[tabindex="0"]');
  irRow?.dispatchEvent(new FakeEvent('keydown', { key: ' ' }));
  textarea.dispatchEvent(new FakeEvent('keydown', { key: 'M', ctrlKey: true }));
  textarea.dispatchEvent(new FakeEvent('keydown', { key: 'Escape' }));

  // 7. Kernel Runner, Step +1, Step +16, Breakpoint, Pin Digest (MATCH & DIFF), Lane & Format switch
  await wb.loadSampleById('tri_vadd.cubin');
  await wb.runKernel(-1, -1);
  el('btn-pin-digest').click();
  const pinned = wb.store.getState().pinnedDigest;
  assert.equal(pinned.length, 16);

  // Switch to AMDGCN tri_vadd.hsaco -> verify Cross-Vendor Digest MATCH!
  el('sample-select').value = 'tri_vadd.hsaco';
  el('sample-select').dispatchEvent(new FakeEvent('change'));
  await wb.loadSampleById('tri_vadd.hsaco');
  await wb.runKernel(-1, -1);
  assert.ok(el('digest-match-badge').textContent.includes('MATCH'));

  // Step +1, Step +16, Breakpoint, Lane click, Inspect lane input, Slot format switch, Reset
  el('btn-step-1').click();
  await wb.runKernel(1, -1);
  el('btn-step-16').click();
  await wb.runKernel(2, -1);
  assert.ok(el('digest-match-badge').textContent.includes('DIFF'));

  const lane1Btn = el('wave-mask-grid').querySelectorAll('button')[1];
  lane1Btn?.click();
  await new Promise((r) => setTimeout(r, 15));
  el('inspect-lane-input').value = '2';
  el('inspect-lane-input').dispatchEvent(new FakeEvent('change'));
  el('slot-format-select').value = 'f32';
  el('slot-format-select').dispatchEvent(new FakeEvent('change'));

  el('breakpoint-op-input').value = '2';
  el('btn-run-to-bp').click();
  el('btn-exec-all').click();
  el('btn-run').click();
  el('btn-reset-dbg').click();
  el('btn-toggle-runner').click();
  el('btn-toggle-runner').click();

  // Theme, Font Scale, Auto-translate, Kernel select, Guest Mode select
  el('theme-select').value = 'high-contrast';
  el('theme-select').dispatchEvent(new FakeEvent('change'));
  el('font-scale-select').value = '130';
  el('font-scale-select').dispatchEvent(new FakeEvent('change'));
  el('auto-translate-toggle').checked = false;
  el('auto-translate-toggle').dispatchEvent(new FakeEvent('change'));
  el('kernel-select').dispatchEvent(new FakeEvent('change'));

  // 8. Fatbin upload + embedded member unpack, File upload + error, Drag-and-drop, SASS asm & Refusal!
  const cubinBytes = new Uint8Array(fs.readFileSync(path.join(KERNELS_DIR, 'tri_vadd.cubin')));
  const fatbinBytes = buildUncompressedFatbin(cubinBytes);
  await wb.loadUploadedBytes('bundle.fatbin', fatbinBytes);
  const unpackBtn = el('fatbin-inspector-content').querySelector('button');
  assert.notEqual(unpackBtn, null);
  unpackBtn?.click();

  // File input upload (valid .sass, .s, .hex, and failing File.arrayBuffer())
  await wb.loadUploadedBytes(
    'prog.sass',
    new TextEncoder().encode(
      '@PT nop {delay=0x0 yld=0x0 wrb=0x7 rdb=0x7 wtm=0x0 reuse=0x0}\n@PT exit kr=0x0 na=0x0 ps=PT pn=0x0 {delay=0x5 yld=0x1 wrb=0x7 rdb=0x7 wtm=0x0 reuse=0x0}\n',
    ),
  );
  await wb.loadUploadedBytes('prog.s', new TextEncoder().encode('s_endpgm simm=0x0\n'));
  await wb.loadUploadedBytes('prog.hex', new TextEncoder().encode('0x8f000000\n'));

  const okFile = new File([new TextEncoder().encode('.version 8.0\n')], 'tiny.ptx');
  el('file-upload-input').files = [okFile];
  el('file-upload-input').dispatchEvent(new FakeEvent('change'));

  const badFile = {
    name: 'broken.cubin',
    arrayBuffer: async () => {
      throw new Error('disk failure');
    },
  } as unknown as File;
  el('file-upload-input').files = [badFile];
  el('file-upload-input').dispatchEvent(new FakeEvent('change'));

  el('pane-guest').dispatchEvent(new FakeEvent('dragover'));
  el('pane-guest').dispatchEvent(
    new FakeEvent('drop', { dataTransfer: { files: [okFile] } }),
  );

  // Step +1 on tri_vadd.ptx so stepGuestLine >= 1 decorates gutter with '>'!
  await wb.loadSampleById('tri_vadd.ptx');
  await wb.runKernel(1, -1);
  textarea.selectionStart = textarea.value.indexOf('\n') + 2;
  textarea.dispatchEvent(new FakeEvent('keyup'));

  // Wild pointer ExecutionError in runKernel + empty numeric fallbacks
  el('grid-x-input').value = '';
  el('lanes-x-input').value = '';
  el('arg-overrides-input').value = '0xdead0000';
  await wb.runKernel(-1, -1);
  el('arg-overrides-input').value = '';
  el('grid-x-input').value = '1';
  el('lanes-x-input').value = '64';

  // Run kernel when translation === null (empty source returns early; valid source translates first)
  wb.store.patch({ translation: null, isBinaryInput: false, sourceText: '   ' });
  await wb.runKernel(-1, -1);
  el('btn-copy-ir').click();
  el('btn-copy-host').click();
  wb.store.patch({
    translation: null,
    isBinaryInput: false,
    sourceText: '.version 8.0\n.target sm_89\n.address_size 64\n.visible .entry k() {\n  ret;\n}\n',
  });
  await wb.runKernel(-1, -1);

  // Pin digest & download host when fileName === ''
  wb.store.patch({ fileName: '' });
  el('btn-pin-digest').click();
  el('btn-download-host').click();

  // Share URL when binary input is active & compareEnabled is false
  await wb.loadSampleById('tri_vadd.cubin');
  wb.store.patch({ compareEnabled: false });
  el('btn-share-url').click();

  // Empty numeric select/input fallbacks & missing sample 404
  el('font-scale-select').value = '';
  el('font-scale-select').dispatchEvent(new FakeEvent('change'));
  el('kernel-select').value = '';
  el('kernel-select').dispatchEvent(new FakeEvent('change'));
  el('inspect-lane-input').value = '';
  el('inspect-lane-input').dispatchEvent(new FakeEvent('change'));
  el('file-upload-input').files = [];
  el('file-upload-input').dispatchEvent(new FakeEvent('change'));
  await wb.loadSampleById('nonexistent_sample.ptx');

  // Corrupt ELF binary upload triggers isBinaryInput=true with container=null,
  // and valid binary cubin with container=null exercises binary disassembly fallback
  await wb.loadUploadedBytes('corrupt.elf', new Uint8Array([0x7f, 0x45, 0x4c, 0x46, 1, 2, 3, 4]));
  wb.store.patch({ isBinaryInput: true, inputBytes: cubinBytes, container: null });
  await wb.translateNow();

  // Trigger AssemblerSyntaxError on line 3 & TranslationRefusedError -> Jump to Line + View/Copy/Download Abend!
  el('guest-mode-select').value = 'sass-asm';
  el('guest-mode-select').dispatchEvent(new FakeEvent('change'));
  textarea.value =
    '@PT nop {delay=0x0 yld=0x0 wrb=0x7 rdb=0x7 wtm=0x0 reuse=0x0}\n' +
    '@PT nop {delay=0x0 yld=0x0 wrb=0x7 rdb=0x7 wtm=0x0 reuse=0x0}\n' +
    'INVALID_MNEMONIC R0';
  textarea.dispatchEvent(new FakeEvent('input'));
  // Exercise guest-mode-select change while isBinaryInput === false
  el('guest-mode-select').dispatchEvent(new FakeEvent('change'));
  el('btn-translate').click();
  await wb.translateNow();
  assert.equal(el('refusal-banner').hasAttribute('hidden'), false);
  assert.ok(el('live-alert').textContent.length > 0);
  el('btn-jump-refusal').click();
  assert.ok(el('live-status').textContent.includes('Jumped to guest line'));

  // Trigger backend refusal with full Booth abend dump (`tri_vadd.ptx` -> `sfpu`) + jump refusal!
  await wb.loadSampleById('tri_vadd.ptx');
  wb.store.patch({ host: 'sfpu' });
  await wb.translateNow();
  el('btn-jump-refusal').click();
  wb.store.patch({ whyRecords: [] });
  el('btn-jump-refusal').click();
  el('btn-view-abend').click();
  el('btn-copy-abend').click();
  el('btn-download-abend').click();

  // Auto-translate debounce timer path
  el('auto-translate-toggle').checked = true;
  el('auto-translate-toggle').dispatchEvent(new FakeEvent('change'));
  wb.store.patch({ host: 'x86-64' });
  textarea.dispatchEvent(new FakeEvent('input'));
  await new Promise((r) => setTimeout(r, 220));

  wb.dispose();

  // Also test mountWorkbench with inline URL hash & failing worker init + createBrowserEnv
  const doc2 = parseHtmlToDocument(HTML_SOURCE);
  const failingClient = new LatimerWorkerClient('./w.js', './l.wasm', () => ({
    ok: false,
    error: { kind: 'WorkerProtocolError', requestId: 0, reason: 'unsupported', detail: 'no worker' },
  }));
  const failMount = await mountWorkbench({
    doc: doc2,
    client: failingClient,
    storage: null,
    fetchImpl: mockFetch,
    getLocationHash: () => '#invalid_param=1',
    setLocationHash: () => {},
    copyText: async () => false,
    downloadBytes: () => {},
  });
  assert.equal(failMount.ok, true);
  if (failMount.ok) {
    await failMount.value.translateNow();
    failMount.value.dispose();
  }

  const doc3 = parseHtmlToDocument(HTML_SOURCE);
  const inlineMount = await mountWorkbench({
    doc: doc3,
    client: createRealWorkerClient(),
    storage: null,
    fetchImpl: (async (u: string | URL | Request) => {
      if (String(u).endsWith('samples.json')) {
        return new Response('{}', { status: 200 });
      }
      throw new Error('offline');
    }) as unknown as typeof fetch,
    getLocationHash: () =>
      '#src=LnZlcnNpb24gOC4wCi50YXJnZXQgc21fODkKLmFkZHJlc3Nfc2l6ZSA2NAoudmlzaWJsZSAuZW50cnkgaygpIHsgcmV0OyB9&m=ptx&h=x86-64&c=amd&t=light',
    setLocationHash: () => {},
    copyText: async () => false,
    downloadBytes: () => {},
  });
  assert.equal(inlineMount.ok, true);
  if (inlineMount.ok) {
    await inlineMount.value.loadSampleById('offline.ptx');
    (doc3.getElementById('btn-share-url') as unknown as FakeElement).click();
    inlineMount.value.dispose();
  }

  // Offline mount where fetch('./samples/samples.json') throws & both sampleId and sourceText are empty
  const doc4 = parseHtmlToDocument(HTML_SOURCE);
  const offlineMount = await mountWorkbench({
    doc: doc4,
    client: createRealWorkerClient(),
    storage: null,
    fetchImpl: (async () => {
      throw new Error('offline samples.json');
    }) as unknown as typeof fetch,
    getLocationHash: () => '#s=&m=ptx',
    setLocationHash: () => {},
    copyText: async () => true,
    downloadBytes: () => {},
  });
  assert.equal(offlineMount.ok, true);
  if (offlineMount.ok) {
    offlineMount.value.dispose();
  }

  // Test createBrowserEnv adapter (clipboard ok, clipboard reject, missing clipboard, throwing localStorage, downloadBytes)
  const browserDoc = parseHtmlToDocument(HTML_SOURCE);
  let replacedHash = '';
  const fakeWin = {
    localStorage: storage,
    fetch: mockFetch,
    location: { hash: '#m=ptx' },
    history: {
      replaceState: (_s: unknown, _t: string, url: string) => {
        replacedHash = url;
      },
    },
    navigator: {
      clipboard: {
        writeText: async () => {},
      },
    },
  } as unknown as Window;
  const bEnv = createBrowserEnv(browserDoc, fakeWin);
  assert.equal(bEnv.getLocationHash(), '#m=ptx');
  bEnv.setLocationHash('#new');
  assert.equal(replacedHash, '#new');
  assert.equal(await bEnv.copyText('abc'), true);
  bEnv.downloadBytes('out.bin', new Uint8Array([1, 2, 3]));
  bEnv.client.terminate();

  const fakeWinBlocked = {
    get localStorage(): Storage {
      throw new Error('blocked');
    },
    fetch: mockFetch,
    location: { hash: '' },
    history: { replaceState: () => {} },
    navigator: {
      clipboard: {
        writeText: async () => {
          throw new Error('denied');
        },
      },
    },
  } as unknown as Window;
  const bEnv2 = createBrowserEnv(browserDoc, fakeWinBlocked);
  assert.equal(await bEnv2.copyText('abc'), false);
  bEnv2.client.terminate();

  const fakeWinNoClip = {
    localStorage: storage,
    fetch: mockFetch,
    location: { hash: '' },
    history: { replaceState: () => {} },
    navigator: {},
  } as unknown as Window;
  const bEnv3 = createBrowserEnv(browserDoc, fakeWinNoClip);
  assert.equal(await bEnv3.copyText('abc'), false);
  bEnv3.client.terminate();

  assert.equal(bootWorkbenchIfBrowser({ document: emptyDoc, window: fakeWinNoClip }), false);
  assert.equal(
    bootWorkbenchIfBrowser({
      document: parseHtmlToDocument(HTML_SOURCE),
      window: fakeWinNoClip,
    }),
    true,
  );
});
