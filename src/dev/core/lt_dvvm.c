/*
 * lt_dvvm.c — the memory a device owns and the page tables written into
 * it. A virtual address resolves through whichever context the register
 * layer enabled, or through the level 2 identity when none is.
 *
 * (c) 2026 Zane Hambly.
 */

#include "dvc.h"
#include "lt_why.h"
#include "pte_ids.h"
#include <string.h>
#include <assert.h>

/* ---- State ---- */

static uint8_t VRAM[LT_MAX_DEV][LT_MAX_VRAM] __attribute__((aligned(4096)));

#define PAGE    4096ull
#define PDEMASK 0x0000FFFFFFFFFFC0ull
#define PTEMASK 0x0000FFFFFFFFF000ull

static uint64_t bit(uint32_t b)
{
    return 1ull << (b & 0xFFFFu);
}

/* ---- The memory itself ---- */

uint8_t *
lt_dvram(lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->ix < LT_MAX_DEV);
    return VRAM[d->ix];
}

uint64_t
lt_dvvsz(void)
{
    assert(LT_MAX_VRAM > 0u);
    assert(LT_MAX_VRAM % PAGE == 0u);
    return LT_MAX_VRAM;
}

void
lt_dvvcl(lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->ix < LT_MAX_DEV);
    memset(VRAM[d->ix], 0, LT_MAX_VRAM);
}

uint8_t *
lt_dvpa(lt_dvst_t *d, uint64_t pa, uint32_t sys, uint64_t len)
{
    assert(d != NULL);
    assert(d->ix < LT_MAX_DEV);

    if (len == 0u || pa + len < pa) return NULL;
    if (sys == 0u) {
        if (pa + len > LT_MAX_VRAM) return NULL;
        return VRAM[d->ix] + pa;
    }
    if (!lt_dvmst(d)) {
        (void)LT_WHY(LT_W_PNOMSTR, LT_EBAD, "dma", d->ix,
                     (uint32_t)(pa >> 32), (uint32_t)pa);
        return NULL;
    }
    for (uint32_t i = 0u; i < LT_MAX_DSYS; i++) {
        const lt_dsys_t *w = &d->sys[i];
        if (w->live == 0u) continue;
        if (pa >= w->pa && pa + len <= w->pa + w->len)
            return w->p + (pa - w->pa);
    }
    return NULL;
}

lt_res_t
lt_dvsys(lt_dvst_t *d, uint64_t pa, void *p, uint64_t len)
{
    assert(d != NULL);
    assert(d->nsys <= LT_MAX_DSYS);

    if (p == NULL || len == 0u || pa + len < pa)
        return LT_WHY(LT_W_RNOPA, LT_EBAD, "window", 0u, (uint32_t)pa,
                      (uint32_t)len);
    for (uint32_t i = 0u; i < LT_MAX_DSYS; i++) {
        lt_dsys_t *w = &d->sys[i];
        if (w->live != 0u) continue;
        w->pa   = pa;
        w->len  = len;
        w->p    = (uint8_t *)p;
        w->live = 1u;
        d->nsys++;
        return LT_OK;
    }
    return LT_WHY(LT_W_RNOPA, LT_EFULL, "window", 0u, d->nsys, LT_MAX_DSYS);
}

/* ---- The contexts ---- */

lt_res_t
lt_dvvmr(lt_dvst_t *d, uint32_t vmid, uint64_t pdb, uint64_t start,
         uint64_t end, uint32_t depth, uint32_t bsz, uint32_t on)
{
    lt_dvm_t *c;

    assert(d != NULL);
    assert(LT_MAX_DVM == 16u);

    if (vmid >= LT_MAX_DVM)
        return LT_WHY(LT_W_RVMID, LT_EBAD, "context", 0u, vmid, LT_MAX_DVM);
    c = &d->vm[vmid];
    c->pdb   = pdb;
    c->start = start;
    c->end   = end;
    c->depth = depth;
    c->bsz   = bsz;
    c->on    = (on != 0u) ? 1u : 0u;
    return LT_OK;
}

const lt_dvm_t *
lt_dvvmc(const lt_dvst_t *d, uint32_t vmid)
{
    assert(LT_MAX_DVM == 16u);
    assert(LT_MAX_DSYS > 0u);
    return (d != NULL && vmid < LT_MAX_DVM) ? &d->vm[vmid] : NULL;
}

lt_res_t
lt_dvapt(lt_dvst_t *d, uint64_t lo, uint64_t hi, uint64_t fb)
{
    assert(d != NULL);
    assert(LT_MAX_DVM > 0u);

    d->aplo = lo;
    d->aphi = hi;
    d->apfb = fb;
    d->apon = (hi >= lo) ? 1u : 0u;
    return LT_OK;
}

/* ---- One entry of one table ---- */

static lt_res_t entry(lt_dvst_t *d, uint64_t tab, uint32_t sys, uint64_t idx,
                      uint64_t *e)
{
    const uint8_t *p = lt_dvpa(d, tab + idx * 8u, sys, 8u);

    assert(e != NULL);
    assert(idx < (1ull << 26));

    if (p == NULL) return LT_WHY(LT_W_RNOPA, LT_EBAD, "walk", 0u,
                                 (uint32_t)(tab >> 12), (uint32_t)idx);
    *e = lt_dvg64(p, 0x00080000u);
    if ((*e & bit(LT_PT_B_AMDGPU_PTE_VALID)) == 0u)
        return LT_WHY(LT_W_RWALK, LT_EBAD, "walk", 0u, (uint32_t)(tab >> 12),
                      (uint32_t)idx);
    return LT_OK;
}

/* ---- The walk, gfx9 to gfx11 shape ---- */

static lt_res_t walk(lt_dvst_t *d, const lt_dvm_t *c, uint64_t va,
                     uint64_t *pa, uint32_t *sys)
{
    uint64_t pfn = (va >> 12) - (c->start >> 12);
    uint64_t tab = c->pdb & PDEMASK;
    uint32_t tsys = (c->pdb & bit(LT_PT_B_AMDGPU_PTE_SYSTEM)) ? 1u : 0u;
    uint64_t e = 0u;
    lt_res_t rc;

    assert(c != NULL);
    assert(pa != NULL && sys != NULL);

    if (c->depth > 3u)
        return LT_WHY(LT_W_RVMCTX, LT_EBAD, "walk", 0u, c->depth, 3u);
    for (uint32_t lvl = c->depth; lvl > 0u; lvl--) {
        uint32_t shift = c->bsz + 9u * (lvl - 1u);
        uint64_t idx = (lvl == c->depth) ? (pfn >> shift)
                                         : ((pfn >> shift) & 0x1FFu);
        rc = entry(d, tab, tsys, idx, &e);
        if (rc != LT_OK) return rc;
        if (e & bit(LT_PT_B_AMDGPU_PTE_TF))
            return LT_WHY(LT_W_RTF, LT_EHOLE, "walk", lvl, (uint32_t)(va >> 12),
                          (uint32_t)e);
        if (e & bit(LT_PT_B_AMDGPU_PDE_PTE)) {
            uint64_t blk = 1ull << (12u + shift);
            *pa  = (e & PTEMASK) + (va & (blk - 1u));
            *sys = (e & bit(LT_PT_B_AMDGPU_PTE_SYSTEM)) ? 1u : 0u;
            return LT_OK;
        }
        tab  = e & PDEMASK;
        tsys = (e & bit(LT_PT_B_AMDGPU_PTE_SYSTEM)) ? 1u : 0u;
    }
    rc = entry(d, tab, tsys,
               (c->depth == 0u) ? pfn : (pfn & ((1ull << c->bsz) - 1u)), &e);
    if (rc != LT_OK) return rc;
    *pa  = (e & PTEMASK) + (va & (PAGE - 1u));
    *sys = (e & bit(LT_PT_B_AMDGPU_PTE_SYSTEM)) ? 1u : 0u;
    return LT_OK;
}

lt_res_t
lt_dvwlk(lt_dvst_t *d, uint32_t vmid, uint64_t va, uint64_t *pa, uint32_t *sys)
{
    const lt_dvm_t *c;

    assert(pa != NULL);
    assert(sys != NULL);

    if (d == NULL || vmid >= LT_MAX_DVM)
        return LT_WHY(LT_W_RVMID, LT_EBAD, "walk", 0u, vmid, LT_MAX_DVM);
    c = &d->vm[vmid];
    if (c->on != 0u && va >= c->start && va <= c->end)
        return walk(d, c, va, pa, sys);
    if (vmid == 0u && d->apon != 0u && va >= d->aplo && va <= d->aphi
        && va >= d->apfb) {
        *pa  = va - d->apfb;
        *sys = 0u;
        return LT_OK;
    }
    return LT_WHY(LT_W_RVMCTX, LT_EBAD, "walk", vmid, (uint32_t)(va >> 32),
                  (uint32_t)va);
}

/* ---- A virtual address as something the host can touch ---- */

/* ---- The process's own pages ---- */

static int svin(const lt_dvst_t *d, uint64_t lo, uint64_t hi)
{
    assert(d != NULL);
    assert(d->nsv <= LT_MAX_DSVM);

    for (uint32_t i = 0u; i < d->nsv && i < LT_MAX_DSVM; i++)
        if (lo >= d->sv[i].lo && hi <= d->sv[i].hi) return 1;
    return 0;
}

lt_res_t
lt_dvsva(lt_dvst_t *d, uint64_t lo, uint64_t hi)
{
    uint32_t n = 0u;

    assert(LT_MAX_DSVM > 0u);
    assert(lo < hi);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    for (uint32_t i = 0u; i < d->nsv && i < LT_MAX_DSVM; i++) {
        lt_dsv_t v = d->sv[i];

        if (v.hi < lo || v.lo > hi) { d->sv[n++] = v; continue; }
        if (v.lo < lo) lo = v.lo;
        if (v.hi > hi) hi = v.hi;
    }
    d->nsv = n;
    if (n >= LT_MAX_DSVM)
        return LT_WHY(LT_W_KBADARG, LT_EFULL, "svm", 0u, n, LT_MAX_DSVM);
    d->sv[n].lo = lo;
    d->sv[n].hi = hi;
    d->nsv = n + 1u;
    return LT_OK;
}

uint8_t *
lt_dvptr(lt_dvst_t *d, uint32_t vmid, uint64_t va, uint64_t len)
{
    uint64_t pa = 0u, first = 0u;
    uint32_t sys = 0u;
    uint8_t *p = NULL;

    assert(LT_MAX_DWALK > 0u);
    assert(LT_MAX_DVM == 16u);

    if (d == NULL || len == 0u || va + len < va || vmid >= LT_MAX_DVM)
        return NULL;
    if (d->vm[vmid].on == 0u && !(vmid == 0u && d->apon != 0u))
        return (lt_dvat(d, va, len) != NULL || svin(d, va, va + len))
             ? (uint8_t *)(uintptr_t)va : NULL;
    if (((va + len - 1u) >> 12) - (va >> 12) >= LT_MAX_DWALK) return NULL;

    for (uint64_t off = 0u, n = 0u; off < len; off += n) {
        uint64_t here = va + off;
        n = PAGE - (here & (PAGE - 1u));
        if (n > len - off) n = len - off;
        if (lt_dvwlk(d, vmid, here, &pa, &sys) != LT_OK) return NULL;
        if (off == 0u) {
            first = pa;
            p = lt_dvpa(d, pa, sys, n);
        } else if (pa != first + off || lt_dvpa(d, pa, sys, n) != p + off) {
            return NULL;
        }
        if (p == NULL) return NULL;
    }
    return p;
}
