/**
 * @file Deterministic $O(n)$ lexical tokenizer for Latimer's Lingua IR (`spec/ir/ops.spec`).
 * @module highlight/lingua
 */

import {
  isAsciiAlpha,
  isAsciiDigit,
  isHorizWs,
  isIdentChar,
  pushToken,
  scanNumericLiteral,
  scanSlashStarComment,
} from './types.js';
import type { LineTokenizer, Token } from './types.js';

/** Complete set of Lingua IR opcodes from `spec/ir/ops.spec`. */
const LINGUA_OPCODES: ReadonlySet<string> = new Set([
  'nop',
  'const',
  'sreg',
  'arg',
  'iadd',
  'isub',
  'imul',
  'imulh',
  'idiv',
  'irem',
  'ineg',
  'imin',
  'imax',
  'fadd',
  'fsub',
  'fmul',
  'fdiv',
  'fma',
  'fneg',
  'fabs',
  'fmin',
  'fmax',
  'fminnum',
  'fmaxnum',
  'fsqrt',
  'frcp',
  'flog2',
  'fexp2',
  'fsin',
  'fcos',
  'ftanh',
  'ffloor',
  'fceil',
  'fround',
  'ftrunc',
  'fftz',
  'fsat',
  'fldexp',
  'ffrexpm',
  'ffrexpe',
  'band',
  'bor',
  'bxor',
  'bnot',
  'bshl',
  'bshr',
  'bsar',
  'bpopc',
  'bclz',
  'bbrev',
  'bperm',
  'mov',
  'cvt',
  'cmp',
  'fclass',
  'sel',
  'load',
  'store',
  'sload',
  'sstore',
  'lload',
  'lstore',
  'gload',
  'gstore',
  'atomadd',
  'atomand',
  'atomor',
  'atomxor',
  'atommin',
  'atommax',
  'atomxch',
  'atomcas',
  'br',
  'brc',
  'brcu',
  'call',
  'ret',
  'exit',
  'trap',
  'pushexec',
  'popexec',
  'andexec',
  'elseexec',
  'allexec',
  'fence',
  'bar',
  'wait',
  'readexec',
  'ballot',
  'vany',
  'vall',
  'gany',
  'gall',
  'gpopc',
  'shuffle',
  'shflown',
  'readlane',
  'readfrst',
  'redadd',
  'redand',
  'redor',
  'redxor',
  'redmin',
  'redmax',
  'matmul',
  'lperm',
  'frag',
]);

/** Complete set of Lingua IR scalar and predicate types from `spec/ir/ops.spec`. */
const LINGUA_TYPES: ReadonlySet<string> = new Set([
  'none',
  'pred',
  'i8',
  'i16',
  'i32',
  'i64',
  'u8',
  'u16',
  'u32',
  'u64',
  'b8',
  'b16',
  'b32',
  'b64',
  'f16',
  'f32',
  'f64',
  'bf16',
]);

/** Lingua IR comparison modes, memory orderings, memory scopes, and rounding modes. */
const LINGUA_MODIFIERS: ReadonlySet<string> = new Set([
  'eq',
  'ne',
  'lt',
  'le',
  'gt',
  'ge',
  'equ',
  'neu',
  'ltu',
  'leu',
  'gtu',
  'geu',
  'num',
  'nan',
  'weak',
  'relaxed',
  'acquire',
  'release',
  'acqrel',
  'sc',
  'wave',
  'group',
  'cluster',
  'agent',
  'system',
  'rne',
  'rtn',
  'rtp',
  'rtz',
  'from',
]);

/** Lingua IR built-in system register names (`lid.x`, `gid.x`, `lane`, `smem`, etc.). */
const LINGUA_SYSREGS: ReadonlySet<string> = new Set([
  'lid.x',
  'lid.y',
  'lid.z',
  'lsz.x',
  'lsz.y',
  'lsz.z',
  'gid.x',
  'gid.y',
  'gid.z',
  'gsz.x',
  'gsz.y',
  'gsz.z',
  'lane',
  'lmem',
  'stack',
  'acc',
  'smem',
  'gmem',
]);

/**
 * Check whether `word` has prefix `prefix` followed exclusively by one or more digits.
 *
 * @param word Token string.
 * @param prefix Single ASCII character code (`'v'` or `'L'`).
 * @returns `true` if `word` matches `v0..v65535` or `L0..L1023`.
 */
function hasDigitSuffix(word: string, prefix: number): boolean {
  if (word.length < 2 || word.charCodeAt(0) !== prefix) return false;
  for (let i = 1; i < word.length; i++) {
    if (!isAsciiDigit(word.charCodeAt(i))) return false;
  }
  return true;
}

/** Linear-time Lingua IR line tokenizer. */
export const linguaTokenizer: LineTokenizer = {
  language: 'lingua',

  /**
   * Tokenize a single Lingua IR listing line into `[0, line.length)` tokens.
   *
   * @param line Lingua IR listing line.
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

      if (
        isAsciiDigit(c) ||
        ((c === 45 || c === 43) && i + 1 < line.length && isAsciiDigit(line.charCodeAt(i + 1)))
      ) {
        const num = scanNumericLiteral(line, i);
        pushToken(out, num.kind, i, num.end);
        i = num.end;
        continue;
      }

      if (isAsciiAlpha(c) || c === 95) {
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
        if (LINGUA_OPCODES.has(word)) {
          pushToken(out, 'opcode', s, i);
        } else if (LINGUA_TYPES.has(word)) {
          pushToken(out, 'type', s, i);
        } else if (LINGUA_SYSREGS.has(word)) {
          pushToken(out, 'sysreg', s, i);
        } else if (LINGUA_MODIFIERS.has(word)) {
          pushToken(out, 'modifier', s, i);
        } else if (hasDigitSuffix(word, 118)) {
          pushToken(out, 'register', s, i);
        } else if (hasDigitSuffix(word, 76)) {
          pushToken(out, 'label', s, i);
        } else {
          pushToken(out, 'plain', s, i);
        }
        continue;
      }

      if (c === 44 || c === 40 || c === 41) {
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
