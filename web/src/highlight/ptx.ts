/**
 * @file Deterministic $O(n)$ lexical tokenizer for published NVIDIA PTX text.
 * @module highlight/ptx
 */

import {
  isAsciiAlpha,
  isAsciiDigit,
  isHorizWs,
  isIdentChar,
  pushToken,
  scanBracketSpan,
  scanNumericLiteral,
  scanQuotedString,
  scanSlashStarComment,
} from './types.js';
import type { LineTokenizer, Token, TokenKind } from './types.js';

/** Published PTX module, kernel, storage-space, and tuning directives. */
const PTX_DIRECTIVES: ReadonlySet<string> = new Set([
  '.version',
  '.target',
  '.address_size',
  '.visible',
  '.extern',
  '.weak',
  '.entry',
  '.func',
  '.reg',
  '.sreg',
  '.param',
  '.local',
  '.shared',
  '.global',
  '.const',
  '.tex',
  '.pragma',
  '.loc',
  '.file',
  '.align',
  '.maxnreg',
  '.maxntid',
  '.reqntid',
  '.minnctapersm',
]);

/** Published PTX scalar and packed vector type specifiers. */
const PTX_TYPES: ReadonlySet<string> = new Set([
  '.pred',
  '.s8',
  '.s16',
  '.s32',
  '.s64',
  '.u8',
  '.u16',
  '.u32',
  '.u64',
  '.b8',
  '.b16',
  '.b32',
  '.b64',
  '.f16',
  '.f16x2',
  '.f32',
  '.f64',
  '.bf16',
  '.bf16x2',
]);

/** Published PTX predefined read-only special registers (`%tid`, `%ctaid`, etc.). */
const PTX_SYSREGS: ReadonlySet<string> = new Set([
  '%tid',
  '%ntid',
  '%ctaid',
  '%nctaid',
  '%laneid',
  '%warpid',
  '%nwarpid',
  '%smid',
  '%nsmid',
  '%gridid',
  '%clock',
  '%clock64',
  '%lanemask_eq',
  '%lanemask_le',
  '%lanemask_lt',
  '%lanemask_ge',
  '%lanemask_gt',
]);

/** Published PTX root instruction mnemonics. */
const PTX_OPCODES: ReadonlySet<string> = new Set([
  'add',
  'sub',
  'mul',
  'mad',
  'mul24',
  'mad24',
  'sad',
  'div',
  'rem',
  'abs',
  'neg',
  'min',
  'max',
  'popc',
  'clz',
  'bfind',
  'brev',
  'bfe',
  'bfi',
  'prmt',
  'fma',
  'rcp',
  'sqrt',
  'rsqrt',
  'sin',
  'cos',
  'lg2',
  'ex2',
  'tanh',
  'cvt',
  'cvta',
  'set',
  'setp',
  'selp',
  'slct',
  'and',
  'or',
  'xor',
  'not',
  'cnot',
  'shl',
  'shr',
  'shf',
  'mov',
  'shfl',
  'ld',
  'ldu',
  'st',
  'prefetch',
  'atom',
  'red',
  'vote',
  'match',
  'activemask',
  'redux',
  'mma',
  'wmma',
  'ldmatrix',
  'bra',
  'call',
  'ret',
  'exit',
  'trap',
  'bar',
  'barrier',
  'membar',
  'fence',
]);

/**
 * Emit a dot-chained PTX mnemonic (`ld.param.u64`, `fma.rn.ftz.f32`) as an
 * `'opcode'` head followed by `'type'` / `'modifier'` suffixes.
 *
 * @param out Output token array.
 * @param line Source line string.
 * @param start Start index of mnemonic.
 * @param end Exclusive end index of full dot-chained token.
 */
function emitChainedOpcode(out: Token[], line: string, start: number, end: number): void {
  const firstDot = line.indexOf('.', start);
  if (firstDot < 0 || firstDot >= end) {
    pushToken(out, 'opcode', start, end);
    return;
  }
  pushToken(out, 'opcode', start, firstDot);
  let segStart = firstDot;
  while (segStart < end) {
    let nextDot = line.indexOf('.', segStart + 1);
    if (nextDot < 0 || nextDot > end) {
      nextDot = end;
    }
    const seg = line.slice(segStart, nextDot);
    const kind: TokenKind = PTX_TYPES.has(seg) ? 'type' : 'modifier';
    pushToken(out, kind, segStart, nextDot);
    segStart = nextDot;
  }
}

/** Linear-time PTX line tokenizer. */
export const ptxTokenizer: LineTokenizer = {
  language: 'ptx',

  /**
   * Tokenize a single PTX source line into lossless `[0, line.length)` tokens.
   *
   * @param line PTX line without trailing newline.
   * @returns Token array partitioning `line`.
   */
  tokenizeLine(line: string): readonly Token[] {
    const out: Token[] = [];
    let i = 0;
    let seenOpcodeOnStmt = false;

    while (i < line.length) {
      const c = line.charCodeAt(i);

      if (isHorizWs(c)) {
        const s = i;
        while (i < line.length && isHorizWs(line.charCodeAt(i))) i++;
        pushToken(out, 'plain', s, i);
        continue;
      }

      if (c === 47 && i + 1 < line.length && line.charCodeAt(i + 1) === 47) {
        pushToken(out, 'comment', i, line.length);
        break;
      }

      if (c === 47 && i + 1 < line.length && line.charCodeAt(i + 1) === 42) {
        const blk = scanSlashStarComment(line, i);
        pushToken(out, blk.kind, i, blk.end);
        i = blk.end;
        continue;
      }

      if (c === 34 || c === 39) {
        const end = scanQuotedString(line, i);
        pushToken(out, 'string', i, end);
        i = end;
        continue;
      }

      // Guard predicate: @p0, @!p1, @%p2
      if (c === 64) {
        const s = i;
        i++;
        if (i < line.length && line.charCodeAt(i) === 33) i++;
        if (i < line.length && line.charCodeAt(i) === 37) i++;
        while (i < line.length && isIdentChar(line.charCodeAt(i))) i++;
        pushToken(out, 'predicate', s, i);
        continue;
      }

      // Directive or dot-type: .version, .entry, .u64
      if (c === 46 && i + 1 < line.length && isAsciiAlpha(line.charCodeAt(i + 1))) {
        const s = i;
        i++;
        while (i < line.length && isIdentChar(line.charCodeAt(i))) i++;
        const word = line.slice(s, i);
        const kind: TokenKind = PTX_TYPES.has(word)
          ? 'type'
          : PTX_DIRECTIVES.has(word)
            ? 'directive'
            : 'modifier';
        pushToken(out, kind, s, i);
        continue;
      }

      // Virtual register or system register: %tid.x, %rd1, %r<32>, %p0
      if (c === 37) {
        const s = i;
        i++;
        while (i < line.length && isIdentChar(line.charCodeAt(i))) i++;
        const base = line.slice(s, i);
        if (PTX_SYSREGS.has(base)) {
          if (i + 1 < line.length && line.charCodeAt(i) === 46 && isAsciiAlpha(line.charCodeAt(i + 1))) {
            i += 2;
          }
          pushToken(out, 'sysreg', s, i);
          continue;
        }
        if (i < line.length && line.charCodeAt(i) === 60) {
          const close = line.indexOf('>', i + 1);
          if (close > i) {
            i = close + 1;
          }
        }
        const isPred = base.startsWith('%p');
        pushToken(out, isPred ? 'predicate' : 'register', s, i);
        continue;
      }

      // Bracketed memory operand: [%rd1+16]
      if (c === 91) {
        const end = scanBracketSpan(line, i);
        pushToken(out, 'memory', i, end);
        i = end;
        continue;
      }

      // Numeric / hex / 0f... / 0d... immediate
      if (
        isAsciiDigit(c) ||
        ((c === 45 || c === 43) && i + 1 < line.length && isAsciiDigit(line.charCodeAt(i + 1)))
      ) {
        const num = scanNumericLiteral(line, i);
        pushToken(out, num.kind, i, num.end);
        i = num.end;
        continue;
      }

      // Identifier, label ($L__BB0_1:), or dot-chained opcode
      if (isAsciiAlpha(c) || c === 95 || c === 36) {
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
        const full = line.slice(s, i);
        const dotIdx = full.indexOf('.');
        const head = dotIdx >= 0 ? full.slice(0, dotIdx) : full;
        if (!seenOpcodeOnStmt && PTX_OPCODES.has(head)) {
          seenOpcodeOnStmt = true;
          emitChainedOpcode(out, line, s, i);
        } else {
          pushToken(out, full.startsWith('$') ? 'label' : 'plain', s, i);
        }
        continue;
      }

      if (c === 59 || c === 123 || c === 125) {
        seenOpcodeOnStmt = false;
        pushToken(out, 'punctuation', i, i + 1);
        i++;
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
