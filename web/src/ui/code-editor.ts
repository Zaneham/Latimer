/**
 * @file Zero-dependency Editable Highlighted Code Pane (`web/src/ui/code-editor.ts`).
 * @module ui/code-editor
 *
 * Pairs a native `<textarea>` with a scroll-synchronized `<pre aria-hidden="true"><code>`
 * syntax-highlight backdrop, a line-number gutter supporting refusal (`!`), debugger step (`>`),
 * and provenance markers, and a WCAG 2.1.2 Escape-hatch Tab mode toggle (`Ctrl+M` / `Escape`).
 */

import type { HighlightLanguage, SyntaxHighlighter } from '../highlight/index.js';

/** Line decoration state applied to the editor gutter. */
export interface EditorDecorations {
  /** 1-based line number of an active refusal or syntax error (`!` marker). */
  readonly refusalLine: number | null;
  /** 1-based line number of the current debugger step (`>` marker). */
  readonly stepLine: number | null;
  /** 1-based line number highlighted by cross-pane provenance selection. */
  readonly provenanceLine: number | null;
}

/** Callbacks emitted by `CodeEditorController`. */
export interface CodeEditorCallbacks {
  /** Invoked whenever the user edits source text in the `<textarea>`. */
  readonly onChange: (nextValue: string) => void;
  /** Invoked when the user presses `Ctrl+Enter` / `Cmd+Enter`. */
  readonly onSubmitShortcut: () => void;
  /** Invoked when the user toggles Escape-hatch `Tab` indent mode (`Ctrl+M` / `Escape`). */
  readonly onToggleTabMode: (indentMode: boolean) => void;
  /** Invoked when caret line position changes via keyboard or click. */
  readonly onCursorLineChange: (lineNumber: number) => void;
}

/** Controller managing the guest code `<textarea>`, highlight backdrop, and gutter. */
export class CodeEditorController {
  /** Owning DOM `Document`. */
  private readonly doc: Document;
  /** Interactive native `<textarea>` element. */
  private readonly textarea: HTMLTextAreaElement;
  /** Scroll-synchronized `<pre>` backdrop wrapper. */
  private readonly backdropPre: HTMLElement;
  /** Target `<code>` element inside `backdropPre`. */
  private readonly backdropCode: HTMLElement;
  /** Line-number and marker gutter `<div>`. */
  private readonly gutter: HTMLElement;
  /** Toolbar pill button toggling `Tab` indent vs focus-navigation mode. */
  private readonly tabModeBtn: HTMLElement;
  /** Shared syntax highlighter instance. */
  private readonly highlighter: SyntaxHighlighter;
  /** Editor event callbacks supplied by the workbench shell. */
  private readonly callbacks: CodeEditorCallbacks;
  /** Active syntax grammar applied to `backdropCode`. */
  private language: HighlightLanguage;
  /** Whether `Tab` currently inserts two spaces (`true`) or moves focus (`false`). */
  private tabIndentMode: boolean;
  /** Current refusal, step, and provenance gutter line numbers. */
  private decorations: EditorDecorations;

  /**
   * Construct a `CodeEditorController` around the guest editor DOM elements.
   *
   * @param params Editor DOM elements, shared `SyntaxHighlighter`, and callbacks.
   */
  public constructor(params: {
    readonly doc: Document;
    readonly textarea: HTMLTextAreaElement;
    readonly backdropPre: HTMLElement;
    readonly backdropCode: HTMLElement;
    readonly gutter: HTMLElement;
    readonly tabModeBtn: HTMLElement;
    readonly highlighter: SyntaxHighlighter;
    readonly callbacks: CodeEditorCallbacks;
  }) {
    this.doc = params.doc;
    this.textarea = params.textarea;
    this.backdropPre = params.backdropPre;
    this.backdropCode = params.backdropCode;
    this.gutter = params.gutter;
    this.tabModeBtn = params.tabModeBtn;
    this.highlighter = params.highlighter;
    this.callbacks = params.callbacks;
    this.language = 'ptx';
    this.tabIndentMode = false;
    this.decorations = { refusalLine: null, stepLine: null, provenanceLine: null };

    this.bindEvents();
    this.updateTabButtonLabel();
  }

  /**
   * Programmatically set the editor text, language, and read-only state.
   *
   * @param text Source or disassembly text.
   * @param language Syntax grammar to highlight with.
   * @param readOnly Whether the buffer represents a read-only binary disassembly.
   */
  public setContent(text: string, language: HighlightLanguage, readOnly: boolean): void {
    this.language = language;
    this.textarea.value = text;
    this.textarea.readOnly = readOnly;
    this.renderBackdropAndGutter();
  }

  /**
   * Update refusal, debugger step, and provenance gutter markers.
   *
   * @param decorations Line numbers (1-based) to decorate.
   */
  public setDecorations(decorations: EditorDecorations): void {
    this.decorations = decorations;
    this.renderGutterOnly();
  }

  /**
   * Set whether `Tab` inserts indentation or moves keyboard focus (WCAG 2.1.2).
   *
   * @param enabled `true` for 2-space indent mode, `false` for focus-navigation mode.
   */
  public setTabIndentMode(enabled: boolean): void {
    this.tabIndentMode = enabled;
    this.updateTabButtonLabel();
  }

  /**
   * Focus the editor and position caret at 1-based `lineNumber`.
   *
   * @param lineNumber 1-based target line number.
   */
  public focusLine(lineNumber: number): void {
    const lines = this.textarea.value.split('\n');
    const clamped = Math.max(1, Math.min(lines.length, lineNumber));
    let offset = 0;
    for (const ln of lines.slice(0, clamped - 1)) {
      offset += ln.length + 1;
    }
    this.textarea.focus();
    if (typeof this.textarea.setSelectionRange === 'function') {
      this.textarea.setSelectionRange(offset, offset);
    }
  }

  /** Attach input, scroll, caret, and WCAG Escape-hatch keyboard handlers. */
  private bindEvents(): void {
    this.textarea.addEventListener('input', () => {
      this.renderBackdropAndGutter();
      this.callbacks.onChange(this.textarea.value);
    });

    this.textarea.addEventListener('scroll', () => {
      this.backdropPre.scrollTop = this.textarea.scrollTop;
      this.backdropPre.scrollLeft = this.textarea.scrollLeft;
      this.gutter.scrollTop = this.textarea.scrollTop;
    });

    const reportCaret = (): void => {
      const pos = this.textarea.selectionStart;
      let line = 1;
      for (let i = 0; i < pos && i < this.textarea.value.length; i++) {
        if (this.textarea.value.charCodeAt(i) === 10) line++;
      }
      this.callbacks.onCursorLineChange(line);
    };

    this.textarea.addEventListener('click', reportCaret);
    this.textarea.addEventListener('keyup', reportCaret);

    this.tabModeBtn.addEventListener('click', () => {
      this.setTabIndentMode(!this.tabIndentMode);
      this.callbacks.onToggleTabMode(this.tabIndentMode);
    });

    this.textarea.addEventListener('keydown', (ev: KeyboardEvent) => {
      if ((ev.ctrlKey || ev.metaKey) && ev.key === 'Enter') {
        ev.preventDefault();
        this.callbacks.onSubmitShortcut();
        return;
      }
      if ((ev.ctrlKey || ev.metaKey) && (ev.key === 'm' || ev.key === 'M')) {
        ev.preventDefault();
        this.setTabIndentMode(!this.tabIndentMode);
        this.callbacks.onToggleTabMode(this.tabIndentMode);
        return;
      }
      if (ev.key === 'Escape' && this.tabIndentMode) {
        ev.preventDefault();
        this.setTabIndentMode(false);
        this.callbacks.onToggleTabMode(false);
        return;
      }
      if (ev.key === 'Tab' && this.tabIndentMode && !this.textarea.readOnly) {
        ev.preventDefault();
        const start = this.textarea.selectionStart;
        const end = this.textarea.selectionEnd;
        const val = this.textarea.value;
        this.textarea.value = `${val.slice(0, start)}  ${val.slice(end)}`;
        if (typeof this.textarea.setSelectionRange === 'function') {
          this.textarea.setSelectionRange(start + 2, start + 2);
        }
        this.renderBackdropAndGutter();
        this.callbacks.onChange(this.textarea.value);
      }
    });
  }

  /** Synchronize the Tab mode button text and `aria-pressed` state. */
  private updateTabButtonLabel(): void {
    this.tabModeBtn.setAttribute('aria-pressed', this.tabIndentMode ? 'true' : 'false');
    this.tabModeBtn.textContent = this.tabIndentMode
      ? 'Tab: Inserts Spaces (Esc / Ctrl+M)'
      : 'Tab: Moves Focus (Ctrl+M)';
  }

  /** Render both the syntax-highlighted `<code>` backdrop and the line-number gutter. */
  private renderBackdropAndGutter(): void {
    const text = this.textarea.value;
    this.highlighter.render('guest-backdrop', this.doc, this.backdropCode, this.language, text);
    this.renderGutterOnly();
  }

  /** Rebuild the gutter line numbers with non-color refusal (`!`), step (`>`), and provenance cues. */
  private renderGutterOnly(): void {
    const lineCount = Math.max(1, this.textarea.value.split('\n').length);
    const frag = this.doc.createDocumentFragment();
    for (let ln = 1; ln <= lineCount; ln++) {
      const span = this.doc.createElement('span');
      span.className = 'code-gutter-line';
      let prefix = ' ';
      if (this.decorations.refusalLine === ln) {
        prefix = '!';
        span.setAttribute('data-refusal', 'true');
      } else if (this.decorations.stepLine === ln) {
        prefix = '>';
        span.setAttribute('data-step-active', 'true');
      } else if (this.decorations.provenanceLine === ln) {
        span.setAttribute('data-prov-active', 'true');
      }
      span.textContent = `${prefix}${ln}`;
      frag.appendChild(span);
    }
    this.gutter.replaceChildren(frag);
  }
}
