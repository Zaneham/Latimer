/*
 * lt_prm.c — one parameter block, filled the same way for everyone.
 *
 * Both halves of a differential have to hand the kernel the identical
 * world or the difference means nothing, so the rule lives here and
 * nowhere else.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_prm.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Names ---- */

static const char *const KNM[LT_KK_COUNT] = {
    "nothing", "buffer", "value", "word", "runtime"
};

const char *
lt_kknm(lt_kkind_t k)
{
    assert((uint32_t)k < (uint32_t)LT_KK_COUNT);
    assert(KNM[LT_KK_HID] != NULL);

    return ((uint32_t)k < (uint32_t)LT_KK_COUNT) ? KNM[k] : KNM[LT_KK_NONE];
}

/* ---- Is the shape usable ---- */

lt_res_t
lt_kchk(const lt_kprm_t *p, const char *name)
{
    assert(p != NULL);
    assert(p->n <= LT_MAX_KPRM);

    if (p->n > LT_MAX_KPRM)
        return LT_WHY(LT_W_PRMFULL, LT_EFULL, name, 0u, p->n, LT_MAX_KPRM);
    if (p->size > LT_MAX_KBLK)
        return LT_WHY(LT_W_PRMOVER, LT_EFULL, name, 0u, p->size, LT_MAX_KBLK);

    for (uint32_t k = 0; k < p->n; k++) {
        uint32_t e = p->a[k].off + p->a[k].siz;

        if (p->a[k].siz == 0u || e < p->a[k].off || e > p->size)
            return LT_WHY(LT_W_PRMOVER, LT_EBAD, name, k, e, p->size);
        if (p->a[k].kind == LT_KK_NONE || p->a[k].kind >= LT_KK_COUNT)
            return LT_WHY(LT_W_PRMKIND, LT_EBAD, name, k,
                          (uint32_t)p->a[k].kind, 0u);
        for (uint32_t j = 0; j < k; j++)
            if (p->a[j].off < e && p->a[k].off < p->a[j].off + p->a[j].siz)
                return LT_WHY(LT_W_PRMOVER, LT_EBAD, name, k, p->a[k].off,
                              p->a[j].off);
    }
    return LT_OK;
}

/* ---- How many buffers it wants ---- */

static int isbuf(const lt_karg_t *a)
{
    assert(a != NULL);
    assert(a->siz != 0u);

    return a->kind == LT_KK_PTR
        || (a->kind == LT_KK_WORD && a->siz == 8u);
}

uint32_t
lt_kbufs(const lt_kprm_t *p)
{
    uint32_t n = 0u;

    assert(p != NULL);
    assert(p->n <= LT_MAX_KPRM);

    for (uint32_t k = 0; k < p->n && k < LT_MAX_KPRM; k++)
        if (isbuf(&p->a[k])) n++;
    return n;
}

uint32_t
lt_kgap(const lt_kprm_t *p, uint32_t span)
{
    uint32_t n = lt_kbufs(p);

    assert(p != NULL);
    assert(n <= LT_MAX_KPRM);

    if (n <= 1u) return span;
    return (span / n) & ~(LT_K_ALIGN - 1u);
}

/* ---- Filling it ---- */

static void wval(uint8_t *blk, uint32_t off, uint32_t siz, uint64_t v)
{
    assert(blk != NULL);
    assert(siz != 0u);

    for (uint32_t i = 0; i < siz && i < 8u; i++)
        blk[off + i] = (uint8_t)(v >> (i * 8u));
}

static lt_res_t hidv(uint8_t *blk, const lt_kprm_t *p, uint32_t k)
{
    const lt_karg_t *a = &p->a[k];
    uint32_t         h = (uint32_t)a->hid;

    assert(blk != NULL && p != NULL);
    assert(k < LT_MAX_KPRM);

    if (h >= (uint32_t)LT_KH_COUNT || a->siz > 4u)
        return LT_WHY(LT_W_PRMKIND, LT_EBAD, NULL, k, h, a->siz);
    if (p->grid[0] == 0u || p->grp[0] == 0u)
        return LT_WHY(LT_W_PRMHIDE, LT_EHOLE, NULL, k, a->off, a->siz);
    wval(blk, a->off, a->siz, (h < 3u) ? p->grid[h] : p->grp[h - 3u]);
    return LT_OK;
}

lt_res_t
lt_kfill(uint8_t *blk, uint32_t cap, uint32_t *used, const lt_kprm_t *p,
         uint64_t buf, uint32_t stride)
{
    uint32_t j = 0u;
    lt_res_t rc;

    assert(blk != NULL && p != NULL && used != NULL);
    assert(cap != 0u);

    *used = 0u;
    rc = lt_kchk(p, NULL);
    if (rc != LT_OK) return rc;
    if (p->size > cap)
        return LT_WHY(LT_W_PRMOVER, LT_EFULL, NULL, 0u, p->size, cap);

    memset(blk, 0, p->size);
    for (uint32_t k = 0; k < p->n && k < LT_MAX_KPRM; k++) {
        const lt_karg_t *a = &p->a[k];

        switch (a->kind) {
        case LT_KK_PTR:
            if (a->siz != 8u)
                return LT_WHY(LT_W_PRMKIND, LT_EBAD, NULL, k, a->siz, 8u);
            wval(blk, a->off, 8u, buf + (uint64_t)j++ * stride);
            break;
        case LT_KK_WORD:
            if (a->siz == 8u) wval(blk, a->off, 8u, buf + (uint64_t)j++ * stride);
            else              wval(blk, a->off, a->siz, LT_K_VALUE);
            break;
        case LT_KK_VAL:
            if (a->siz <= 8u) wval(blk, a->off, a->siz, LT_K_VALUE);
            break;
        case LT_KK_HID:
            rc = hidv(blk, p, k);
            if (rc != LT_OK) return rc;
            break;
        case LT_KK_NONE:
        case LT_KK_COUNT:
        default:
            return LT_WHY(LT_W_PRMKIND, LT_EBAD, NULL, k, (uint32_t)a->kind, 0u);
        }
    }
    *used = p->size;
    return LT_OK;
}
