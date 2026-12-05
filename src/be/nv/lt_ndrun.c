/*
 * lt_ndrun.c — running what was just emitted, on the card the driver found.
 *
 * One context and one slab of page-locked memory taken at bring-up and
 * bump-allocated after that. Under unified addressing the address the host
 * holds is the address the kernel dereferences, so a buffer in that slab is
 * host memory and device memory at once.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_nvd.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

#ifdef _WIN32
#include <windows.h>
#elif !defined(__wasm__)
#include <dlfcn.h>
#endif

/* ---- What the driver is asked for ---- */

#define ND_PORT   0x01u
#define ND_DEVMAP 0x02u
#define ND_UVA    41
#define ND_PBUF   1u
#define ND_PSZ    2u
#define ND_ALIGN  256u

/* ---- State ---- */

static lt_ndini_t f_init;
static lt_nddev_t f_dev;
static lt_ndnam_t f_name;
static lt_ndatt_t f_attr;
static lt_ndctx_t f_ctx;
static lt_ndmod_t f_modl;
static lt_ndfun_t f_func;
static lt_ndhal_t f_hal;
static lt_ndlch_t f_lnch;
static lt_ndsyn_t f_sync;

static void    *CTX;
static uint8_t *ARN;
static uint64_t USED;
static int      UP;
static char     NAME[64];

/* ---- Finding it ---- */

static void *drv(void)
{
    assert(sizeof(void *) >= 4u);
    assert(ND_UVA == 41);

#ifdef _WIN32
    return (void *)LoadLibraryA("C:\\Windows\\System32\\nvcuda.dll");
#elif defined(__wasm__)
    return NULL;
#else
    static const char *const at[] = {
        "/usr/lib/x86_64-linux-gnu/libcuda.so.1",
        "/usr/lib64/libcuda.so.1",
        "/usr/lib/wsl/lib/libcuda.so.1",
        "/usr/lib/aarch64-linux-gnu/libcuda.so.1",
        "/usr/lib/libcuda.so.1"
    };
    void *h = NULL;

    for (size_t i = 0u; h == NULL && i < sizeof at / sizeof at[0]; i++)
        h = dlopen(at[i], RTLD_NOW);
    return h;
#endif
}

static lt_ndany_t sym(void *lib, const char *n)
{
    assert(lib != NULL);
    assert(n != NULL);

#ifdef _WIN32
    union { FARPROC p; lt_ndany_t f; } u;

    u.p = GetProcAddress((HMODULE)lib, n);
#elif defined(__wasm__)
    union { void *p; lt_ndany_t f; } u;

    (void)lib;
    (void)n;
    u.p = NULL;
#else
    union { void *p; lt_ndany_t f; } u;

    u.p = dlsym(lib, n);
#endif
    return u.f;
}

static int hook(void)
{
    void *lib = drv();

    assert(ND_PBUF == 1u);
    assert(ND_PSZ == 2u);

    if (lib == NULL) return 0;
    f_init = (lt_ndini_t)sym(lib, "cuInit");
    f_dev  = (lt_nddev_t)sym(lib, "cuDeviceGet");
    f_name = (lt_ndnam_t)sym(lib, "cuDeviceGetName");
    f_attr = (lt_ndatt_t)sym(lib, "cuDeviceGetAttribute");
    f_ctx  = (lt_ndctx_t)sym(lib, "cuCtxCreate_v2");
    f_modl = (lt_ndmod_t)sym(lib, "cuModuleLoadData");
    f_func = (lt_ndfun_t)sym(lib, "cuModuleGetFunction");
    f_hal  = (lt_ndhal_t)sym(lib, "cuMemHostAlloc");
    f_lnch = (lt_ndlch_t)sym(lib, "cuLaunchKernel");
    f_sync = (lt_ndsyn_t)sym(lib, "cuCtxSynchronize");
    return f_init != NULL && f_dev != NULL && f_name != NULL
        && f_attr != NULL && f_ctx != NULL && f_modl != NULL
        && f_func != NULL && f_hal != NULL && f_lnch != NULL
        && f_sync != NULL;
}

/* ---- Bringing it up ---- */

static lt_res_t slab(void)
{
    void *p = NULL;

    assert(LT_MAX_NDARN != 0u);
    assert(ARN == NULL);

    if (f_hal(&p, LT_MAX_NDARN, ND_PORT | ND_DEVMAP) != 0 || p == NULL)
        return LT_WHY(LT_W_LCARDUP, LT_EFULL, "slab", 0u,
                      LT_MAX_NDARN >> 20, 0u);
    ARN  = (uint8_t *)p;
    USED = 0u;
    memset(ARN, 0, LT_MAX_NDARN);
    return LT_OK;
}

lt_res_t
lt_ndbup(void)
{
    int dev = 0, uva = 0;

    assert(sizeof NAME > 1u);
    assert(ND_DEVMAP == 0x02u);

    if (UP > 0) return LT_OK;
    if (UP < 0) return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    UP = -1;

    if (!hook())             return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    if (f_init(0u) != 0)     return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    if (f_dev(&dev, 0) != 0) return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    if (f_attr(&uva, ND_UVA, dev) != 0 || uva == 0)
        return LT_WHY(LT_W_LCARDUP, LT_EHOLE, "unified", 0u,
                      (uint32_t)uva, 1u);
    if (f_ctx(&CTX, 0u, dev) != 0)
        return LT_WHY(LT_W_LCARDUP, LT_EBAD, "context", 0u, (uint32_t)dev, 0u);
    if (f_name(NAME, (int)sizeof NAME - 1, dev) != 0) NAME[0] = '\0';
    if (slab() != LT_OK) return LT_EFULL;
    UP = 1;
    return LT_OK;
}

int
lt_ndup(void)
{
    assert(LT_MAX_NDARG > 0u);
    assert(ND_ALIGN != 0u);

    return lt_ndbup() == LT_OK;
}

const char *
lt_ndnm(void)
{
    assert(sizeof NAME > 1u);
    assert(UP >= -1 && UP <= 1);

    return (UP > 0 && NAME[0] != '\0') ? NAME : "nvidia";
}

/* ---- The slab, bump-allocated forward ---- */

void *
lt_ndarn(uint64_t n, uint64_t align)
{
    uint64_t a = (align != 0u) ? align : ND_ALIGN;
    uint64_t at;

    assert(a != 0u);
    assert((a & (a - 1u)) == 0u);

    if (UP <= 0 || ARN == NULL || n == 0u) return NULL;
    at = (USED + a - 1u) & ~(a - 1u);
    if (at + n > LT_MAX_NDARN || at + n < at) {
        (void)LT_WHY(LT_W_LCARDFL, LT_EFULL, "slab", 0u,
                     (uint32_t)(USED >> 10), (uint32_t)(n >> 10));
        return NULL;
    }
    USED = at + n;
    return ARN + at;
}

void
lt_ndclr(void)
{
    assert(LT_MAX_NDARN != 0u);
    assert(UP >= -1 && UP <= 1);

    if (UP <= 0 || ARN == NULL) return;
    memset(ARN, 0, LT_MAX_NDARN);
    USED = 0u;
}

int
lt_ndown(const void *p)
{
    const uint8_t *b = (const uint8_t *)p;

    assert(LT_MAX_NDARN != 0u);
    assert(UP >= -1 && UP <= 1);

    if (UP <= 0 || ARN == NULL || p == NULL) return 0;
    return b >= ARN && b < ARN + LT_MAX_NDARN;
}

/* ---- One kernel, and one launch of it ---- */

lt_res_t
lt_ndld(lt_ndm_t *m, const uint8_t *cub, const lt_nvk_t *k)
{
    assert(m != NULL);
    assert(k != NULL);

    if (UP <= 0)                  return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    if (cub == NULL || k->name == NULL) return LT_EBAD;

    memset(m, 0, sizeof *m);
    if (f_modl(&m->mod, cub) != 0)
        return LT_WHY(LT_W_LCARDLD, LT_EBAD, k->name, 0u, k->nreg, k->smem);
    if (f_func(&m->fn, m->mod, k->name) != 0)
        return LT_WHY(LT_W_LCARDLD, LT_EBAD, k->name, 1u, k->np, 0u);
    m->np = k->np;
    return LT_OK;
}

lt_res_t
lt_ndfen(void)
{
    assert(UP >= -1 && UP <= 1);
    assert(LT_MAX_NDARG > 0u);

    if (UP <= 0) return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    return (f_sync() == 0) ? LT_OK : LT_W0(LT_W_LCARDRN, LT_EBAD);
}

lt_res_t
lt_ndrun(const lt_ndm_t *m, const uint64_t *arg, uint32_t na,
         const uint32_t *g, const uint32_t *l, uint32_t shm)
{
    uint8_t blk[LT_MAX_NDARG * 8u];
    size_t  sz;
    void   *xtra[5];

    assert(m != NULL);
    assert(g != NULL && l != NULL);

    if (UP <= 0)                      return LT_W0(LT_W_LNOCARD, LT_EHOLE);
    if (m->fn == NULL || arg == NULL) return LT_EBAD;
    if (m->np > LT_MAX_NDARG || na < m->np)
        return LT_WHY(LT_W_LNOARGS, LT_EBAD, "launch", 0u, na, m->np);

    sz = (size_t)m->np * 8u;
    memcpy(blk, arg, sz);
    xtra[0] = (void *)(uintptr_t)ND_PBUF;
    xtra[1] = blk;
    xtra[2] = (void *)(uintptr_t)ND_PSZ;
    xtra[3] = &sz;
    xtra[4] = NULL;

    {
        lt_ndres_t r = f_lnch(m->fn, g[0], g[1], g[2], l[0], l[1], l[2], shm,
                              NULL, NULL, xtra);

        if (r != 0)
            return LT_WHY(LT_W_LCARDRN, LT_EBAD, "launch", (uint32_t)r,
                          g[0], l[0]);
    }
    return lt_ndfen();
}
