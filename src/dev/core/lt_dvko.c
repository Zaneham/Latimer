/*
 * lt_dvko.c — what the device is holding.
 *
 * A dispatch names a kernel descriptor in mapped memory and nothing else,
 * the way hardware is handed one. The descriptor is read there and then,
 * the code reachable from its entry is measured, and the whole of it is
 * translated before the first wave runs.
 *
 * (c) 2026 Zane Hambly.
 */

#include "dvc.h"
#include "dvhost.h"
#include "lt_why.h"
#include "lt_obs.h"
#include "lt_gcn.h"
#include "lt_xlat.h"
#include "lt_emu.h"
#include "lt_ivm.h"

#include <string.h>
#include <assert.h>

/* ---- Scratch, one at a time ---- */

static lt_blk_t  BLK;
static HMOD      MOD;
static lt_nmod_t NMOD;
static lt_ndm_t  CMOD;
static lt_gkd_t  GKD;
static uint8_t   CUB[LT_MAX_NVIMG];
static lt_emu_t  EMU;
static lt_ivm_t  IVM;

#define PAGE 4096u

/* ---- The descriptor as hardware reads it ---- */

#define KD_GSZ     0x00u   /* per linux llvm_kd.h:283 */
#define KD_PSZ     0x04u   /* per linux llvm_kd.h:284 */
#define KD_KSZ     0x08u   /* per linux llvm_kd.h:285 */
#define KD_ENTRY   0x10u   /* per linux llvm_kd.h:287 */
#define KD_RSRC1   0x30u   /* per linux llvm_kd.h:290 */
#define KD_RSRC2   0x34u   /* per linux llvm_kd.h:291 */
#define KD_KPROP   0x38u   /* per linux llvm_kd.h:292 */
#define KD_ALIGN   256u

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

/* ---- How far the code reachable from the entry runs ---- */

static lt_res_t extent(const lt_dvst_t *d, const uint8_t *code, uint32_t max,
                       uint32_t *out)
{
    uint32_t  at = 0u;
    int64_t   far = -1;
    lt_inst_t i;
    lt_res_t  rc;

    assert(d != NULL);
    assert(out != NULL);

    for (uint32_t n = 0u; n < max / 4u && at < max; n++) {
        uint32_t w[LT_MAX_GDW + 1u];
        uint32_t avail = (max - at) / 4u;
        uint32_t take  = avail < LT_MAX_GDW + 1u ? avail : LT_MAX_GDW + 1u;
        int      ends;

        memcpy(w, code + at, take * 4u);
        rc = lt_gdec(&i, w, take, (lt_gtgt_t)lt_dvnod(d)->tgt);
        if (rc != LT_OK) return rc;

        if (i.flags & LT_F_REL) {
            int64_t t = (int64_t)at + (int64_t)i.len * 4 + (int64_t)i.simm * 4;
            if (t > far) far = t;
        }
        at += i.len * 4u;
        ends = (i.flags & LT_F_EXIT) != 0u
            || ((i.flags & LT_F_BRANCH) != 0u && (i.flags & LT_F_UNCOND) != 0u);
        if (ends && far < (int64_t)at) { *out = at; return LT_OK; }
    }
    return LT_WHY(LT_W_KEXTENT, LT_EBAD, "fetch", at, max, (uint32_t)far);
}

/* ---- Reading one in ---- */

static lt_res_t fetch(lt_dvst_t *d, uint32_t vmid, const lt_dbo_t *b,
                      uint64_t kd, lt_dkr_t *k)
{
    const uint8_t *p = lt_dvptr(d, vmid, kd, 64u);
    const uint8_t *e;
    uint64_t       eo, entry;
    uint32_t       size = 0u, span = 0u, max;
    lt_res_t       rc;

    assert(k != NULL);
    assert(KD_ALIGN > 0u);

    if (p == NULL) return LT_WHY(LT_W_KNOKD, LT_EBAD, "fetch", vmid,
                                 (uint32_t)(kd >> 32), (uint32_t)kd);
    eo    = (uint64_t)rd32(p + KD_ENTRY)
            | ((uint64_t)rd32(p + KD_ENTRY + 4u) << 32);
    entry = kd + eo;

    if ((entry & (KD_ALIGN - 1u)) != 0u)
        return LT_WHY(LT_W_KBADKD, LT_EBAD, "fetch", vmid, (uint32_t)eo, 0u);
    if (b != NULL) {
        if (entry < b->va || entry >= b->va + b->size)
            return LT_WHY(LT_W_KBADKD, LT_EBAD, "fetch", 0u, (uint32_t)eo,
                          (uint32_t)b->size);
        max = (uint32_t)((b->va + b->size - entry) & ~3ull);
    } else {
        max = PAGE - (uint32_t)(entry & (PAGE - 1u));
    }

    e = lt_dvptr(d, vmid, entry, max);
    if (e == NULL) return LT_WHY(LT_W_KNOKD, LT_EBAD, "fetch", vmid,
                                 (uint32_t)(entry >> 32), (uint32_t)entry);
    rc = extent(d, e, max, &size);
    if (rc != LT_OK) return rc;
    rc = lt_gspan(e, max, 0u, size, (lt_gtgt_t)lt_dvnod(d)->tgt, &span);
    if (rc != LT_OK) return rc;

    memset(k, 0, sizeof *k);
    k->kd    = kd;
    k->bo    = (b != NULL) ? b->handle : 0u;
    k->vmid  = vmid;
    k->entry = entry;
    k->size  = size;
    k->span  = span;
    k->gsz   = rd32(p + KD_GSZ);
    k->psz   = rd32(p + KD_PSZ);
    k->ksz   = rd32(p + KD_KSZ);
    k->rsrc1 = rd32(p + KD_RSRC1);
    k->rsrc2 = rd32(p + KD_RSRC2);
    k->kprop = (uint32_t)p[KD_KPROP] | ((uint32_t)p[KD_KPROP + 1u] << 8);
    (void)snprintf(k->name, sizeof k->name, "kd@%llx", (unsigned long long)kd);
    return LT_OK;
}

static lt_res_t admit(lt_dvst_t *d, const lt_dkr_t *k);

lt_res_t
lt_dvkf(lt_dvst_t *d, uint32_t vmid, uint64_t kd, const lt_dkr_t **out)
{
    const lt_dbo_t *b;
    lt_dkr_t       *k = NULL;
    lt_res_t        rc;

    assert(d != NULL);
    assert(out != NULL);

    *out = lt_dvkat(d, kd);
    if (*out != NULL) {
        rc = admit(d, *out);
        if (rc != LT_OK) { *out = NULL; return rc; }
        return LT_OK;
    }

    b = lt_dvat(d, kd, 64u);
    if (b == NULL && vmid == 0u)
        return LT_WHY(LT_W_KNOKD, LT_EBAD, "fetch", 0u, (uint32_t)kd,
                      d->nkr);
    if (b != NULL && (b->flags & LT_DB_EXEC) == 0u)
        return LT_WHY(LT_W_KBADKD, LT_EBAD, "fetch", 0u, (uint32_t)b->handle,
                      b->flags);

    for (uint32_t i = 0u; i < LT_MAX_DKRN; i++)
        if (d->kr[i].live == 0u) { k = &d->kr[i]; break; }
    if (k == NULL) return LT_WHY(LT_W_KKRNFULL, LT_EFULL, "fetch", 0u,
                                 d->nkr, LT_MAX_DKRN);

    rc = fetch(d, vmid, b, kd, k);
    if (rc != LT_OK) return rc;
    rc = admit(d, k);
    if (rc != LT_OK) return rc;
    k->live = 1u;
    d->nkr++;
    LT_OBS(LT_O_XLATE, (uint32_t)k->bo, kd, k->size);
    *out = k;
    return LT_OK;
}

/* ---- Forgetting ---- */

void
lt_dvkclr(lt_dvst_t *d, uint64_t bo)
{
    assert(d != NULL);
    assert(d->nkr <= LT_MAX_DKRN);

    for (uint32_t i = 0u; i < LT_MAX_DKRN; i++)
        if (d->kr[i].live != 0u && d->kr[i].bo == bo) {
            memset(&d->kr[i], 0, sizeof d->kr[i]);
            if (d->nkr > 0u) d->nkr--;
        }
}

void
lt_dvkinv(lt_dvst_t *d, uint64_t lo, uint64_t hi)
{
    assert(d != NULL);
    assert(lo <= hi);

    for (uint32_t i = 0u; i < LT_MAX_DKRN; i++)
        if (d->kr[i].live != 0u && d->kr[i].kd >= lo && d->kr[i].kd < hi) {
            memset(&d->kr[i], 0, sizeof d->kr[i]);
            if (d->nkr > 0u) d->nkr--;
        }
}

const lt_dkr_t *
lt_dvkat(const lt_dvst_t *d, uint64_t kd)
{
    assert(LT_MAX_DKRN > 0u);
    assert(d == NULL || d->nkr <= LT_MAX_DKRN);

    if (d == NULL) return NULL;
    for (uint32_t i = 0u; i < LT_MAX_DKRN; i++)
        if (d->kr[i].live != 0u && d->kr[i].kd == kd)
            return &d->kr[i];
    return NULL;
}

uint32_t
lt_dvnkr(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->nkr <= LT_MAX_DKRN);
    return d->nkr;
}

/* ---- Bringing one back to run it ---- */

static lt_res_t xlate(lt_dvst_t *d, const lt_dkr_t *k, lt_xreq_t *q)
{
    const uint8_t *code;

    assert(d != NULL);
    assert(k != NULL && q != NULL);

    code = lt_dvptr(d, k->vmid, k->entry, k->span);
    if (code == NULL)
        return LT_WHY(LT_W_KNOKD, LT_EBAD, k->name, k->vmid,
                      (uint32_t)k->entry, k->span);

    memset(&GKD, 0, sizeof GKD);
    GKD.size    = k->size;
    GKD.kprop   = k->kprop;
    GKD.rsrc1   = k->rsrc1;
    GKD.rsrc2   = k->rsrc2;
    GKD.groupsz = k->gsz;
    GKD.privsz  = k->psz;
    GKD.kargsz  = k->ksz;

    memset(q, 0, sizeof *q);
    q->isa  = LT_ISA_GCN;
    q->tgt  = lt_dvnod(d)->tgt;
    q->host = (uint32_t)lt_dveng(d);
    q->code = code;
    q->n    = k->span;
    q->gkd  = &GKD;
    q->name = k->name;

    return lt_xlate(&BLK, q);
}

/* ---- Whether the host can emit it, settled before anything is dispatched ---- */

static uint16_t lastwhy(uint16_t alt)
{
    uint32_t         n = lt_wn();
    const lt_wrec_t *r = (n > 0u) ? lt_wat(n - 1u) : NULL;

    assert(alt != 0u);
    assert(n <= LT_MAX_WHY || lt_wlost() > 0u);

    return (r != NULL && r->code != 0u) ? r->code : alt;
}

static lt_res_t admit(lt_dvst_t *d, const lt_dkr_t *k)
{
    lt_xkey_t key;
    lt_xreq_t q;
    lt_res_t  rc;

    assert(d != NULL);
    assert(k != NULL);

    rc = xlate(d, k, &q);
    if (rc != LT_OK) return rc;
    if (lt_xkeyq(&key, &q) == LT_OK && lt_xadq(&key, NULL) == LT_XA_OK)
        return LT_OK;

    rc = LT_EHOLE;
    switch (lt_dveng(d)) {
    case LT_LAENE_HOST:
        HINI(&MOD);
        rc = HEMIT(&MOD, &BLK);
        break;
    case LT_LAENE_CARD:
        lt_nini(&NMOD, k->name, lt_bnarg(&BLK));
        rc = lt_nemit(&NMOD, &BLK);
        break;
    case LT_LAENE_EMU:
        rc = lt_emkd(&EMU, &BLK, q.code, q.n, q.gkd, (lt_gtgt_t)q.tgt);
        if (rc == LT_OK) rc = lt_ivini(&IVM, &BLK);
        break;
    }
    (void)lt_xsay(&q, (rc == LT_OK) ? 0u : lastwhy(LT_W_NOOP));
    return rc;
}

lt_res_t
lt_dveml(lt_dvst_t *d, const lt_dkr_t *k)
{
    lt_xreq_t q;
    lt_res_t  rc;

    assert(k != NULL);
    assert(d != NULL);

    rc = xlate(d, k, &q);
    if (rc != LT_OK) return rc;
    rc = lt_xdisp(&BLK, &q);
    if (rc != LT_OK) return rc;
    rc = lt_emkd(&EMU, &BLK, q.code, q.n, q.gkd, (lt_gtgt_t)q.tgt);
    if (rc != LT_OK) return rc;
    return lt_ivini(&IVM, &BLK);
}

lt_res_t
lt_dvemr(lt_lnch_t *l, uint64_t seed)
{
    assert(l != NULL);
    assert(seed != 0u);

    EMU.seed = seed;
    return lt_emrun(&EMU, &IVM, l);
}

lt_res_t
lt_dvemit(lt_dvst_t *d, const lt_dkr_t *k, HMOD **out)
{
    lt_xreq_t q;
    lt_res_t  rc;

    assert(k != NULL);
    assert(out != NULL);

    rc = xlate(d, k, &q);
    if (rc != LT_OK) return rc;
    rc = lt_xdisp(&BLK, &q);
    if (rc != LT_OK) return rc;
    HINI(&MOD);
    rc = HEMIT(&MOD, &BLK);
    if (rc != LT_OK) return rc;
    *out = &MOD;
    return LT_OK;
}

lt_res_t
lt_dvcem(lt_dvst_t *d, const lt_dkr_t *k, lt_ndm_t **out)
{
    lt_xreq_t q;
    uint32_t  len = 0u;
    lt_res_t  rc;

    assert(k != NULL);
    assert(out != NULL);

    rc = xlate(d, k, &q);
    if (rc != LT_OK) return rc;
    rc = lt_xdisp(&BLK, &q);
    if (rc != LT_OK) return rc;
    lt_nini(&NMOD, k->name, lt_bnarg(&BLK));
    rc = lt_nemit(&NMOD, &BLK);
    if (rc != LT_OK) return rc;
    rc = lt_nvcub(CUB, (uint32_t)sizeof CUB, &len, &NMOD.k, NMOD.code,
                  NMOD.clen);
    if (rc != LT_OK) return rc;
    rc = lt_ndld(&CMOD, CUB, &NMOD.k);
    if (rc != LT_OK) return rc;
    *out = &CMOD;
    return LT_OK;
}
