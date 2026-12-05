/**
 * @file Deterministic $O(n)$ lexical tokenizer for AMD AMDGCN (GCN/CDNA/RDNA) assembly.
 * @module highlight/gcn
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

/** AMDGCN special architectural registers (`exec`, `vcc`, `scc`, `m0`, etc.). */
const GCN_ARCH_REGS: ReadonlySet<string> = new Set([
  'exec',
  'exec_lo',
  'exec_hi',
  'vcc',
  'vcc_lo',
  'vcc_hi',
  'scc',
  'm0',
  'null',
  'off',
  'shared_base',
  'private_base',
  'src_shared_base',
  'src_private_base',
]);

/** AMDGCN DPP, cache-policy, waitcnt, and ALU instruction modifiers. */
const GCN_MODIFIERS: ReadonlySet<string> = new Set([
  'dpp8',
  'dpp16',
  'quad_perm',
  'row_newbcast',
  'row_bcast',
  'row_shl',
  'row_shr',
  'row_ror',
  'row_mirror',
  'row_half_mirror',
  'wave_shl',
  'wave_shr',
  'wave_rol',
  'wave_ror',
  'bound_ctrl',
  'fi',
  'glc',
  'slc',
  'dlc',
  'sc0',
  'sc1',
  'nt',
  'offset',
  'offset0',
  'offset1',
  'gds',
  'clamp',
  'omod',
  'op_sel',
  'op_sel_hi',
  'neg_lo',
  'neg_hi',
  'vmcnt',
  'lgkmcnt',
  'expcnt',
  'vscnt',
  'bits',
]);

/** Standard AMDGCN instruction family prefixes (`s_`, `v_`, `ds_`, `global_`, etc.). */
const GCN_OPCODE_PREFIXES: readonly string[] = [
  's_',
  'v_',
  'ds_',
  'buffer_',
  'global_',
  'flat_',
  'scratch_',
  'tbuffer_',
  'image_',
];

/**
 * Check whether `word` begins with a standard AMDGCN instruction prefix (`s_`, `v_`, `ds_`, etc.).
 *
 * @param word Lowercase token string.
 * @returns `true` if `word` is an AMDGCN mnemonic.
 */
function isGcnOpcode(word: string): boolean {
  for (const pfx of GCN_OPCODE_PREFIXES) {
    if (word.startsWith(pfx)) return true;
  }
  return false;
}

/**
 * Check whether `word` is a scalar (`s0`..`s105`) or vector (`v0`..`v255`, `a0`..`a255`) GPR.
 *
 * @param word Token string.
 * @returns `'uregister'` for SGPR, `'register'` for VGPR/AGPR, or `null`.
 */
function classifyGcnGpr(word: string): TokenKind | null {
  if (word.length < 2) return null;
  const lead = word.charCodeAt(0);
  if (lead !== 118 && lead !== 115 && lead !== 97) return null;
  for (let i = 1; i < word.length; i++) {
    if (!isAsciiDigit(word.charCodeAt(i))) return null;
  }
  return lead === 115 ? 'uregister' : 'register';
}

/** Linear-time AMDGCN line tokenizer. */
export const gcnTokenizer: LineTokenizer = {
  language: 'gcn',

  /**
   * Tokenize a single AMDGCN assembly line into lossless `[0, line.length)` tokens.
   *
   * @param line AMDGCN source line.
   * @returns Lossless `Token[]` array.
   */
  tokenizeLine(line: string): readonly Token[] {
    const out: Token[] = [];
    let i = 0;
    let seenOpcode = false;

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

      // Directives: .text, .globl, .amdgcn_target, .amdhsa_*, .long
      if (c === 46 && i + 1 < line.length && isAsciiAlpha(line.charCodeAt(i + 1))) {
        const s = i;
        i++;
        while (i < line.length && (isIdentChar(line.charCodeAt(i)) || line.charCodeAt(i) === 46)) {
          i++;
        }
        if (i < line.length && line.charCodeAt(i) === 58) {
          i++;
          pushToken(out, 'label', s, i);
        } else {
          pushToken(out, 'directive', s, i);
        }
        continue;
      }

      // Register range: v[0:3], s[0:1], a[0:7]
      if (
        (c === 118 || c === 115 || c === 97) &&
        i + 1 < line.length &&
        line.charCodeAt(i + 1) === 91
      ) {
        const end = scanBracketSpan(line, i + 1);
        pushToken(out, c === 115 ? 'uregister' : 'register', i, end);
        i = end;
        continue;
      }

      if (c === 91) {
        const end = scanBracketSpan(line, i);
        pushToken(out, 'memory', i, end);
        i = end;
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
        while (i < line.length && isIdentChar(line.charCodeAt(i))) i++;
        if (i < line.length && line.charCodeAt(i) === 58) {
          const word = line.slice(s, i);
          if (GCN_MODIFIERS.has(word)) {
            pushToken(out, 'modifier', s, i);
            pushToken(out, 'punctuation', i, i + 1);
            i++;
          } else {
            i++;
            pushToken(out, 'label', s, i);
          }
          continue;
        }
        const word = line.slice(s, i);
        if (!seenOpcode && isGcnOpcode(word)) {
          seenOpcode = true;
          pushToken(out, 'opcode', s, i);
          continue;
        }
        const gpr = classifyGcnGpr(word);
        if (gpr !== null) {
          pushToken(out, gpr, s, i);
        } else if (GCN_ARCH_REGS.has(word)) {
          pushToken(out, 'sysreg', s, i);
        } else if (GCN_MODIFIERS.has(word)) {
          pushToken(out, 'modifier', s, i);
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
