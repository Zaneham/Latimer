/**
 * @file Refusal (`lt_why`), Provenance (`lt_prov`), Booth Abend Dump (`lt_abd`),
 * and Searchable 318-Code Catalogue Panel (`web/src/ui/why-panel.ts`).
 * @module ui/why-panel
 */

import { formatLatimerError } from '../error.js';
import type { LatimerWebError } from '../error.js';
import type { SyntaxHighlighter } from '../highlight/index.js';
import type { OptCatalogue, WhyCatalogue, WhyRecord } from '../types.js';

/** Parameters for `renderWhyPanel`. */
export interface WhyPanelRenderParams {
  /** Owning `Document`. */
  readonly doc: Document;
  /** Non-intrusive top diagnostic banner (`#refusal-banner`). */
  readonly bannerEl: HTMLElement;
  /** Refusal code heading inside the banner (`#refusal-banner-title`). */
  readonly bannerTitle: HTMLElement;
  /** Refusal prose detail inside the banner (`#refusal-banner-detail`). */
  readonly bannerDetail: HTMLElement;
  /** Structured `WhyRecord[]` and provenance table container (`#why-records-container`). */
  readonly recordsContainer: HTMLElement;
  /** Booth-format abend dump `<code>` element (`#abend-dump-code`). */
  readonly abendCodeEl: HTMLElement;
  /** Shared `SyntaxHighlighter` instance. */
  readonly highlighter: SyntaxHighlighter;
  /** Active `LatimerWebError`, or `null` when clean. */
  readonly activeError: LatimerWebError | null;
  /** Structured `lt_why` refusal records. */
  readonly records: readonly WhyRecord[];
  /** Formatted Booth-compatible abend dump string. */
  readonly abendDump: string;
  /** Loaded 318-code refusal and provenance catalogue. */
  readonly whyCatalogue: WhyCatalogue | null;
}

/**
 * Render the structured refusal banner, `WhyRecord[]` table, provenance citations,
 * and Booth-compatible abend dump (`lt_abd`).
 *
 * @param params Refusal banner & panel DOM elements, active error, records, and abend dump.
 */
export function renderWhyPanel(params: WhyPanelRenderParams): void {
  const {
    doc,
    bannerEl,
    bannerTitle,
    bannerDetail,
    recordsContainer,
    abendCodeEl,
    highlighter,
    activeError,
    records,
    abendDump,
    whyCatalogue,
  } = params;

  if (activeError === null && records.length === 0) {
    bannerEl.setAttribute('hidden', '');
    const p = doc.createElement('p');
    p.textContent = 'No refusals recorded. All stages completed cleanly.';
    recordsContainer.replaceChildren(p);
    highlighter.render('abend-dump', doc, abendCodeEl, 'diag', '// Clean — no abend dump.\n');
    return;
  }

  bannerEl.removeAttribute('hidden');
  const first = records[0];
  bannerTitle.textContent = first !== undefined ? `! [${first.name} #${first.code}]` : '! Diagnostic';
  bannerDetail.textContent =
    activeError !== null ? formatLatimerError(activeError) : (first as WhyRecord).text;

  const frag = doc.createDocumentFragment();
  if (records.length > 0) {
    const tbl = doc.createElement('table');
    tbl.className = 'data-table';
    const thead = doc.createElement('thead');
    const hr = doc.createElement('tr');
    for (const h of ['Code', '#', 'Stage', 'Offset/Line', 'What', 'Params (a, b)', 'Reason']) {
      const th = doc.createElement('th');
      th.textContent = h;
      hr.appendChild(th);
    }
    thead.appendChild(hr);
    tbl.appendChild(thead);

    const tbody = doc.createElement('tbody');
    for (const r of records) {
      const tr = doc.createElement('tr');
      const cells = [
        `[${r.name}]`,
        String(r.code),
        r.stage,
        `@${r.at}`,
        r.what || '—',
        `${r.a}, ${r.b}`,
        r.text,
      ];
      cells.forEach((val, idx) => {
        const td = doc.createElement('td');
        if (idx === 0) {
          td.setAttribute('data-refusal', 'true');
        }
        td.textContent = val;
        tr.appendChild(td);
      });
      tbody.appendChild(tr);
    }
    tbl.appendChild(tbody);
    frag.appendChild(tbl);
  }

  if (whyCatalogue !== null && whyCatalogue.provenance.length > 0) {
    const details = doc.createElement('details');
    const summary = doc.createElement('summary');
    summary.textContent = `Table Provenance Citations (${whyCatalogue.provenance.length} spec tables)`;
    details.appendChild(summary);

    const ptbl = doc.createElement('table');
    ptbl.className = 'data-table';
    const pbody = doc.createElement('tbody');
    for (const prov of whyCatalogue.provenance) {
      const tr = doc.createElement('tr');
      for (const col of [prov.isa, prov.table, prov.source]) {
        const td = doc.createElement('td');
        td.textContent = col;
        tr.appendChild(td);
      }
      pbody.appendChild(tr);
    }
    ptbl.appendChild(pbody);
    details.appendChild(ptbl);
    frag.appendChild(details);
  }

  recordsContainer.replaceChildren(frag);
  highlighter.render(
    'abend-dump',
    doc,
    abendCodeEl,
    'diag',
    abendDump !== '' ? abendDump : '// No abend dump captured for this diagnostic.\n',
  );
}

/**
 * Render the searchable Refusal & Environment Catalogue modal (`#catalogue-table-wrap`).
 *
 * Mirrors `./ltrun --env` and `spec/why/codes.spec` in the browser.
 *
 * @param doc Owning `Document`.
 * @param containerEl `#catalogue-table-wrap` container.
 * @param whyCatalogue Loaded 318-code `WhyCatalogue` (or `null`).
 * @param optCatalogue Loaded `OptCatalogue` (or `null`).
 * @param searchQuery Search string filtering code name, numeric ID, stage, or text.
 */
export function renderRefusalCatalogue(
  doc: Document,
  containerEl: HTMLElement,
  whyCatalogue: WhyCatalogue | null,
  optCatalogue: OptCatalogue | null,
  searchQuery: string,
): void {
  if (whyCatalogue === null) {
    containerEl.replaceChildren();
    return;
  }

  const q = searchQuery.trim().toLowerCase();
  const frag = doc.createDocumentFragment();

  const filtered = whyCatalogue.codes.filter(
    (c) =>
      q === '' ||
      c.name.toLowerCase().includes(q) ||
      String(c.code).includes(q) ||
      c.stage.toLowerCase().includes(q) ||
      c.text.toLowerCase().includes(q),
  );

  const tbl = doc.createElement('table');
  tbl.className = 'data-table';
  const thead = doc.createElement('thead');
  const hr = doc.createElement('tr');
  for (const h of ['#', 'Code', 'Stage', 'Abend ID', 'Explanation']) {
    const th = doc.createElement('th');
    th.textContent = h;
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  tbl.appendChild(thead);

  const tbody = doc.createElement('tbody');
  for (const c of filtered) {
    const tr = doc.createElement('tr');
    for (const val of [String(c.code), c.name, c.stage, c.abdName, c.text]) {
      const td = doc.createElement('td');
      td.textContent = val;
      tr.appendChild(td);
    }
    tbody.appendChild(tr);
  }
  tbl.appendChild(tbody);
  frag.appendChild(tbl);

  if (optCatalogue !== null && optCatalogue.knobs.length > 0 && q === '') {
    const details = doc.createElement('details');
    details.open = true;
    const sum = doc.createElement('summary');
    sum.textContent = `Environment Knobs (${optCatalogue.knobs.length})`;
    details.appendChild(sum);

    const ktbl = doc.createElement('table');
    ktbl.className = 'data-table';
    const kbody = doc.createElement('tbody');
    for (const kn of optCatalogue.knobs) {
      const tr = doc.createElement('tr');
      const tdN = doc.createElement('td');
      tdN.textContent = kn.name;
      const tdT = doc.createElement('td');
      tdT.textContent = kn.text;
      tr.appendChild(tdN);
      tr.appendChild(tdT);
      kbody.appendChild(tr);
    }
    ktbl.appendChild(kbody);
    details.appendChild(ktbl);
    frag.appendChild(details);
  }

  containerEl.replaceChildren(frag);
}
