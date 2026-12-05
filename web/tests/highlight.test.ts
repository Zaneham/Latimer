/**
 * @file Unit & property tests achieving 100% line, function, and branch coverage across
 * all 8 zero-framework syntax tokenizers, `LineTokenCache`, `CssHighlightRegistry`,
 * and `renderHighlightedSpans` fallback.
 * @module tests/highlight.test
 */

import assert from 'node:assert/strict';
import test from 'node:test';
import {
  CssHighlightRegistry,
  LineTokenCache,
  SyntaxHighlighter,
  detectCssHighlightEnv,
  diagTokenizer,
  gcnTokenizer,
  getTokenizer,
  guestToHighlightLanguage,
  hlasmTokenizer,
  hostToHighlightLanguage,
  linguaTokenizer,
  ptxTokenizer,
  renderHighlightedSpans,
  sassTokenizer,
  spvTokenizer,
  ttxTokenizer,
} from '../dist/highlight/index.js';
import type { HighlightLanguage, Token } from '../dist/highlight/index.js';
import { pushToken } from '../dist/highlight/types.js';
import { createMinimalDocument } from './dom-harness.ts';

const ALL_LANGUAGES: readonly HighlightLanguage[] = [
  'ptx',
  'sass',
  'gcn',
  'ttx',
  'lingua',
  'hlasm',
  'spv',
  'diag',
];

/** Assert that `tokens` form a contiguous, non-overlapping `[0, text.length)` partition. */
function assertLosslessPartition(text: string, tokens: readonly Token[]): void {
  let cursor = 0;
  let rebuilt = '';
  for (const tok of tokens) {
    assert.equal(tok.start, cursor);
    assert.ok(tok.end > tok.start);
    rebuilt += text.slice(tok.start, tok.end);
    cursor = tok.end;
  }
  assert.equal(cursor, text.length);
  assert.equal(rebuilt, text);
}

test('All 8 lexical grammars satisfy lossless partition invariant on rich ISA samples & fuzz inputs', () => {
  const samples: Readonly<Record<HighlightLanguage, string>> = {
    ptx: [
      '// PTX header comment',
      '/* per ptx-isa 9.7.1 */ /* block */',
      '.version 8.0',
      '.target sm_89',
      '.address_size 64',
      '.custom_mod',
      '.visible .entry vector_add(.param .u64 p0) {',
      '  .reg .pred %p<4>;',
      '  .reg .f32 %f<8>;',
      '  .reg .b64 %rd1;',
      '  mov.u32 %r1, %tid.x;',
      '  mov.u32 %r2, %clock64;',
      '  @%p0 @!p1 ld.param.u64 %rd1, [p0+0x10];',
      '  fma.rn.ftz.f32 %f1, 0f3F800000, 0d3FF0000000000000, -1.25e+2f;',
      '  $L__BB0_1: bra $L__BB0_1;',
      '  .pragma "nounroll\\n" \'x\';',
      '  add.s32 %r3, %r1, +42;',
      '  ret;',
      '}',
    ].join('\n'),

    sass: [
      '/* +0000 */ /* per mesa-nak sm89 */ // line comment',
      '; semicolon comment',
      '.headerflags',
      'L_ENTRY:',
      '@P0 @!UPT IMAD.MOV.U32 R0, RZ, URZ, c[0x0][0x160] ;',
      'LDG.E.SYS R2, desc[UR4][R2.64+0x10] ;',
      'ISETP.GE.AND P1, UP0, R0, UR2, PT ;',
      'BSSY B0, 0x40 ;',
      'S2R R3, SR_TID.X ;',
      'HMMA.16816.F32 R4, R8, R12, -16, {1} + |R2| ;',
      'EXIT ;',
    ].join('\n'),

    gcn: [
      '// AMDGCN sample',
      '; comment line',
      '/* per amd-rdna3 4.2 */ /* note */',
      '.text',
      '.amdgcn_target "gfx942"',
      '.LBB0_1:',
      'loop_lbl:',
      's_load_dwordx2 s[0:1], s[4:5], 0x0 glc',
      's_waitcnt lgkmcnt(0) vmcnt(0)',
      'v_mov_b32_dpp v0, v1 row_newbcast:1 bound_ctrl:0 -4',
      'v_mfma_f32_16x16x16f16 a[0:3], v[2:3], v[4:5], a0',
      'global_store_dword [v0], v2, off sc0',
      's_mov_b64 exec, vcc + unknown_ident',
      's_endpgm',
    ].join('\n'),

    ttx: [
      '// Tensix SFPU sample',
      '; comment',
      '/* per tt-wh sfpu */ /* blk */',
      '.section',
      'SFPLOAD LReg[0], Dst[0], instr_mod0=0, -4',
      'SFPMAD L0, L1, L2, L3, +0x3f80 (1) [0]',
      'TTI_SFPADD Dst, custom_ident',
      'SETRWC rwc_a=0',
      'SFPNOP',
    ].join('\n'),

    lingua: [
      '; kernel vector_add — 6 ops',
      '// comment',
      '/* per lingua-spec 1.0 */ /* blk */',
      'L0: ; entry',
      '   0  sreg      u32   v0, lid.x ; @1',
      '   1  const     i32   v1, -16 ; @2',
      '   2  cmp       u32   v2, v0, v1, lt ; @3',
      '   3  load      f32   v3, v0, v1, relaxed agent ; @4',
      '   4  cvt       f16   v4, v3, from f32 (rne) ; @5',
      '   5  brc       none  v2, L0 + custom_sym ; @6',
    ].join('\n'),

    hlasm: [
      '* Full-line HLASM comment card',
      '.* Macro comment card',
      '',
      'VECADD   CSECT ,                                                       XSEQ00010',
      '         USING *,R15          establish base register',
      '         STMG  R14,R12,8(R13) save caller regs',
      "         DC    X'00FF',C'HI\\'Z',F'-4',+12,@SYM+R1",
      '         LG    V0,F2',
      '         LA    RA,R1A(R1)',
      '         END   VECADD                                                  +',
    ].join('\n'),

    spv: [
      '; SPIR-V',
      '// header',
      '/* per khronos-spv 1.6 */ /* blk */',
      'OpCapability Shader',
      'OpEntryPoint GLCompute %1 "vector_add" %gl_GlobalInvocationID',
      '%2 = OpTypeFloat 32',
      '%3 = OpConstant %2 -1.5 + 0x10 (StorageBuffer)',
    ].join('\n'),

    diag: [
      '// CPU disassembly & Booth abend dump',
      '; note',
      '/* per intel-sdm 2.1 */ /* comment */',
      'ABEND KERNEL "vector_add" [W_NODECODE] W_BADEXEC [mem]',
      '.word 0x90909090',
      '000010: 48 89 e5 9abc 123g ABEND custom_sym +',
      'lbl_0: 7f454c46',
    ].join('\n'),
  };

  const cache = new LineTokenCache(4);
  for (const lang of ALL_LANGUAGES) {
    const tok = getTokenizer(lang);
    const text = samples[lang];
    const docTokens = cache.tokenizeDocument(tok, text);
    assertLosslessPartition(text, docTokens);
    // Second call exercises cache hit path
    const cachedTokens = cache.tokenizeDocument(tok, text);
    assert.deepEqual(cachedTokens, docTokens);
  }

  // Empty document edge case & pushToken empty guard
  const emptyCheck: Token[] = [];
  pushToken(emptyCheck, 'plain', 3, 3);
  assert.equal(emptyCheck.length, 0);
  assert.deepEqual(cache.tokenizeDocument(ptxTokenizer, ''), []);
  cache.clear();

  // Multi-line unclosed & closed /* ... */ block comments across lines + unclosed quote/bracket
  const multilineComment = [
    'mov.u32 %r0, 1; /* start of multi-line',
    'middle of block comment',
    'end of block */ add.u32 %r1, %r0, [unclosed',
    '.pragma "unterminated\\',
  ].join('\n');
  const mlTokens = cache.tokenizeDocument(ptxTokenizer, multilineComment);
  assertLosslessPartition(multilineComment, mlTokens);

  // Deterministic fuzz strings across all 8 tokenizers
  const fuzzInputs = [
    '',
    '   \t\r ',
    '/* unclosed single line',
    '"unclosed\\',
    '[nested[0]] + -0x1f 1.5e-3 1eX @ ! % $ : ; , ( ) { } = *',
    'R UR P UP B RA R1A va = v1 + v2',
    '         LA    RA,R1A(R1)',
    'R0 UR0 P0 UP0 B0 SR_X v0 s0 a0 v[0:1] s[0:1] L0 c[0x0][0x4] desc[UR0][R0]',
  ];
  for (const lang of ALL_LANGUAGES) {
    const t = getTokenizer(lang);
    for (const fz of fuzzInputs) {
      const ltoks = t.tokenizeLine(fz);
      assertLosslessPartition(fz, ltoks);
    }
  }

  // Multi-line exact close & unclosed block comments in LineTokenCache
  const mlUnclosed = '/* only start\nstill open';
  assertLosslessPartition(mlUnclosed, cache.tokenizeDocument(ptxTokenizer, mlUnclosed));
  const mlExactClose = '/* start\n*/';
  assertLosslessPartition(mlExactClose, cache.tokenizeDocument(ptxTokenizer, mlExactClose));
});

test('Language mappers, CssHighlightRegistry, and renderHighlightedSpans cover both renderers', () => {
  assert.equal(ptxTokenizer.language, 'ptx');
  assert.equal(sassTokenizer.language, 'sass');
  assert.equal(gcnTokenizer.language, 'gcn');
  assert.equal(ttxTokenizer.language, 'ttx');
  assert.equal(linguaTokenizer.language, 'lingua');
  assert.equal(hlasmTokenizer.language, 'hlasm');
  assert.equal(spvTokenizer.language, 'spv');
  assert.equal(diagTokenizer.language, 'diag');

  assert.equal(hostToHighlightLanguage('x86-64'), 'diag');
  assert.equal(hostToHighlightLanguage('aarch64'), 'diag');
  assert.equal(hostToHighlightLanguage('rv64'), 'diag');
  assert.equal(hostToHighlightLanguage('z'), 'hlasm');
  assert.equal(hostToHighlightLanguage('spv'), 'spv');
  assert.equal(hostToHighlightLanguage('amd'), 'gcn');
  assert.equal(hostToHighlightLanguage('nv'), 'sass');
  assert.equal(hostToHighlightLanguage('sfpu'), 'ttx');

  assert.equal(guestToHighlightLanguage('sass-asm'), 'sass');
  assert.equal(guestToHighlightLanguage('gcn-asm'), 'gcn');
  assert.equal(guestToHighlightLanguage('ttx-hex'), 'ttx');
  assert.equal(guestToHighlightLanguage('ptx'), 'ptx');
  assert.equal(guestToHighlightLanguage('auto', 'sass'), 'sass');
  assert.equal(guestToHighlightLanguage('auto', 'gcn'), 'gcn');
  assert.equal(guestToHighlightLanguage('auto', 'ttx'), 'ttx');
  assert.equal(guestToHighlightLanguage('auto', 'unknown'), 'ptx');

  // Feature-detection negative & positive cases
  assert.equal(detectCssHighlightEnv(null), null);
  assert.equal(detectCssHighlightEnv({}), null);

  const regMap = new Map<string, object>();
  class FakeStaticRange {
    public readonly init: object;
    public constructor(init: object) {
      this.init = init;
    }
  }
  class FakeHighlight {
    public readonly ranges: readonly object[];
    public constructor(...ranges: object[]) {
      this.ranges = ranges;
    }
  }
  const fakeGlobal = {
    CSS: {
      highlights: {
        set: (k: string, v: object) => {
          regMap.set(k, v);
        },
        delete: (k: string) => regMap.delete(k),
      },
    },
    Highlight: FakeHighlight,
    StaticRange: FakeStaticRange,
  };

  const detected = detectCssHighlightEnv(fakeGlobal);
  assert.notEqual(detected, null);

  const doc = createMinimalDocument();
  const codeA = doc.createElement('code');
  const codeB = doc.createElement('code');

  // 1. Primary CSS Custom Highlight API renderer: zero child <span> elements!
  const cssHighlighter = new SyntaxHighlighter(detected);
  assert.equal(cssHighlighter.usesCssHighlights(), true);
  cssHighlighter.render('pane-a', doc, codeA, 'ptx', 'mov.u32 %r1, 0x10;');
  cssHighlighter.render('pane-b', doc, codeB, 'lingua', 'iadd i32 v0, v1, v2');
  assert.equal(codeA.querySelectorAll('span').length, 0);
  assert.equal(codeB.querySelectorAll('span').length, 0);
  assert.ok(regMap.has('lt-opcode'));
  assert.ok(regMap.has('lt-register'));
  cssHighlighter.clearPane('pane-a');
  cssHighlighter.clearPane('nonexistent');
  assert.ok(regMap.has('lt-opcode')); // pane-b still owns opcode ranges!

  if (detected !== null) {
    const directReg = new CssHighlightRegistry(detected);
    directReg.applyToElement('p1', doc, codeA, 'ret;', ptxTokenizer.tokenizeLine('ret;'));
    directReg.clearAll();
  }

  // 2. Automatic semantic <span> fallback renderer
  const spanHighlighter = new SyntaxHighlighter(null);
  assert.equal(spanHighlighter.usesCssHighlights(), false);
  spanHighlighter.render('pane-span', doc, codeA, 'ptx', 'mov.u32 %r1, 42;');
  assert.ok(codeA.querySelectorAll('span').length >= 3);
  assert.equal(codeA.textContent, 'mov.u32 %r1, 42;');
  spanHighlighter.clearPane('pane-span');

  const frag = renderHighlightedSpans(doc, 'ret;', ptxTokenizer.tokenizeLine('ret;'));
  assert.equal(frag.textContent, 'ret;');

  // Default constructor exercises globalThis detection
  const defaultHl = new SyntaxHighlighter();
  assert.equal(typeof defaultHl.usesCssHighlights(), 'boolean');
});
