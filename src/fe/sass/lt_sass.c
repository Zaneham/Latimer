/*
 * lt_sass.c — NVIDIA SASS front end.
 *
 * A decoder over tables transcribed from Mesa's NAK encoder, Volta on.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_sass.h"
#include "lt_why.h"
#include <assert.h>
#include <string.h>

/* ---- Bits ---- */

static uint64_t bits(uint64_t lo, uint64_t hi, uint32_t hb, uint32_t lb)
{
    uint64_t v;
    uint32_t w = hb - lb + 1u;

    assert(hb < 128u);
    assert(hb - lb < 64u);

    if (lb >= 64u)      v = hi >> (lb - 64u);
    else if (hb < 64u)  v = lo >> lb;
    else                v = (lo >> lb) | (hi << (64u - lb));

    if (w < 64u) v &= (1ull << w) - 1ull;
    return v;
}

static uint64_t sbit(uint64_t lo, uint64_t hi, lt_sbit_t b)
{
    return bits(lo, hi, b.hi, b.lo);
}

/* ---- Sources ---- */

static void slot(lt_ssrc_t *s, uint32_t k, lt_skind_t kind,
                 uint64_t lo, uint64_t hi, uint32_t mods)
{
    const lt_sslot_t *sl;

    assert(s != NULL);
    assert(k < 3u);

    sl = &lt_sslot[mods == 2u ? 1u : 0u][k];
    s->kind = kind;

    switch (kind) {
    case LT_SK_REG:
        if ((sl->has & LT_SS_REG) != 0u) s->reg = (uint32_t)sbit(lo, hi, sl->reg);
        break;
    case LT_SK_IMM:
        if ((sl->has & LT_SS_IMM) != 0u) s->imm = (uint32_t)sbit(lo, hi, sl->imm);
        break;
    case LT_SK_CB:
        if ((sl->has & LT_SS_CBO) != 0u) s->cbo = (uint32_t)sbit(lo, hi, sl->cbo);
        if ((sl->has & LT_SS_CBI) != 0u) s->cbi = (uint32_t)sbit(lo, hi, sl->cbi);
        if ((sl->has & LT_SS_CX) != 0u)  s->cx  = (uint8_t)bits(lo, hi, sl->cx, sl->cx);
        if (s->cx != 0u && (sl->has & LT_SS_UR) != 0u)
            s->reg = (uint32_t)sbit(lo, hi, sl->ur);
        break;
    case LT_SK_UREG:
        if ((sl->has & LT_SS_UR) != 0u) s->reg = (uint32_t)sbit(lo, hi, sl->ur);
        if ((sl->has & LT_SS_CX) != 0u) s->cx  = (uint8_t)bits(lo, hi, sl->cx, sl->cx);
        break;
    case LT_SK_NONE:
    case LT_SK_COUNT:
        break;
    }

    if (mods == 3u) {
        if (k == 1u && kind != LT_SK_IMM)
            s->neg = (uint8_t)bits(lo, hi, sl->neg, sl->neg);
        return;
    }
    if (mods != 0u && kind != LT_SK_IMM) {
        if ((sl->has & LT_SS_NEG) != 0u) s->neg = (uint8_t)bits(lo, hi, sl->neg, sl->neg);
        if ((sl->has & LT_SS_ABS) != 0u) s->abs = (uint8_t)bits(lo, hi, sl->abs, sl->abs);
        if ((sl->has & LT_SS_SWZ) != 0u) s->swz = (uint8_t)sbit(lo, hi, sl->swz);
    }
}

static void alu(lt_sinst_t *out, const lt_si_t *e, uint64_t lo, uint64_t hi)
{
    lt_sform_t fm;

    assert(out != NULL);
    assert(out->form < 8u);

    fm = lt_sform[out->form];
    if ((e->srcs & 1u) != 0u)
        slot(&out->src[0], 0u, LT_SK_REG, lo, hi, e->mods);
    if (fm.bsrc < 3u && ((e->srcs >> fm.bsrc) & 1u) != 0u)
        slot(&out->src[fm.bsrc], 1u, fm.bkind, lo, hi, e->mods);
    if (fm.csrc < 3u && ((e->srcs >> fm.csrc) & 1u) != 0u)
        slot(&out->src[fm.csrc], 2u, LT_SK_REG, lo, hi, e->mods);
}

/* ---- Fields ---- */

static void fields(lt_sinst_t *out, const lt_si_t *e, uint64_t lo, uint64_t hi)
{
    assert(out != NULL);
    assert((uint32_t)e->fbase + e->fcnt <= lt_sfldn);

    for (uint32_t k = 0; k < e->fcnt; k++) {
        const lt_sfld_t f = lt_sfld[e->fbase + k];

        if (f.id >= LT_SN_COUNT) continue;
        out->f[f.id]  = bits(lo, hi, f.hi, f.lo);
        out->on[f.id] = 1u;
    }

    if (e->rel >= 0 && (uint32_t)e->rel < lt_sfldn) {
        const lt_sfld_t f = lt_sfld[e->rel];
        uint32_t w = (uint32_t)f.hi - f.lo + 1u;
        uint64_t s = 1ull << (w - 1u);
        uint64_t v = bits(lo, hi, f.hi, f.lo);

        out->rel = (int64_t)((v ^ s) - s);
    }
}

/* ---- Target ---- */

lt_res_t
lt_stgt(const lt_img_t *img, lt_stgt_t *out)
{
    uint32_t sm;

    assert(img != NULL && out != NULL);
    assert(LT_S_SM89 < LT_S_COUNT);

    /* per probe obj/crt/eflags.jrnl */
    sm   = (img->abi >= 8u) ? ((img->eflags >> 8) & 0xFFu)
                            : (img->eflags & 0xFFu);
    *out = LT_S_UNK;
    for (uint32_t i = 0; i < lt_stgtn; i++)
        if (lt_stgtsm[i] == sm) *out = (lt_stgt_t)(i + 1u);
    if (*out == LT_S_UNK)
        return LT_WHY(LT_W_BADTGT, LT_EISA, "target", 0u, sm,
                      lt_stgtsm[lt_stgtn - 1u]);
    return LT_OK;
}

/* ---- The entry an opcode lands on ---- */

const lt_si_t *
lt_sent(uint32_t op, lt_stgt_t sm)
{
    uint32_t form = (op >> 9) & 7u;

    assert(sm < LT_S_COUNT);
    assert(op < 0x1000u);

    if (sm == LT_S_UNK) return NULL;
    for (uint32_t i = 0; i < lt_smatn; i++) {
        const lt_smat_t m = lt_smat[i];
        const lt_si_t  *e;

        if ((op & m.mask) != m.sig) continue;
        if (m.idx >= lt_sinsn) continue;

        e = &lt_sins[m.idx];
        if ((uint32_t)sm < e->lo || (uint32_t)sm > e->hi) continue;
        if (e->fixed == 0u && ((e->forms >> form) & 1u) == 0u) continue;
        return e;
    }
    return NULL;
}

/* ---- Decode ---- */

lt_res_t
lt_sdec(lt_sinst_t *out, uint64_t lo, uint64_t hi, lt_stgt_t sm)
{
    const lt_si_t *e;
    uint32_t       op;

    assert(out != NULL);
    assert(sm < LT_S_COUNT);

    memset(out, 0, sizeof *out);
    if (sm == LT_S_UNK) return LT_W0(LT_W_BADTGT, LT_EISA);

    op        = (uint32_t)(lo & 0xFFFu);
    out->op   = op;
    out->form = (op >> 9) & 7u;

    e = lt_sent(op, sm);
    if (e == NULL) return LT_WHY(LT_W_NODECODE, LT_EHOLE, NULL, 0u, op, 0u);

    out->mnem  = e->mnem;
    out->flags = e->flags;
    if (e->fixed == 0u) alu(out, e, lo, hi);
    fields(out, e, lo, hi);
    return LT_OK;
}
