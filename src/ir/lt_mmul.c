/*
 * lt_mmul.c — a matrix product across a wave.
 *
 * spec/ir/matrix.spec says which lane holds which element of A, B and D.
 * This reads that rather than knowing a shape, so a shape is a spec row.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_lane.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- One lane's register ---- */

static uint64_t word(const lt_lnch_t *l, uint64_t k, uint64_t off)
{
    uint64_t w = (l->xwid != 0u) ? l->xwid : 1u;
    uint64_t v = 0;

    assert(l->slab != 0u);
    assert((w & (w - 1u)) == 0u);

    memcpy(&v, (const void *)(uintptr_t)(l->slab + (k & ~(w - 1u)) * l->xstr
                                         + (k & (w - 1u)) * l->xlst + off),
           sizeof v);
    return v;
}

/* ---- One element out of the run ---- */

static uint64_t item(const lt_lnch_t *l, uint64_t k, uint64_t off,
                     uint32_t e, uint32_t ty)
{
    uint32_t b = lt_itbits(ty);
    uint32_t o = e * b;
    uint64_t w;

    assert(b == 8u || b == 16u || b == 32u);
    assert(o < 64u || l->xstp != 0u);

    w = word(l, k, off + (uint64_t)(o / 64u) * l->xstp);
    /* per cdna3-isa 7.1.4 */
    return (w >> (o % 64u)) & (((uint64_t)1 << b) - 1u);
}

static float h2f(uint64_t v)
{
    union { uint32_t u; float f; } c;
    uint32_t s = (uint32_t)((v >> 15) & 1u);
    uint32_t x = (uint32_t)((v >> 10) & 0x1Fu);
    uint32_t m = (uint32_t)(v & 0x3FFu);
    uint32_t k = 0u;

    assert(v <= 0xFFFFu);
    assert(x <= 31u);

    if (x == 31u)     c.u = (s << 31) | 0x7F800000u | (m << 13);
    else if (x != 0u) c.u = (s << 31) | ((x + 112u) << 23) | (m << 13);
    else if (m == 0u) c.u = s << 31;
    else {
        while ((m & 0x400u) == 0u && k < 11u) { m <<= 1; k++; }
        c.u = (s << 31) | ((113u - k) << 23) | ((m & 0x3FFu) << 13);
    }
    return c.f;
}

static float widen(uint64_t v, uint32_t ty)
{
    union { uint32_t u; float f; } c;

    assert(ty < LT_IT_COUNT);
    assert(lt_itbits(ty) == 16u || lt_itbits(ty) == 32u);

    if (ty == (uint32_t)LT_IT_BF16) { c.u = (uint32_t)v << 16; return c.f; }
    if (ty == (uint32_t)LT_IT_F16)  return h2f(v);
    c.u = (uint32_t)v;
    if (ty == (uint32_t)LT_IT_TF32) c.u &= 0xFFFFE000u;
    return c.f;
}

static int32_t sgn(uint64_t v, uint32_t ty)
{
    uint32_t b = lt_itbits(ty);
    uint64_t s = (uint64_t)1 << (b - 1u);

    assert(b != 0u && b <= 32u);
    assert(ty < LT_IT_COUNT);

    return (int32_t)(int64_t)((v ^ s) - s);
}

/* ---- The declared layout ---- */

static uint32_t sec(const lt_mlay_t *y, uint32_t l, uint32_t e)
{
    assert(y != NULL);
    assert(y->eb != 0u && y->dl != 0u);

    return y->cb * (e / y->eb) + y->cg * (l / y->dl) + (e % y->eb);
}

static uint64_t alane(const lt_mtx_t *x, uint64_t b, uint32_t i, uint32_t k)
{
    assert(x != NULL);
    assert(x->la.eb != 0u);

    return b + i + (uint64_t)x->la.dl * (k / x->la.eb);
}

static uint64_t blane(const lt_mtx_t *x, uint64_t b, uint32_t j, uint32_t k)
{
    assert(x != NULL);
    assert(x->lb.eb != 0u);

    return b + j + (uint64_t)x->lb.dl * (k / x->lb.eb);
}

/* ---- The two dot products ---- */

static float fdot(const lt_lnch_t *l, const lt_mtx_t *x, uint64_t b,
                  uint32_t i, uint32_t j)
{
    float r = 0.0f;

    assert(l != NULL && x != NULL);
    assert(x->k != 0u && x->k <= 64u);

    for (uint32_t k = 0; k < x->k; k++)
        r += widen(item(l, alane(x, b, i, k), l->xa,
                        k % x->la.eb, x->ta), x->ta)
           * widen(item(l, blane(x, b, j, k), l->xb,
                        k % x->lb.eb, x->tb), x->tb);
    return r;
}

static int32_t idot(const lt_lnch_t *l, const lt_mtx_t *x, uint64_t b,
                    uint32_t i, uint32_t j)
{
    int32_t r = 0;

    assert(l != NULL && x != NULL);
    assert(x->k != 0u && x->k <= 64u);

    for (uint32_t k = 0; k < x->k; k++)
        r += sgn(item(l, alane(x, b, i, k), l->xa,
                      k % x->la.eb, x->ta), x->ta)
           * sgn(item(l, blane(x, b, j, k), l->xb,
                      k % x->lb.eb, x->tb), x->tb);
    return r;
}

/* ---- One accumulator element of one lane ---- */

uint64_t
lt_mmul(const lt_lnch_t *l, uint64_t b, uint64_t n)
{
    const lt_mtx_t *x = (l->xsrc < lt_ir_mtxn) ? &lt_ir_mtx[l->xsrc] : NULL;
    union { uint32_t u; float f; } c;
    uint32_t ll, i, j;

    assert(l != NULL);
    assert(l->xlan < 32u);

    if (x == NULL) return 0u;
    if (n != (uint64_t)x->w || l->xlan >= x->nd) {
        lt_wput(LT_W_MATWAVE, LT_EHOLE, x->name, 0u, (uint32_t)n, x->w);
        return 0u;
    }
    ll = (uint32_t)(l->xcur - b);
    j  = ll % x->ld.dl;
    i  = sec(&x->ld, ll, (uint32_t)l->xlan);
    c.u = (uint32_t)word(l, l->xcur, l->xc);
    if (i >= x->m || j >= x->n) return c.u;
    if (lt_itcls(x->tc) != LT_TC_FLOAT)
        return (uint32_t)(idot(l, x, b, i, j) + (int32_t)c.u);
    c.f += fdot(l, x, b, i, j);
    return c.u;
}
