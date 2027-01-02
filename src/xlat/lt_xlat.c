/*
 * lt_xlat.c, translation, whole at load.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_xlat.h"
#include "lt_gcn.h"
#include "lt_sass.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- State ---- */

static lt_vmap_t vmap;
static lt_glow_t glw;
static lt_slw_t  slw;
static lt_gkd_t  gkd;
static lt_skd_t  skd;
static lt_tlw_t  tlw;
static lt_blk_t  vblk;

/* ---- One guest each ---- */

static lt_res_t xgcn(lt_blk_t *b, const lt_xreq_t *q)
{
    lt_res_t rc;

    assert(b != NULL && q != NULL);
    assert(q->isa == LT_ISA_GCN);

    if (q->gkd != NULL) {
        if (q->code == NULL || q->n == 0u || q->n < q->gkd->size)
            return LT_WHY(LT_W_BADBODY, LT_EBAD, q->name, 0u, q->n,
                          q->gkd->size);
        gkd = *q->gkd;
        gkd.code = 0u;
        lt_bini(b);
        lt_vini(&vmap);
        lt_glini(&glw, b, &vmap, (lt_gtgt_t)q->tgt);
        lt_glvw(&glw, NULL, q->code, q->n, 0u);
        return lt_gkern(&glw, q->code, gkd.size, &gkd);
    }
    if (q->img == NULL || q->name == NULL) return LT_EBAD;
    rc = lt_gkd(&gkd, q->img, q->name);
    if (rc != LT_OK) return rc;
    if (gkd.size == 0u || gkd.code > q->img->size
        || gkd.size > q->img->size - gkd.code)
        return LT_WHY(LT_W_BADBODY, LT_EBAD, q->name, gkd.code, gkd.size,
                      q->img->size);

    lt_bini(b);
    lt_vini(&vmap);
    lt_glini(&glw, b, &vmap, (lt_gtgt_t)q->tgt);
    lt_glvw(&glw, q->img, q->img->data, q->img->size, gkd.code);
    return lt_gkern(&glw, q->img->data + gkd.code, gkd.size, &gkd);
}

static lt_res_t xsass(lt_blk_t *b, const lt_xreq_t *q)
{
    lt_res_t rc;

    assert(b != NULL && q != NULL);
    assert(q->isa == LT_ISA_SASS);

    if (q->img == NULL || q->name == NULL) return LT_EBAD;
    rc = lt_skd(&skd, q->img, q->name, q->opt);
    if (rc != LT_OK) return rc;

    lt_bini(b);
    lt_vini(&vmap);
    lt_slini(&slw, b, &vmap, (lt_stgt_t)q->tgt, &skd);
    return lt_slimg(&slw, q->img, q->name);
}

static lt_res_t xptx(lt_blk_t *b, const lt_xreq_t *q)
{
    assert(b != NULL && q != NULL);
    assert(q->isa == LT_ISA_PTX);

    if (q->mod == NULL) return LT_EBAD;
    return lt_pkern(b, &vmap, q->mod, q->fn);
}

static lt_res_t xttx(lt_blk_t *b, const lt_xreq_t *q)
{
    lt_tinst_t i;
    uint32_t   n;

    assert(b != NULL && q != NULL);
    assert(q->isa == LT_ISA_TTX);

    if (q->code == NULL || q->n == 0u || (q->n & 3u) != 0u) return LT_EBAD;
    n = q->n / 4u;
    lt_bini(b);
    lt_vini(&vmap);
    lt_tlini(&tlw, b, &vmap, (lt_tarch_t)q->tgt);
    if (q->tcfg != NULL) tlw.cfg = *q->tcfg;
    for (uint32_t k = 0u; k < n; k++) {
        uint32_t w;
        lt_res_t rc;

        memcpy(&w, q->code + k * 4u, 4u);
        rc = lt_tdec(&i, w, (lt_tarch_t)q->tgt);
        if (rc != LT_OK) return rc;
        rc = lt_tlem(&tlw, &i, k);
        if (rc != LT_OK) return rc;
    }
    (void)lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, n);
    return LT_OK;
}

static uint32_t mix(uint32_t h, uint64_t v)
{
    assert(sizeof v == 8u);
    assert(LT_TS_COUNT <= 64u);

    for (uint32_t k = 0u; k < 8u; k++) {
        h ^= (uint32_t)(v >> (k * 8u)) & 0xFFu;
        h *= 16777619u;
    }
    return h;
}

static uint32_t cfgsum(const lt_tcfg_t *c)
{
    uint32_t h = 2166136261u;

    assert(c != NULL);
    assert(LT_TS_COUNT != 0u);

    h = mix(h, c->got);
    h = mix(h, (uint64_t)c->arch);
    for (uint32_t k = 0u; k < (uint32_t)LT_TS_COUNT; k++)
        if (lt_tcgot(c, k)) h = mix(h, ((uint64_t)k << 32) | c->v[k]);
    return h;
}

lt_res_t
lt_xfrsh(lt_blk_t *b, const lt_xreq_t *q)
{
    assert(b != NULL);
    assert(q != NULL);

    switch (q->isa) {
    case LT_ISA_GCN:   return xgcn(b, q);
    case LT_ISA_SASS:  return xsass(b, q);
    case LT_ISA_PTX:   return xptx(b, q);
    case LT_ISA_TTX:   return xttx(b, q);
    case LT_ISA_UNK:
    case LT_ISA_COUNT:
    default: break;
    }
    return LT_WHY(LT_W_XNOGUEST, LT_EHOLE, q->name, 0u, (uint32_t)q->isa,
                  (uint32_t)LT_ISA_COUNT);
}

/* ---- Identity ---- */

lt_res_t
lt_xkeyq(lt_xkey_t *k, const lt_xreq_t *q)
{
    const uint8_t *code = NULL;
    const char    *name = q->name;
    uint32_t       n = 0u, opt = q->opt;

    assert(k != NULL);
    assert(q != NULL);

    if (q->isa == LT_ISA_PTX) {
        if (q->mod == NULL || q->fn >= q->mod->nfn || q->fn >= LT_MAX_PFN)
            return LT_WHY(LT_W_NOFUNC, LT_EBAD, NULL, 0u, q->fn,
                          (q->mod != NULL) ? q->mod->nfn : 0u);
        code = (const uint8_t *)q->mod->text;
        n    = q->mod->size;
        name = q->mod->fns[q->fn].name;
        opt  = q->fn;
    } else if (q->code != NULL) {
        if (q->name == NULL) return LT_EBAD;
        code = q->code;
        n    = q->n;
        if (q->isa == LT_ISA_TTX && q->tcfg != NULL) opt = cfgsum(q->tcfg);
    } else {
        if (q->img == NULL || q->img->data == NULL || q->name == NULL)
            return LT_EBAD;
        code = q->img->data;
        n    = q->img->size;
    }
    if (code == NULL || n > LT_MAX_IMG) return LT_EBAD;
    lt_xkini(k, (uint32_t)q->isa, q->tgt, q->host, opt, name, code, n);
    return LT_OK;
}

/* ---- Translate ---- */

lt_res_t
lt_xlate(lt_blk_t *b, const lt_xreq_t *q)
{
    lt_xkey_t k;
    lt_res_t  rc;

    assert(b != NULL);
    assert(q != NULL);

    rc = lt_xkeyq(&k, q);
    if (rc != LT_OK) return rc;

    if (lt_xsget(b, &k) == LT_XS_HIT) {
        if (!lt_xvfyon()) return LT_OK;
        if (lt_xfrsh(&vblk, q) == LT_OK && lt_xbeq(&vblk, b)) return LT_OK;
        (void)LT_W1(LT_W_XDRIFT, LT_EBAD, k.name);
        return lt_xfrsh(b, q);
    }
    rc = lt_xfrsh(b, q);
    if (rc != LT_OK) return rc;
    (void)lt_xsput(&k, b);
    return LT_OK;
}

/* ---- Admission ---- */

lt_res_t
lt_xsay(const lt_xreq_t *q, uint16_t why)
{
    lt_xkey_t k;
    lt_res_t  rc;

    assert(q != NULL);
    assert(LT_MAX_XADM != 0u);

    rc = lt_xkeyq(&k, q);
    if (rc != LT_OK) return rc;
    lt_xadm(&k, why);
    return LT_OK;
}

lt_res_t
lt_xdisp(lt_blk_t *b, const lt_xreq_t *q)
{
    lt_xkey_t k;
    uint16_t  why = 0u;
    lt_res_t  rc;

    assert(b != NULL);
    assert(q != NULL);

    rc = lt_xkeyq(&k, q);
    if (rc != LT_OK) return rc;

    switch (lt_xadq(&k, &why)) {
    case LT_XA_OK:
        if (lt_xsget(b, &k) == LT_XS_HIT) return LT_OK;
        break;
    case LT_XA_NO:
        return LT_WHY(why, LT_EHOLE, k.name, 0u, 0u, 0u);
    case LT_XA_NONE:
        break;
    }
    return LT_W1(LT_W_XNOADM, LT_EHOLE, k.name);
}
