/*
 * lt_evex.c — the EVEX prefix and the bytes after it.
 *
 * Four bytes of prefix carrying a register number spread across four fields,
 * a mask, a zeroing bit and one bit that means three different things. The
 * displacement is the part that goes quietly wrong, so its scale factor
 * comes out of a table generated from the SDM rather than out of the shape
 * of the operand.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_evex.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- The scale factor a disp8 is multiplied by ---- */

uint32_t
lt_evtup(uint8_t tup, uint8_t w, uint8_t bc, uint8_t ll)
{
    assert(w <= 1u);
    assert(bc <= 1u);

    if (tup >= (uint8_t)LT_XT_COUNT || ll > 2u) return 0u;
    for (uint32_t i = 0; i < lt_x86_tupn && i < (uint32_t)LT_XT_COUNT * 4u; i++) {
        const lt_xtupr_t *r = &lt_x86_tup[i];

        if ((uint8_t)r->tup != tup)  continue;
        if (r->w < 2u && r->w != w)  continue;
        if (r->b < 2u && r->b != bc) continue;
        return r->n[ll];
    }
    return 0u;
}

/* ---- What the caller may ask for ---- */

static int vsib(const lt_ev_t *e)
{
    assert(e != NULL);
    assert(LT_EV_NOX == 32u);

    return e->idx >= 16u && e->idx != LT_EV_NOX;
}

static int badreg(const lt_ev_t *e)
{
    assert(e != NULL);
    assert(LT_MAX_EVREG == 32u);

    if (e->reg >= LT_MAX_EVREG)                                return 1;
    if (e->vvv > LT_EV_NOV || e->idx > LT_EV_NOX)              return 1;
    if (e->aaa >= LT_MAX_EVMSK)                                return 1;
    if (e->adr == (uint8_t)LT_EA_REG && e->rm >= LT_MAX_EVREG) return 1;
    if (e->adr == (uint8_t)LT_EA_MEM && e->rm > LT_EV_NOB)     return 1;
    if (vsib(e) && e->vvv != LT_EV_NOV)                        return 1;
    return 0;
}

static int badform(const lt_ev_t *e)
{
    assert(e != NULL);
    assert(e->adr <= (uint8_t)LT_EA_RIP);

    if (e->map != 1u && e->map != 2u && e->map != 3u
        && e->map != 5u && e->map != 6u)           return 1; /* per intel-sdm 2.7.11.2 */
    if (e->pp > 3u || e->w > 1u)                   return 1;
    if (e->bc > 1u || e->z > 1u)                   return 1;
    if (e->ll > 2u && (e->bc == 0u || e->adr != (uint8_t)LT_EA_REG))
        return 1;                                            /* per intel-sdm 2.7.8 */
    if (e->ll > 3u)                                return 1;
    if (e->z != 0u && e->aaa == 0u)                return 1; /* per intel-sdm 2.7.11.3 */
    if (e->nimm > 1u)                              return 1;
    if (e->adr != (uint8_t)LT_EA_MEM)              return 0;
    if (e->scale != 1u && e->scale != 2u && e->scale != 4u && e->scale != 8u)
        return 1;
    return 0;
}

/* ---- Where the operand sits ---- */

static uint8_t sibsc(uint8_t s)
{
    assert(s == 1u || s == 2u || s == 4u || s == 8u);
    assert(LT_MAX_EVLN > 4u);

    if (s == 8u) return 3u;
    if (s == 4u) return 2u;
    return (uint8_t)(s == 2u);
}

static int wantsib(const lt_ev_t *e)
{
    assert(e != NULL);
    assert(e->adr == (uint8_t)LT_EA_MEM);

    return e->idx != LT_EV_NOX || e->rm == LT_EV_NOB || (e->rm & 7u) == 4u;
}

static uint8_t evx(const lt_ev_t *e)
{
    assert(e != NULL);
    assert(e->adr <= (uint8_t)LT_EA_RIP);

    if (e->adr == (uint8_t)LT_EA_REG) return (uint8_t)((e->rm >> 4) & 1u);
    if (e->adr == (uint8_t)LT_EA_RIP || e->idx == LT_EV_NOX) return 0u;
    return (uint8_t)((e->idx >> 3) & 1u);
}

static uint8_t evb(const lt_ev_t *e)
{
    assert(e != NULL);
    assert(e->adr <= (uint8_t)LT_EA_RIP);

    if (e->adr == (uint8_t)LT_EA_RIP || e->rm == LT_EV_NOB) return 0u;
    return (uint8_t)((e->rm >> 3) & 1u);
}

static uint8_t evmod(const lt_ev_t *e, uint32_t n, int32_t *d8)
{
    assert(e != NULL && d8 != NULL);
    assert(n != 0u);

    *d8 = 0;
    if (e->rm == LT_EV_NOB) return 0u;
    if (e->disp == 0 && (e->rm & 7u) != 5u) return 0u;
    if ((e->disp % (int32_t)n) == 0) {                     /* per intel-sdm 2.7.5 */
        int32_t q = e->disp / (int32_t)n;

        if (q >= -128 && q <= 127) { *d8 = q; return 1u; }
    }
    return 2u;
}

/* ---- The prefix ---- */

static void pfx3(uint8_t *o, const lt_ev_t *e)
{
    uint8_t r  = (uint8_t)((e->reg >> 3) & 1u);
    uint8_t rp = (uint8_t)((e->reg >> 4) & 1u);   /* per intel-sdm 2.7.2 */
    uint8_t v  = (uint8_t)(e->vvv & 15u);
    uint8_t hi = vsib(e) ? e->idx : e->vvv;
    uint8_t vp = (uint8_t)((hi >> 4) & 1u);

    assert(o != NULL && e != NULL);
    assert(e->map <= 7u);

    o[0] = (uint8_t)(((~((uint32_t)r) & 1u) << 7)
                     | ((~((uint32_t)evx(e)) & 1u) << 6)
                     | ((~((uint32_t)evb(e)) & 1u) << 5)
                     | ((~((uint32_t)rp) & 1u) << 4) | e->map);
    o[1] = (uint8_t)((uint32_t)e->w << 7 | ((~((uint32_t)v) & 15u) << 3)
                     | 4u | e->pp);
    o[2] = (uint8_t)((uint32_t)e->z << 7 | (uint32_t)e->ll << 5
                     | (uint32_t)e->bc << 4 | ((~((uint32_t)vp) & 1u) << 3)
                     | e->aaa);
    /* per intel-sdm 2.7.1 */
}

/* ---- The bytes after it ---- */

static uint32_t disp4(uint8_t *o, int32_t v)
{
    uint32_t d = (uint32_t)v;

    assert(o != NULL);
    assert(sizeof d == 4u);

    o[0] = (uint8_t)d;         o[1] = (uint8_t)(d >> 8);
    o[2] = (uint8_t)(d >> 16); o[3] = (uint8_t)(d >> 24);
    return 4u;
}

static uint32_t body(uint8_t *o, const lt_ev_t *e, uint8_t mod, int32_t d8)
{
    uint32_t k = 0u;
    uint8_t  b = (uint8_t)((e->rm == LT_EV_NOB) ? 5u : (e->rm & 7u));
    int      s = (e->adr == (uint8_t)LT_EA_MEM) && wantsib(e);
    int      w = (mod == 2u) || (e->adr == (uint8_t)LT_EA_RIP)
                 || (mod == 0u && e->rm == LT_EV_NOB);

    assert(o != NULL && e != NULL);
    assert(mod <= 3u);

    o[k++] = e->op;
    if (e->adr == (uint8_t)LT_EA_RIP)
        o[k++] = (uint8_t)(((e->reg & 7u) << 3) | 5u);
    else
        o[k++] = (uint8_t)((uint32_t)mod << 6 | ((e->reg & 7u) << 3)
                           | (s ? 4u : (mod == 3u ? (e->rm & 7u) : b)));
    if (s) {
        uint32_t x = (e->idx == LT_EV_NOX) ? 4u : (e->idx & 7u);
        uint32_t c = (e->idx == LT_EV_NOX) ? 0u : sibsc(e->scale);

        o[k++] = (uint8_t)(c << 6 | x << 3 | b);
    }
    if (mod == 1u) o[k++] = (uint8_t)d8;
    else if (w) k += disp4(&o[k], e->disp);
    if (e->nimm != 0u) o[k++] = e->imm;
    return k;
}

/* ---- One instruction ---- */

void
lt_evini(lt_ev_t *e)
{
    assert(e != NULL);
    assert(sizeof *e >= 8u);

    memset(e, 0, sizeof *e);
    e->map   = 1u;
    e->vvv   = LT_EV_NOV;
    e->idx   = LT_EV_NOX;
    e->scale = 1u;
    e->tup   = (uint8_t)LT_XT_FULLMEM;
}

uint32_t
lt_evenc(uint8_t *out, uint32_t cap, const lt_ev_t *e)
{
    uint8_t  buf[LT_MAX_EVLN];
    uint8_t  mod = 3u;
    uint32_t k;
    int32_t  d8 = 0;

    assert(out != NULL && e != NULL);
    assert(cap != 0u);

    if (badreg(e) || badform(e)) {
        lt_wput(LT_W_EVEXFORM, LT_EHOLE, "operand", e->op, e->map, e->reg);
        return 0u;
    }
    if (e->adr != (uint8_t)LT_EA_REG) {
        uint32_t n = lt_evtup(e->tup, e->w, e->bc, e->ll);

        if (n == 0u) {
            lt_wput(LT_W_EVEXFORM, LT_EHOLE, "tuple", e->op, e->tup, e->ll);
            return 0u;
        }
        mod = (e->adr == (uint8_t)LT_EA_RIP) ? 0u : evmod(e, n, &d8);
    }
    buf[0] = 0x62u;                                        /* per intel-sdm 2.7.1 */
    pfx3(&buf[1], e);
    k = 4u + body(&buf[4], e, mod, d8);
    if (k > cap) {
        lt_wput(LT_W_CODEFULL, LT_EFULL, "evex", k, cap, 0u);
        return 0u;
    }
    memcpy(out, buf, (size_t)k);
    return k;
}

/* ---- Can this machine run one ---- */

int
lt_evhas(void)
{
    assert(LT_MAX_EVREG == 32u);
    assert(LT_MAX_EVMSK == 8u);

#if defined(__x86_64__) || defined(_M_X64)
    return __builtin_cpu_supports("avx512f") != 0
        && __builtin_cpu_supports("avx512vl") != 0
        && __builtin_cpu_supports("avx512bw") != 0;
#else
    return 0;
#endif
}
