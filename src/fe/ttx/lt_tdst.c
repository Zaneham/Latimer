/*
 * lt_tdst.c — SFPLOAD and SFPSTORE against Dst.
 *
 * Dst is sixteen thousand sixteen-bit cells the launch hands over, and one
 * instruction moves a lane-shaped slice of it. The address comes from the
 * configuration model, so nothing here guesses.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_ttx.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Emission ---- */

static int32_t put(lt_tlw_t *g, uint32_t op, lt_itype_t ty, const int32_t *a,
                   uint32_t na, int64_t im, uint32_t at)
{
    assert(g != NULL && a != NULL);
    assert(na <= LT_MAX_LARG);

    for (uint32_t k = 0; k < na; k++)
        if (a[k] == LT_V_NONE) return LT_V_NONE;
    if (lt_bemit(g->b, op, ty, a, na, im, at) != LT_OK) return LT_V_NONE;
    return a[0];
}

static int32_t kon(lt_tlw_t *g, int64_t v, lt_itype_t ty, uint32_t at)
{
    int32_t a[1];

    assert(g != NULL);
    assert(ty < LT_IT_COUNT);

    a[0] = lt_bval(g->b);
    return put(g, LT_IR_CONST, ty, a, 1u, v, at);
}

static int32_t un(lt_tlw_t *g, uint32_t op, lt_itype_t ty, int32_t s, uint32_t at)
{
    int32_t a[2];

    assert(g != NULL);
    assert(ty < LT_IT_COUNT);

    a[0] = lt_bval(g->b);
    a[1] = s;
    return put(g, op, ty, a, 2u, 0, at);
}

static int32_t cvun(lt_tlw_t *g, lt_itype_t ty, lt_itype_t st, int32_t s,
                    uint32_t at)
{
    int32_t a[2];

    assert(g != NULL);
    assert(ty < LT_IT_COUNT && st < LT_IT_COUNT);

    a[0] = lt_bval(g->b);
    a[1] = s;
    return put(g, LT_IR_CVT, ty, a, 2u, LT_CPACK(LT_RM_RNE, st), at);
}

static int32_t bi(lt_tlw_t *g, uint32_t op, lt_itype_t ty, int32_t s, int64_t k,
                  uint32_t at)
{
    int32_t a[3];

    assert(g != NULL);
    assert(ty < LT_IT_COUNT);

    a[0] = lt_bval(g->b);
    a[1] = s;
    a[2] = kon(g, k, ty, at);
    return put(g, op, ty, a, 3u, 0, at);
}

static int32_t bv(lt_tlw_t *g, uint32_t op, lt_itype_t ty, int32_t s, int32_t t,
                  uint32_t at)
{
    int32_t a[3];

    assert(g != NULL);
    assert(ty < LT_IT_COUNT);

    a[0] = lt_bval(g->b);
    a[1] = s;
    a[2] = t;
    return put(g, op, ty, a, 3u, 0, at);
}

/* ---- Lane geometry ---- */

static int32_t offof(lt_tlw_t *g, uint32_t k, uint32_t at)
{
    int32_t a[1], l, x, y;

    assert(g != NULL);
    assert(k < LT_T_DSIZE);

    a[0] = lt_bval(g->b);
    l = put(g, LT_IR_SREG, LT_IT_U32, a, 1u, LT_SR_LANE, at);
    x = bi(g, LT_IR_BSHR, LT_IT_U32, l, 3, at);
    x = bi(g, LT_IR_BSHL, LT_IT_U32, x, 5, at);
    y = bi(g, LT_IR_BAND, LT_IT_U32, l, 7, at);
    y = bi(g, LT_IR_BSHL, LT_IT_U32, y, 2, at);
    x = bv(g, LT_IR_IADD, LT_IT_U32, x, y, at);
    return bi(g, LT_IR_IADD, LT_IT_U32, x, (int64_t)k, at);
}

static int32_t abase(lt_tlw_t *g, uint32_t at)
{
    int32_t a[1];

    assert(g != NULL);
    assert(g->b != NULL);

    a[0] = lt_bval(g->b);
    return put(g, LT_IR_SREG, LT_IT_U64, a, 1u, LT_SR_ACC, at);
}

/* ---- Dst word shuffles ---- */

static int32_t dec16(lt_tlw_t *g, int32_t w, uint32_t at)
{
    int32_t s, e, m;

    assert(g != NULL);
    assert(g->b != NULL);

    s = bi(g, LT_IR_BAND, LT_IT_U32, w, 0x8000, at);
    e = bi(g, LT_IR_BAND, LT_IT_U32, w, 0xFF, at);
    e = bi(g, LT_IR_BSHL, LT_IT_U32, e, 7, at);
    m = bi(g, LT_IR_BSHR, LT_IT_U32, w, 8, at);
    m = bi(g, LT_IR_BAND, LT_IT_U32, m, 0x7F, at);
    s = bv(g, LT_IR_BOR, LT_IT_U32, s, e, at);
    return bv(g, LT_IR_BOR, LT_IT_U32, s, m, at);
}

static int32_t enc16(lt_tlw_t *g, int32_t h, uint32_t at)
{
    int32_t s, e, m;

    assert(g != NULL);
    assert(g->b != NULL);

    s = bi(g, LT_IR_BAND, LT_IT_U32, h, 0x8000, at);
    e = bi(g, LT_IR_BSHR, LT_IT_U32, h, 7, at);
    e = bi(g, LT_IR_BAND, LT_IT_U32, e, 0xFF, at);
    m = bi(g, LT_IR_BAND, LT_IT_U32, h, 0x7F, at);
    m = bi(g, LT_IR_BSHL, LT_IT_U32, m, 8, at);
    s = bv(g, LT_IR_BOR, LT_IT_U32, s, m, at);
    return bv(g, LT_IR_BOR, LT_IT_U32, s, e, at);
}

static int32_t ftz(lt_tlw_t *g, int32_t v, uint32_t at)
{
    int32_t a[4], e, s, p;

    assert(g != NULL);
    assert(g->b != NULL);

    e = bi(g, LT_IR_BAND, LT_IT_U32, v, 0x7F800000, at);
    s = bi(g, LT_IR_BAND, LT_IT_U32, v, (int64_t)0x80000000u, at);
    a[0] = lt_bval(g->b);
    a[1] = e;
    a[2] = kon(g, 0, LT_IT_U32, at);
    p = put(g, LT_IR_CMP, LT_IT_U32, a, 3u, (int64_t)LT_CM_NE, at);
    a[0] = lt_bval(g->b);
    a[1] = v;
    a[2] = s;
    a[3] = p;
    return put(g, LT_IR_SEL, LT_IT_U32, a, 4u, 0, at);
}

/* ---- Memory ---- */

static int32_t ld16(lt_tlw_t *g, int32_t b, int32_t o, uint32_t at)
{
    int32_t a[3];

    assert(g != NULL);
    assert(g->b != NULL);

    a[0] = lt_bval(g->b);
    a[1] = b;
    a[2] = o;
    if (put(g, LT_IR_LOAD, LT_IT_U16, a, 3u, 0, at) == LT_V_NONE) return LT_V_NONE;
    return cvun(g, LT_IT_U32, LT_IT_U16, a[0], at);
}

static lt_res_t st16(lt_tlw_t *g, int32_t b, int32_t o, int32_t v, uint32_t at)
{
    int32_t a[3];

    assert(g != NULL);
    assert(g->b != NULL);

    a[0] = b;
    a[1] = o;
    a[2] = cvun(g, LT_IT_U16, LT_IT_U32, v, at);
    return put(g, LT_IR_STORE, LT_IT_U16, a, 3u, 0, at) == LT_V_NONE
           ? LT_EFULL : LT_OK;
}

/* ---- Conversions ---- */

static int32_t ldcv(lt_tlw_t *g, const lt_tdst_t *d, int32_t b, int32_t o,
                    int32_t o2, int32_t old, uint32_t at)
{
    int32_t w, x;

    assert(g != NULL && d != NULL);
    assert(d->bits == 0u || d->bits == 16u || d->bits == 32u);

    if (d->conv == (uint8_t)LT_TD_ZERO) return kon(g, 0, LT_IT_U32, at);
    w = ld16(g, b, o, at);
    if (d->conv == (uint8_t)LT_TD_RAW)  return un(g, LT_IR_MOV, LT_IT_U32, w, at);
    if (d->conv == (uint8_t)LT_TD_HI)   return bi(g, LT_IR_BSHL, LT_IT_U32, w, 16, at);
    if (d->conv == (uint8_t)LT_TD_BF16) {
        x = dec16(g, w, at);
        return bi(g, LT_IR_BSHL, LT_IT_U32, x, 16, at);
    }
    if (d->conv == (uint8_t)LT_TD_RAWLO) {
        x = bi(g, LT_IR_BAND, LT_IT_U32, old, (int64_t)0xFFFF0000u, at);
        return bv(g, LT_IR_BOR, LT_IT_U32, x, w, at);
    }
    if (d->conv == (uint8_t)LT_TD_RAWHI) {
        x = bi(g, LT_IR_BAND, LT_IT_U32, old, 0xFFFF, at);
        w = bi(g, LT_IR_BSHL, LT_IT_U32, w, 16, at);
        return bv(g, LT_IR_BOR, LT_IT_U32, w, x, at);
    }
    x = dec16(g, w, at);
    x = bi(g, LT_IR_BSHL, LT_IT_U32, x, 16, at);
    return bv(g, LT_IR_BOR, LT_IT_U32, x, ld16(g, b, o2, at), at);
}

static lt_res_t stcv(lt_tlw_t *g, const lt_tdst_t *d, int32_t b, int32_t o,
                     int32_t o2, int32_t v, uint32_t at)
{
    int32_t t, h;

    assert(g != NULL && d != NULL);
    assert(d->bits == 16u || d->bits == 32u);

    if (d->conv == (uint8_t)LT_TD_ZERO)
        return st16(g, b, o, kon(g, 0, LT_IT_U32, at), at);
    if (d->conv == (uint8_t)LT_TD_LO) return st16(g, b, o, v, at);
    if (d->conv == (uint8_t)LT_TD_HI16S)
        return st16(g, b, o, bi(g, LT_IR_BSHR, LT_IT_U32, v, 16, at), at);
    if (d->conv == (uint8_t)LT_TD_ROT32) {
        if (st16(g, b, o, v, at) != LT_OK) return LT_EFULL;
        return st16(g, b, o2, bi(g, LT_IR_BSHR, LT_IT_U32, v, 16, at), at);
    }
    if (d->conv == (uint8_t)LT_TD_RAW32) {
        if (st16(g, b, o, bi(g, LT_IR_BSHR, LT_IT_U32, v, 16, at), at) != LT_OK)
            return LT_EFULL;
        return st16(g, b, o2, v, at);
    }
    t = (d->conv == (uint8_t)LT_TD_ENC32) ? v : ftz(g, v, at);
    h = enc16(g, bi(g, LT_IR_BSHR, LT_IT_U32, t, 16, at), at);
    if (d->conv == (uint8_t)LT_TD_TOBF16) return st16(g, b, o, h, at);
    if (st16(g, b, o, h, at) != LT_OK) return LT_EFULL;
    return st16(g, b, o2, t, at);
}

/* ---- Entry ---- */

static int known(uint8_t cv, int st)
{
    if (st)
        return cv == (uint8_t)LT_TD_ZERO  || cv == (uint8_t)LT_TD_LO
            || cv == (uint8_t)LT_TD_HI16S || cv == (uint8_t)LT_TD_ROT32
            || cv == (uint8_t)LT_TD_RAW32 || cv == (uint8_t)LT_TD_ENC32
            || cv == (uint8_t)LT_TD_TOBF16 || cv == (uint8_t)LT_TD_TOFP32;
    return cv == (uint8_t)LT_TD_ZERO  || cv == (uint8_t)LT_TD_RAW
        || cv == (uint8_t)LT_TD_HI    || cv == (uint8_t)LT_TD_BF16
        || cv == (uint8_t)LT_TD_RAWLO || cv == (uint8_t)LT_TD_RAWHI
        || cv == (uint8_t)LT_TD_FP32;
}

lt_res_t
lt_tdlo(lt_tlw_t *g, const lt_tinst_t *i, uint32_t at)
{
    lt_tdst_t d;
    int32_t   o, o2, b, r, v;
    uint32_t  k, n = 0u;
    lt_res_t  rc;
    int       st;

    assert(g != NULL && i != NULL);
    assert(g->b != NULL && g->vm != NULL);

    st = (i->mnem != NULL && strcmp(i->mnem, "SFPSTORE") == 0);
    rc = lt_tcadr(&g->cfg, i, at, st, &d);
    if (rc != LT_OK) return rc;
    if (!known(d.conv, st))
        return LT_WHY(LT_W_DSTFMT, LT_EHOLE, lt_ttx_cvnm[d.conv], at, (uint32_t)st, 0u);

    for (k = 0; k < i->nf && k < LT_MAX_TF; k++)
        if (i->fnm[k] != NULL && strcmp(i->fnm[k], "lreg_ind") == 0) n = i->fv[k];
    if (n >= (st ? 11u : 8u))
        return LT_WHY(LT_W_NOREG, LT_EHOLE, "lreg_ind", at, n, st ? 11u : 8u);

    v = st ? lt_tlrd(g, n, LT_IT_U32, at) : lt_tlreg(g, n);
    if (v == LT_V_NONE) return LT_EFULL;
    b = abase(g, at);
    o = offof(g, (d.row * LT_T_DCOL + d.odd) * 2u, at);
    o2 = bi(g, LT_IR_IADD, LT_IT_U32, o, (int64_t)((d.row2 - d.row) * 32u), at);
    if (b == LT_V_NONE || o == LT_V_NONE || o2 == LT_V_NONE) return LT_EFULL;

    if (st) return stcv(g, &d, b, o, o2, v, at);
    r = ldcv(g, &d, b, o, o2, v, at);
    if (r == LT_V_NONE) return LT_EFULL;
    return put(g, LT_IR_MOV, LT_IT_U32, (int32_t[2]){ v, r }, 2u, 0, at)
           == LT_V_NONE ? LT_EFULL : LT_OK;
}
