/**
 * @file Automatic fallback syntax highlight renderer building semantic `<span class="lt-tok--*">`
 * nodes via `DocumentFragment` and `createTextNode` (zero `innerHTML`, XSS-safe by construction).
 * @module highlight/span-fallback
 */

import type { Token } from './types.js';

/**
 * Build a `DocumentFragment` rendering `text` according to `tokens` using `<span class="lt-tok lt-tok--<kind>">`.
 *
 * Plain tokens (`tok.kind === 'plain'`) are emitted directly as bare `Text` nodes to keep DOM
 * node count minimal even on browsers lacking `CSS.highlights`.
 *
 * @param doc Owning `Document` factory.
 * @param text Full source text being highlighted.
 * @param tokens Lossless `[0, text.length)` token partition.
 * @returns Populated `DocumentFragment` ready for `codeEl.replaceChildren(fragment)`.
 */
export function renderHighlightedSpans(
  doc: Document,
  text: string,
  tokens: readonly Token[],
): DocumentFragment {
  const frag = doc.createDocumentFragment();
  for (const tok of tokens) {
    const slice = text.slice(tok.start, tok.end);
    if (tok.kind === 'plain') {
      frag.appendChild(doc.createTextNode(slice));
    } else {
      const span = doc.createElement('span');
      span.className = `lt-tok lt-tok--${tok.kind}`;
      span.appendChild(doc.createTextNode(slice));
      frag.appendChild(span);
    }
  }
  return frag;
}
