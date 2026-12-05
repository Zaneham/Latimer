/**
 * @file Deterministic $O(n)$ lexical tokenizer for Tenstorrent Tensix SFPU mnemonics & hex words.
 * @module highlight/ttx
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
import type { LineTokenizer, Token } from './types.js';

/** Tenstorrent Wormhole B0 / Blackhole SFPU and config unit mnemonics (`spec/ttx/*.spec`). */
const TTX_OPCODES: ReadonlySet<string> = new Set([
  'SFPLOAD',
  'SFPLOADI',
  'SFPSTORE',
  'SFPMAD',
  'SFPADD',
  'SFPMUL',
  'SFPIADD',
  'SFPSHFT',
  'SFPSHFT2',
  'SFPSETCC',
  'SFPENCC',
  'SFPCOMPC',
  'SFPLUT',
  'SFPLUTFP32',
  'SFPARECIP',
  'SFPEXEXP',
  'SFPEXMAN',
  'SFPSETEXP',
  'SFPSETMAN',
  'SFPSETSGN',
  'SFPPUSHC',
  'SFPPOPC',
  'SFPNOP',
  'SFPLOADMACRO',
  'SFPCONFIG',
  'SFPABS',
  'SFPAND',
  'SFPOR',
  'SFPXOR',
  'SFPNOT',
  'SFPLZ',
  'SFPMOV',
  'SFPCAST',
  'SFPSTOCHRND',
  'SFPSWAP',
  'SFPTRANSP',
  'SETRWC',
  'INCRWC',
  'MVMUL',
  'UNPACR',
  'PACR',
  'MOP',
  'NOP',
]);

/** Tensix SFPU and RWC field/modifier names emitted by disassemblers. */
const TTX_MODIFIERS: ReadonlySet<string> = new Set([
  'lreg_ind',
  'instr_mod0',
  'sfpu_addr_mode',
  'dest_reg_addr',
  'imm16_math',
  'imm12_math',
  'lreg_src_a',
  'lreg_src_b',
  'lreg_src_c',
  'lreg_dest',
  'rwc_a',
  'rwc_b',
  'rwc_d',
  'rwc_cr',
]);

/** Linear-time Tenstorrent Tensix SFPU line tokenizer. */
export const ttxTokenizer: LineTokenizer = {
  language: 'ttx',

  /**
   * Tokenize a single Tensix SFPU source/disassembly/hex line into `[0, line.length)` tokens.
   *
   * @param line Tensix source or hex word line.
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

      if (c === 46 && i + 1 < line.length && isAsciiAlpha(line.charCodeAt(i + 1))) {
        const s = i;
        i++;
        while (i < line.length && isIdentChar(line.charCodeAt(i))) i++;
        pushToken(out, 'directive', s, i);
        continue;
      }

      if (isAsciiDigit(c) || ((c === 45 || c === 43) && i + 1 < line.length && isAsciiDigit(line.charCodeAt(i + 1)))) {
        const num = scanNumericLiteral(line, i);
        pushToken(out, num.kind, i, num.end);
        i = num.end;
        continue;
      }

      if (isAsciiAlpha(c) || c === 95) {
        const s = i;
        while (i < line.length && isIdentChar(line.charCodeAt(i))) i++;
        const word = line.slice(s, i);
        const upper = word.toUpperCase();
        if (
          (word === 'LReg' || word === 'Dst') &&
          i < line.length &&
          line.charCodeAt(i) === 91
        ) {
          const end = scanBracketSpan(line, i);
          pushToken(out, word === 'Dst' ? 'memory' : 'register', s, end);
          i = end;
          continue;
        }
        if (
          TTX_OPCODES.has(upper) ||
          upper.startsWith('SFP') ||
          upper.startsWith('TTI_SFP') ||
          upper.startsWith('TT_SFP')
        ) {
          pushToken(out, 'opcode', s, i);
        } else if (word === 'Dst') {
          pushToken(out, 'memory', s, i);
        } else if (
          word.startsWith('LReg') ||
          (word.length === 2 && word.charCodeAt(0) === 76 && isAsciiDigit(word.charCodeAt(1)))
        ) {
          pushToken(out, 'register', s, i);
        } else if (TTX_MODIFIERS.has(word)) {
          pushToken(out, 'modifier', s, i);
        } else {
          pushToken(out, 'plain', s, i);
        }
        continue;
      }

      if (c === 91) {
        const end = scanBracketSpan(line, i);
        pushToken(out, 'memory', i, end);
        i = end;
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
