/**
 * @file Deterministic $O(n)$ lexical tokenizer for SPIR-V disassembly (`src/be/spv/lt_spv.c`).
 * @module highlight/spv
 */

import {
  isAsciiAlpha,
  isAsciiDigit,
  isHorizWs,
  isIdentChar,
  pushToken,
  scanNumericLiteral,
  scanQuotedString,
  scanSlashStarComment,
} from './types.js';
import type { LineTokenizer, Token } from './types.js';

/** SPIR-V storage classes, execution models/modes, and capability names. */
const SPV_STORAGE_AND_MODES: ReadonlySet<string> = new Set([
  'Uniform',
  'Workgroup',
  'StorageBuffer',
  'Function',
  'Private',
  'Input',
  'Output',
  'PushConstant',
  'CrossWorkgroup',
  'Generic',
  'PhysicalStorageBuffer',
  'GLCompute',
  'Kernel',
  'LocalSize',
  'Shader',
  'Addresses',
  'Int8',
  'Int16',
  'Int64',
  'Float16',
  'Float64',
  'Groups',
  'GroupNonUniform',
  'GroupNonUniformVote',
  'GroupNonUniformBallot',
  'GroupNonUniformShuffle',
  'GroupNonUniformArithmetic',
]);

/** Linear-time SPIR-V disassembly line tokenizer. */
export const spvTokenizer: LineTokenizer = {
  language: 'spv',

  /**
   * Tokenize a single SPIR-V disassembly line into `[0, line.length)` tokens.
   *
   * @param line SPIR-V listing line.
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

      // SPIR-V SSA result/operand ID: %12, %gl_GlobalInvocationID
      if (c === 37) {
        const s = i;
        i++;
        while (i < line.length && isIdentChar(line.charCodeAt(i))) i++;
        pushToken(out, 'register', s, i);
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
        const word = line.slice(s, i);
        if (word.startsWith('OpType')) {
          pushToken(out, 'type', s, i);
        } else if (word.startsWith('Op')) {
          pushToken(out, 'opcode', s, i);
        } else if (SPV_STORAGE_AND_MODES.has(word)) {
          pushToken(out, 'modifier', s, i);
        } else {
          pushToken(out, 'keyword', s, i);
        }
        continue;
      }

      if (c === 61) {
        pushToken(out, 'operator', i, i + 1);
        i++;
        continue;
      }

      pushToken(out, 'punctuation', i, i + 1);
      i++;
    }

    return out;
  },
};
