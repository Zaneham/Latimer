/**
 * @file Unified zero-framework syntax highlighter facade dispatching all 8 Latimer grammars
 * across the CSS Custom Highlight API primary renderer and semantic `<span>` fallback.
 * @module highlight/index
 */

import type { GuestInputMode, HostBackendId } from '../types.js';
import { CssHighlightRegistry, detectCssHighlightEnv } from './css-highlight.js';
import type { CssHighlightEnvironment } from './css-highlight.js';
import { diagTokenizer } from './diag.js';
import { gcnTokenizer } from './gcn.js';
import { hlasmTokenizer } from './hlasm.js';
import { linguaTokenizer } from './lingua.js';
import { ptxTokenizer } from './ptx.js';
import { sassTokenizer } from './sass.js';
import { renderHighlightedSpans } from './span-fallback.js';
import { spvTokenizer } from './spv.js';
import { ttxTokenizer } from './ttx.js';
import { LineTokenCache } from './types.js';
import type { HighlightLanguage, LineTokenizer, Token, TokenKind } from './types.js';

/**
 * Look up the `LineTokenizer` corresponding to `language`.
 *
 * @param language Requested `HighlightLanguage`.
 * @returns Matching `LineTokenizer`.
 */
export function getTokenizer(language: HighlightLanguage): LineTokenizer {
  switch (language) {
    case 'ptx':
      return ptxTokenizer;
    case 'sass':
      return sassTokenizer;
    case 'gcn':
      return gcnTokenizer;
    case 'ttx':
      return ttxTokenizer;
    case 'lingua':
      return linguaTokenizer;
    case 'hlasm':
      return hlasmTokenizer;
    case 'spv':
      return spvTokenizer;
    case 'diag':
      return diagTokenizer;
  }
}

/**
 * Map a Latimer `HostBackendId` to its corresponding `HighlightLanguage`.
 *
 * @param host Selected host backend.
 * @returns Appropriate `HighlightLanguage` grammar.
 */
export function hostToHighlightLanguage(host: HostBackendId): HighlightLanguage {
  switch (host) {
    case 'z':
      return 'hlasm';
    case 'spv':
      return 'spv';
    case 'amd':
      return 'gcn';
    case 'nv':
      return 'sass';
    case 'sfpu':
      return 'ttx';
    case 'x86-64':
    case 'aarch64':
    case 'rv64':
      return 'diag';
  }
}

/**
 * Determine the appropriate guest `HighlightLanguage` from container ISA or editor `GuestInputMode`.
 *
 * @param mode Active editor `GuestInputMode`.
 * @param detectedIsa Optional container ISA string (`'ptx'`, `'sass'`, `'gcn'`, `'ttx'`).
 * @returns Matching `HighlightLanguage`.
 */
export function guestToHighlightLanguage(
  mode: GuestInputMode,
  detectedIsa: string = '',
): HighlightLanguage {
  if (mode === 'sass-asm') return 'sass';
  if (mode === 'gcn-asm') return 'gcn';
  if (mode === 'ttx-hex') return 'ttx';
  if (mode === 'ptx') return 'ptx';
  if (detectedIsa === 'sass') return 'sass';
  if (detectedIsa === 'gcn') return 'gcn';
  if (detectedIsa === 'ttx') return 'ttx';
  return 'ptx';
}

/** Stateful syntax highlighter combining `LineTokenCache` with CSS Highlight or `<span>` fallback. */
export class SyntaxHighlighter {
  /** Per-line token cache shared across active panes. */
  private readonly cache: LineTokenCache;
  /** CSS Custom Highlight API coordinator, or `null` when using `<span>` fallback. */
  private readonly cssRegistry: CssHighlightRegistry | null;

  /**
   * Create a `SyntaxHighlighter`, automatically using `CSS.highlights` when available.
   *
   * @param envOverride Optional `CssHighlightEnvironment` (or `null` to force `<span>` fallback).
   */
  public constructor(envOverride?: CssHighlightEnvironment | null) {
    this.cache = new LineTokenCache();
    const env = envOverride === undefined ? detectCssHighlightEnv() : envOverride;
    this.cssRegistry = env !== null ? new CssHighlightRegistry(env) : null;
  }

  /**
   * Report whether this instance is using the CSS Custom Highlight API backend.
   *
   * @returns `true` if `CSS.highlights` is active, `false` when using `<span>` fallback.
   */
  public usesCssHighlights(): boolean {
    return this.cssRegistry !== null;
  }

  /**
   * Tokenize `text` for `language` using the incremental `LineTokenCache`.
   *
   * @param language Syntax grammar to apply.
   * @param text Source text to tokenize.
   * @returns Document-wide `Token[]` array covering `[0, text.length)`.
   */
  public tokenize(language: HighlightLanguage, text: string): readonly Token[] {
    return this.cache.tokenizeDocument(getTokenizer(language), text);
  }

  /**
   * Highlight `text` into `codeEl` under `paneId`.
   *
   * @param paneId Unique pane key (`'guest-backdrop'`, `'ir-code'`, `'host-primary'`, etc.).
   * @param doc Owning `Document`.
   * @param codeEl Target `<code>` element.
   * @param language Syntax grammar to highlight with.
   * @param text Code string to render.
   */
  public render(
    paneId: string,
    doc: Document,
    codeEl: HTMLElement,
    language: HighlightLanguage,
    text: string,
  ): void {
    const tokens = this.tokenize(language, text);
    if (this.cssRegistry !== null) {
      this.cssRegistry.applyToElement(paneId, doc, codeEl, text, tokens);
    } else {
      codeEl.replaceChildren(renderHighlightedSpans(doc, text, tokens));
    }
  }

  /**
   * Release any `CSS.highlights` ranges registered for `paneId` and reset caches if needed.
   *
   * @param paneId Unique pane key to remove.
   */
  public clearPane(paneId: string): void {
    if (this.cssRegistry !== null) {
      this.cssRegistry.removePane(paneId);
    }
  }
}

export {
  CssHighlightRegistry,
  LineTokenCache,
  detectCssHighlightEnv,
  diagTokenizer,
  gcnTokenizer,
  hlasmTokenizer,
  linguaTokenizer,
  ptxTokenizer,
  renderHighlightedSpans,
  sassTokenizer,
  spvTokenizer,
  ttxTokenizer,
};
export type { CssHighlightEnvironment, HighlightLanguage, LineTokenizer, Token, TokenKind };
