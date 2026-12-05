/*
 * lt_srun.c — running what was just emitted, on an aarch64 host.
 *
 * The code buffer is static and aligned to the page at run time, so
 * becoming executable is a protection change rather than an allocation.
 *
 * (c) 2026 Zane Hambly.
 */

#if defined(__aarch64__)
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#else
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "lt_sve.h"
#include "lt_obs.h"
#include "lt_dbg.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

#if defined(__aarch64__)
#include <sys/mman.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <pthread.h>
#include <libkern/OSCacheControl.h>
#endif
#endif

#define LT_PAGE  65536u

static uint32_t pool[LT_MAX_SCODE + LT_PAGE / 4u];
#if defined(__aarch64__) && defined(__APPLE__)
static uint32_t *jptr;
#endif
static uint32_t held;
static const lt_smod_t *warm;
static uint64_t slab[LT_MAX_SSLAB / 8u];
static uint64_t accf[LT_MAX_XACC / 8u];
static lt_otrc_t tbuf[LT_MAX_OTRC];
static uint32_t wgen;

/*
 * pgsz — return host page byte size clamped to [1, LT_PAGE].
 */
static size_t
pgsz(void)
{
    size_t pg = 0u;

    assert(LT_PAGE >= 4096u);
    assert((LT_PAGE & (LT_PAGE - 1u)) == 0u);
#if defined(__aarch64__)
    {
        long r = sysconf(_SC_PAGESIZE);
        if (r > 0) pg = (size_t)r;
    }
#endif
    if (pg == 0u || pg > LT_PAGE) pg = LT_PAGE;
    return pg;
}

/*
 * base — return page-aligned executable code buffer for aarch64 host runs.
 */
static uint32_t *
base(void)
{
    uintptr_t p  = (uintptr_t)pool;
    uintptr_t pg = (uintptr_t)pgsz();

    assert(pg != 0u);
    assert((pg & (pg - 1u)) == 0u);
#if defined(__aarch64__) && defined(__APPLE__)
    if (jptr == NULL) {
        size_t cap = ((size_t)LT_MAX_SCODE * 4u + pg - 1u) & ~(pg - 1u);
        void  *m   = mmap(NULL, cap, PROT_READ | PROT_WRITE | PROT_EXEC,
                          MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
        if (m != MAP_FAILED) jptr = (uint32_t *)m;
    }
    if (jptr != NULL) return jptr;
#endif
    (void)pool;
    return (uint32_t *)((p + pg - 1u) & ~(pg - 1u));
}

/*
 * host — return 1 when compiled for a native aarch64 CPU, 0 otherwise.
 */
static int
host(void)
{
    assert(LT_MAX_SCODE != 0u);
    assert(LT_MAX_SSLAB != 0u);
#if defined(__aarch64__) && !defined(__wasm__)
    return 1;
#else
    return 0;
#endif
}

/*
 * span — round @n 32-bit instruction words up to whole host pages.
 *
 * @n: instruction word count.
 */
static size_t
span(uint32_t n)
{
    size_t pg = pgsz();

    assert(pg != 0u);
    assert(n <= LT_MAX_SCODE);
    return ((size_t)n * 4u + pg - 1u) & ~(pg - 1u);
}

/*
 * arm — flush instruction cache and mark @n emitted words executable.
 *
 * @n: instruction word count in base().
 */
static int
arm(uint32_t n)
{
    size_t len = span(n);

    assert(n != 0u);
    assert(n <= LT_MAX_SCODE);
#if defined(__aarch64__) && defined(__APPLE__)
    {
        uint32_t *b = base();
        if (jptr == NULL || b != jptr) return 0;
        pthread_jit_write_protect_np(1);
        sys_icache_invalidate(b, len);
        return 1;
    }
#elif defined(__aarch64__)
    __builtin___clear_cache((char *)base(), (char *)base() + len);
    return mprotect(base(), len, PROT_READ | PROT_EXEC) == 0;
#else
    (void)len;
    return 0;
#endif
}

/*
 * disarm — switch the code buffer back to writable before copying new words.
 *
 * @n: instruction word count previously armed (or about to be written).
 */
static int
disarm(uint32_t n)
{
    size_t len = span(n);

    assert(n <= LT_MAX_SCODE);
    assert(len != 0u || n == 0u);
#if defined(__aarch64__) && defined(__APPLE__)
    {
        uint32_t *b = base();
        if (jptr == NULL || b != jptr) return 0;
        (void)len;
        pthread_jit_write_protect_np(0);
        return 1;
    }
#elif defined(__aarch64__)
    return mprotect(base(), len, PROT_READ | PROT_WRITE) == 0;
#else
    (void)len;
    return 0;
#endif
}

/*
 * call — invoke the armed aarch64 function in base() with launch @l.
 *
 * @l: launch descriptor pointer passed in x0.
 */
static void
call(const lt_lnch_t *l)
{
    assert(l != NULL);
    assert(LT_MAX_SCODE != 0u);
#if defined(__aarch64__) && !defined(__wasm__)
    {
        union { uint32_t *p; lt_skfn_t f; } u;

        u.p = base();
        u.f(l);
    }
#else
    (void)l;
#endif
}

lt_res_t
lt_srun(const lt_smod_t *s, lt_lnch_t *l)
{
    assert(s != NULL && l != NULL);
    assert(s->clen <= LT_MAX_SCODE);

    lt_shfn(l);

    if (!host())                                 return LT_EISA;
    if (s->clen == 0u || s->clen > LT_MAX_SCODE) return LT_EBAD;
    if (s->nerr != 0u)                           return LT_EBAD;
    {
        uint64_t ln, w, need;

        for (uint32_t k = 0; k < 3u; k++)
            if (l->lsz[k] == 0u) l->lsz[k] = 1u;

        ln   = (uint64_t)l->lsz[0] * l->lsz[1] * l->lsz[2];
        w    = (s->wlan != 0u) ? (uint64_t)s->wlan : 1u;
        need = ((ln + w - 1u) / w) * w * s->stride + s->smem + l->dsh;

        if (need > LT_MAX_SSLAB)
            return LT_WHY(LT_W_TOOLANE, LT_EFULL, NULL, 0u,
                          (uint32_t)ln, s->stride);
        if (l->acc  == 0u) l->acc  = (uint64_t)(uintptr_t)accf;
        if (l->slab == 0u) l->slab = (uint64_t)(uintptr_t)slab;
        if (l->slab == (uint64_t)(uintptr_t)slab) memset(slab, 0, (size_t)need);
    }

    if (warm != s || wgen != s->gen) {
        if (!disarm(held != 0u ? held : s->clen)) return LT_EBAD;
        held = 0u;
        warm = NULL;

        memcpy(base(), s->code, (size_t)s->clen * 4u);
        if (!arm(s->clen)) return LT_EBAD;
        held = s->clen;
        warm = s;
        wgen = s->gen;
    }

    l->ocur  = (uint64_t)(uintptr_t)tbuf;
    l->oend  = l->ocur + (uint64_t)sizeof tbuf;
    l->obud  = lt_dbget();
    l->olane = 0u;
    l->trap  = -1;
    l->xres  = 0u;

    call(l);
    lt_dbdon(l->obud, (uint32_t)l->olane);
    if (l->trap >= 0)
        return LT_WHY(LT_W_TRAPPED, LT_EBAD, NULL, (uint32_t)l->trap,
                      (uint32_t)l->olane, 0u);

    if (s->otrc != 0u) {
        uint64_t n = (l->ocur - (uint64_t)(uintptr_t)tbuf) / sizeof tbuf[0];

        if (n > LT_MAX_OTRC) { lt_olose(n - LT_MAX_OTRC); n = LT_MAX_OTRC; }
        lt_odrn(tbuf, (uint32_t)n);
    }
    return LT_OK;
}
