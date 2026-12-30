/*
 * lt_dev.c — the CUDA driver entry points.
 *
 * Device memory is host memory, because the kernel runs on the host. A
 * module is translated once when it is loaded and launched as many times
 * as the program likes.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_dev.h"
#include "lt_ent.h"
#include "lt_fat.h"
#include "lt_why.h"
#include "lt_obs.h"
#include "lt_ptx.h"
#include "lt_sass.h"
#include "lt_xlat.h"
#include "lt_nv.h"
#include "lt_nvd.h"
#include "lt_amd.h"
#include "lt_amdd.h"
#include "lt_cfg.h"
#include "cfg_ids.h"
#include "vmm_ids.h"
#if defined(__riscv)
#include "lt_rv.h"
#define HMOD  lt_rmod_t
#define HINI  lt_rini
#define HEMIT lt_remit
#define HRUN  lt_rrun
#define HVAL  lt_rval
#define HNAM  "riscv"
#elif defined(__aarch64__)
#include "lt_sve.h"
#define HMOD  lt_smod_t
#define HINI  lt_sini
#define HEMIT lt_semit
#define HRUN  lt_srun
#define HVAL  lt_sval
#define HNAM  "aarch64"
#else
#include "lt_x86.h"
#define HMOD  lt_xmod_t
#define HINI  lt_xini
#define HEMIT lt_xemit
#define HRUN  lt_xrun
#define HVAL  lt_xval
#define HNAM  "x86-64"
#endif
#include <string.h>
#include <time.h>
#include <assert.h>

/* ---- State ---- */

typedef struct {
    char     *text;
    uint32_t  cap;
    uint32_t  size;
    lt_pmod_t *mod;
    uint32_t  nfn;
    uint8_t   sass;
    uint8_t   used;
} lt_dmod_t;

typedef struct {
    HMOD      *x;
    uint8_t   *gp;
    uint32_t   gcap;
    lt_dmod_t *owner;
    lt_prms_t  pr;
    lt_ndm_t   ndm;
    lt_adm_t   adm;
    uint32_t   fn;
    uint32_t   psz;
    uint32_t   nins;
    uint32_t   rat;
    uint32_t   rsz;
    int32_t    fat[LT_FA_N];
    uint16_t   fhv;
    uint8_t    used;
    uint8_t    card;
} lt_dkrn_t;

typedef struct {
    int      prio;
    unsigned flags;
    uint8_t  used;
} lt_dstr_t;

typedef struct {
    clock_t  at;
    unsigned flags;
    uint8_t  used;
    uint8_t  rec;
} lt_devt_t;

static lt_dmod_t  mods[LT_MAX_DMOD];
static lt_dkrn_t  krns[LT_MAX_DKERN];
static lt_img_t   IMG;
static lt_dmod_t *imgof;
static lt_blk_t  *blk;
static lt_dkrn_t *blkof;
static uint8_t    PRM[LT_MAX_DPRM];
static lt_lnch_t  LNCH;
static lt_dstr_t  strs[LT_MAX_DSTRM];
static lt_devt_t  evts[LT_MAX_DEVT];
static int        ready;

typedef struct {
    uint64_t base;
    uint64_t size;
    uint8_t  used;
} lt_dvva_t;

typedef struct {
    uint64_t size;
    uint64_t at;
    uint8_t  used;
    uint8_t  gone;
    uint8_t  bound;
} lt_dvmh_t;

typedef struct {
    uint64_t va;
    uint64_t size;
    uint32_t h;
    int      prot;
    uint8_t  used;
} lt_dvmp_t;

typedef struct {
    uint64_t at;
    uint64_t size;
    uint8_t  free;
} lt_dbks_t;

static lt_dbks_t  bks[LT_MAX_DBKS];
static uint32_t   nbks;
static lt_dvva_t  vas[LT_MAX_DVA];
static lt_dvmh_t  vhs[LT_MAX_DVH];
static lt_dvmp_t  vms[LT_MAX_DVM];

/* ---- Which engine the shim runs a kernel on ---- */

static uint8_t    CARD;
static uint8_t    AMD;
static uint8_t   *PRMP = PRM;
static lt_nmod_t  NMOD;
static lt_amod_t  AMOD;
static uint8_t    CUB[LT_MAX_NVCODE + 4096u];
static char       PRO[16384];

void
lt_dheap(void *base, size_t size)
{
    lt_aheap(base, size);
}

size_t
lt_dused(void)
{
    return lt_aused();
}

#define D_ALGN 512u

static void *bump(size_t n)
{
    return lt_abump(n, 16u);
}

/* ---- Blocks handed back ----
 *
 * All three heaps only go up, so what cuMemFree returns is kept here in
 * address order, joined to a free neighbour, and handed out again before the
 * heap is asked. A block the table has no room for is never reused. */

static void bkdel(uint32_t i)
{
    assert(nbks <= LT_MAX_DBKS);
    assert(i < nbks);

    memmove(&bks[i], &bks[i + 1u], (nbks - i - 1u) * sizeof bks[0]);
    nbks--;
}

static void bkput(uint32_t i, uint64_t at, uint64_t n, uint8_t fr)
{
    assert(nbks < LT_MAX_DBKS);
    assert(i <= nbks);

    memmove(&bks[i + 1u], &bks[i], (nbks - i) * sizeof bks[0]);
    bks[i].at   = at;
    bks[i].size = n;
    bks[i].free = fr;
    nbks++;
}

static void *bkget(uint64_t n)
{
    uint32_t i = 0u;

    assert(n % D_ALGN == 0u);
    assert(nbks <= LT_MAX_DBKS);

    while (i < nbks && (bks[i].free == 0u || bks[i].size < n)) i++;
    if (i == nbks) return NULL;
    if (bks[i].size > n && nbks < LT_MAX_DBKS) {
        bkput(i + 1u, bks[i].at + n, bks[i].size - n, 1u);
        bks[i].size = n;
    }
    bks[i].free = 0u;
    return (void *)(uintptr_t)bks[i].at;
}

static void *carve(size_t size)
{
    uint64_t n = ((uint64_t)size + D_ALGN - 1u) & ~(uint64_t)(D_ALGN - 1u);
    uint32_t i = nbks;
    void    *p;

    assert(nbks <= LT_MAX_DBKS);
    assert(ready != 0);

    if (size == 0u || n < size || n > SIZE_MAX) return NULL;
    if ((p = bkget(n)) != NULL) return p;
    p = AMD ? lt_adarn(n, D_ALGN) : CARD ? lt_ndarn(n, D_ALGN)
                                         : lt_abump((size_t)n, D_ALGN);
    if (p == NULL || nbks == LT_MAX_DBKS) return p;
    while (i > 0u && bks[i - 1u].at > (uint64_t)(uintptr_t)p) i--;
    bkput(i, (uint64_t)(uintptr_t)p, n, 0u);
    return p;
}

static void yield(uint64_t at)
{
    uint32_t i = 0u;

    assert(nbks <= LT_MAX_DBKS);
    assert(ready != 0);

    while (i < nbks && bks[i].at != at) i++;
    if (i == nbks || bks[i].free != 0u) return;
    bks[i].free = 1u;
    if (i + 1u < nbks && bks[i + 1u].free != 0u
        && bks[i].at + bks[i].size == bks[i + 1u].at) {
        bks[i].size += bks[i + 1u].size;
        bkdel(i + 1u);
    }
    if (i > 0u && bks[i - 1u].free != 0u
        && bks[i - 1u].at + bks[i - 1u].size == at) {
        bks[i - 1u].size += bks[i].size;
        bkdel(i);
    }
}

static uint64_t bksum(uint8_t fr)
{
    uint64_t n = 0u;

    assert(nbks <= LT_MAX_DBKS);
    assert(fr <= 1u);

    for (uint32_t i = 0u; i < nbks && i < LT_MAX_DBKS; i++)
        if (bks[i].free == fr) n += bks[i].size;
    return n;
}

/* ---- Which host executes ---- */

const char *
lt_hnam(void)
{
    assert(sizeof HNAM > 1u);
    assert(HNAM[0] != 0);

    return CARD ? (AMD ? lt_adnm() : lt_ndnm()) : HNAM;
}

/* ---- Which engine, chosen once from the environment ---- */

static void pickeng(void)
{
    const char *s = lt_cval(LT_CV_LAENE);

    assert(sizeof PRM > 0u);
    assert(LT_MAX_DPRM > 0u);

    CARD = 0u;
    AMD  = 0u;
    PRMP = PRM;
    if (s == NULL || strstr(s, ":card") == NULL) return;
    if (lt_ndbup() == LT_OK) {
        lt_ndclr();
        PRMP = (uint8_t *)lt_ndarn((uint64_t)sizeof PRM, 256u);
        if (PRMP == NULL) { PRMP = PRM; return; }
        CARD = 1u;
        return;
    }
    if (lt_adbup() == LT_OK) {
        lt_adclr();
        PRMP = (uint8_t *)lt_adarn((uint64_t)sizeof PRM, 256u);
        if (PRMP == NULL) { PRMP = PRM; return; }
        CARD = 1u;
        AMD  = 1u;
    }
}

/* ---- Device ---- */

CUresult
cuInit(unsigned flags)
{
    pickeng();
    lt_erec(LT_I_cuInit);

    (void)flags;
    memset(mods, 0, sizeof mods);
    memset(krns, 0, sizeof krns);
    memset(strs, 0, sizeof strs);
    memset(evts, 0, sizeof evts);
    imgof = NULL;
    blk   = NULL;
    blkof = NULL;
    nbks  = 0u;
    lt_azero();
    ready = 1;
    return CUDA_SUCCESS;
}

CUresult
cuDeviceGet(CUdevice *out, int ordinal)
{
    lt_erec(LT_I_cuDeviceGet);

    if (!ready)            return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL)       return CUDA_ERROR_INVALID_VALUE;
    if (ordinal != 0)      return CUDA_ERROR_INVALID_VALUE;
    *out = 0;
    return CUDA_SUCCESS;
}

CUresult
cuDeviceGetName(char *name, int len, CUdevice dev)
{
    static const char id[] = "Latimer Virtual Wave";

    lt_erec(LT_I_cuDeviceGetName);

    if (!ready)                    return CUDA_ERROR_NOT_INITIALIZED;
    if (name == NULL || len <= 0)  return CUDA_ERROR_INVALID_VALUE;
    if (dev != 0)                  return CUDA_ERROR_INVALID_VALUE;

    size_t n = sizeof id - 1u;
    if (n > (size_t)len - 1u) n = (size_t)len - 1u;
    memcpy(name, id, n);
    name[n] = '\0';
    return CUDA_SUCCESS;
}

CUresult
cuDeviceGetPCIBusId(char *buf, int len, CUdevice dev)
{
    static const char id[] = "0000:00:00.0";

    lt_erec(LT_I_cuDeviceGetPCIBusId);

    assert(sizeof id == 13u);
    assert(LT_FA_N > 0);

    if (!ready)                  return CUDA_ERROR_NOT_INITIALIZED;
    if (buf == NULL || len < 0)  return CUDA_ERROR_INVALID_VALUE;
    if (dev != 0)                return CUDA_ERROR_INVALID_DEVICE;
    if ((size_t)len < sizeof id) {
        memcpy(buf, id, (size_t)len);
        return CUDA_ERROR_INVALID_VALUE;
    }
    memcpy(buf, id, sizeof id);
    return CUDA_SUCCESS;
}

static CUresult uuid(CUuuid *out, CUdevice dev)
{
    static const char id[16] = { 'L','a','t','i','m','e','r','-',
                                 'V','W','a','v','e','-','0','0' };

    assert(sizeof id == sizeof out->bytes);
    assert(id[0] == 'L');

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (dev != 0)    return CUDA_ERROR_INVALID_VALUE;
    memcpy(out->bytes, id, sizeof id);
    return CUDA_SUCCESS;
}

CUresult
cuDeviceGetUuid(CUuuid *out, CUdevice dev)
{
    lt_erec(LT_I_cuDeviceGetUuid);

    return uuid(out, dev);
}

CUresult
cuDeviceGetUuid_v2(CUuuid *out, CUdevice dev)
{
    lt_erec(LT_I_cuDeviceGetUuid_v2);

    return uuid(out, dev);
}

/* ---- Device attributes ---- */

typedef struct { int at; int v; } lt_datt_t;

static const lt_datt_t ATTR[] = {
    {  1, LT_MAX_DBLK }, {  2, LT_MAX_DBLK }, {  3, 1 }, {  4, 1 },
    {  5, INT32_MAX },   {  6, INT32_MAX },   {  7, INT32_MAX },
    { 10, LT_CU_WAVE },  { 16, 1 },  { 17, 0 },  { 18, 1 },  { 19, 1 },
    { 20, 0 },  { 33, 0 },  { 34, 0 },  { 35, 0 },  { 40, 0 },  { 41, 1 },
    { 50, 0 },  { 75, LT_CU_SM / 10u },  { 76, LT_CU_SM % 10u },
    { 83, 0 },  { 87, 1 },  { 89, 0 },  { 95, 0 },  { 102, 0 }
};

#define ATTR_N ((uint32_t)(sizeof ATTR / sizeof ATTR[0]))

CUresult
cuDeviceGetAttribute(int *out, int attr, CUdevice dev)
{
    lt_erec(LT_I_cuDeviceGetAttribute);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (dev != 0)    return CUDA_ERROR_INVALID_VALUE;

    for (uint32_t i = 0; i < ATTR_N; i++)
        if (ATTR[i].at == attr) { *out = ATTR[i].v; return CUDA_SUCCESS; }
    return CUDA_ERROR_INVALID_VALUE;
}

CUresult
cuCtxCreate_v2(void **ctx, unsigned flags, CUdevice dev)
{
    lt_erec(LT_I_cuCtxCreate_v2);

    (void)flags;
    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (ctx == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (dev != 0)    return CUDA_ERROR_INVALID_VALUE;
    *ctx = (void *)&ready;
    return CUDA_SUCCESS;
}

/* ---- What the kernels printed ---- */

/* per cuda-ext Device-Side printf */
static void prdrn(void)
{
    lt_prng_t r[2];

    assert(LT_MAX_DKERN != 0u);
    assert(sizeof PRO != 0u);

    r[1].p   = (const uint8_t *)lt_abase();
    r[1].at  = (uint64_t)(uintptr_t)r[1].p;
    r[1].len = (r[1].p != NULL) ? lt_aused() : 0u;
    for (uint32_t i = 0; ready && i < LT_MAX_DKERN; i++) {
        lt_dkrn_t *k = &krns[i];
        uint8_t   *g = !k->card ? k->gp : AMD ? (uint8_t *)k->adm.gp : NULL;
        uint32_t   n, lost;

        if (k->used == 0u || k->rsz == 0u || g == NULL) continue;
        r[0].p = g; r[0].at = (uint64_t)(uintptr_t)g;
        r[0].len = k->card ? k->adm.gsz : k->gcap;
        n = lt_bprn(g + k->rat, k->rsz, r, 2u, PRO, (uint32_t)sizeof PRO,
                    &lost);
        if (lost != 0u)
            fprintf(stderr, "latimer: %u printf records did not fit and "
                            "were dropped\n", lost);
        if (n != 0u) fwrite(PRO, 1u, n, stdout);
        if (n != 0u) fflush(stdout);
    }
}

CUresult
cuCtxDestroy_v2(void *ctx)
{
    lt_erec(LT_I_cuCtxDestroy_v2);

    (void)ctx;
    prdrn();
    return ready ? CUDA_SUCCESS : CUDA_ERROR_NOT_INITIALIZED;
}

CUresult
cuCtxSynchronize(void)
{
    lt_erec(LT_I_cuCtxSynchronize);

    prdrn();
    return ready ? CUDA_SUCCESS : CUDA_ERROR_NOT_INITIALIZED;
}

/* ---- Memory ---- */

CUresult
cuMemAlloc_v2(CUdeviceptr *out, size_t size)
{
    void *p;

    lt_erec(LT_I_cuMemAlloc_v2);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;

    p = carve(size);
    if (p == NULL) return CUDA_ERROR_OUT_OF_MEMORY;
    *out = (CUdeviceptr)(uintptr_t)p;
    LT_OBS(LT_O_ALLOC, 0u, (uint64_t)*out, (uint64_t)size);
    return CUDA_SUCCESS;
}

CUresult
cuMemFree_v2(CUdeviceptr ptr)
{
    lt_erec(LT_I_cuMemFree_v2);

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    LT_OBS(LT_O_RELEASE, 0u, (uint64_t)ptr, 0u);
    yield((uint64_t)ptr);
    return CUDA_SUCCESS;
}

CUresult
cuMemcpyHtoD_v2(CUdeviceptr dst, const void *src, size_t size)
{
    lt_erec(LT_I_cuMemcpyHtoD_v2);

    if (!ready)                  return CUDA_ERROR_NOT_INITIALIZED;
    if (dst == 0u || src == NULL) return CUDA_ERROR_INVALID_VALUE;
    memcpy((void *)(uintptr_t)dst, src, size);
    LT_OBS(LT_O_COPYIN, 0u, (uint64_t)dst, (uint64_t)size);
    return CUDA_SUCCESS;
}

CUresult
cuMemcpyDtoH_v2(void *dst, CUdeviceptr src, size_t size)
{
    lt_erec(LT_I_cuMemcpyDtoH_v2);

    if (!ready)                  return CUDA_ERROR_NOT_INITIALIZED;
    if (dst == NULL || src == 0u) return CUDA_ERROR_INVALID_VALUE;
    prdrn();
    memcpy(dst, (const void *)(uintptr_t)src, size);
    LT_OBS(LT_O_COPYOUT, 0u, (uint64_t)src, (uint64_t)size);
    return CUDA_SUCCESS;
}

CUresult
cuMemHostAlloc(void **out, size_t size, unsigned flags)
{
    lt_erec(LT_I_cuMemHostAlloc);

    (void)flags;
    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;

    *out = carve(size);
    return (*out != NULL) ? CUDA_SUCCESS : CUDA_ERROR_OUT_OF_MEMORY;
}

CUresult
cuMemFreeHost(void *ptr)
{
    lt_erec(LT_I_cuMemFreeHost);

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    yield((uint64_t)(uintptr_t)ptr);
    return CUDA_SUCCESS;
}

CUresult
cuMemHostGetDevicePointer_v2(CUdeviceptr *out, void *host, unsigned flags)
{
    lt_erec(LT_I_cuMemHostGetDevicePointer_v2);

    (void)flags;
    if (!ready)                    return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL || host == NULL) return CUDA_ERROR_INVALID_VALUE;
    *out = (CUdeviceptr)(uintptr_t)host;
    return CUDA_SUCCESS;
}

/* ---- Virtual memory ---- */

static uint32_t vafind(uint64_t p, uint64_t n)
{
    assert(LT_MAX_DVA > 0u);
    assert(n != 0u);

    for (uint32_t i = 0; i < LT_MAX_DVA; i++)
        if (vas[i].used != 0u && p >= vas[i].base
            && p + n <= vas[i].base + vas[i].size) return i;
    return LT_MAX_DVA;
}

static uint32_t vhfind(CUmemGenericAllocationHandle h)
{
    assert(LT_MAX_DVH > 0u);
    assert(sizeof h >= 4u);

    if (h == 0u || h > (CUmemGenericAllocationHandle)LT_MAX_DVH)
        return LT_MAX_DVH;
    return vhs[h - 1u].used != 0u ? (uint32_t)(h - 1u) : LT_MAX_DVH;
}

static uint32_t vmfind(uint64_t p)
{
    assert(LT_MAX_DVM > 0u);
    assert(p != 0u);

    for (uint32_t i = 0; i < LT_MAX_DVM; i++)
        if (vms[i].used != 0u && vms[i].va == p) return i;
    return LT_MAX_DVM;
}

static uint32_t vmover(uint64_t p, uint64_t n)
{
    assert(LT_MAX_DVM > 0u);
    assert(n != 0u);

    for (uint32_t i = 0; i < LT_MAX_DVM; i++)
        if (vms[i].used != 0u && p < vms[i].va + vms[i].size
            && vms[i].va < p + n) return i;
    return LT_MAX_DVM;
}

static int vprotok(int f)
{
    assert(LT_MAX_DVM > 0u);
    assert(LT_VMGRAN != 0u);

    return f == (int)LT_VM_MEM_ACCESS_FLAGS_PROT_NONE
        || f == (int)LT_VM_MEM_ACCESS_FLAGS_PROT_READ
        || f == (int)LT_VM_MEM_ACCESS_FLAGS_PROT_READWRITE;
}

CUresult
cuMemGetAllocationGranularity(size_t *out, const CUmemAllocationProp *prop,
                              unsigned option)
{
    lt_erec(LT_I_cuMemGetAllocationGranularity);

    assert(LT_VMGRAN != 0u);
    assert((LT_VMGRAN & (LT_VMGRAN - 1u)) == 0u);

    if (!ready)                      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL || prop == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (prop->type != (int)LT_VM_MEM_ALLOCATION_TYPE_PINNED)
        return CUDA_ERROR_INVALID_VALUE;
    if (option != LT_VM_MEM_ALLOC_GRANULARITY_MINIMUM
        && option != LT_VM_MEM_ALLOC_GRANULARITY_RECOMMENDED)
        return CUDA_ERROR_INVALID_VALUE;
    *out = LT_VMGRAN;
    return CUDA_SUCCESS;
}

CUresult
cuMemAddressReserve(CUdeviceptr *out, size_t size, size_t align,
                    CUdeviceptr addr, unsigned long long flags)
{
    size_t a = align > LT_VMGRAN ? align : (size_t)LT_VMGRAN;
    void  *p;

    lt_erec(LT_I_cuMemAddressReserve);

    assert(LT_MAX_DVA > 0u);
    assert(LT_VMGRAN != 0u);

    (void)flags;
    if (!ready)                    return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL || size == 0u) return CUDA_ERROR_INVALID_VALUE;
    if (size % LT_VMGRAN != 0u)    return CUDA_ERROR_INVALID_VALUE;
    if (addr != 0u)                return CUDA_ERROR_OUT_OF_MEMORY;

    for (uint32_t i = 0; i < LT_MAX_DVA; i++) {
        if (vas[i].used != 0u) continue;
        p = AMD ? lt_adarn(size, a) : CARD ? lt_ndarn(size, a)
                                           : lt_abump(size, a);
        if (p == NULL) return CUDA_ERROR_OUT_OF_MEMORY;
        vas[i].base = (uint64_t)(uintptr_t)p;
        vas[i].size = (uint64_t)size;
        vas[i].used = 1u;
        *out = (CUdeviceptr)vas[i].base;
        LT_OBS(LT_O_ALLOC, 0u, vas[i].base, (uint64_t)size);
        return CUDA_SUCCESS;
    }
    return CUDA_ERROR_OUT_OF_MEMORY;
}

CUresult
cuMemAddressFree(CUdeviceptr ptr, size_t size)
{
    lt_erec(LT_I_cuMemAddressFree);

    assert(LT_MAX_DVA > 0u);
    assert(LT_MAX_DVM > 0u);

    if (!ready)                  return CUDA_ERROR_NOT_INITIALIZED;
    if (ptr == 0u || size == 0u) return CUDA_ERROR_INVALID_VALUE;

    for (uint32_t i = 0; i < LT_MAX_DVA; i++) {
        if (vas[i].used == 0u || vas[i].base != (uint64_t)ptr) continue;
        if (vas[i].size != (uint64_t)size) return CUDA_ERROR_INVALID_VALUE;
        if (vmover((uint64_t)ptr, (uint64_t)size) != LT_MAX_DVM)
            return CUDA_ERROR_INVALID_VALUE;
        vas[i].used = 0u;
        LT_OBS(LT_O_RELEASE, 0u, (uint64_t)ptr, (uint64_t)size);
        return CUDA_SUCCESS;
    }
    return CUDA_ERROR_INVALID_VALUE;
}

CUresult
cuMemCreate(CUmemGenericAllocationHandle *out, size_t size,
            const CUmemAllocationProp *prop, unsigned long long flags)
{
    lt_erec(LT_I_cuMemCreate);

    assert(LT_MAX_DVH > 0u);
    assert(LT_VMGRAN != 0u);

    (void)flags;
    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL || prop == NULL || size == 0u)
        return CUDA_ERROR_INVALID_VALUE;
    if (size % LT_VMGRAN != 0u) return CUDA_ERROR_INVALID_VALUE;
    if (prop->type != (int)LT_VM_MEM_ALLOCATION_TYPE_PINNED)
        return CUDA_ERROR_INVALID_VALUE;
    if (prop->rhandle != (int)LT_VM_MEM_HANDLE_TYPE_NONE)
        return CUDA_ERROR_NOT_SUPPORTED;
    if (prop->location.type != (int)LT_VM_MEM_LOCATION_TYPE_DEVICE)
        return CUDA_ERROR_NOT_SUPPORTED;
    if (prop->location.id != 0) return CUDA_ERROR_INVALID_VALUE;

    for (uint32_t i = 0; i < LT_MAX_DVH; i++) {
        if (vhs[i].used != 0u) continue;
        vhs[i].size  = (uint64_t)size;
        vhs[i].at    = 0u;
        vhs[i].used  = 1u;
        vhs[i].gone  = 0u;
        vhs[i].bound = 0u;
        *out = (CUmemGenericAllocationHandle)i + 1u;
        return CUDA_SUCCESS;
    }
    return CUDA_ERROR_OUT_OF_MEMORY;
}

CUresult
cuMemRelease(CUmemGenericAllocationHandle h)
{
    uint32_t i;

    lt_erec(LT_I_cuMemRelease);

    assert(LT_MAX_DVH > 0u);
    assert(sizeof h >= 4u);

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    i = vhfind(h);
    if (i == LT_MAX_DVH) return CUDA_ERROR_INVALID_VALUE;
    vhs[i].gone = 1u;
    if (vhs[i].bound == 0u) vhs[i].used = 0u;
    return CUDA_SUCCESS;
}

CUresult
cuMemMap(CUdeviceptr ptr, size_t size, size_t off,
         CUmemGenericAllocationHandle h, unsigned long long flags)
{
    uint32_t i;

    lt_erec(LT_I_cuMemMap);

    assert(LT_MAX_DVM > 0u);
    assert(LT_MAX_DVH > 0u);

    (void)flags;
    if (!ready)                  return CUDA_ERROR_NOT_INITIALIZED;
    if (ptr == 0u || size == 0u) return CUDA_ERROR_INVALID_VALUE;
    if (off != 0u) {
        (void)LT_W0(LT_W_VMOFF, LT_EHOLE);
        return CUDA_ERROR_NOT_SUPPORTED;
    }
    i = vhfind(h);
    if (i == LT_MAX_DVH)               return CUDA_ERROR_INVALID_VALUE;
    if (vhs[i].size != (uint64_t)size) return CUDA_ERROR_INVALID_VALUE;
    if (vhs[i].bound != 0u)            return CUDA_ERROR_INVALID_VALUE;
    if (vhs[i].at != 0u && vhs[i].at != (uint64_t)ptr) {
        (void)LT_W0(LT_W_VMTWICE, LT_EHOLE);
        return CUDA_ERROR_NOT_SUPPORTED;
    }
    if (vafind((uint64_t)ptr, (uint64_t)size) == LT_MAX_DVA)
        return CUDA_ERROR_INVALID_VALUE;
    if (vmover((uint64_t)ptr, (uint64_t)size) != LT_MAX_DVM)
        return CUDA_ERROR_INVALID_VALUE;

    for (uint32_t k = 0; k < LT_MAX_DVM; k++) {
        if (vms[k].used != 0u) continue;
        vms[k].va    = (uint64_t)ptr;
        vms[k].size  = (uint64_t)size;
        vms[k].h     = i;
        vms[k].prot  = (int)LT_VM_MEM_ACCESS_FLAGS_PROT_NONE;
        vms[k].used  = 1u;
        vhs[i].at    = (uint64_t)ptr;
        vhs[i].bound = 1u;
        return CUDA_SUCCESS;
    }
    return CUDA_ERROR_OUT_OF_MEMORY;
}

CUresult
cuMemUnmap(CUdeviceptr ptr, size_t size)
{
    uint32_t m, i;

    lt_erec(LT_I_cuMemUnmap);

    assert(LT_MAX_DVM > 0u);
    assert(LT_MAX_DVH > 0u);

    if (!ready)                  return CUDA_ERROR_NOT_INITIALIZED;
    if (ptr == 0u || size == 0u) return CUDA_ERROR_INVALID_VALUE;
    m = vmfind((uint64_t)ptr);
    if (m == LT_MAX_DVM)               return CUDA_ERROR_INVALID_VALUE;
    if (vms[m].size != (uint64_t)size) return CUDA_ERROR_INVALID_VALUE;
    i = vms[m].h;
    vms[m].used = 0u;
    if (i < LT_MAX_DVH) {
        vhs[i].bound = 0u;
        if (vhs[i].gone != 0u) vhs[i].used = 0u;
    }
    return CUDA_SUCCESS;
}

CUresult
cuMemSetAccess(CUdeviceptr ptr, size_t size, const CUmemAccessDesc *desc,
               size_t count)
{
    uint32_t m;

    lt_erec(LT_I_cuMemSetAccess);

    assert(LT_MAX_DVM > 0u);
    assert(LT_MAX_DVA > 0u);

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    if (ptr == 0u || size == 0u || desc == NULL || count == 0u)
        return CUDA_ERROR_INVALID_VALUE;
    if (count > LT_MAX_DVA) return CUDA_ERROR_INVALID_VALUE;
    m = vmfind((uint64_t)ptr);
    if (m == LT_MAX_DVM)               return CUDA_ERROR_INVALID_VALUE;
    if (vms[m].size != (uint64_t)size) return CUDA_ERROR_INVALID_VALUE;

    for (size_t k = 0; k < count; k++) {
        if (desc[k].location.type != (int)LT_VM_MEM_LOCATION_TYPE_DEVICE)
            return CUDA_ERROR_NOT_SUPPORTED;
        if (desc[k].location.id != 0) {
            (void)LT_W0(LT_W_CNOPEER, LT_EHOLE);
            return CUDA_ERROR_INVALID_VALUE;
        }
        if (!vprotok(desc[k].flags)) return CUDA_ERROR_INVALID_VALUE;
    }
    vms[m].prot = desc[count - 1u].flags;
    return CUDA_SUCCESS;
}

/* ---- Modules ---- */

static lt_dmod_t *freemod(void)
{
    for (uint32_t i = 0; i < LT_MAX_DMOD; i++)
        if (mods[i].used == 0u) return &mods[i];
    return NULL;
}

static lt_dkrn_t *freekrn(void)
{
    for (uint32_t i = 0; i < LT_MAX_DKERN; i++)
        if (krns[i].used == 0u) return &krns[i];
    return NULL;
}

static lt_res_t kmem(lt_dkrn_t *k)
{
    assert(k != NULL);
    assert(k->used == 0u);

    if (blk  == NULL) blk  = (lt_blk_t *)bump(sizeof *blk);
    if (k->x == NULL) k->x = (HMOD *)bump(sizeof *k->x);
    if (blk != NULL && k->x != NULL) return LT_OK;
    return LT_WHY(LT_W_DKFULL, LT_EFULL, NULL, 0u,
                  (uint32_t)(sizeof *blk + sizeof *k->x),
                  (uint32_t)(lt_asize() - lt_aused()));
}

static lt_res_t mmem(lt_dmod_t *m)
{
    assert(m != NULL);
    assert(m->sass == 0u);

    if (m->mod != NULL) return LT_OK;
    m->mod = (lt_pmod_t *)bump(sizeof *m->mod);
    if (m->mod != NULL) return LT_OK;
    return LT_WHY(LT_W_DMFULL, LT_EFULL, NULL, 0u,
                  (uint32_t)sizeof *m->mod,
                  (uint32_t)(lt_asize() - lt_aused()));
}

/* ---- Sniffing an image the caller gave no length for ---- */

#define D_SHENT   64u
#define D_NOBITS  8u
#define D_ELFMAG  0x7Fu

static uint32_t rd16(const uint8_t *p)
{
    assert(p != NULL);

    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t rd32(const uint8_t *p)
{
    assert(p != NULL);

    return rd16(p) | (rd16(p + 2u) << 16);
}

static uint64_t rd64(const uint8_t *p)
{
    assert(p != NULL);

    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4u) << 32);
}

static uint32_t seclen(const uint8_t *p, uint64_t sho, uint32_t num,
                       uint64_t end)
{
    assert(p != NULL);
    assert(num != 0u && end <= LT_MAX_DTEXT);

    for (uint32_t i = 0; i < num; i++) {
        const uint8_t *h = p + sho + (uint64_t)i * D_SHENT;
        uint64_t       o, z;

        if (rd32(h + 4u) == D_NOBITS) continue;
        o = rd64(h + 24u);
        z = rd64(h + 32u);
        if (o > LT_MAX_DTEXT || z > LT_MAX_DTEXT) return 0u;
        if (o + z > end) end = o + z;
        if (end > LT_MAX_DTEXT) return 0u;
    }
    return (uint32_t)end;
}

static uint32_t elflen(const uint8_t *p)
{
    uint64_t sho, end;
    uint32_t num;

    assert(p != NULL);
    assert(p[0] == D_ELFMAG);

    if (p[1] != 'E' || p[2] != 'L' || p[3] != 'F') return 0u;
    if (p[4] != 2u || p[5] != 1u)                  return 0u;
    if (rd16(p + 58u) != D_SHENT)                  return 0u;

    sho = rd64(p + 40u);
    num = rd16(p + 60u);
    if (num == 0u || sho < D_SHENT || sho > LT_MAX_DTEXT) return 0u;
    end = sho + (uint64_t)num * D_SHENT;
    if (end > LT_MAX_DTEXT) return 0u;
    return seclen(p, sho, num, end);
}

/* ---- Two front ends behind one entry point ---- */

static lt_res_t ldimg(lt_dmod_t *m)
{
    assert(m != NULL);
    assert(m->size != 0u);

    if (imgof == m) return LT_OK;
    imgof = NULL;
    if (lt_load(&IMG, (const uint8_t *)m->text, m->size) != LT_OK)
        return LT_EBAD;
    if (IMG.isa != LT_ISA_SASS)
        return LT_WHY(LT_W_BADISA, LT_EISA, NULL, 0u, IMG.machine, 190u);
    imgof = m;
    return LT_OK;
}

static lt_res_t open1(lt_dmod_t *m)
{
    assert(m != NULL);
    assert(m->size < LT_MAX_DTEXT);

    if (m->sass != 0u) {
        if (ldimg(m) != LT_OK) return LT_EBAD;
        m->nfn = lt_snkr(&IMG);
    } else {
        if (mmem(m) != LT_OK) return LT_EFULL;
        if (lt_pmod(m->mod, m->text, m->size) != LT_OK) return LT_EBAD;
        m->nfn = m->mod->nfn;
    }
    return m->nfn == 0u ? LT_W0(LT_W_NOFUNC, LT_EBAD) : LT_OK;
}

static CUresult fat1(void **mod, const void *image, uint32_t kind)
{
    lt_fent_t e;
    uint8_t  *buf = NULL;
    uint32_t  got = 0u;
    CUresult  r;

    assert(mod != NULL);
    assert(image != NULL);

    *mod = NULL;
    if (lt_fpick(image, LT_CU_SM, kind, &e) != LT_OK)
        return CUDA_ERROR_INVALID_IMAGE;
    r = lt_dmrsv(mod, &buf, e.dsz);
    if (r != CUDA_SUCCESS) return r;
    if (lt_fdec(&e, buf, e.dsz, &got) != LT_OK) got = 0u;
    r = lt_dmfin(*mod, got);
    if (r != CUDA_SUCCESS) *mod = NULL;
    return r;
}

CUresult
lt_dmfat(void **mod, const void *image)
{
    CUresult r;

    assert(LT_FK_CUB != LT_FK_PTX);
    assert(LT_CU_SM > 0u);

    if (!ready)                       return CUDA_ERROR_NOT_INITIALIZED;
    if (mod == NULL || image == NULL) return CUDA_ERROR_INVALID_VALUE;

    r = fat1(mod, image, LT_FK_CUB);
    if (r == CUDA_SUCCESS) return r;
    return fat1(mod, image, LT_FK_PTX);
}

CUresult
cuModuleLoadData(void **mod, const void *image)
{
    const uint8_t *p = (const uint8_t *)image;
    uint8_t       *buf = NULL;
    CUresult       r;
    size_t         n;

    lt_erec(LT_I_cuModuleLoadData);

    if (!ready)                       return CUDA_ERROR_NOT_INITIALIZED;
    if (mod == NULL || image == NULL) return CUDA_ERROR_INVALID_VALUE;

    if (rd32(p) == LT_F_MAGIC) return lt_dmfat(mod, image);
    n = (p[0] == D_ELFMAG) ? elflen(p) : strlen((const char *)image);
    if (n == 0u || n >= LT_MAX_DSNIF) return CUDA_ERROR_INVALID_IMAGE;

    r = lt_dmrsv(mod, &buf, (uint32_t)n);
    if (r != CUDA_SUCCESS) return r;
    memcpy(buf, image, n);
    return lt_dmfin(*mod, (uint32_t)n);
}

CUresult
lt_dmrsv(void **mod, uint8_t **buf, uint32_t n)
{
    lt_dmod_t *m;

    assert(LT_MAX_DMOD > 0u);
    assert(sizeof mods > 0u);

    if (!ready)                       return CUDA_ERROR_NOT_INITIALIZED;
    if (mod == NULL || buf == NULL)   return CUDA_ERROR_INVALID_VALUE;
    if (n == 0u || n >= LT_MAX_DTEXT) return CUDA_ERROR_INVALID_IMAGE;
    *mod = NULL;
    *buf = NULL;
    m = freemod();
    if (m == NULL) return CUDA_ERROR_OUT_OF_MEMORY;
    if (imgof == m) imgof = NULL;
    if (m->cap <= n) {
        m->text = (char *)lt_abump((size_t)n + 1u, 8u);
        m->cap  = (m->text != NULL) ? (n + 1u) : 0u;
    }
    if (m->text == NULL) return CUDA_ERROR_OUT_OF_MEMORY;
    m->used = 2u;
    *mod    = m;
    *buf    = (uint8_t *)m->text;
    return CUDA_SUCCESS;
}

CUresult
lt_dmfin(void *mod, uint32_t n)
{
    lt_dmod_t *m = (lt_dmod_t *)mod;
    lt_res_t   r;

    assert(LT_MAX_DMOD > 0u);
    assert(sizeof mods > 0u);

    if (!ready)    return CUDA_ERROR_NOT_INITIALIZED;
    if (m == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (n == 0u || n >= m->cap) { m->used = 0u; return CUDA_ERROR_INVALID_IMAGE; }
    m->text[n] = 0;
    m->size    = n;
    m->sass    = (uint8_t)(((uint8_t)m->text[0] == D_ELFMAG) ? 1u : 0u);
    r = open1(m);
    if (r != LT_OK) {
        m->used = 0u;
        return (r == LT_EFULL) ? CUDA_ERROR_OUT_OF_MEMORY
                               : CUDA_ERROR_INVALID_IMAGE;
    }
    m->used = 1u;
    LT_OBS(LT_O_LOAD, 0u, (uint64_t)n, (uint64_t)m->nfn);
    return CUDA_SUCCESS;
}

CUresult
cuModuleLoadDataEx(void **mod, const void *image, unsigned n,
                   int *opts, void **vals)
{
    lt_erec(LT_I_cuModuleLoadDataEx);

    (void)n; (void)opts; (void)vals;
    return cuModuleLoadData(mod, image);
}

CUresult
cuModuleUnload(void *mod)
{
    lt_dmod_t *m = (lt_dmod_t *)mod;

    lt_erec(LT_I_cuModuleUnload);

    if (!ready)     return CUDA_ERROR_NOT_INITIALIZED;
    if (m == NULL)  return CUDA_ERROR_INVALID_VALUE;

    prdrn();
    for (uint32_t i = 0; i < LT_MAX_DKERN; i++)
        if (krns[i].owner == m) krns[i].used = 0u;
    if (imgof == m) imgof = NULL;
    if (blkof != NULL && blkof->owner == m) blkof = NULL;
    m->used = 0u;
    LT_OBS(LT_O_DROP, 0u, 0u, 0u);
    return CUDA_SUCCESS;
}

static lt_res_t xcub(lt_dkrn_t *k, lt_dmod_t *m, uint32_t fn)
{
    const char *nm;
    lt_skd_t    kd;
    lt_xreq_t   q;
    lt_stgt_t   sm;

    assert(k != NULL && m != NULL);
    assert(m->sass != 0u);

    if (ldimg(m) != LT_OK) return LT_EBAD;
    nm = lt_sknm(&IMG, fn);
    if (nm == NULL) return LT_WHY(LT_W_NOFUNC, LT_EBAD, NULL, 0u, fn, m->nfn);
    if (lt_sprm(&k->pr, &IMG, nm) != LT_OK) return LT_EBAD;
    if (lt_skd(&kd, &IMG, nm, k->pr.cbase) != LT_OK) return LT_EBAD;
    if (kd.psize > LT_MAX_DPRM || k->pr.psize > kd.psize)
        return LT_WHY(LT_W_NOARGS, LT_EFULL, nm, 0u, kd.psize, LT_MAX_DPRM);
    k->psz = kd.psize;

    memset(&q, 0, sizeof q);
    q.isa  = LT_ISA_SASS;
    if (lt_stgt(&IMG, &sm) != LT_OK) return LT_EISA;
    q.tgt  = (uint32_t)sm;
    q.opt  = k->pr.cbase;
    q.img  = &IMG;
    q.name = nm;
    return (lt_xlate(blk, &q) == LT_OK) ? LT_OK : LT_EHOLE;
}

static uint32_t kfind(lt_dmod_t *m, const char *name)
{
    assert(m != NULL && name != NULL);
    assert(m->used != 0u);

    if (m->sass == 0u) {
        for (uint32_t i = 0; i < m->nfn && i < LT_MAX_PFN; i++)
            if (strcmp(m->mod->fns[i].name, name) == 0) return i;
        return m->nfn;
    }
    if (ldimg(m) != LT_OK) return m->nfn;
    for (uint32_t i = 0; i < m->nfn; i++) {
        const char *nm = lt_sknm(&IMG, i);

        if (nm != NULL && strcmp(nm, name) == 0) return i;
    }
    return m->nfn;
}

static lt_res_t xlate(lt_dkrn_t *k, lt_dmod_t *m, uint32_t fn)
{
    lt_xreq_t q;

    assert(k != NULL && m != NULL);
    assert(m->sass == 0u);

    memset(&q, 0, sizeof q);
    q.isa = LT_ISA_PTX;
    q.mod = m->mod;
    q.fn  = fn;
    return (lt_xlate(blk, &q) == LT_OK) ? LT_OK : LT_EHOLE;
}

static lt_res_t xblk(lt_dkrn_t *k, lt_dmod_t *m, uint32_t fn)
{
    lt_res_t r;

    assert(k != NULL && m != NULL);
    assert(blk != NULL);

    blkof = NULL;
    r = (m->sass != 0u) ? xcub(k, m, fn) : xlate(k, m, fn);
    if (r == LT_OK) blkof = k;
    return r;
}

static lt_res_t hold(lt_dkrn_t *k)
{
    assert(k != NULL);
    assert(k->used != 0u && k->owner != NULL);

    if (blkof == k) return LT_OK;
    if (blk == NULL) return LT_EBAD;
    return xblk(k, k->owner, k->fn);
}

static CUresult toc(lt_dkrn_t *k, const char *nm)
{
    uint32_t n = 0u;

    assert(k != NULL);
    assert(nm != NULL);

    lt_nini(&NMOD, nm, 1u);
    if (lt_nemit(&NMOD, blk) != LT_OK) return CUDA_ERROR_INVALID_IMAGE;
    if (lt_nvcub(CUB, (uint32_t)sizeof CUB, &n, &NMOD.k, NMOD.code, NMOD.clen)
        != LT_OK) return CUDA_ERROR_INVALID_IMAGE;
    if (lt_ndld(&k->ndm, CUB, &NMOD.k) != LT_OK) return CUDA_ERROR_INVALID_IMAGE;
    return CUDA_SUCCESS;
}

static CUresult toa(lt_dkrn_t *k, const char *nm)
{
    assert(k != NULL);
    assert(nm != NULL);

    lt_aini(&AMOD, LT_G_GFX942);
    if (lt_aemit(&AMOD, blk) != LT_OK) return CUDA_ERROR_INVALID_IMAGE;
    if (lt_ahsa(&AMOD, nm) != LT_OK)   return CUDA_ERROR_INVALID_IMAGE;
    if (lt_adld(&k->adm, AMOD.obj, nm, AMOD.narg, AMOD.smem, AMOD.gsz,
                AMOD.gdat, AMOD.trp) != LT_OK)
        return CUDA_ERROR_INVALID_IMAGE;
    return CUDA_SUCCESS;
}

/* ---- What a function says about itself ---- */

#define FA_MTHR 0
#define FA_SMEM 1
#define FA_CMEM 2
#define FA_LMEM 3
#define FA_REGS 4
#define FA_PTX  5
#define FA_BIN  6
#define FA_CCA  7
#define FA_DYN  8
#define FA_CARV 9

static void fput(lt_dkrn_t *k, int at, uint32_t v)
{
    assert(k != NULL);
    assert(at >= 0 && at < LT_FA_N);

    k->fat[at] = (v > (uint32_t)INT32_MAX) ? INT32_MAX : (int32_t)v;
    k->fhv    |= (uint16_t)(1u << at);
}

static void fdyn(lt_dkrn_t *k, uint32_t smem)
{
    assert(k != NULL);
    assert(LT_CU_SHBLK <= LT_CU_SHOPT);

    /* per probe obj/crt/func.jrnl */
    fput(k, FA_SMEM, smem);
    fput(k, FA_DYN, smem < (uint32_t)LT_CU_SHBLK
                    ? (uint32_t)LT_CU_SHBLK - smem : 0u);
    fput(k, FA_CCA, 0u);
    k->fat[FA_CARV] = -1;
    k->fhv         |= (uint16_t)(1u << FA_CARV);
}

static void fsass(lt_dkrn_t *k, const char *nm)
{
    lt_skat_t ka;
    uint32_t  mt = (uint32_t)LT_MAX_DBLK;

    assert(k != NULL);
    assert(nm != NULL);

    if (lt_skat(&ka, &IMG, nm) != LT_OK) return;
    if ((ka.have & LT_KA_MTHR) != 0u && ka.mthr < mt) mt = ka.mthr;
    fput(k, FA_MTHR, mt);
    fput(k, FA_CMEM, ka.cmem);
    fput(k, FA_BIN, ka.bin);
    if ((ka.have & LT_KA_LMEM) != 0u) fput(k, FA_LMEM, ka.lmem);
    if ((ka.have & LT_KA_REGS) != 0u) fput(k, FA_REGS, ka.regs);
    if ((ka.have & LT_KA_PTX) != 0u)  fput(k, FA_PTX, ka.ptx);
    fdyn(k, ka.smem);
}

static void fptx(lt_dkrn_t *k, const lt_dmod_t *m)
{
    const char *t;
    uint32_t    sm = 0u;

    assert(k != NULL && m != NULL);
    assert(m->mod != NULL);

    t = m->mod->target;
    if (strncmp(t, "sm_", 3u) == 0)
        for (uint32_t i = 3u; i < 6u && t[i] >= '0' && t[i] <= '9'; i++)
            sm = sm * 10u + (uint32_t)(t[i] - '0');
    fput(k, FA_MTHR, (uint32_t)LT_MAX_DBLK);
    fput(k, FA_BIN, LT_CU_SM);
    if (sm != 0u) fput(k, FA_PTX, sm);
    fdyn(k, blk->smem);
}

CUresult
cuModuleGetFunction(void **fn, void *mod, const char *name)
{
    lt_dmod_t *m = (lt_dmod_t *)mod;
    lt_dkrn_t *k;
    uint32_t   i;

    lt_erec(LT_I_cuModuleGetFunction);

    if (!ready)                                return CUDA_ERROR_NOT_INITIALIZED;
    if (fn == NULL || m == NULL || name == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (m->used == 0u)                         return CUDA_ERROR_INVALID_VALUE;

    i = kfind(m, name);
    if (i >= m->nfn) return CUDA_ERROR_NOT_FOUND;

    for (uint32_t j = 0; j < LT_MAX_DKERN; j++)
        if (krns[j].used != 0u && krns[j].owner == m && krns[j].fn == i) {
            *fn = &krns[j];
            return CUDA_SUCCESS;
        }

    k = freekrn();
    if (k == NULL) return CUDA_ERROR_OUT_OF_MEMORY;
    if (kmem(k) != LT_OK) return CUDA_ERROR_OUT_OF_MEMORY;
    memset(&k->pr, 0, sizeof k->pr);
    k->psz = 0u;
    if (xblk(k, m, i) != LT_OK) return CUDA_ERROR_INVALID_IMAGE;
    k->fhv  = 0u;
    if (m->sass != 0u) fsass(k, name); else fptx(k, m);
    k->card = 0u;
    if (CARD) {
        CUresult r;

        if (m->sass == 0u && !AMD) return CUDA_ERROR_NOT_SUPPORTED;
        r = AMD ? toa(k, name) : toc(k, name);
        if (r != CUDA_SUCCESS) return r;
        k->card = 1u;
    } else {
        HINI(k->x);
        if (HEMIT(k->x, blk) != LT_OK) return CUDA_ERROR_INVALID_IMAGE;
        if (blk->gmem > k->gcap) k->gp = (uint8_t *)bump(blk->gmem);
        if (blk->gmem > k->gcap && k->gp == NULL) return CUDA_ERROR_OUT_OF_MEMORY;
        if (blk->gmem > k->gcap) k->gcap = blk->gmem;
        if (blk->gmem != 0u) memcpy(k->gp, blk->gdat, blk->gmem);
    }

    k->owner = m;
    k->fn    = i;
    k->nins  = blk->nins;
    k->rat   = blk->pat;
    k->rsz   = blk->psz;
    k->used  = 1u;
    *fn      = k;
    LT_OBS(LT_O_XLATE, i, (uint64_t)blk->nins, (uint64_t)blk->nval);
    LT_OBS(LT_O_CARRY, i, (uint64_t)m->sass, (uint64_t)blk->nins);
    lt_ecar(m->sass, name);
    return CUDA_SUCCESS;
}

/* ---- Libraries ---- */

CUresult
cuModuleLoadFatBinary(void **mod, const void *fat)
{
    lt_erec(LT_I_cuModuleLoadFatBinary);

    assert(LT_MAX_DMOD > 0u);
    assert(sizeof mods > 0u);

    return lt_dmfat(mod, fat);
}

CUresult
cuLibraryLoadData(void **lib, const void *code, int *jopt, void **jval,
                  unsigned njopt, int *lopt, void **lval, unsigned nlopt)
{
    lt_erec(LT_I_cuLibraryLoadData);

    assert(LT_MAX_DMOD > 0u);
    assert(sizeof mods > 0u);

    (void)jopt; (void)jval; (void)njopt;
    (void)lopt; (void)lval; (void)nlopt;
    if (!ready)                       return CUDA_ERROR_NOT_INITIALIZED;
    if (lib == NULL || code == NULL)  return CUDA_ERROR_INVALID_VALUE;
    return cuModuleLoadData(lib, code);
}

CUresult
cuLibraryUnload(void *lib)
{
    lt_erec(LT_I_cuLibraryUnload);

    assert(LT_MAX_DMOD > 0u);
    assert(sizeof mods > 0u);

    return cuModuleUnload(lib);
}

CUresult
cuLibraryGetModule(void **mod, void *lib)
{
    lt_dmod_t *m = (lt_dmod_t *)lib;

    lt_erec(LT_I_cuLibraryGetModule);

    assert(LT_MAX_DMOD > 0u);
    assert(sizeof mods > 0u);

    if (!ready)                   return CUDA_ERROR_NOT_INITIALIZED;
    if (mod == NULL || m == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (m->used == 0u)            return CUDA_ERROR_INVALID_HANDLE;
    *mod = lib;
    return CUDA_SUCCESS;
}

CUresult
cuLibraryGetKernel(void **krn, void *lib, const char *name)
{
    lt_erec(LT_I_cuLibraryGetKernel);

    assert(LT_MAX_DKERN > 0u);
    assert(sizeof krns > 0u);

    return cuModuleGetFunction(krn, lib, name);
}

CUresult
cuKernelGetFunction(void **fn, void *krn)
{
    lt_dkrn_t *k = (lt_dkrn_t *)krn;

    lt_erec(LT_I_cuKernelGetFunction);

    assert(LT_MAX_DKERN > 0u);
    assert(sizeof krns > 0u);

    if (!ready)                  return CUDA_ERROR_NOT_INITIALIZED;
    if (fn == NULL || k == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (k->used == 0u)           return CUDA_ERROR_INVALID_HANDLE;
    *fn = krn;
    return CUDA_SUCCESS;
}

/* ---- Launch ---- */

static CUresult pack(lt_dkrn_t *k, void **args)
{
    assert(k != NULL);
    assert(k->pr.n <= LT_MAX_SPRM);

    memset(PRM, 0, sizeof PRM);
    for (uint32_t i = 0; i < k->pr.n; i++) {
        uint32_t o = k->pr.off[i];
        uint32_t w = k->pr.siz[i];

        if (args[i] == NULL)            return CUDA_ERROR_INVALID_VALUE;
        if (o + w > k->psz)             return CUDA_ERROR_INVALID_VALUE;
        memcpy(PRMP + o, args[i], w);
    }
    return CUDA_SUCCESS;
}

static CUresult margs(lt_dkrn_t *k, lt_lnch_t *lp, void **args)
{
    uint32_t na;

    assert(k != NULL && lp != NULL);
    assert(k->owner != NULL);

    if (k->owner->sass != 0u) {
        if (args == NULL && k->pr.n > 0u) return CUDA_ERROR_INVALID_VALUE;
        lp->arg[0] = (uint64_t)(uintptr_t)PRMP;
        return pack(k, args);
    }
    na = k->card ? k->adm.np : k->x->narg;
    if (na > LT_MAX_KARG) return CUDA_ERROR_INVALID_VALUE;
    if (args == NULL && na > 0u) return CUDA_ERROR_INVALID_VALUE;
    for (uint32_t i = 0, po = 0u; i < na; i++) {
        uint32_t w = k->owner->mod->fns[k->fn].psz[i];

        if (args[i] == NULL) return CUDA_ERROR_INVALID_VALUE;
        if (w > sizeof lp->arg[i]) {
            if (po + w > sizeof PRM) return CUDA_ERROR_INVALID_VALUE;
            memcpy(PRMP + po, args[i], w);
            lp->arg[i] = (uint64_t)(uintptr_t)(PRMP + po);
            po = (po + w + 7u) & ~7u;
            continue;
        }
        if (w == 0u) w = (uint32_t)sizeof lp->arg[i];
        memcpy(&lp->arg[i], args[i], w);
    }
    return CUDA_SUCCESS;
}

CUresult
cuLaunchKernel(void *fn,
               unsigned gx, unsigned gy, unsigned gz,
               unsigned bx, unsigned by, unsigned bz,
               unsigned shmem, void *stream,
               void **args, void **extra)
{
    lt_dkrn_t *k = (lt_dkrn_t *)fn;
    lt_lnch_t *lp = &LNCH;
    CUresult   r;

    lt_erec(LT_I_cuLaunchKernel);

    (void)stream; (void)extra;

    if (!ready)                   return CUDA_ERROR_NOT_INITIALIZED;
    if (k == NULL || k->used == 0u) return CUDA_ERROR_INVALID_VALUE;
    prdrn();
    if (!k->card && k->x->narg > LT_MAX_KARG) return CUDA_ERROR_INVALID_VALUE;
    if (gx == 0u || gy == 0u || gz == 0u) {
        lt_wput(LT_W_LBLKSHP, LT_EBAD, "grid", 0u, gx, gy * gz);
        return CUDA_ERROR_INVALID_VALUE;
    }
    if (bx == 0u || by == 0u || bz == 0u) {
        lt_wput(LT_W_LBLKSHP, LT_EBAD, "block", 0u, bx, by * bz);
        return CUDA_ERROR_INVALID_VALUE;
    }

    memset(lp, 0, sizeof *lp);
    r = margs(k, lp, args);
    if (r != CUDA_SUCCESS) return r;
    lp->gmem   = (uint64_t)(uintptr_t)k->gp;
    lp->dsh    = shmem;
    lp->lsz[0] = bx; lp->lsz[1] = by; lp->lsz[2] = bz;
    lp->gsz[0] = gx; lp->gsz[1] = gy; lp->gsz[2] = gz;

    LT_OBS(LT_O_LAUNCH, k->fn, (uint64_t)gx * gy * gz, (uint64_t)bx);

    if (k->card) {
        uint32_t g3[3], l3[3];

        g3[0] = gx; g3[1] = gy; g3[2] = gz;
        l3[0] = bx; l3[1] = by; l3[2] = bz;
        if (AMD) {
            if (lt_adrun(&k->adm, lp->arg, k->adm.np, g3, l3, shmem) != LT_OK)
                return CUDA_ERROR_UNKNOWN;
        } else if (lt_ndrun(&k->ndm, lp->arg, k->ndm.np, g3, l3, shmem)
                   != LT_OK)
            return CUDA_ERROR_UNKNOWN;
        LT_OBS(LT_O_RETIRE, k->fn, (uint64_t)gx * gy * gz, 0u);
        return CUDA_SUCCESS;
    }

    for (uint32_t z = 0; z < gz; z++)
        for (uint32_t y = 0; y < gy; y++)
            for (uint32_t x = 0; x < gx; x++) {
                lp->gid[0] = x; lp->gid[1] = y; lp->gid[2] = z;
                LT_OBS(LT_O_GROUP, 0u, (uint64_t)((z * gy + y) * gx + x), 0u);
                if (HRUN(k->x, lp) != LT_OK) return CUDA_ERROR_UNKNOWN;
            }
    LT_OBS(LT_O_RETIRE, k->fn, (uint64_t)gx * gy * gz, 0u);
    return CUDA_SUCCESS;
}

/* ---- Looking at a kernel that stopped ---- */

CUresult
lt_dnkr(void *mod, uint32_t *out)
{
    const lt_dmod_t *m = (const lt_dmod_t *)mod;

    assert(LT_MAX_DMOD > 0u);
    assert(sizeof mods > 0u);

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    if (m == NULL || m->used == 0u || out == NULL)
        return CUDA_ERROR_INVALID_VALUE;

    *out = m->nfn;
    return CUDA_SUCCESS;
}

CUresult
lt_dknm(void *mod, uint32_t i, const char **out)
{
    lt_dmod_t *m = (lt_dmod_t *)mod;

    assert(LT_MAX_PFN > 0u);
    assert(sizeof mods > 0u);

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    if (m == NULL || m->used == 0u || out == NULL)
        return CUDA_ERROR_INVALID_VALUE;
    if (i >= m->nfn) return CUDA_ERROR_INVALID_VALUE;

    if (m->sass == 0u) {
        if (i >= LT_MAX_PFN || m->mod == NULL)
            return CUDA_ERROR_INVALID_VALUE;
        *out = m->mod->fns[i].name;
        return CUDA_SUCCESS;
    }
    if (ldimg(m) != LT_OK) return CUDA_ERROR_INVALID_IMAGE;
    *out = lt_sknm(&IMG, i);
    return (*out != NULL) ? CUDA_SUCCESS : CUDA_ERROR_NOT_FOUND;
}

CUresult
lt_dnins(void *fn, uint32_t *out)
{
    lt_dkrn_t *k = (lt_dkrn_t *)fn;

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    if (k == NULL || k->used == 0u || out == NULL)
        return CUDA_ERROR_INVALID_VALUE;

    *out = k->nins;
    return CUDA_SUCCESS;
}

CUresult
lt_dinsn(void *fn, uint32_t i, uint32_t *op, uint32_t *ty, int32_t *dst)
{
    lt_dkrn_t     *k = (lt_dkrn_t *)fn;
    const lt_bin_t *n;

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    if (k == NULL || k->used == 0u)   return CUDA_ERROR_INVALID_VALUE;
    if (op == NULL || ty == NULL || dst == NULL)
        return CUDA_ERROR_INVALID_VALUE;
    if (i >= k->nins)                 return CUDA_ERROR_INVALID_VALUE;
    if (hold(k) != LT_OK || blk->nins != k->nins)
        return CUDA_ERROR_INVALID_IMAGE;

    n    = &blk->ins[i];
    *op  = n->op;
    *ty  = n->ty;
    *dst = (n->na != 0u && (lt_ir_ops[n->op].flags & LT_IF_SINK) == 0u)
           ? n->a[0] : LT_V_NONE;
    return CUDA_SUCCESS;
}

CUresult
lt_dslot(void *fn, int32_t v, uint64_t *out)
{
    lt_dkrn_t *k = (lt_dkrn_t *)fn;

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    if (k == NULL || k->used == 0u || out == NULL)
        return CUDA_ERROR_INVALID_VALUE;

    *out = HVAL(k->x, &LNCH, v);
    return CUDA_SUCCESS;
}

/* ---- Errors ---- */

CUresult
cuGetErrorString(CUresult res, const char **str)
{
    lt_erec(LT_I_cuGetErrorString);

    if (str == NULL) return CUDA_ERROR_INVALID_VALUE;

    switch (res) {
    case CUDA_SUCCESS:               *str = "no error"; break;
    case CUDA_ERROR_INVALID_VALUE:   *str = "invalid value"; break;
    case CUDA_ERROR_OUT_OF_MEMORY:   *str = "out of memory"; break;
    case CUDA_ERROR_NOT_INITIALIZED: *str = "not initialised"; break;
    case CUDA_ERROR_INVALID_IMAGE:   *str = "latimer refused the module"; break;
    case CUDA_ERROR_NOT_FOUND:       *str = "no such kernel"; break;
    case CUDA_ERROR_INVALID_CONTEXT: *str = "invalid context"; break;
    case CUDA_ERROR_INVALID_HANDLE:  *str = "invalid handle"; break;
    case CUDA_ERROR_NOT_READY:       *str = "not ready"; break;
    case CUDA_ERROR_NOT_SUPPORTED:   *str = "latimer has no entry point behind that name"; break;
    default:                         *str = "unknown error"; break;
    }
    return CUDA_SUCCESS;
}

/* ---- Handing out an entry point ---- */

static int upgr(const char *sym)
{
    char v2[64];
    size_t n;

    assert(sym != NULL);
    assert(sizeof v2 == 64u);

    n = strlen(sym);
    if (n == 0u || n + 4u > sizeof v2) return -1;
    memcpy(v2, sym, n);
    memcpy(v2 + n, "_v2", 4u);
    return lt_efnd(v2);
}

static CUresult procad(const char *sym, void **pfn, int *st)
{
    int id;

    assert(st != NULL);
    assert(pfn != NULL || sym == NULL);

    if (sym == NULL || pfn == NULL) return CUDA_ERROR_INVALID_VALUE;
    *pfn = NULL;
    *st  = CU_PROC_NOSYM;

    id = lt_efnd(sym);
    if (id < 0) { lt_eukn(sym); return CUDA_SUCCESS; }
    lt_eask((uint32_t)id);
    if (lt_esta((uint32_t)id) != LT_E_LIVE) {
        int up = upgr(sym);

        if (up < 0 || lt_esta((uint32_t)up) != LT_E_LIVE) {
            lt_erj0((uint32_t)id);
            return CUDA_SUCCESS;
        }
        lt_eask((uint32_t)up);
        id = up;
    }
    if (lt_eadr((uint32_t)id, pfn) != 0) return CUDA_SUCCESS;
    *st = CU_PROC_FOUND;
    return CUDA_SUCCESS;
}

CUresult
cuGetProcAddress(const char *sym, void **pfn, int ver, unsigned long long flags)
{
    int st = CU_PROC_NOSYM;

    lt_erec(LT_I_cuGetProcAddress);

    (void)ver; (void)flags;
    return procad(sym, pfn, &st);
}

CUresult
cuGetProcAddress_v2(const char *sym, void **pfn, int ver,
                    unsigned long long flags, int *st)
{
    int lo = CU_PROC_NOSYM;
    CUresult r;

    lt_erec(LT_I_cuGetProcAddress_v2);

    (void)ver; (void)flags;
    r = procad(sym, pfn, &lo);
    if (st != NULL) *st = lo;
    return r;
}

/* ---- Streams and events ---- */

static int isstr(void *s)
{
    assert(LT_MAX_DSTRM > 0u);
    assert(LT_MAX_DEVT > 0u);

    if (s == NULL) return 1;
    if ((uintptr_t)s == 1u || (uintptr_t)s == 2u) return 1;
    for (uint32_t i = 0; i < LT_MAX_DSTRM; i++)
        if (s == &strs[i]) return strs[i].used != 0u;
    return 0;
}

static lt_devt_t *asevt(void *e)
{
    assert(LT_MAX_DEVT > 0u);
    assert(LT_MAX_DSTRM > 0u);

    for (uint32_t i = 0; i < LT_MAX_DEVT; i++)
        if (e == &evts[i] && evts[i].used != 0u) return &evts[i];
    return NULL;
}

CUresult
cuStreamCreate(void **out, unsigned flags)
{
    lt_erec(LT_I_cuStreamCreate);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;

    for (uint32_t i = 0; i < LT_MAX_DSTRM; i++) {
        if (strs[i].used != 0u) continue;
        strs[i].used  = 1u;
        strs[i].flags = flags;
        strs[i].prio  = 0;
        *out = &strs[i];
        return CUDA_SUCCESS;
    }
    return CUDA_ERROR_OUT_OF_MEMORY;
}

CUresult
cuStreamCreateWithPriority(void **out, unsigned flags, int prio)
{
    CUresult r;

    lt_erec(LT_I_cuStreamCreateWithPriority);

    r = cuStreamCreate(out, flags);
    if (r == CUDA_SUCCESS) ((lt_dstr_t *)*out)->prio = prio;
    return r;
}

CUresult
cuStreamDestroy_v2(void *s)
{
    lt_erec(LT_I_cuStreamDestroy_v2);

    if (!ready)    return CUDA_ERROR_NOT_INITIALIZED;
    if (!isstr(s)) return CUDA_ERROR_INVALID_HANDLE;
    if (s != NULL) ((lt_dstr_t *)s)->used = 0u;
    return CUDA_SUCCESS;
}

CUresult
cuStreamSynchronize(void *s)
{
    lt_erec(LT_I_cuStreamSynchronize);

    if (!ready)    return CUDA_ERROR_NOT_INITIALIZED;
    if (!isstr(s)) return CUDA_ERROR_INVALID_HANDLE;
    prdrn();
    return CUDA_SUCCESS;
}

CUresult
cuStreamQuery(void *s)
{
    lt_erec(LT_I_cuStreamQuery);

    if (!ready)    return CUDA_ERROR_NOT_INITIALIZED;
    if (!isstr(s)) return CUDA_ERROR_INVALID_HANDLE;
    return CUDA_SUCCESS;
}

CUresult
cuStreamGetFlags(void *s, unsigned *out)
{
    lt_erec(LT_I_cuStreamGetFlags);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (!isstr(s))   return CUDA_ERROR_INVALID_HANDLE;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    *out = (s == NULL) ? 0u : ((const lt_dstr_t *)s)->flags;
    return CUDA_SUCCESS;
}

CUresult
cuStreamGetPriority(void *s, int *out)
{
    lt_erec(LT_I_cuStreamGetPriority);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (!isstr(s))   return CUDA_ERROR_INVALID_HANDLE;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    *out = (s == NULL) ? 0 : ((const lt_dstr_t *)s)->prio;
    return CUDA_SUCCESS;
}

CUresult
cuStreamGetCtx(void *s, void **out)
{
    lt_erec(LT_I_cuStreamGetCtx);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (!isstr(s))   return CUDA_ERROR_INVALID_HANDLE;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    *out = (void *)&ready;
    return CUDA_SUCCESS;
}

CUresult
cuEventCreate(void **out, unsigned flags)
{
    lt_erec(LT_I_cuEventCreate);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;

    for (uint32_t i = 0; i < LT_MAX_DEVT; i++) {
        if (evts[i].used != 0u) continue;
        evts[i].used  = 1u;
        evts[i].rec   = 0u;
        evts[i].flags = flags;
        evts[i].at    = 0;
        *out = &evts[i];
        return CUDA_SUCCESS;
    }
    return CUDA_ERROR_OUT_OF_MEMORY;
}

CUresult
cuEventRecord(void *e, void *s)
{
    lt_devt_t *v = asevt(e);

    lt_erec(LT_I_cuEventRecord);

    if (!ready)     return CUDA_ERROR_NOT_INITIALIZED;
    if (!isstr(s))  return CUDA_ERROR_INVALID_HANDLE;
    if (v == NULL)  return CUDA_ERROR_INVALID_HANDLE;
    v->at  = clock();
    v->rec = 1u;
    return CUDA_SUCCESS;
}

CUresult
cuEventRecordWithFlags(void *e, void *s, unsigned flags)
{
    lt_erec(LT_I_cuEventRecordWithFlags);

    (void)flags;
    return cuEventRecord(e, s);
}

CUresult
cuEventQuery(void *e)
{
    lt_devt_t *v = asevt(e);

    lt_erec(LT_I_cuEventQuery);

    if (!ready)    return CUDA_ERROR_NOT_INITIALIZED;
    if (v == NULL) return CUDA_ERROR_INVALID_HANDLE;
    return (v->rec != 0u) ? CUDA_SUCCESS : CUDA_ERROR_NOT_READY;
}

CUresult
cuEventSynchronize(void *e)
{
    lt_devt_t *v = asevt(e);

    lt_erec(LT_I_cuEventSynchronize);

    if (!ready)    return CUDA_ERROR_NOT_INITIALIZED;
    if (v == NULL) return CUDA_ERROR_INVALID_HANDLE;
    prdrn();
    return CUDA_SUCCESS;
}

CUresult
cuEventDestroy_v2(void *e)
{
    lt_devt_t *v = asevt(e);

    lt_erec(LT_I_cuEventDestroy_v2);

    if (!ready)    return CUDA_ERROR_NOT_INITIALIZED;
    if (v == NULL) return CUDA_ERROR_INVALID_HANDLE;
    v->used = 0u;
    return CUDA_SUCCESS;
}

CUresult
cuEventElapsedTime(float *ms, void *a, void *b)
{
    lt_devt_t *x = asevt(a), *y = asevt(b);

    lt_erec(LT_I_cuEventElapsedTime);

    if (!ready)                     return CUDA_ERROR_NOT_INITIALIZED;
    if (ms == NULL)                 return CUDA_ERROR_INVALID_VALUE;
    if (x == NULL || y == NULL)     return CUDA_ERROR_INVALID_HANDLE;
    if (x->rec == 0u || y->rec == 0u) return CUDA_ERROR_NOT_READY;
    *ms = (float)((double)(y->at - x->at) * 1000.0 / (double)CLOCKS_PER_SEC);
    return CUDA_SUCCESS;
}

/* ---- What the runtime asks before it will start ---- */

CUresult
cuDriverGetVersion(int *out)
{
    lt_erec(LT_I_cuDriverGetVersion);

    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    *out = LT_CU_VER;
    return CUDA_SUCCESS;
}

CUresult
cuDeviceGetCount(int *out)
{
    lt_erec(LT_I_cuDeviceGetCount);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    *out = 1;
    return CUDA_SUCCESS;
}

CUresult
cuDeviceTotalMem_v2(size_t *out, CUdevice dev)
{
    lt_erec(LT_I_cuDeviceTotalMem_v2);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (dev != 0)    return CUDA_ERROR_INVALID_VALUE;
    *out = lt_asize();
    return CUDA_SUCCESS;
}

CUresult
cuMemGetInfo_v2(size_t *freeb, size_t *total)
{
    uint64_t all, out;

    lt_erec(LT_I_cuMemGetInfo_v2);

    if (!ready)                        return CUDA_ERROR_NOT_INITIALIZED;
    if (freeb == NULL || total == NULL) return CUDA_ERROR_INVALID_VALUE;
    all    = lt_asize();
    out    = CARD ? bksum(0u) : (uint64_t)lt_aused() - bksum(1u);
    *total = (size_t)all;
    *freeb = (out < all) ? (size_t)(all - out) : 0u;
    return CUDA_SUCCESS;
}

CUresult
cuDeviceComputeCapability(int *maj, int *min, CUdevice dev)
{
    lt_erec(LT_I_cuDeviceComputeCapability);

    if (!ready)                    return CUDA_ERROR_NOT_INITIALIZED;
    if (maj == NULL || min == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (dev != 0)                  return CUDA_ERROR_INVALID_VALUE;
    *maj = (int)(LT_CU_SM / 10u);
    *min = (int)(LT_CU_SM % 10u);
    return CUDA_SUCCESS;
}

/* ---- Contexts ---- */

CUresult
cuCtxGetCurrent(void **out)
{
    lt_erec(LT_I_cuCtxGetCurrent);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    *out = (void *)&ready;
    return CUDA_SUCCESS;
}

CUresult
cuCtxSetCurrent(void *ctx)
{
    lt_erec(LT_I_cuCtxSetCurrent);

    (void)ctx;
    return ready ? CUDA_SUCCESS : CUDA_ERROR_NOT_INITIALIZED;
}

CUresult
cuCtxGetDevice(CUdevice *out)
{
    lt_erec(LT_I_cuCtxGetDevice);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    *out = 0;
    return CUDA_SUCCESS;
}

CUresult
cuCtxGetApiVersion(void *ctx, unsigned *out)
{
    lt_erec(LT_I_cuCtxGetApiVersion);

    (void)ctx;
    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    *out = (unsigned)LT_CU_VER;
    return CUDA_SUCCESS;
}

CUresult
cuCtxPushCurrent_v2(void *ctx)
{
    lt_erec(LT_I_cuCtxPushCurrent_v2);

    (void)ctx;
    return ready ? CUDA_SUCCESS : CUDA_ERROR_NOT_INITIALIZED;
}

CUresult
cuCtxPopCurrent_v2(void **out)
{
    lt_erec(LT_I_cuCtxPopCurrent_v2);

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    if (out != NULL) *out = (void *)&ready;
    return CUDA_SUCCESS;
}

CUresult
cuCtxGetStreamPriorityRange(int *lo, int *hi)
{
    lt_erec(LT_I_cuCtxGetStreamPriorityRange);

    if (!ready) return CUDA_ERROR_NOT_INITIALIZED;
    if (lo != NULL) *lo = 0;
    if (hi != NULL) *hi = 0;
    return CUDA_SUCCESS;
}

CUresult
cuDevicePrimaryCtxRetain(void **out, CUdevice dev)
{
    lt_erec(LT_I_cuDevicePrimaryCtxRetain);

    if (!ready)      return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL) return CUDA_ERROR_INVALID_VALUE;
    if (dev != 0)    return CUDA_ERROR_INVALID_VALUE;
    *out = (void *)&ready;
    return CUDA_SUCCESS;
}

CUresult
cuDevicePrimaryCtxRelease_v2(CUdevice dev)
{
    lt_erec(LT_I_cuDevicePrimaryCtxRelease_v2);

    if (!ready)   return CUDA_ERROR_NOT_INITIALIZED;
    if (dev != 0) return CUDA_ERROR_INVALID_VALUE;
    return CUDA_SUCCESS;
}

CUresult
cuDevicePrimaryCtxGetState(CUdevice dev, unsigned *flags, int *act)
{
    lt_erec(LT_I_cuDevicePrimaryCtxGetState);

    if (!ready)   return CUDA_ERROR_NOT_INITIALIZED;
    if (dev != 0) return CUDA_ERROR_INVALID_VALUE;
    if (flags != NULL) *flags = 0u;
    if (act != NULL)   *act = 1;
    return CUDA_SUCCESS;
}

CUresult
cuDevicePrimaryCtxSetFlags_v2(CUdevice dev, unsigned flags)
{
    lt_erec(LT_I_cuDevicePrimaryCtxSetFlags_v2);

    (void)flags;
    if (!ready)   return CUDA_ERROR_NOT_INITIALIZED;
    if (dev != 0) return CUDA_ERROR_INVALID_VALUE;
    return CUDA_SUCCESS;
}

/* ---- Copies and fills that name a stream ---- */

CUresult
cuMemcpyHtoDAsync_v2(CUdeviceptr dst, const void *src, size_t n, void *s)
{
    lt_erec(LT_I_cuMemcpyHtoDAsync_v2);

    if (!isstr(s)) return CUDA_ERROR_INVALID_HANDLE;
    return cuMemcpyHtoD_v2(dst, src, n);
}

CUresult
cuMemcpyDtoHAsync_v2(void *dst, CUdeviceptr src, size_t n, void *s)
{
    lt_erec(LT_I_cuMemcpyDtoHAsync_v2);

    if (!isstr(s)) return CUDA_ERROR_INVALID_HANDLE;
    return cuMemcpyDtoH_v2(dst, src, n);
}

CUresult
cuMemcpyDtoD_v2(CUdeviceptr dst, CUdeviceptr src, size_t n)
{
    lt_erec(LT_I_cuMemcpyDtoD_v2);

    if (!ready)                  return CUDA_ERROR_NOT_INITIALIZED;
    if (dst == 0u || src == 0u)  return CUDA_ERROR_INVALID_VALUE;
    memmove((void *)(uintptr_t)dst, (const void *)(uintptr_t)src, n);
    LT_OBS(LT_O_COPYIN, 0u, (uint64_t)dst, (uint64_t)n);
    return CUDA_SUCCESS;
}

CUresult
cuMemcpyDtoDAsync_v2(CUdeviceptr dst, CUdeviceptr src, size_t n, void *s)
{
    lt_erec(LT_I_cuMemcpyDtoDAsync_v2);

    if (!isstr(s)) return CUDA_ERROR_INVALID_HANDLE;
    return cuMemcpyDtoD_v2(dst, src, n);
}

CUresult
cuMemcpy(CUdeviceptr dst, CUdeviceptr src, size_t n)
{
    lt_erec(LT_I_cuMemcpy);

    return cuMemcpyDtoD_v2(dst, src, n);
}

CUresult
cuMemcpyAsync(CUdeviceptr dst, CUdeviceptr src, size_t n, void *s)
{
    lt_erec(LT_I_cuMemcpyAsync);

    if (!isstr(s)) return CUDA_ERROR_INVALID_HANDLE;
    return cuMemcpyDtoD_v2(dst, src, n);
}

static CUresult fill(CUdeviceptr d, const void *pat, uint32_t w, size_t n)
{
    unsigned char *p = (unsigned char *)(uintptr_t)d;

    assert(w == 1u || w == 2u || w == 4u);
    assert(pat != NULL);

    if (!ready)  return CUDA_ERROR_NOT_INITIALIZED;
    if (d == 0u) return CUDA_ERROR_INVALID_VALUE;
    for (size_t i = 0; i < n; i++) memcpy(p + i * w, pat, w);
    LT_OBS(LT_O_COPYIN, 0u, (uint64_t)d, (uint64_t)(n * w));
    return CUDA_SUCCESS;
}

CUresult
cuMemsetD8_v2(CUdeviceptr d, unsigned char v, size_t n)
{
    lt_erec(LT_I_cuMemsetD8_v2);

    return fill(d, &v, 1u, n);
}

CUresult
cuMemsetD16_v2(CUdeviceptr d, unsigned short v, size_t n)
{
    lt_erec(LT_I_cuMemsetD16_v2);

    return fill(d, &v, 2u, n);
}

CUresult
cuMemsetD32_v2(CUdeviceptr d, unsigned v, size_t n)
{
    lt_erec(LT_I_cuMemsetD32_v2);

    return fill(d, &v, 4u, n);
}

CUresult
cuMemsetD8Async(CUdeviceptr d, unsigned char v, size_t n, void *s)
{
    lt_erec(LT_I_cuMemsetD8Async);

    if (!isstr(s)) return CUDA_ERROR_INVALID_HANDLE;
    return fill(d, &v, 1u, n);
}

CUresult
cuMemsetD16Async(CUdeviceptr d, unsigned short v, size_t n, void *s)
{
    lt_erec(LT_I_cuMemsetD16Async);

    if (!isstr(s)) return CUDA_ERROR_INVALID_HANDLE;
    return fill(d, &v, 2u, n);
}

CUresult
cuMemsetD32Async(CUdeviceptr d, unsigned v, size_t n, void *s)
{
    lt_erec(LT_I_cuMemsetD32Async);

    if (!isstr(s)) return CUDA_ERROR_INVALID_HANDLE;
    return fill(d, &v, 4u, n);
}

/* ---- Naming an error ---- */

CUresult
cuGetErrorName(CUresult res, const char **str)
{
    lt_erec(LT_I_cuGetErrorName);

    if (str == NULL) return CUDA_ERROR_INVALID_VALUE;

    switch (res) {
    case CUDA_SUCCESS:               *str = "CUDA_SUCCESS"; break;
    case CUDA_ERROR_INVALID_VALUE:   *str = "CUDA_ERROR_INVALID_VALUE"; break;
    case CUDA_ERROR_OUT_OF_MEMORY:   *str = "CUDA_ERROR_OUT_OF_MEMORY"; break;
    case CUDA_ERROR_NOT_INITIALIZED: *str = "CUDA_ERROR_NOT_INITIALIZED"; break;
    case CUDA_ERROR_INVALID_IMAGE:   *str = "CUDA_ERROR_INVALID_IMAGE"; break;
    case CUDA_ERROR_INVALID_CONTEXT: *str = "CUDA_ERROR_INVALID_CONTEXT"; break;
    case CUDA_ERROR_INVALID_HANDLE:  *str = "CUDA_ERROR_INVALID_HANDLE"; break;
    case CUDA_ERROR_NOT_FOUND:       *str = "CUDA_ERROR_NOT_FOUND"; break;
    case CUDA_ERROR_NOT_READY:       *str = "CUDA_ERROR_NOT_READY"; break;
    case CUDA_ERROR_NOT_SUPPORTED:   *str = "CUDA_ERROR_NOT_SUPPORTED"; break;
    default:                         *str = "CUDA_ERROR_UNKNOWN"; break;
    }
    return CUDA_SUCCESS;
}

CUresult
cuFuncGetAttribute(int *out, int attr, void *fn)
{
    const lt_dkrn_t *k = (const lt_dkrn_t *)fn;

    lt_erec(LT_I_cuFuncGetAttribute);

    if (!ready)                     return CUDA_ERROR_NOT_INITIALIZED;
    if (out == NULL || k == NULL)   return CUDA_ERROR_INVALID_VALUE;
    if (k->used == 0u)              return CUDA_ERROR_INVALID_HANDLE;

    if (attr < 0 || attr >= LT_FA_N) return lt_erej(LT_I_cuFuncGetAttribute);
    if (((k->fhv >> attr) & 1u) == 0u) {
        lt_wput(LT_W_NOKDESC, LT_EHOLE, "attr", 0u, (uint32_t)attr, k->fn);
        return lt_erej(LT_I_cuFuncGetAttribute);
    }
    *out = k->fat[attr];
    return CUDA_SUCCESS;
}

CUresult
cuFuncSetAttribute(void *fn, int attr, int val)
{
    lt_dkrn_t *k = (lt_dkrn_t *)fn;
    int        top;

    lt_erec(LT_I_cuFuncSetAttribute);

    if (!ready)        return CUDA_ERROR_NOT_INITIALIZED;
    if (k == NULL)     return CUDA_ERROR_INVALID_VALUE;
    if (k->used == 0u) return CUDA_ERROR_INVALID_HANDLE;

    /* per probe obj/crt/func.jrnl */
    if (attr >= 11 && attr <= 15) return lt_erej(LT_I_cuFuncSetAttribute);
    if (attr != FA_DYN && attr != FA_CARV) return CUDA_ERROR_INVALID_VALUE;
    if (((k->fhv >> FA_SMEM) & 1u) == 0u)
        return lt_erej(LT_I_cuFuncSetAttribute);
    top = (attr == FA_CARV) ? 100 : LT_CU_SHOPT - k->fat[FA_SMEM];
    if (val < ((attr == FA_CARV) ? -1 : 0) || val > top)
        return CUDA_ERROR_INVALID_VALUE;
    k->fat[attr] = val;
    return CUDA_SUCCESS;
}
