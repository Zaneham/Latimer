/**
 * @file Multi-Host Backend Output Explorer (`web/src/ui/host-pane.ts`) — renders all 8
 * Latimer host backends (`x86-64`, `aarch64`, `rv64`, `z/HLASM`, `SPIR-V`, `AMDGCN`,
 * `NVIDIA SASS`, `Tensix SFPU`), side-by-side host comparison, hex dumps, and metrics.
 * @module ui/host-pane
 */

import { hostToHighlightLanguage } from '../highlight/index.js';
import type { SyntaxHighlighter } from '../highlight/index.js';
import type { HostEmitOutput } from '../types.js';

/**
 * Format a `Uint8Array` artefact into classic 16-byte hexadecimal + ASCII dump lines.
 *
 * @param bytes Binary artefact bytes (capped to first 4096 bytes for responsive rendering).
 * @returns Multi-line hex dump string.
 */
export function formatHexDump(bytes: Uint8Array): string {
  if (bytes.byteLength === 0) {
    return '// 0 bytes\n';
  }
  const limit = Math.min(bytes.byteLength, 4096);
  const lines: string[] = [];
  for (let off = 0; off < limit; off += 16) {
    const hexCols: string[] = [];
    let ascii = '';
    for (let k = 0; k < 16; k++) {
      if (off + k < limit) {
        const b = bytes[off + k] as number;
        hexCols.push(b.toString(16).padStart(2, '0'));
        ascii += b >= 32 && b <= 126 ? String.fromCharCode(b) : '.';
      } else {
        hexCols.push('  ');
      }
    }
    lines.push(`${off.toString(16).padStart(6, '0')}  ${hexCols.join(' ')}  |${ascii}|`);
  }
  if (bytes.byteLength > limit) {
    lines.push(`// ... (${bytes.byteLength - limit} more bytes omitted; Download Artefact for full binary)`);
  }
  return lines.join('\n');
}

/** Parameters for `renderHostPane`. */
export interface HostPaneRenderParams {
  /** Owning `Document`. */
  readonly doc: Document;
  /** Header summary badge element (`#host-summary-badge`). */
  readonly summaryBadge: HTMLElement;
  /** Split comparison grid container (`#host-compare-grid`). */
  readonly compareGrid: HTMLElement;
  /** Primary host `<code>` target (`#host-primary-code`). */
  readonly primaryCodeEl: HTMLElement;
  /** Comparison host `<pre>` wrapper (`#host-compare-pre`). */
  readonly comparePreEl: HTMLElement;
  /** Comparison host `<code>` target (`#host-compare-code`). */
  readonly compareCodeEl: HTMLElement;
  /** Hexadecimal dump `<code>` target (`#host-hex-code`). */
  readonly hexCodeEl: HTMLElement;
  /** Backend stats table container (`#host-stats-content`). */
  readonly statsContainer: HTMLElement;
  /** Shared `SyntaxHighlighter` instance. */
  readonly highlighter: SyntaxHighlighter;
  /** Primary emitted host bundle, or `null`. */
  readonly primary: HostEmitOutput | null;
  /** Secondary comparison host bundle, or `null`. */
  readonly compare: HostEmitOutput | null;
  /** Whether Compare Two Hosts mode is enabled. */
  readonly compareEnabled: boolean;
}

/**
 * Render primary (and optional comparison) host code, hex dump, and backend metrics table.
 *
 * @param params Host pane DOM targets, `SyntaxHighlighter`, and emitted host bundles.
 */
export function renderHostPane(params: HostPaneRenderParams): void {
  const {
    doc,
    summaryBadge,
    compareGrid,
    primaryCodeEl,
    comparePreEl,
    compareCodeEl,
    hexCodeEl,
    statsContainer,
    highlighter,
    primary,
    compare,
    compareEnabled,
  } = params;

  if (primary === null) {
    summaryBadge.textContent = 'No output';
    primaryCodeEl.replaceChildren();
    compareCodeEl.replaceChildren();
    hexCodeEl.replaceChildren();
    statsContainer.replaceChildren();
    return;
  }

  summaryBadge.textContent = `${primary.host} · ${primary.metrics.codeBytes} B (${primary.metrics.ext})`;
  highlighter.render(
    'host-primary',
    doc,
    primaryCodeEl,
    hostToHighlightLanguage(primary.host),
    primary.text,
  );

  const cmp = compareEnabled ? compare : null;
  compareGrid.setAttribute('data-compare', cmp !== null ? 'true' : 'false');
  if (cmp !== null) {
    comparePreEl.removeAttribute('hidden');
    highlighter.render(
      'host-compare',
      doc,
      compareCodeEl,
      hostToHighlightLanguage(cmp.host),
      cmp.text,
    );
  } else {
    comparePreEl.setAttribute('hidden', '');
    highlighter.clearPane('host-compare');
    compareCodeEl.replaceChildren();
  }

  const hexDump = formatHexDump(primary.binary);
  highlighter.render('host-hex', doc, hexCodeEl, 'diag', hexDump);

  // Render structured stats table
  const tbl = doc.createElement('table');
  tbl.className = 'data-table';
  const thead = doc.createElement('thead');
  const hr = doc.createElement('tr');
  for (const col of ['Metric', primary.host, ...(cmp !== null ? [cmp.host] : [])]) {
    const th = doc.createElement('th');
    th.textContent = col;
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  tbl.appendChild(thead);

  const tbody = doc.createElement('tbody');
  const baseRows: [string, string, string][] = [
    [
      'Code Bytes',
      String(primary.metrics.codeBytes),
      cmp !== null ? String(cmp.metrics.codeBytes) : '—',
    ],
    [
      'Artefact Bytes',
      `${primary.metrics.artefactBytes} (${primary.metrics.ext})`,
      cmp !== null ? `${cmp.metrics.artefactBytes} (${cmp.metrics.ext})` : '—',
    ],
  ];

  for (const [k, v] of Object.entries(primary.metrics.details)) {
    const fmt = formatMetricDetail(v);
    const cmpVal = cmp !== null ? cmp.metrics.details[k] : undefined;
    baseRows.push([k, fmt, cmpVal !== undefined ? formatMetricDetail(cmpVal) : '—']);
  }

  for (const [label, v1, v2] of baseRows) {
    const tr = doc.createElement('tr');
    const tdK = doc.createElement('td');
    tdK.textContent = label;
    tr.appendChild(tdK);

    const tdV1 = doc.createElement('td');
    tdV1.textContent = v1;
    tr.appendChild(tdV1);

    if (cmp !== null) {
      const tdV2 = doc.createElement('td');
      tdV2.textContent = v2;
      tr.appendChild(tdV2);
    }
    tbody.appendChild(tr);
  }
  tbl.appendChild(tbody);
  statsContainer.replaceChildren(tbl);
}

/**
 * Format a scalar or nested capability/ISA map metric into concise prose.
 *
 * @param val Metric value from `HostMetrics.details`.
 * @returns Readable summary string.
 */
function formatMetricDetail(
  val: number | string | Readonly<Record<string, number>>,
): string {
  if (typeof val === 'number' || typeof val === 'string') {
    return String(val);
  }
  const active = Object.entries(val)
    .filter(([, n]) => n !== 0)
    .map(([k, n]) => `${k}:${n}`);
  return active.length > 0 ? active.join(', ') : 'baseline (none)';
}
