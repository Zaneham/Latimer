/**
 * @file Deterministic linear-time ($O(n)$) lexical tokenizer primitives and line token cache.
 * @module highlight/types
 *
 * All Latimer syntax highlighters scan characters left-to-right with zero backtracking
 * regular expressions, guaranteeing ReDoS immunity and lossless `[start, end)` coverage
 * of `[0, text.length)`.
 */

/** Shared semantic token categories styled by `web/styles/highlight.css`. */
export type TokenKind =
  | 'keyword'
  | 'directive'
  | 'opcode'
  | 'modifier'
  | 'type'
  | 'register'
  | 'uregister'
  | 'predicate'
  | 'sysreg'
  | 'label'
  | 'immediate'
  | 'memory'
  | 'operator'
  | 'punctuation'
  | 'comment'
  | 'string'
  | 'refusal'
  | 'citation'
  | 'hex'
  | 'plain';

/** Syntax grammar identifiers supported by the zero-framework highlighter. */
export type HighlightLanguage =
  | 'ptx'
  | 'sass'
  | 'gcn'
  | 'ttx'
  | 'lingua'
  | 'hlasm'
  | 'spv'
  | 'diag';

/** Half-open character span `[start, end)` within a source string. */
export interface Token {
  /** Semantic token classification. */
  readonly kind: TokenKind;
  /** Inclusive start character offset. */
  readonly start: number;
  /** Exclusive end character offset. */
  readonly end: number;
}

/** Deterministic single-line lexical scanner contract. */
export interface LineTokenizer {
  /** Syntax grammar identifier implemented by this scanner. */
  readonly language: HighlightLanguage;
  /**
   * Tokenize a single source `line` into contiguous `[0, line.length)` spans.
   *
   * @param line Single line without trailing `\n`.
   * @returns Lossless array of tokens covering `[0, line.length)`.
   */
  tokenizeLine(line: string): readonly Token[];
}

/**
 * Test whether `code` is an ASCII letter (`A-Z` or `a-z`).
 *
 * @param code UTF-16 code unit.
 * @returns `true` if ASCII alphabetic.
 */
export function isAsciiAlpha(code: number): boolean {
  return (code >= 65 && code <= 90) || (code >= 97 && code <= 122);
}

/**
 * Test whether `code` is an ASCII decimal digit (`0-9`).
 *
 * @param code UTF-16 code unit.
 * @returns `true` if `'0'..'9'`.
 */
export function isAsciiDigit(code: number): boolean {
  return code >= 48 && code <= 57;
}

/**
 * Test whether `code` is an ASCII hexadecimal digit (`0-9`, `a-f`, `A-F`).
 *
 * @param code UTF-16 code unit.
 * @returns `true` if hexadecimal digit.
 */
export function isHexDigit(code: number): boolean {
  return (
    (code >= 48 && code <= 57) ||
    (code >= 65 && code <= 70) ||
    (code >= 97 && code <= 102)
  );
}

/**
 * Test whether `code` is a valid identifier continuation character (`A-Z`, `a-z`, `0-9`, `_`, `$`).
 *
 * @param code UTF-16 code unit.
 * @returns `true` if identifier character.
 */
export function isIdentChar(code: number): boolean {
  return isAsciiAlpha(code) || isAsciiDigit(code) || code === 95 || code === 36;
}

/**
 * Test whether `code` is horizontal whitespace (`' '` or `'\t'` or `'\r'`).
 *
 * @param code UTF-16 code unit.
 * @returns `true` if horizontal whitespace.
 */
export function isHorizWs(code: number): boolean {
  return code === 32 || code === 9 || code === 13;
}

/**
 * Append a non-empty `[start, end)` token to `out`, coalescing adjacent `plain` spans.
 *
 * @param out Mutable token buffer.
 * @param kind Semantic token kind.
 * @param start Inclusive start index.
 * @param end Exclusive end index.
 */
export function pushToken(out: Token[], kind: TokenKind, start: number, end: number): void {
  if (end <= start) {
    return;
  }
  const prev = out[out.length - 1];
  if (prev !== undefined && prev.kind === 'plain' && kind === 'plain' && prev.end === start) {
    out[out.length - 1] = { kind: 'plain', start: prev.start, end };
    return;
  }
  out.push({ kind, start, end });
}

/**
 * Scan a `/* ... *\/` comment starting at `pos` (`line[pos..pos+2] === '/*'`), classifying
 * `/* per TAG LOCATOR *\/` hardware provenance comments as `'citation'`.
 *
 * @param line Source line string.
 * @param pos Start index of `'/*'`.
 * @returns `{ end, kind }` where `end` is exclusive index after `'*\/'` or `line.length`.
 */
export function scanSlashStarComment(
  line: string,
  pos: number,
): { readonly end: number; readonly kind: 'comment' | 'citation' } {
  let i = pos + 2;
  while (i + 1 < line.length && !(line.charCodeAt(i) === 42 && line.charCodeAt(i + 1) === 47)) {
    i++;
  }
  const end = i + 1 < line.length ? i + 2 : line.length;
  const body = line.slice(pos + 2, i).trimStart();
  const kind = body.startsWith('per ') ? 'citation' : 'comment';
  return { end, kind };
}

/**
 * Scan a quoted string literal (`"..."` or `'...'`) starting at `pos`.
 *
 * @param line Source line string.
 * @param pos Index of the opening quote character.
 * @returns Exclusive end index of the string token.
 */
export function scanQuotedString(line: string, pos: number): number {
  const quote = line.charCodeAt(pos);
  let i = pos + 1;
  while (i < line.length) {
    const c = line.charCodeAt(i);
    if (c === 92 && i + 1 < line.length) {
      i += 2;
      continue;
    }
    i++;
    if (c === quote) {
      break;
    }
  }
  return i;
}

/**
 * Scan a numeric or hex/float immediate starting at `pos` (`0x...`, `0f...`, `0d...`, `-12.5e+3`).
 *
 * @param line Source line string.
 * @param pos Start index of digit or sign.
 * @returns `{ end, kind }` describing the scanned literal span.
 */
export function scanNumericLiteral(
  line: string,
  pos: number,
): { readonly end: number; readonly kind: 'immediate' | 'hex' } {
  let i = pos;
  if (line.charCodeAt(i) === 45 || line.charCodeAt(i) === 43) {
    i++;
  }
  if (
    i + 1 < line.length &&
    line.charCodeAt(i) === 48 &&
    (line.charCodeAt(i + 1) === 120 ||
      line.charCodeAt(i + 1) === 88 ||
      line.charCodeAt(i + 1) === 102 ||
      line.charCodeAt(i + 1) === 70 ||
      line.charCodeAt(i + 1) === 100 ||
      line.charCodeAt(i + 1) === 68)
  ) {
    const prefix = line.charCodeAt(i + 1);
    i += 2;
    while (i < line.length && isHexDigit(line.charCodeAt(i))) {
      i++;
    }
    return {
      end: i,
      kind: prefix === 120 || prefix === 88 ? 'hex' : 'immediate',
    };
  }
  while (i < line.length && isAsciiDigit(line.charCodeAt(i))) {
    i++;
  }
  if (i < line.length && line.charCodeAt(i) === 46 && i + 1 < line.length && isAsciiDigit(line.charCodeAt(i + 1))) {
    i++;
    while (i < line.length && isAsciiDigit(line.charCodeAt(i))) {
      i++;
    }
  }
  if (i < line.length && (line.charCodeAt(i) === 101 || line.charCodeAt(i) === 69)) {
    let next = i + 1;
    if (next < line.length && (line.charCodeAt(next) === 43 || line.charCodeAt(next) === 45)) {
      next++;
    }
    if (next < line.length && isAsciiDigit(line.charCodeAt(next))) {
      i = next;
      while (i < line.length && isAsciiDigit(line.charCodeAt(i))) {
        i++;
      }
    }
  }
  while (i < line.length && isAsciiAlpha(line.charCodeAt(i))) {
    i++;
  }
  return { end: i, kind: 'immediate' };
}

/**
 * Scan a bracketed memory or range operand (`[...]`) with balanced nesting starting at `pos`.
 *
 * @param line Source line string.
 * @param pos Index of `'['`.
 * @returns Exclusive end index after matching `']'` (or `line.length` if unclosed).
 */
export function scanBracketSpan(line: string, pos: number): number {
  let depth = 0;
  let i = pos;
  while (i < line.length) {
    const c = line.charCodeAt(i);
    if (c === 91) depth++;
    else if (c === 93) {
      depth--;
      if (depth === 0) {
        return i + 1;
      }
    }
    i++;
  }
  return line.length;
}

/** Bounded per-line token cache enabling sub-millisecond incremental re-tokenization. */
export class LineTokenCache {
  /** Maximum cached `(language, line)` entries before FIFO eviction. */
  private readonly maxEntries: number;
  /** Memoized line token arrays keyed by `language + "\0" + line`. */
  private readonly cache: Map<string, readonly Token[]>;

  /**
   * Create a `LineTokenCache` with bounded entry count.
   *
   * @param maxEntries Maximum cached `(language, line)` entries before FIFO eviction.
   */
  public constructor(maxEntries: number = 8192) {
    this.maxEntries = maxEntries;
    this.cache = new Map();
  }

  /**
   * Tokenize a single `line` using `tokenizer`, serving cached offsets when unchanged.
   *
   * @param tokenizer Language-specific `LineTokenizer`.
   * @param line Single line without `\n`.
   * @returns Readonly array of `[0, line.length)` tokens.
   */
  public tokenizeLine(tokenizer: LineTokenizer, line: string): readonly Token[] {
    const key = `${tokenizer.language}\0${line}`;
    const hit = this.cache.get(key);
    if (hit !== undefined) {
      return hit;
    }
    const computed = tokenizer.tokenizeLine(line);
    if (this.cache.size >= this.maxEntries) {
      const oldest = this.cache.keys().next();
      if (!oldest.done) {
        this.cache.delete(oldest.value);
      }
    }
    this.cache.set(key, computed);
    return computed;
  }

  /**
   * Tokenize multi-line `text` into document-wide `[start, end)` token spans,
   * handling multi-line `/* ... *\/` block comments cleanly across lines.
   *
   * @param tokenizer Language-specific `LineTokenizer`.
   * @param text Full multi-line source string.
   * @returns Lossless document-wide `Token[]` covering `[0, text.length)`.
   */
  public tokenizeDocument(tokenizer: LineTokenizer, text: string): readonly Token[] {
    if (text.length === 0) {
      return [];
    }
    const out: Token[] = [];
    const allowBlockComment = tokenizer.language !== 'hlasm';
    const semiIsComment =
      tokenizer.language !== 'ptx' &&
      tokenizer.language !== 'spv' &&
      tokenizer.language !== 'diag';
    let inBlockComment = false;
    let lineStart = 0;

    while (lineStart <= text.length) {
      let lineEnd = text.indexOf('\n', lineStart);
      const hasNewline = lineEnd >= 0;
      if (!hasNewline) {
        lineEnd = text.length;
      }
      const line = text.slice(lineStart, lineEnd);

      if (inBlockComment) {
        const closeIdx = line.indexOf('*/');
        if (closeIdx < 0) {
          pushToken(out, 'comment', lineStart, lineEnd);
        } else {
          pushToken(out, 'comment', lineStart, lineStart + closeIdx + 2);
          inBlockComment = false;
          const tail = line.slice(closeIdx + 2);
          if (tail.length > 0) {
            const tailTokens = this.tokenizeLine(tokenizer, tail);
            const base = lineStart + closeIdx + 2;
            for (const tok of tailTokens) {
              pushToken(out, tok.kind, base + tok.start, base + tok.end);
            }
          }
        }
      } else {
        const unclosedIdx = allowBlockComment
          ? findUnclosedBlockComment(line, semiIsComment)
          : -1;
        if (unclosedIdx >= 0) {
          const head = line.slice(0, unclosedIdx);
          if (head.length > 0) {
            const headTokens = this.tokenizeLine(tokenizer, head);
            for (const tok of headTokens) {
              pushToken(out, tok.kind, lineStart + tok.start, lineStart + tok.end);
            }
          }
          pushToken(out, 'comment', lineStart + unclosedIdx, lineEnd);
          inBlockComment = true;
        } else {
          const lineTokens = this.tokenizeLine(tokenizer, line);
          for (const tok of lineTokens) {
            pushToken(out, tok.kind, lineStart + tok.start, lineStart + tok.end);
          }
        }
      }

      if (!hasNewline) {
        break;
      }
      pushToken(out, 'plain', lineEnd, lineEnd + 1);
      lineStart = lineEnd + 1;
    }

    return out;
  }

  /** Clear all cached line token arrays. */
  public clear(): void {
    this.cache.clear();
  }
}

/**
 * Locate an unclosed `/*` outside strings/line-comments on `line`, or `-1` if none.
 *
 * @param line Single source line.
 * @param semiIsComment Whether `;` begins a single-line comment in this language.
 * @returns Start index of unclosed `/*` or `-1`.
 */
function findUnclosedBlockComment(line: string, semiIsComment: boolean): number {
  let i = 0;
  while (i < line.length) {
    const c = line.charCodeAt(i);
    if (c === 34 || c === 39) {
      i = scanQuotedString(line, i);
      continue;
    }
    if (c === 47 && i + 1 < line.length && line.charCodeAt(i + 1) === 47) {
      return -1;
    }
    if (semiIsComment && c === 59) {
      return -1;
    }
    if (c === 47 && i + 1 < line.length && line.charCodeAt(i + 1) === 42) {
      const close = line.indexOf('*/', i + 2);
      if (close < 0) {
        return i;
      }
      i = close + 2;
      continue;
    }
    i++;
  }
  return -1;
}
