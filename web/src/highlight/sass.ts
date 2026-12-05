/**
 * @file Deterministic $O(n)$ lexical tokenizer for NVIDIA SASS assembly and disassembly.
 * @module highlight/sass
 */

import {
  isAsciiAlpha,
  isAsciiDigit,
  isHorizWs,
  isIdentChar,
  pushToken,
  scanBracketSpan,
  scanNumericLiteral,
  scanSlashStarComment,
} from './types.js';
import type { LineTokenizer, Token, TokenKind } from './types.js';

/**
 * Classify an uppercase SASS identifier token (`R0`, `UR4`, `P0`, `UPT`, `B0`, `SR_TID.X`, etc.).
 *
 * @param word Candidate SASS token text.
 * @returns Semantic `TokenKind` or `null` if not a dedicated register class.
 */
function classifySassRegister(word: string): TokenKind | null {
  if (word === 'RZ') return 'register';
  if (word === 'URZ') return 'uregister';
  if (word === 'PT' || word === 'UPT') return 'predicate';
  if (word.startsWith('SR_')) return 'sysreg';
  const dotIdx = word.indexOf('.');
  const base = dotIdx >= 0 ? word.slice(0, dotIdx) : word;

  if (base.charCodeAt(0) === 82 && areAllDigits(base, 1)) {
    return 'register';
  }
  if (base.charCodeAt(0) === 85 && base.charCodeAt(1) === 82 && areAllDigits(base, 2)) {
    return 'uregister';
  }
  if (base.charCodeAt(0) === 80 && areAllDigits(base, 1)) {
    return 'predicate';
  }
  if (base.charCodeAt(0) === 85 && base.charCodeAt(1) === 80 && areAllDigits(base, 2)) {
    return 'predicate';
  }
  if (base.charCodeAt(0) === 66 && areAllDigits(base, 1)) {
    return 'sysreg';
  }
  return null;
}

/**
 * Check whether `str.slice(from)` contains at least one character and only ASCII digits.
 *
 * @param str String to check.
 * @param from Starting index.
 * @returns `true` if every character from `from` is `'0'..'9'`.
 */
function areAllDigits(str: string, from: number): boolean {
  if (from >= str.length) return false;
  for (let i = from; i < str.length; i++) {
    if (!isAsciiDigit(str.charCodeAt(i))) return false;
  }
  return true;
}

/** Linear-time NVIDIA SASS line tokenizer. */
export const sassTokenizer: LineTokenizer = {
  language: 'sass',

  /**
   * Tokenize a single SASS assembly line into lossless `[0, line.length)` tokens.
   *
   * @param line SASS source/disassembly line.
   * @returns Lossless `Token[]` array.
   */
  tokenizeLine(line: string): readonly Token[] {
    const out: Token[] = [];
    let i = 0;
    let seenMnemonic = false;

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

      // Guard predicate: @P0, @!P1, @PT, @!UPT
      if (c === 64) {
        const s = i;
        i++;
        if (i < line.length && line.charCodeAt(i) === 33) i++;
        while (i < line.length && isIdentChar(line.charCodeAt(i))) i++;
        pushToken(out, 'predicate', s, i);
        continue;
      }

      // Constant bank `c[0x0][0x160]` or descriptor `desc[UR4][R2.64]`
      if (
        (c === 99 && i + 1 < line.length && line.charCodeAt(i + 1) === 91) ||
        (line.startsWith('desc[', i))
      ) {
        const s = i;
        i += c === 99 ? 1 : 4;
        while (i < line.length && line.charCodeAt(i) === 91) {
          i = scanBracketSpan(line, i);
        }
        pushToken(out, 'memory', s, i);
        continue;
      }

      // Global/shared memory bracket operand: [R2.64+0x10]
      if (c === 91) {
        const end = scanBracketSpan(line, i);
        pushToken(out, 'memory', i, end);
        i = end;
        continue;
      }

      // Numeric or hex immediate
      if (
        isAsciiDigit(c) ||
        ((c === 45 || c === 43) && i + 1 < line.length && isAsciiDigit(line.charCodeAt(i + 1)))
      ) {
        const num = scanNumericLiteral(line, i);
        pushToken(out, num.kind, i, num.end);
        i = num.end;
        continue;
      }

      // Identifier, register, or dot-qualified SASS mnemonic (IMAD.MOV.U32)
      if (isAsciiAlpha(c) || c === 95 || c === 46) {
        const s = i;
        while (
          i < line.length &&
          (isIdentChar(line.charCodeAt(i)) || line.charCodeAt(i) === 46)
        ) {
          i++;
        }
        if (i < line.length && line.charCodeAt(i) === 58) {
          i++;
          pushToken(out, 'label', s, i);
          continue;
        }
        const word = line.slice(s, i);
        if (word.startsWith('.')) {
          pushToken(out, 'directive', s, i);
          continue;
        }
        const regKind = classifySassRegister(word);
        if (regKind !== null && seenMnemonic) {
          pushToken(out, regKind, s, i);
          continue;
        }
        if (!seenMnemonic) {
          seenMnemonic = true;
          const dot = word.indexOf('.');
          if (dot < 0) {
            pushToken(out, 'opcode', s, i);
          } else {
            pushToken(out, 'opcode', s, s + dot);
            pushToken(out, 'modifier', s + dot, i);
          }
          continue;
        }
        pushToken(out, regKind ?? 'modifier', s, i);
        continue;
      }

      if (c === 44 || c === 123 || c === 125) {
        pushToken(out, 'punctuation', i, i + 1);
        i++;
        continue;
      }

      pushToken(out, 'operator', i, i + 1);
      i++;
    }

    return out;
  },
};
