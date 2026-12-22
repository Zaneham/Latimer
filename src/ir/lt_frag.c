/*
 * lt_frag.c — a warp matrix multiply-accumulate, walked from its descriptor.
 *
 * spec/ir/frag.spec says which lane and item hold each element of A, B and D
 * as a mixed radix map. This reads d forward to learn the element a lane
 * writes, then reads a and b backward to gather the two multiplicands, so a
 * shape is a spec row rather than a case here. It is lt_mmul's twin over the
 * wider descriptor.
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

/* ---- One item out of a lane's run ---- */

static uint64_t item(const lt_lnch_t *l, const lt_frag_t *x, uint64_t lane,
                     uint64_t off, uint32_t e, uint32_t ty)
{
    uint32_t b   = lt_itbits(ty);
    uint32_t ipr = (uint32_t)x->rw / b;
    uint64_t w;

    assert(b == 8u || b == 16u || b == 32u);
    assert(ipr != 0u);

    w = word(l, lane, off + (uint64_t)(e / ipr) * l->xstp);
    return (w >> ((e % ipr) * b)) & (((uint64_t)1 << b) - 1u);
}

/* ---- The mixed radix map, forward and back ---- */

static void fwd(const lt_fmap_t *y, uint32_t lane, uint32_t e,
                uint32_t *i0, uint32_t *i1)
{
    uint32_t r0 = 0, r1 = 0;

    assert(y != NULL && i0 != NULL && i1 != NULL);
    assert(y->nt <= LT_FRAG_MAXT);

    for (uint32_t j = 0; j < y->nt; j++) {
        const lt_fterm_t *t = &y->t[j];
        uint32_t v = (t->src == LT_FG_LANE) ? lane : e;
        uint32_t d = (v >> t->sh) & ((1u << t->w) - 1u);

        if (t->idx == 0u) r0 |= d << t->at;
        else              r1 |= d << t->at;
    }
    *i0 = r0;
    *i1 = r1;
}

static void inv(const lt_fmap_t *y, uint32_t i0, uint32_t i1,
                uint32_t *lane, uint32_t *e)
{
    uint32_t rl = 0, re = 0;

    assert(y != NULL && lane != NULL && e != NULL);
    assert(y->nt <= LT_FRAG_MAXT);

    for (uint32_t j = 0; j < y->nt; j++) {
        const lt_fterm_t *t = &y->t[j];
        uint32_t s = (t->idx == 0u) ? i0 : i1;
        uint32_t d = (s >> t->at) & ((1u << t->w) - 1u);

        if (t->src == LT_FG_LANE) rl |= d << t->sh;
        else                      re |= d << t->sh;
    }
    *lane = rl;
    *e = re;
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

/* Round an f32 to f16, nearest-even, subnormals both ways, per the f16 rule
   in spec/ir/ops.spec. mma with an f16 accumulator is "at least half
   precision" with order and rounding unspecified, per ptx-isa-full 9.7.14.5,
   so the reference accumulates in f32 and rounds once, the IR's own f16 route. */
static uint32_t f2h(float f)
{
    union { float f; uint32_t u; } c;
    uint32_t u, s, m, r, rem, sh;
    int32_t  e;

    c.f = f;
    u = c.u;
    s = (u >> 16) & 0x8000u;
    e = (int32_t)((u >> 23) & 0xFFu);
    m = u & 0x7FFFFFu;

    assert(f == f || (u & 0x7FFFFFFFu) > 0x7F800000u);
    assert(s == 0u || s == 0x8000u);

    if (e == 255u) return (m != 0u) ? 0x7E00u : (s | 0x7C00u);
    e = e - 112;
    if (e >= 31) return s | 0x7C00u;
    if (e <= 0) {
        if (e < -10) return s;
        m |= 0x800000u;
        sh = (uint32_t)(14 - e);
        r = m >> sh;
        rem = m & ((1u << sh) - 1u);
        if (rem > (1u << (sh - 1u)) || (rem == (1u << (sh - 1u)) && (r & 1u))) r++;
        return s | r;
    }
    r = m >> 13;
    rem = m & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (r & 1u))) r++;
    return s | ((uint32_t)e << 10) | r;
}

/* An f32 accumulator squeezed into the accumulator type's register slot. */
static uint32_t narrow(float f, uint32_t ty)
{
    union { uint32_t u; float f; } c;

    assert(ty < LT_IT_COUNT);
    assert(lt_itbits(ty) == 16u || lt_itbits(ty) == 32u);

    if (ty == (uint32_t)LT_IT_F16) return f2h(f);
    c.f = f;
    return c.u;
}

static int32_t sgn(uint64_t v, uint32_t ty)
{
    uint32_t b = lt_itbits(ty);
    uint64_t s = (uint64_t)1 << (b - 1u);

    assert(b != 0u && b <= 32u);
    assert(ty < LT_IT_COUNT);

    return (int32_t)(int64_t)((v ^ s) - s);
}

/* ---- One accumulator element of one lane ---- */

static uint32_t elt(const lt_lnch_t *l, const lt_frag_t *x, uint64_t b,
                    uint32_t lane, uint32_t e, uint64_t cb, int flt)
{
    uint32_t row, col, la, ia, lb, ib;

    assert(l != NULL && x != NULL);
    assert(e < (uint32_t)x->nd);

    fwd(&x->d, lane, e, &row, &col);
    if (row >= x->m || col >= x->n) return (uint32_t)cb;
    if (flt) {
        float acc = widen(cb, x->tc);

        for (uint32_t k = 0; k < x->k; k++) {
            inv(&x->a, row, k, &la, &ia);
            inv(&x->b, k, col, &lb, &ib);
            acc += widen(item(l, x, b + la, l->xa, ia, x->ta), x->ta)
                 * widen(item(l, x, b + lb, l->xb, ib, x->tb), x->tb);
        }
        return narrow(acc, x->tc);
    }
    {
        int32_t acc = (int32_t)(uint32_t)cb;

        for (uint32_t k = 0; k < x->k; k++) {
            inv(&x->a, row, k, &la, &ia);
            inv(&x->b, k, col, &lb, &ib);
            acc += sgn(item(l, x, b + la, l->xa, ia, x->ta), x->ta)
                 * sgn(item(l, x, b + lb, l->xb, ib, x->tb), x->tb);
        }
        return (uint32_t)acc;
    }
}

/* One accumulator register of one lane: cw/tc elements packed low to high. */
uint64_t
lt_frag(const lt_lnch_t *l, uint64_t b, uint64_t n)
{
    const lt_frag_t *x = (l->xsrc < lt_ir_fragn) ? &lt_ir_frag[l->xsrc] : NULL;
    uint32_t ll, r, epr, tcb;
    uint64_t cw, out = 0u;
    int      flt;

    assert(l != NULL);

    if (x == NULL) return 0u;
    tcb = lt_itbits(x->tc);
    epr = (uint32_t)x->cw / tcb;

    assert(tcb == 16u || tcb == 32u);
    assert(epr != 0u);

    if (n != (uint64_t)x->w || l->xlan >= (uint64_t)x->nd / epr) {
        lt_wput(LT_W_MATWAVE, LT_EHOLE, x->name, 0u, (uint32_t)n, x->w);
        return 0u;
    }
    ll  = (uint32_t)(l->xcur - b);
    r   = (uint32_t)l->xlan;
    cw  = word(l, l->xcur, l->xc);
    flt = (lt_itcls(x->tc) == LT_TC_FLOAT);

    for (uint32_t h = 0; h < epr; h++) {
        uint64_t cb  = (cw >> (h * tcb)) & (((uint64_t)1 << tcb) - 1u);
        uint32_t res = elt(l, x, b, ll, r * epr + h, cb, flt);

        out |= (uint64_t)res << (h * tcb);
    }
    return out;
}
