/*
 * lt_dvmem.c — the address space the runtime asks for and the device
 * remembers. The bytes live in the process; what is recorded here is which
 * ranges the device handed out and what may be done to them.
 *
 * (c) 2026 Zane Hambly.
 */

#include "dvc.h"
#include "lt_nvd.h"
#include "lt_why.h"
#include "lt_obs.h"
#include "kfd_ids.h"
#include <string.h>
#include <assert.h>

/* ---- Flags the runtime states and the device keeps ---- */

static uint32_t xlfl(uint32_t f)
{
    uint32_t o = 0u;

    if (f & LT_KC_ALLOC_MEM_FLAGS_VRAM)       o |= LT_DB_VRAM;
    if (f & LT_KC_ALLOC_MEM_FLAGS_GTT)        o |= LT_DB_GTT;
    if (f & LT_KC_ALLOC_MEM_FLAGS_USERPTR)    o |= LT_DB_USER;
    if (f & LT_KC_ALLOC_MEM_FLAGS_DOORBELL)   o |= LT_DB_DBELL;
    if (f & LT_KC_ALLOC_MEM_FLAGS_MMIO_REMAP) o |= LT_DB_MMIO;
    if (f & LT_KC_ALLOC_MEM_FLAGS_WRITABLE)   o |= LT_DB_WRITE;
    if (f & LT_KC_ALLOC_MEM_FLAGS_EXECUTABLE) o |= LT_DB_EXEC;
    return o;
}

static int over(uint64_t a, uint64_t an, uint64_t b, uint64_t bn)
{
    return a < b + bn && b < a + an;
}

static lt_dbo_t *slot(lt_dvst_t *d)
{
    for (uint32_t i = 0u; i < LT_MAX_DBO; i++)
        if (d->bo[i].live == 0u) return &d->bo[i];
    return NULL;
}

static uint32_t boix(const lt_dvst_t *d, uint64_t h)
{
    if (d == NULL) return LT_MAX_DBO;
    for (uint32_t i = 0u; i < LT_MAX_DBO; i++)
        if (d->bo[i].live != 0u && d->bo[i].handle == h) return i;
    return LT_MAX_DBO;
}

/* ---- Where a mapping of it would sit on the device ---- */

static lt_res_t place(lt_dvst_t *d, lt_dbo_t *b)
{
    uint64_t rnd = (b->size + LT_DV_PAGE - 1u) & ~(LT_DV_PAGE - 1u);

    assert(d != NULL);
    assert(b->size != 0u);

    if (b->flags & LT_DB_DBELL) {
        if (b->size != LT_MM_DBELL_PAGE)
            return LT_WHY(LT_W_KDBELL, LT_EBAD, "alloc", 0u, (uint32_t)b->size,
                          LT_MM_DBELL_PAGE);
        b->moff = lt_dvdb(d);
        return LT_OK;
    }
    if (b->flags & LT_DB_MMIO) {
        if (b->size != LT_DV_PAGE)
            return LT_WHY(LT_W_KVARANGE, LT_EBAD, "alloc", 0u, (uint32_t)b->size,
                          (uint32_t)LT_DV_PAGE);
        b->moff = lt_dvmm(d);
        return LT_OK;
    }
    if (d->nextm + rnd > lt_dvmbas(d) + LT_DV_POOL)
        return LT_WHY(LT_W_KBOFULL, LT_EFULL, "alloc", 0u,
                      (uint32_t)(d->nextm >> 20), (uint32_t)(rnd >> 20));
    b->moff = d->nextm;
    d->nextm += rnd;
    return LT_OK;
}

/* ---- Reserving ---- */

lt_res_t
lt_dvalc(lt_dvst_t *d, uint64_t va, uint64_t size, uint32_t flags,
         uint64_t *hout, uint64_t *mout)
{
    lt_dbo_t *b;
    lt_res_t  rc;

    assert(hout != NULL);
    assert(mout != NULL);

    if (!lt_dvon(d))  return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (!lt_dvvm(d))  return LT_W0(LT_W_KNOVM, LT_EBAD);
    if (va == 0u)     return LT_W0(LT_W_KNOVA, LT_EBAD);
    if (size == 0u || va + size < va)
        return LT_WHY(LT_W_KVARANGE, LT_EBAD, "alloc", 0u,
                      (uint32_t)(va >> 32), (uint32_t)size);

    for (uint32_t i = 0u; i < LT_MAX_DBO; i++)
        if (d->bo[i].live != 0u && over(va, size, d->bo[i].va, d->bo[i].size))
            return LT_WHY(LT_W_KVACLASH, LT_EBAD, "alloc", 0u,
                          (uint32_t)d->bo[i].handle, (uint32_t)size);

    b = slot(d);
    if (b == NULL) return LT_WHY(LT_W_KBOFULL, LT_EFULL, "alloc", 0u,
                                 d->nbo, LT_MAX_DBO);

    memset(b, 0, sizeof *b);
    b->va     = va;
    b->size   = size;
    b->flags  = xlfl(flags);
    b->gpu    = d->gpu;
    rc = place(d, b);
    if (rc != LT_OK) { memset(b, 0, sizeof *b); return rc; }

    b->handle = lt_dvhnd(d, d->nexth);
    b->live   = 1u;
    d->nexth++;
    d->nbo++;

    *hout = b->handle;
    *mout = b->moff;
    LT_OBS(LT_O_ALLOC, (uint32_t)b->handle, va, size);
    return LT_OK;
}

lt_res_t
lt_dvfre(lt_dvst_t *d, uint64_t handle)
{
    uint32_t  i = boix(d, handle);
    lt_dbo_t *b;

    assert(LT_MAX_DBO > 0u);
    assert(d == NULL || d->nbo <= LT_MAX_DBO);

    if (!lt_dvon(d))   return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (i >= LT_MAX_DBO) return LT_WHY(LT_W_KNOBO, LT_EBAD, "free",
                                       0u, (uint32_t)handle, d->nbo);

    b = &d->bo[i];
    lt_dvkclr(d, handle);
    LT_OBS(LT_O_RELEASE, (uint32_t)b->handle, b->va, b->size);
    memset(b, 0, sizeof *b);
    d->nbo--;
    return LT_OK;
}

/* ---- Making it reachable ---- */

lt_res_t
lt_dvmap(lt_dvst_t *d, uint64_t handle)
{
    uint32_t  i = boix(d, handle);
    lt_dbo_t *b;

    assert(LT_MAX_DBO > 0u);
    assert(LT_MAX_DKRN > 0u);

    if (!lt_dvon(d))   return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (i >= LT_MAX_DBO) return LT_WHY(LT_W_KNOBO, LT_EBAD, "map",
                                       0u, (uint32_t)handle, d->nbo);

    b = &d->bo[i];
    b->mapped = 1u;
    b->flags |= LT_DB_MAPPED;
    return LT_OK;
}

lt_res_t
lt_dvunm(lt_dvst_t *d, uint64_t handle)
{
    uint32_t  i = boix(d, handle);
    lt_dbo_t *b;

    assert(LT_MAX_DBO > 0u);
    assert(LT_MAX_DKRN > 0u);

    if (!lt_dvon(d))   return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (i >= LT_MAX_DBO) return LT_WHY(LT_W_KNOBO, LT_EBAD, "unmap",
                                       0u, (uint32_t)handle, d->nbo);

    b = &d->bo[i];
    lt_dvkclr(d, handle);
    b->mapped = 0u;
    b->flags &= ~(uint32_t)LT_DB_MAPPED;
    return LT_OK;
}

/* ---- Memory the device owns, out of whatever backs it ---- */

static uint8_t *carve(lt_dvst_t *d, uint64_t rnd)
{
    uint64_t at;

    assert(d != NULL);
    assert(rnd != 0u);

    switch (lt_dveng(d)) {
    case LT_LAENE_CARD:
        return (uint8_t *)lt_ndarn(rnd, LT_DV_PAGE);
    case LT_LAENE_HOST:
    case LT_LAENE_EMU:
        at = (d->nextv + LT_DV_PAGE - 1u) & ~(LT_DV_PAGE - 1u);
        if (at + rnd > lt_dvvsz() || at + rnd < at) return NULL;
        d->nextv = at + rnd;
        return lt_dvram(d) + at;
    }
    return NULL;
}

lt_res_t
lt_dvnew(lt_dvst_t *d, uint64_t size, uint32_t flags, uint64_t *hout,
         uint64_t *vout)
{
    uint64_t rnd, m = 0u;
    uint8_t *p;
    lt_res_t rc;

    assert(hout != NULL);
    assert(vout != NULL);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (size == 0u || size > lt_dvvsz())
        return LT_WHY(LT_W_KVARANGE, LT_EBAD, "new", d->ix,
                      (uint32_t)(size >> 32), (uint32_t)size);

    rnd = (size + LT_DV_PAGE - 1u) & ~(LT_DV_PAGE - 1u);
    p   = carve(d, rnd);
    if (p == NULL)
        return LT_WHY(LT_W_LNOROOM, LT_EFULL, "new", d->ix,
                      (uint32_t)(d->nextv >> 10), (uint32_t)(rnd >> 10));

    rc = lt_dvalc(d, (uint64_t)(uintptr_t)p, size, flags, hout, &m);
    if (rc != LT_OK) return rc;
    rc = lt_dvmap(d, *hout);
    if (rc != LT_OK) return rc;
    *vout = (uint64_t)(uintptr_t)p;
    return LT_OK;
}

/* ---- The only way from one device to another ---- */

static uint8_t *reach(lt_dvst_t *d, uint64_t va, uint64_t n)
{
    const lt_dbo_t *b = lt_dvat(d, va, 1u);

    assert(d != NULL);
    assert(n != 0u);

    if (b == NULL) {
        (void)LT_WHY(LT_W_LXDEV, LT_EBAD, "copy", lt_dvnod(d)->gpu,
                     (uint32_t)(va >> 32), (uint32_t)va);
        return NULL;
    }
    if (va + n > b->va + b->size) {
        (void)LT_WHY(LT_W_LXSIZE, LT_EBAD, "copy", lt_dvnod(d)->gpu,
                     (uint32_t)n, (uint32_t)b->size);
        return NULL;
    }
    return lt_dvptr(d, 0u, va, n);
}

lt_res_t
lt_dvcpy(lt_dvst_t *s, uint64_t sva, lt_dvst_t *t, uint64_t tva, uint64_t n)
{
    const uint8_t *from;
    uint8_t       *to;
    lt_res_t       rc;

    assert(LT_MAX_DEV > 0u);
    assert(LT_DV_PAGE != 0u);

    if (!lt_dvon(s) || !lt_dvon(t)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (n == 0u || sva + n < sva || tva + n < tva) return LT_EBAD;

    if (lt_dveng(s) == LT_LAENE_CARD || lt_dveng(t) == LT_LAENE_CARD) {
        rc = lt_ndfen();
        if (rc != LT_OK) return rc;
    }

    from = reach(s, sva, n);
    if (from == NULL) return LT_EBAD;
    to = reach(t, tva, n);
    if (to == NULL) return LT_EBAD;
    if (s == t && from == to) return LT_OK;

    memmove(to, from, (size_t)n);
    LT_OBS(LT_O_COPYIN, lt_dvnod(t)->gpu, tva, n);
    return LT_OK;
}

/* ---- Looking one up ---- */

const lt_dbo_t *
lt_dvbo(const lt_dvst_t *d, uint64_t handle)
{
    uint32_t i = boix(d, handle);

    assert(LT_MAX_DBO > 0u);
    assert(d == NULL || d->nbo <= LT_MAX_DBO);

    return (i < LT_MAX_DBO) ? &d->bo[i] : NULL;
}

const lt_dbo_t *
lt_dvat(const lt_dvst_t *d, uint64_t va, uint64_t len)
{
    assert(LT_MAX_DBO > 0u);
    assert(d == NULL || d->nbo <= LT_MAX_DBO);

    if (d == NULL || len == 0u || va + len < va) return NULL;
    for (uint32_t i = 0u; i < LT_MAX_DBO; i++) {
        const lt_dbo_t *b = &d->bo[i];
        if (b->live == 0u || b->mapped == 0u) continue;
        if (va >= b->va && va + len <= b->va + b->size) return b;
    }
    return NULL;
}

const lt_dbo_t *
lt_dvmof(const lt_dvst_t *d, uint64_t moff, uint64_t len)
{
    assert(LT_MAX_DBO > 0u);
    assert(d == NULL || d->nbo <= LT_MAX_DBO);

    if (d == NULL || len == 0u || moff + len < moff) return NULL;
    for (uint32_t i = 0u; i < LT_MAX_DBO; i++) {
        const lt_dbo_t *b = &d->bo[i];
        uint64_t rnd;
        if (b->live == 0u || (b->flags & (LT_DB_USER | LT_DB_DBELL | LT_DB_MMIO)))
            continue;
        rnd = (b->size + LT_DV_PAGE - 1u) & ~(LT_DV_PAGE - 1u);
        if (moff >= b->moff && moff + len <= b->moff + rnd) return b;
    }
    return NULL;
}

uint32_t
lt_dvnbo(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->nbo <= LT_MAX_DBO);
    return d->nbo;
}
