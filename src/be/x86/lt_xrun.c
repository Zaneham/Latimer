/*
 * lt_xrun.c — running what was just emitted.
 *
 * The code buffer is static and page-aligned, so becoming executable is a
 * protection change rather than an allocation.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_x86.h"
#include "lt_evex.h"
#include "lt_obs.h"
#include "lt_dbg.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

#ifdef _WIN32
#include <windows.h>
#elif !defined(__wasm__)
#include <sys/mman.h>
#endif

#define LT_PAGE  4096u

static uint8_t pool[LT_MAX_CODE] __attribute__((aligned(4096)));
static uint32_t held;
static const lt_xmod_t *warm;
static uint64_t  slab[LT_MAX_XSLAB / 8u];
static uint64_t  accf[LT_MAX_XACC / 8u];
static lt_otrc_t tbuf[LT_MAX_OTRC];
static uint32_t wgen;

static int host(void)
{
#if defined(__x86_64__) || defined(_M_X64)
    return 1;
#else
    return 0;
#endif
}

static int arm(uint32_t n)
{
    size_t len = ((size_t)n + LT_PAGE - 1u) & ~((size_t)LT_PAGE - 1u);

#ifdef _WIN32
    DWORD old = 0;
    return VirtualProtect(pool, len, PAGE_EXECUTE_READ, &old) != 0;
#elif defined(__wasm__)
    (void)len;
    return 0;
#else
    return mprotect(pool, len, PROT_READ | PROT_EXEC) == 0;
#endif
}

static int disarm(uint32_t n)
{
    size_t len = ((size_t)n + LT_PAGE - 1u) & ~((size_t)LT_PAGE - 1u);

#ifdef _WIN32
    DWORD old = 0;
    return VirtualProtect(pool, len, PAGE_READWRITE, &old) != 0;
#elif defined(__wasm__)
    (void)len;
    return 0;
#else
    return mprotect(pool, len, PROT_READ | PROT_WRITE) == 0;
#endif
}

static lt_res_t xisa(const lt_xmod_t *x)
{
    assert(x != NULL);
    assert(x->clen <= LT_MAX_CODE);

#if defined(__x86_64__) || defined(_M_X64)
    if (x->nfma   != 0u && !__builtin_cpu_supports("fma"))
        return LT_W1(LT_W_NOHOSTX, LT_EISA, "fma");
    if (x->nsse41 != 0u && !__builtin_cpu_supports("sse4.1"))
        return LT_W1(LT_W_NOHOSTX, LT_EISA, "sse4.1");
    if (x->npopc  != 0u && !__builtin_cpu_supports("popcnt"))
        return LT_W1(LT_W_NOHOSTX, LT_EISA, "popcnt");
    if (x->nf16c  != 0u && !__builtin_cpu_supports("f16c"))
        return LT_W1(LT_W_NOHOSTX, LT_EISA, "f16c");
    if (x->nevex  != 0u && !lt_evhas())
        return LT_W1(LT_W_NOHOSTX, LT_EISA, "avx512");
#endif
    return LT_OK;
}

static void fence(const lt_xmod_t *x, lt_lnch_t *l, uint64_t need)
{
    assert(x != NULL && l != NULL);
    assert(LT_MAX_DFEN + 3u == LT_MAX_XFEN);

    l->ofen = 0u;
    for (uint32_t k = 0; k < LT_MAX_XFEN; k++) { l->flo[k] = 0u; l->fhi[k] = 0u; }
    for (uint32_t k = 0; k < LT_MAX_DFEN; k++)
        (void)lt_dbfgt(k, &l->flo[k], &l->fhi[k]);
    if (l->fhi[0] == 0u) return;
    if (l->gmem != 0u) {
        l->flo[LT_MAX_XFEN - 3u] = l->gmem;
        l->fhi[LT_MAX_XFEN - 3u] = l->gmem + x->gmem;
    }
    l->flo[LT_MAX_XFEN - 2u] = l->slab;
    l->fhi[LT_MAX_XFEN - 2u] = l->slab + need;
    l->flo[LT_MAX_XFEN - 1u] = l->acc;
    l->fhi[LT_MAX_XFEN - 1u] = l->acc + LT_MAX_XACC;
}

static lt_res_t room(const lt_xmod_t *x, lt_lnch_t *l)
{
    uint64_t ln, w, need;

    assert(x != NULL && l != NULL);
    assert(x->stride != 0u);

    for (uint32_t k = 0; k < 3u; k++)
        if (l->lsz[k] == 0u) l->lsz[k] = 1u;

    ln   = (uint64_t)l->lsz[0] * l->lsz[1] * l->lsz[2];
    w    = (x->wlan != 0u) ? (uint64_t)x->wlan : 1u;
    need = ((ln + w - 1u) / w) * w * x->stride + x->smem + l->dsh;

    if (x->wide != 0u && (l->lsz[1] != 1u || l->lsz[2] != 1u))
        return LT_WHY(LT_W_LANE1D, LT_EHOLE, NULL, 0u, l->lsz[1], l->lsz[2]);
    if (need > LT_MAX_XSLAB)
        return LT_WHY(LT_W_TOOLANE, LT_EFULL, NULL, 0u,
                      (uint32_t)ln, x->stride);
    if (l->acc  == 0u) l->acc  = (uint64_t)(uintptr_t)accf;
    if (l->slab == 0u) l->slab = (uint64_t)(uintptr_t)slab;
    if (l->slab == (uint64_t)(uintptr_t)slab) memset(slab, 0, (size_t)need);
    fence(x, l, need);
    return LT_OK;
}

static void stopd(const lt_lnch_t *l)
{
    assert(l != NULL);
    assert(l->ofen == 0u || l->ofen == 1u);

    if (l->ofen != 0u) {
        lt_dbfen(l->obud, (uint32_t)l->olane, (uint32_t)l->oins);
        return;
    }
    lt_dbdon(l->obud, (uint32_t)l->olane);
    if (lt_dbhit()) lt_dbins((uint32_t)l->oins);
}

lt_res_t
lt_xrun(const lt_xmod_t *x, lt_lnch_t *l)
{
    assert(x != NULL && l != NULL);
    assert(x->clen <= LT_MAX_CODE);

    lt_xhfn(l);

    union { uint8_t *p; lt_kfn_t f; } u;

    if (!host())                                return LT_EISA;
    if (x->clen == 0u || x->clen > LT_MAX_CODE) return LT_EBAD;
    if (x->nerr != 0u)                          return LT_EBAD;
    {
        lt_res_t r = xisa(x);

        if (r != LT_OK) return r;
    }
    {
        lt_res_t r = room(x, l);

        if (r != LT_OK) return r;
    }

    if (warm != x || wgen != x->gen) {
        if (held != 0u && !disarm(held)) return LT_EBAD;
        held = 0u;
        warm = NULL;

        memcpy(pool, x->code, x->clen);
        if (!arm(x->clen)) return LT_EBAD;
        held = x->clen;
        warm = x;
        wgen = x->gen;
    }

    l->ocur  = (uint64_t)(uintptr_t)tbuf;
    l->oend  = l->ocur + (uint64_t)sizeof tbuf;
    l->obud  = lt_dbget();
    l->olane = 0u;
    l->oins  = LT_DB_NOAT;
    l->trap  = -1;
    l->xres  = 0u;

    u.p = pool;
    u.f(l);
    stopd(l);
    if (l->trap >= 0)
        return LT_WHY(LT_W_TRAPPED, LT_EBAD, NULL, (uint32_t)l->trap,
                      (uint32_t)l->olane, 0u);

    if (x->otrc != 0u) {
        uint64_t n = (l->ocur - (uint64_t)(uintptr_t)tbuf) / sizeof tbuf[0];

        if (n > LT_MAX_OTRC) { lt_olose(n - LT_MAX_OTRC); n = LT_MAX_OTRC; }
        lt_odrn(tbuf, (uint32_t)n);
    }
    return LT_OK;
}
