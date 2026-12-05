/**
 * @file Guest Input Pane UI (`web/src/ui/guest-pane.ts`) — curated sample picker,
 * auto-detected binary/fatbin/source upload, ELF64 & parameter layout inspector,
 * embedded fatbin image picker, and SASS/AMDGCN round-trip badge.
 * @module ui/guest-pane
 */

import type {
  ContainerInspection,
  FatbinMember,
  GuestInputMode,
  KernelSummary,
  RoundTripReport,
  SampleEntry,
} from '../types.js';
import { hasElfMagic, hasFatbinMagic } from '../worker/latimer.worker.js';

/**
 * Populate `<select id="sample-select">` with `<optgroup>` categories from `samples`.
 *
 * @param doc Owning `Document`.
 * @param selectEl Target `<select>` element.
 * @param samples Staged sample metadata entries from `samples.json`.
 * @param selectedId Currently active sample ID.
 */
export function populateSampleSelect(
  doc: Document,
  selectEl: HTMLSelectElement,
  samples: readonly SampleEntry[],
  selectedId: string,
): void {
  const groups = new Map<string, SampleEntry[]>();
  for (const s of samples) {
    let list = groups.get(s.group);
    if (list === undefined) {
      list = [];
      groups.set(s.group, list);
    }
    list.push(s);
  }

  const frag = doc.createDocumentFragment();
  for (const [groupName, items] of groups.entries()) {
    const optGroup = doc.createElement('optgroup');
    optGroup.label = groupName;
    for (const item of items) {
      const opt = doc.createElement('option');
      opt.value = item.id;
      opt.textContent = item.title;
      if (item.id === selectedId) {
        opt.selected = true;
      }
      optGroup.appendChild(opt);
    }
    frag.appendChild(optGroup);
  }
  selectEl.replaceChildren(frag);
}

/**
 * Populate `<select id="kernel-select">` from inspected container kernels.
 *
 * @param doc Owning `Document`.
 * @param selectEl Kernel `<select>` dropdown.
 * @param kernels Discovered kernels/entrypoints in the current container.
 * @param activeIndex Currently selected kernel index.
 */
export function populateKernelSelect(
  doc: Document,
  selectEl: HTMLSelectElement,
  kernels: readonly KernelSummary[],
  activeIndex: number,
): void {
  const frag = doc.createDocumentFragment();
  if (kernels.length === 0) {
    const opt = doc.createElement('option');
    opt.value = '0';
    opt.textContent = '0: (default)';
    frag.appendChild(opt);
  } else {
    kernels.forEach((k, idx) => {
      const opt = doc.createElement('option');
      opt.value = String(k.index);
      opt.textContent = `${idx}: ${k.name}`;
      if (k.index === activeIndex) {
        opt.selected = true;
      }
      frag.appendChild(opt);
    });
  }
  selectEl.replaceChildren(frag);
}

/**
 * Auto-detect binary vs text format and suggested `GuestInputMode` from filename and bytes.
 *
 * @param fileName Uploaded or sample file name.
 * @param bytes Raw payload bytes.
 * @returns `{ isBinary, mode, badgeLabel }` classification.
 */
export function detectUploadedFormat(
  fileName: string,
  bytes: Uint8Array,
): { readonly isBinary: boolean; readonly mode: GuestInputMode; readonly badgeLabel: string } {
  const lower = fileName.toLowerCase();
  if (hasElfMagic(bytes)) {
    const badgeLabel = lower.endsWith('.hsaco') ? 'AMDGCN ELF' : lower.endsWith('.cubin') ? 'SASS CUBIN' : 'ELF64';
    return { isBinary: true, mode: 'auto', badgeLabel };
  }
  if (hasFatbinMagic(bytes) || lower.endsWith('.fatbin') || lower.endsWith('.dll') || lower.endsWith('.so')) {
    return { isBinary: true, mode: 'auto', badgeLabel: 'FATBIN' };
  }
  if (lower.endsWith('.sass')) {
    return { isBinary: false, mode: 'sass-asm', badgeLabel: 'SASS ASM' };
  }
  if (lower.endsWith('.s')) {
    return { isBinary: false, mode: 'gcn-asm', badgeLabel: 'GCN ASM' };
  }
  if (lower.endsWith('.ttx') || lower.endsWith('.hex')) {
    return { isBinary: false, mode: 'ttx-hex', badgeLabel: 'TENSIX HEX' };
  }
  return { isBinary: false, mode: 'ptx', badgeLabel: 'PTX' };
}

/**
 * Update the SASS/AMDGCN `decode -> print -> re-assemble -> bit-diff` badge (`ltas -r`).
 *
 * @param badgeEl Target badge element (`#roundtrip-badge`).
 * @param report Optional `RoundTripReport` (or `null` when not in assembler mode).
 */
export function renderRoundTripBadge(
  badgeEl: HTMLElement,
  report: RoundTripReport | null,
): void {
  if (report === null) {
    badgeEl.setAttribute('hidden', '');
    badgeEl.className = 'pill-badge';
    badgeEl.textContent = '';
    return;
  }
  badgeEl.removeAttribute('hidden');
  if (report.mismatches === 0) {
    badgeEl.className = 'pill-badge badge--match';
    badgeEl.textContent = `Round-trip MATCH (${report.exact}/${report.total})`;
  } else {
    badgeEl.className = 'pill-badge badge--diff';
    badgeEl.textContent = `! Round-trip DIFF (${report.mismatches}/${report.total} differ)`;
  }
}

/**
 * Render the ELF64 & Kernel Parameter Layout inspector (`#elf-inspector-content`).
 *
 * @param doc Owning `Document`.
 * @param containerEl Target container `<div>`.
 * @param info Parsed `ContainerInspection` (or `null`).
 */
export function renderElfInspector(
  doc: Document,
  containerEl: HTMLElement,
  info: ContainerInspection | null,
): void {
  if (info === null) {
    const p = doc.createElement('p');
    p.textContent = 'No container metadata available for the current input.';
    containerEl.replaceChildren(p);
    return;
  }

  const frag = doc.createDocumentFragment();

  // Summary table
  const summaryTbl = createTable(doc, ['Property', 'Value'], [
    ['ISA', info.isa.toUpperCase()],
    ['Target', `${info.targetName} (#${info.target})`],
    ['ELF Machine / ABI', `${info.machine} / ${info.abi}`],
    ['ELF e_flags', `0x${info.eflags.toString(16)}`],
    ['Kernels / Sections / Symbols', `${info.kernels.length} / ${info.sections.length} / ${info.symbols.length}`],
  ]);
  frag.appendChild(summaryTbl);

  // Kernel parameter layout
  for (const k of info.kernels) {
    const details = doc.createElement('details');
    details.open = true;
    const summary = doc.createElement('summary');
    summary.textContent = `Kernel "${k.name}" — ${k.params} params (${k.paramBytes} B), smem ${k.smem} B, lmem ${k.lmem} B`;
    details.appendChild(summary);
    if (k.paramLayout.length > 0) {
      details.appendChild(
        createTable(
          doc,
          ['#', 'Offset', 'Size (B)', 'Kind'],
          k.paramLayout.map((p, idx) => [
            String(idx),
            `+${p.offset}`,
            String(p.size),
            p.kind,
          ]),
        ),
      );
    }
    frag.appendChild(details);
  }

  if (info.sections.length > 0) {
    const secDetails = doc.createElement('details');
    const sum = doc.createElement('summary');
    sum.textContent = `ELF Sections (${info.sections.length})`;
    secDetails.appendChild(sum);
    secDetails.appendChild(
      createTable(
        doc,
        ['Name', 'Type', 'Offset', 'Size', 'Flags'],
        info.sections.map((s) => [
          s.name,
          String(s.type),
          `0x${s.off.toString(16)}`,
          `${s.size} B`,
          `0x${s.flags.toString(16)}`,
        ]),
      ),
    );
    frag.appendChild(secDetails);
  }

  if (info.symbols.length > 0) {
    const symDetails = doc.createElement('details');
    const sum = doc.createElement('summary');
    sum.textContent = `ELF Symbols (${info.symbols.length})`;
    symDetails.appendChild(sum);
    symDetails.appendChild(
      createTable(
        doc,
        ['Name', 'Value', 'Size', 'Section', 'Info'],
        info.symbols.map((s) => [
          s.name || '(unnamed)',
          `0x${s.val.toString(16)}`,
          `${s.size} B`,
          String(s.sect),
          `0x${s.info.toString(16)}`,
        ]),
      ),
    );
    frag.appendChild(symDetails);
  }

  if (info.relocations.length > 0) {
    const relDetails = doc.createElement('details');
    const sum = doc.createElement('summary');
    sum.textContent = `ELF Relocations (${info.relocations.length})`;
    relDetails.appendChild(sum);
    relDetails.appendChild(
      createTable(
        doc,
        ['Section', 'Offset', 'Type', 'Symbol', 'Addend'],
        info.relocations.map((r) => [
          String(r.sect),
          `0x${r.off.toString(16)}`,
          String(r.type),
          r.symName || `#${r.sym}`,
          String(r.add),
        ]),
      ),
    );
    frag.appendChild(relDetails);
  }

  containerEl.replaceChildren(frag);
}

/**
 * Render the embedded NVIDIA fatbin image picker (`#fatbin-inspector-content`).
 *
 * @param doc Owning `Document`.
 * @param containerEl Target container `<div>`.
 * @param members Unpacked fatbin member descriptors.
 * @param onSelectMember Callback invoked when user selects a member to unpack & translate.
 */
export function renderFatbinInspector(
  doc: Document,
  containerEl: HTMLElement,
  members: readonly FatbinMember[],
  onSelectMember: (memberIndex: number) => void,
): void {
  if (members.length === 0) {
    const p = doc.createElement('p');
    p.textContent = 'Upload a .fatbin, .dll, or .so carrying NVIDIA fatbin sections to unpack embedded cubins or PTX.';
    containerEl.replaceChildren(p);
    return;
  }

  const tbl = doc.createElement('table');
  tbl.className = 'data-table';
  const thead = doc.createElement('thead');
  const hr = doc.createElement('tr');
  for (const h of ['#', 'Kind', 'SM Arch', 'Compressed', 'Uncompressed', 'Action']) {
    const th = doc.createElement('th');
    th.textContent = h;
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  tbl.appendChild(thead);

  const tbody = doc.createElement('tbody');
  for (const m of members) {
    const tr = doc.createElement('tr');
    const cells = [
      String(m.index),
      m.kind.toUpperCase(),
      `sm_${m.arch}`,
      `${m.compressedSize} B`,
      `${m.uncompressedSize} B`,
    ];
    for (const txt of cells) {
      const td = doc.createElement('td');
      td.textContent = txt;
      tr.appendChild(td);
    }
    const actionTd = doc.createElement('td');
    const btn = doc.createElement('button');
    btn.type = 'button';
    btn.textContent = 'Unpack & Translate';
    btn.addEventListener('click', () => {
      onSelectMember(m.index);
    });
    actionTd.appendChild(btn);
    tr.appendChild(actionTd);
    tbody.appendChild(tr);
  }
  tbl.appendChild(tbody);
  containerEl.replaceChildren(tbl);
}

/**
 * Build a semantic `<table class="data-table">` from headers and string rows.
 *
 * @param doc Owning `Document`.
 * @param headers Column header labels.
 * @param rows 2D array of cell text strings.
 * @returns Constructed `HTMLTableElement`.
 */
function createTable(
  doc: Document,
  headers: readonly string[],
  rows: readonly (readonly string[])[],
): HTMLTableElement {
  const tbl = doc.createElement('table');
  tbl.className = 'data-table';
  const thead = doc.createElement('thead');
  const hr = doc.createElement('tr');
  for (const h of headers) {
    const th = doc.createElement('th');
    th.textContent = h;
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  tbl.appendChild(thead);

  const tbody = doc.createElement('tbody');
  for (const row of rows) {
    const tr = doc.createElement('tr');
    for (const cell of row) {
      const td = doc.createElement('td');
      td.textContent = cell;
      tr.appendChild(td);
    }
    tbody.appendChild(tr);
  }
  tbl.appendChild(tbody);
  return tbl;
}
