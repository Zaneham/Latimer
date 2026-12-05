/*
 * lt_adrun.c — running what was just emitted, on the AMD card ROCm found.
 *
 * The AMD twin of lt_ndrun. One slab of memory mapped for host and device at
 * bring-up and bump-allocated after that, so a buffer in it is host memory and
 * device memory at once. The runtime is loaded by full path with RTLD_DEEPBIND
 * so the shim's own exported hsa_init / open / ioctl / mmap do not shadow the
 * real HIP and HSA this engine has to reach.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef _WIN32
#define _GNU_SOURCE
#endif

#include "lt_amdd.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

#ifdef _WIN32
#include <windows.h>
#elif !defined(__wasm__)
#include <dlfcn.h>
#ifndef RTLD_DEEPBIND
#define RTLD_DEEPBIND 0
#endif
#endif

/* ---- What the runtime is asked for ---- */

#define AD_PORT   0x01u
#define AD_MAP    0x02u
#define AD_ALIGN  256u

#define AD_PBUF   ((void *)(uintptr_t)1u)
#define AD_PSZ    ((void *)(uintptr_t)2u)
#define AD_PEND   ((void *)(uintptr_t)3u)

/* ---- State ---- */

static lt_adini_t f_init;
static lt_adcnt_t f_cnt;
static lt_adsel_t f_sel;
static lt_adnam_t f_name;
static lt_adhal_t f_hal;
static lt_admod_t f_modl;
static lt_adfun_t f_func;
static lt_adlch_t f_lnch;
static lt_adsyn_t f_sync;

static uint8_t *ARN;
static uint64_t USED;
static int      UP;
static char     NAME[64];

/* ---- Finding it, past the shim's own exports ---- */

static void *drv(void)
{
    assert(sizeof(void *) >= 4u);
    assert(AD_ALIGN != 0u);

#if defined(_WIN32) || defined(__wasm__)
    return NULL;
#else
    void *h = dlopen("/opt/rocm/lib/libamdhip64.so",
                     RTLD_NOW | RTLD_LOCAL | RTLD_DEEPBIND);

    return h != NULL ? h
        : dlopen("/opt/rocm/lib64/libamdhip64.so",
                 RTLD_NOW | RTLD_LOCAL | RTLD_DEEPBIND);
#endif
}

static lt_adany_t sym(void *lib, const char *n)
{
    assert(lib != NULL);
    assert(n != NULL);

#ifdef _WIN32
    union { FARPROC p; lt_adany_t f; } u;

    u.p = GetProcAddress((HMODULE)lib, n);
#elif defined(__wasm__)
    union { void *p; lt_adany_t f; } u;

    (void)lib;
    (void)n;
    u.p = NULL;
#else
    union { void *p; lt_adany_t f; } u;

    u.p = dlsym(lib, n);
#endif
    return u.f;
}

static int hook(void)
{
    void *lib = drv();

    assert(AD_PORT == 0x01u);
    assert(AD_MAP == 0x02u);

    if (lib == NULL) return 0;
    f_init = (lt_adini_t)sym(lib, "hipInit");
    f_cnt  = (lt_adcnt_t)sym(lib, "hipGetDeviceCount");
    f_sel  = (lt_adsel_t)sym(lib, "hipSetDevice");
    f_name = (lt_adnam_t)sym(lib, "hipDeviceGetName");
    f_hal  = (lt_adhal_t)sym(lib, "hipHostMalloc");
    f_modl = (lt_admod_t)sym(lib, "hipModuleLoadData");
    f_func = (lt_adfun_t)sym(lib, "hipModuleGetFunction");
    f_lnch = (lt_adlch_t)sym(lib, "hipModuleLaunchKernel");
    f_sync = (lt_adsyn_t)sym(lib, "hipDeviceSynchronize");
    return f_init != NULL && f_cnt != NULL && f_sel != NULL
        && f_name != NULL && f_hal != NULL && f_modl != NULL
        && f_func != NULL && f_lnch != NULL && f_sync != NULL;
}

/* ---- Bringing it up ---- */

static lt_res_t slab(void)
{
    void *p = NULL;

    assert(LT_MAX_ADARN != 0u);
    assert(ARN == NULL);

    if (f_hal(&p, LT_MAX_ADARN, AD_PORT | AD_MAP) != 0 || p == NULL)
        return LT_WHY(LT_W_LCARDUP, LT_EFULL, "slab", 0u,
                      LT_MAX_ADARN >> 20, 0u);
    ARN  = (uint8_t *)p;
    USED = 0u;
    memset(ARN, 0, LT_MAX_ADARN);
    return LT_OK;
}

lt_res_t
lt_adbup(void)
{
    int cnt = 0;

    assert(sizeof NAME > 1u);
    assert(AD_MAP == 0x02u);

    if (UP > 0) return LT_OK;
    if (UP < 0) return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    UP = -1;

    if (!hook())                      return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    if (f_init(0u) != 0)              return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    if (f_cnt(&cnt) != 0 || cnt <= 0) return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    if (f_sel(0) != 0)
        return LT_WHY(LT_W_LCARDUP, LT_EBAD, "device", 0u, (uint32_t)cnt, 0u);
    if (f_name(NAME, (int)sizeof NAME - 1, 0) != 0) NAME[0] = '\0';
    if (slab() != LT_OK) return LT_EFULL;
    UP = 1;
    return LT_OK;
}

int
lt_adup(void)
{
    assert(LT_MAX_ADARG > 0u);
    assert(AD_ALIGN != 0u);

    return lt_adbup() == LT_OK;
}

const char *
lt_adnm(void)
{
    assert(sizeof NAME > 1u);
    assert(UP >= -1 && UP <= 1);

    return (UP > 0 && NAME[0] != '\0') ? NAME : "amd";
}

/* ---- The slab, bump-allocated forward ---- */

void *
lt_adarn(uint64_t n, uint64_t align)
{
    uint64_t a = (align != 0u) ? align : AD_ALIGN;
    uint64_t at;

    assert(a != 0u);
    assert((a & (a - 1u)) == 0u);

    if (UP <= 0 || ARN == NULL || n == 0u) return NULL;
    at = (USED + a - 1u) & ~(a - 1u);
    if (at + n > LT_MAX_ADARN || at + n < at) {
        (void)LT_WHY(LT_W_LCARDFL, LT_EFULL, "slab", 0u,
                     (uint32_t)(USED >> 10), (uint32_t)(n >> 10));
        return NULL;
    }
    USED = at + n;
    return ARN + at;
}

void
lt_adclr(void)
{
    assert(LT_MAX_ADARN != 0u);
    assert(UP >= -1 && UP <= 1);

    if (UP <= 0 || ARN == NULL) return;
    memset(ARN, 0, LT_MAX_ADARN);
    USED = 0u;
}

int
lt_adown(const void *p)
{
    const uint8_t *b = (const uint8_t *)p;

    assert(LT_MAX_ADARN != 0u);
    assert(UP >= -1 && UP <= 1);

    if (UP <= 0 || ARN == NULL || p == NULL) return 0;
    return b >= ARN && b < ARN + LT_MAX_ADARN;
}

/* ---- One kernel, and one launch of it ---- */

lt_res_t
lt_adld(lt_adm_t *m, const uint8_t *obj, const char *name, uint32_t np,
        uint32_t smem, uint32_t gsz, const uint8_t *gdat, uint32_t trp)
{
    assert(m != NULL);
    assert(name != NULL);

    if (UP <= 0)                   return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    if (obj == NULL)               return LT_EBAD;

    memset(m, 0, sizeof *m);
    if (f_modl(&m->mod, obj) != 0)
        return LT_WHY(LT_W_LCARDLD, LT_EBAD, name, 0u, np, 0u);
    if (f_func(&m->fn, m->mod, name) != 0)
        return LT_WHY(LT_W_LCARDLD, LT_EBAD, name, 1u, np, 0u);
    if (gsz != 0u) {
        m->gp = lt_adarn(gsz, AD_ALIGN);
        if (m->gp == NULL) return LT_WHY(LT_W_LCARDFL, LT_EFULL, name, 2u,
                                         gsz, 0u);
        if (gdat != NULL) memcpy(m->gp, gdat, gsz);
        m->gsz = gsz;
    }
    if (trp != 0u) {
        m->tp = lt_adarn(8u, AD_ALIGN);
        if (m->tp == NULL) return LT_WHY(LT_W_LCARDFL, LT_EFULL, name, 3u,
                                         8u, 0u);
        m->trp = 1u;
    }
    m->np   = np;
    m->smem = smem;
    return LT_OK;
}

lt_res_t
lt_adfen(void)
{
    assert(UP >= -1 && UP <= 1);
    assert(LT_MAX_ADARG > 0u);

    if (UP <= 0) return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    return (f_sync() == 0) ? LT_OK : LT_W0(LT_W_LCARDRN, LT_EBAD);
}

lt_res_t
lt_adrun(const lt_adm_t *m, const uint64_t *arg, uint32_t na,
         const uint32_t *g, const uint32_t *l, uint32_t shm)
{
    uint8_t blk[LT_MAX_ADARG * 8u];
    size_t  sz;
    void   *cfg[5];

    assert(m != NULL);
    assert(g != NULL && l != NULL);

    if (UP <= 0)                      return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    if (m->fn == NULL || arg == NULL) return LT_EBAD;
    if (m->np + (m->gsz != 0u ? 1u : 0u) + m->trp > LT_MAX_ADARG
        || na < m->np)
        return LT_WHY(LT_W_LNOARGS, LT_EBAD, "launch", 0u, na, m->np);
    if ((uint64_t)m->smem + shm > LT_MAX_ADLDS)
        return LT_WHY(LT_W_LDSBIG, LT_EFULL, "launch", 0u, m->smem, shm);

    sz = (size_t)m->np * 8u;
    memcpy(blk, arg, sz);
    if (m->gsz != 0u) {
        uint64_t gb = (uint64_t)(uintptr_t)m->gp;

        memcpy(blk + sz, &gb, sizeof gb);
        sz += 8u;
    }
    if (m->trp != 0u) {
        uint64_t tb = (uint64_t)(uintptr_t)m->tp;

        *(volatile uint32_t *)m->tp = 0u;
        memcpy(blk + sz, &tb, sizeof tb);
        sz += 8u;
    }
    cfg[0] = AD_PBUF;
    cfg[1] = blk;
    cfg[2] = AD_PSZ;
    cfg[3] = &sz;
    cfg[4] = AD_PEND;

    {
        lt_adres_t r = f_lnch(m->fn, g[0], g[1], g[2], l[0], l[1], l[2], shm,
                              NULL, NULL, cfg);

        if (r != 0)
            return LT_WHY(LT_W_LCARDRN, LT_EBAD, "launch", (uint32_t)r,
                          g[0], l[0]);
    }
    {
        lt_res_t f = lt_adfen();

        if (f != LT_OK) return f;
    }
    if (m->trp != 0u) {
        uint32_t at = *(volatile uint32_t *)m->tp;

        if (at != 0u)
            return LT_WHY(LT_W_ASTOP, LT_EBAD, "trap", at, g[0], l[0]);
    }
    return LT_OK;
}
