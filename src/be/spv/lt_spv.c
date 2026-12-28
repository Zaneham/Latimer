/*
 * lt_spv.c — Lingua to SPIR-V.
 *
 * Every value is a Function variable, every operation loads its operands
 * and stores its answer back. Control flow is a loop around a switch on a
 * state variable, which carries any shape at all, or the nest of merges
 * SPIR-V was given for the shapes that nest. The driver's compiler does
 * the rest.
 *
 * Quite a lot of this comes from bits I've dabbled with in other compilers,
 * extended slightly. It's the lazy way onto a card, since the driver does
 * the real compiling, and it has run on my 4060 Ti and the little Radeon
 * in my Ryzen. More will get added on as the mood takes me.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_spv.h"
#include "lt_cfg.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>
#include <math.h>

/* ---- Flags ---- */

#define F_V3    0x01u
#define F_LANE  0x02u
#define F_ARG   0x04u
#define F_SH    0x08u
#define F_LM    0x10u
#define F_SYNC  0x20u
#define F_CLZ   0x40u
#define F_MEM   0x80u
#define F_FTZ   0x100u
#define F_WAVE  0x200u
#define F_BAL   0x400u
#define F_STK   0x800u
#define F_BF    0x1000u
#define F_AW    0x2000u
#define F_BIT   0x4000u
#define F_PRM   0x8000u
#define F_LDX   0x10000u
#define F_FRX   0x20000u
#define F_MTX   0x40000u

#define SR_LID  (7u << LT_SR_LID_X)
#define SR_LSZ  (7u << LT_SR_LSZ_X)
#define SR_GID  (7u << LT_SR_GID_X)
#define SR_GSZ  (7u << LT_SR_GSZ_X)
#define SR_LANE (1u << LT_SR_LANE)

#define S_DONE  0xFFFFFFFFu

/* ---- Words ---- */

static void fail(lt_kmod_t *s, lt_res_t r)
{
    if (s->nerr == 0u) s->res = r;
    s->nerr++;
}

static void nope(lt_kmod_t *s, uint16_t c, lt_res_t r, const char *w,
                 uint32_t at)
{
    lt_wput(c, r, w, at, 0u, 0u);
    fail(s, r);
}

static const char *cnm(const lt_kmod_t *s)
{
    assert(s != NULL);
    assert(lt_ir_opn > 0u);

    return (s->cop < lt_ir_opn) ? lt_irnm(s->cop) : NULL;
}

static void nohere(lt_kmod_t *s, uint16_t c, lt_res_t r)
{
    assert(s != NULL);
    assert(lt_ir_opn > 0u);

    lt_wput(c, r, cnm(s), s->cln, 0u, 0u);
    fail(s, r);
}

static void noval(lt_kmod_t *s, int32_t v)
{
    assert(s != NULL);
    assert(s->nval <= LT_MAX_BVAL);

    lt_wput(LT_W_NOSLOT, LT_EHOLE, cnm(s), s->cln,
            (v < 0) ? 0u : (uint32_t)v, (v < 0) ? 0u : s->nval);
    fail(s, LT_EHOLE);
}

static void wr(lt_kmod_t *s, uint32_t v)
{
    if (s->nword < LT_MAX_SWORD) s->word[s->nword++] = v;
    else {
        if (s->full == 0u)
            lt_wput(LT_W_CODEFULL, LT_EFULL, NULL, 0u, s->nword + 1u,
                    LT_MAX_SWORD);
        fail(s, LT_EFULL);
        s->full = 1u;
    }
}

static void hd(lt_kmod_t *s, uint32_t opc, uint32_t n)
{
    wr(s, (n << 16) | (opc & 0xFFFFu));
}

static uint32_t nid(lt_kmod_t *s)
{
    s->nid++;
    return s->nid;
}

static void ins0(lt_kmod_t *s, uint32_t opc)
{
    hd(s, opc, 1u);
}

static void ins1(lt_kmod_t *s, uint32_t opc, uint32_t a)
{
    hd(s, opc, 2u); wr(s, a);
}

static void ins2(lt_kmod_t *s, uint32_t opc, uint32_t a, uint32_t b)
{
    hd(s, opc, 3u); wr(s, a); wr(s, b);
}

static void ins3(lt_kmod_t *s, uint32_t opc, uint32_t a, uint32_t b,
                 uint32_t c)
{
    hd(s, opc, 4u); wr(s, a); wr(s, b); wr(s, c);
}

static void ins4(lt_kmod_t *s, uint32_t opc, uint32_t a, uint32_t b,
                 uint32_t c, uint32_t d)
{
    hd(s, opc, 5u); wr(s, a); wr(s, b); wr(s, c); wr(s, d);
}

static uint32_t res1(lt_kmod_t *s, uint32_t opc, uint32_t ty, uint32_t a)
{
    uint32_t r = nid(s);

    hd(s, opc, 4u); wr(s, ty); wr(s, r); wr(s, a);
    return r;
}

static uint32_t res2(lt_kmod_t *s, uint32_t opc, uint32_t ty, uint32_t a,
                     uint32_t b)
{
    uint32_t r = nid(s);

    hd(s, opc, 5u); wr(s, ty); wr(s, r); wr(s, a); wr(s, b);
    return r;
}

static uint32_t res3(lt_kmod_t *s, uint32_t opc, uint32_t ty, uint32_t a,
                     uint32_t b, uint32_t c)
{
    uint32_t r = nid(s);

    hd(s, opc, 6u); wr(s, ty); wr(s, r); wr(s, a); wr(s, b); wr(s, c);
    return r;
}

static uint32_t res4(lt_kmod_t *s, uint32_t opc, uint32_t ty, uint32_t a,
                     uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t r = nid(s);

    hd(s, opc, 7u); wr(s, ty); wr(s, r); wr(s, a); wr(s, b); wr(s, c);
    wr(s, d);
    return r;
}

static uint32_t ext1(lt_kmod_t *s, uint32_t in, uint32_t ty, uint32_t a)
{
    uint32_t r = nid(s);

    hd(s, LT_SO_EXTINST, 6u); wr(s, ty); wr(s, r); wr(s, s->glsl); wr(s, in);
    wr(s, a);
    return r;
}

static uint32_t ext2(lt_kmod_t *s, uint32_t in, uint32_t ty, uint32_t a,
                     uint32_t b)
{
    uint32_t r = nid(s);

    hd(s, LT_SO_EXTINST, 7u); wr(s, ty); wr(s, r); wr(s, s->glsl); wr(s, in);
    wr(s, a); wr(s, b);
    return r;
}

static uint32_t ext3(lt_kmod_t *s, uint32_t in, uint32_t ty, uint32_t a,
                     uint32_t b, uint32_t c)
{
    uint32_t r = nid(s);

    hd(s, LT_SO_EXTINST, 8u); wr(s, ty); wr(s, r); wr(s, s->glsl); wr(s, in);
    wr(s, a); wr(s, b); wr(s, c);
    return r;
}

static uint32_t lab(lt_kmod_t *s)
{
    uint32_t r = nid(s);

    ins1(s, LT_SO_LABEL, r);
    return r;
}

static uint32_t slen(const char *t)
{
    return (uint32_t)(strlen(t) / 4u + 1u);
}

static void str(lt_kmod_t *s, const char *t)
{
    uint32_t n = slen(t);
    size_t   l = strlen(t);

    for (uint32_t i = 0; i < n; i++) {
        uint32_t w = 0u;

        for (uint32_t k = 0; k < 4u; k++) {
            size_t p = (size_t)i * 4u + k;

            if (p < l) w |= (uint32_t)(uint8_t)t[p] << (8u * k);
        }
        wr(s, w);
    }
}

/* ---- Types ---- */

static uint32_t kw(uint32_t k)
{
    switch (k) {
    case LT_ST_U8:  return 8u;
    case LT_ST_U16: case LT_ST_F16: return 16u;
    case LT_ST_U32: case LT_ST_F32: return 32u;
    case LT_ST_U64: case LT_ST_F64: return 64u;
    default: return 1u;
    }
}

static int kf(uint32_t k)
{
    return k >= (uint32_t)LT_ST_F16 && k < (uint32_t)LT_ST_COUNT;
}

static uint32_t ku(uint32_t w)
{
    if (w == 8u)  return (uint32_t)LT_ST_U8;
    if (w == 16u) return (uint32_t)LT_ST_U16;
    if (w == 32u) return (uint32_t)LT_ST_U32;
    return (uint32_t)LT_ST_U64;
}

static uint32_t kfl(uint32_t w)
{
    if (w == 16u) return (uint32_t)LT_ST_F16;
    if (w == 32u) return (uint32_t)LT_ST_F32;
    return (uint32_t)LT_ST_F64;
}

static uint32_t key(uint32_t t)
{
    uint32_t w = lt_itbits(t);

    switch (lt_itcls(t)) {
    case LT_TC_PRED:  return (uint32_t)LT_ST_BOOL;
    case LT_TC_SINT: case LT_TC_UINT: case LT_TC_BITS: return ku(w);
    case LT_TC_FLOAT:
        return (t == (uint32_t)LT_IT_BF16) ? (uint32_t)LT_ST_U16 : kfl(w);
    case LT_TC_NONE: case LT_TC_COUNT: default:
        return (uint32_t)LT_ST_COUNT;
    }
}

static uint64_t one(uint32_t k)
{
    if (k == (uint32_t)LT_ST_F16) return 0x3C00u;
    if (k == (uint32_t)LT_ST_F32) return 0x3F800000u;
    if (k == (uint32_t)LT_ST_F64) return 0x3FF0000000000000ull;
    return 1u;
}

static uint64_t minn(uint32_t k)
{
    if (k == (uint32_t)LT_ST_F16) return 0x0400u;
    if (k == (uint32_t)LT_ST_F32) return 0x00800000u;
    return 0x0010000000000000ull;
}

static uint64_t qnb(uint32_t k)
{
    if (k == (uint32_t)LT_ST_F16) return 0x7E00u;
    if (k == (uint32_t)LT_ST_F32) return 0x7FC00000u;
    return 0x7FF8000000000000ull;
}

static int half(uint32_t t)
{
    return lt_itcls(t) == LT_TC_FLOAT && lt_itbits(t) == 16u;
}

static int bf(uint32_t t)
{
    return t == (uint32_t)LT_IT_BF16;
}

static uint32_t akind(uint32_t t)
{
    return bf(t) ? (uint32_t)LT_ST_F32 : key(t);
}

static uint32_t ikey(uint32_t t)
{
    uint32_t k = key(t);

    return (k < (uint32_t)LT_ST_COUNT && kf(k)) ? ku(kw(k)) : k;
}

static uint32_t kty(uint32_t k)
{
    static const uint8_t T[LT_ST_COUNT] = {
        LT_IT_PRED, LT_IT_U8, LT_IT_U16, LT_IT_U32, LT_IT_U64,
        LT_IT_F16, LT_IT_F32, LT_IT_F64
    };

    return (k < (uint32_t)LT_ST_COUNT) ? (uint32_t)T[k] : (uint32_t)LT_IT_NONE;
}

static uint32_t fty(uint32_t t)
{
    uint32_t w = lt_itbits(t);

    if (lt_itcls(t) == LT_TC_FLOAT) return t;
    if (w != 16u && w != 32u && w != 64u) return (uint32_t)LT_IT_NONE;
    return kty(kfl(w));
}

static uint64_t sgnb(uint32_t uk)
{
    assert(uk < (uint32_t)LT_ST_COUNT);
    assert(kw(uk) >= 8u);

    return 1ull << (kw(uk) - 1u);
}

static uint32_t mbits(uint32_t t)
{
    if (t == (uint32_t)LT_IT_BF16) return 7u;
    if (lt_itbits(t) == 16u) return 10u;
    if (lt_itbits(t) == 64u) return 52u;
    return 23u;
}

/* ---- The constant pool ---- */

static void kwant(lt_kmod_t *s, uint32_t k, uint64_t v)
{
    assert(s != NULL);
    assert(s->nkp <= LT_MAX_SPOOL);

    if (k >= (uint32_t)LT_ST_COUNT) return;
    for (uint32_t i = 0; i < s->nkp; i++)
        if (s->kpk[i] == (uint8_t)k && s->kpv[i] == v) return;
    if (s->nkp >= LT_MAX_SPOOL) { s->full = 1u; return; }
    s->kpk[s->nkp] = (uint8_t)k;
    s->kpv[s->nkp] = v;
    s->nkp++;
}

static uint32_t kget(const lt_kmod_t *s, uint32_t k, uint64_t v)
{
    assert(s != NULL);
    assert(s->nkp <= LT_MAX_SPOOL);

    for (uint32_t i = 0; i < s->nkp; i++)
        if (s->kpk[i] == (uint8_t)k && s->kpv[i] == v) return s->kpid[i];
    return 0u;
}

static int iop(uint32_t op)
{
    switch (op) {
    case LT_IR_IADD: case LT_IR_ISUB: case LT_IR_IMUL: case LT_IR_IMULH:
    case LT_IR_IDIV: case LT_IR_IREM: case LT_IR_INEG: case LT_IR_IMIN:
    case LT_IR_IMAX: case LT_IR_BAND: case LT_IR_BOR:  case LT_IR_BXOR:
    case LT_IR_BNOT: case LT_IR_BSHL: case LT_IR_BSHR: case LT_IR_BSAR:
    case LT_IR_BPOPC: case LT_IR_BCLZ: case LT_IR_BBREV:
    case LT_IR_REDADD: case LT_IR_REDAND: case LT_IR_REDOR:
    case LT_IR_REDXOR: case LT_IR_REDMIN: case LT_IR_REDMAX:
        return 1;
    default:
        return 0;
    }
}

static int fop(uint32_t op)
{
    return op >= (uint32_t)LT_IR_FADD && op <= (uint32_t)LT_IR_FFREXPE;
}

static uint32_t wix(uint32_t w)
{
    if (w == 8u)  return 0u;
    if (w == 16u) return 1u;
    if (w == 32u) return 2u;
    return 3u;
}

static uint64_t fbits(double v, int wide)
{
    union { double d; uint64_t u; } c;
    union { float  f; uint32_t u; } e;

    if (wide) { c.d = v; return c.u; }
    e.f = (float)v;
    return e.u;
}

static void mark(lt_kmod_t *s, uint32_t t)
{
    uint32_t k = key(t);

    if (k >= (uint32_t)LT_ST_COUNT) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(t), 0u);
        return;
    }
    s->need |= 1u << k;
    if (bf(t)) { s->need |= 1u << (uint32_t)LT_ST_F32; s->flag |= F_BF; }
}

static void twin(lt_kmod_t *s, uint32_t dk, uint32_t tk)
{
    if (dk == tk) return;
    if (dk < (uint32_t)LT_ST_COUNT && kf(dk)) s->need |= 1u << ku(kw(dk));
    if (tk < (uint32_t)LT_ST_COUNT && kf(tk)) s->need |= 1u << ku(kw(tk));
}

static void uses(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t sink = (lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u;
    uint32_t tk   = key(n->ty);

    for (uint32_t k = sink ? 0u : 1u; k < n->na && k < LT_MAX_LARG; k++) {
        int32_t v = n->a[k];

        if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) continue;
        twin(s, key(s->dty[v]), tk);
    }
}

/* ---- Scan ---- */

static void defs(lt_kmod_t *s, const lt_blk_t *b)
{
    memset(s->dty, 0, sizeof s->dty);
    for (uint32_t i = 0; i < LT_MAX_BVAL; i++) s->dix[i] = -1;

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];
        int32_t         v;

        if (n->op >= lt_ir_opn) {
            lt_wput(LT_W_NOOP, LT_EBAD, NULL, n->line, n->op, 0u);
            fail(s, LT_EBAD);
            continue;
        }
        if (n->na == 0u) continue;
        if ((lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u) continue;
        v = n->a[0];
        if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
            nope(s, LT_W_NOSLOT, LT_EHOLE, lt_irnm(n->op), n->line);
            continue;
        }
        s->dty[v] = (uint8_t)lt_idty(n->op, n->ty);
        s->dix[v] = (int32_t)i;
    }
}

static void sscan(lt_kmod_t *s, int64_t r)
{
    if (r < 0 || r >= (int64_t)LT_SR_COUNT) {
        nope(s, LT_W_NOOP, LT_EHOLE, "sreg", 0u);
        return;
    }
    s->sr |= 1u << (uint32_t)r;
    if (r == (int64_t)LT_SR_LANE) { s->flag |= F_LANE; s->cap |= LT_SC_SUBGRP; }
    else if (r == (int64_t)LT_SR_LMEM) s->flag |= F_LM | F_MEM;
    else if (r == (int64_t)LT_SR_SMEM) s->flag |= F_SH | F_MEM;
    else if (r == (int64_t)LT_SR_STACK) s->flag |= F_STK;
    else s->flag |= F_V3;
}

static void ascan(lt_kmod_t *s, const lt_bin_t *n)
{
    int sh = (n->op == (uint8_t)LT_IR_SLOAD || n->op == (uint8_t)LT_IR_SSTORE);

    assert(s != NULL && n != NULL);

    s->flag |= F_MEM | (sh ? F_SH : F_LM);
    mark(s, LT_IT_U64);
    mark(s, LT_IT_U32);
    if (lt_itbits(n->ty) == 32u) return;
    s->flag |= F_AW;
    if (sh && n->op == (uint8_t)LT_IR_SSTORE) s->flag |= F_SYNC;
}

static void rscan(lt_kmod_t *s, const lt_bin_t *n)
{
    assert(s != NULL && n != NULL);

    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return;
    if (lt_itcls(n->ty) != LT_TC_FLOAT || bf(n->ty)) return;
    if (LT_CRND(n->imm) >= (uint32_t)LT_RM_COUNT) return;
    s->rmw[wix(lt_itbits(n->ty))] |= (uint8_t)(1u << LT_CRND(n->imm));
}

static int wok(lt_kmod_t *s, const lt_bin_t *n)
{
    assert(s != NULL && n != NULL);

    if (s->wave != 0u && s->wave <= 64u
        && (s->wave & (s->wave - 1u)) == 0u) return 1;
    if (s->wave == 0u) nope(s, LT_W_NOWIDTH, LT_EBAD, lt_irnm(n->op), n->line);
    else               nope(s, LT_W_BADWIDTH, LT_EHOLE, lt_irnm(n->op), n->line);
    return 0;
}

static const lt_mtx_t *mshp(const lt_bin_t *n)
{
    uint32_t sh = LT_MSHP(n->imm);

    assert(n != NULL);
    assert(n->op == (uint8_t)LT_IR_MATMUL);

    return (sh < lt_ir_mtxn) ? &lt_ir_mtx[sh] : NULL;
}

static uint32_t mkey(uint32_t e, uint32_t t)
{
    return (e * lt_itbits(t) > 32u) ? (uint32_t)LT_ST_U64
                                    : (uint32_t)LT_ST_U32;
}

static uint32_t mlg2(uint32_t v)
{
    uint32_t k = 0u;

    assert(v != 0u && v <= 64u);
    assert((v & (v - 1u)) == 0u);

    while (k < 6u && (1u << k) != v) k++;
    return k;
}

static int mshok(const lt_mtx_t *y, uint32_t e)
{
    uint32_t i, j, ao, bo;

    assert(y != NULL);
    assert(y->nd != 0u);

    if (y->w != 64u || e >= y->nd) return 0;
    if (y->ld.dl == 0u || (y->ld.dl & (y->ld.dl - 1u)) != 0u) return 0;
    if (y->ld.eb == 0u || y->la.eb == 0u || y->lb.eb == 0u) return 0;
    if (y->la.cb != 0u || y->lb.cb != 0u) return 0;
    if (y->na * lt_itbits(y->ta) > 64u) return 0;
    if (y->nb * lt_itbits(y->tb) > 64u) return 0;
    i  = (uint32_t)y->ld.cb * (e / y->ld.eb) + (e % y->ld.eb)
       + (uint32_t)y->ld.cg * ((y->w - 1u) / y->ld.dl);
    j  = (uint32_t)y->ld.dl - 1u;
    ao = (uint32_t)y->la.dl * ((y->k - 1u) / y->la.eb);
    bo = (uint32_t)y->lb.dl * ((y->k - 1u) / y->lb.eb);
    if (i >= y->m || j >= y->n) return 0;
    if (i + ao >= y->w || j + bo >= y->w) return 0;
    return (y->la.eb - 1u) * lt_itbits(y->ta) < 64u
        && (y->lb.eb - 1u) * lt_itbits(y->tb) < 64u;
}

static void mscan(lt_kmod_t *s, const lt_bin_t *n)
{
    const lt_mtx_t *y = mshp(n);

    assert(s != NULL && n != NULL);
    assert(n->op == (uint8_t)LT_IR_MATMUL);

    if (y == NULL) return;
    mark(s, (uint32_t)LT_IT_U32);
    mark(s, (uint32_t)LT_IT_F32);
    mark(s, y->tc);
    if (mkey(y->na, y->ta) == (uint32_t)LT_ST_U64
     || mkey(y->nb, y->tb) == (uint32_t)LT_ST_U64)
        mark(s, (uint32_t)LT_IT_U64);
    if (y->ta == (uint8_t)LT_IT_F16 || y->tb == (uint8_t)LT_IT_F16) {
        mark(s, (uint32_t)LT_IT_F16);
        mark(s, (uint32_t)LT_IT_U16);
    }
}

static void lscan(lt_kmod_t *s, const lt_bin_t *n)
{
    assert(s != NULL && n != NULL);
    assert(lt_ir_ops[n->op].cls == LT_IC_LANE);

    s->flag |= F_WAVE;
    s->cap  |= LT_SC_SUBGRP;
    switch (n->op) {
    case LT_IR_VANY: case LT_IR_VALL:
        s->cap |= LT_SC_VOTE;
        break;
    case LT_IR_BALLOT: case LT_IR_READEXEC:
        s->flag |= F_BAL;
        s->cap  |= LT_SC_BALLOT;
        break;
    case LT_IR_READFRST:
        s->cap |= LT_SC_BALLOT;
        break;
    case LT_IR_SHUFFLE: case LT_IR_READLANE: case LT_IR_SHFLOWN:
        s->flag |= F_LANE;
        s->cap  |= LT_SC_SHUF;
        mark(s, LT_IT_U32);
        break;
    case LT_IR_MATMUL:
        s->flag |= F_LANE | F_MTX;
        s->sr   |= SR_LANE;
        s->cap  |= LT_SC_SHUF;
        mscan(s, n);
        break;
    default:
        s->cap |= LT_SC_ARITH;
        break;
    }
}

static void bscan(lt_kmod_t *s, const lt_bin_t *n, uint32_t k)
{
    uint32_t a = akind(fty(n->ty));

    assert(s != NULL && n != NULL);
    assert(k <= (uint32_t)LT_ST_COUNT);

    mark(s, LT_IT_U32);
    switch (n->op) {
    case LT_IR_BCLZ: case LT_IR_BPOPC: case LT_IR_BBREV:
        s->flag |= F_BIT;
        if (n->op == (uint8_t)LT_IR_BCLZ) s->flag |= F_CLZ;
        if (k > (uint32_t)LT_ST_BOOL && k <= (uint32_t)LT_ST_U64)
            s->bneed |= 1u << k;
        break;
    case LT_IR_BPERM:
        s->flag |= F_PRM;
        break;
    case LT_IR_FLDEXP:
        s->flag  |= F_LDX;
        s->lneed |= (a < (uint32_t)LT_ST_COUNT) ? (1u << a) : 0u;
        break;
    default:
        s->flag  |= F_FRX;
        s->fneed |= (a < (uint32_t)LT_ST_COUNT) ? (1u << a) : 0u;
        break;
    }
}

static int ordacc(const lt_bin_t *n)
{
    uint32_t o = LT_MORD(n->imm);

    assert(n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT);

    return o != (uint32_t)LT_MO_WEAK && o != (uint32_t)LT_MO_RELAXED;
}

static void nscan(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k  = akind(fty(n->ty));
    uint32_t uk = (k < (uint32_t)LT_ST_COUNT) ? ku(kw(k)) : k;

    assert(s != NULL && n != NULL);
    assert(n->na == 3u);

    if (lt_itcls(n->ty) != LT_TC_FLOAT || uk >= (uint32_t)LT_ST_COUNT) return;
    mark(s, kty(uk));
    kwant(s, uk, sgnb(uk));
    kwant(s, uk, 1ull << (mbits(kty(k)) - 1u));
}

static void cscan(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t uk = ikey(n->ty);
    uint32_t mb = mbits(n->ty);
    uint64_t mm;

    assert(s != NULL && n != NULL);
    assert(n->na == 3u);

    mark(s, LT_IT_U32);
    if (lt_itcls(n->ty) != LT_TC_FLOAT || uk >= (uint32_t)LT_ST_COUNT) return;
    mark(s, kty(uk));
    mm = (1ull << mb) - 1ull;
    kwant(s, uk, sgnb(uk));
    kwant(s, uk, mm);
    kwant(s, uk, (sgnb(uk) - 1ull) & ~mm);
    kwant(s, uk, 1ull << (mb - 1u));
    for (uint32_t c = 2u; c <= 5u; c++) kwant(s, (uint32_t)LT_ST_U32, c);
    kwant(s, (uint32_t)LT_ST_U32, 11u);
}

static void pscan(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t         id = LT_LPRM((uint64_t)n->imm);
    uint32_t         p  = LT_LPAR((uint64_t)n->imm);
    const lt_lprm_t *x;

    assert(s != NULL && n != NULL);
    assert(n->na == 3u);

    s->flag |= F_LANE | F_BAL;
    s->cap  |= LT_SC_SHUF | LT_SC_BALLOT;
    s->sr   |= SR_LANE;
    mark(s, LT_IT_U32);
    kwant(s, (uint32_t)LT_ST_U32, 31u);
    if (id >= lt_ir_lprmn || lt_ir_lprm[id].g == 0u) return;
    x = &lt_ir_lprm[id];
    kwant(s, (uint32_t)LT_ST_U32, (uint32_t)x->g - 1u);
    kwant(s, (uint32_t)LT_ST_U32, (uint32_t)x->g);
    if (x->w != 0u) {
        kwant(s, (uint32_t)LT_ST_U32, x->w);
        kwant(s, (uint32_t)LT_ST_U32, (1u << x->w) - 1u);
        kwant(s, (uint32_t)LT_ST_U32, p);
        return;
    }
    kwant(s, (uint32_t)LT_ST_U32,
          (uint32_t)((int32_t)x->k + (int32_t)x->kp * (int32_t)p));
    if (x->xp != 0u) kwant(s, (uint32_t)LT_ST_U32, p);
}

static void scan1(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k = key(n->ty);

    if (n->ty != (uint8_t)LT_IT_NONE) mark(s, n->ty);
    if (iop(n->op) && lt_itcls(n->ty) == LT_TC_FLOAT && !bf(n->ty))
        mark(s, kty(ikey(n->ty)));
    if (fop(n->op) && lt_itcls(n->ty) != LT_TC_FLOAT
        && fty(n->ty) != (uint32_t)LT_IT_NONE)
        mark(s, fty(n->ty));
    rscan(s, n);

    switch (n->op) {
    case LT_IR_LOAD: case LT_IR_STORE: case LT_IR_GLOAD: case LT_IR_GSTORE:
        s->flag |= F_MEM;
        if (ordacc(n)) s->flag |= F_SYNC;
        mark(s, LT_IT_U64);
        if (k < (uint32_t)LT_ST_COUNT) s->pneed |= 1u << k;
        break;
    case LT_IR_ATOMADD: case LT_IR_ATOMAND: case LT_IR_ATOMOR:
    case LT_IR_ATOMXOR: case LT_IR_ATOMMIN: case LT_IR_ATOMMAX:
    case LT_IR_ATOMXCH: case LT_IR_ATOMCAS:
        s->flag |= F_MEM | F_SYNC;
        mark(s, LT_IT_U64);
        if (k < (uint32_t)LT_ST_COUNT) s->pneed |= 1u << k;
        if (lt_itbits(n->ty) == 64u) s->cap |= LT_SC_ATOM64;
        break;
    case LT_IR_SLOAD: case LT_IR_SSTORE:
    case LT_IR_LLOAD: case LT_IR_LSTORE:
        if (ordacc(n)) s->flag |= F_SYNC;
        ascan(s, n);
        break;
    case LT_IR_IMULH:
        if (ikey(n->ty) < (uint32_t)LT_ST_COUNT) s->xneed |= 1u << ikey(n->ty);
        break;
    case LT_IR_ARG:   s->flag |= F_ARG; mark(s, LT_IT_U64); break;
    case LT_IR_SREG:  sscan(s, n->imm); mark(s, LT_IT_U64); break;
    case LT_IR_BAR:   s->nbar++; s->flag |= F_SYNC; break;
    case LT_IR_FENCE: s->flag |= F_SYNC; break;
    case LT_IR_BCLZ: case LT_IR_BPOPC: case LT_IR_BBREV:
    case LT_IR_BPERM: case LT_IR_FLDEXP:
    case LT_IR_FFREXPM: case LT_IR_FFREXPE:
        bscan(s, n, ikey(n->ty));
        break;
    case LT_IR_PUSHEXEC: case LT_IR_POPEXEC: case LT_IR_ANDEXEC:
    case LT_IR_ELSEEXEC: case LT_IR_ALLEXEC: case LT_IR_BRX:
        s->nexec++; break;
    case LT_IR_FFTZ:  s->flag |= F_FTZ; break;
    case LT_IR_FMINNUM: case LT_IR_FMAXNUM: nscan(s, n); break;
    case LT_IR_FCLASS: cscan(s, n); break;
    case LT_IR_LPERM:  pscan(s, n); break;
    case LT_IR_CVT:
        if (half(LT_CSTY(n->imm)) && lt_itcls(n->ty) != LT_TC_FLOAT)
            mark(s, LT_IT_F32);
        break;
    default: break;
    }
    if (lt_ir_ops[n->op].cls == LT_IC_LANE) { s->nlane++; lscan(s, n); }
    uses(s, n);
}

static void scan(lt_kmod_t *s, const lt_blk_t *b)
{
    s->need |= (1u << LT_ST_BOOL) | (1u << LT_ST_U32);
    for (uint32_t i = 0; i < b->nins; i++) scan1(s, &b->ins[i]);
}

static void segs(lt_kmod_t *s, const lt_blk_t *b)
{
    uint32_t cut = 1u;

    s->nseg = 0u;
    for (uint32_t i = 0; i < b->nins; i++) {
        uint32_t lbl = 0u;

        for (uint32_t k = 0; k < b->nlbl; k++)
            if (b->lbl[k].at == (int32_t)i) lbl = 1u;
        if (cut != 0u || lbl != 0u) {
            if (s->nseg < LT_MAX_SSEG) s->sst[s->nseg++] = i;
            else {
                lt_wput(LT_W_FIXFULL, LT_EFULL, NULL, 0u, s->nseg + 1u,
                        LT_MAX_SSEG);
                fail(s, LT_EFULL);
            }
            cut = 0u;
        }
        if ((lt_ir_ops[b->ins[i].op].flags & LT_IF_TERM) != 0u
            || b->ins[i].op == (uint8_t)LT_IR_BAR) cut = 1u;
    }
    if (s->nseg == 0u) s->sst[s->nseg++] = 0u;

    for (uint32_t k = 0; k < b->nlbl; k++) {
        s->lst[k] = LT_MAX_SSEG;
        for (uint32_t j = 0; j < s->nseg; j++)
            if (s->sst[j] == (uint32_t)b->lbl[k].at) s->lst[k] = j;
    }
}

static uint32_t stid(const lt_kmod_t *s, uint32_t j)
{
    return (j < s->nseg) ? s->skid[j] : s->kdone;
}

static uint32_t lstid(lt_kmod_t *s, const lt_blk_t *b, int32_t l)
{
    if (l < 0 || (uint32_t)l >= b->nlbl) {
        lt_wput(LT_W_BADBR, LT_EBAD, cnm(s), s->cln,
                (l < 0) ? 0u : (uint32_t)l, (l < 0) ? 0u : b->nlbl);
        fail(s, LT_EBAD);
        return s->kdone;
    }
    return stid(s, s->lst[l]);
}

/* ---- Does the segment graph nest ---- */

#define S_NONE 0xFFFFu
#define S_EXIT 0xFFFEu

static int sbad(lt_kmod_t *s, uint32_t w)
{
    assert(s != NULL);
    assert(w != 0u && w < (uint32_t)LT_SF_COUNT);

    if (s->sfwhy == 0u) s->sfwhy = w;
    return 0;
}

static uint32_t cend(const lt_kmod_t *s, uint32_t c)
{
    assert(s != NULL);
    assert(c != S_NONE && (c >> 1) < s->snum);

    return (c & 1u) ? s->smrg[c >> 1] : s->send[c >> 1];
}

static uint32_t stgt(lt_kmod_t *s, const lt_blk_t *b, int32_t l)
{
    uint32_t j;

    assert(s != NULL && b != NULL);
    assert(s->nseg > 0u && s->nseg <= LT_MAX_SSEG);

    if (l < 0 || (uint32_t)l >= b->nlbl) {
        (void)sbad(s, LT_SF_LBL);
        return s->nseg;
    }
    j = s->lst[l];
    return (j < s->nseg) ? j : s->nseg;
}

static void ssucc(lt_kmod_t *s, const lt_blk_t *b)
{
    assert(s != NULL && b != NULL);
    assert(s->nseg > 0u && s->nseg <= LT_MAX_SSEG);

    for (uint32_t j = 0; j < s->nseg; j++) {
        uint32_t        e = (j + 1u < s->nseg) ? s->sst[j + 1u] : b->nins;
        const lt_bin_t *n = (e > s->sst[j]) ? &b->ins[e - 1u] : NULL;

        s->sfa[j] = (uint16_t)(j + 1u);
        s->sfb[j] = (uint16_t)S_NONE;
        if (n == NULL) continue;
        switch (n->op) {
        case LT_IR_BR:
            s->sfa[j] = (uint16_t)stgt(s, b, n->a[0]);
            break;
        case LT_IR_BRC: case LT_IR_BRCU:
            s->sfa[j] = (uint16_t)stgt(s, b, n->a[1]);
            s->sfb[j] = (uint16_t)(j + 1u);
            break;
        case LT_IR_BRX:
            s->sfa[j] = (uint16_t)stgt(s, b, n->a[0]);
            s->sfb[j] = (uint16_t)(j + 1u);
            break;
        case LT_IR_RET: case LT_IR_EXIT:
            s->sfa[j] = (uint16_t)S_EXIT;
            break;
        default:
            break;
        }
    }
}

static int spack(lt_kmod_t *s)
{
    uint32_t n = 0u;

    assert(s != NULL);
    assert(s->nseg > 0u && s->nseg <= LT_MAX_SSEG);

    for (uint32_t j = 0; j < s->nseg; j++) s->snew[j] = 0u;
    s->snew[0] = 1u;
    for (uint32_t g = 0; g <= s->nseg; g++) {
        uint32_t more = 0u;

        for (uint32_t j = 0; j < s->nseg; j++) {
            if (s->snew[j] == 0u) continue;
            for (uint32_t t = 0; t < 2u; t++) {
                uint32_t y = t ? s->sfb[j] : s->sfa[j];

                if (y >= s->nseg) continue;
                if (s->snew[y] == 0u) { s->snew[y] = 1u; more = 1u; }
            }
        }
        if (more == 0u) break;
    }
    for (uint32_t j = 0; j < s->nseg; j++) {
        uint32_t live = s->snew[j];

        s->snew[j] = (uint16_t)n;
        if (live != 0u) s->sord[n++] = (uint16_t)j;
    }
    s->snum = n;
    return (n > 0u) ? 1 : sbad(s, LT_SF_DEAD);
}

static uint32_t smap(const lt_kmod_t *s, uint32_t y)
{
    assert(s != NULL);
    assert(s->snum > 0u && s->snum <= s->nseg);

    if (y >= S_EXIT)    return y;
    if (y >= s->nseg)   return s->snum;
    return s->snew[y];
}

static void scomp(lt_kmod_t *s)
{
    assert(s != NULL);
    assert(s->snum > 0u && s->snum <= s->nseg);

    for (uint32_t c = 0; c < s->snum; c++) {
        uint32_t j = s->sord[c];

        s->sfa[c] = (uint16_t)smap(s, s->sfa[j]);
        s->sfb[c] = (uint16_t)smap(s, s->sfb[j]);
    }
}

static int sspan(lt_kmod_t *s)
{
    uint32_t d = 0u;

    assert(s != NULL);
    assert(s->snum > 0u && s->snum <= LT_MAX_SSEG);

    for (uint32_t j = 0; j < s->snum; j++) s->send[j] = 0u;
    for (uint32_t j = 0; j < s->snum; j++)
        for (uint32_t t = 0; t < 2u; t++) {
            uint32_t y = t ? s->sfb[j] : s->sfa[j];

            if (y >= s->snum || y > j) continue;
            if (s->send[y] < j + 1u) s->send[y] = (uint16_t)(j + 1u);
        }
    for (uint32_t j = 0; j <= s->snum; j++) {
        while (d > 0u && s->send[s->sstk[d - 1u]] == j) d--;
        if (j == s->snum) break;
        s->sinl[j] = (uint16_t)((d > 0u) ? s->sstk[d - 1u] : S_NONE);
        if (s->send[j] == 0u) continue;
        if (d > 0u && s->send[j] > s->send[s->sstk[d - 1u]])
            return sbad(s, LT_SF_CROSS);
        if (d >= LT_MAX_SNEST) return sbad(s, LT_SF_DEEP);
        s->sstk[d++] = (uint16_t)j;
        s->sinl[j]   = (uint16_t)j;
    }
    return (d == 0u) ? 1 : sbad(s, LT_SF_CROSS);
}

static int sskip(const lt_kmod_t *s, uint32_t k, uint32_t y)
{
    uint32_t h;

    assert(s != NULL);
    assert(k < s->snum);

    h = s->sinl[k];
    if (y <= k) return 1;
    return (h != S_NONE && y == s->send[h]) ? 1 : 0;
}

static int smrgs(lt_kmod_t *s)
{
    assert(s != NULL);
    assert(s->snum > 0u && s->snum <= LT_MAX_SSEG);

    for (uint32_t j = 0; j < s->snum; j++) {
        uint32_t h = s->sinl[j], m = j + 1u, y;

        s->smrg[j] = 0u;
        if (s->sfb[j] == (uint16_t)S_NONE) continue;
        y = s->sfa[j];
        if (y < S_EXIT && !sskip(s, j, y) && y > m) m = y;
        for (uint32_t k = j + 1u; k < m && k < s->snum; k++) {
            if (s->send[k] > m) m = s->send[k];
            for (uint32_t t = 0; t < 2u; t++) {
                uint32_t v = t ? s->sfb[k] : s->sfa[k];

                if (v >= S_EXIT || sskip(s, k, v) != 0) continue;
                if (v > m) m = v;
            }
        }
        if (m > s->snum) return sbad(s, LT_SF_CROSS);
        if (h != S_NONE && m > s->send[h]) return sbad(s, LT_SF_CROSS);
        if (m > j + 1u) s->smrg[j] = (uint16_t)m;
    }
    return 1;
}

static int swalk(lt_kmod_t *s)
{
    uint32_t d = 0u;

    assert(s != NULL);
    assert(s->snum > 0u && s->snum <= LT_MAX_SSEG);

    for (uint32_t j = 0; j <= s->snum; j++) {
        while (d > 0u && cend(s, s->sstk[d - 1u]) == j) d--;
        if (j == s->snum) break;
        s->scni[j] = (uint16_t)((d > 0u) ? s->sstk[d - 1u] : S_NONE);
        for (uint32_t t = 0; t < 2u; t++) {
            uint32_t e = t ? s->smrg[j] : s->send[j];

            if (e == 0u) continue;
            if (d > 0u && e > cend(s, s->sstk[d - 1u]))
                return sbad(s, LT_SF_CROSS);
            if (d >= LT_MAX_SNEST) return sbad(s, LT_SF_DEEP);
            s->sstk[d++] = (uint16_t)(2u * j + t);
        }
        s->scid[j] = (uint16_t)((d > 0u) ? s->sstk[d - 1u] : S_NONE);
    }
    return (d == 0u) ? 1 : sbad(s, LT_SF_CROSS);
}

static int slegal(lt_kmod_t *s)
{
    assert(s != NULL);
    assert(s->snum > 0u && s->snum <= LT_MAX_SSEG);

    for (uint32_t j = 0; j < s->snum; j++) {
        uint32_t c = s->scid[j], h = s->sinl[j];

        for (uint32_t t = 0; t < 2u; t++) {
            uint32_t y = t ? s->sfb[j] : s->sfa[j], n;

            if (y >= S_EXIT) continue;
            if (c != S_NONE && y == cend(s, c)) continue;
            if (h != S_NONE && (y == h || y == s->send[h])) continue;
            n = (y < s->snum) ? s->scni[y] : S_NONE;
            if (y > j && n == c) continue;
            return sbad(s, LT_SF_EDGE);
        }
    }
    return 1;
}

static int flowok(lt_kmod_t *s, const lt_blk_t *b)
{
    assert(s != NULL && b != NULL);
    assert(s->nseg > 0u);

    if (s->nbar != 0u)  return sbad(s, LT_SF_BAR);
    if (s->nlane != 0u) return sbad(s, LT_SF_LANE);
    if (s->nseg >= LT_MAX_SSEG) return sbad(s, LT_SF_DEEP);
    ssucc(s, b);
    if (s->sfwhy != 0u || !spack(s)) return 0;
    scomp(s);
    return sspan(s) && smrgs(s) && swalk(s) && slegal(s);
}

/* ---- Front matter ---- */

static void ids(lt_kmod_t *s)
{
    s->main = nid(s);
    s->glsl = nid(s);
    if (s->sr & SR_LID)  s->lidv  = nid(s);
    if (s->sr & SR_GID)  s->gidv  = nid(s);
    if (s->sr & SR_GSZ)  s->gszv  = nid(s);
    if (s->sr & SR_LANE) s->lanev = nid(s);
    if (s->sr & SR_LSZ)  s->lszc  = nid(s);
    if (s->flag & F_ARG) { s->argv = nid(s); s->argst = nid(s); s->argarr = nid(s); }
    if (s->flag & F_SH)  s->shv   = nid(s);
    if (s->nbar != 0u)   s->livev = nid(s);
}

static void caps(lt_kmod_t *s)
{
    uint32_t c = s->cap;

    if (s->need & (1u << LT_ST_U8))  c |= LT_SC_INT8;
    if (s->need & (1u << LT_ST_U16)) c |= LT_SC_INT16;
    if (s->need & (1u << LT_ST_U64)) c |= LT_SC_INT64;
    if (s->need & (1u << LT_ST_F16)) c |= LT_SC_F16;
    if (s->need & (1u << LT_ST_F64)) c |= LT_SC_F64;
    if (s->pneed & (1u << LT_ST_U8)) c |= LT_SC_SB8;
    if (s->pneed & ((1u << LT_ST_U16) | (1u << LT_ST_F16))) c |= LT_SC_SB16;
    s->cap = c;

    for (uint32_t i = 0; i < 4u; i++)
        if (s->rmw[i] == (uint8_t)(1u << LT_RM_RTZ)) c |= LT_SC_RTZ;
    s->cap = c;

    ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_SHADER);
    if (c & LT_SC_RTZ)
        ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_ROUNDINGMODERTZ);
    ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_PHYSICALSTORAGEBUFFERADDRESSES);
    if (c & LT_SC_INT8)   ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_INT8);
    if (c & LT_SC_INT16)  ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_INT16);
    if (c & LT_SC_INT64)  ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_INT64);
    if (c & LT_SC_F16)    ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_FLOAT16);
    if (c & LT_SC_F64)    ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_FLOAT64);
    if (c & LT_SC_ATOM64) ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_INT64ATOMICS);
    if (c & LT_SC_SUBGRP) ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_GROUPNONUNIFORM);
    if (c & LT_SC_VOTE)
        ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_GROUPNONUNIFORMVOTE);
    if (c & LT_SC_BALLOT)
        ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_GROUPNONUNIFORMBALLOT);
    if (c & LT_SC_SHUF)
        ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_GROUPNONUNIFORMSHUFFLE);
    if (c & LT_SC_ARITH)
        ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_GROUPNONUNIFORMARITHMETIC);
    if (c & LT_SC_SB8)
        ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_STORAGEBUFFER8BITACCESS);
    if (c & LT_SC_SB16)
        ins1(s, LT_SO_CAPABILITY, LT_SV_CAPABILITY_STORAGEBUFFER16BITACCESS);
}

static void front(lt_kmod_t *s, const uint32_t *lsz)
{
    uint32_t face[8];
    uint32_t nf = 0u;

    caps(s);
    hd(s, LT_SO_EXTINSTIMPORT, 2u + slen("GLSL.std.450"));
    wr(s, s->glsl);
    str(s, "GLSL.std.450");
    ins2(s, LT_SO_MEMORYMODEL, LT_SV_ADDRESSINGMODEL_PHYSICALSTORAGEBUFFER64,
         LT_SV_MEMORYMODEL_GLSL450);

    if (s->sr & SR_LID)  face[nf++] = s->lidv;
    if (s->sr & SR_GID)  face[nf++] = s->gidv;
    if (s->sr & SR_GSZ)  face[nf++] = s->gszv;
    if (s->sr & SR_LANE) face[nf++] = s->lanev;
    if (s->flag & F_ARG) face[nf++] = s->argv;
    if (s->flag & F_SH)  face[nf++] = s->shv;
    if (s->nbar != 0u)   face[nf++] = s->livev;

    hd(s, LT_SO_ENTRYPOINT, 3u + slen("main") + nf);
    wr(s, LT_SV_EXECUTIONMODEL_GLCOMPUTE);
    wr(s, s->main);
    str(s, "main");
    for (uint32_t i = 0; i < nf; i++) wr(s, face[i]);

    hd(s, LT_SO_EXECUTIONMODE, 6u);
    wr(s, s->main);
    wr(s, LT_SV_EXECUTIONMODE_LOCALSIZE);
    wr(s, lsz[0]); wr(s, lsz[1]); wr(s, lsz[2]);

    for (uint32_t i = 1u; i < 4u; i++) {
        if (s->rmw[i] != (uint8_t)(1u << LT_RM_RTZ)) continue;
        hd(s, LT_SO_EXECUTIONMODE, 4u);
        wr(s, s->main);
        wr(s, LT_SV_EXECUTIONMODE_ROUNDINGMODERTZ);
        wr(s, 8u << i);
    }
}

static void deco(lt_kmod_t *s)
{
    if (s->sr & SR_LID)
        ins3(s, LT_SO_DECORATE, s->lidv, LT_SV_DECORATION_BUILTIN,
             LT_SV_BUILTIN_LOCALINVOCATIONID);
    if (s->sr & SR_LSZ)
        ins3(s, LT_SO_DECORATE, s->lszc, LT_SV_DECORATION_BUILTIN,
             LT_SV_BUILTIN_WORKGROUPSIZE);
    if (s->sr & SR_GID)
        ins3(s, LT_SO_DECORATE, s->gidv, LT_SV_DECORATION_BUILTIN,
             LT_SV_BUILTIN_WORKGROUPID);
    if (s->sr & SR_GSZ)
        ins3(s, LT_SO_DECORATE, s->gszv, LT_SV_DECORATION_BUILTIN,
             LT_SV_BUILTIN_NUMWORKGROUPS);
    if (s->sr & SR_LANE)
        ins3(s, LT_SO_DECORATE, s->lanev, LT_SV_DECORATION_BUILTIN,
             LT_SV_BUILTIN_SUBGROUPLOCALINVOCATIONID);
    if (s->flag & F_ARG) {
        ins2(s, LT_SO_DECORATE, s->argst, LT_SV_DECORATION_BLOCK);
        ins4(s, LT_SO_MEMBERDECORATE, s->argst, 0u, LT_SV_DECORATION_OFFSET, 0u);
        ins3(s, LT_SO_DECORATE, s->argarr, LT_SV_DECORATION_ARRAYSTRIDE, 8u);
        ins3(s, LT_SO_DECORATE, s->argv, LT_SV_DECORATION_DESCRIPTORSET, 0u);
        ins3(s, LT_SO_DECORATE, s->argv, LT_SV_DECORATION_BINDING, 0u);
    }
}

/* ---- Types and constants ---- */

static uint32_t step2(uint32_t k)
{
    if (k == (uint32_t)LT_ST_F16) return 14u;
    if (k == (uint32_t)LT_ST_F64) return 1022u;
    return 126u;
}

static uint32_t sub2(uint32_t k)
{
    if (k == (uint32_t)LT_ST_F16) return 11u;
    if (k == (uint32_t)LT_ST_F64) return 53u;
    return 24u;
}

static uint64_t p2b(uint32_t k, uint32_t e)
{
    if (k == (uint32_t)LT_ST_F16) return (uint64_t)(e + 15u) << 10;
    if (k == (uint32_t)LT_ST_F64) return (uint64_t)(e + 1023u) << 52;
    return (uint64_t)(e + 127u) << 23;
}

static uint32_t kbits(lt_kmod_t *s, uint32_t k, uint64_t v)
{
    uint32_t r = nid(s);
    uint32_t w = kw(k);

    if (w == 64u) {
        hd(s, LT_SO_CONSTANT, 5u); wr(s, s->tid[k]); wr(s, r);
        wr(s, (uint32_t)v); wr(s, (uint32_t)(v >> 32));
    } else {
        uint32_t m = (w >= 32u) ? 0xFFFFFFFFu : ((1u << w) - 1u);

        hd(s, LT_SO_CONSTANT, 4u); wr(s, s->tid[k]); wr(s, r);
        wr(s, (uint32_t)v & m);
    }
    return r;
}

static uint32_t kbool(lt_kmod_t *s, int v)
{
    uint32_t r = nid(s);

    hd(s, v ? LT_SO_CONSTANTTRUE : LT_SO_CONSTANTFALSE, 3u);
    wr(s, s->tid[LT_ST_BOOL]); wr(s, r);
    return r;
}

static uint32_t k32(lt_kmod_t *s, uint32_t v)
{
    return kbits(s, (uint32_t)LT_ST_U32, v);
}

static void types(lt_kmod_t *s)
{
    s->tvoid = nid(s);
    ins1(s, LT_SO_TYPEVOID, s->tvoid);
    s->tfn = nid(s);
    ins2(s, LT_SO_TYPEFUNCTION, s->tfn, s->tvoid);

    for (uint32_t k = 0; k < (uint32_t)LT_ST_COUNT; k++) {
        uint32_t w = kw(k);

        if ((s->need & (1u << k)) == 0u) continue;
        s->tid[k] = nid(s);
        if (k == (uint32_t)LT_ST_BOOL) ins1(s, LT_SO_TYPEBOOL, s->tid[k]);
        else if (kf(k))                ins2(s, LT_SO_TYPEFLOAT, s->tid[k], w);
        else                           ins3(s, LT_SO_TYPEINT, s->tid[k], w, 0u);

        s->fpt[k] = nid(s);
        ins3(s, LT_SO_TYPEPOINTER, s->fpt[k], LT_SV_STORAGECLASS_FUNCTION,
             s->tid[k]);
        if (s->pneed & (1u << k)) {
            s->ppt[k] = nid(s);
            ins3(s, LT_SO_TYPEPOINTER, s->ppt[k],
                 LT_SV_STORAGECLASS_PHYSICALSTORAGEBUFFER, s->tid[k]);
        }
        if (s->xneed & (1u << k)) {
            s->xid[k] = nid(s);
            ins3(s, LT_SO_TYPESTRUCT, s->xid[k], s->tid[k], s->tid[k]);
        }
        if ((s->fneed & (1u << k)) != 0u && s->tid[LT_ST_U32] != 0u) {
            s->fsid[k] = nid(s);
            ins3(s, LT_SO_TYPESTRUCT, s->fsid[k], s->tid[k],
                 s->tid[LT_ST_U32]);
        }
        if (k == (uint32_t)LT_ST_BOOL) {
            s->zid[k] = kbool(s, 0);
            s->oid[k] = kbool(s, 1);
        } else {
            s->zid[k] = kbits(s, k, 0u);
            s->oid[k] = kbits(s, k, one(k));
        }
        if (kf(k) && (s->flag & (F_FTZ | F_LDX | F_FRX)) != 0u)
            s->mid[k] = kbits(s, k, minn(k));
        if (kf(k) && (s->flag & (F_LDX | F_FRX)) != 0u) {
            s->ksc[k] = kbits(s, k, p2b(k, sub2(k)));
        }
        if (kf(k)) s->qnid[k] = kbits(s, k, qnb(k));
        else if (k != (uint32_t)LT_ST_BOOL)
            s->wmid[k] = kbits(s, k, (uint64_t)(kw(k) - 1u));
    }
}

static void var(lt_kmod_t *s, uint32_t id, uint32_t pt, uint32_t sc)
{
    hd(s, LT_SO_VARIABLE, 4u); wr(s, pt); wr(s, id); wr(s, sc);
}

static void builtin(lt_kmod_t *s, const uint32_t *lsz)
{
    uint32_t u32 = s->tid[LT_ST_U32];

    if (s->flag & F_V3) {
        s->tv3 = nid(s);
        ins3(s, LT_SO_TYPEVECTOR, s->tv3, u32, 3u);
        for (uint32_t c = 0; c < 3u; c++) s->kix[c] = k32(s, c);
    }
    if (s->flag & F_BAL) {
        s->tu4 = nid(s);
        ins3(s, LT_SO_TYPEVECTOR, s->tu4, u32, 4u);
    }
    if (s->sr & (SR_LID | SR_GID | SR_GSZ)) {
        s->pv3 = nid(s);
        ins3(s, LT_SO_TYPEPOINTER, s->pv3, LT_SV_STORAGECLASS_INPUT, s->tv3);
    }
    if (s->sr & (SR_LID | SR_GID | SR_GSZ | SR_LANE)) {
        s->pi32 = nid(s);
        ins3(s, LT_SO_TYPEPOINTER, s->pi32, LT_SV_STORAGECLASS_INPUT, u32);
    }
    if (s->sr & SR_LSZ) {
        uint32_t x = k32(s, lsz[0]), y = k32(s, lsz[1]), z = k32(s, lsz[2]);

        hd(s, LT_SO_CONSTANTCOMPOSITE, 6u);
        wr(s, s->tv3); wr(s, s->lszc); wr(s, x); wr(s, y); wr(s, z);
    }
    if (s->sr & SR_LID)  var(s, s->lidv,  s->pv3,  LT_SV_STORAGECLASS_INPUT);
    if (s->sr & SR_GID)  var(s, s->gidv,  s->pv3,  LT_SV_STORAGECLASS_INPUT);
    if (s->sr & SR_GSZ)  var(s, s->gszv,  s->pv3,  LT_SV_STORAGECLASS_INPUT);
    if (s->sr & SR_LANE) var(s, s->lanev, s->pi32, LT_SV_STORAGECLASS_INPUT);
}

static void memory(lt_kmod_t *s, const lt_blk_t *b, const uint32_t *lsz)
{
    uint32_t u32 = s->tid[LT_ST_U32];

    if (s->flag & F_ARG) {
        uint32_t k = k32(s, LT_MAX_SARG), p = nid(s);

        ins3(s, LT_SO_TYPEARRAY, s->argarr, s->tid[LT_ST_U64], k);
        ins2(s, LT_SO_TYPESTRUCT, s->argst, s->argarr);
        ins3(s, LT_SO_TYPEPOINTER, p, LT_SV_STORAGECLASS_STORAGEBUFFER, s->argst);
        s->argep = nid(s);
        ins3(s, LT_SO_TYPEPOINTER, s->argep, LT_SV_STORAGECLASS_STORAGEBUFFER,
             s->tid[LT_ST_U64]);
        var(s, s->argv, p, LT_SV_STORAGECLASS_STORAGEBUFFER);
    }
    if ((s->flag & F_SH) || s->nbar != 0u) {
        s->pw32 = nid(s);
        ins3(s, LT_SO_TYPEPOINTER, s->pw32, LT_SV_STORAGECLASS_WORKGROUP, u32);
    }
    if (s->flag & F_SH) {
        uint32_t n = (b->smem < 4u) ? 1u : b->smem / 4u;
        uint32_t k = k32(s, n), arr = nid(s), p = nid(s);

        ins3(s, LT_SO_TYPEARRAY, arr, u32, k);
        ins3(s, LT_SO_TYPEPOINTER, p, LT_SV_STORAGECLASS_WORKGROUP, arr);
        var(s, s->shv, p, LT_SV_STORAGECLASS_WORKGROUP);
    }
    if (s->flag & F_LM) {
        uint32_t n = (b->lmem < 4u) ? 1u : b->lmem / 4u;
        uint32_t k = k32(s, n), arr = nid(s);

        ins3(s, LT_SO_TYPEARRAY, arr, u32, k);
        s->lmp = nid(s);
        ins3(s, LT_SO_TYPEPOINTER, s->lmp, LT_SV_STORAGECLASS_FUNCTION, arr);
        s->lmz = nid(s);
        ins2(s, LT_SO_CONSTANTNULL, arr, s->lmz);
    }
    if (s->nbar != 0u) {
        var(s, s->livev, s->pw32, LT_SV_STORAGECLASS_WORKGROUP);
        s->kn = k32(s, lsz[0] * lsz[1] * lsz[2]);
    }
    if ((s->flag & F_LANE) && s->kn == 0u)
        s->kn = k32(s, lsz[0] * lsz[1] * lsz[2]);
}

static void kcvt(lt_kmod_t *s, const lt_blk_t *b)
{
    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];
        uint32_t        st, w, e, fk, dk;
        int             sg;

        if (n->op != (uint8_t)LT_IR_CVT) continue;
        st = LT_CSTY(n->imm);
        if (lt_itcls(st) != LT_TC_FLOAT) continue;
        if (lt_itcls(n->ty) == LT_TC_FLOAT) continue;
        if (half(st)) st = (uint32_t)LT_IT_F32;
        w  = lt_itbits(n->ty);
        dk = key(n->ty);
        if (w == 0u || dk >= (uint32_t)LT_ST_COUNT || s->tid[dk] == 0u)
            continue;
        sg = (lt_itcls(n->ty) == LT_TC_SINT);
        e  = (sg ? 4u : 0u) + wix(w);
        fk = (lt_itbits(st) == 64u) ? 1u : 0u;
        if (s->tid[key(st)] == 0u) continue;

        if (s->cihi[e] == 0u) {
            uint64_t sb = 1ull << (w - 1u);

            s->cilo[e] = kbits(s, dk, sg ? ~(sb - 1ull) : 0ull);
            s->cihi[e] = kbits(s, dk, sg ? (sb - 1ull)
                                         : ((w >= 64u) ? ~0ull
                                            : ((1ull << w) - 1ull)));
        }
        if (s->cfhi[fk][e] == 0u) {
            double lo = sg ? -ldexp(1.0, (int)w - 1) : 0.0;
            double hi = ldexp(1.0, sg ? (int)w - 1 : (int)w);

            s->cflo[fk][e] = kbits(s, key(st), fbits(lo, (int)fk));
            s->cfhi[fk][e] = kbits(s, key(st), fbits(hi, (int)fk));
        }
    }
}

static void kbits2(lt_kmod_t *s)
{
    static const uint32_t PM[12] = {
        2u, 3u, 4u, 7u, 8u, 12u, 13u, 15u, 16u, 24u, 0x80u, 0xFFu
    };

    assert(s != NULL);
    assert(s->tid[LT_ST_U32] != 0u);

    if (s->flag & F_BIT) {
        if (s->khi == 0u) s->khi = k32(s, 32u);
        for (uint32_t k = 0; k < (uint32_t)LT_ST_COUNT; k++)
            if (s->bneed & (1u << k)) s->kws[k] = k32(s, kw(k));
    }
    for (uint32_t k = 0; k < (uint32_t)LT_ST_COUNT; k++) {
        uint32_t st = step2(k);

        if (!kf(k) || (s->flag & (F_LDX | F_FRX)) == 0u) continue;
        if (s->tid[k] == 0u) continue;
        s->kse[k] = k32(s, sub2(k));
        if ((s->lneed & (1u << k)) == 0u) continue;
        s->kldx[k][0] = k32(s, st);
        s->kldx[k][1] = k32(s, 0u - st);
        s->kldx[k][2] = k32(s, 3u * st);
        s->kldx[k][3] = k32(s, 0u - 3u * st);
    }
    if (s->flag & F_PRM)
        for (uint32_t i = 0; i < 12u; i++) s->kpm[i] = k32(s, PM[i]);
}

static void ksemk(lt_kmod_t *s)
{
    uint32_t m = LT_SV_MEMORYSEMANTICS_UNIFORMMEMORY
               | LT_SV_MEMORYSEMANTICS_WORKGROUPMEMORY;

    assert(s != NULL);
    assert((s->flag & F_SYNC) != 0u);

    s->ksem[LT_MO_WEAK]    = k32(s, LT_SV_MEMORYSEMANTICS_RELAXED);
    s->ksem[LT_MO_RELAXED] = s->ksem[LT_MO_WEAK];
    s->ksem[LT_MO_ACQUIRE] = k32(s, LT_SV_MEMORYSEMANTICS_ACQUIRE | m);
    s->ksem[LT_MO_RELEASE] = k32(s, LT_SV_MEMORYSEMANTICS_RELEASE | m);
    s->ksem[LT_MO_ACQREL]  = k32(s, LT_SV_MEMORYSEMANTICS_ACQUIRERELEASE | m);
    s->ksem[LT_MO_SC]      =
        k32(s, LT_SV_MEMORYSEMANTICS_SEQUENTIALLYCONSISTENT | m);
}

static void kpool(lt_kmod_t *s)
{
    assert(s != NULL);
    assert(s->nkp <= LT_MAX_SPOOL);

    for (uint32_t i = 0; i < s->nkp; i++) {
        uint32_t k = s->kpk[i];

        s->kpid[i] = (k < (uint32_t)LT_ST_COUNT && s->tid[k] != 0u)
                   ? kbits(s, k, s->kpv[i]) : 0u;
    }
}

static void konst(lt_kmod_t *s, const lt_blk_t *b)
{
    for (uint32_t j = 0; j < s->nseg; j++) s->skid[j] = k32(s, j);
    s->kdone = k32(s, S_DONE);

    if (s->flag & F_SYNC) {
        s->kscd  = k32(s, LT_SV_SCOPE_DEVICE);
        s->kscw  = k32(s, LT_SV_SCOPE_WORKGROUP);
        s->ksemb = k32(s, LT_SV_MEMORYSEMANTICS_ACQUIRERELEASE
                          | LT_SV_MEMORYSEMANTICS_WORKGROUPMEMORY);
        s->kscx  = k32(s, LT_SV_SCOPE_CROSSDEVICE);
        ksemk(s);
    }
    if (s->flag & F_WAVE) s->kscs = k32(s, LT_SV_SCOPE_SUBGROUP);
    if (s->flag & F_BAL) s->khi = k32(s, 32u);
    if (s->flag & F_CLZ) s->k31 = k32(s, 31u);
    kbits2(s);
    kpool(s);
    if (s->flag & F_MEM) s->ksh2 = kbits(s, (uint32_t)LT_ST_U64, 2u);
    if (s->flag & F_STK) s->kstk = k32(s, b->lmem);
    if (s->flag & F_AW) {
        s->kb3 = k32(s, 3u);
        s->kmb = k32(s, 0xFFu);
        s->kmh = k32(s, 0xFFFFu);
        if (s->khi == 0u) s->khi = k32(s, 32u);
        if (s->kb1 == 0u) s->kb1 = k32(s, 1u);
    }
    if (s->flag & F_MTX)
        for (uint32_t i = 0; i < 64u; i++) s->kmx[i] = k32(s, i);
    if (s->flag & F_BF) {
        s->kb16 = k32(s, 16u);
        s->kbbi = k32(s, 0x7FFFu);
        if (s->kb1 == 0u) s->kb1 = k32(s, 1u);
    }

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];
        uint32_t        k;

        if (n->op != (uint8_t)LT_IR_CONST) continue;
        k = key(n->ty);
        if (k >= (uint32_t)LT_ST_COUNT) {
            nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
            continue;
        }
        s->kid[i] = (k == (uint32_t)LT_ST_BOOL)
                  ? kbool(s, (n->imm & 1) != 0)
                  : kbits(s, k, (uint64_t)n->imm);
    }
    kcvt(s, b);
}

/* ---- Values ---- */

static uint32_t icast(lt_kmod_t *s, uint32_t id, uint32_t fk, int sg,
                      uint32_t tk)
{
    uint32_t fw = kw(fk), tw = kw(tk);

    if (s->tid[ku(fw)] == 0u || s->tid[ku(tw)] == 0u) {
        nohere(s, LT_W_NOTYPE, LT_EHOLE);
        return id;
    }
    /* per spirv 3.3.11 */
    if (kf(fk)) { fk = ku(fw); id = res1(s, LT_SO_BITCAST, s->tid[fk], id); }
    if (fw != tw)
        id = res1(s, sg ? LT_SO_SCONVERT : LT_SO_UCONVERT, s->tid[ku(tw)], id);
    if (kf(tk)) id = res1(s, LT_SO_BITCAST, s->tid[tk], id);
    return id;
}

static uint32_t cast(lt_kmod_t *s, uint32_t id, uint32_t ft, uint32_t tk)
{
    uint32_t fk = key(ft);
    int      sg = (lt_itcls(ft) == LT_TC_SINT);

    if (fk >= (uint32_t)LT_ST_COUNT || tk >= (uint32_t)LT_ST_COUNT) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(ft), 0u);
        return id;
    }
    if (fk == tk) return id;
    if (fk == (uint32_t)LT_ST_BOOL) {
        uint32_t ik = kf(tk) ? ku(kw(tk)) : tk;

        if (s->tid[ik] == 0u) {
            nohere(s, LT_W_NOTYPE, LT_EHOLE);
            return id;
        }
        id = res3(s, LT_SO_SELECT, s->tid[ik], id, s->oid[ik], s->zid[ik]);
        if (kf(tk)) id = res1(s, LT_SO_BITCAST, s->tid[tk], id);
        return id;
    }
    if (tk == (uint32_t)LT_ST_BOOL) {
        if (kf(fk)) {
            fk = ku(kw(fk));
            if (s->tid[fk] == 0u) {
                nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(ft), 0u);
                return id;
            }
            id = res1(s, LT_SO_BITCAST, s->tid[fk], id);
        }
        return res2(s, LT_SO_INOTEQUAL, s->tid[LT_ST_BOOL], id, s->zid[fk]);
    }
    return icast(s, id, fk, sg, tk);
}

static uint32_t use(lt_kmod_t *s, int32_t v, uint32_t want)
{
    uint32_t dt, id;

    if (want >= (uint32_t)LT_ST_COUNT) {
        nohere(s, LT_W_NOTYPE, LT_EHOLE);
        return 0u;
    }
    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL || s->vid[v] == 0u) {
        noval(s, v);
        return s->zid[want];
    }
    dt = s->dty[v];
    id = res1(s, LT_SO_LOAD, s->tid[key(dt)], s->vid[v]);
    return cast(s, id, dt, want);
}

static void def(lt_kmod_t *s, int32_t v, uint32_t id, uint32_t t)
{
    uint32_t k;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL || s->vid[v] == 0u) {
        noval(s, v);
        return;
    }
    k  = key(s->dty[v]);
    id = cast(s, id, t, k);
    if (s->nexec != 0u && k < (uint32_t)LT_ST_COUNT && s->tid[k] != 0u) {
        uint32_t e = res1(s, LT_SO_LOAD, s->tid[LT_ST_U32], s->exv);
        uint32_t c = res2(s, LT_SO_INOTEQUAL, s->tid[LT_ST_BOOL], e,
                          s->zid[LT_ST_U32]);
        uint32_t o = res1(s, LT_SO_LOAD, s->tid[k], s->vid[v]);

        id = res3(s, LT_SO_SELECT, s->tid[k], c, id, o);
    }
    ins2(s, LT_SO_STORE, s->vid[v], id);
}

/* ---- Arithmetic ---- */

static uint32_t aluop(uint32_t op)
{
    switch (op) {
    case LT_IR_IADD: return LT_SO_IADD;
    case LT_IR_ISUB: return LT_SO_ISUB;
    case LT_IR_IMUL: return LT_SO_IMUL;
    case LT_IR_BAND: return LT_SO_BITWISEAND;
    case LT_IR_BOR:  return LT_SO_BITWISEOR;
    case LT_IR_BXOR: return LT_SO_BITWISEXOR;
    case LT_IR_BSHL: return LT_SO_SHIFTLEFTLOGICAL;
    case LT_IR_BSHR: return LT_SO_SHIFTRIGHTLOGICAL;
    case LT_IR_BSAR: return LT_SO_SHIFTRIGHTARITHMETIC;
    default:         return 0u;
    }
}

static uint32_t logop(uint32_t op)
{
    switch (op) {
    case LT_IR_BAND: return LT_SO_LOGICALAND;
    case LT_IR_BOR:  return LT_SO_LOGICALOR;
    case LT_IR_BXOR: return LT_SO_LOGICALNOTEQUAL;
    default:         return 0u;
    }
}

static void alu(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k = ikey(n->ty);
    uint32_t opc = (k == (uint32_t)LT_ST_BOOL) ? logop(n->op) : aluop(n->op);
    uint32_t a, b, r;

    if (k >= (uint32_t)LT_ST_COUNT || opc == 0u || s->tid[k] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    a = use(s, n->a[1], k);
    b = use(s, n->a[2], k);
    if ((n->op == (uint8_t)LT_IR_BSHL || n->op == (uint8_t)LT_IR_BSHR
         || n->op == (uint8_t)LT_IR_BSAR) && s->wmid[k] != 0u)
        b = res2(s, LT_SO_BITWISEAND, s->tid[k], b, s->wmid[k]);
    r = res2(s, opc, s->tid[k], a, b);
    def(s, n->a[0], r, kty(k));
}

static void unop(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k = (n->op == (uint8_t)LT_IR_MOV) ? key(n->ty) : ikey(n->ty);
    uint32_t a, r;

    if (k >= (uint32_t)LT_ST_COUNT || s->tid[k] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    a = use(s, n->a[1], k);
    switch (n->op) {
    case LT_IR_MOV:  r = a; break;
    case LT_IR_INEG: r = res1(s, LT_SO_SNEGATE, s->tid[k], a); break;
    case LT_IR_BNOT:
        r = res1(s, (k == (uint32_t)LT_ST_BOOL) ? LT_SO_LOGICALNOT : LT_SO_NOT,
                 s->tid[k], a);
        break;
    default:
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    def(s, n->a[0], r, kty(k));
}

static void mulh(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k  = ikey(n->ty);
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    uint32_t a, b, x, r;

    if (k >= (uint32_t)LT_ST_COUNT || k == (uint32_t)LT_ST_BOOL
        || s->xid[k] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    a = use(s, n->a[1], k);
    b = use(s, n->a[2], k);
    x = res2(s, sg ? LT_SO_SMULEXTENDED : LT_SO_UMULEXTENDED, s->xid[k], a, b);
    r = res2(s, LT_SO_COMPOSITEEXTRACT, s->tid[k], x, 1u);
    def(s, n->a[0], r, kty(k));
}

static uint32_t pbyt(lt_kmod_t *s, uint32_t a, uint32_t b, uint32_t sel)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t bl  = s->tid[LT_ST_BOOL];
    uint32_t z   = s->zid[LT_ST_U32];
    uint32_t sg, ix, w, v, p;

    sg = res2(s, LT_SO_ISUB, u32, sel, s->kpm[4]);
    sg = res2(s, LT_SO_ULESSTHAN, bl, sg, s->kpm[2]);
    ix = res2(s, LT_SO_IMUL, u32, sel, s->kpm[0]);
    ix = res2(s, LT_SO_ISUB, u32, ix, s->kpm[7]);
    v  = res2(s, LT_SO_BITWISEAND, u32, sel, s->kpm[3]);
    ix = res3(s, LT_SO_SELECT, u32, sg, ix, v);
    p  = res2(s, LT_SO_UGREATERTHANEQUAL, bl, ix, s->kpm[2]);
    w  = res3(s, LT_SO_SELECT, u32, p, b, a);
    v  = res2(s, LT_SO_BITWISEAND, u32, ix, s->kpm[1]);
    v  = res2(s, LT_SO_IMUL, u32, v, s->kpm[4]);
    w  = res2(s, LT_SO_SHIFTRIGHTLOGICAL, u32, w, v);
    w  = res2(s, LT_SO_BITWISEAND, u32, w, s->kpm[11]);
    v  = res2(s, LT_SO_BITWISEAND, u32, w, s->kpm[10]);
    p  = res2(s, LT_SO_INOTEQUAL, bl, v, z);
    v  = res3(s, LT_SO_SELECT, u32, p, s->kpm[11], z);
    v  = res3(s, LT_SO_SELECT, u32, sg, v, w);
    p  = res2(s, LT_SO_IEQUAL, bl, sel, s->kpm[5]);
    v  = res3(s, LT_SO_SELECT, u32, p, z, v);
    p  = res2(s, LT_SO_UGREATERTHANEQUAL, bl, sel, s->kpm[6]);
    return res3(s, LT_SO_SELECT, u32, p, s->kpm[11], v);
}

static void prm(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t a, b, c, r = 0u;

    if (u32 == 0u || s->kpm[0] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    a = use(s, n->a[1], (uint32_t)LT_ST_U32);
    b = use(s, n->a[2], (uint32_t)LT_ST_U32);
    c = use(s, n->a[3], (uint32_t)LT_ST_U32);
    for (uint32_t k = 0; k < 4u; k++) {
        static const uint32_t SH[4] = { 0u, 4u, 8u, 9u };
        uint32_t sel = c;
        uint32_t v;

        if (k != 0u)
            sel = res2(s, LT_SO_SHIFTRIGHTLOGICAL, u32, c, s->kpm[SH[k]]);
        sel = res2(s, LT_SO_BITWISEAND, u32, sel, s->kpm[11]);
        v   = pbyt(s, a, b, sel);
        if (k != 0u)
            v = res2(s, LT_SO_SHIFTLEFTLOGICAL, u32, v, s->kpm[SH[k]]);
        r = (k == 0u) ? v : res2(s, LT_SO_BITWISEOR, u32, r, v);
    }
    def(s, n->a[0], r, (uint32_t)LT_IT_U32);
}

static void divmod(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k   = ikey(n->ty);
    int      sg  = (lt_itcls(n->ty) == LT_TC_SINT);
    int      rem = (n->op == (uint8_t)LT_IR_IREM);
    uint32_t bl  = s->tid[LT_ST_BOOL];
    uint32_t ty, a, b, d, q, z, m = 0u;

    if (k >= (uint32_t)LT_ST_COUNT || k == (uint32_t)LT_ST_BOOL
        || s->tid[k] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    ty = s->tid[k];
    a  = use(s, n->a[1], k);
    b  = use(s, n->a[2], k);
    z  = res2(s, LT_SO_IEQUAL, bl, b, s->zid[k]);
    d  = res3(s, LT_SO_SELECT, ty, z, s->oid[k], b);
    if (sg) {
        m = res2(s, LT_SO_IEQUAL, bl, b, res1(s, LT_SO_NOT, ty, s->zid[k]));
        d = res3(s, LT_SO_SELECT, ty, m, s->oid[k], d);
    }
    if (!rem) q = res2(s, sg ? LT_SO_SDIV : LT_SO_UDIV, ty, a, d);
    else      q = res2(s, sg ? LT_SO_SREM : LT_SO_UMOD, ty, a, d);
    if (sg)
        q = res3(s, LT_SO_SELECT, ty, m,
                 rem ? s->zid[k] : res2(s, LT_SO_ISUB, ty, s->zid[k], a), q);
    q = res3(s, LT_SO_SELECT, ty, z, s->zid[k], q);
    def(s, n->a[0], q, kty(k));
}

static void minmax(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k  = ikey(n->ty);
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    int      mn = (n->op == (uint8_t)LT_IR_IMIN);
    uint32_t in = mn ? (sg ? LT_SG_SMIN : LT_SG_UMIN)
                     : (sg ? LT_SG_SMAX : LT_SG_UMAX);
    uint32_t a, b, r;

    if (k >= (uint32_t)LT_ST_COUNT || k == (uint32_t)LT_ST_BOOL
        || s->tid[k] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    a = use(s, n->a[1], k);
    b = use(s, n->a[2], k);
    r = ext2(s, in, s->tid[k], a, b);
    def(s, n->a[0], r, kty(k));
}

static void pick(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k = key(n->ty);
    uint32_t p, a, b, r;

    if (k >= (uint32_t)LT_ST_COUNT) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    p = use(s, n->a[3], (uint32_t)LT_ST_BOOL);
    a = use(s, n->a[1], k);
    b = use(s, n->a[2], k);
    r = res3(s, LT_SO_SELECT, s->tid[k], p, a, b);
    def(s, n->a[0], r, n->ty);
}

static uint32_t half64(lt_kmod_t *s, uint32_t a, int hi)
{
    uint32_t u32 = s->tid[LT_ST_U32];

    assert(s != NULL);
    assert(s->khi != 0u);

    if (hi) a = res2(s, LT_SO_SHIFTRIGHTLOGICAL, s->tid[LT_ST_U64], a, s->khi);
    return res1(s, LT_SO_UCONVERT, u32, a);
}

static uint32_t popc(lt_kmod_t *s, uint32_t a, uint32_t k)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t r;

    if (kw(k) == 64u) {
        uint32_t l = res1(s, LT_SO_BITCOUNT, u32, half64(s, a, 0));
        uint32_t h = res1(s, LT_SO_BITCOUNT, u32, half64(s, a, 1));

        return res2(s, LT_SO_IADD, u32, l, h);
    }
    r = (kw(k) == 32u) ? a : res1(s, LT_SO_UCONVERT, u32, a);
    return res1(s, LT_SO_BITCOUNT, u32, r);
}

static uint32_t brev(lt_kmod_t *s, uint32_t a, uint32_t k)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t u64 = s->tid[LT_ST_U64];
    uint32_t r, sh;

    if (kw(k) == 64u) {
        uint32_t l = res1(s, LT_SO_BITREVERSE, u32, half64(s, a, 0));
        uint32_t h = res1(s, LT_SO_BITREVERSE, u32, half64(s, a, 1));

        l = res1(s, LT_SO_UCONVERT, u64, l);
        l = res2(s, LT_SO_SHIFTLEFTLOGICAL, u64, l, s->khi);
        h = res1(s, LT_SO_UCONVERT, u64, h);
        return res2(s, LT_SO_BITWISEOR, u64, l, h);
    }
    r = (kw(k) == 32u) ? a : res1(s, LT_SO_UCONVERT, u32, a);
    r = res1(s, LT_SO_BITREVERSE, u32, r);
    if (kw(k) == 32u) return r;
    sh = res2(s, LT_SO_ISUB, u32, s->khi, s->kws[k]);
    return res2(s, LT_SO_SHIFTRIGHTLOGICAL, u32, r, sh);
}

static uint32_t clz(lt_kmod_t *s, uint32_t a, uint32_t k)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t bl  = s->tid[LT_ST_BOOL];
    uint32_t z0  = s->zid[LT_ST_U32];
    uint32_t x, m, c, z;

    if (kw(k) == 64u) {
        uint32_t l = half64(s, a, 0);
        uint32_t h = half64(s, a, 1);
        uint32_t e = res2(s, LT_SO_IEQUAL, bl, h, z0);

        x = res3(s, LT_SO_SELECT, u32, e, l, h);
        m = ext1(s, LT_SG_FINDUMSB, u32, x);
        c = res2(s, LT_SO_ISUB, u32, s->k31, m);
        c = res2(s, LT_SO_IADD, u32, c,
                 res3(s, LT_SO_SELECT, u32, e, s->khi, z0));
        z = res2(s, LT_SO_IEQUAL, bl, x, z0);
        return res3(s, LT_SO_SELECT, u32, z, s->kws[k], c);
    }
    x = (kw(k) == 32u) ? a : res1(s, LT_SO_UCONVERT, u32, a);
    m = ext1(s, LT_SG_FINDUMSB, u32, x);
    c = res2(s, LT_SO_ISUB, u32, s->k31, m);
    z = res2(s, LT_SO_IEQUAL, bl, x, z0);
    c = res3(s, LT_SO_SELECT, u32, z, s->khi, c);
    if (kw(k) == 32u) return c;
    return res2(s, LT_SO_ISUB, u32, c,
                res2(s, LT_SO_ISUB, u32, s->khi, s->kws[k]));
}

static void bits(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k = ikey(n->ty);
    uint32_t a, r;

    if (k >= (uint32_t)LT_ST_COUNT || k == (uint32_t)LT_ST_BOOL
        || s->tid[LT_ST_U32] == 0u || s->kws[k] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    if (kw(k) == 64u && s->tid[LT_ST_U64] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    a = use(s, n->a[1], k);
    switch (n->op) {
    case LT_IR_BPOPC: r = popc(s, a, k); break;
    case LT_IR_BBREV: r = brev(s, a, k); break;
    case LT_IR_BCLZ:  r = clz(s, a, k);  break;
    default:
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (n->op == (uint8_t)LT_IR_BBREV && kw(k) == 64u)
        def(s, n->a[0], r, kty(k));
    else
        def(s, n->a[0], r, (uint32_t)LT_IT_U32);
}

static uint32_t bfup(lt_kmod_t *s, uint32_t id)
{
    uint32_t u32 = s->tid[LT_ST_U32];

    assert(s != NULL);

    id = res1(s, LT_SO_UCONVERT, u32, id);
    id = res2(s, LT_SO_SHIFTLEFTLOGICAL, u32, id, s->kb16);
    assert(s->tid[LT_ST_F32] != 0u);
    return res1(s, LT_SO_BITCAST, s->tid[LT_ST_F32], id);
}

static uint32_t bfdn(lt_kmod_t *s, uint32_t id)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t x, t;

    assert(s != NULL);
    assert(s->tid[LT_ST_U16] != 0u);

    x = res1(s, LT_SO_BITCAST, u32, id);
    t = res2(s, LT_SO_SHIFTRIGHTLOGICAL, u32, x, s->kb16);
    t = res2(s, LT_SO_BITWISEAND, u32, t, s->kb1);
    x = res2(s, LT_SO_IADD, u32, x, s->kbbi);
    x = res2(s, LT_SO_IADD, u32, x, t);
    x = res2(s, LT_SO_SHIFTRIGHTLOGICAL, u32, x, s->kb16);
    return res1(s, LT_SO_UCONVERT, s->tid[LT_ST_U16], x);
}

static uint32_t fget(lt_kmod_t *s, const lt_bin_t *n, uint32_t i, uint32_t k)
{
    assert(s != NULL && n != NULL);

    if (!bf(n->ty)) return use(s, n->a[i], k);
    return bfup(s, use(s, n->a[i], (uint32_t)LT_ST_U16));
}

static void fput(lt_kmod_t *s, const lt_bin_t *n, uint32_t r)
{
    assert(s != NULL && n != NULL);

    if (bf(n->ty)) r = bfdn(s, r);
    def(s, n->a[0], r, n->ty);
}

static uint32_t fext(uint32_t op)
{
    switch (op) {
    case LT_IR_FABS:   return LT_SG_FABS;
    case LT_IR_FSQRT:  return LT_SG_SQRT;
    /* per glsl450 Log2 */
    case LT_IR_FLOG2:  return LT_SG_LOG2;
    case LT_IR_FEXP2:  return LT_SG_EXP2;
    case LT_IR_FSIN:   return LT_SG_SIN;
    case LT_IR_FCOS:   return LT_SG_COS;
    case LT_IR_FTANH:  return LT_SG_TANH;
    case LT_IR_FFLOOR: return LT_SG_FLOOR;
    case LT_IR_FCEIL:  return LT_SG_CEIL;
    case LT_IR_FROUND: return LT_SG_ROUNDEVEN;
    case LT_IR_FTRUNC: return LT_SG_TRUNC;
    default:           return 0u;
    }
}

static int narrx(uint32_t op)
{
    return op == (uint32_t)LT_IR_FLOG2 || op == (uint32_t)LT_IR_FEXP2
        || op == (uint32_t)LT_IR_FSIN  || op == (uint32_t)LT_IR_FCOS
        || op == (uint32_t)LT_IR_FTANH;
}

static uint32_t qn(lt_kmod_t *s, uint32_t k, uint32_t r)
{
    uint32_t c;

    if (s->qnid[k] == 0u) return r;
    c = res1(s, LT_SO_ISNAN, s->tid[LT_ST_BOOL], r);
    return res3(s, LT_SO_SELECT, s->tid[k], c, s->qnid[k], r);
}

static void fmm(lt_kmod_t *s, const lt_bin_t *n, uint32_t k, uint32_t a)
{
    uint32_t bl = s->tid[LT_ST_BOOL];
    uint32_t b  = fget(s, n, 2u, k);
    uint32_t u  = res1(s, LT_SO_ISNAN, bl, a);
    uint32_t c  = res1(s, LT_SO_ISNAN, bl, b);
    uint32_t l, r;

    u = res2(s, LT_SO_LOGICALOR, bl, u, c);
    l = res2(s, (n->op == (uint8_t)LT_IR_FMIN) ? LT_SO_FORDLESSTHAN
                                               : LT_SO_FORDGREATERTHAN,
             bl, a, b);
    r = res3(s, LT_SO_SELECT, s->tid[k], l, a, b);
    if (s->qnid[k] != 0u)
        r = res3(s, LT_SO_SELECT, s->tid[k], u, s->qnid[k], r);
    fput(s, n, r);
}

static uint32_t okey(lt_kmod_t *s, uint32_t uk, uint32_t x)
{
    uint32_t bl = s->tid[LT_ST_BOOL];
    uint32_t ty = s->tid[uk];
    uint32_t sb = kget(s, uk, sgnb(uk));
    uint32_t g, o, v;

    assert(s != NULL);
    assert(uk < (uint32_t)LT_ST_COUNT);

    g = res2(s, LT_SO_BITWISEAND, ty, x, sb);
    g = res2(s, LT_SO_INOTEQUAL, bl, g, s->zid[uk]);
    o = res1(s, LT_SO_NOT, ty, x);
    v = res2(s, LT_SO_BITWISEOR, ty, x, sb);
    return res3(s, LT_SO_SELECT, ty, g, o, v);
}

static uint32_t issn(lt_kmod_t *s, uint32_t uk, uint32_t x, uint32_t nan,
                     uint32_t qb)
{
    uint32_t bl = s->tid[LT_ST_BOOL];
    uint32_t v;

    assert(s != NULL);
    assert(uk < (uint32_t)LT_ST_COUNT);

    v = res2(s, LT_SO_BITWISEAND, s->tid[uk], x, qb);
    v = res2(s, LT_SO_IEQUAL, bl, v, s->zid[uk]);
    return res2(s, LT_SO_LOGICALAND, bl, nan, v);
}

static void fnum(lt_kmod_t *s, const lt_bin_t *n, uint32_t k, uint32_t a)
{
    uint32_t bl = s->tid[LT_ST_BOOL];
    uint32_t ty = s->tid[k];
    uint32_t uk = ku(kw(k));
    uint32_t qb = kget(s, uk, 1ull << (mbits(kty(k)) - 1u));
    int      mn = (n->op == (uint8_t)LT_IR_FMINNUM);
    uint32_t b, xa, xb, na, nb, u, r;

    assert(s != NULL && n != NULL);
    assert(n->na == 3u);

    if (qb == 0u || s->qnid[k] == 0u || s->tid[uk] == 0u
        || kget(s, uk, sgnb(uk)) == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    b  = fget(s, n, 2u, k);
    xa = res1(s, LT_SO_BITCAST, s->tid[uk], a);
    xb = res1(s, LT_SO_BITCAST, s->tid[uk], b);
    na = res1(s, LT_SO_ISNAN, bl, a);
    nb = res1(s, LT_SO_ISNAN, bl, b);
    u  = res2(s, mn ? LT_SO_ULESSTHAN : LT_SO_UGREATERTHAN, bl,
              okey(s, uk, xa), okey(s, uk, xb));
    r  = res3(s, LT_SO_SELECT, ty, u, a, b);
    r  = res3(s, LT_SO_SELECT, ty, na, b, r);
    r  = res3(s, LT_SO_SELECT, ty, nb, a, r);
    u  = res2(s, LT_SO_LOGICALAND, bl, na, nb);
    u  = res2(s, LT_SO_LOGICALOR, bl, u, issn(s, uk, xa, na, qb));
    u  = res2(s, LT_SO_LOGICALOR, bl, u, issn(s, uk, xb, nb, qb));
    fput(s, n, res3(s, LT_SO_SELECT, ty, u, s->qnid[k], r));
}

static uint32_t fcix(lt_kmod_t *s, uint32_t uk, uint32_t mb, uint32_t x)
{
    uint32_t bl  = s->tid[LT_ST_BOOL];
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t ty  = s->tid[uk];
    uint64_t mm  = (1ull << mb) - 1ull;
    uint64_t ex  = (sgnb(uk) - 1ull) & ~mm;
    uint32_t g, e, f, hi, c, q;

    assert(s != NULL);
    assert(mb >= 7u && mb <= 52u);

    g  = res2(s, LT_SO_BITWISEAND, ty, x, kget(s, uk, sgnb(uk)));
    g  = res2(s, LT_SO_INOTEQUAL, bl, g, s->zid[uk]);
    e  = res2(s, LT_SO_BITWISEAND, ty, x, kget(s, uk, ex));
    f  = res2(s, LT_SO_BITWISEAND, ty, x, kget(s, uk, mm));
    f  = res2(s, LT_SO_INOTEQUAL, bl, f, s->zid[uk]);
    hi = res2(s, LT_SO_IEQUAL, bl, e, kget(s, uk, ex));
    c  = res3(s, LT_SO_SELECT, u32, f, kget(s, LT_ST_U32, 4u),
              kget(s, LT_ST_U32, 5u));
    q  = res2(s, LT_SO_INOTEQUAL, bl, e, s->zid[uk]);
    c  = res3(s, LT_SO_SELECT, u32, q, kget(s, LT_ST_U32, 3u), c);
    c  = res3(s, LT_SO_SELECT, u32, hi, kget(s, LT_ST_U32, 2u), c);
    q  = res2(s, LT_SO_ISUB, u32, kget(s, LT_ST_U32, 11u), c);
    c  = res3(s, LT_SO_SELECT, u32, g, c, q);
    q  = res2(s, LT_SO_BITWISEAND, ty, x, kget(s, uk, 1ull << (mb - 1u)));
    q  = res2(s, LT_SO_INOTEQUAL, bl, q, s->zid[uk]);
    q  = res3(s, LT_SO_SELECT, u32, q, s->oid[LT_ST_U32], s->zid[LT_ST_U32]);
    g  = res2(s, LT_SO_LOGICALAND, bl, hi, f);
    return res3(s, LT_SO_SELECT, u32, g, q, c);
}

static void fcls(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t uk  = ikey(n->ty);
    uint32_t x, m, c, r;

    assert(s != NULL && n != NULL);
    assert(n->na == 3u);

    if (lt_itcls(n->ty) != LT_TC_FLOAT || uk >= (uint32_t)LT_ST_COUNT
        || s->tid[uk] == 0u || u32 == 0u || kget(s, uk, sgnb(uk)) == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    x = use(s, n->a[1], uk);
    m = use(s, n->a[2], (uint32_t)LT_ST_U32);
    c = fcix(s, uk, mbits(n->ty), x);
    r = res2(s, LT_SO_SHIFTRIGHTLOGICAL, u32, m, c);
    r = res2(s, LT_SO_BITWISEAND, u32, r, s->oid[LT_ST_U32]);
    r = res2(s, LT_SO_INOTEQUAL, s->tid[LT_ST_BOOL], r, s->zid[LT_ST_U32]);
    def(s, n->a[0], r, (uint32_t)LT_IT_PRED);
}

static uint32_t clmp(lt_kmod_t *s, uint32_t e, uint32_t lo, uint32_t hi)
{
    uint32_t u32 = s->tid[LT_ST_U32];

    assert(s != NULL);
    assert(lo != 0u && hi != 0u);

    e = ext2(s, LT_SG_SMAX, u32, e, lo);
    return ext2(s, LT_SG_SMIN, u32, e, hi);
}

static uint32_t subn(lt_kmod_t *s, uint32_t k, uint32_t x)
{
    uint32_t bl = s->tid[LT_ST_BOOL];
    uint32_t a, t, z;

    assert(s != NULL);
    assert(s->mid[k] != 0u);

    a = ext1(s, LT_SG_FABS, s->tid[k], x);
    t = res2(s, LT_SO_FORDLESSTHAN, bl, a, s->mid[k]);
    z = res2(s, LT_SO_FORDNOTEQUAL, bl, x, s->zid[k]);
    return res2(s, LT_SO_LOGICALAND, bl, t, z);
}

static uint32_t ldx(lt_kmod_t *s, uint32_t k, uint32_t x, uint32_t e)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t ty  = s->tid[k];
    uint32_t t, d;

    assert(s != NULL);
    assert(s->kldx[k][0] != 0u);

    e = clmp(s, e, s->kldx[k][3], s->kldx[k][2]);
    t = subn(s, k, x);
    d = res2(s, LT_SO_FMUL, ty, x, s->ksc[k]);
    x = res3(s, LT_SO_SELECT, ty, t, d, x);
    d = res3(s, LT_SO_SELECT, u32, t, s->kse[k], s->zid[LT_ST_U32]);
    e = res2(s, LT_SO_ISUB, u32, e, d);
    for (uint32_t i = 0; i < 4u; i++) {
        uint32_t c = (i == 3u) ? e
                   : clmp(s, e, s->kldx[k][1], s->kldx[k][0]);

        if (i != 3u) e = res2(s, LT_SO_ISUB, u32, e, c);
        x = ext2(s, LT_SG_LDEXP, ty, x, c);
    }
    return x;
}

static void frx(lt_kmod_t *s, const lt_bin_t *n, uint32_t k, uint32_t a)
{
    uint32_t bl  = s->tid[LT_ST_BOOL];
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t t   = subn(s, k, a);
    uint32_t d   = res2(s, LT_SO_FMUL, s->tid[k], a, s->ksc[k]);
    uint32_t f   = ext1(s, LT_SG_FREXPSTRUCT, s->fsid[k],
                        res3(s, LT_SO_SELECT, s->tid[k], t, d, a));
    uint32_t nan = res1(s, LT_SO_ISNAN, bl, a);
    uint32_t inf = res1(s, LT_SO_ISINF, bl, a);
    uint32_t r, p;

    assert(s != NULL && n != NULL);
    assert(s->fsid[k] != 0u);

    if (n->op == (uint8_t)LT_IR_FFREXPE) {
        r = res2(s, LT_SO_COMPOSITEEXTRACT, u32, f, 1u);
        p = res3(s, LT_SO_SELECT, u32, t, s->kse[k], s->zid[LT_ST_U32]);
        r = res2(s, LT_SO_ISUB, u32, r, p);
        p = res2(s, LT_SO_LOGICALOR, bl, nan, inf);
        r = res3(s, LT_SO_SELECT, u32, p, s->zid[LT_ST_U32], r);
        def(s, n->a[0], r, (uint32_t)LT_IT_I32);
        return;
    }
    r = res2(s, LT_SO_COMPOSITEEXTRACT, s->tid[k], f, 0u);
    p = res2(s, LT_SO_FORDEQUAL, bl, a, s->zid[k]);
    p = res2(s, LT_SO_LOGICALOR, bl, inf, p);
    r = res3(s, LT_SO_SELECT, s->tid[k], p, a, r);
    if (s->qnid[k] != 0u)
        r = res3(s, LT_SO_SELECT, s->tid[k], nan, s->qnid[k], r);
    fput(s, n, r);
}

static uint32_t fbop(uint32_t op)
{
    switch (op) {
    case LT_IR_FSUB: return LT_SO_FSUB;
    case LT_IR_FMUL: return LT_SO_FMUL;
    case LT_IR_FDIV: return LT_SO_FDIV;
    default:         return LT_SO_FADD;
    }
}

static int fsx(lt_kmod_t *s, const lt_bin_t *n, uint32_t k, uint32_t a)
{
    uint32_t bl = s->tid[LT_ST_BOOL];
    uint32_t ty = s->tid[k];
    uint32_t g, l, r;

    assert(s != NULL && n != NULL);
    assert(k < (uint32_t)LT_ST_COUNT);

    if (n->op == (uint8_t)LT_IR_FMIN || n->op == (uint8_t)LT_IR_FMAX) {
        fmm(s, n, k, a);
        return 1;
    }
    if (n->op == (uint8_t)LT_IR_FMINNUM || n->op == (uint8_t)LT_IR_FMAXNUM) {
        fnum(s, n, k, a);
        return 1;
    }
    if (n->op == (uint8_t)LT_IR_FSAT) {
        g = res2(s, LT_SO_FORDGREATERTHAN, bl, a, s->zid[k]);
        l = res2(s, LT_SO_FORDLESSTHAN, bl, a, s->oid[k]);
        r = res3(s, LT_SO_SELECT, ty, l, a, s->oid[k]);
        fput(s, n, res3(s, LT_SO_SELECT, ty, g, r, s->zid[k]));
        return 1;
    }
    if (n->op == (uint8_t)LT_IR_FLDEXP) {
        r = ldx(s, k, a, use(s, n->a[2], (uint32_t)LT_ST_U32));
        fput(s, n, qn(s, k, r));
        return 1;
    }
    if (n->op == (uint8_t)LT_IR_FFREXPM || n->op == (uint8_t)LT_IR_FFREXPE) {
        frx(s, n, k, a);
        return 1;
    }
    return 0;
}

static void flt(lt_kmod_t *s, const lt_bin_t *n)
{
    lt_bin_t m = *n;
    uint32_t k;
    uint32_t a, b, c, r;
    int      cn = 1;

    m.ty = (uint8_t)fty(n->ty);
    n = &m;
    k = akind(n->ty);
    if (k >= (uint32_t)LT_ST_COUNT || !kf(k) || s->tid[k] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    if (bf(n->ty) && (n->op == (uint8_t)LT_IR_FMA
                      || n->op == (uint8_t)LT_IR_FLDEXP)) {
        nope(s, LT_W_DBLRND, LT_EBAD, lt_itnm(n->ty), n->line);
        return;
    }
    if (narrx(n->op) && kw(k) > 32u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    a = fget(s, n, 1u, k);
    if (fsx(s, n, k, a)) return;
    switch (n->op) {
    case LT_IR_FNEG: r = res1(s, LT_SO_FNEGATE, s->tid[k], a); cn = 0; break;
    case LT_IR_FRCP: r = res2(s, LT_SO_FDIV, s->tid[k], s->oid[k], a); break;
    case LT_IR_FABS: cn = 0; r = ext1(s, LT_SG_FABS, s->tid[k], a); break;
    case LT_IR_FSQRT: case LT_IR_FLOG2: case LT_IR_FEXP2:
    case LT_IR_FSIN: case LT_IR_FCOS:  case LT_IR_FTANH:
    case LT_IR_FFLOOR: case LT_IR_FCEIL:
    case LT_IR_FROUND: case LT_IR_FTRUNC:
        r = ext1(s, fext(n->op), s->tid[k], a);
        break;
    case LT_IR_FFTZ:
        b = ext1(s, LT_SG_FABS, s->tid[k], a);
        b = res2(s, LT_SO_FORDLESSTHAN, s->tid[LT_ST_BOOL], b, s->mid[k]);
        c = res2(s, LT_SO_FMUL, s->tid[k], a, s->zid[k]);
        r = res3(s, LT_SO_SELECT, s->tid[k], b, c, a);
        cn = 0;
        break;
    case LT_IR_FMA:
        b = fget(s, n, 2u, k);
        c = fget(s, n, 3u, k);
        r = ext3(s, LT_SG_FMA, s->tid[k], a, b, c);
        break;
    case LT_IR_FADD: case LT_IR_FSUB: case LT_IR_FMUL: case LT_IR_FDIV:
        b = fget(s, n, 2u, k);
        r = res2(s, fbop(n->op), s->tid[k], a, b);
        break;
    default:
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (cn) r = qn(s, k, r);
    fput(s, n, r);
}

/* ---- Compare and convert ---- */

static uint32_t icc(int64_t m, int sg)
{
    switch (m) {
    case LT_CM_EQ: return LT_SO_IEQUAL;
    case LT_CM_NE: return LT_SO_INOTEQUAL;
    case LT_CM_LT: return sg ? LT_SO_SLESSTHAN : LT_SO_ULESSTHAN;
    case LT_CM_LE: return sg ? LT_SO_SLESSTHANEQUAL : LT_SO_ULESSTHANEQUAL;
    case LT_CM_GT: return sg ? LT_SO_SGREATERTHAN : LT_SO_UGREATERTHAN;
    case LT_CM_GE: return sg ? LT_SO_SGREATERTHANEQUAL : LT_SO_UGREATERTHANEQUAL;
    default:       return 0u;
    }
}

static uint32_t fcc(int64_t m)
{
    switch (m) {
    case LT_CM_EQ:  return LT_SO_FORDEQUAL;
    case LT_CM_NE:  return LT_SO_FORDNOTEQUAL;
    case LT_CM_LT:  return LT_SO_FORDLESSTHAN;
    case LT_CM_LE:  return LT_SO_FORDLESSTHANEQUAL;
    case LT_CM_GT:  return LT_SO_FORDGREATERTHAN;
    case LT_CM_GE:  return LT_SO_FORDGREATERTHANEQUAL;
    case LT_CM_EQU: return LT_SO_FUNORDEQUAL;
    case LT_CM_NEU: return LT_SO_FUNORDNOTEQUAL;
    case LT_CM_LTU: return LT_SO_FUNORDLESSTHAN;
    case LT_CM_LEU: return LT_SO_FUNORDLESSTHANEQUAL;
    case LT_CM_GTU: return LT_SO_FUNORDGREATERTHAN;
    case LT_CM_GEU: return LT_SO_FUNORDGREATERTHANEQUAL;
    default:        return 0u;
    }
}

static void cmp(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k    = akind(n->ty);
    uint32_t bl   = s->tid[LT_ST_BOOL];
    int      sg   = (lt_itcls(n->ty) == LT_TC_SINT);
    int      nan  = (n->imm == (int64_t)LT_CM_NUM || n->imm == (int64_t)LT_CM_NAN);
    uint32_t a, b, r, opc;

    if (n->op == (uint8_t)LT_IR_FCLASS) { fcls(s, n); return; }
    if (k >= (uint32_t)LT_ST_COUNT || k == (uint32_t)LT_ST_BOOL
        || s->tid[k] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    a = fget(s, n, 1u, k);
    b = fget(s, n, 2u, k);
    if (kf(k) && nan) {
        uint32_t x = res1(s, LT_SO_ISNAN, bl, a);
        uint32_t y = res1(s, LT_SO_ISNAN, bl, b);

        r = res2(s, LT_SO_LOGICALOR, bl, x, y);
        if (n->imm == (int64_t)LT_CM_NUM) r = res1(s, LT_SO_LOGICALNOT, bl, r);
    } else {
        opc = kf(k) ? fcc(n->imm) : icc(n->imm, sg);
        if (opc == 0u) {
            lt_wput(LT_W_NOCMP, LT_EHOLE, lt_cmnm((uint32_t)n->imm),
                    n->line, 0u, 0u);
            fail(s, LT_EHOLE);
            return;
        }
        r = res2(s, opc, bl, a, b);
    }
    def(s, n->a[0], r, (uint32_t)LT_IT_PRED);
}

static void f2i(lt_kmod_t *s, const lt_bin_t *n, uint32_t st, uint32_t a)
{
    uint32_t w  = lt_itbits(n->ty);
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    uint32_t e  = (sg ? 4u : 0u) + wix(w);
    uint32_t fk = (lt_itbits(st) == 64u) ? 1u : 0u;
    uint32_t k  = key(n->ty);
    uint32_t bl = s->tid[LT_ST_BOOL];
    uint32_t q, c;

    if (w == 0u || s->cfhi[fk][e] == 0u || s->cihi[e] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    q = res1(s, sg ? LT_SO_CONVERTFTOS : LT_SO_CONVERTFTOU, s->tid[k], a);
    c = res2(s, LT_SO_FORDGREATERTHANEQUAL, bl, a, s->cfhi[fk][e]);
    q = res3(s, LT_SO_SELECT, s->tid[k], c, s->cihi[e], q);
    c = res2(s, LT_SO_FORDLESSTHANEQUAL, bl, a, s->cflo[fk][e]);
    q = res3(s, LT_SO_SELECT, s->tid[k], c, s->cilo[e], q);
    c = res1(s, LT_SO_ISNAN, bl, a);
    q = res3(s, LT_SO_SELECT, s->tid[k], c, s->zid[k], q);
    def(s, n->a[0], q, n->ty);
}

static int bdbl(lt_kmod_t *s, const lt_bin_t *n, uint32_t st)
{
    assert(s != NULL && n != NULL);

    if (!bf(n->ty)) return 0;
    if (lt_itcls(st) == LT_TC_FLOAT && lt_itbits(st) == 64u) {
        nope(s, LT_W_DBLRND, LT_EBAD, lt_itnm(st), n->line);
        return 1;
    }
    if (lt_itcls(st) != LT_TC_FLOAT && lt_itbits(st) > 16u) {
        nope(s, LT_W_DBLRND, LT_EBAD, lt_itnm(st), n->line);
        return 1;
    }
    return 0;
}

static void cvt(lt_kmod_t *s, const lt_bin_t *n)
{
    int32_t  v  = n->a[1];
    uint32_t st, sk, dk, id;
    int      db;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(s, LT_W_NOSLOT, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    st = LT_CSTY(n->imm);
    sk = key(st);
    dk = key(n->ty);
    if (sk >= (uint32_t)LT_ST_COUNT || dk >= (uint32_t)LT_ST_COUNT) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    if (bdbl(s, n, st)) return;
    id = use(s, v, sk);
    if (bf(st)) {
        id = bfup(s, id);
        st = (uint32_t)LT_IT_F32;
        sk = (uint32_t)LT_ST_F32;
    }
    db = bf(n->ty);
    if (db) dk = (uint32_t)LT_ST_F32;
    if (sk == (uint32_t)LT_ST_BOOL || dk == (uint32_t)LT_ST_BOOL
        || (!kf(sk) && !kf(dk))) {
        id = cast(s, id, st, dk);
    } else if (kf(sk) && kf(dk)) {
        if (sk != dk) {
            id = res1(s, LT_SO_FCONVERT, s->tid[dk], id);
            id = qn(s, dk, id);
        }
    } else if (kf(dk)) {
        int sg = (lt_itcls(st) == LT_TC_SINT);

        id = res1(s, sg ? LT_SO_CONVERTSTOF : LT_SO_CONVERTUTOF, s->tid[dk], id);
    } else {
        if (half(st)) {
            if (s->tid[LT_ST_F32] == 0u) {
                nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(st), n->line);
                return;
            }
            id = res1(s, LT_SO_FCONVERT, s->tid[LT_ST_F32], id);
            st = (uint32_t)LT_IT_F32;
        }
        f2i(s, n, st, id);
        return;
    }
    if (db) id = bfdn(s, id);
    def(s, n->a[0], id, n->ty);
}

/* ---- Memory ---- */

static uint32_t addr(lt_kmod_t *s, int32_t base, int32_t off)
{
    uint32_t a = use(s, base, (uint32_t)LT_ST_U64);
    uint32_t o = use(s, off,  (uint32_t)LT_ST_U64);

    return res2(s, LT_SO_IADD, s->tid[LT_ST_U64], a, o);
}

static uint32_t lroot(const lt_kmod_t *s, const lt_blk_t *b, int32_t v, int64_t sr)
{
    int32_t  wl[16];
    uint32_t n = 1u;

    wl[0] = v;
    for (uint32_t step = 0; step < 32u && n > 0u; step++) {
        const lt_bin_t *d;
        int32_t         x = wl[--n];

        if (x < 0 || (uint32_t)x >= LT_MAX_BVAL || s->dix[x] < 0) continue;
        d = &b->ins[s->dix[x]];
        if (d->op == (uint8_t)LT_IR_SREG) {
            if (d->imm == sr) return 1u;
            continue;
        }
        if (d->op != (uint8_t)LT_IR_IADD && d->op != (uint8_t)LT_IR_ISUB
            && d->op != (uint8_t)LT_IR_MOV && d->op != (uint8_t)LT_IR_CVT)
            continue;
        for (uint32_t k = 1; k < d->na && k < LT_MAX_LARG && n < 16u; k++)
            wl[n++] = d->a[k];
    }
    return 0u;
}

static uint32_t aix(lt_kmod_t *s, uint32_t ept, uint32_t v, uint32_t a,
                    uint32_t d)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t q, ix;

    assert(s != NULL);

    q  = res2(s, LT_SO_SHIFTRIGHTLOGICAL, s->tid[LT_ST_U64], a, s->ksh2);
    ix = res1(s, LT_SO_UCONVERT, u32, q);
    if (d != 0u) ix = res2(s, LT_SO_IADD, u32, ix, s->kb1);
    assert(ept != 0u);
    return res2(s, LT_SO_ACCESSCHAIN, ept, v, ix);
}

static uint32_t ash(lt_kmod_t *s, uint32_t a)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t t;

    assert(s != NULL);
    assert(s->kb3 != 0u);

    t = res1(s, LT_SO_UCONVERT, u32, a);
    t = res2(s, LT_SO_BITWISEAND, u32, t, s->kb3);
    return res2(s, LT_SO_SHIFTLEFTLOGICAL, u32, t, s->kb3);
}

static void aget(lt_kmod_t *s, const lt_bin_t *n, uint32_t ept, uint32_t v,
                 uint32_t a, uint32_t w)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t u64 = s->tid[LT_ST_U64];
    uint32_t x, y;

    assert(s != NULL && n != NULL);

    x = res1(s, LT_SO_LOAD, u32, aix(s, ept, v, a, 0u));
    if (w == 64u) {
        y = res1(s, LT_SO_LOAD, u32, aix(s, ept, v, a, 1u));
        x = res1(s, LT_SO_UCONVERT, u64, x);
        y = res1(s, LT_SO_UCONVERT, u64, y);
        y = res2(s, LT_SO_SHIFTLEFTLOGICAL, u64, y, s->khi);
        def(s, n->a[0], res2(s, LT_SO_BITWISEOR, u64, x, y),
            (uint32_t)LT_IT_U64);
        return;
    }
    if (w < 32u) x = res2(s, LT_SO_SHIFTRIGHTLOGICAL, u32, x, ash(s, a));
    def(s, n->a[0], x, (uint32_t)LT_IT_U32);
}

static void aput(lt_kmod_t *s, const lt_bin_t *n, uint32_t ept, uint32_t v,
                 uint32_t a, uint32_t w, int at)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t u64 = s->tid[LT_ST_U64];
    uint32_t p, x, m, sh, o;

    assert(s != NULL && n != NULL);

    if (w == 64u) {
        uint32_t d = use(s, n->a[2], (uint32_t)LT_ST_U64);
        uint32_t h = res2(s, LT_SO_SHIFTRIGHTLOGICAL, u64, d, s->khi);

        ins2(s, LT_SO_STORE, aix(s, ept, v, a, 0u),
             res1(s, LT_SO_UCONVERT, u32, d));
        ins2(s, LT_SO_STORE, aix(s, ept, v, a, 1u),
             res1(s, LT_SO_UCONVERT, u32, h));
        return;
    }
    p = aix(s, ept, v, a, 0u);
    x = use(s, n->a[2], (uint32_t)LT_ST_U32);
    if (w == 32u) { ins2(s, LT_SO_STORE, p, x); return; }
    m  = (w == 8u) ? s->kmb : s->kmh;
    sh = ash(s, a);
    x  = res2(s, LT_SO_BITWISEAND, u32, x, m);
    x  = res2(s, LT_SO_SHIFTLEFTLOGICAL, u32, x, sh);
    m  = res2(s, LT_SO_SHIFTLEFTLOGICAL, u32, m, sh);
    m  = res1(s, LT_SO_NOT, u32, m);
    if (at) {
        (void)res4(s, LT_SO_ATOMICAND, u32, p, s->kscw, s->zid[LT_ST_U32], m);
        (void)res4(s, LT_SO_ATOMICOR, u32, p, s->kscw, s->zid[LT_ST_U32], x);
        return;
    }
    o = res1(s, LT_SO_LOAD, u32, p);
    o = res2(s, LT_SO_BITWISEAND, u32, o, m);
    ins2(s, LT_SO_STORE, p, res2(s, LT_SO_BITWISEOR, u32, o, x));
}

static void amem(lt_kmod_t *s, const lt_bin_t *n, uint32_t ept, uint32_t v,
                 int ld)
{
    uint32_t w = lt_itbits(n->ty);
    uint32_t a;

    assert(s != NULL && n != NULL);

    if (w != 8u && w != 16u && w != 32u && w != 64u) {
        lt_wput(LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line, w, 32u);
        fail(s, LT_EHOLE);
        return;
    }
    a = ld ? addr(s, n->a[1], n->a[2]) : addr(s, n->a[0], n->a[1]);
    if (ld) aget(s, n, ept, v, a, w);
    else    aput(s, n, ept, v, a, w, v == s->shv);
}

static void gmem(lt_kmod_t *s, const lt_bin_t *n, int ld)
{
    uint32_t k = key(n->ty);
    uint32_t w = lt_itbits(n->ty);
    uint32_t p, r;

    if (k >= (uint32_t)LT_ST_COUNT || k == (uint32_t)LT_ST_BOOL) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    if (ld) {
        p = res1(s, LT_SO_CONVERTUTOPTR, s->ppt[k], addr(s, n->a[1], n->a[2]));
        r = nid(s);
        hd(s, LT_SO_LOAD, 6u);
        wr(s, s->tid[k]); wr(s, r); wr(s, p);
        wr(s, LT_SV_MEMORYACCESS_ALIGNED); wr(s, w / 8u);
        def(s, n->a[0], r, n->ty);
    } else {
        p = res1(s, LT_SO_CONVERTUTOPTR, s->ppt[k], addr(s, n->a[0], n->a[1]));
        r = use(s, n->a[2], k);
        hd(s, LT_SO_STORE, 5u);
        wr(s, p); wr(s, r);
        wr(s, LT_SV_MEMORYACCESS_ALIGNED); wr(s, w / 8u);
    }
}

static uint32_t xopen(lt_kmod_t *s)
{
    uint32_t e, c, t, m;

    assert(s != NULL);

    if (s->nexec == 0u) return 0u;
    e = res1(s, LT_SO_LOAD, s->tid[LT_ST_U32], s->exv);
    c = res2(s, LT_SO_INOTEQUAL, s->tid[LT_ST_BOOL], e, s->zid[LT_ST_U32]);
    t = nid(s);
    m = nid(s);
    ins2(s, LT_SO_SELECTIONMERGE, m, LT_SV_SELECTIONCONTROL_NONE);
    ins3(s, LT_SO_BRANCHCONDITIONAL, c, t, m);
    ins1(s, LT_SO_LABEL, t);
    assert(m != 0u);
    return m;
}

static void xshut(lt_kmod_t *s, uint32_t m)
{
    assert(s != NULL);

    if (m == 0u) return;
    ins1(s, LT_SO_BRANCH, m);
    ins1(s, LT_SO_LABEL, m);
}

static void mem1(lt_kmod_t *s, const lt_blk_t *b, const lt_bin_t *n, int ld)
{
    int32_t base = ld ? n->a[1] : n->a[0];

    assert(s != NULL && b != NULL && n != NULL);

    if (n->op == (uint8_t)LT_IR_SLOAD || n->op == (uint8_t)LT_IR_SSTORE) {
        amem(s, n, s->pw32, s->shv, ld);
        return;
    }
    if (n->op == (uint8_t)LT_IR_LLOAD || n->op == (uint8_t)LT_IR_LSTORE) {
        amem(s, n, s->fpt[LT_ST_U32], s->lmv, ld);
        return;
    }
    if ((s->flag & F_SH) && lroot(s, b, base, LT_SR_SMEM) != 0u) {
        amem(s, n, s->pw32, s->shv, ld);
        return;
    }
    if ((s->flag & F_LM) && lroot(s, b, base, LT_SR_LMEM) != 0u) {
        amem(s, n, s->fpt[LT_ST_U32], s->lmv, ld);
        return;
    }
    gmem(s, n, ld);
}

static uint32_t kscp(const lt_kmod_t *s, uint32_t p)
{
    assert(s != NULL);
    assert(p < (uint32_t)LT_MS_COUNT);

    if (p == (uint32_t)LT_MS_SYSTEM) return s->kscx;
    if (p == (uint32_t)LT_MS_AGENT || p == (uint32_t)LT_MS_CLUSTER)
        return s->kscd;
    return s->kscw;
}

static void kabar(lt_kmod_t *s, const lt_bin_t *n, int pre)
{
    uint32_t o = LT_MORD(n->imm);

    assert(s != NULL && n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT);

    if (!ordacc(n)) return;
    if (pre != 0 && o == (uint32_t)LT_MO_ACQUIRE) return;
    if (pre == 0 && o == (uint32_t)LT_MO_RELEASE) return;
    ins2(s, LT_SO_MEMORYBARRIER, kscp(s, LT_MSCP(n->imm)), s->ksem[o]);
}

static void mem(lt_kmod_t *s, const lt_blk_t *b, const lt_bin_t *n)
{
    int      ld = (n->op == (uint8_t)LT_IR_LOAD || n->op == (uint8_t)LT_IR_SLOAD
                   || n->op == (uint8_t)LT_IR_LLOAD
                   || n->op == (uint8_t)LT_IR_GLOAD);
    uint32_t m;

    assert(s != NULL && b != NULL && n != NULL);

    kabar(s, n, 1);
    if (ld) {
        mem1(s, b, n, ld);
        kabar(s, n, 0);
        return;
    }
    m = xopen(s);
    mem1(s, b, n, ld);
    xshut(s, m);
    kabar(s, n, 0);
}

static uint32_t atomop(uint32_t op, int sg)
{
    switch (op) {
    case LT_IR_ATOMADD: return LT_SO_ATOMICIADD;
    case LT_IR_ATOMAND: return LT_SO_ATOMICAND;
    case LT_IR_ATOMOR:  return LT_SO_ATOMICOR;
    case LT_IR_ATOMXOR: return LT_SO_ATOMICXOR;
    case LT_IR_ATOMMIN: return sg ? LT_SO_ATOMICSMIN : LT_SO_ATOMICUMIN;
    case LT_IR_ATOMMAX: return sg ? LT_SO_ATOMICSMAX : LT_SO_ATOMICUMAX;
    case LT_IR_ATOMXCH: return LT_SO_ATOMICEXCHANGE;
    default:            return 0u;
    }
}

static void atom1(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k  = key(n->ty);
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    uint32_t p, v, r;

    if (k >= (uint32_t)LT_ST_COUNT || kf(k) || lt_itbits(n->ty) < 32u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    p = res1(s, LT_SO_CONVERTUTOPTR, s->ppt[k], addr(s, n->a[1], n->a[2]));
    if (n->op == (uint8_t)LT_IR_ATOMCAS) {
        uint32_t c = use(s, n->a[3], k);

        v = use(s, n->a[4], k);
        r = nid(s);
        hd(s, LT_SO_ATOMICCOMPAREEXCHANGE, 9u);
        wr(s, s->tid[k]); wr(s, r); wr(s, p); wr(s, s->kscd);
        wr(s, s->zid[LT_ST_U32]); wr(s, s->zid[LT_ST_U32]); wr(s, v); wr(s, c);
    } else {
        uint32_t opc = atomop(n->op, sg);

        if (opc == 0u) {
            nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
            return;
        }
        v = use(s, n->a[3], k);
        r = res4(s, opc, s->tid[k], p, s->kscd, s->zid[LT_ST_U32], v);
    }
    def(s, n->a[0], r, n->ty);
}

static void atom(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t m;

    assert(s != NULL && n != NULL);

    kabar(s, n, 1);
    m = xopen(s);
    atom1(s, n);
    xshut(s, m);
    kabar(s, n, 0);
}

/* ---- Wave ---- */

static void vote(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t bl  = s->tid[LT_ST_BOOL];
    uint32_t opc = (n->op == (uint8_t)LT_IR_VANY) ? LT_SO_GROUPNONUNIFORMANY
                                                  : LT_SO_GROUPNONUNIFORMALL;
    uint32_t a, r, m;

    if (s->kscs == 0u) {
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    m = xopen(s);
    a = use(s, n->a[1], (uint32_t)LT_ST_BOOL);
    r = res2(s, opc, bl, s->kscs, a);
    def(s, n->a[0], r, (uint32_t)LT_IT_PRED);
    xshut(s, m);
}

static void ballot(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t u64 = s->tid[LT_ST_U64];
    uint32_t a, v, lo, hi, m;

    if (s->kscs == 0u || s->tu4 == 0u) {
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    m  = xopen(s);
    a  = (n->op == (uint8_t)LT_IR_READEXEC)
       ? s->oid[LT_ST_BOOL] : use(s, n->a[1], (uint32_t)LT_ST_BOOL);
    v  = res2(s, LT_SO_GROUPNONUNIFORMBALLOT, s->tu4, s->kscs, a);
    lo = res2(s, LT_SO_COMPOSITEEXTRACT, u32, v, 0u);
    if (key(n->ty) != (uint32_t)LT_ST_U64 || u64 == 0u) {
        def(s, n->a[0], lo, (uint32_t)LT_IT_U32);
        xshut(s, m);
        return;
    }
    hi = res2(s, LT_SO_COMPOSITEEXTRACT, u32, v, 1u);
    lo = res1(s, LT_SO_UCONVERT, u64, lo);
    hi = res1(s, LT_SO_UCONVERT, u64, hi);
    hi = res2(s, LT_SO_SHIFTLEFTLOGICAL, u64, hi, s->khi);
    def(s, n->a[0], res2(s, LT_SO_BITWISEOR, u64, lo, hi),
        (uint32_t)LT_IT_U64);
    xshut(s, m);
}

static void shuf(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k = key(n->ty);
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t a, l, c, r, fb;

    if (k >= (uint32_t)LT_ST_COUNT || s->kscs == 0u || s->kn == 0u
        || u32 == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    a = use(s, n->a[1], k);
    l = use(s, n->a[2], (uint32_t)LT_ST_U32);
    c = res2(s, LT_SO_ULESSTHAN, s->tid[LT_ST_BOOL], l, s->kn);
    l = res3(s, LT_SO_SELECT, u32, c, l, s->zid[LT_ST_U32]);
    r = res3(s, LT_SO_GROUPNONUNIFORMSHUFFLE, s->tid[k], s->kscs, a, l);
    fb = (n->op == (uint8_t)LT_IR_SHFLOWN) ? a : s->zid[k];
    r = res3(s, LT_SO_SELECT, s->tid[k], c, r, fb);
    def(s, n->a[0], r, n->ty);
}

static void bfrst(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k = key(n->ty);
    uint32_t a, r;

    assert(s != NULL && n != NULL);
    assert(n->na == 2u);

    if (k >= (uint32_t)LT_ST_COUNT || s->kscs == 0u || s->tid[k] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    a = use(s, n->a[1], k);
    /* per spirv 3.3.24 */
    r = res2(s, LT_SO_GROUPNONUNIFORMBROADCASTFIRST, s->tid[k], s->kscs, a);
    def(s, n->a[0], r, n->ty);
}

static uint32_t redop(uint32_t op, uint32_t k, int sg)
{
    if (k == (uint32_t)LT_ST_BOOL) {
        switch (op) {
        case LT_IR_REDAND: return LT_SO_GROUPNONUNIFORMLOGICALAND;
        case LT_IR_REDOR:  return LT_SO_GROUPNONUNIFORMLOGICALOR;
        case LT_IR_REDXOR: return LT_SO_GROUPNONUNIFORMLOGICALXOR;
        default:           return 0u;
        }
    }
    switch (op) {
    /* per spirv 3.3.24 */
    case LT_IR_REDADD: return LT_SO_GROUPNONUNIFORMIADD;
    case LT_IR_REDAND: return LT_SO_GROUPNONUNIFORMBITWISEAND;
    case LT_IR_REDOR:  return LT_SO_GROUPNONUNIFORMBITWISEOR;
    case LT_IR_REDXOR: return LT_SO_GROUPNONUNIFORMBITWISEXOR;
    case LT_IR_REDMIN: return sg ? LT_SO_GROUPNONUNIFORMSMIN
                                 : LT_SO_GROUPNONUNIFORMUMIN;
    case LT_IR_REDMAX: return sg ? LT_SO_GROUPNONUNIFORMSMAX
                                 : LT_SO_GROUPNONUNIFORMUMAX;
    default:           return 0u;
    }
}

static void red(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t k   = ikey(n->ty);
    uint32_t opc = redop(n->op, k, lt_itcls(n->ty) == LT_TC_SINT);
    uint32_t m, a, r;

    assert(s != NULL && n != NULL);

    if (k >= (uint32_t)LT_ST_COUNT || s->tid[k] == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    if (opc == 0u || s->kscs == 0u) {
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    m = xopen(s);
    a = use(s, n->a[1], k);
    r = res3(s, opc, s->tid[k], s->kscs, LT_SV_GROUPOPERATION_REDUCE, a);
    def(s, n->a[0], r, kty(k));
    xshut(s, m);
}

/* ---- Launch state ---- */

static void sreg(lt_kmod_t *s, const lt_bin_t *n)
{
    int64_t  r   = n->imm;
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t v, c, p, id;

    if (r == (int64_t)LT_SR_LMEM || r == (int64_t)LT_SR_SMEM) {
        def(s, n->a[0], s->zid[LT_ST_U64], (uint32_t)LT_IT_U64);
        return;
    }
    if (r == (int64_t)LT_SR_STACK) {
        def(s, n->a[0], s->kstk, (uint32_t)LT_IT_U32);
        return;
    }
    if (r == (int64_t)LT_SR_LANE) {
        if (!wok(s, n)) return;
        id = res1(s, LT_SO_LOAD, u32, s->lanev);
        def(s, n->a[0], id, (uint32_t)LT_IT_U32);
        return;
    }
    if (r >= (int64_t)LT_SR_LSZ_X && r <= (int64_t)LT_SR_LSZ_Z) {
        c  = (uint32_t)(r - (int64_t)LT_SR_LSZ_X);
        id = res2(s, LT_SO_COMPOSITEEXTRACT, u32, s->lszc, c);
        def(s, n->a[0], id, (uint32_t)LT_IT_U32);
        return;
    }
    if (r >= (int64_t)LT_SR_LID_X && r <= (int64_t)LT_SR_LID_Z) {
        v = s->lidv; c = (uint32_t)(r - (int64_t)LT_SR_LID_X);
    } else if (r >= (int64_t)LT_SR_GID_X && r <= (int64_t)LT_SR_GID_Z) {
        v = s->gidv; c = (uint32_t)(r - (int64_t)LT_SR_GID_X);
    } else if (r >= (int64_t)LT_SR_GSZ_X && r <= (int64_t)LT_SR_GSZ_Z) {
        v = s->gszv; c = (uint32_t)(r - (int64_t)LT_SR_GSZ_X);
    } else {
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    p  = res2(s, LT_SO_ACCESSCHAIN, s->pi32, v, s->kix[c]);
    id = res1(s, LT_SO_LOAD, u32, p);
    def(s, n->a[0], id, (uint32_t)LT_IT_U32);
}

static int64_t kidx(const lt_blk_t *b, int32_t v)
{
    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)LT_IR_CONST && b->ins[i].a[0] == v)
            return b->ins[i].imm;
    return -1;
}

static void karg(lt_kmod_t *s, const lt_blk_t *b, const lt_bin_t *n)
{
    int64_t  i = kidx(b, n->a[1]);
    uint32_t ix, p, v;

    if (i < 0 || i >= (int64_t)LT_MAX_SARG) {
        lt_wput((uint16_t)((i < 0) ? LT_W_NOSLOT : LT_W_NOARGS), LT_EBAD,
                lt_irnm(n->op), n->line, 0u, 0u);
        fail(s, LT_EBAD);
        return;
    }
    if ((uint32_t)i + 1u > s->narg) s->narg = (uint32_t)i + 1u;

    ix = use(s, n->a[1], (uint32_t)LT_ST_U32);
    p  = res3(s, LT_SO_ACCESSCHAIN, s->argep, s->argv, s->zid[LT_ST_U32], ix);
    v  = res1(s, LT_SO_LOAD, s->tid[LT_ST_U64], p);
    def(s, n->a[0], v, (uint32_t)LT_IT_U64);
}

/* ---- Control ---- */

static uint32_t slab(const lt_kmod_t *s, uint32_t j)
{
    assert(s != NULL);
    assert(j <= s->snum);

    if (j >= s->snum) return s->kend;
    return (s->send[j] != 0u) ? s->slpi[j] : s->slid[j];
}

static uint32_t cmid(const lt_kmod_t *s, uint32_t c)
{
    assert(s != NULL);
    assert(c != S_NONE && (c >> 1) < s->snum);

    return (c & 1u) ? s->ssmi[c >> 1] : s->slpi[c >> 1] + 2u;
}

static uint32_t sfwd(const lt_kmod_t *s, uint32_t j, uint32_t y)
{
    uint32_t c, h;

    assert(s != NULL);
    assert(j < s->snum && y <= s->snum);

    c = s->scid[j];
    h = s->sinl[j];
    if (c != S_NONE && y == cend(s, c)) return cmid(s, c);
    if (h != S_NONE && y == h)          return s->slpi[h] + 1u;
    if (h != S_NONE && y == s->send[h]) return s->slpi[h] + 2u;
    return slab(s, y);
}

static uint32_t bcnd(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t e;

    assert(s != NULL && n != NULL);
    assert(n->op != (uint8_t)LT_IR_BRX || s->exv != 0u);

    if (n->op != (uint8_t)LT_IR_BRX)
        return use(s, n->a[0], (uint32_t)LT_ST_BOOL);
    e = res1(s, LT_SO_LOAD, s->tid[LT_ST_U32], s->exv);
    return res2(s, LT_SO_IEQUAL, s->tid[LT_ST_BOOL], e, s->zid[LT_ST_U32]);
}

static void sctrl(lt_kmod_t *s, const lt_bin_t *n, uint32_t j)
{
    uint32_t c;

    assert(s != NULL && n != NULL);
    assert(j < s->snum);

    switch (n->op) {
    case LT_IR_BR:
        ins1(s, LT_SO_BRANCH, sfwd(s, j, s->sfa[j]));
        break;
    case LT_IR_BRC: case LT_IR_BRCU: case LT_IR_BRX:
        c = bcnd(s, n);
        if (s->smrg[j] != 0u)
            ins2(s, LT_SO_SELECTIONMERGE, s->ssmi[j],
                 LT_SV_SELECTIONCONTROL_NONE);
        hd(s, LT_SO_BRANCHCONDITIONAL, 4u);
        wr(s, c);
        wr(s, sfwd(s, j, s->sfa[j]));
        wr(s, sfwd(s, j, s->sfb[j]));
        break;
    case LT_IR_RET: case LT_IR_EXIT:
        ins0(s, LT_SO_RETURN);
        break;
    default:
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        break;
    }
}

static void ctrl(lt_kmod_t *s, const lt_blk_t *b, const lt_bin_t *n,
                 uint32_t j)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t st, c;

    if (s->sflow != 0u) { sctrl(s, n, j); return; }
    switch (n->op) {
    case LT_IR_BR:
        st = lstid(s, b, n->a[0]);
        break;
    case LT_IR_BRC: case LT_IR_BRCU: case LT_IR_BRX:
        c  = bcnd(s, n);
        st = lstid(s, b, n->a[(n->op == (uint8_t)LT_IR_BRX) ? 0u : 1u]);
        st = res3(s, LT_SO_SELECT, u32, c, st, stid(s, j + 1u));
        break;
    case LT_IR_BAR:
        st = stid(s, j + 1u);
        break;
    case LT_IR_RET: case LT_IR_EXIT:
        st = s->kdone;
        if (s->nbar != 0u) ins2(s, LT_SO_STORE, s->fin, s->oid[LT_ST_U32]);
        break;
    default:
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    ins2(s, LT_SO_STORE, s->state, st);
    ins1(s, LT_SO_BRANCH, s->smerge);
}

/* ---- Body ---- */

static void emask(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t e, p;

    if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
        if (s->edep >= LT_MAX_KDEP) {
            nope(s, LT_W_BADEXEC, LT_EBAD, "push", n->line);
            return;
        }
        e = res1(s, LT_SO_LOAD, u32, s->exv);
        ins2(s, LT_SO_STORE, s->esv[s->edep], e);
        s->edep++;
        return;
    }
    if (n->op == (uint8_t)LT_IR_POPEXEC) {
        if (s->edep == 0u) {
            nope(s, LT_W_BADEXEC, LT_EBAD, "pop", n->line);
            return;
        }
        s->edep--;
        e = res1(s, LT_SO_LOAD, u32, s->esv[s->edep]);
        ins2(s, LT_SO_STORE, s->exv, e);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ELSEEXEC) {
        if (s->edep == 0u) {
            nope(s, LT_W_BADEXEC, LT_EBAD, "else", n->line);
            return;
        }
        e = res1(s, LT_SO_LOAD, u32, s->exv);
        p = res2(s, LT_SO_IEQUAL, s->tid[LT_ST_BOOL], e, s->zid[LT_ST_U32]);
        e = res1(s, LT_SO_LOAD, u32, s->esv[s->edep - 1u]);
        e = res3(s, LT_SO_SELECT, u32, p, e, s->zid[LT_ST_U32]);
        ins2(s, LT_SO_STORE, s->exv, e);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ALLEXEC) {
        ins2(s, LT_SO_STORE, s->exv, s->oid[LT_ST_U32]);
        return;
    }
    p = use(s, n->a[0], (uint32_t)LT_ST_BOOL);
    e = res1(s, LT_SO_LOAD, u32, s->exv);
    e = res3(s, LT_SO_SELECT, u32, p, e, s->zid[LT_ST_U32]);
    ins2(s, LT_SO_STORE, s->exv, e);
}

static int rtzok(const lt_kmod_t *s, const lt_bin_t *n)
{
    if (lt_itcls(n->ty) != LT_TC_FLOAT || bf(n->ty)) return 0;
    return s->rmw[wix(lt_itbits(n->ty))] == (uint8_t)(1u << LT_RM_RTZ);
}

static int rndok(lt_kmod_t *s, const lt_bin_t *n)
{
    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return 1;
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) return 1;
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RTZ && rtzok(s, n)) return 1;
    nope(s, LT_W_NORND, LT_EHOLE, lt_rmnm(LT_CRND(n->imm)), n->line);
    return 0;
}

static uint32_t lpq(lt_kmod_t *s, const lt_lprm_t *x, uint32_t p, uint32_t r)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t c, q;

    assert(s != NULL && x != NULL);
    assert(x->g != 0u && x->w <= 3u);

    if (x->w != 0u) {
        q = res2(s, LT_SO_IMUL, u32, r, kget(s, LT_ST_U32, x->w));
        q = res2(s, LT_SO_SHIFTRIGHTLOGICAL, u32, kget(s, LT_ST_U32, p), q);
        return res2(s, LT_SO_BITWISEAND, u32, q,
                    kget(s, LT_ST_U32, (1u << x->w) - 1u));
    }
    c = (uint32_t)((int32_t)x->k + (int32_t)x->kp * (int32_t)p);
    if (x->s > 0)      q = res2(s, LT_SO_IADD, u32, r, kget(s, LT_ST_U32, c));
    else if (x->s < 0) q = res2(s, LT_SO_ISUB, u32, kget(s, LT_ST_U32, c), r);
    else               q = kget(s, LT_ST_U32, c);
    if (x->xp != 0u)
        q = res2(s, LT_SO_BITWISEXOR, u32, q, kget(s, LT_ST_U32, p));
    if (x->bnd == LT_LB_WRAP)
        q = res2(s, LT_SO_BITWISEAND, u32, q,
                 kget(s, LT_ST_U32, (uint32_t)x->g - 1u));
    return q;
}

static uint32_t lpon(lt_kmod_t *s, uint32_t t)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t bl  = s->tid[LT_ST_BOOL];
    uint32_t v, lo, hi, w;

    assert(s != NULL);
    assert(s->tu4 != 0u && s->khi != 0u);

    /* per spirv 3.3.24 */
    v  = res2(s, LT_SO_GROUPNONUNIFORMBALLOT, s->tu4, s->kscs,
              s->oid[LT_ST_BOOL]);
    lo = res2(s, LT_SO_COMPOSITEEXTRACT, u32, v, 0u);
    hi = res2(s, LT_SO_COMPOSITEEXTRACT, u32, v, 1u);
    w  = res2(s, LT_SO_ULESSTHAN, bl, t, s->khi);
    w  = res3(s, LT_SO_SELECT, u32, w, lo, hi);
    v  = res2(s, LT_SO_BITWISEAND, u32, t, kget(s, LT_ST_U32, 31u));
    v  = res2(s, LT_SO_SHIFTRIGHTLOGICAL, u32, w, v);
    v  = res2(s, LT_SO_BITWISEAND, u32, v, s->oid[LT_ST_U32]);
    return res2(s, LT_SO_INOTEQUAL, bl, v, s->zid[LT_ST_U32]);
}

static uint32_t lpok(lt_kmod_t *s, const lt_lprm_t *x, uint32_t q, uint32_t t)
{
    uint32_t bl = s->tid[LT_ST_BOOL];
    uint32_t ok;

    assert(s != NULL && x != NULL);
    assert(s->kn != 0u);

    ok = res2(s, LT_SO_ULESSTHAN, bl, t, s->kn);
    if (x->bnd == LT_LB_GRP)
        ok = res2(s, LT_SO_LOGICALAND, bl, ok,
                  res2(s, LT_SO_ULESSTHAN, bl, q,
                       kget(s, LT_ST_U32, (uint32_t)x->g)));
    return res2(s, LT_SO_LOGICALAND, bl, ok, lpon(s, t));
}

static void lprm(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t         u32 = s->tid[LT_ST_U32];
    uint32_t         k   = key(n->ty);
    uint32_t         id  = LT_LPRM((uint64_t)n->imm);
    uint32_t         p   = LT_LPAR((uint64_t)n->imm);
    const lt_lprm_t *x;
    uint32_t         m, a, fb, l, r, gb, q, t, ok;

    assert(s != NULL && n != NULL);
    assert(n->na == 3u);

    if (id >= lt_ir_lprmn || lt_ir_lprm[id].g == 0u) {
        nope(s, LT_W_NOPERM, LT_EBAD, lt_irnm(n->op), n->line);
        return;
    }
    if (k >= (uint32_t)LT_ST_COUNT || s->tid[k] == 0u || s->kscs == 0u
        || s->kn == 0u || u32 == 0u || s->lanev == 0u || s->tu4 == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    x  = &lt_ir_lprm[id];
    m  = xopen(s);
    a  = use(s, n->a[1], k);
    fb = use(s, n->a[2], k);
    l  = res1(s, LT_SO_LOAD, u32, s->lanev);
    r  = res2(s, LT_SO_BITWISEAND, u32, l,
              kget(s, LT_ST_U32, (uint32_t)x->g - 1u));
    gb = res2(s, LT_SO_ISUB, u32, l, r);
    q  = lpq(s, x, p, r);
    t  = res2(s, LT_SO_IADD, u32, gb, q);
    ok = lpok(s, x, q, t);
    l  = res3(s, LT_SO_SELECT, u32, ok, t, s->zid[LT_ST_U32]);
    r  = res3(s, LT_SO_GROUPNONUNIFORMSHUFFLE, s->tid[k], s->kscs, a, l);
    def(s, n->a[0], res3(s, LT_SO_SELECT, s->tid[k], ok, r, fb), n->ty);
    xshut(s, m);
}

static uint32_t mitem(lt_kmod_t *s, uint32_t v, uint32_t kv, uint32_t sh,
                      uint32_t t)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t id  = v;

    assert(s != NULL);
    assert(sh < 64u && s->kmx[1] != 0u);

    if (sh != 0u)
        id = res2(s, LT_SO_SHIFTRIGHTLOGICAL, s->tid[kv], id, s->kmx[sh]);
    if (kv != (uint32_t)LT_ST_U32) id = res1(s, LT_SO_UCONVERT, u32, id);
    if (t == (uint32_t)LT_IT_F32)
        return res1(s, LT_SO_BITCAST, s->tid[LT_ST_F32], id);
    if (t == (uint32_t)LT_IT_BF16) {
        id = res2(s, LT_SO_SHIFTLEFTLOGICAL, u32, id, s->kmx[16]);
        return res1(s, LT_SO_BITCAST, s->tid[LT_ST_F32], id);
    }
    if (t == (uint32_t)LT_IT_F16) {
        id = res1(s, LT_SO_UCONVERT, s->tid[LT_ST_U16], id);
        id = res1(s, LT_SO_BITCAST, s->tid[LT_ST_F16], id);
        return res1(s, LT_SO_FCONVERT, s->tid[LT_ST_F32], id);
    }
    id = res2(s, LT_SO_SHIFTLEFTLOGICAL, u32, id, s->kmx[32u - lt_itbits(t)]);
    return res2(s, LT_SO_SHIFTRIGHTARITHMETIC, u32, id,
                s->kmx[32u - lt_itbits(t)]);
}

static uint32_t mlane(lt_kmod_t *s, uint32_t base, uint32_t off)
{
    assert(s != NULL);
    assert(off < 64u);

    if (off == 0u) return base;
    return res2(s, LT_SO_IADD, s->tid[LT_ST_U32], base, s->kmx[off]);
}

static uint32_t mstep(lt_kmod_t *s, const lt_mtx_t *y, const uint32_t *x,
                      uint32_t k, uint32_t r)
{
    uint32_t ka = mkey(y->na, y->ta), kb = mkey(y->nb, y->tb);
    uint32_t p, q;

    assert(s != NULL && y != NULL && x != NULL);
    assert(k < y->k && s->kscs != 0u);

    p = res3(s, LT_SO_GROUPNONUNIFORMSHUFFLE, s->tid[ka], s->kscs, x[0],
             mlane(s, x[2], (uint32_t)y->la.dl * (k / y->la.eb)));
    q = res3(s, LT_SO_GROUPNONUNIFORMSHUFFLE, s->tid[kb], s->kscs, x[1],
             mlane(s, x[3], (uint32_t)y->lb.dl * (k / y->lb.eb)));
    p = mitem(s, p, ka, (k % y->la.eb) * lt_itbits(y->ta), y->ta);
    q = mitem(s, q, kb, (k % y->lb.eb) * lt_itbits(y->tb), y->tb);
    if (lt_itcls(y->tc) != LT_TC_FLOAT) {
        p = res2(s, LT_SO_IMUL, s->tid[LT_ST_U32], p, q);
        return res2(s, LT_SO_IADD, s->tid[LT_ST_U32], r, p);
    }
    p = res2(s, LT_SO_FMUL, s->tid[LT_ST_F32], p, q);
    return res2(s, LT_SO_FADD, s->tid[LT_ST_F32], r, p);
}

static void mroot(lt_kmod_t *s, const lt_mtx_t *y, uint32_t e, uint32_t *x)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t c0  = (uint32_t)y->ld.cb * (e / y->ld.eb) + (e % y->ld.eb);
    uint32_t ll;

    assert(s != NULL && y != NULL && x != NULL);
    assert(c0 < 64u && y->ld.cg < 64u);

    ll   = res1(s, LT_SO_LOAD, u32, s->lanev);
    x[3] = res2(s, LT_SO_BITWISEAND, u32, ll, s->kmx[y->ld.dl - 1u]);
    x[2] = res2(s, LT_SO_SHIFTRIGHTLOGICAL, u32, ll, s->kmx[mlg2(y->ld.dl)]);
    x[2] = res2(s, LT_SO_IMUL, u32, x[2], s->kmx[y->ld.cg]);
    x[2] = mlane(s, x[2], c0);
}

static void mmul(lt_kmod_t *s, const lt_blk_t *b, const lt_bin_t *n)
{
    const lt_mtx_t *y = mshp(n);
    uint32_t        e = LT_MIDX(n->imm);
    uint32_t        x[4], kc, r;

    assert(s != NULL && b != NULL && n != NULL);
    assert(n->op == (uint8_t)LT_IR_MATMUL);

    if (y != NULL && b->wave != (uint32_t)y->w) {
        lt_wput(LT_W_MATWAVE, LT_EHOLE, y->name, n->line, b->wave, y->w);
        fail(s, LT_EHOLE);
        return;
    }
    if (y == NULL || !mshok(y, e) || s->lanev == 0u || s->kmx[1] == 0u) {
        lt_wput(LT_W_NOMATRIX, LT_EHOLE, lt_irnm(n->op), n->line, n->op, n->ty);
        fail(s, LT_EHOLE);
        return;
    }
    kc   = (lt_itcls(y->tc) == LT_TC_FLOAT) ? (uint32_t)LT_ST_F32
                                            : (uint32_t)LT_ST_U32;
    x[0] = use(s, n->a[1], mkey(y->na, y->ta));
    x[1] = use(s, n->a[2], mkey(y->nb, y->tb));
    mroot(s, y, e, x);
    r = s->zid[kc];
    for (uint32_t k = 0; k < y->k && k < 64u; k++) r = mstep(s, y, x, k, r);
    r = res2(s, (kc == (uint32_t)LT_ST_F32) ? LT_SO_FADD : LT_SO_IADD,
             s->tid[kc], use(s, n->a[3], kc), r);
    def(s, n->a[0], r, n->ty);
}

static void xlane(lt_kmod_t *s, const lt_bin_t *n)
{
    assert(s != NULL && n != NULL);
    assert(lt_ir_ops[n->op].cls == LT_IC_LANE);

    if (!wok(s, n)) return;
    switch (n->op) {
    case LT_IR_VANY: case LT_IR_VALL:      vote(s, n);   break;
    case LT_IR_BALLOT: case LT_IR_READEXEC: ballot(s, n); break;
    case LT_IR_SHUFFLE: case LT_IR_READLANE:
    case LT_IR_SHFLOWN:                     shuf(s, n);   break;
    case LT_IR_READFRST:                   bfrst(s, n);  break;
    case LT_IR_LPERM:                      lprm(s, n);   break;
    default:                               red(s, n);    break;
    }
}

static void kfen(lt_kmod_t *s, const lt_bin_t *n)
{
    uint32_t o = LT_MORD(n->imm), p = LT_MSCP(n->imm);

    assert(s != NULL && n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT && p < (uint32_t)LT_MS_COUNT);

    if (o == (uint32_t)LT_MO_WEAK || o == (uint32_t)LT_MO_RELAXED) return;
    ins2(s, LT_SO_MEMORYBARRIER, kscp(s, p), s->ksem[o]);
}

static void step(lt_kmod_t *s, const lt_blk_t *b, const lt_bin_t *n,
                 uint32_t i, uint32_t j, uint32_t *closed)
{
    if (!rndok(s, n)) return;
    switch (n->op) {
    case LT_IR_NOP: case LT_IR_WAIT: break;
    case LT_IR_PUSHEXEC: case LT_IR_POPEXEC: case LT_IR_ANDEXEC:
    case LT_IR_ELSEEXEC: case LT_IR_ALLEXEC: emask(s, n); break;
    case LT_IR_CONST: def(s, n->a[0], s->kid[i], n->ty); break;
    case LT_IR_SREG:  sreg(s, n); break;
    case LT_IR_ARG:   karg(s, b, n); break;
    case LT_IR_CMP: case LT_IR_FCLASS: cmp(s, n); break;
    case LT_IR_CVT:   cvt(s, n); break;
    case LT_IR_LOAD: case LT_IR_STORE: case LT_IR_SLOAD:
    case LT_IR_SSTORE: case LT_IR_LLOAD: case LT_IR_LSTORE:
    case LT_IR_GLOAD: case LT_IR_GSTORE: mem(s, b, n); break;
    case LT_IR_INEG: case LT_IR_BNOT: case LT_IR_MOV: unop(s, n); break;
    case LT_IR_FADD: case LT_IR_FSUB: case LT_IR_FMUL: case LT_IR_FDIV:
    case LT_IR_FMA:  case LT_IR_FNEG: case LT_IR_FABS: case LT_IR_FMIN:
    case LT_IR_FMAX: case LT_IR_FSQRT: case LT_IR_FRCP:
    case LT_IR_FMINNUM: case LT_IR_FMAXNUM:
    case LT_IR_FLOG2: case LT_IR_FEXP2: case LT_IR_FSIN: case LT_IR_FCOS:
    case LT_IR_FTANH: case LT_IR_FFLOOR: case LT_IR_FCEIL: case LT_IR_FROUND:
    case LT_IR_FTRUNC: case LT_IR_FFTZ: case LT_IR_FSAT:
    case LT_IR_FLDEXP: case LT_IR_FFREXPM: case LT_IR_FFREXPE:
        flt(s, n); break;
    case LT_IR_BPERM: prm(s, n); break;
    case LT_IR_ATOMADD: case LT_IR_ATOMAND: case LT_IR_ATOMOR:
    case LT_IR_ATOMXOR: case LT_IR_ATOMMIN: case LT_IR_ATOMMAX:
    case LT_IR_ATOMXCH: case LT_IR_ATOMCAS: atom(s, n); break;
    case LT_IR_BPOPC: case LT_IR_BCLZ: case LT_IR_BBREV: bits(s, n); break;
    case LT_IR_VANY: case LT_IR_VALL: case LT_IR_BALLOT:
    case LT_IR_READEXEC: case LT_IR_SHUFFLE: case LT_IR_READLANE:
    case LT_IR_SHFLOWN: case LT_IR_READFRST: case LT_IR_REDADD:
    case LT_IR_REDAND: case LT_IR_REDOR: case LT_IR_REDXOR:
    case LT_IR_REDMIN: case LT_IR_REDMAX: case LT_IR_LPERM:
        xlane(s, n); break;
    case LT_IR_MATMUL: mmul(s, b, n); break;
    case LT_IR_FRAG: nope(s, LT_W_MATLAY, LT_EHOLE, lt_irnm(n->op), n->line); break;
    case LT_IR_IMULH: mulh(s, n); break;
    case LT_IR_IDIV: case LT_IR_IREM: divmod(s, n); break;
    case LT_IR_IMIN: case LT_IR_IMAX: minmax(s, n); break;
    case LT_IR_SEL:   pick(s, n); break;
    case LT_IR_IADD: case LT_IR_ISUB: case LT_IR_IMUL:
    case LT_IR_BAND: case LT_IR_BOR:  case LT_IR_BXOR:
    case LT_IR_BSHL: case LT_IR_BSHR: case LT_IR_BSAR:
        alu(s, n); break;
    case LT_IR_FENCE: kfen(s, n); break;
    case LT_IR_BR: case LT_IR_BRC: case LT_IR_BRCU: case LT_IR_BRX:
    case LT_IR_RET: case LT_IR_EXIT: case LT_IR_BAR:
        ctrl(s, b, n, j);
        *closed = 1u;
        break;
    case LT_IR_TRAP:
        nope(s, LT_W_NOSTOP, LT_EHOLE, lt_irnm(n->op), n->line); break;
    default:
        lt_wput((n->op == (uint8_t)LT_IR_CALL) ? LT_W_NOCALL : LT_W_NOOP,
                LT_EHOLE, lt_irnm(n->op), n->line, n->op, n->ty);
        fail(s, LT_EHOLE);
        break;
    }
}

static uint32_t fvar(lt_kmod_t *s, uint32_t k)
{
    uint32_t id = nid(s);

    assert(s != NULL);
    assert(k < (uint32_t)LT_ST_COUNT);

    if (s->zid[k] == 0u)
        return res1(s, LT_SO_VARIABLE, s->fpt[k], LT_SV_STORAGECLASS_FUNCTION);
    hd(s, LT_SO_VARIABLE, 5u);
    wr(s, s->fpt[k]); wr(s, id); wr(s, LT_SV_STORAGECLASS_FUNCTION);
    wr(s, s->zid[k]);
    return id;
}

static uint32_t lmvar(lt_kmod_t *s)
{
    uint32_t id = nid(s);

    assert(s != NULL);
    assert(s->lmp != 0u && s->lmz != 0u);

    hd(s, LT_SO_VARIABLE, 5u);
    wr(s, s->lmp); wr(s, id); wr(s, LT_SV_STORAGECLASS_FUNCTION);
    wr(s, s->lmz);
    return id;
}

static void vars(lt_kmod_t *s, const lt_blk_t *b)
{
    uint32_t fu32 = s->fpt[LT_ST_U32];

    assert(s != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    if (s->sflow == 0u)
        s->state = res1(s, LT_SO_VARIABLE, fu32,
                        LT_SV_STORAGECLASS_FUNCTION);
    if (s->nbar != 0u)
        s->fin = res1(s, LT_SO_VARIABLE, fu32, LT_SV_STORAGECLASS_FUNCTION);
    if (s->flag & F_LM) s->lmv = lmvar(s);
    if (s->nexec != 0u) {
        s->exv = res1(s, LT_SO_VARIABLE, fu32, LT_SV_STORAGECLASS_FUNCTION);
        for (uint32_t k = 0; k < LT_MAX_KDEP; k++)
            s->esv[k] = res1(s, LT_SO_VARIABLE, fu32,
                             LT_SV_STORAGECLASS_FUNCTION);
    }

    for (uint32_t v = 0; v < b->nval; v++) {
        uint32_t k;

        s->vid[v] = 0u;
        if (s->dty[v] == (uint8_t)LT_IT_NONE) continue;
        k = key(s->dty[v]);
        if (k >= (uint32_t)LT_ST_COUNT) {
            nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(s->dty[v]), 0u);
            continue;
        }
        s->vid[v] = fvar(s, k);
    }
}

static void head(lt_kmod_t *s, const lt_blk_t *b)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t hdr, sel;

    hd(s, LT_SO_FUNCTION, 5u);
    wr(s, s->tvoid); wr(s, s->main); wr(s, LT_SV_FUNCTIONCONTROL_NONE);
    wr(s, s->tfn);
    (void)lab(s);
    vars(s, b);
    ins2(s, LT_SO_STORE, s->state, s->skid[0]);
    if (s->nexec != 0u) ins2(s, LT_SO_STORE, s->exv, s->oid[LT_ST_U32]);
    if (s->nbar != 0u) {
        ins2(s, LT_SO_STORE, s->fin, s->zid[LT_ST_U32]);
        ins2(s, LT_SO_STORE, s->livev, s->kn);
    }

    s->ltop   = nid(s);
    s->lcont  = nid(s);
    s->lexit  = nid(s);
    s->smerge = nid(s);
    hdr       = nid(s);
    for (uint32_t j = 0; j < s->nseg; j++) s->slid[j] = nid(s);

    ins1(s, LT_SO_BRANCH, s->ltop);
    ins1(s, LT_SO_LABEL, s->ltop);
    ins3(s, LT_SO_LOOPMERGE, s->lexit, s->lcont, LT_SV_LOOPCONTROL_NONE);
    ins1(s, LT_SO_BRANCH, hdr);
    ins1(s, LT_SO_LABEL, hdr);
    if (s->nbar != 0u) {
        ins3(s, LT_SO_CONTROLBARRIER, s->kscw, s->kscw, s->ksemb);
        s->lval = res1(s, LT_SO_LOAD, u32, s->livev);
    }
    sel = res1(s, LT_SO_LOAD, u32, s->state);
    ins2(s, LT_SO_SELECTIONMERGE, s->smerge, LT_SV_SELECTIONCONTROL_NONE);
    hd(s, LT_SO_SWITCH, 3u + 2u * s->nseg);
    wr(s, sel); wr(s, s->smerge);
    for (uint32_t j = 0; j < s->nseg; j++) { wr(s, j); wr(s, s->slid[j]); }
}

static void body(lt_kmod_t *s, const lt_blk_t *b)
{
    for (uint32_t j = 0; j < s->nseg; j++) {
        uint32_t end    = (j + 1u < s->nseg) ? s->sst[j + 1u] : b->nins;
        uint32_t closed = 0u;

        ins1(s, LT_SO_LABEL, s->slid[j]);
        for (uint32_t i = s->sst[j]; i < end && i < b->nins; i++) {
            s->cop = b->ins[i].op;
            s->cln = b->ins[i].line;
            step(s, b, &b->ins[i], i, j, &closed);
        }
        s->cop = lt_ir_opn;
        if (closed == 0u) {
            ins2(s, LT_SO_STORE, s->state, stid(s, j + 1u));
            ins1(s, LT_SO_BRANCH, s->smerge);
        }
    }
}

static void tail(lt_kmod_t *s)
{
    uint32_t u32 = s->tid[LT_ST_U32];
    uint32_t bl  = s->tid[LT_ST_BOOL];
    uint32_t d;

    ins1(s, LT_SO_LABEL, s->smerge);
    ins1(s, LT_SO_BRANCH, s->lcont);
    ins1(s, LT_SO_LABEL, s->lcont);
    if (s->nbar != 0u) {
        uint32_t f = res1(s, LT_SO_LOAD, u32, s->fin);

        ins3(s, LT_SO_CONTROLBARRIER, s->kscw, s->kscw, s->ksemb);
        (void)res4(s, LT_SO_ATOMICISUB, u32, s->livev, s->kscw,
                   s->zid[LT_ST_U32], f);
        ins2(s, LT_SO_STORE, s->fin, s->zid[LT_ST_U32]);
        d = res2(s, LT_SO_IEQUAL, bl, s->lval, s->zid[LT_ST_U32]);
    } else {
        uint32_t st = res1(s, LT_SO_LOAD, u32, s->state);

        d = res2(s, LT_SO_IEQUAL, bl, st, s->kdone);
    }
    ins3(s, LT_SO_BRANCHCONDITIONAL, d, s->lexit, s->ltop);
    ins1(s, LT_SO_LABEL, s->lexit);
    ins0(s, LT_SO_RETURN);
    ins0(s, LT_SO_FUNCTIONEND);
}

/* ---- Body, nested ---- */

static void sshut(lt_kmod_t *s, uint32_t j)
{
    assert(s != NULL);
    assert(j <= s->snum);

    while (s->nsstk > 0u && cend(s, s->sstk[s->nsstk - 1u]) == j) {
        uint32_t c = s->sstk[--s->nsstk], nx;

        nx = (s->nsstk > 0u && cend(s, s->sstk[s->nsstk - 1u]) == j)
             ? cmid(s, s->sstk[s->nsstk - 1u]) : slab(s, j);
        if ((c & 1u) == 0u) {
            ins1(s, LT_SO_LABEL, s->slpi[c >> 1] + 1u);
            ins1(s, LT_SO_BRANCH, s->slpi[c >> 1]);
        }
        ins1(s, LT_SO_LABEL, cmid(s, c));
        ins1(s, LT_SO_BRANCH, nx);
    }
}

static void shead(lt_kmod_t *s, const lt_blk_t *b)
{
    assert(s != NULL && b != NULL);
    assert(s->nbar == 0u && s->snum > 0u);

    hd(s, LT_SO_FUNCTION, 5u);
    wr(s, s->tvoid); wr(s, s->main); wr(s, LT_SV_FUNCTIONCONTROL_NONE);
    wr(s, s->tfn);
    (void)lab(s);
    vars(s, b);
    if (s->nexec != 0u) ins2(s, LT_SO_STORE, s->exv, s->oid[LT_ST_U32]);

    for (uint32_t j = 0; j < s->snum; j++) s->slid[j] = nid(s);
    for (uint32_t j = 0; j < s->snum; j++) {
        s->slpi[j] = 0u;
        s->ssmi[j] = 0u;
        if (s->send[j] != 0u) {
            s->slpi[j] = nid(s);
            (void)nid(s);
            (void)nid(s);
        }
        if (s->smrg[j] != 0u) s->ssmi[j] = nid(s);
    }
    s->kend = nid(s);
    ins1(s, LT_SO_BRANCH, slab(s, 0u));
}

static void sbody(lt_kmod_t *s, const lt_blk_t *b)
{
    assert(s != NULL && b != NULL);
    assert(s->snum > 0u && s->snum <= LT_MAX_SSEG);

    s->nsstk = 0u;
    for (uint32_t j = 0; j < s->snum; j++) {
        uint32_t o = s->sord[j];
        uint32_t e = (o + 1u < s->nseg) ? s->sst[o + 1u] : b->nins;
        uint32_t closed = 0u;

        sshut(s, j);
        if (s->send[j] != 0u) {
            assert(s->nsstk < LT_MAX_SNEST);
            ins1(s, LT_SO_LABEL, s->slpi[j]);
            ins3(s, LT_SO_LOOPMERGE, s->slpi[j] + 2u, s->slpi[j] + 1u,
                 LT_SV_LOOPCONTROL_NONE);
            ins1(s, LT_SO_BRANCH, s->slid[j]);
            s->sstk[s->nsstk++] = (uint16_t)(2u * j);
        }
        if (s->smrg[j] != 0u) {
            assert(s->nsstk < LT_MAX_SNEST);
            s->sstk[s->nsstk++] = (uint16_t)(2u * j + 1u);
        }
        ins1(s, LT_SO_LABEL, s->slid[j]);
        for (uint32_t i = s->sst[o]; i < e && i < b->nins; i++) {
            s->cop = b->ins[i].op;
            s->cln = b->ins[i].line;
            step(s, b, &b->ins[i], i, j, &closed);
        }
        s->cop = lt_ir_opn;
        if (closed == 0u) ins1(s, LT_SO_BRANCH, sfwd(s, j, s->sfa[j]));
    }
    sshut(s, s->snum);
    ins1(s, LT_SO_LABEL, s->kend);
    ins0(s, LT_SO_RETURN);
    ins0(s, LT_SO_FUNCTIONEND);
}

static void func(lt_kmod_t *s, const lt_blk_t *b)
{
    assert(s != NULL && b != NULL);
    assert(s->sflow == 0u || s->nbar == 0u);

    if (s->sflow != 0u) {
        shead(s, b);
        sbody(s, b);
        return;
    }
    head(s, b);
    body(s, b);
    tail(s);
}

/* ---- Entry ---- */

const char *
lt_kfnm(uint32_t w)
{
    assert(w < (uint32_t)LT_SF_COUNT);
    assert((uint32_t)LT_SF_COUNT == 8u);

    switch (w) {
    case LT_SF_OK:    return "nested";
    case LT_SF_BAR:   return "a barrier resumes lanes in rounds";
    case LT_SF_LANE:  return "a lane operation reads its neighbours";
    case LT_SF_LBL:   return "a branch names no segment";
    case LT_SF_CROSS: return "the regions overlap rather than nest";
    case LT_SF_DEEP:  return "nested deeper than the stack holds";
    case LT_SF_EDGE:  return "an edge no construct carries";
    case LT_SF_DEAD:  return "a segment nothing reaches";
    default:          return "?";
    }
}

void
lt_kini(lt_kmod_t *s)
{
    uint32_t g;

    assert(s != NULL);
    g = s->gen;
    memset(s, 0, sizeof(*s));
    s->gen = g + 1u;
}

lt_res_t
lt_kemit(lt_kmod_t *s, const lt_blk_t *b, const uint32_t *lsz)
{
    assert(s != NULL && b != NULL && lsz != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    if (b->nval > LT_MAX_BVAL || b->nlbl > LT_MAX_BLBL
        || b->nins > LT_MAX_BINS) return LT_EFULL;
    if (lt_bfix(b) != LT_OK) return LT_EHOLE;
    if (lt_bdef(b) != LT_OK) return LT_EHOLE;

    s->nword = 0u;
    s->nid   = 0u;
    s->nerr  = 0u;
    s->res   = LT_OK;
    s->full  = 0u;
    s->cap   = 0u;
    s->nkp   = 0u;
    s->nexec = 0u;
    s->edep  = 0u;
    s->cop   = lt_ir_opn;
    s->cln   = 0u;
    s->nval  = b->nval;
    s->wave  = b->wave;
    s->nlane = 0u;
    s->sflow = 0u;
    s->sfwhy = 0u;

    defs(s, b);
    scan(s, b);
    segs(s, b);
    if ((lt_copt() & LT_OF_SPVFLOW) != 0u && flowok(s, b) != 0) s->sflow = 1u;
    ids(s);

    wr(s, LT_SPV_MAGIC);
    wr(s, LT_SPV_VER);
    wr(s, 0u);
    wr(s, 0u);
    wr(s, 0u);

    front(s, lsz);
    deco(s);
    types(s);
    builtin(s, lsz);
    memory(s, b, lsz);
    konst(s, b);
    func(s, b);

    if (s->nword > 3u) s->word[3] = s->nid + 1u;
    s->gen++;

    if (s->full != 0u) return LT_EFULL;
    if ((s->cap & LT_SC_SUBGRP) == 0u) s->wave = 0u;
    if (s->edep != 0u) return LT_EBAD;
    return (s->nerr == 0u) ? LT_OK : s->res;
}
