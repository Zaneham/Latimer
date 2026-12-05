/**
 * @file Primary zero-DOM-bloat syntax highlight renderer built on the CSS Custom Highlight API.
 * @module highlight/css-highlight
 *
 * Collects `StaticRange` instances per `TokenKind` across multiple panes (`lt-opcode`,
 * `lt-register`, `lt-refusal`, etc.) so syntax highlighting adds zero `<span>` elements,
 * preserving instant multi-thousand-line rendering, native Find-in-Page, and screen-reader
 * text traversal.
 */

import type { Token, TokenKind } from './types.js';

/** Minimal `StaticRange` constructor interface for browser & test environments. */
export interface StaticRangeInitLike {
  /** Text node where the range starts. */
  readonly startContainer: Node;
  /** Character offset inside `startContainer`. */
  readonly startOffset: number;
  /** Text node where the range ends. */
  readonly endContainer: Node;
  /** Exclusive character offset inside `endContainer`. */
  readonly endOffset: number;
}

/** Minimal `Highlight` set-like object registered inside `CSS.highlights`. */
export type HighlightSetLike = object;

/** Minimal `HighlightRegistry` map interface (`CSS.highlights`). */
export interface HighlightRegistryLike {
  /**
   * Register `highlight` under custom highlight `name`.
   *
   * @param name Custom highlight identifier (e.g. `lt-opcode`).
   * @param highlight `Highlight` set of ranges.
   */
  set(name: string, highlight: HighlightSetLike): void;
  /**
   * Remove custom highlight `name` from the registry.
   *
   * @param name Custom highlight identifier.
   * @returns `true` if `name` existed and was removed.
   */
  delete(name: string): boolean;
}

/** Injectable CSS Custom Highlight API host contract for deterministic unit tests. */
export interface CssHighlightEnvironment {
  /** Underlying `CSS.highlights` registry map. */
  readonly registry: HighlightRegistryLike;
  /**
   * Construct a `StaticRange` from `init`.
   *
   * @param init Start/end container and character offsets.
   * @returns Constructed `StaticRange` instance.
   */
  createStaticRange(init: StaticRangeInitLike): object;
  /**
   * Construct a `Highlight` object containing `ranges`.
   *
   * @param ranges `StaticRange` array for one token class.
   * @returns Constructed `Highlight` instance.
   */
  createHighlight(ranges: readonly object[]): HighlightSetLike;
}

/** Ordered list of non-plain semantic token kinds registered in `CSS.highlights`. */
const HIGHLIGHTED_KINDS: readonly Exclude<TokenKind, 'plain'>[] = [
  'keyword',
  'directive',
  'opcode',
  'modifier',
  'type',
  'register',
  'uregister',
  'predicate',
  'sysreg',
  'label',
  'immediate',
  'memory',
  'operator',
  'punctuation',
  'comment',
  'string',
  'refusal',
  'citation',
  'hex',
];

/**
 * Detect whether `globalObj` supports `CSS.highlights`, `Highlight`, and `StaticRange`.
 *
 * @param globalObj Browser `globalThis` (or mock test environment).
 * @returns `CssHighlightEnvironment` adapter when supported, or `null` when unavailable.
 */
export function detectCssHighlightEnv(
  globalObj: unknown = globalThis,
): CssHighlightEnvironment | null {
  if (typeof globalObj !== 'object' || globalObj === null) {
    return null;
  }
  const g = globalObj as Record<string, unknown>;
  const cssObj = g['CSS'] as Record<string, unknown> | undefined;
  const highlights =
    typeof cssObj === 'object' && cssObj !== null
      ? (cssObj['highlights'] as HighlightRegistryLike | undefined)
      : undefined;
  const HighlightCtor = g['Highlight'] as (new (...ranges: object[]) => HighlightSetLike) | undefined;
  const StaticRangeCtor = g['StaticRange'] as (new (init: StaticRangeInitLike) => object) | undefined;

  if (
    highlights === undefined ||
    typeof highlights.set !== 'function' ||
    typeof HighlightCtor !== 'function' ||
    typeof StaticRangeCtor !== 'function'
  ) {
    return null;
  }

  return {
    registry: highlights,
    createStaticRange: (init: StaticRangeInitLike): object => new StaticRangeCtor(init),
    createHighlight: (ranges: readonly object[]): HighlightSetLike => new HighlightCtor(...ranges),
  };
}

/** Multi-pane coordinator maintaining `::highlight(lt-<kind>)` sets across active code panes. */
export class CssHighlightRegistry {
  /** Host `CSS.highlights` environment adapter. */
  private readonly env: CssHighlightEnvironment;
  /** Per-pane buckets of `StaticRange` instances indexed by `TokenKind`. */
  private readonly paneRanges: Map<string, ReadonlyMap<Exclude<TokenKind, 'plain'>, readonly object[]>>;

  /**
   * Construct a `CssHighlightRegistry` bound to `env`.
   *
   * @param env Detected or injected `CssHighlightEnvironment`.
   */
  public constructor(env: CssHighlightEnvironment) {
    this.env = env;
    this.paneRanges = new Map();
  }

  /**
   * Render `text` as a single `Text` node inside `codeEl` and register `StaticRange`s
   * for `tokens` under `paneId`.
   *
   * @param paneId Unique pane identifier (`'guest'`, `'ir'`, `'host-primary'`, etc.).
   * @param doc Owning `Document` used to create the single `Text` node.
   * @param codeEl Target `<code>` element receiving the single `Text` node.
   * @param text Full plain-text code string.
   * @param tokens Document-wide token spans partitioning `text`.
   */
  public applyToElement(
    paneId: string,
    doc: Document,
    codeEl: HTMLElement,
    text: string,
    tokens: readonly Token[],
  ): void {
    const textNode = doc.createTextNode(text);
    codeEl.replaceChildren(textNode);

    const byKind = new Map<Exclude<TokenKind, 'plain'>, object[]>();
    for (const tok of tokens) {
      if (tok.kind === 'plain') {
        continue;
      }
      let bucket = byKind.get(tok.kind);
      if (bucket === undefined) {
        bucket = [];
        byKind.set(tok.kind, bucket);
      }
      bucket.push(
        this.env.createStaticRange({
          startContainer: textNode,
          startOffset: tok.start,
          endContainer: textNode,
          endOffset: tok.end,
        }),
      );
    }

    this.paneRanges.set(paneId, byKind);
    this.syncRegistry();
  }

  /**
   * Remove all highlight ranges owned by `paneId` and refresh `CSS.highlights`.
   *
   * @param paneId Unique pane identifier to clear.
   */
  public removePane(paneId: string): void {
    if (this.paneRanges.delete(paneId)) {
      this.syncRegistry();
    }
  }

  /** Clear every registered pane and delete all `lt-*` entries from `CSS.highlights`. */
  public clearAll(): void {
    this.paneRanges.clear();
    for (const kind of HIGHLIGHTED_KINDS) {
      this.env.registry.delete(`lt-${kind}`);
    }
  }

  /** Merge active ranges across all panes per `TokenKind` into `CSS.highlights`. */
  private syncRegistry(): void {
    for (const kind of HIGHLIGHTED_KINDS) {
      const merged: object[] = [];
      for (const paneMap of this.paneRanges.values()) {
        const list = paneMap.get(kind);
        if (list !== undefined) {
          merged.push(...list);
        }
      }
      const cssName = `lt-${kind}`;
      if (merged.length > 0) {
        this.env.registry.set(cssName, this.env.createHighlight(merged));
      } else {
        this.env.registry.delete(cssName);
      }
    }
  }
}
