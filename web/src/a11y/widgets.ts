/**
 * @file WAI-ARIA Authoring Practices (APG) interactive widgets (ARIA Tabs with roving
 * `tabindex`, keyboard-operable `role="separator"` splitters, `aria-live` polite/assertive
 * announcers, `<dialog>` focus restoration) and WCAG 2.2 luminance/contrast calculators.
 * @module a11y/widgets
 */

/**
 * Bind WAI-ARIA APG keyboard and click behavior onto a `role="tablist"` container.
 *
 * Supports `ArrowLeft`, `ArrowRight`, `Home`, and `End` with roving `tabindex`
 * (`0` on selected tab, `-1` on inactive tabs) and `aria-selected` + `hidden` panel sync.
 *
 * @param doc Owning `Document` used to locate controlled `role="tabpanel"` elements.
 * @param tablist Container element with `role="tablist"`.
 * @param onSelect Callback fired with the selected tab's `data-tab` attribute value.
 * @returns Function programmatically activating a tab by its `data-tab` identifier.
 */
export function bindAriaTablist(
  doc: Document,
  tablist: HTMLElement,
  onSelect: (tabId: string) => void,
): (tabId: string, moveFocus?: boolean) => void {
  const getTabs = (): HTMLElement[] =>
    Array.from(tablist.querySelectorAll<HTMLElement>('[role="tab"]'));

  const activate = (tabId: string, moveFocus: boolean = false): void => {
    const tabs = getTabs();
    for (const tab of tabs) {
      const selected = tab.getAttribute('data-tab') === tabId;
      tab.setAttribute('aria-selected', selected ? 'true' : 'false');
      tab.setAttribute('tabindex', selected ? '0' : '-1');
      const panelId = tab.getAttribute('aria-controls');
      if (panelId !== null && panelId !== '') {
        const panel = doc.getElementById(panelId);
        if (panel !== null && panel.getAttribute('role') === 'tabpanel') {
          if (selected) {
            panel.removeAttribute('hidden');
          } else {
            panel.setAttribute('hidden', '');
          }
        }
      }
      if (selected && moveFocus) {
        tab.focus();
      }
    }
  };

  tablist.addEventListener('click', (ev: Event) => {
    const target = ev.target as HTMLElement;
    const tab = target.closest<HTMLElement>('[role="tab"]');
    const id = tab?.getAttribute('data-tab') ?? null;
    if (id !== null) {
      activate(id, false);
      onSelect(id);
    }
  });

  tablist.addEventListener('keydown', (ev: KeyboardEvent) => {
    const tabs = getTabs();
    if (tabs.length === 0) return;
    const activeIdx = tabs.findIndex((t) => t.getAttribute('aria-selected') === 'true');
    const cur = activeIdx >= 0 ? activeIdx : 0;
    let next = -1;

    if (ev.key === 'ArrowRight') {
      next = (cur + 1) % tabs.length;
    } else if (ev.key === 'ArrowLeft') {
      next = (cur - 1 + tabs.length) % tabs.length;
    } else if (ev.key === 'Home') {
      next = 0;
    } else if (ev.key === 'End') {
      next = tabs.length - 1;
    }

    if (next >= 0) {
      ev.preventDefault();
      const chosen = tabs[next] as HTMLElement;
      const id = chosen.getAttribute('data-tab');
      if (id !== null) {
        activate(id, true);
        onSelect(id);
      }
    }
  });

  return activate;
}

/** Configuration options for a keyboard- and pointer-operable `role="separator"` splitter. */
export interface SplitterOptions {
  /** Inclusive lower percentage bound (`aria-valuemin`). */
  readonly min: number;
  /** Inclusive upper percentage bound (`aria-valuemax`). */
  readonly max: number;
  /** Initial percentage split (`aria-valuenow`). */
  readonly initial: number;
  /** Splitter axis orientation (`'vertical'` or `'horizontal'`). */
  readonly orientation: 'vertical' | 'horizontal';
  /** Callback fired whenever the split percentage changes. */
  readonly onChange: (valuePercent: number) => void;
}

/**
 * Bind WAI-ARIA Window Splitter keyboard semantics onto `splitter`.
 *
 * `ArrowLeft`/`ArrowUp` decrease by `2%` (`10%` with `Shift`), `ArrowRight`/`ArrowDown`
 * increase by `2%` (`10%` with `Shift`), `Home`/`End` snap to `[min, max]`, and `Enter`
 * toggles collapse to `min` vs restoring the previous split percentage.
 *
 * @param splitter Element with `role="separator"`.
 * @param options Bounds, orientation, and change callback.
 * @returns Setter updating `aria-valuenow` programmatically.
 */
export function bindAccessibleSplitter(
  splitter: HTMLElement,
  options: SplitterOptions,
): (nextVal: number) => void {
  let current = Math.min(options.max, Math.max(options.min, options.initial));
  let savedBeforeCollapse = current;

  const setVal = (val: number): void => {
    current = Math.min(options.max, Math.max(options.min, Math.round(val)));
    splitter.setAttribute('aria-valuenow', String(current));
    options.onChange(current);
  };

  setVal(current);

  splitter.addEventListener('keydown', (ev: KeyboardEvent) => {
    const step = ev.shiftKey ? 10 : 2;
    const decKey = options.orientation === 'vertical' ? 'ArrowLeft' : 'ArrowUp';
    const incKey = options.orientation === 'vertical' ? 'ArrowRight' : 'ArrowDown';

    if (ev.key === decKey) {
      ev.preventDefault();
      setVal(current - step);
    } else if (ev.key === incKey) {
      ev.preventDefault();
      setVal(current + step);
    } else if (ev.key === 'Home') {
      ev.preventDefault();
      setVal(options.min);
    } else if (ev.key === 'End') {
      ev.preventDefault();
      setVal(options.max);
    } else if (ev.key === 'Enter') {
      ev.preventDefault();
      if (current > options.min) {
        savedBeforeCollapse = current;
        setVal(options.min);
      } else {
        setVal(savedBeforeCollapse > options.min ? savedBeforeCollapse : options.initial);
      }
    }
  });

  return setVal;
}

/** Screen-reader live region announcer managing polite status and assertive error regions. */
export class LiveAnnouncer {
  /** Polite `role="status"` live region element. */
  private readonly politeEl: HTMLElement;
  /** Assertive `role="alert"` live region element. */
  private readonly assertiveEl: HTMLElement;

  /**
   * Construct a `LiveAnnouncer` over `#live-status` and `#live-alert`.
   *
   * @param politeEl Polite `role="status"` element.
   * @param assertiveEl Assertive `role="alert"` element.
   */
  public constructor(politeEl: HTMLElement, assertiveEl: HTMLElement) {
    this.politeEl = politeEl;
    this.assertiveEl = assertiveEl;
  }

  /**
   * Announce a non-interrupting status message (`aria-live="polite"`).
   *
   * @param message Human-readable status sentence.
   */
  public announcePolite(message: string): void {
    this.politeEl.textContent = message;
  }

  /**
   * Announce an urgent refusal or syntax error (`aria-live="assertive"`).
   *
   * @param message Human-readable diagnostic alert.
   */
  public announceAlert(message: string): void {
    this.assertiveEl.textContent = message;
  }
}

/** Accessible `<dialog>` modal controller preserving trigger focus across open/close. */
export class ModalController {
  /** Managed `<dialog>` element. */
  private readonly dialog: HTMLDialogElement;
  /** Focusable trigger element that opened the dialog, restored on close. */
  private lastTrigger: HTMLElement | null;

  /**
   * Bind a modal controller onto `dialog` and its close button.
   *
   * @param dialog Native `<dialog>` element.
   * @param closeBtn Button inside `dialog` that closes the modal.
   */
  public constructor(dialog: HTMLDialogElement, closeBtn: HTMLElement) {
    this.dialog = dialog;
    this.lastTrigger = null;

    closeBtn.addEventListener('click', () => {
      this.close();
    });

    dialog.addEventListener('keydown', (ev: KeyboardEvent) => {
      if (ev.key === 'Escape') {
        ev.preventDefault();
        this.close();
      }
    });
  }

  /**
   * Open the modal dialog and move focus to its first interactive control.
   *
   * @param trigger Trigger button that opened the modal (restored on close).
   */
  public open(trigger: HTMLElement | null): void {
    this.lastTrigger = trigger;
    if (typeof this.dialog.showModal === 'function') {
      this.dialog.showModal();
    } else {
      this.dialog.setAttribute('open', '');
    }
    const firstFocusable = this.dialog.querySelector<HTMLElement>(
      'input, select, button, [tabindex="0"]',
    );
    if (firstFocusable !== null) {
      firstFocusable.focus();
    }
  }

  /** Close the modal dialog and restore keyboard focus to `lastTrigger`. */
  public close(): void {
    if (typeof this.dialog.close === 'function') {
      this.dialog.close();
    } else {
      this.dialog.removeAttribute('open');
    }
    if (this.lastTrigger !== null) {
      this.lastTrigger.focus();
      this.lastTrigger = null;
    }
  }
}

/**
 * Parse a 6-digit `#rrggbb` hex color string into WCAG 2.2 relative luminance in `[0, 1]`.
 *
 * @param hexColor Six-digit `#rrggbb` color string.
 * @returns Relative luminance `L` per WCAG 2.2 formula, or `0` if malformed.
 */
export function computeRelativeLuminance(hexColor: string): number {
  const clean = hexColor.trim().replace(/^#/, '');
  if (clean.length !== 6) {
    return 0;
  }
  const r8 = Number.parseInt(clean.slice(0, 2), 16);
  const g8 = Number.parseInt(clean.slice(2, 4), 16);
  const b8 = Number.parseInt(clean.slice(4, 6), 16);
  if (!Number.isFinite(r8) || !Number.isFinite(g8) || !Number.isFinite(b8)) {
    return 0;
  }
  const lin = (chan: number): number => {
    const s = chan / 255;
    return s <= 0.04045 ? s / 12.92 : Math.pow((s + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * lin(r8) + 0.7152 * lin(g8) + 0.0722 * lin(b8);
}

/**
 * Compute the WCAG 2.2 contrast ratio `(L1 + 0.05) / (L2 + 0.05)` between two `#rrggbb` colors.
 *
 * @param foregroundHex Foreground `#rrggbb` color.
 * @param backgroundHex Background `#rrggbb` color.
 * @returns Contrast ratio in `[1, 21]`.
 */
export function computeContrastRatio(foregroundHex: string, backgroundHex: string): number {
  const l1 = computeRelativeLuminance(foregroundHex);
  const l2 = computeRelativeLuminance(backgroundHex);
  const lighter = Math.max(l1, l2);
  const darker = Math.min(l1, l2);
  return (lighter + 0.05) / (darker + 0.05);
}
