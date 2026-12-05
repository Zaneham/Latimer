/**
 * @file Lingua IR Middle-End Inspector & `LT_OPT` Optimisation Controls (`web/src/ui/ir-pane.ts`).
 * @module ui/ir-pane
 */

import type { SyntaxHighlighter } from '../highlight/index.js';
import type { IrBlockView, IrInstructionView, OptCatalogue } from '../types.js';

/** Render options controlling filtering, step highlighting, and provenance correlation. */
export interface IrRenderOptions {
  /** Active opcode class filter (`'all'` or `op.cls`). */
  readonly filterClass: string;
  /** Case-insensitive search query matching instruction text or class. */
  readonly searchQuery: string;
  /** Unoptimised (`O0`) instruction count for delta display. */
  readonly baselineIrCount: number;
  /** Unoptimised (`O0`) SSA value count for delta display. */
  readonly baselineValCount: number;
  /** Active single-step IR instruction index (`>` marker), or `null`. */
  readonly activeStepOp: number | null;
  /** Selected 1-based guest line number for provenance cross-highlighting. */
  readonly selectedGuestLine: number | null;
  /** Explicitly selected 0-based IR instruction index. */
  readonly selectedIrIndex: number | null;
  /** Callback fired when the user clicks or presses Enter/Space on an IR instruction row. */
  readonly onSelectOp: (irIndex: number, guestLine: number) => void;
}

/**
 * Render the lowered Lingua IR block (`#ir-op-list`, `#ir-summary-badge`, `#ir-diff-badge`).
 *
 * @param doc Owning `Document`.
 * @param listEl `<ul id="ir-op-list">` container.
 * @param summaryBadge `#ir-summary-badge` element.
 * @param diffBadge `#ir-diff-badge` element.
 * @param highlighter Shared `SyntaxHighlighter` instance.
 * @param ir Lowered `IrBlockView` (or `null` when cleared/refused).
 * @param options Filter, step, and provenance callbacks.
 */
export function renderIrPane(
  doc: Document,
  listEl: HTMLElement,
  summaryBadge: HTMLElement,
  diffBadge: HTMLElement,
  highlighter: SyntaxHighlighter,
  ir: IrBlockView | null,
  options: IrRenderOptions,
): void {
  if (ir === null) {
    summaryBadge.textContent = '0 ops';
    diffBadge.setAttribute('hidden', '');
    listEl.replaceChildren();
    return;
  }

  summaryBadge.textContent = `${ir.nins} ops · ${ir.nval} vals · ${ir.nlbl} lbls · wave ${ir.wave}`;

  const dIns = ir.nins - options.baselineIrCount;
  const dVal = ir.nval - options.baselineValCount;
  if (ir.optMask !== 0) {
    diffBadge.removeAttribute('hidden');
    const insStr = dIns <= 0 ? `${dIns}` : `+${dIns}`;
    const valStr = dVal <= 0 ? `${dVal}` : `+${dVal}`;
    diffBadge.textContent = `Δ vs O0: ${insStr} ops, ${valStr} vals`;
  } else {
    diffBadge.setAttribute('hidden', '');
  }

  const labelByAt = new Map<number, string[]>();
  for (const lbl of ir.labels) {
    let arr = labelByAt.get(lbl.at);
    if (arr === undefined) {
      arr = [];
      labelByAt.set(lbl.at, arr);
    }
    arr.push(`L${lbl.id} (${lbl.name})`);
  }

  const query = options.searchQuery.trim().toLowerCase();
  const frag = doc.createDocumentFragment();

  for (const op of ir.ops) {
    const lbls = labelByAt.get(op.idx);
    if (lbls !== undefined && options.filterClass === 'all' && query === '') {
      const lblLi = doc.createElement('li');
      lblLi.className = 'ir-row';
      const lblSpan = doc.createElement('span');
      lblSpan.className = 'lt-tok--label';
      lblSpan.textContent = `${lbls.join(', ')}:`;
      lblLi.appendChild(lblSpan);
      frag.appendChild(lblLi);
    }

    if (!matchesIrFilter(op, options.filterClass, query)) {
      continue;
    }

    const li = doc.createElement('li');
    li.className = 'ir-row';
    li.setAttribute('tabindex', '0');
    li.setAttribute('data-ir-idx', String(op.idx));
    li.setAttribute('data-guest-line', String(op.line));

    const isStep = options.activeStepOp === op.idx;
    const isProv =
      options.selectedIrIndex === op.idx ||
      (options.selectedGuestLine !== null && op.line === options.selectedGuestLine);

    if (isStep) {
      li.setAttribute('data-step-active', 'true');
      li.setAttribute('aria-current', 'step');
    }
    if (isProv) {
      li.setAttribute('data-prov-active', 'true');
    }

    const gutter = doc.createElement('span');
    gutter.className = 'ir-row-gutter';
    gutter.textContent = `${isStep ? '>' : ' '}${op.idx}`;
    li.appendChild(gutter);

    const codeEl = doc.createElement('code');
    // Highlight individual IR instruction using semantic spans so per-row interactivity works cleanly
    const tokens = highlighter.tokenize('lingua', op.text);
    for (const tok of tokens) {
      const slice = op.text.slice(tok.start, tok.end);
      if (tok.kind === 'plain') {
        codeEl.appendChild(doc.createTextNode(slice));
      } else {
        const sp = doc.createElement('span');
        sp.className = `lt-tok lt-tok--${tok.kind}`;
        sp.textContent = slice;
        codeEl.appendChild(sp);
      }
    }
    li.appendChild(codeEl);

    const prov = doc.createElement('span');
    prov.className = 'ir-row-prov';
    prov.textContent = `@${op.line}`;
    li.appendChild(prov);

    const selectRow = (): void => {
      options.onSelectOp(op.idx, op.line);
    };
    li.addEventListener('click', selectRow);
    li.addEventListener('keydown', (ev: KeyboardEvent) => {
      if (ev.key === 'Enter' || ev.key === ' ') {
        ev.preventDefault();
        selectRow();
      }
    });

    frag.appendChild(li);
  }

  listEl.replaceChildren(frag);
}

/**
 * Test whether an IR instruction matches the active class filter and search query.
 *
 * @param op Lowered IR instruction view.
 * @param filterClass Selected class (`'all'` or `op.cls`).
 * @param query Lowercase search string (`''`, `'v3'`, `'fadd'`, etc.).
 * @returns `true` if the instruction should be displayed.
 */
export function matchesIrFilter(
  op: IrInstructionView,
  filterClass: string,
  query: string,
): boolean {
  if (filterClass !== 'all' && op.cls !== filterClass) {
    return false;
  }
  if (query === '') {
    return true;
  }
  return op.text.toLowerCase().includes(query) || op.cls.toLowerCase().includes(query);
}

/**
 * Compute an `LT_OPT` specification string (`"0"`, `"2,+foo,-bar"`) from a preset level
 * and an explicit bitmask of enabled flags.
 *
 * @param catalogue Loaded `OptCatalogue` from `spec/cfg/flags.spec`.
 * @param baseLevel Selected preset level (`0..3`).
 * @param mask Desired active flag bitmask (automatically closing over `flag.need` dependencies).
 * @returns Valid `LT_OPT` string accepted by `lt_cfset`.
 */
export function buildOptSpecString(
  catalogue: OptCatalogue,
  baseLevel: number,
  mask: number,
): string {
  let effective = mask;
  // Transitively activate required dependency bits (`lt_cfg_opt[i].need`)
  for (let pass = 0; pass < catalogue.flags.length; pass++) {
    for (const f of catalogue.flags) {
      if ((effective & f.bit) !== 0) {
        effective |= f.need;
      }
    }
  }
  const lvlEntry = catalogue.levels.find((l) => l.level === baseLevel);
  const lvlMask = lvlEntry !== undefined ? lvlEntry.mask : 0;
  const parts: string[] = [String(baseLevel)];
  for (const f of catalogue.flags) {
    const wantOn = (effective & f.bit) !== 0;
    const inLvl = (lvlMask & f.bit) !== 0;
    if (wantOn && !inLvl) {
      parts.push(`+${f.name}`);
    } else if (!wantOn && inLvl) {
      parts.push(`-${f.name}`);
    }
  }
  return parts.join(',');
}

/**
 * Render the `LT_OPT` optimisation switch checkboxes inside `#opt-flags-list`.
 *
 * @param doc Owning `Document`.
 * @param containerEl `#opt-flags-list` container inside `#opt-dialog`.
 * @param levelSelect `#opt-level-select` preset dropdown.
 * @param catalogue Loaded `OptCatalogue`.
 * @param activeMask Current `LT_OPT` bitmask.
 * @param onChangeSpec Callback invoked with the updated `LT_OPT` spec string.
 */
export function renderOptControls(
  doc: Document,
  containerEl: HTMLElement,
  levelSelect: HTMLSelectElement,
  catalogue: OptCatalogue | null,
  activeMask: number,
  onChangeSpec: (spec: string) => void,
): void {
  if (catalogue === null) {
    containerEl.replaceChildren();
    return;
  }

  const tbl = doc.createElement('table');
  tbl.className = 'data-table';
  const thead = doc.createElement('thead');
  const hr = doc.createElement('tr');
  for (const h of ['On', 'Switch', 'Default Level', 'Description']) {
    const th = doc.createElement('th');
    th.textContent = h;
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  tbl.appendChild(thead);

  const tbody = doc.createElement('tbody');
  for (const flag of catalogue.flags) {
    const tr = doc.createElement('tr');
    const tdChk = doc.createElement('td');
    const chk = doc.createElement('input');
    chk.type = 'checkbox';
    chk.id = `opt-flag-${flag.name}`;
    chk.checked = (activeMask & flag.bit) !== 0;
    chk.addEventListener('change', () => {
      const lvl = Number.parseInt(levelSelect.value, 10) || 0;
      const nextMask = chk.checked ? activeMask | flag.bit | flag.need : activeMask & ~flag.bit;
      onChangeSpec(buildOptSpecString(catalogue, lvl, nextMask));
    });
    tdChk.appendChild(chk);
    tr.appendChild(tdChk);

    const tdName = doc.createElement('td');
    const lbl = doc.createElement('label');
    lbl.htmlFor = chk.id;
    lbl.textContent = flag.name;
    tdName.appendChild(lbl);
    tr.appendChild(tdName);

    const tdLvl = doc.createElement('td');
    tdLvl.textContent = flag.optin !== 0 ? 'opt-in' : `O${flag.level}`;
    tr.appendChild(tdLvl);

    const tdTxt = doc.createElement('td');
    tdTxt.textContent = flag.text;
    tr.appendChild(tdTxt);

    tbody.appendChild(tr);
  }
  tbl.appendChild(tbody);
  containerEl.replaceChildren(tbl);
}
