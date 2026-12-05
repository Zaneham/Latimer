/**
 * @file In-Browser Kernel Runner, Lane Debugger (`ltdbg`), Scratch Memory Diff &
 * Observation Trace (`ltrace`) UI (`web/src/ui/runner-drawer.ts`).
 * @module ui/runner-drawer
 */

import type {
  ArgOverride,
  ExecutionReport,
  ScratchDiffRow,
  SlotFormat,
} from '../types.js';
import { formatSlotValue } from '../wasm/bindings.js';

/**
 * Parse comma-separated kernel argument overrides (`buf`, `buf+16`, `0x10`, `42`, `1.5f`).
 *
 * Matches `ltrace -a` conventions: `buf` / `buf+N` maps relative to `SCR + HEAD`
 * (`hi = 0xFFFFFFFF`), `0x...` / integer maps to 64-bit integer, and decimal float
 * (`1.5` or `2.0f`) packs IEEE-754 binary32 bits.
 *
 * @param raw Comma-separated override text from `#arg-overrides-input`.
 * @returns Parsed `ArgOverride[]` array.
 */
export function parseArgOverrides(raw: string): readonly ArgOverride[] {
  const trimmed = raw.trim();
  if (trimmed === '') {
    return [];
  }
  const parts = trimmed.split(',');
  const out: ArgOverride[] = [];

  parts.forEach((part, idx) => {
    const tok = part.trim();
    if (tok === '') {
      return;
    }
    if (tok === 'buf' || tok.startsWith('buf+')) {
      const offStr = tok.startsWith('buf+') ? tok.slice(4) : '0';
      const off = Number.parseInt(offStr, 0) || 0;
      out.push({ index: idx, lo: off >>> 0, hi: 0xffffffff });
      return;
    }
    if (tok.includes('.') || tok.endsWith('f')) {
      const f = Number.parseFloat(tok);
      if (Number.isFinite(f)) {
        const ab = new ArrayBuffer(4);
        const dv = new DataView(ab);
        dv.setFloat32(0, f, true);
        out.push({ index: idx, lo: dv.getUint32(0, true), hi: 0 });
      }
      return;
    }
    const val = Number.parseInt(tok, 0);
    if (Number.isFinite(val)) {
      const big = BigInt(Math.trunc(val));
      const lo = Number(big & 0xffffffffn);
      const hi = Number((big >> 32n) & 0xffffffffn);
      out.push({ index: idx, lo, hi });
    }
  });

  return out;
}

/** Parameters for `renderExecutionSummary`. */
export interface ExecutionSummaryRenderParams {
  /** Owning `Document`. */
  readonly doc: Document;
  /** Summary container (`#runner-summary-box`). */
  readonly summaryBox: HTMLElement;
  /** FNV-1a digest pill badge (`#digest-badge`). */
  readonly digestBadge: HTMLElement;
  /** Cross-vendor `MATCH`/`DIFF` comparison badge (`#digest-match-badge`). */
  readonly matchBadge: HTMLElement;
  /** Latest `ExecutionReport`, or `null` before first run. */
  readonly report: ExecutionReport | null;
  /** Pinned 16-hex-character FNV-1a digest (`''` when unpinned). */
  readonly pinnedDigest: string;
  /** Source kernel label for `pinnedDigest`. */
  readonly pinnedLabel: string;
}

/**
 * Render the execution summary table, 64-bit FNV-1a digest badge, and cross-vendor
 * `MATCH` / `DIFF` comparison badge.
 *
 * @param params Runner summary DOM elements, latest `ExecutionReport`, and pinned digest.
 */
export function renderExecutionSummary(params: ExecutionSummaryRenderParams): void {
  const { doc, summaryBox, digestBadge, matchBadge, report, pinnedDigest, pinnedLabel } = params;

  if (report === null) {
    digestBadge.textContent = 'Digest: —';
    matchBadge.setAttribute('hidden', '');
    const p = doc.createElement('p');
    p.textContent = 'Click "Run Whole Kernel" or "Step +1 Op" to evaluate the lowered Lingua block deterministically in WebAssembly.';
    summaryBox.replaceChildren(p);
    return;
  }

  digestBadge.textContent = `FNV-1a: ${report.digest}`;

  if (pinnedDigest !== '') {
    matchBadge.removeAttribute('hidden');
    if (pinnedDigest === report.digest) {
      matchBadge.className = 'pill-badge badge--match';
      matchBadge.textContent = `MATCH vs ${pinnedLabel} (${pinnedDigest})`;
    } else {
      matchBadge.className = 'pill-badge badge--diff';
      matchBadge.textContent = `! DIFF vs ${pinnedLabel} (${pinnedDigest})`;
    }
  } else {
    matchBadge.setAttribute('hidden', '');
  }

  const tbl = doc.createElement('table');
  tbl.className = 'data-table';
  const tbody = doc.createElement('tbody');
  const rows: [string, string][] = [
    ['Status', report.hit ? `Paused at IR op #${report.op} (lane ${report.lane})` : 'Completed'],
    ['Operations Executed', String(report.ran)],
    ['Modified Scratch Bytes', `${report.totalChangedBytes} B across ${report.nbuf} buffer(s) (stride ${report.gap} B)`],
    ['64-bit FNV-1a Digest', report.digest],
  ];
  for (const [k, v] of rows) {
    const tr = doc.createElement('tr');
    const th = doc.createElement('th');
    th.textContent = k;
    const td = doc.createElement('td');
    td.textContent = v;
    tr.appendChild(th);
    tr.appendChild(td);
    tbody.appendChild(tr);
  }
  tbl.appendChild(tbody);
  summaryBox.replaceChildren(tbl);
}

/** Parameters for `renderLaneInspector`. */
export interface LaneInspectorRenderParams {
  /** Owning `Document`. */
  readonly doc: Document;
  /** Wave execution mask bit-grid container (`#wave-mask-grid`). */
  readonly maskGrid: HTMLElement;
  /** Per-lane SSA value slot table container (`#lane-slots-container`). */
  readonly slotsContainer: HTMLElement;
  /** Latest `ExecutionReport`, or `null`. */
  readonly report: ExecutionReport | null;
  /** Low 32-bit SSA slot words from the previous debugger step. */
  readonly prevSlotsLo: readonly number[];
  /** High 32-bit SSA slot words from the previous debugger step. */
  readonly prevSlotsHi: readonly number[];
  /** Currently inspected linear lane index. */
  readonly selectedLane: number;
  /** Total work-group lane count (`launch.lx`). */
  readonly totalLanes: number;
  /** Active SSA value display format. */
  readonly format: SlotFormat;
  /** Callback fired when the user clicks a lane button in `maskGrid`. */
  readonly onSelectLane: (lane: number) => void;
}

/**
 * Render the 64-lane wave active-mask bit-grid and per-lane SSA value slot table.
 *
 * @param params Lane inspector DOM elements, active `ExecutionReport`, previous slot values,
 *               selected lane, format, and lane-switch callback.
 */
export function renderLaneInspector(params: LaneInspectorRenderParams): void {
  const {
    doc,
    maskGrid,
    slotsContainer,
    report,
    prevSlotsLo,
    prevSlotsHi,
    selectedLane,
    totalLanes,
    format,
    onSelectLane,
  } = params;

  if (report === null) {
    maskGrid.replaceChildren();
    slotsContainer.replaceChildren();
    return;
  }

  // 1. Wave active execution mask bit-grid (up to 64 lanes in the wave containing selectedLane)
  const waveBase = (selectedLane >>> 0) & ~63;
  const waveEnd = Math.min(totalLanes, waveBase + 64);
  const maskFrag = doc.createDocumentFragment();
  for (let ln = waveBase; ln < waveEnd; ln++) {
    const bitIdx = ln - waveBase;
    const word = bitIdx < 32 ? report.activeMaskLo : report.activeMaskHi;
    const shift = bitIdx < 32 ? bitIdx : bitIdx - 32;
    const isActive = ((word >>> shift) & 1) !== 0;

    const btn = doc.createElement('button');
    btn.type = 'button';
    btn.className = 'lane-bit';
    btn.setAttribute('data-active', isActive ? 'true' : 'false');
    btn.setAttribute('data-selected', ln === selectedLane ? 'true' : 'false');
    btn.setAttribute(
      'aria-label',
      `Lane ${ln}: ${isActive ? 'active (exec=1)' : 'inactive (exec=0)'}`,
    );
    btn.textContent = `${isActive ? '●' : '○'}${ln}`;
    btn.addEventListener('click', () => {
      onSelectLane(ln);
    });
    maskFrag.appendChild(btn);
  }
  maskGrid.replaceChildren(maskFrag);

  // 2. SSA value slots table (highlighting slots written on the latest step)
  const tbl = doc.createElement('table');
  tbl.className = 'data-table';
  const thead = doc.createElement('thead');
  const hr = doc.createElement('tr');
  for (const h of ['SSA Slot', `Lane ${selectedLane} (${format})`, 'Raw 64-bit Hex', 'Delta']) {
    const th = doc.createElement('th');
    th.textContent = h;
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  tbl.appendChild(thead);

  const tbody = doc.createElement('tbody');
  for (const [v, lo] of report.laneSlotsLo.entries()) {
    const hi = report.laneSlotsHi[v] as number;
    const prevLo = prevSlotsLo[v];
    const prevHi = prevSlotsHi[v];
    const changed =
      prevLo !== undefined && prevHi !== undefined && (prevLo !== lo || prevHi !== hi);

    const tr = doc.createElement('tr');
    if (changed) {
      tr.className = 'cell-modified';
    }

    const tdSlot = doc.createElement('td');
    tdSlot.textContent = `v${v}`;
    tr.appendChild(tdSlot);

    const tdFmt = doc.createElement('td');
    tdFmt.textContent = formatSlotValue(lo, hi, format);
    tr.appendChild(tdFmt);

    const tdHex = doc.createElement('td');
    tdHex.textContent = formatSlotValue(lo, hi, 'hex');
    tr.appendChild(tdHex);

    const tdDelta = doc.createElement('td');
    tdDelta.textContent = changed ? '* WRITE' : '';
    tr.appendChild(tdDelta);

    tbody.appendChild(tr);
  }
  tbl.appendChild(tbody);
  slotsContainer.replaceChildren(tbl);
}

/**
 * Render the 16-byte modified scratch memory diff viewer (`#memory-diff-container`).
 *
 * @param doc Owning `Document`.
 * @param containerEl Target `<div>`.
 * @param diffs Extracted 16-byte diff rows comparing `SEED` vs `SCR`.
 */
export function renderMemoryDiffTable(
  doc: Document,
  containerEl: HTMLElement,
  diffs: readonly ScratchDiffRow[],
): void {
  if (diffs.length === 0) {
    const p = doc.createElement('p');
    p.textContent = 'No modified scratch memory rows yet (unchanged from seed).';
    containerEl.replaceChildren(p);
    return;
  }

  const tbl = doc.createElement('table');
  tbl.className = 'data-table';
  const thead = doc.createElement('thead');
  const hr = doc.createElement('tr');
  for (const h of ['Offset', 'Buffer', 'After (16 bytes)', 'First Word (f32 / i32)']) {
    const th = doc.createElement('th');
    th.textContent = h;
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  tbl.appendChild(thead);

  const tbody = doc.createElement('tbody');
  for (const row of diffs) {
    const tr = doc.createElement('tr');

    const tdOff = doc.createElement('td');
    tdOff.textContent = `0x${row.offset.toString(16).padStart(6, '0')}`;
    tr.appendChild(tdOff);

    const tdBuf = doc.createElement('td');
    tdBuf.textContent = row.bufferIndex >= 0 ? `buf #${row.bufferIndex}` : 'scratch';
    tr.appendChild(tdBuf);

    const afterDv = new DataView(
      row.afterBytes.buffer,
      row.afterBytes.byteOffset,
      row.afterBytes.byteLength,
    );
    const beforeDv = new DataView(
      row.beforeBytes.buffer,
      row.beforeBytes.byteOffset,
      row.beforeBytes.byteLength,
    );
    const tdBytes = doc.createElement('td');
    for (let k = 0; k < 16; k++) {
      const b = afterDv.getUint8(k);
      const changed = b !== beforeDv.getUint8(k);
      const sp = doc.createElement('span');
      if (changed) {
        sp.className = 'cell-modified';
      }
      sp.textContent = `${k > 0 ? ' ' : ''}${b.toString(16).padStart(2, '0')}`;
      tdBytes.appendChild(sp);
    }
    tr.appendChild(tdBytes);

    const f0 = afterDv.getFloat32(0, true);
    const i0 = afterDv.getInt32(0, true);
    const tdInterp = doc.createElement('td');
    tdInterp.textContent = `${f0.toExponential(4)} / ${i0}`;
    tr.appendChild(tdInterp);

    tbody.appendChild(tr);
  }
  tbl.appendChild(tbody);
  containerEl.replaceChildren(tbl);
}

/**
 * Render the `lt_obs` observation event stream (`#obs-events-container`).
 *
 * @param doc Owning `Document`.
 * @param containerEl Target `<div>`.
 * @param countersBadge `#obs-counters-badge` element.
 * @param report Latest `ExecutionReport` (or `null`).
 */
export function renderObsTrace(
  doc: Document,
  containerEl: HTMLElement,
  countersBadge: HTMLElement,
  report: ExecutionReport | null,
): void {
  if (report === null) {
    countersBadge.textContent = '0 events';
    containerEl.replaceChildren();
    return;
  }

  countersBadge.textContent = `seen ${report.obsTotal} · kept ${report.obsKept} · lost ${report.obsLost}`;
  if (report.events.length === 0) {
    const p = doc.createElement('p');
    p.textContent = 'No observation events captured under the selected classes.';
    containerEl.replaceChildren(p);
    return;
  }

  const tbl = doc.createElement('table');
  tbl.className = 'data-table';
  const thead = doc.createElement('thead');
  const hr = doc.createElement('tr');
  for (const h of ['#', 'Event', 'Lane', 'IR @', 'a', 'b']) {
    const th = doc.createElement('th');
    th.textContent = h;
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  tbl.appendChild(thead);

  const tbody = doc.createElement('tbody');
  report.events.forEach((ev, idx) => {
    const tr = doc.createElement('tr');
    for (const val of [
      String(idx),
      ev.ev,
      String(ev.lane),
      String(ev.at),
      String(ev.a),
      String(ev.b),
    ]) {
      const td = doc.createElement('td');
      td.textContent = val;
      tr.appendChild(td);
    }
    tbody.appendChild(tr);
  });
  tbl.appendChild(tbody);
  containerEl.replaceChildren(tbl);
}
