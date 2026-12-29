/*
 * lt_rv.c — Lingua to RV64.
 *
 * Every value gets a slab slot, every operation loads its operands into
 * t0 and t1 and writes the answer back. The instruction encoder came out
 * of Booth's rv64_emit.c; the walk over the IR is this tree's own.
 *
 * RV64IMAFD is the whole assumption. No Zbb, so bit counting is SWAR. No
 * Zfh, so half precision is widened and narrowed by hand. No Zfa, so the
 * four integral roundings go out to an integer and back. Atomics are the
 * A extension's own, which means a misaligned atomic address faults here
 * where it would not on x86.
 *
 * Most of this is Booth's RV64 encoder wearing a new hat, plus bits I've
 * dabbled with elsewhere, extended slightly to walk Lingua. It runs on
 * cfarm and that's about as far as I've pushed it, so the extensions it
 * goes without are waiting on a rainy weekend.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_rv.h"
#include "lt_cfg.h"
#include "lt_lane.h"
#include "lt_soft.h"
#include "lt_obs.h"
#include "lt_dbg.h"
#include "lt_why.h"
#include <math.h>
#include <string.h>
#include <stddef.h>
#include <assert.h>

/* ---- Registers ---- */

#define X_Z    0
#define X_RA   1
#define X_SP   2
#define X_FP   8
#define X_LB   9
#define X_LN  18
#define X_0    5
#define X_1    6
#define X_2    7
#define X_3   28
#define X_4   29
#define X_5   30
#define X_A   31
#define X_A0  10

#define F_0    0
#define F_1    1
#define F_2    2
#define F_3    3
#define F_A    10

/* ---- Opcodes ---- */

#define OP_R   0x33u
#define OP_RW  0x3Bu
#define OP_I   0x13u
#define OP_IW  0x1Bu
#define OP_LD  0x03u
#define OP_ST  0x23u
#define OP_BR  0x63u
#define OP_JAL 0x6Fu
#define OP_JLR 0x67u
#define OP_AMO 0x2Fu
#define OP_FL  0x07u
#define OP_FS  0x27u
#define OP_FP  0x53u
#define OP_FMA 0x43u

#define BEQ  0u
#define BNE  1u
#define BLT  4u
#define BGE  5u
#define BLTU 6u
#define BGEU 7u

#define R_SLOT  8u
#define R_PAD   64u
#define S_TAIL  (-2)
#define S_STOP  (-3)

/* ---- Words ---- */

static void nope(lt_rmod_t *m, uint16_t c, lt_res_t r, const char *w,
                 uint32_t at)
{
    lt_wput(c, r, w, at, 0u, 0u);
    m->nerr++;
}

static void ew(lt_rmod_t *m, uint32_t w)
{
    if (m->clen < LT_MAX_RCODE) m->code[m->clen++] = w;
    else {
        lt_wput(LT_W_CODEFULL, LT_EFULL, NULL, 0u, m->clen, LT_MAX_RCODE);
        m->nerr++;
    }
}

static uint32_t u5(int r)
{
    return (uint32_t)r & 31u;
}

static void er(lt_rmod_t *m, uint32_t op, uint32_t f7, int rs2, int rs1,
               uint32_t f3, int rd)
{
    ew(m, op | (u5(rd) << 7) | ((f3 & 7u) << 12) | (u5(rs1) << 15)
          | (u5(rs2) << 20) | ((f7 & 0x7Fu) << 25));
}

static void ei(lt_rmod_t *m, uint32_t op, int32_t im, int rs1, uint32_t f3,
               int rd)
{
    ew(m, op | (u5(rd) << 7) | ((f3 & 7u) << 12) | (u5(rs1) << 15)
          | (((uint32_t)im & 0xFFFu) << 20));
}

static void es(lt_rmod_t *m, uint32_t op, int32_t im, int rs2, int rs1,
               uint32_t f3)
{
    uint32_t v = (uint32_t)im;

    ew(m, op | ((v & 0x1Fu) << 7) | ((f3 & 7u) << 12) | (u5(rs1) << 15)
          | (u5(rs2) << 20) | (((v >> 5) & 0x7Fu) << 25));
}

static uint32_t mkb(uint32_t f3, int rs1, int rs2, int32_t im)
{
    uint32_t v = (uint32_t)im;

    return OP_BR | (((v >> 11) & 1u) << 7) | (((v >> 1) & 0xFu) << 8)
         | ((f3 & 7u) << 12) | (u5(rs1) << 15) | (u5(rs2) << 20)
         | (((v >> 5) & 0x3Fu) << 25) | (((v >> 12) & 1u) << 31);
}

static uint32_t mkj(int rd, int32_t im)
{
    uint32_t v = (uint32_t)im;

    return OP_JAL | (u5(rd) << 7) | (((v >> 12) & 0xFFu) << 12)
         | (((v >> 11) & 1u) << 20) | (((v >> 1) & 0x3FFu) << 21)
         | (((v >> 20) & 1u) << 31);
}

/* ---- Constants ---- */

static void addi(lt_rmod_t *m, int d, int a, int32_t v)
{
    ei(m, OP_I, v, a, 0u, d);
}

static void slli(lt_rmod_t *m, int d, int a, uint32_t sh)
{
    ei(m, OP_I, (int32_t)(sh & 63u), a, 1u, d);
}

static void srli(lt_rmod_t *m, int d, int a, uint32_t sh)
{
    ei(m, OP_I, (int32_t)(sh & 63u), a, 5u, d);
}

static void srai(lt_rmod_t *m, int d, int a, uint32_t sh)
{
    ei(m, OP_I, (int32_t)((sh & 63u) | 0x400u), a, 5u, d);
}

static void li32(lt_rmod_t *m, int d, int32_t v)
{
    uint32_t u = (uint32_t)v;
    uint32_t hi;
    int32_t  lo;

    if (v >= -2048 && v < 2048) { addi(m, d, X_Z, v); return; }
    hi = (u + 0x800u) >> 12;
    lo = (int32_t)(u << 20) >> 20;
    ew(m, 0x37u | (u5(d) << 7) | ((hi & 0xFFFFFu) << 12));
    if (lo != 0) ei(m, OP_IW, lo, d, 0u, d);
}

static void li(lt_rmod_t *m, int d, int64_t v)
{
    uint32_t lo = (uint32_t)(uint64_t)v;

    if (v >= -2147483648LL && v <= 2147483647LL) {
        li32(m, d, (int32_t)v);
        return;
    }
    li32(m, d, (int32_t)(uint32_t)((uint64_t)v >> 32));
    slli(m, d, d, 11u); addi(m, d, d, (int32_t)((lo >> 21) & 0x7FFu));
    slli(m, d, d, 11u); addi(m, d, d, (int32_t)((lo >> 10) & 0x7FFu));
    slli(m, d, d, 10u); addi(m, d, d, (int32_t)(lo & 0x3FFu));
}

/* ---- Memory ---- */

static int fit12(int32_t o)
{
    return o >= -2048 && o < 2048;
}

static void ldm(lt_rmod_t *m, int r, int base, int32_t off)
{
    if (fit12(off)) { ei(m, OP_LD, off, base, 3u, r); return; }
    li(m, X_A, off);
    er(m, OP_R, 0u, X_A, base, 0u, X_A);
    ei(m, OP_LD, 0, X_A, 3u, r);
}

static void stm(lt_rmod_t *m, int r, int base, int32_t off)
{
    assert(m != NULL);
    assert(r != X_A || fit12(off));

    if (fit12(off)) { es(m, OP_ST, off, r, base, 3u); return; }
    li(m, X_A, off);
    er(m, OP_R, 0u, X_A, base, 0u, X_A);
    es(m, OP_ST, 0, r, X_A, 3u);
}

static int32_t rslt(const lt_rmod_t *m, uint32_t k)
{
    assert(m != NULL);
    assert(m->wlan != 0u && m->wlan <= 64u);

    return (int32_t)(m->pitc * k);
}

static void ldw(lt_rmod_t *m, int r, int base, int32_t off)
{
    if (fit12(off)) { ei(m, OP_LD, off, base, 6u, r); return; }
    li(m, X_A, off);
    er(m, OP_R, 0u, X_A, base, 0u, X_A);
    ei(m, OP_LD, 0, X_A, 6u, r);
}

static void stw(lt_rmod_t *m, int r, int base, int32_t off)
{
    assert(m != NULL);
    assert(r != X_A || fit12(off));

    if (fit12(off)) { es(m, OP_ST, off, r, base, 2u); return; }
    li(m, X_A, off);
    er(m, OP_R, 0u, X_A, base, 0u, X_A);
    es(m, OP_ST, 0, r, X_A, 2u);
}

/* ---- Branches ---- */

static void putb(lt_rmod_t *m, uint32_t at, uint32_t dst)
{
    int32_t rel;

    if (at >= m->clen) { nope(m, LT_W_BADBR, LT_EHOLE, "putb", 0u); return; }
    rel = ((int32_t)dst - (int32_t)at) * 4;
    if ((m->code[at] & 0x7Fu) == OP_JAL) {
        if (rel < -1048576 || rel > 1048574) {
            nope(m, LT_W_BADBR, LT_EHOLE, "jal", 0u);
            return;
        }
        m->code[at] |= mkj(X_Z, rel);
        return;
    }
    if (rel < -4096 || rel > 4094) {
        nope(m, LT_W_BADBR, LT_EHOLE, "branch", 0u);
        return;
    }
    m->code[at] |= mkb(0u, 0, 0, rel);
}

static uint32_t inv(uint32_t cc)
{
    return cc ^ 1u;
}

static uint32_t jrel(lt_rmod_t *m, uint32_t cc, int a, int b)
{
    if (cc <= BGEU) ew(m, mkb(inv(cc), a, b, 8));
    ew(m, mkj(X_Z, 0));
    return m->clen - 1u;
}

static void jfix(lt_rmod_t *m, uint32_t cc, int a, int b, int32_t lbl)
{
    uint32_t at;

    if (m->nfix >= LT_MAX_RFIX) {
        lt_wput(LT_W_FIXFULL, LT_EFULL, NULL, 0u, m->nfix, LT_MAX_RFIX);
        m->nerr++;
        (void)jrel(m, cc, a, b);
        return;
    }
    at = jrel(m, cc, a, b);
    m->fix[m->nfix].at  = at;
    m->fix[m->nfix].lbl = (uint32_t)lbl;
    m->nfix++;
}

static void jmp(lt_rmod_t *m, int32_t lbl)
{
    jfix(m, 8u, X_Z, X_Z, lbl);
}

/* ---- EXEC ---- */

static uint32_t guard(lt_rmod_t *m)
{
    if (m->nexec == 0u) return 0u;
    ldm(m, X_A, X_LB, m->execo);
    return jrel(m, BEQ, X_A, X_Z);
}

static void unguar(lt_rmod_t *m, uint32_t j)
{
    if (j == 0u || j >= m->clen) return;
    putb(m, j, m->clen);
}

/* ---- Slots ---- */

static void ldv(lt_rmod_t *m, int r, int32_t v)
{
    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(m, LT_W_NOSLOT, LT_EHOLE, "ldv", 0u);
        return;
    }
    ldm(m, r, X_LB, m->slot[v]);
}

static void stv(lt_rmod_t *m, int r, int32_t v)
{
    uint32_t j;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(m, LT_W_NOSLOT, LT_EHOLE, "stv", 0u);
        return;
    }
    j = guard(m);
    stm(m, r, X_LB, m->slot[v]);
    unguar(m, j);
}

/* ---- Widths ---- */

static void xtend(lt_rmod_t *m, int r, uint32_t w, int sg)
{
    if (w == 0u || w >= 64u) return;
    if (w == 1u)  { ei(m, OP_I, 1, r, 7u, r); return; }
    if (w == 32u && sg) { ei(m, OP_IW, 0, r, 0u, r); return; }
    if (w == 8u && !sg) { ei(m, OP_I, 255, r, 7u, r); return; }
    slli(m, r, r, 64u - w);
    if (sg) srai(m, r, r, 64u - w);
    else    srli(m, r, r, 64u - w);
}

static void narrow(lt_rmod_t *m, int r, uint32_t ty)
{
    xtend(m, r, lt_itbits(ty), lt_itcls(ty) == LT_TC_SINT);
}

/* ---- Comparison ---- */

static void cset(lt_rmod_t *m, int d, int a, int b, int64_t md, int sg)
{
    uint32_t lt = sg ? 2u : 3u;

    switch (md) {
    case LT_CM_EQ:
        er(m, OP_R, 0u, b, a, 4u, d); ei(m, OP_I, 1, d, 3u, d); break;
    case LT_CM_NE:
        er(m, OP_R, 0u, b, a, 4u, d); er(m, OP_R, 0u, d, X_Z, 3u, d); break;
    case LT_CM_LT: er(m, OP_R, 0u, b, a, lt, d); break;
    case LT_CM_GT: er(m, OP_R, 0u, a, b, lt, d); break;
    case LT_CM_LE:
        er(m, OP_R, 0u, a, b, lt, d); ei(m, OP_I, 1, d, 4u, d); break;
    default:
        er(m, OP_R, 0u, b, a, lt, d); ei(m, OP_I, 1, d, 4u, d); break;
    }
}

/* ---- Float words ---- */

#define F_S1  6
#define F_S2  7

#define FP_ADD  0x00u
#define FP_SUB  0x01u
#define FP_MUL  0x02u
#define FP_DIV  0x03u
#define FP_SGNJ 0x04u
#define FP_SQRT 0x0Bu
#define FP_CVTF 0x08u
#define FP_CMP  0x14u
#define FP_F2I  0x18u
#define FP_I2F  0x1Au
#define FP_MVX  0x1Cu
#define FP_MVF  0x1Eu

#define RM_NE  0u
#define RM_TZ  1u
#define RM_DN  2u
#define RM_UP  3u

static void efp(lt_rmod_t *m, uint32_t f5, int fmt, int rs2, int rs1,
                uint32_t rm, int rd)
{
    er(m, OP_FP, (f5 << 2) | ((uint32_t)fmt & 3u), rs2, rs1, rm, rd);
}

static uint32_t rmof(int64_t k)
{
    switch (k) {
    case LT_RM_RTN: return RM_DN;
    case LT_RM_RTP: return RM_UP;
    case LT_RM_RTZ: return RM_TZ;
    default:        return RM_NE;
    }
}

static uint32_t brs(lt_rmod_t *m, uint32_t cc, int a, int b)
{
    ew(m, mkb(cc, a, b, 0));
    return m->clen - 1u;
}

static void fmvxf(lt_rmod_t *m, int r, int fr, int w64)
{
    efp(m, FP_MVX, w64, 0, fr, 0u, r);
}

static void fmvfx(lt_rmod_t *m, int fr, int r, int w64)
{
    efp(m, FP_MVF, w64, 0, r, 0u, fr);
}

static void qnan(lt_rmod_t *m, int fr, int w64)
{
    uint32_t j;

    efp(m, FP_CMP, w64, fr, fr, 2u, X_0);
    j = brs(m, BNE, X_0, X_Z);
    li(m, X_1, w64 ? (int64_t)0x7FF8000000000000LL : (int64_t)0x7FC00000L);
    fmvfx(m, fr, X_1, w64);
    putb(m, j, m->clen);
}

static void ldf(lt_rmod_t *m, int fr, int32_t v, int w64)
{
    int32_t off;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(m, LT_W_NOSLOT, LT_EHOLE, "ldf", 0u);
        return;
    }
    off = m->slot[v];
    if (fit12(off)) { ei(m, OP_FL, off, X_LB, w64 ? 3u : 2u, fr); return; }
    li(m, X_A, off);
    er(m, OP_R, 0u, X_A, X_LB, 0u, X_A);
    ei(m, OP_FL, 0, X_A, w64 ? 3u : 2u, fr);
}

static void stf(lt_rmod_t *m, int fr, int32_t v, int w64)
{
    int32_t  off;
    uint32_t j;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(m, LT_W_NOSLOT, LT_EHOLE, "stf", 0u);
        return;
    }
    off = m->slot[v];
    j   = guard(m);
    if (fit12(off)) {
        es(m, OP_FS, off, fr, X_LB, w64 ? 3u : 2u);
    } else {
        li(m, X_A, off);
        er(m, OP_R, 0u, X_A, X_LB, 0u, X_A);
        es(m, OP_FS, 0, fr, X_A, w64 ? 3u : 2u);
    }
    unguar(m, j);
}

static int half(uint32_t ty)
{
    if (lt_itcls(ty) != LT_TC_FLOAT || lt_itbits(ty) != 16u) return 0;
    return (ty == (uint32_t)LT_IT_BF16) ? 2 : 1;
}

/* ---- Half precision by hand ---- */

static void h2sub(lt_rmod_t *m)
{
    efp(m, FP_I2F, 0, 1, X_2, RM_NE, F_S1);
    li(m, X_A, 0x33800000);
    fmvfx(m, F_S2, X_A, 0);
    efp(m, FP_MUL, 0, F_S2, F_S1, RM_NE, F_S1);
    fmvxf(m, X_3, F_S1, 0);
}

static void h2f(lt_rmod_t *m, int fr, int k)
{
    uint32_t sub, fin;

    if (k == 2) {
        slli(m, X_0, X_0, 16u);
        fmvfx(m, fr, X_0, 0);
        return;
    }
    srli(m, X_1, X_0, 15u); slli(m, X_1, X_1, 31u);
    slli(m, X_2, X_0, 49u); srli(m, X_2, X_2, 49u);
    slli(m, X_3, X_2, 13u);
    li(m, X_4, 0x0F800000);
    er(m, OP_R, 0u, X_4, X_3, 7u, X_5);
    li(m, X_4, 0x38000000);
    er(m, OP_R, 0u, X_4, X_3, 0u, X_3);
    sub = brs(m, BEQ, X_5, X_Z);
    li(m, X_A, 0x0F800000);
    fin = brs(m, BNE, X_5, X_A);
    er(m, OP_R, 0u, X_4, X_3, 0u, X_3);
    putb(m, fin, m->clen);
    fin = jrel(m, 8u, X_Z, X_Z);
    putb(m, sub, m->clen);
    h2sub(m);
    putb(m, fin, m->clen);
    er(m, OP_R, 0u, X_1, X_3, 6u, X_3);
    fmvfx(m, fr, X_3, 0);
}

static void f2big(lt_rmod_t *m)
{
    uint32_t j;

    li(m, X_4, 0x7C00);
    li(m, X_2, 0x7F800000);
    j = brs(m, BGE, X_2, X_0);
    li(m, X_4, 0x7E00);
    putb(m, j, m->clen);
}

static void f2sub(lt_rmod_t *m)
{
    li(m, X_2, 0x3F000000);
    fmvfx(m, F_S1, X_0, 0);
    fmvfx(m, F_S2, X_2, 0);
    efp(m, FP_ADD, 0, F_S2, F_S1, RM_NE, F_S1);
    fmvxf(m, X_4, F_S1, 0);
    er(m, OP_R, 0x20u, X_2, X_4, 0u, X_4);
}

static void f2nrm(lt_rmod_t *m)
{
    srli(m, X_3, X_0, 13u);
    ei(m, OP_I, 1, X_3, 7u, X_3);
    li(m, X_2, 0xFFF);
    er(m, OP_R, 0u, X_2, X_0, 0u, X_0);
    li(m, X_2, -939524096);
    er(m, OP_R, 0u, X_2, X_0, 0u, X_0);
    er(m, OP_R, 0u, X_3, X_0, 0u, X_0);
    srli(m, X_4, X_0, 13u);
}

static void f2h(lt_rmod_t *m, int fr, int k)
{
    uint32_t sml, nrm, d1, d2;

    if (k == 2) qnan(m, fr, 0);
    fmvxf(m, X_0, fr, 0);
    slli(m, X_0, X_0, 32u); srli(m, X_0, X_0, 32u);
    if (k == 2) {
        srli(m, X_1, X_0, 16u); ei(m, OP_I, 1, X_1, 7u, X_1);
        li(m, X_2, 0x7FFF);
        er(m, OP_R, 0u, X_2, X_0, 0u, X_0);
        er(m, OP_R, 0u, X_1, X_0, 0u, X_0);
        srli(m, X_0, X_0, 16u);
        return;
    }
    srli(m, X_1, X_0, 31u); slli(m, X_1, X_1, 15u);
    li(m, X_2, 0x7FFFFFFF);
    er(m, OP_R, 0u, X_2, X_0, 7u, X_0);
    li(m, X_2, 0x47800000);
    sml = brs(m, BLT, X_0, X_2);
    f2big(m);
    d1  = jrel(m, 8u, X_Z, X_Z);
    putb(m, sml, m->clen);
    li(m, X_2, 0x38800000);
    nrm = brs(m, BGE, X_0, X_2);
    f2sub(m);
    d2  = jrel(m, 8u, X_Z, X_Z);
    putb(m, nrm, m->clen);
    f2nrm(m);
    putb(m, d1, m->clen);
    putb(m, d2, m->clen);
    er(m, OP_R, 0u, X_1, X_4, 6u, X_0);
}

static void sfld(lt_rmod_t *m, int fr, int32_t v, int w64, int k)
{
    if (k == 0) { ldf(m, fr, v, w64); return; }
    ldv(m, X_0, v);
    h2f(m, fr, k);
}

static void sfst(lt_rmod_t *m, int fr, int32_t v, int w64, int k)
{
    if (k == 0) { stf(m, fr, v, w64); return; }
    f2h(m, fr, k);
    stv(m, X_0, v);
}

/* ---- Float operations ---- */

static void hfmax(lt_rmod_t *m, int w64, int mn)
{
    uint32_t j0, j1;

    efp(m, FP_SGNJ, w64, F_1, F_1, 0u, F_2);
    if (mn) efp(m, FP_CMP, w64, F_1, F_0, 1u, X_0);
    else    efp(m, FP_CMP, w64, F_0, F_1, 1u, X_0);
    j0 = brs(m, BEQ, X_0, X_Z);
    efp(m, FP_SGNJ, w64, F_0, F_0, 0u, F_2);
    putb(m, j0, m->clen);

    efp(m, FP_CMP, w64, F_0, F_0, 2u, X_0);
    efp(m, FP_CMP, w64, F_1, F_1, 2u, X_1);
    er(m, OP_R, 0u, X_1, X_0, 7u, X_0);
    j1 = brs(m, BNE, X_0, X_Z);
    li(m, X_1, w64 ? (int64_t)0x7FF8000000000000LL : (int64_t)0x7FC00000L);
    fmvfx(m, F_2, X_1, w64);
    putb(m, j1, m->clen);
    efp(m, FP_SGNJ, w64, F_2, F_2, 0u, F_0);
}

static void fbin2(lt_rmod_t *m, const lt_bin_t *n, int w64, int k)
{
    uint32_t rm = rmof(n->imm);

    sfld(m, F_1, n->a[2], w64, k);
    switch (n->op) {
    case LT_IR_FADD: efp(m, FP_ADD, w64, F_1, F_0, rm, F_0); return;
    case LT_IR_FSUB: efp(m, FP_SUB, w64, F_1, F_0, rm, F_0); return;
    case LT_IR_FMUL: efp(m, FP_MUL, w64, F_1, F_0, rm, F_0); return;
    case LT_IR_FDIV: efp(m, FP_DIV, w64, F_1, F_0, rm, F_0); return;
    case LT_IR_FMIN: hfmax(m, w64, 1); return;
    case LT_IR_FMAX: hfmax(m, w64, 0); return;
    default:
        nope(m, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
}

static void ftz(lt_rmod_t *m, const lt_bin_t *n, int w64)
{
    uint32_t j;

    assert(m != NULL && n != NULL);

    ldf(m, F_0, n->a[1], w64);
    fmvxf(m, X_0, F_0, w64);
    if (!w64) { slli(m, X_0, X_0, 32u); srli(m, X_0, X_0, 32u); }
    li(m, X_1, w64 ? 0x7FFFFFFFFFFFFFFFll : 0x7FFFFFFFll);
    er(m, OP_R, 0u, X_1, X_0, 7u, X_2);
    li(m, X_3, w64 ? 0x0010000000000000ll : 0x00800000ll);
    j = brs(m, BGE, X_2, X_3);
    li(m, X_1, w64 ? (int64_t)0x8000000000000000ull : 0x80000000ll);
    er(m, OP_R, 0u, X_1, X_0, 7u, X_0);
    putb(m, j, m->clen);
    fmvfx(m, F_0, X_0, w64);
    stf(m, F_0, n->a[0], w64);
}

static void shbit(lt_rmod_t *m, const lt_bin_t *n, int k)
{
    uint32_t j;

    ldv(m, X_0, n->a[1]);
    if (n->op == (uint8_t)LT_IR_FNEG) {
        li(m, X_1, 0x8000);
        er(m, OP_R, 0u, X_1, X_0, 4u, X_0);
    } else if (n->op == (uint8_t)LT_IR_FABS) {
        li(m, X_1, 0x7FFF);
        er(m, OP_R, 0u, X_1, X_0, 7u, X_0);
    } else {
        li(m, X_1, 0x8000);
        er(m, OP_R, 0u, X_1, X_0, 7u, X_1);
        li(m, X_2, 0x7FFF);
        er(m, OP_R, 0u, X_2, X_0, 7u, X_2);
        li(m, X_3, (k == 2) ? 0x80 : 0x400);
        j = brs(m, BGE, X_2, X_3);
        addi(m, X_0, X_1, 0);
        putb(m, j, m->clen);
    }
    stv(m, X_0, n->a[0]);
}

static void frnd(lt_rmod_t *m, const lt_bin_t *n, int w64)
{
    uint32_t rm = RM_NE;
    uint32_t j;

    switch (n->op) {
    case LT_IR_FFLOOR: rm = RM_DN; break;
    case LT_IR_FCEIL:  rm = RM_UP; break;
    case LT_IR_FTRUNC: rm = RM_TZ; break;
    default: break;
    }
    efp(m, FP_SGNJ, w64, F_0, F_0, 0u, F_3);
    efp(m, FP_SGNJ, w64, F_0, F_0, 2u, F_1);
    li(m, X_0, w64 ? (int64_t)0x4330000000000000LL : (int64_t)0x4B000000L);
    fmvfx(m, F_2, X_0, w64);
    efp(m, FP_CMP, w64, F_2, F_1, 1u, X_0);
    j = brs(m, BEQ, X_0, X_Z);
    efp(m, FP_F2I, w64, w64 ? 2 : 0, F_0, rm, X_0);
    efp(m, FP_I2F, w64, w64 ? 2 : 0, X_0, RM_NE, F_0);
    efp(m, FP_SGNJ, w64, F_3, F_0, 0u, F_0);
    putb(m, j, m->clen);
    qnan(m, F_0, w64);
}

static int hfidx(uint32_t op)
{
    switch (op) {
    case LT_IR_FLOG2: return 0;
    case LT_IR_FEXP2: return 1;
    case LT_IR_FSIN:  return 2;
    case LT_IR_FCOS:  return 3;
    case LT_IR_FTANH: return 10;
    default:          return -1;
    }
}

static void hcall(lt_rmod_t *m, const lt_bin_t *n)
{
    int w64 = (lt_itbits(n->ty) == 64u);
    int h   = half(n->ty);
    int k   = hfidx(n->op);

    if (k < 0) {
        nope(m, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (w64) k += (k < 4) ? 4 : 1;

    sfld(m, F_A, n->a[1], w64, h);
    ldm(m, X_A, X_LN,
        (int32_t)(offsetof(lt_lnch_t, fn) + (size_t)k * 8u));
    ei(m, OP_JLR, 0, X_A, 0u, X_RA);
    qnan(m, F_A, w64);
    sfst(m, F_A, n->a[0], w64, h);
}

static void flt(lt_rmod_t *m, const lt_bin_t *n)
{
    int      k   = half(n->ty);
    int      w64 = (lt_itbits(n->ty) == 64u);
    uint32_t rm  = rmof(n->imm);

    if (n->op == (uint8_t)LT_IR_FMA) {
        if (k != 0) {
            nope(m, LT_W_DBLRND, LT_EHOLE, lt_itnm(n->ty), n->line);
            return;
        }
        ldf(m, F_0, n->a[1], w64);
        ldf(m, F_1, n->a[2], w64);
        ldf(m, F_2, n->a[3], w64);
        er(m, OP_FMA, ((uint32_t)F_2 << 2) | (uint32_t)w64, F_1, F_0, rm,
           F_0);
        stf(m, F_0, n->a[0], w64);
        return;
    }
    if (k != 0 && (n->op == (uint8_t)LT_IR_FFTZ
                   || n->op == (uint8_t)LT_IR_FNEG
                   || n->op == (uint8_t)LT_IR_FABS)) {
        shbit(m, n, k);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FFTZ) { ftz(m, n, w64); return; }
    if (n->op == (uint8_t)LT_IR_FRCP) {
        li(m, X_0, w64 ? (int64_t)0x3FF0000000000000LL : (int64_t)0x3F800000L);
        fmvfx(m, F_0, X_0, w64);
        sfld(m, F_1, n->a[1], w64, k);
        efp(m, FP_DIV, w64, F_1, F_0, RM_NE, F_0);
        sfst(m, F_0, n->a[0], w64, k);
        return;
    }

    sfld(m, F_0, n->a[1], w64, k);
    switch (n->op) {
    case LT_IR_FSQRT: efp(m, FP_SQRT, w64, 0, F_0, rm, F_0); break;
    case LT_IR_FNEG:  efp(m, FP_SGNJ, w64, F_0, F_0, 1u, F_0); break;
    case LT_IR_FABS:  efp(m, FP_SGNJ, w64, F_0, F_0, 2u, F_0); break;
    case LT_IR_FFLOOR: case LT_IR_FCEIL:
    case LT_IR_FROUND: case LT_IR_FTRUNC:
        frnd(m, n, w64); break;
    default: fbin2(m, n, w64, k); break;
    }
    sfst(m, F_0, n->a[0], w64, k);
}

static void fcmp(lt_rmod_t *m, const lt_bin_t *n)
{
    int w64 = (lt_itbits(n->ty) == 64u);
    int k   = half(n->ty);
    int neg = 0;

    sfld(m, F_0, n->a[1], w64, k);
    sfld(m, F_1, n->a[2], w64, k);

    switch (n->imm) {
    case LT_CM_EQ:  efp(m, FP_CMP, w64, F_1, F_0, 2u, X_0); break;
    case LT_CM_LT:  efp(m, FP_CMP, w64, F_1, F_0, 1u, X_0); break;
    case LT_CM_LE:  efp(m, FP_CMP, w64, F_1, F_0, 0u, X_0); break;
    case LT_CM_GT:  efp(m, FP_CMP, w64, F_0, F_1, 1u, X_0); break;
    case LT_CM_GE:  efp(m, FP_CMP, w64, F_0, F_1, 0u, X_0); break;
    case LT_CM_NEU: efp(m, FP_CMP, w64, F_1, F_0, 2u, X_0); neg = 1; break;
    case LT_CM_LTU: efp(m, FP_CMP, w64, F_0, F_1, 0u, X_0); neg = 1; break;
    case LT_CM_LEU: efp(m, FP_CMP, w64, F_0, F_1, 1u, X_0); neg = 1; break;
    case LT_CM_GTU: efp(m, FP_CMP, w64, F_1, F_0, 0u, X_0); neg = 1; break;
    case LT_CM_GEU: efp(m, FP_CMP, w64, F_1, F_0, 1u, X_0); neg = 1; break;
    case LT_CM_NE: case LT_CM_EQU: case LT_CM_NUM: case LT_CM_NAN:
        efp(m, FP_CMP, w64, F_0, F_0, 2u, X_0);
        efp(m, FP_CMP, w64, F_1, F_1, 2u, X_1);
        er(m, OP_R, 0u, X_1, X_0, 7u, X_0);
        if (n->imm == (int64_t)LT_CM_NAN) neg = 1;
        if (n->imm == (int64_t)LT_CM_NE || n->imm == (int64_t)LT_CM_EQU) {
            efp(m, FP_CMP, w64, F_1, F_0, 2u, X_1);
            er(m, OP_R, 0u, X_1, X_0, 4u, X_0);
            neg = (n->imm == (int64_t)LT_CM_EQU);
        }
        break;
    default:
        lt_wput(LT_W_NOCMP, LT_EHOLE, lt_cmnm((uint32_t)n->imm), n->line,
                0u, 0u);
        m->nerr++;
        return;
    }
    if (neg) ei(m, OP_I, 1, X_0, 4u, X_0);
    stv(m, X_0, n->a[0]);
}

/* ---- Integer operations ---- */

static void alu(lt_rmod_t *m, const lt_bin_t *n)
{
    ldv(m, X_0, n->a[1]);
    ldv(m, X_1, n->a[2]);

    switch (n->op) {
    case LT_IR_IADD: er(m, OP_R, 0x00u, X_1, X_0, 0u, X_0); break;
    case LT_IR_ISUB: er(m, OP_R, 0x20u, X_1, X_0, 0u, X_0); break;
    case LT_IR_IMUL: er(m, OP_R, 0x01u, X_1, X_0, 0u, X_0); break;
    case LT_IR_BAND: er(m, OP_R, 0x00u, X_1, X_0, 7u, X_0); break;
    case LT_IR_BOR:  er(m, OP_R, 0x00u, X_1, X_0, 6u, X_0); break;
    case LT_IR_BXOR: er(m, OP_R, 0x00u, X_1, X_0, 4u, X_0); break;
    default:
        nope(m, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static void shift(lt_rmod_t *m, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);

    ldv(m, X_0, n->a[1]);
    ldv(m, X_1, n->a[2]);
    if (w == 0u) w = 64u;
    if (w < 64u) {
        ei(m, OP_I, (int32_t)w - 1, X_1, 7u, X_1);
        if (n->op == (uint8_t)LT_IR_BSHR) xtend(m, X_0, w, 0);
        if (n->op == (uint8_t)LT_IR_BSAR) xtend(m, X_0, w, 1);
    }
    if (n->op == (uint8_t)LT_IR_BSHL)
        er(m, OP_R, 0x00u, X_1, X_0, 1u, X_0);
    else if (n->op == (uint8_t)LT_IR_BSHR)
        er(m, OP_R, 0x00u, X_1, X_0, 5u, X_0);
    else
        er(m, OP_R, 0x20u, X_1, X_0, 5u, X_0);
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static void unop(lt_rmod_t *m, const lt_bin_t *n)
{
    ldv(m, X_0, n->a[1]);

    switch (n->op) {
    case LT_IR_INEG: er(m, OP_R, 0x20u, X_0, X_Z, 0u, X_0); break;
    case LT_IR_BNOT: ei(m, OP_I, -1, X_0, 4u, X_0); break;
    case LT_IR_MOV: break;
    default:
        nope(m, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static void mulh(lt_rmod_t *m, const lt_bin_t *n)
{
    int sg = (lt_itcls(n->ty) == LT_TC_SINT);

    ldv(m, X_0, n->a[1]);
    ldv(m, X_1, n->a[2]);
    if (lt_itbits(n->ty) == 32u) {
        er(m, OP_R, 0x01u, X_1, X_0, 0u, X_0);
        if (sg) srai(m, X_0, X_0, 32u);
        else    srli(m, X_0, X_0, 32u);
    } else {
        er(m, OP_R, 0x01u, X_1, X_0, sg ? 1u : 3u, X_0);
    }
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static void divmod(lt_rmod_t *m, const lt_bin_t *n)
{
    int      sg  = (lt_itcls(n->ty) == LT_TC_SINT);
    int      rem = (n->op == (uint8_t)LT_IR_IREM);
    uint32_t f3  = (uint32_t)((rem ? 6 : 4) + (sg ? 0 : 1));
    uint32_t j;

    ldv(m, X_0, n->a[1]);
    ldv(m, X_1, n->a[2]);
    narrow(m, X_0, n->ty);
    narrow(m, X_1, n->ty);
    er(m, OP_R, 0x01u, X_1, X_0, f3, X_0);
    j = brs(m, BNE, X_1, X_Z);
    addi(m, X_0, X_Z, 0);
    putb(m, j, m->clen);
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static void minmax(lt_rmod_t *m, const lt_bin_t *n)
{
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    int      mn = (n->op == (uint8_t)LT_IR_IMIN);
    uint32_t cc = sg ? BLT : BLTU;
    uint32_t j;

    ldv(m, X_0, n->a[1]);
    ldv(m, X_1, n->a[2]);
    narrow(m, X_0, n->ty);
    narrow(m, X_1, n->ty);
    j = mn ? brs(m, cc, X_0, X_1) : brs(m, cc, X_1, X_0);
    addi(m, X_0, X_1, 0);
    putb(m, j, m->clen);
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static void pick(lt_rmod_t *m, const lt_bin_t *n)
{
    uint32_t j;

    ldv(m, X_2, n->a[3]);
    ldv(m, X_0, n->a[1]);
    ldv(m, X_1, n->a[2]);
    j = brs(m, BNE, X_2, X_Z);
    addi(m, X_0, X_1, 0);
    putb(m, j, m->clen);
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

/* ---- Bit counting, with no Zbb ---- */

static void popc(lt_rmod_t *m)
{
    srli(m, X_1, X_0, 1u);
    li(m, X_2, (int64_t)0x5555555555555555LL);
    er(m, OP_R, 0u, X_2, X_1, 7u, X_1);
    er(m, OP_R, 0x20u, X_1, X_0, 0u, X_0);
    srli(m, X_1, X_0, 2u);
    li(m, X_2, (int64_t)0x3333333333333333LL);
    er(m, OP_R, 0u, X_2, X_0, 7u, X_0);
    er(m, OP_R, 0u, X_2, X_1, 7u, X_1);
    er(m, OP_R, 0u, X_1, X_0, 0u, X_0);
    srli(m, X_1, X_0, 4u);
    er(m, OP_R, 0u, X_1, X_0, 0u, X_0);
    li(m, X_2, (int64_t)0x0F0F0F0F0F0F0F0FLL);
    er(m, OP_R, 0u, X_2, X_0, 7u, X_0);
    li(m, X_2, (int64_t)0x0101010101010101LL);
    er(m, OP_R, 0x01u, X_2, X_0, 0u, X_0);
    srli(m, X_0, X_0, 56u);
}

static void clz(lt_rmod_t *m, uint32_t w)
{
    static const uint32_t SH[6] = { 1u, 2u, 4u, 8u, 16u, 32u };

    for (uint32_t i = 0; i < 6u; i++) {
        srli(m, X_1, X_0, SH[i]);
        er(m, OP_R, 0u, X_1, X_0, 6u, X_0);
    }
    popc(m);
    li(m, X_1, (int64_t)w);
    er(m, OP_R, 0x20u, X_0, X_1, 0u, X_0);
}

static void brev(lt_rmod_t *m, uint32_t w)
{
    static const uint32_t SH[6] = { 1u, 2u, 4u, 8u, 16u, 32u };
    static const int64_t  MK[6] = {
        (int64_t)0x5555555555555555LL, (int64_t)0x3333333333333333LL,
        (int64_t)0x0F0F0F0F0F0F0F0FLL, (int64_t)0x00FF00FF00FF00FFLL,
        (int64_t)0x0000FFFF0000FFFFLL, (int64_t)0x00000000FFFFFFFFLL
    };

    for (uint32_t i = 0; i < 6u; i++) {
        srli(m, X_1, X_0, SH[i]);
        li(m, X_2, MK[i]);
        er(m, OP_R, 0u, X_2, X_1, 7u, X_1);
        er(m, OP_R, 0u, X_2, X_0, 7u, X_0);
        slli(m, X_0, X_0, SH[i]);
        er(m, OP_R, 0u, X_1, X_0, 6u, X_0);
    }
    if (w < 64u) srli(m, X_0, X_0, 64u - w);
}

static void bits(lt_rmod_t *m, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);

    if (w == 0u) w = 64u;
    ldv(m, X_0, n->a[1]);
    xtend(m, X_0, w, 0);
    if (n->op == (uint8_t)LT_IR_BPOPC)     popc(m);
    else if (n->op == (uint8_t)LT_IR_BCLZ) clz(m, w);
    else                                   brev(m, w);
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static void cmp(lt_rmod_t *m, const lt_bin_t *n)
{
    int sg = (lt_itcls(n->ty) == LT_TC_SINT);

    if (lt_itcls(n->ty) == LT_TC_FLOAT) { fcmp(m, n); return; }
    if (n->imm < 0 || n->imm > (int64_t)LT_CM_GE) {
        lt_wput(LT_W_NOCMP, LT_EHOLE, lt_cmnm((uint32_t)n->imm), n->line,
                (uint32_t)n->imm, n->ty);
        m->nerr++;
        return;
    }

    ldv(m, X_0, n->a[1]);
    ldv(m, X_1, n->a[2]);
    narrow(m, X_0, n->ty);
    narrow(m, X_1, n->ty);
    cset(m, X_2, X_0, X_1, n->imm, sg);
    stv(m, X_2, n->a[0]);
}

/* ---- Memory operations ---- */

static void addr(lt_rmod_t *m, int32_t base, int32_t off)
{
    ldv(m, X_1, base);
    ldv(m, X_2, off);
    er(m, OP_R, 0u, X_2, X_1, 0u, X_1);
}

static void smaddr(lt_rmod_t *m, int r)
{
    assert(m != NULL);
    assert(r != X_3);

    ldm(m, r, X_FP, (m->vmaj != 0u) ? m->ntro : m->ntdo);
    li(m, X_3, (int64_t)m->stride);
    er(m, OP_R, 0x01u, X_3, r, 0u, r);
    ldm(m, X_3, X_LN, (int32_t)offsetof(lt_lnch_t, slab));
    er(m, OP_R, 0u, X_3, r, 0u, r);
}

static void smbase(lt_rmod_t *m)
{
    smaddr(m, X_2);
    er(m, OP_R, 0u, X_2, X_1, 0u, X_1);
}

static void lmaddr(lt_rmod_t *m, int r)
{
    assert(m != NULL);
    assert(r != X_LB);

    if (m->vmaj != 0u) { ldm(m, r, X_FP, m->lmbo); return; }
    li(m, r, (int64_t)m->lmo);
    er(m, OP_R, 0u, X_LB, r, 0u, r);
}

static void lmbase(lt_rmod_t *m)
{
    lmaddr(m, X_2);
    er(m, OP_R, 0u, X_2, X_1, 0u, X_1);
}

static uint32_t mw(uint32_t w, int ld)
{
    if (w <= 8u)  return ld ? 4u : 0u;
    if (w <= 16u) return ld ? 5u : 1u;
    if (w <= 32u) return ld ? 6u : 2u;
    return 3u;
}

static void mem(lt_rmod_t *m, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);
    uint32_t g;

    if (n->op == (uint8_t)LT_IR_LOAD || n->op == (uint8_t)LT_IR_SLOAD
        || n->op == (uint8_t)LT_IR_LLOAD || n->op == (uint8_t)LT_IR_GLOAD) {
        addr(m, n->a[1], n->a[2]);
        if (n->op == (uint8_t)LT_IR_SLOAD) smbase(m);
        if (n->op == (uint8_t)LT_IR_LLOAD) lmbase(m);
        g = guard(m);
        ei(m, OP_LD, 0, X_1, mw(w, 1), X_0);
        unguar(m, g);
        narrow(m, X_0, n->ty);
        stv(m, X_0, n->a[0]);
        return;
    }

    addr(m, n->a[0], n->a[1]);
    if (n->op == (uint8_t)LT_IR_SSTORE) smbase(m);
    if (n->op == (uint8_t)LT_IR_LSTORE) lmbase(m);
    ldv(m, X_0, n->a[2]);
    g = guard(m);
    es(m, OP_ST, 0, X_0, X_1, mw(w, 0));
    unguar(m, g);
}

/* ---- Atomics ---- */

static uint32_t amof5(uint32_t op, int sg)
{
    switch (op) {
    case LT_IR_ATOMADD: return 0x00u;
    case LT_IR_ATOMXCH: return 0x01u;
    case LT_IR_ATOMXOR: return 0x04u;
    case LT_IR_ATOMAND: return 0x0Cu;
    case LT_IR_ATOMOR:  return 0x08u;
    case LT_IR_ATOMMIN: return sg ? 0x10u : 0x18u;
    default:            return sg ? 0x14u : 0x1Cu;
    }
}

static void acas(lt_rmod_t *m, const lt_bin_t *n, uint32_t f3)
{
    uint32_t top, out, bk;

    top = m->clen;
    er(m, OP_AMO, 0x02u << 2, 0, X_1, f3, X_0);
    narrow(m, X_0, n->ty);
    out = brs(m, BNE, X_0, X_2);
    er(m, OP_AMO, 0x03u << 2, X_3, X_1, f3, X_5);
    bk = brs(m, BNE, X_5, X_Z);
    putb(m, bk, top);
    putb(m, out, m->clen);
}

static void atom(lt_rmod_t *m, const lt_bin_t *n)
{
    uint32_t w   = lt_itbits(n->ty);
    uint32_t f3  = (w == 64u) ? 3u : 2u;
    int      sg  = (lt_itcls(n->ty) == LT_TC_SINT);
    uint32_t g;

    if (lt_itcls(n->ty) == LT_TC_FLOAT || w < 32u) {
        nope(m, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    if (n->a[3] < 0 || (uint32_t)n->a[3] >= LT_MAX_BVAL) {
        nope(m, LT_W_NOSLOT, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }

    addr(m, n->a[1], n->a[2]);
    ldv(m, X_2, n->a[3]);
    if (n->op == (uint8_t)LT_IR_ATOMCAS) ldv(m, X_3, n->a[4]);
    g = guard(m);
    if (n->op == (uint8_t)LT_IR_ATOMCAS) {
        acas(m, n, f3);
    } else {
        er(m, OP_AMO, amof5(n->op, sg) << 2, X_2, X_1, f3, X_0);
        narrow(m, X_0, n->ty);
    }
    stv(m, X_0, n->a[0]);
    unguar(m, g);
}

/* ---- Conversion ---- */

static void f2clmp(lt_rmod_t *m, uint32_t w, int sg)
{
    uint64_t sb = 1ull << (w - 1u);
    uint32_t j;

    if (w >= 64u) return;
    li(m, X_2, sg ? (int64_t)(sb - 1ull) : (int64_t)((1ull << w) - 1ull));
    j = brs(m, sg ? BGE : BGEU, X_2, X_0);
    addi(m, X_0, X_2, 0);
    putb(m, j, m->clen);
    if (!sg) return;
    li(m, X_2, (int64_t)~(sb - 1ull));
    j = brs(m, BGE, X_0, X_2);
    addi(m, X_0, X_2, 0);
    putb(m, j, m->clen);
}

static void f2i(lt_rmod_t *m, const lt_bin_t *n, int sw, int k)
{
    uint32_t w  = lt_itbits(n->ty);
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    uint32_t j;

    sfld(m, F_0, n->a[1], sw, k);
    if (k != 0) sw = 0;
    efp(m, FP_CMP, sw, F_0, F_0, 2u, X_1);
    efp(m, FP_F2I, sw, sg ? 2 : 3, F_0, RM_TZ, X_0);
    f2clmp(m, w, sg);
    j = brs(m, BNE, X_1, X_Z);
    addi(m, X_0, X_Z, 0);
    putb(m, j, m->clen);
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static void cvt1(lt_rmod_t *m, const lt_bin_t *n)
{
    uint32_t st  = LT_CSTY(n->imm);
    int      sfl = (lt_itcls(st) == LT_TC_FLOAT);
    int      dfl = (lt_itcls(n->ty) == LT_TC_FLOAT);
    int      sk  = half(st), dk = half(n->ty);
    int      sw  = (lt_itbits(st) == 64u);
    int      dw  = (lt_itbits(n->ty) == 64u);
    uint32_t rm  = rmof((int64_t)LT_CRND(n->imm));

    if (!sfl && !dfl) {
        ldv(m, X_0, n->a[1]);
        if (st != n->ty) narrow(m, X_0, st);
        narrow(m, X_0, n->ty);
        stv(m, X_0, n->a[0]);
        return;
    }
    if (dk != 0 && ((sfl && sw)
                    || (!sfl && dk == 2 && lt_itbits(st) > 16u))) {
        nope(m, LT_W_DBLRND, LT_EHOLE, lt_itnm(st), n->line);
        return;
    }
    if (sfl && dfl) {
        if (sk != 0 || dk != 0) {
            sfld(m, F_0, n->a[1], sw, sk);
            if (dw) efp(m, FP_CVTF, 1, 0, F_0, RM_NE, F_0);
            qnan(m, F_0, dw);
            sfst(m, F_0, n->a[0], dw, dk);
            return;
        }
        ldf(m, F_0, n->a[1], sw);
        if (sw != dw) efp(m, FP_CVTF, dw, sw ? 1 : 0, F_0, rm, F_0);
        stf(m, F_0, n->a[0], dw);
        return;
    }
    if (dfl) {
        ldv(m, X_0, n->a[1]);
        narrow(m, X_0, st);
        /* per riscv-isa 21.5 */
        efp(m, FP_I2F, dk != 0 ? 0 : dw,
            (sw && lt_itcls(st) != LT_TC_SINT) ? 3 : 2, X_0, rm, F_0);
        sfst(m, F_0, n->a[0], dw, dk);
        return;
    }
    if (lt_itbits(n->ty) == 0u) {
        nope(m, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    f2i(m, n, sw, sk);
}

/* ---- Launch state ---- */

static int32_t sroff(int64_t r)
{
    switch (r) {
    case LT_SR_LSZ_X: return (int32_t)offsetof(lt_lnch_t, lsz[0]);
    case LT_SR_LSZ_Y: return (int32_t)offsetof(lt_lnch_t, lsz[1]);
    case LT_SR_LSZ_Z: return (int32_t)offsetof(lt_lnch_t, lsz[2]);
    case LT_SR_GSZ_X: return (int32_t)offsetof(lt_lnch_t, gsz[0]);
    case LT_SR_GSZ_Y: return (int32_t)offsetof(lt_lnch_t, gsz[1]);
    case LT_SR_GSZ_Z: return (int32_t)offsetof(lt_lnch_t, gsz[2]);
    case LT_SR_GID_X: return (int32_t)offsetof(lt_lnch_t, gid[0]);
    case LT_SR_GID_Y: return (int32_t)offsetof(lt_lnch_t, gid[1]);
    case LT_SR_GID_Z: return (int32_t)offsetof(lt_lnch_t, gid[2]);
    case LT_SR_LID_X: return (int32_t)offsetof(lt_lnch_t, lid[0]);
    case LT_SR_LID_Y: return (int32_t)offsetof(lt_lnch_t, lid[1]);
    case LT_SR_LID_Z: return (int32_t)offsetof(lt_lnch_t, lid[2]);
    default:          return -1;
    }
}

static int32_t lido(uint32_t k)
{
    assert(k < 3u);
    return (int32_t)(offsetof(lt_lnch_t, lid) + (size_t)k * 4u);
}

static int32_t lszo(uint32_t k)
{
    assert(k < 3u);
    return (int32_t)(offsetof(lt_lnch_t, lsz) + (size_t)k * 4u);
}

static uint32_t wid(lt_rmod_t *m, const lt_bin_t *n)
{
    uint32_t w = m->wave;

    assert(m != NULL && n != NULL);

    if (w == 0u) {
        nope(m, LT_W_NOWIDTH, LT_EHOLE, lt_irnm(n->op), n->line);
        return 0u;
    }
    if (w > 64u || (w & (w - 1u)) != 0u) {
        nope(m, LT_W_BADWIDTH, LT_EHOLE, lt_irnm(n->op), n->line);
        return 0u;
    }
    return w;
}

static void sreg(lt_rmod_t *m, const lt_blk_t *b, const lt_bin_t *n)
{
    if (n->imm == (int64_t)LT_SR_ACC) {
        ldm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, acc));
    } else if (n->imm == (int64_t)LT_SR_GMEM) {
        ldm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, gmem));
    } else if (n->imm == (int64_t)LT_SR_LMEM) {
        lmaddr(m, X_0);
    } else if (n->imm == (int64_t)LT_SR_SMEM) {
        smaddr(m, X_0);
    } else if (n->imm == (int64_t)LT_SR_STACK) {
        li(m, X_0, (int64_t)b->lmem);
    } else if (n->imm == (int64_t)LT_SR_LANE) {
        uint32_t w = wid(m, n);

        if (w == 0u) return;
        ldm(m, X_0, X_FP, m->tido);
        if (w < 64u) ei(m, OP_I, (int32_t)w - 1, X_0, 7u, X_0);
    } else {
        int32_t o = sroff(n->imm);

        if (o < 0) {
            lt_wput(LT_W_NOOP, LT_EHOLE, lt_srnm((uint32_t)n->imm), n->line,
                    0u, 0u);
            m->nerr++;
            return;
        }
        ldw(m, X_0, X_LN, o);
    }
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static int64_t kidx(const lt_blk_t *b, int32_t v)
{
    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)LT_IR_CONST && b->ins[i].a[0] == v)
            return b->ins[i].imm;
    return -1;
}

static void karg(lt_rmod_t *m, const lt_blk_t *b, const lt_bin_t *n)
{
    int64_t i = kidx(b, n->a[1]);

    if (i < 0 || i >= (int64_t)LT_MAX_KARG) {
        lt_wput(i < 0 ? LT_W_NOSLOT : LT_W_NOARGS, LT_EHOLE, "arg", n->line,
                0u, 0u);
        m->nerr++;
        return;
    }

    ldm(m, X_0, X_LN, (int32_t)(offsetof(lt_lnch_t, arg) + (size_t)i * 8u));
    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static void execi(lt_rmod_t *m)
{
    if (m->nexec == 0u) return;
    li(m, X_0, 1);
    stm(m, X_0, X_LB, m->execo);
}

static void emask(lt_rmod_t *m, const lt_bin_t *n)
{
    int32_t o;

    if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
        if (m->edep >= LT_MAX_RDEP) {
            nope(m, LT_W_BADEXEC, LT_EBAD, "push", n->line);
            return;
        }
        o = m->execo + rslt(m, 1u + m->edep);
        ldm(m, X_0, X_LB, m->execo);
        stm(m, X_0, X_LB, o);
        m->edep++;
        return;
    }
    if (n->op == (uint8_t)LT_IR_POPEXEC) {
        if (m->edep == 0u) {
            nope(m, LT_W_BADEXEC, LT_EBAD, "pop", n->line);
            return;
        }
        m->edep--;
        o = m->execo + rslt(m, 1u + m->edep);
        ldm(m, X_0, X_LB, o);
        stm(m, X_0, X_LB, m->execo);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ELSEEXEC) {
        if (m->edep == 0u) {
            nope(m, LT_W_BADEXEC, LT_EBAD, "else", n->line);
            return;
        }
        o = m->execo + rslt(m, m->edep);
        ldm(m, X_0, X_LB, m->execo);
        ei(m, OP_I, 1, X_0, 4u, X_0);
        ldm(m, X_1, X_LB, o);
        er(m, OP_R, 0u, X_1, X_0, 7u, X_0);
        stm(m, X_0, X_LB, m->execo);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ALLEXEC) {
        execi(m);
        return;
    }
    ldv(m, X_0, n->a[0]);
    er(m, OP_R, 0u, X_0, X_Z, 3u, X_0);
    ldm(m, X_1, X_LB, m->execo);
    er(m, OP_R, 0u, X_1, X_0, 7u, X_0);
    stm(m, X_0, X_LB, m->execo);
}

/* ---- Frame ---- */

static int islane(uint32_t op)
{
    return op < lt_ir_opn && lt_ir_ops[op].cls == LT_IC_LANE;
}

static void stack(lt_rmod_t *m, const lt_blk_t *b)
{
    int32_t  o  = 32;
    uint32_t hi = 0;

    assert(m != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    m->tido  = o; o += 8;
    m->ntdo  = o; o += 8;
    m->liveo = o; o += 8;
    if (m->vmaj != 0u) { m->ntro = o; o += 8; m->lmbo = o; o += 8; }
    if (m->rdv != 0u)
        { m->survo = o; o += 8; m->mino = o; o += 8; m->rnco = o; o += 8; }

    for (uint32_t i = 0; i < b->nins; i++) {
        int64_t k;

        if (b->ins[i].op != (uint8_t)LT_IR_ARG) continue;
        k = kidx(b, b->ins[i].a[1]);
        if (k >= 0 && k + 1 > (int64_t)hi) hi = (uint32_t)k + 1u;
    }
    m->narg  = hi;
    m->frame = (o + 15) & ~15;
}

static uint32_t vmajok(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->wave <= 64u);

    if ((lt_copt() & LT_OF_VALMAJ) == 0u) return 0u;
    if (b->wave < 2u || b->wave > 64u)    return 0u;
    return ((b->wave & (b->wave - 1u)) == 0u) ? 1u : 0u;
}

static void frame(lt_rmod_t *m, const lt_blk_t *b)
{
    uint32_t z  = 0;
    uint32_t w, lm, pr, lk;

    assert(m != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    m->vmaj = vmajok(b);
    w = (m->vmaj != 0u) ? b->wave : 1u;
    m->wlan = w;
    m->pitc = (m->vmaj != 0u) ? R_SLOT * w + R_PAD : R_SLOT;
    pr = m->pitc / w;
    lm = (b->lmem + 15u) & ~15u;
    lk = (m->vmaj != 0u) ? 0u : lm / R_SLOT;
    m->lmsz = lm;
    m->lmbo = 0;
    m->ntro = 0;

    for (uint32_t i = 0; i < b->nval; i++)
        { m->slot[i] = (int32_t)(z * m->pitc); z++; }
    m->nval = b->nval;
    if (m->vmaj == 0u) { m->lmo = (int32_t)(z * R_SLOT); z += lk; }
    m->slabsz = z * R_SLOT;

    m->nbar  = 0u;
    m->nbr   = 0u;
    m->nexec = 0u;
    m->nlan  = 0u;
    m->nbcu  = 0u;
    m->wave  = b->wave;
    for (uint32_t i = 0; i < b->nins; i++) {
        if (b->ins[i].op == (uint8_t)LT_IR_BAR) { m->nbar++; m->nbr++; }
        if (b->ins[i].op == (uint8_t)LT_IR_SSTORE
            || b->ins[i].op == (uint8_t)LT_IR_SLOAD) m->nbar++;
        if (islane(b->ins[i].op)) m->nbar += 2u;
        if (lt_ir_ops[b->ins[i].op].cls == LT_IC_EXEC) m->nexec++;
        if (islane(b->ins[i].op)) m->nlan++;
        if (m->gath != 0u && b->ins[i].op == (uint8_t)LT_IR_BRCU)
            { m->nbar += 2u; m->nlan++; m->nbcu++; }
    }

    m->reso = (int32_t)(z * m->pitc);
    if (m->nbar != 0u) z++;
    m->execo = (int32_t)(z * m->pitc);
    if (m->nexec != 0u) z += 1u + LT_MAX_RDEP;
    m->xexo = (int32_t)(z * m->pitc);
    if (m->nlan != 0u && m->nexec != 0u) z++;
    m->xsno = (int32_t)(z * m->pitc);
    if (m->nlan != 0u) z++;
    m->rndo = (int32_t)(z * m->pitc);
    if (m->rdv != 0u) z++;
    m->bcuo = (int32_t)(z * m->pitc);
    if (m->nbcu != 0u) z++;
    if (m->vmaj != 0u) m->lmo = (int32_t)(z * m->pitc);
    m->stride = (z * pr + lm - lk * R_SLOT + 15u) & ~15u;
    m->lstp   = (m->vmaj != 0u) ? R_SLOT : m->stride;
    m->smem   = b->smem;

    stack(m, b);
}

/* ---- Prologue and epilogue ---- */

static void head(lt_rmod_t *m)
{
    assert(m->frame > 0 && m->frame < 2048);
    assert((m->frame & 15) == 0);

    addi(m, X_SP, X_SP, -m->frame);
    es(m, OP_ST, 0,  X_RA, X_SP, 3u);
    es(m, OP_ST, 8,  X_FP, X_SP, 3u);
    es(m, OP_ST, 16, X_LB, X_SP, 3u);
    es(m, OP_ST, 24, X_LN, X_SP, 3u);
    addi(m, X_FP, X_SP, 0);
    addi(m, X_LN, X_A0, 0);
    ldw(m, X_0, X_LN, lszo(0u));
    for (uint32_t k = 1u; k < 3u; k++) {
        ldw(m, X_1, X_LN, lszo(k));
        er(m, OP_R, 0x01u, X_1, X_0, 0u, X_0);
    }
    stm(m, X_0, X_FP, m->ntdo);
    stm(m, X_0, X_FP, m->liveo);
    if (m->vmaj != 0u) {
        addi(m, X_1, X_0, (int32_t)m->wlan - 1);
        ei(m, OP_I, -(int32_t)m->wlan, X_1, 7u, X_1);
        stm(m, X_1, X_FP, m->ntro);
    }
    stm(m, X_Z, X_FP, m->tido);
    if (m->rdv != 0u) stm(m, X_Z, X_FP, m->rnco);
}

static void tail(lt_rmod_t *m)
{
    addi(m, X_0, X_FP, m->frame);
    ldm(m, X_RA, X_FP, 0);
    ldm(m, X_LB, X_FP, 16);
    ldm(m, X_LN, X_FP, 24);
    ldm(m, X_FP, X_FP, 8);
    addi(m, X_SP, X_0, 0);
    ei(m, OP_JLR, 0, X_RA, 0u, X_Z);
}

static void resst(lt_rmod_t *m, int32_t v)
{
    li(m, X_0, v);
    stm(m, X_0, X_LB, m->reso);
}

static void seat(lt_rmod_t *m)
{
    assert(m != NULL);
    assert(m->wlan > 1u);

    if (m->lmsz != 0u) {
        li(m, X_1, (int64_t)m->lmsz);
        er(m, OP_R, 0x01u, X_1, X_2, 0u, X_1);
        er(m, OP_R, 0u, X_1, X_LB, 0u, X_1);
        li(m, X_3, (int64_t)m->lmo);
        er(m, OP_R, 0u, X_3, X_1, 0u, X_1);
        stm(m, X_1, X_FP, m->lmbo);
    }
    slli(m, X_2, X_2, 3u);
    er(m, OP_R, 0u, X_2, X_LB, 0u, X_LB);
}

static void catchup(lt_rmod_t *m)
{
    uint32_t ex;

    assert(m != NULL);
    assert(m->rdv != 0u);

    ldm(m, X_1, X_FP, m->survo);
    ex = jrel(m, BEQ, X_1, X_Z);
    li(m, X_1, -1);
    jfix(m, BEQ, X_0, X_1, S_TAIL);
    ldm(m, X_1, X_FP, m->mino);
    jfix(m, BGE, X_0, X_1, S_TAIL);
    stm(m, X_0, X_FP, m->mino);
    jmp(m, S_TAIL);
    putb(m, ex, m->clen);
    ldm(m, X_1, X_FP, m->mino);
    jfix(m, BNE, X_0, X_1, S_TAIL);
}

static uint32_t laneh(lt_rmod_t *m, uint32_t *jge)
{
    uint32_t bh;

    ldm(m, X_0, X_FP, m->tido);
    ldm(m, X_1, X_FP, m->ntdo);
    *jge = jrel(m, BGE, X_0, X_1);

    ldm(m, X_LB, X_LN, (int32_t)offsetof(lt_lnch_t, slab));
    if (m->vmaj != 0u) {
        ei(m, OP_I, (int32_t)m->wlan - 1, X_0, 7u, X_2);
        ei(m, OP_I, -(int32_t)m->wlan, X_0, 7u, X_0);
    }
    li(m, X_1, (int64_t)m->stride);
    er(m, OP_R, 0x01u, X_1, X_0, 0u, X_0);
    er(m, OP_R, 0u, X_0, X_LB, 0u, X_LB);
    if (m->vmaj != 0u) seat(m);

    if (m->nbar == 0u) return 0u;

    ldm(m, X_0, X_LB, m->reso);
    if (m->rdv != 0u) catchup(m);
    bh = jrel(m, BEQ, X_0, X_Z);
    li(m, X_1, -1);
    jfix(m, BEQ, X_0, X_1, S_TAIL);
    for (uint32_t k = 1; k <= m->nbar; k++) {
        li(m, X_1, (int64_t)k);
        m->bfx[k] = jrel(m, BEQ, X_0, X_1);
    }
    jmp(m, S_TAIL);
    return bh;
}

/* ---- Body ---- */

static void lexit(lt_rmod_t *m)
{
    if (m->nbar != 0u) {
        resst(m, -1);
        ldm(m, X_0, X_FP, m->liveo);
        addi(m, X_0, X_0, -1);
        stm(m, X_0, X_FP, m->liveo);
    }
}

static void rfen(lt_rmod_t *m, const lt_bin_t *n)
{
    uint32_t o = LT_MORD(n->imm);

    assert(m != NULL && n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT);

    if (o == (uint32_t)LT_MO_WEAK || o == (uint32_t)LT_MO_RELAXED) return;
    if (o == (uint32_t)LT_MO_ACQUIRE) {
        ew(m, 0x0230000Fu);                          /* per llvm-mc fence-r-rw */
        return;
    }
    if (o == (uint32_t)LT_MO_RELEASE) {
        ew(m, 0x0310000Fu);                          /* per llvm-mc fence-rw-w */
        return;
    }
    ew(m, 0x0330000Fu);                              /* per llvm-mc fence-rw-rw */
}

static void halt(lt_rmod_t *m, uint32_t k)
{
    assert(m != NULL);
    assert(k > 0u);

    if (k > m->nbar || k > LT_MAX_RBAR) {
        lt_wput(LT_W_TOOBAR, LT_EFULL, NULL, 0u, k, m->nbar);
        m->nerr++;
        return;
    }
    resst(m, (int32_t)k);
    if (m->rdv != 0u) {
        ldm(m, X_0, X_FP, m->rnco);
        stm(m, X_0, X_LB, m->rndo);
    }
    jmp(m, S_TAIL);
    m->bat[k] = m->clen;
}

static void sync(lt_rmod_t *m)
{
    assert(m != NULL);
    assert(m->kbar <= LT_MAX_RBAR);

    halt(m, ++m->kbar);
}

/* The lowest number goes first, so the barriers are numbered above every
   other stop and wait for all of them. */
static void barr(lt_rmod_t *m)
{
    assert(m != NULL);
    assert(m->nbr <= m->nbar);

    m->kbr++;
    halt(m, m->nbar - m->nbr + m->kbr);
}

static void trap(lt_rmod_t *m, const lt_bin_t *n)
{
    assert(m != NULL && n != NULL);
    assert(n->na == 0u);

    li(m, X_0, (int64_t)n->line);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, trap));
    jmp(m, S_STOP);
}

static int32_t slotof(const lt_rmod_t *m, int32_t v)
{
    assert(m != NULL);
    assert(m->stride != 0u);

    return (v >= 0 && (uint32_t)v < m->nval) ? m->slot[v] : 0;
}


static void mset(lt_rmod_t *m, int64_t v, size_t off)
{
    assert(m != NULL);
    assert(off < sizeof(lt_lnch_t));

    li(m, X_0, v);
    stm(m, X_0, X_LN, (int32_t)off);
}

static void mlane(lt_rmod_t *m, const lt_bin_t *n)
{
    assert(m != NULL && n != NULL);
    assert(n->na == 4u);

    mset(m, slotof(m, n->a[1]), offsetof(lt_lnch_t, xa));
    mset(m, slotof(m, n->a[2]), offsetof(lt_lnch_t, xb));
    mset(m, slotof(m, n->a[3]), offsetof(lt_lnch_t, xc));
    mset(m, (int64_t)rslt(m, 1u), offsetof(lt_lnch_t, xstp));
    mset(m, (int64_t)LT_MSHP(n->imm), offsetof(lt_lnch_t, xsrc));
    mset(m, (int64_t)LT_MIDX(n->imm), offsetof(lt_lnch_t, xlan));
}

static void lgo(lt_rmod_t *m, uint32_t ty, int64_t xe, uint32_t w)
{
    assert(m != NULL);
    assert(m->rdv == 0u || m->reso != 0);

    li(m, X_0, (int64_t)m->stride);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xstr));
    li(m, X_0, (int64_t)m->lstp);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xlst));
    ldm(m, X_0, X_FP, m->tido);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xcur));
    li(m, X_0, (int64_t)ty);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xty));
    li(m, X_0, xe);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xexe));
    li(m, X_0, (int64_t)w);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xwid));
    if (m->rdv != 0u) {
        mset(m, m->reso, offsetof(lt_lnch_t, xres));
        mset(m, m->rndo, offsetof(lt_lnch_t, xrnd));
        mset(m, (int64_t)m->kbar, offsetof(lt_lnch_t, xbar));
        ldm(m, X_0, X_FP, m->rnco);
        stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xnow));
    }

    ldm(m, X_A, X_LN, (int32_t)(offsetof(lt_lnch_t, fn) + 64u));
    addi(m, X_A0, X_LN, 0);
    ei(m, OP_JLR, 0, X_A, 0u, X_RA);
    addi(m, X_0, X_A0, 0);
}

static void xlane(lt_rmod_t *m, const lt_bin_t *n)
{
    int      mm = (n->op == (uint8_t)LT_IR_MATMUL
                   || n->op == (uint8_t)LT_IR_FRAG);
    int32_t  ll = (n->na > 2u) ? slotof(m, n->a[2]) : 0;
    int64_t  xe = (int64_t)LT_X_ALL;
    uint32_t w  = wid(m, n);

    assert(m != NULL && n != NULL);
    assert(m->stride != 0u);

    if (w == 0u) return;
    if (m->nexec != 0u) {
        xe = (int64_t)m->xexo;
        ldm(m, X_0, X_LB, m->execo);
        stm(m, X_0, X_LB, m->xexo);
    }
    if (!mm && n->na > 1u) {
        ldv(m, X_0, n->a[1]);
        stm(m, X_0, X_LB, m->xsno);
    }
    sync(m);

    li(m, X_0, (int64_t)n->op);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xop));
    if (mm) mlane(m, n);
    else {
        mset(m, m->xsno, offsetof(lt_lnch_t, xsrc));
        mset(m, ll, offsetof(lt_lnch_t, xlan));
        mset(m, n->imm, offsetof(lt_lnch_t, xa));
    }
    lgo(m, n->ty, xe, w);

    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
    sync(m);
}

static void ubr(lt_rmod_t *m, const lt_bin_t *n)
{
    int64_t  xe = (int64_t)LT_X_ALL;
    uint32_t w  = wid(m, n);

    assert(m != NULL && n != NULL);
    assert(n->na >= 2u);

    if (w == 0u) return;
    if (m->nexec != 0u) {
        xe = (int64_t)m->xexo;
        ldm(m, X_0, X_LB, m->execo);
        stm(m, X_0, X_LB, m->xexo);
    }
    ldv(m, X_0, n->a[0]);
    stm(m, X_0, X_LB, m->xsno);
    sync(m);

    li(m, X_0, (int64_t)LT_IR_READFRST);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xop));
    mset(m, m->xsno, offsetof(lt_lnch_t, xsrc));
    mset(m, 0, offsetof(lt_lnch_t, xlan));
    mset(m, 0, offsetof(lt_lnch_t, xa));
    lgo(m, LT_IT_U64, xe, w);
    stm(m, X_0, X_LB, m->bcuo);
    sync(m);

    ldm(m, X_0, X_LB, m->bcuo);
    jfix(m, BNE, X_0, X_Z, n->a[1]);
}

static void hfarg(lt_rmod_t *m, int32_t v, int k, uint32_t ty, int32_t off)
{
    assert(m != NULL);
    assert(off >= 0);

    if (k != 0) {
        sfld(m, F_A, v, 0, k);
        fmvxf(m, X_0, F_A, 0);
        narrow(m, X_0, LT_IT_F32);
    } else {
        ldv(m, X_0, v);
        narrow(m, X_0, ty);
    }
    stm(m, X_0, X_LN, off);
}

static int hnum(uint32_t op)
{
    return op == (uint32_t)LT_IR_FMINNUM || op == (uint32_t)LT_IR_FMAXNUM
        || op == (uint32_t)LT_IR_FCLASS;
}

static void fmth(lt_rmod_t *m, const lt_bin_t *n)
{
    int k = hnum(n->op) ? 0 : half(n->ty);
    int64_t wt;

    assert(m != NULL && n != NULL);
    assert(n->na >= 2u);

    if (lt_itcls(n->ty) != LT_TC_FLOAT) {
        nope(m, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    wt = (k != 0) ? (int64_t)LT_IT_F32 : (int64_t)n->ty;

    hfarg(m, n->a[1], k, n->ty, (int32_t)offsetof(lt_lnch_t, xa));
    if (hnum(n->op)) {
        hfarg(m, n->a[2], k, n->ty, (int32_t)offsetof(lt_lnch_t, xb));
    } else {
        if (n->op == (uint8_t)LT_IR_FLDEXP) ldv(m, X_0, n->a[2]);
        else                                li(m, X_0, 0);
        stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xb));
    }
    li(m, X_0, (int64_t)n->op);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xop));
    li(m, X_0, wt);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xty));

    ldm(m, X_A, X_LN, (int32_t)(offsetof(lt_lnch_t, fn) + 72u));
    addi(m, X_A0, X_LN, 0);
    ei(m, OP_JLR, 0, X_A, 0u, X_RA);
    addi(m, X_0, X_A0, 0);

    if (n->op == (uint8_t)LT_IR_FFREXPE || k == 0) {
        stv(m, X_0, n->a[0]);
        return;
    }
    fmvfx(m, F_A, X_0, 0);
    sfst(m, F_A, n->a[0], 0, k);
}

static void bperm(lt_rmod_t *m, const lt_bin_t *n)
{
    static const size_t OF[3] = {
        offsetof(lt_lnch_t, xa), offsetof(lt_lnch_t, xb),
        offsetof(lt_lnch_t, xc)
    };

    assert(m != NULL && n != NULL);
    assert(n->na == 4u);

    if (lt_itbits(n->ty) != 32u) {
        nope(m, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    for (uint32_t k = 0; k < 3u; k++) {
        ldv(m, X_0, n->a[k + 1u]);
        xtend(m, X_0, 32u, 0);
        stm(m, X_0, X_LN, (int32_t)OF[k]);
    }
    li(m, X_0, (int64_t)n->op);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xop));
    li(m, X_0, (int64_t)n->ty);
    stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, xty));

    ldm(m, X_A, X_LN, (int32_t)(offsetof(lt_lnch_t, fn) + 72u));
    addi(m, X_A0, X_LN, 0);
    ei(m, OP_JLR, 0, X_A, 0u, X_RA);
    addi(m, X_0, X_A0, 0);

    narrow(m, X_0, n->ty);
    stv(m, X_0, n->a[0]);
}

static void trace(lt_rmod_t *m, const lt_bin_t *n, uint32_t i)
{
    int32_t  oc = (int32_t)offsetof(lt_lnch_t, ocur);
    int32_t  oe = (int32_t)offsetof(lt_lnch_t, oend);
    uint32_t j;

    ldm(m, X_0, X_LN, oc);
    addi(m, X_1, X_0, 8);
    stm(m, X_1, X_LN, oc);
    ldm(m, X_1, X_LN, oe);
    j = brs(m, BGEU, X_0, X_1);

    li(m, X_2, (int64_t)((i & 0xFFFFu) | ((uint32_t)n->op << 16)
                         | ((uint32_t)n->ty << 24)));
    es(m, OP_ST, 0, X_2, X_0, 2u);
    ldw(m, X_2, X_FP, m->tido);
    es(m, OP_ST, 4, X_2, X_0, 2u);

    putb(m, j, m->clen);
    m->otrc++;
}

static void stopck(lt_rmod_t *m)
{
    int32_t ob = (int32_t)offsetof(lt_lnch_t, obud);

    ldm(m, X_A, X_LN, ob);
    addi(m, X_A, X_A, -1);
    stm(m, X_A, X_LN, ob);
    jfix(m, BLT, X_A, X_Z, S_STOP);
}

static uint32_t stopst(lt_rmod_t *m, int dbg)
{
    uint32_t over = dbg ? jrel(m, 8u, X_Z, X_Z) : 0u;
    uint32_t stp  = m->clen;

    assert(m != NULL);
    assert(over < LT_MAX_RCODE);

    if (dbg) {
        ldm(m, X_0, X_FP, m->tido);
        stm(m, X_0, X_LN, (int32_t)offsetof(lt_lnch_t, olane));
        putb(m, over, m->clen);
    }
    return stp;
}

static int rndok(lt_rmod_t *m, const lt_bin_t *n)
{
    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return 1;
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) return 1;
    if (half(n->ty) == 0) return 1;
    nope(m, LT_W_NORND, LT_EHOLE, lt_rmnm(LT_CRND(n->imm)), n->line);
    return 0;
}

static void facc(lt_rmod_t *m, const lt_bin_t *n, int pre)
{
    uint32_t o = LT_MORD(n->imm);

    assert(m != NULL && n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT);

    if (o == (uint32_t)LT_MO_WEAK || o == (uint32_t)LT_MO_RELAXED) return;
    if (pre != 0 && o == (uint32_t)LT_MO_ACQUIRE) return;
    if (pre == 0 && o == (uint32_t)LT_MO_RELEASE) return;
    rfen(m, n);
}

static void memo(lt_rmod_t *m, const lt_bin_t *n, int at)
{
    assert(m != NULL && n != NULL);
    assert(at == 0 || at == 1);

    facc(m, n, 1);
    if (at != 0) atom(m, n); else mem(m, n);
    facc(m, n, 0);
}

static void brctl(lt_rmod_t *m, const lt_bin_t *n)
{
    assert(m != NULL && n != NULL);
    assert(n->op < LT_IR_COUNT);

    switch (n->op) {
    case LT_IR_BR: jmp(m, n->a[0]); break;
    case LT_IR_RET: case LT_IR_EXIT: lexit(m); jmp(m, S_TAIL); break;
    case LT_IR_TRAP: trap(m, n); break;
    case LT_IR_BRX:
        if (m->nexec == 0u) break;
        ldm(m, X_0, X_LB, m->execo);
        jfix(m, BEQ, X_0, X_Z, n->a[0]);
        break;
    default:
        if (n->op == LT_IR_BRCU && m->gath != 0u) { ubr(m, n); break; }
        ldv(m, X_0, n->a[0]);
        jfix(m, BNE, X_0, X_Z, n->a[1]);
        break;
    }
}

static void step(lt_rmod_t *m, const lt_blk_t *b, const lt_bin_t *n)
{
    if (!rndok(m, n)) return;
    if (islane(n->op)) { xlane(m, n); return; }
    switch (n->op) {
    case LT_IR_NOP: case LT_IR_WAIT: break;
    case LT_IR_FENCE: rfen(m, n); break;
    case LT_IR_PUSHEXEC: case LT_IR_POPEXEC: case LT_IR_ANDEXEC:
    case LT_IR_ELSEEXEC: case LT_IR_ALLEXEC:
        emask(m, n); break;
    case LT_IR_CONST:
        li(m, X_0, n->imm); narrow(m, X_0, n->ty); stv(m, X_0, n->a[0]);
        break;
    case LT_IR_SREG:  sreg(m, b, n); break;
    case LT_IR_ARG:   karg(m, b, n); break;
    case LT_IR_CMP:   cmp(m, n); break;
    case LT_IR_SLOAD: case LT_IR_SSTORE: sync(m); memo(m, n, 0); break;
    case LT_IR_LOAD: case LT_IR_STORE:
    case LT_IR_LLOAD: case LT_IR_LSTORE:
    case LT_IR_GLOAD: case LT_IR_GSTORE: memo(m, n, 0); break;
    case LT_IR_BAR:   barr(m); break;
    case LT_IR_INEG: case LT_IR_BNOT: case LT_IR_MOV: unop(m, n); break;
    case LT_IR_CVT:   cvt1(m, n); break;
    case LT_IR_FADD: case LT_IR_FSUB: case LT_IR_FMUL: case LT_IR_FDIV:
    case LT_IR_FMA:  case LT_IR_FNEG: case LT_IR_FABS: case LT_IR_FMIN:
    case LT_IR_FMAX: case LT_IR_FSQRT: case LT_IR_FRCP:
    case LT_IR_FFLOOR: case LT_IR_FCEIL: case LT_IR_FROUND:
    case LT_IR_FTRUNC: case LT_IR_FFTZ:
        flt(m, n); break;
    case LT_IR_FLOG2: case LT_IR_FEXP2: case LT_IR_FSIN: case LT_IR_FCOS:
    case LT_IR_FTANH: hcall(m, n); break;
    case LT_IR_FLDEXP: case LT_IR_FFREXPM: case LT_IR_FFREXPE:
    case LT_IR_FSAT: case LT_IR_FMINNUM: case LT_IR_FMAXNUM:
    case LT_IR_FCLASS: fmth(m, n); break;
    case LT_IR_ATOMADD: case LT_IR_ATOMAND: case LT_IR_ATOMOR:
    case LT_IR_ATOMXOR: case LT_IR_ATOMMIN: case LT_IR_ATOMMAX:
    case LT_IR_ATOMXCH: case LT_IR_ATOMCAS:
        memo(m, n, 1); break;
    case LT_IR_BPOPC: case LT_IR_BCLZ: case LT_IR_BBREV: bits(m, n); break;
    case LT_IR_BPERM: bperm(m, n); break;
    case LT_IR_IMULH: mulh(m, n); break;
    case LT_IR_IDIV: case LT_IR_IREM: divmod(m, n); break;
    case LT_IR_IMIN: case LT_IR_IMAX: minmax(m, n); break;
    case LT_IR_SEL:  pick(m, n); break;
    case LT_IR_IADD: case LT_IR_ISUB: case LT_IR_IMUL:
    case LT_IR_BAND: case LT_IR_BOR:  case LT_IR_BXOR:
        alu(m, n); break;
    case LT_IR_BSHL: case LT_IR_BSHR: case LT_IR_BSAR:
        shift(m, n); break;
    case LT_IR_BR: case LT_IR_BRC: case LT_IR_BRCU: case LT_IR_BRX:
    case LT_IR_RET: case LT_IR_EXIT: case LT_IR_TRAP: brctl(m, n); break;
    default:
        lt_wput(LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, n->op, n->ty);
        m->nerr++;
        break;
    }
}

static void patch(lt_rmod_t *m, const lt_blk_t *b, uint32_t cont, uint32_t stp)
{
    for (uint32_t i = 0; i < m->nfix; i++) {
        uint32_t at  = m->fix[i].at;
        uint32_t lbl = m->fix[i].lbl;
        uint32_t dst;

        if (lbl == (uint32_t)S_STOP)      dst = stp;
        else if (lbl == (uint32_t)S_TAIL) dst = cont;
        else if (lbl < b->nlbl)      dst = m->lat[lbl];
        else {
            nope(m, LT_W_BADBR, LT_EHOLE, NULL, 0u);
            continue;
        }

        putb(m, at, dst);
    }
}

static void marks(lt_rmod_t *m, const lt_blk_t *b, uint32_t i)
{
    for (uint32_t k = 0; k < b->nlbl; k++)
        if (b->lbl[k].at == (int32_t)i) m->lat[k] = m->clen;
}

/* ---- Entry ---- */

void
lt_rini(lt_rmod_t *m)
{
    uint32_t g;

    assert(m != NULL);
    g = m->gen;
    memset(&m->clen, 0, offsetof(lt_rmod_t, fix) - offsetof(lt_rmod_t, clen));
    memset(&m->nfix, 0, sizeof *m - offsetof(lt_rmod_t, nfix));
    m->gen = g + 1u;
}

void
lt_rhfn(lt_lnch_t *l)
{
    union { lt_rf32_t f; uint64_t u; } a;
    union { lt_rf64_t d; uint64_t u; } b;
    union { lt_rlfn_t n; uint64_t u; } c;

    assert(l != NULL);
    assert(LT_MAX_HFN >= 12u);

    a.f = log2f; b.d = log2; l->fn[0] = a.u; l->fn[4] = b.u;
    a.f = exp2f; b.d = exp2; l->fn[1] = a.u; l->fn[5] = b.u;
    a.f = sinf;  b.d = sin;  l->fn[2] = a.u; l->fn[6] = b.u;
    a.f = cosf;  b.d = cos;  l->fn[3] = a.u; l->fn[7] = b.u;
    c.n = lt_lane; l->fn[8] = c.u;
    c.n = lt_soft; l->fn[9] = c.u;
    a.f = tanhf; b.d = tanh; l->fn[10] = a.u; l->fn[11] = b.u;
}

uint64_t
lt_rval(const lt_rmod_t *m, const lt_lnch_t *l, int32_t v)
{
    uint64_t r = 0;
    size_t   o;

    assert(m != NULL && l != NULL);
    assert(m->stride != 0u);

    if (v < 0 || (uint32_t)v >= m->nval) return 0u;
    if (l->slab == 0u) return 0u;

    o = (size_t)(l->olane / m->wlan) * m->wlan * m->stride
      + (size_t)(l->olane % m->wlan) * m->lstp + (size_t)m->slot[v];
    memcpy(&r, (const void *)(uintptr_t)(l->slab + o), sizeof r);
    return r;
}

static void lzed(lt_rmod_t *m)
{
    assert(m != NULL);
    assert(m->clen < LT_MAX_RCODE);

    for (uint32_t k = 0; k < 3u; k++) stw(m, X_Z, X_LN, lido(k));
}

static void lbump(lt_rmod_t *m, uint32_t k)
{
    ldw(m, X_0, X_LN, lido(k));
    addi(m, X_0, X_0, 1);
    ldw(m, X_1, X_LN, lszo(k));
}

static void lstep(lt_rmod_t *m)
{
    uint32_t c0, c1, e0, e1;

    assert(m != NULL);
    assert(m->clen < LT_MAX_RCODE);

    lbump(m, 0u);
    c0 = jrel(m, BLTU, X_0, X_1);
    stw(m, X_Z, X_LN, lido(0u));
    lbump(m, 1u);
    c1 = jrel(m, BLTU, X_0, X_1);
    stw(m, X_Z, X_LN, lido(1u));
    ldw(m, X_0, X_LN, lido(2u));
    addi(m, X_0, X_0, 1);
    stw(m, X_0, X_LN, lido(2u));
    e0 = jrel(m, 8u, X_Z, X_Z);
    putb(m, c1, m->clen);
    stw(m, X_0, X_LN, lido(1u));
    e1 = jrel(m, 8u, X_Z, X_Z);
    putb(m, c0, m->clen);
    stw(m, X_0, X_LN, lido(0u));
    putb(m, e0, m->clen);
    putb(m, e1, m->clen);
}

static uint32_t looph(lt_rmod_t *m, uint32_t *done)
{
    uint32_t lane, bh;

    stm(m, X_Z, X_FP, m->tido);
    lzed(m);
    lane = m->clen;
    bh   = laneh(m, done);
    if (m->nbar != 0u) putb(m, bh, m->clen);
    execi(m);
    return lane;
}

static void rndin(lt_rmod_t *m)
{
    assert(m != NULL);
    assert(m->rdv != 0u);

    li(m, X_0, 1);
    stm(m, X_0, X_FP, m->survo);
    li(m, X_0, 0x7FFFFFFF);
    stm(m, X_0, X_FP, m->mino);
}

static void rndbk(lt_rmod_t *m, uint32_t top, uint32_t etop)
{
    uint32_t at;

    assert(m != NULL);
    assert(etop >= top);

    if (m->rdv != 0u) {
        uint32_t sk;

        ldm(m, X_0, X_FP, m->survo);
        sk = jrel(m, BEQ, X_0, X_Z);
        stm(m, X_Z, X_FP, m->survo);
        ldm(m, X_0, X_FP, m->rnco);
        addi(m, X_0, X_0, 1);
        stm(m, X_0, X_FP, m->rnco);
        at = jrel(m, 8u, X_Z, X_Z);
        putb(m, at, etop);
        putb(m, sk, m->clen);
    }
    if (m->nbar != 0u) {
        ldm(m, X_0, X_FP, m->liveo);
        at = jrel(m, BNE, X_0, X_Z);
        putb(m, at, top);
    }
}

lt_res_t
lt_remit(lt_rmod_t *m, const lt_blk_t *b)
{
    assert(m != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    uint32_t top, etop, lane, cont, done, stp, at;
    int      trc = lt_oon(LT_O_STEP);
    int      dbg = lt_dbon();

    if (b->nval > LT_MAX_BVAL || b->nlbl > LT_MAX_BLBL) return LT_EFULL;
    if (lt_bfix(b) != LT_OK) return LT_EHOLE;
    if (lt_bdef(b) != LT_OK) return LT_EHOLE;

    m->gath = (uint32_t)lt_blsk(b);
    m->rdv  = m->gath | (uint32_t)lt_bbsk(b);
    frame(m, b);
    if (m->nbar > LT_MAX_RBAR) return LT_EFULL;
    if (m->stride > LT_MAX_RSLAB) return LT_EFULL;
    m->kbar = 0u;
    m->kbr  = 0u;
    m->edep = 0u;
    head(m);

    top  = m->clen;
    if (m->rdv != 0u) rndin(m);
    etop = m->clen;
    lane = looph(m, &done);

    for (uint32_t i = 0; i < b->nins; i++) {
        marks(m, b, i);
        if (dbg) stopck(m);
        if (trc) trace(m, &b->ins[i], i);
        step(m, b, &b->ins[i]);
    }
    marks(m, b, b->nins);

    lexit(m);
    cont = m->clen;
    ldm(m, X_0, X_FP, m->tido);
    addi(m, X_0, X_0, 1);
    stm(m, X_0, X_FP, m->tido);
    lstep(m);
    at = jrel(m, 8u, X_Z, X_Z);
    putb(m, at, lane);

    putb(m, done, m->clen);
    rndbk(m, top, etop);

    for (uint32_t k = 1; k <= m->nbar; k++) putb(m, m->bfx[k], m->bat[k]);
    stp = stopst(m, dbg);
    patch(m, b, cont, stp);
    tail(m);
    m->gen++;

    if (m->kbar + m->kbr != m->nbar || m->edep != 0u) return LT_EBAD;
    if (m->clen >= LT_MAX_RCODE) return LT_EFULL;
    return (m->nerr == 0u) ? LT_OK : LT_EBAD;
}
