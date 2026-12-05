/**
 * @file Deterministic $O(n)$ lexical tokenizer for CPU machine-code listings (`x86-64`, `aarch64`,
 * `RV64`), hex/ELF dumps, `lt_why` refusal codes (`[W_*]`), and Booth-format abend dumps.
 * @module highlight/diag
 */

import {
  isAsciiAlpha,
  isAsciiDigit,
  isHexDigit,
  isHorizWs,
  isIdentChar,
  pushToken,
  scanNumericLiteral,
  scanQuotedString,
  scanSlashStarComment,
} from './types.js';
import type { LineTokenizer, Token } from './types.js';

/** Structural section headers and status badges in Booth abend dumps and runner reports. */
const DIAG_KEYWORDS: ReadonlySet<string> = new Set([
  'ABEND',
  'LATIMER',
  'GUEST',
  'HOST',
  'KERNEL',
  'STAGE',
  'REASON',
  'STACK',
  'TAIL',
  'BYTES',
  'MATCH',
  'DIFF',
]);

/**
 * Check whether `str` consists solely of hexadecimal digits.
 *
 * @param str Candidate token string.
 * @returns `true` if non-empty and all characters are hex digits.
 */
function isPureHexRun(str: string): boolean {
  if (str.length < 2) return false;
  for (let i = 0; i < str.length; i++) {
    if (!isHexDigit(str.charCodeAt(i))) return false;
  }
  return true;
}

/** Linear-time CPU disassembly, hex dump, refusal (`W_*`), and abend dump tokenizer. */
export const diagTokenizer: LineTokenizer = {
  language: 'diag',

  /**
   * Tokenize a single diagnostic, hex-dump, or CPU code-listing line into `[0, line.length)`.
   *
   * @param line Diagnostic / hex / abend line.
   * @returns Lossless `Token[]` array.
   */
  tokenizeLine(line: string): readonly Token[] {
    const out: Token[] = [];
    let i = 0;

    while (i < line.length) {
      const c = line.charCodeAt(i);

      if (isHorizWs(c)) {
        const s = i;
        while (i < line.length && isHorizWs(line.charCodeAt(i))) i++;
        pushToken(out, 'plain', s, i);
        continue;
      }

      if (c === 59 || (c === 47 && i + 1 < line.length && line.charCodeAt(i + 1) === 47)) {
        pushToken(out, 'comment', i, line.length);
        break;
      }

      if (c === 47 && i + 1 < line.length && line.charCodeAt(i + 1) === 42) {
        const blk = scanSlashStarComment(line, i);
        pushToken(out, blk.kind, i, blk.end);
        i = blk.end;
        continue;
      }

      if (c === 34) {
        const end = scanQuotedString(line, i);
        pushToken(out, 'string', i, end);
        i = end;
        continue;
      }

      // Bracketed refusal tag: `[W_NODECODE]` or `[LT_W_*]`
      if (c === 91) {
        const close = line.indexOf(']', i + 1);
        if (close > i) {
          const inner = line.slice(i + 1, close);
          const isRefusal = inner.startsWith('W_') || inner.startsWith('LT_W_');
          pushToken(out, isRefusal ? 'refusal' : 'memory', i, close + 1);
          i = close + 1;
          continue;
        }
      }

      // Directive: `.word`, `.byte`, `.text`
      if (c === 46 && i + 1 < line.length && isAsciiAlpha(line.charCodeAt(i + 1))) {
        const s = i;
        i++;
        while (i < line.length && isIdentChar(line.charCodeAt(i))) i++;
        pushToken(out, 'directive', s, i);
        continue;
      }

      // Hex byte pair / hex address / numeric literal
      if (isHexDigit(c)) {
        const s = i;
        if (
          c === 48 &&
          i + 1 < line.length &&
          (line.charCodeAt(i + 1) === 120 || line.charCodeAt(i + 1) === 88)
        ) {
          const num = scanNumericLiteral(line, i);
          pushToken(out, num.kind, s, num.end);
          i = num.end;
          continue;
        }
        while (i < line.length && isIdentChar(line.charCodeAt(i))) {
          i++;
        }
        const word = line.slice(s, i);
        if (isPureHexRun(word)) {
          if (i < line.length && line.charCodeAt(i) === 58) {
            i++;
            pushToken(out, 'label', s, i);
          } else {
            pushToken(out, 'hex', s, i);
          }
        } else if (isAsciiDigit(c)) {
          pushToken(out, 'immediate', s, i);
        } else if (DIAG_KEYWORDS.has(word)) {
          pushToken(out, 'keyword', s, i);
        } else {
          pushToken(out, 'plain', s, i);
        }
        continue;
      }

      if (isAsciiAlpha(c) || c === 95) {
        const s = i;
        while (i < line.length && isIdentChar(line.charCodeAt(i))) i++;
        const word = line.slice(s, i);
        if (i < line.length && line.charCodeAt(i) === 58) {
          i++;
          pushToken(out, 'label', s, i);
        } else if (word.startsWith('W_') || word.startsWith('LT_W_')) {
          pushToken(out, 'refusal', s, i);
        } else if (DIAG_KEYWORDS.has(word)) {
          pushToken(out, 'keyword', s, i);
        } else {
          pushToken(out, 'plain', s, i);
        }
        continue;
      }

      pushToken(out, 'punctuation', i, i + 1);
      i++;
    }

    return out;
  },
};
