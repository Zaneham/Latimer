/**
 * @file Column-aware $O(n)$ lexical tokenizer for z/Architecture HLASM (`src/be/z/lt_z.c`).
 * @module highlight/hlasm
 */

import {
  isAsciiAlpha,
  isAsciiDigit,
  isHorizWs,
  isIdentChar,
  pushToken,
  scanNumericLiteral,
  scanQuotedString,
} from './types.js';
import type { LineTokenizer, Token } from './types.js';

/** Standard z/Architecture High Level Assembler control directives. */
const HLASM_DIRECTIVES: ReadonlySet<string> = new Set([
  'CSECT',
  'DSECT',
  'RSECT',
  'USING',
  'DROP',
  'EQU',
  'DC',
  'DS',
  'LTORG',
  'END',
  'TITLE',
  'PRINT',
  'SPACE',
  'EJECT',
  'MACRO',
  'MEND',
  'COPY',
]);

/**
 * Check whether `word` is an HLASM register symbol (`R0`..`R15`, `F0`..`F15`, `V0`..`V31`).
 *
 * @param word Uppercase token.
 * @returns `true` if `word` names a general, floating-point, or vector register.
 */
function isHlasmRegister(word: string): boolean {
  if (word.length < 2 || word.length > 3) return false;
  const c0 = word.charCodeAt(0);
  if (c0 !== 82 && c0 !== 70 && c0 !== 86) return false;
  for (let i = 1; i < word.length; i++) {
    if (!isAsciiDigit(word.charCodeAt(i))) return false;
  }
  const idx = Number.parseInt(word.slice(1), 10);
  return c0 === 86 ? idx <= 31 : idx <= 15;
}

/** Column-aware z/Architecture HLASM line tokenizer. */
export const hlasmTokenizer: LineTokenizer = {
  language: 'hlasm',

  /**
   * Tokenize a single HLASM source card/line into lossless `[0, line.length)` tokens.
   *
   * Column 1 `*` or `.*` denotes a full-line comment; column 1..8 non-blank symbol
   * denotes a label; column 72 non-blank denotes a continuation marker.
   *
   * @param line HLASM source line.
   * @returns Lossless `Token[]` array.
   */
  tokenizeLine(line: string): readonly Token[] {
    const out: Token[] = [];
    if (line.length === 0) {
      return out;
    }

    // Full-line HLASM comment starting in column 1 (`*` or `.*`)
    if (
      line.charCodeAt(0) === 42 ||
      (line.length >= 2 && line.charCodeAt(0) === 46 && line.charCodeAt(1) === 42)
    ) {
      pushToken(out, 'comment', 0, line.length);
      return out;
    }

    const bodyLimit = line.length >= 72 && line.charCodeAt(71) !== 32 ? 71 : line.length;
    let i = 0;

    // Column 1 name/label field
    if (!isHorizWs(line.charCodeAt(0))) {
      while (i < bodyLimit && !isHorizWs(line.charCodeAt(i))) {
        i++;
      }
      pushToken(out, 'label', 0, i);
    }

    // Whitespace before operation field
    if (i < bodyLimit && isHorizWs(line.charCodeAt(i))) {
      const s = i;
      while (i < bodyLimit && isHorizWs(line.charCodeAt(i))) i++;
      pushToken(out, 'plain', s, i);
    }

    // Operation (mnemonic / directive) field
    if (i < bodyLimit) {
      const s = i;
      while (i < bodyLimit && !isHorizWs(line.charCodeAt(i))) i++;
      const op = line.slice(s, i).toUpperCase();
      pushToken(out, HLASM_DIRECTIVES.has(op) ? 'directive' : 'opcode', s, i);
    }

    // Whitespace before operand field
    if (i < bodyLimit && isHorizWs(line.charCodeAt(i))) {
      const s = i;
      while (i < bodyLimit && isHorizWs(line.charCodeAt(i))) i++;
      pushToken(out, 'plain', s, i);
    }

    // Operand field (stops at first unquoted whitespace, after which HLASM remarks begin)
    while (i < bodyLimit) {
      const c = line.charCodeAt(i);
      if (isHorizWs(c)) {
        pushToken(out, 'comment', i, bodyLimit);
        i = bodyLimit;
        break;
      }
      if (c === 39) {
        const end = Math.min(bodyLimit, scanQuotedString(line, i));
        pushToken(out, 'string', i, end);
        i = end;
        continue;
      }
      if (
        (c === 88 || c === 67 || c === 70 || c === 68 || c === 69) &&
        i + 1 < bodyLimit &&
        line.charCodeAt(i + 1) === 39
      ) {
        const end = Math.min(bodyLimit, scanQuotedString(line, i + 1));
        pushToken(out, c === 88 ? 'hex' : 'immediate', i, end);
        i = end;
        continue;
      }
      if (isAsciiDigit(c) || ((c === 45 || c === 43) && i + 1 < bodyLimit && isAsciiDigit(line.charCodeAt(i + 1)))) {
        const num = scanNumericLiteral(line, i);
        const end = Math.min(bodyLimit, num.end);
        pushToken(out, num.kind, i, end);
        i = end;
        continue;
      }
      if (isAsciiAlpha(c) || c === 95 || c === 64 || c === 35 || c === 36) {
        const s = i;
        while (
          i < bodyLimit &&
          (isIdentChar(line.charCodeAt(i)) || line.charCodeAt(i) === 64 || line.charCodeAt(i) === 35)
        ) {
          i++;
        }
        const word = line.slice(s, i).toUpperCase();
        pushToken(out, isHlasmRegister(word) ? 'register' : 'plain', s, i);
        continue;
      }
      if (c === 40 || c === 41 || c === 44) {
        pushToken(out, 'punctuation', i, i + 1);
        i++;
        continue;
      }
      pushToken(out, 'operator', i, i + 1);
      i++;
    }

    // Column 72 continuation character + columns 73..80 sequence field
    if (bodyLimit < line.length) {
      pushToken(out, 'keyword', 71, 72);
      if (line.length > 72) {
        pushToken(out, 'comment', 72, line.length);
      }
    }

    return out;
  },
};
