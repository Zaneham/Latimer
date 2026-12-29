/*
 * lt_crt.c — the CUDA runtime entry points.
 *
 * Everything here is the driver API underneath. The runtime's own idea is
 * registration: a host program's stub address stands for a kernel, and the
 * fatbin it was compiled beside says which module that kernel is in.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_crt.h"
#include "lt_dev.h"
#include "lt_ent.h"
#include "lt_fat.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Ceilings ---- */

#define C_MAXROW  (1u << 20)

/* ---- State ---- */

typedef struct {
    const void *img;
    void       *mod;
    uint8_t     used;
    uint8_t     failed;
} crt_fat_t;

typedef struct {
    const void *stub;
    void       *fn;
    uint32_t    fat;
    uint8_t     used;
    char        name[LT_MAX_CNAME];
} crt_fn_t;

typedef struct {
    const void *host;
    uint32_t    fat;
    uint32_t    size;
    uint8_t     used;
    char        name[LT_MAX_CNAME];
} crt_var_t;

typedef struct {
    dim3   g;
    dim3   b;
    size_t sh;
    void  *st;
} crt_cfg_t;

static crt_fat_t FATS[LT_MAX_CFAT];
static crt_fn_t  FNS[LT_MAX_CFN];
static crt_var_t VARS[LT_MAX_CVAR];
static crt_cfg_t CFG[LT_MAX_CCFG];
static uint32_t  NCFG;
static int       LASTE;
static int       CURDEV;
static uint8_t   STARTED;

/* ---- Errors ---- */

typedef struct { int code; const char *name; const char *text; } crt_e_t;

/* per probe obj/crt/err.jrnl */
static const crt_e_t ERRS[] = {
    { 0,   "cudaSuccess",                    "no error" },
    { 1,   "cudaErrorInvalidValue",          "invalid argument" },
    { 2,   "cudaErrorMemoryAllocation",      "out of memory" },
    { 3,   "cudaErrorInitializationError",   "initialization error" },
    { 9,   "cudaErrorInvalidConfiguration",  "invalid configuration argument" },
    { 13,  "cudaErrorInvalidSymbol",         "invalid device symbol" },
    { 98,  "cudaErrorInvalidDeviceFunction", "invalid device function" },
    { 100, "cudaErrorNoDevice",              "no CUDA-capable device is detected" },
    { 101, "cudaErrorInvalidDevice",         "invalid device ordinal" },
    { 209, "cudaErrorNoKernelImageForDevice",
           "no kernel image is available for execution on the device" },
    { 218, "cudaErrorInvalidPtx",            "a PTX JIT compilation failed" },
    { 400, "cudaErrorInvalidResourceHandle", "invalid resource handle" },
    { 600, "cudaErrorNotReady",              "device not ready" },
    { 700, "cudaErrorIllegalAddress",
           "an illegal memory access was encountered" },
    { 719, "cudaErrorLaunchFailure",         "unspecified launch failure" },
    { 801, "cudaErrorNotSupported",          "operation not supported" },
    { 999, "cudaErrorUnknown",               "unknown error" }
};

#define ERRS_N ((uint32_t)(sizeof ERRS / sizeof ERRS[0]))

static int keep(int e)
{
    assert(ERRS_N > 0u);
    assert(ERRS[0].code == cudaSuccess);

    if (e != cudaSuccess) LASTE = e;
    return e;
}

static int cerr(CUresult r)
{
    assert(ERRS_N > 0u);
    assert(CUDA_SUCCESS == 0);

    switch (r) {
    case CUDA_SUCCESS:                 return keep(cudaSuccess);
    case CUDA_ERROR_INVALID_VALUE:     return keep(cudaErrorInvalidValue);
    case CUDA_ERROR_OUT_OF_MEMORY:     return keep(cudaErrorMemoryAllocation);
    case CUDA_ERROR_NOT_INITIALIZED:   return keep(cudaErrorInitializationError);
    case CUDA_ERROR_INVALID_IMAGE:     return keep(cudaErrorInvalidPtx);
    case CUDA_ERROR_INVALID_CONTEXT:   return keep(cudaErrorInitializationError);
    case CUDA_ERROR_INVALID_HANDLE:    return keep(cudaErrorInvalidResourceHandle);
    case CUDA_ERROR_NOT_FOUND:         return keep(cudaErrorInvalidDeviceFunction);
    case CUDA_ERROR_NOT_READY:         return keep(cudaErrorNotReady);
    case CUDA_ERROR_NOT_SUPPORTED:     return keep(cudaErrorNotSupported);
    default:                           break;
    }
    return keep(cudaErrorUnknown);
}

const char *
cudaGetErrorString(cudaError_t e)
{
    lt_erec(LT_I_cudaGetErrorString);

    assert(ERRS_N > 0u);
    assert(ERRS[0].text != NULL);

    for (uint32_t i = 0; i < ERRS_N; i++)
        if (ERRS[i].code == e) return ERRS[i].text;
    return "unrecognized error code";
}

cudaError_t
cudaGetLastError(void)
{
    int e = LASTE;

    lt_erec(LT_I_cudaGetLastError);

    assert(ERRS_N > 0u);
    assert(LT_MAX_CFN > 0u);

    LASTE = cudaSuccess;
    return e;
}

cudaError_t
cudaPeekAtLastError(void)
{
    lt_erec(LT_I_cudaPeekAtLastError);

    assert(ERRS_N > 0u);
    assert(LT_MAX_CFN > 0u);

    return LASTE;
}

/* ---- Coming up ---- */

static int start(void)
{
    assert(LT_MAX_CFAT > 0u);
    assert(LT_MAX_CFN > 0u);

    if (STARTED != 0u) return cudaSuccess;
    if (cuInit(0u) != CUDA_SUCCESS) return keep(cudaErrorInitializationError);
    STARTED = 1u;
    return cudaSuccess;
}

/* ---- The registration table ---- */

static crt_fat_t *fatof(void **h)
{
    assert(LT_MAX_CFAT > 0u);
    assert(sizeof FATS > 0u);

    for (uint32_t i = 0; i < LT_MAX_CFAT; i++)
        if ((void *)&FATS[i] == (void *)h && FATS[i].used != 0u)
            return &FATS[i];
    return NULL;
}

static uint32_t fatix(const crt_fat_t *f)
{
    assert(f != NULL);
    assert(LT_MAX_CFAT > 0u);

    return (uint32_t)(f - &FATS[0]);
}

void **
__cudaRegisterFatBinary(void *wrap)
{
    const lt_fwrap_t *w = (const lt_fwrap_t *)wrap;
    uint32_t          n = 0u;

    lt_erec(LT_I___cudaRegisterFatBinary);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof *w >= 2u * sizeof(void *));

    if (w == NULL || w->data == NULL) return NULL;
    if (w->magic != LT_FW_MAGIC) {
        (void)LT_W0(LT_W_FNOMAG, LT_EBAD);
        return NULL;
    }
    if (lt_fnum(w->data, &n) != LT_OK || n == 0u) return NULL;

    for (uint32_t i = 0; i < LT_MAX_CFAT; i++) {
        if (FATS[i].used != 0u) continue;
        FATS[i].img    = w->data;
        FATS[i].mod    = NULL;
        FATS[i].failed = 0u;
        FATS[i].used   = 1u;
        return (void **)&FATS[i];
    }
    (void)LT_W0(LT_W_CFULL, LT_EHOLE);
    return NULL;
}

void
__cudaRegisterFatBinaryEnd(void **h)
{
    lt_erec(LT_I___cudaRegisterFatBinaryEnd);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof FATS > 0u);

    (void)fatof(h);
}

void
__cudaUnregisterFatBinary(void **h)
{
    crt_fat_t *f = fatof(h);

    lt_erec(LT_I___cudaUnregisterFatBinary);

    assert(LT_MAX_CFN > 0u);
    assert(LT_MAX_CVAR > 0u);

    if (f == NULL) return;
    for (uint32_t i = 0; i < LT_MAX_CFN; i++)
        if (FNS[i].used != 0u && FNS[i].fat == fatix(f)) FNS[i].used = 0u;
    for (uint32_t i = 0; i < LT_MAX_CVAR; i++)
        if (VARS[i].used != 0u && VARS[i].fat == fatix(f)) VARS[i].used = 0u;
    if (f->mod != NULL) (void)cuModuleUnload(f->mod);
    f->mod  = NULL;
    f->used = 0u;
}

static void copyn(char *dst, const char *src)
{
    size_t n;

    assert(dst != NULL);
    assert(LT_MAX_CNAME > 1u);

    if (src == NULL) { dst[0] = '\0'; return; }
    n = strlen(src);
    if (n > LT_MAX_CNAME - 1u) n = LT_MAX_CNAME - 1u;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void
__cudaRegisterFunction(void **h, const char *stub, char *dfn,
                       const char *name, int lim, void *tid, void *bid,
                       void *bdim, void *gdim, int *wsz)
{
    crt_fat_t *f = fatof(h);

    lt_erec(LT_I___cudaRegisterFunction);

    assert(LT_MAX_CFN > 0u);
    assert(sizeof FNS > 0u);

    (void)dfn; (void)lim; (void)tid; (void)bid;
    (void)bdim; (void)gdim; (void)wsz;
    if (f == NULL || stub == NULL || name == NULL) return;

    for (uint32_t i = 0; i < LT_MAX_CFN; i++) {
        if (FNS[i].used != 0u) continue;
        FNS[i].stub = stub;
        FNS[i].fn   = NULL;
        FNS[i].fat  = fatix(f);
        copyn(FNS[i].name, name);
        FNS[i].used = 1u;
        return;
    }
    (void)LT_W1(LT_W_CFULL, LT_EHOLE, name);
}

void
__cudaRegisterVar(void **h, char *host, char *dev, const char *name,
                  int ext, size_t size, int cons, int global)
{
    crt_fat_t *f = fatof(h);

    lt_erec(LT_I___cudaRegisterVar);

    assert(LT_MAX_CVAR > 0u);
    assert(sizeof VARS > 0u);

    (void)dev; (void)ext; (void)cons; (void)global;
    if (f == NULL || host == NULL || name == NULL) return;

    for (uint32_t i = 0; i < LT_MAX_CVAR; i++) {
        if (VARS[i].used != 0u) continue;
        VARS[i].host = host;
        VARS[i].fat  = fatix(f);
        VARS[i].size = (size > UINT32_MAX) ? UINT32_MAX : (uint32_t)size;
        copyn(VARS[i].name, name);
        VARS[i].used = 1u;
        return;
    }
    (void)LT_W1(LT_W_CFULL, LT_EHOLE, name);
}

/* ---- The call configuration a <<< >>> pushes ---- */

unsigned
__cudaPushCallConfiguration(dim3 g, dim3 b, size_t sh, void *stream)
{
    lt_erec(LT_I___cudaPushCallConfiguration);

    assert(LT_MAX_CCFG > 0u);
    assert(NCFG <= LT_MAX_CCFG);

    if (NCFG >= LT_MAX_CCFG) return 1u;
    CFG[NCFG].g  = g;
    CFG[NCFG].b  = b;
    CFG[NCFG].sh = sh;
    CFG[NCFG].st = stream;
    NCFG++;
    return 0u;
}

cudaError_t
__cudaPopCallConfiguration(dim3 *g, dim3 *b, size_t *sh, void *stream)
{
    void **st = (void **)stream;

    lt_erec(LT_I___cudaPopCallConfiguration);

    assert(LT_MAX_CCFG > 0u);
    assert(NCFG <= LT_MAX_CCFG);

    if (NCFG == 0u) {
        (void)LT_W0(LT_W_CNOCFG, LT_EHOLE);
        return keep(cudaErrorInvalidConfiguration);
    }
    NCFG--;
    if (g != NULL)  *g  = CFG[NCFG].g;
    if (b != NULL)  *b  = CFG[NCFG].b;
    if (sh != NULL) *sh = CFG[NCFG].sh;
    if (st != NULL) *st = CFG[NCFG].st;
    return cudaSuccess;
}

/* ---- From a host stub to a translated kernel ---- */

static crt_fn_t *fnof(const void *stub)
{
    assert(LT_MAX_CFN > 0u);
    assert(sizeof FNS > 0u);

    for (uint32_t i = 0; i < LT_MAX_CFN; i++)
        if (FNS[i].used != 0u && FNS[i].stub == stub) return &FNS[i];
    return NULL;
}

static CUresult load(crt_fat_t *f)
{
    CUresult r;

    assert(f != NULL);
    assert(f->used != 0u);

    if (f->mod != NULL)    return CUDA_SUCCESS;
    if (f->failed != 0u)   return CUDA_ERROR_INVALID_IMAGE;
    r = lt_dmfat(&f->mod, f->img);
    if (r != CUDA_SUCCESS) { f->mod = NULL; f->failed = 1u; }
    return r;
}

static CUresult bind(crt_fn_t *k)
{
    crt_fat_t *f;
    CUresult   r;

    assert(k != NULL);
    assert(k->fat < LT_MAX_CFAT);

    if (k->fn != NULL) return CUDA_SUCCESS;
    if (k->fat >= LT_MAX_CFAT) return CUDA_ERROR_INVALID_HANDLE;
    f = &FATS[k->fat];
    if (f->used == 0u) return CUDA_ERROR_INVALID_HANDLE;
    r = load(f);
    if (r != CUDA_SUCCESS) return r;
    return cuModuleGetFunction(&k->fn, f->mod, k->name);
}

cudaError_t
cudaLaunchKernel(const void *fn, dim3 g, dim3 b, void **args, size_t sh,
                 cudaStream_t s)
{
    crt_fn_t *k;
    CUresult  r;

    lt_erec(LT_I_cudaLaunchKernel);

    assert(LT_MAX_CFN > 0u);
    assert(sizeof FNS > 0u);

    if (start() != cudaSuccess) return LASTE;
    k = fnof(fn);
    if (k == NULL) {
        (void)LT_W0(LT_W_CNOSTUB, LT_EHOLE);
        return keep(cudaErrorInvalidDeviceFunction);
    }
    r = bind(k);
    if (r != CUDA_SUCCESS) return cerr(r);
    if (sh > UINT32_MAX) return keep(cudaErrorInvalidValue);
    return cerr(cuLaunchKernel(k->fn, g.x, g.y, g.z, b.x, b.y, b.z,
                               (unsigned)sh, s, args, NULL));
}

/* ---- Occupancy ---- */

cudaError_t
cudaOccupancyMaxActiveBlocksPerMultiprocessorWithFlags(int *out,
                                                       const void *fn,
                                                       int bsz, size_t sh,
                                                       unsigned flags)
{
    int cap = 0;

    lt_erec(LT_I_cudaOccupancyMaxActiveBlocksPerMultiprocessorWithFlags);

    assert(LT_MAX_CFN > 0u);
    assert(sizeof FNS > 0u);

    (void)sh; (void)flags;
    if (start() != cudaSuccess) return LASTE;
    if (out == NULL || bsz <= 0)      return keep(cudaErrorInvalidValue);
    if (fnof(fn) == NULL) {
        (void)LT_W0(LT_W_CNOSTUB, LT_EHOLE);
        return keep(cudaErrorInvalidDeviceFunction);
    }
    if (cuDeviceGetAttribute(&cap, 1, 0) != CUDA_SUCCESS)
        return keep(cudaErrorInvalidDevice);
    *out = (bsz > cap) ? 0 : 1;
    return cudaSuccess;
}

/* ---- What a function says about itself ---- */

/* per probe obj/crt/func.jrnl */
static const uint8_t FAOFF[LT_FA_N] = { 24u, 0u, 8u, 16u, 28u, 32u, 36u, 40u,
                                        44u, 48u };

cudaError_t
cudaFuncGetAttributes(void *attr, const void *fn)
{
    uint8_t   w[LT_FA_SIZE];
    crt_fn_t *k;
    CUresult  r;

    lt_erec(LT_I_cudaFuncGetAttributes);

    assert(sizeof w == LT_FA_SIZE);
    assert(FAOFF[LT_FA_N - 1u] + 4u <= LT_FA_SIZE);

    if (start() != cudaSuccess) return LASTE;
    if (attr == NULL) return keep(cudaErrorInvalidValue);
    k = fnof(fn);
    if (k == NULL) {
        (void)LT_W0(LT_W_CNOSTUB, LT_EHOLE);
        return keep(cudaErrorInvalidDeviceFunction);
    }
    r = bind(k);
    if (r != CUDA_SUCCESS) return cerr(r);

    memset(w, 0, sizeof w);
    for (int a = 0; a < LT_FA_N; a++) {
        int v = 0;

        r = cuFuncGetAttribute(&v, a, k->fn);
        if (r != CUDA_SUCCESS) return cerr(r);
        memcpy(w + FAOFF[a], &v, sizeof v);
    }
    memcpy(attr, w, sizeof w);
    return cudaSuccess;
}

cudaError_t
cudaFuncSetAttribute(const void *fn, int attr, int val)
{
    crt_fn_t *k;
    CUresult  r;

    lt_erec(LT_I_cudaFuncSetAttribute);

    assert(LT_MAX_CFN > 0u);
    assert(sizeof FNS > 0u);

    if (start() != cudaSuccess) return LASTE;
    k = fnof(fn);
    if (k == NULL) {
        (void)LT_W0(LT_W_CNOSTUB, LT_EHOLE);
        return keep(cudaErrorInvalidDeviceFunction);
    }
    r = bind(k);
    if (r != CUDA_SUCCESS) return cerr(r);
    return cerr(cuFuncSetAttribute(k->fn, attr, val));
}

/* ---- Memory ---- */

cudaError_t
cudaMalloc(void **out, size_t n)
{
    CUdeviceptr p = 0u;
    CUresult    r;

    lt_erec(LT_I_cudaMalloc);

    assert(sizeof p == sizeof(uint64_t));
    assert(LT_MAX_CFAT > 0u);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    r = cuMemAlloc_v2(&p, n);
    if (r != CUDA_SUCCESS) return cerr(r);
    *out = (void *)(uintptr_t)p;
    return cudaSuccess;
}

cudaError_t
cudaFree(void *p)
{
    lt_erec(LT_I_cudaFree);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(CUdeviceptr) == 8u);

    if (start() != cudaSuccess) return LASTE;
    if (p == NULL) return cudaSuccess;
    return cerr(cuMemFree_v2((CUdeviceptr)(uintptr_t)p));
}

cudaError_t
cudaMallocHost(void **out, size_t n)
{
    lt_erec(LT_I_cudaMallocHost);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    return cerr(cuMemHostAlloc(out, n, 0u));
}

cudaError_t
cudaHostAlloc(void **out, size_t n, unsigned flags)
{
    lt_erec(LT_I_cudaHostAlloc);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    return cerr(cuMemHostAlloc(out, n, flags));
}

cudaError_t
cudaFreeHost(void *p)
{
    lt_erec(LT_I_cudaFreeHost);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    return cerr(cuMemFreeHost(p));
}

cudaError_t
cudaMallocManaged(void **out, size_t n, unsigned flags)
{
    lt_erec(LT_I_cudaMallocManaged);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    (void)flags;
    return cudaMalloc(out, n);
}

cudaError_t
cudaHostRegister(void *p, size_t n, unsigned flags)
{
    lt_erec(LT_I_cudaHostRegister);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    (void)flags;
    if (start() != cudaSuccess) return LASTE;
    if (p == NULL || n == 0u) return keep(cudaErrorInvalidValue);
    return cudaSuccess;
}

cudaError_t
cudaHostUnregister(void *p)
{
    lt_erec(LT_I_cudaHostUnregister);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (p == NULL) return keep(cudaErrorInvalidValue);
    return cudaSuccess;
}

cudaError_t
cudaHostGetDevicePointer(void **out, void *p, unsigned flags)
{
    CUdeviceptr d = 0u;
    CUresult    r;

    lt_erec(LT_I_cudaHostGetDevicePointer);

    assert(sizeof d == 8u);
    assert(LT_MAX_CFAT > 0u);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    r = cuMemHostGetDevicePointer_v2(&d, p, flags);
    if (r != CUDA_SUCCESS) return cerr(r);
    *out = (void *)(uintptr_t)d;
    return cudaSuccess;
}

cudaError_t
cudaMemGetInfo(size_t *freeb, size_t *total)
{
    lt_erec(LT_I_cudaMemGetInfo);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(size_t) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    return cerr(cuMemGetInfo_v2(freeb, total));
}

/* ---- Transfer ---- */

static CUresult copy1(void *dst, const void *src, size_t n, int kind,
                      void *s)
{
    CUdeviceptr d = (CUdeviceptr)(uintptr_t)dst;
    CUdeviceptr t = (CUdeviceptr)(uintptr_t)src;

    assert(sizeof d == 8u);
    assert(kind >= cudaMemcpyHostToHost);

    switch (kind) {
    case cudaMemcpyHostToDevice:   return cuMemcpyHtoDAsync_v2(d, src, n, s);
    case cudaMemcpyDeviceToHost:   return cuMemcpyDtoHAsync_v2(dst, t, n, s);
    case cudaMemcpyHostToHost:
    case cudaMemcpyDeviceToDevice:
    case cudaMemcpyDefault:        return cuMemcpyAsync(d, t, n, s);
    default:                       break;
    }
    return CUDA_ERROR_INVALID_VALUE;
}

cudaError_t
cudaMemcpy(void *dst, const void *src, size_t n, int kind)
{
    lt_erec(LT_I_cudaMemcpy);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(size_t) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (n == 0u) return cudaSuccess;
    if (dst == NULL || src == NULL) return keep(cudaErrorInvalidValue);
    return cerr(copy1(dst, src, n, kind, NULL));
}

cudaError_t
cudaMemcpyAsync(void *dst, const void *src, size_t n, int kind,
                cudaStream_t s)
{
    lt_erec(LT_I_cudaMemcpyAsync);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(size_t) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (n == 0u) return cudaSuccess;
    if (dst == NULL || src == NULL) return keep(cudaErrorInvalidValue);
    return cerr(copy1(dst, src, n, kind, s));
}

cudaError_t
cudaMemcpy2DAsync(void *dst, size_t dp, const void *src, size_t sp,
                  size_t w, size_t h, int kind, cudaStream_t s)
{
    uint8_t       *d = (uint8_t *)dst;
    const uint8_t *t = (const uint8_t *)src;

    lt_erec(LT_I_cudaMemcpy2DAsync);

    assert(LT_MAX_CFAT > 0u);
    assert(C_MAXROW > 0u);

    if (start() != cudaSuccess) return LASTE;
    if (w == 0u || h == 0u) return cudaSuccess;
    if (dst == NULL || src == NULL) return keep(cudaErrorInvalidValue);
    if (w > dp || w > sp)   return keep(cudaErrorInvalidValue);
    if (h > C_MAXROW)       return keep(cudaErrorInvalidValue);

    for (size_t i = 0; i < h && i < C_MAXROW; i++) {
        CUresult r = copy1(d + i * dp, t + i * sp, w, kind, s);

        if (r != CUDA_SUCCESS) return cerr(r);
    }
    return cudaSuccess;
}

cudaError_t
cudaMemcpyPeerAsync(void *dst, int dd, const void *src, int sd, size_t n,
                    cudaStream_t s)
{
    lt_erec(LT_I_cudaMemcpyPeerAsync);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(size_t) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (dd != 0 || sd != 0) return keep(cudaErrorInvalidDevice);
    if (n == 0u) return cudaSuccess;
    if (dst == NULL || src == NULL) return keep(cudaErrorInvalidValue);
    return cerr(copy1(dst, src, n, cudaMemcpyDeviceToDevice, s));
}

cudaError_t
cudaMemset(void *p, int v, size_t n)
{
    lt_erec(LT_I_cudaMemset);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(CUdeviceptr) == 8u);

    if (start() != cudaSuccess) return LASTE;
    if (n == 0u)   return cudaSuccess;
    if (p == NULL) return keep(cudaErrorInvalidValue);
    return cerr(cuMemsetD8_v2((CUdeviceptr)(uintptr_t)p,
                              (unsigned char)v, n));
}

cudaError_t
cudaMemsetAsync(void *p, int v, size_t n, cudaStream_t s)
{
    lt_erec(LT_I_cudaMemsetAsync);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(CUdeviceptr) == 8u);

    if (start() != cudaSuccess) return LASTE;
    if (n == 0u)   return cudaSuccess;
    if (p == NULL) return keep(cudaErrorInvalidValue);
    return cerr(cuMemsetD8Async((CUdeviceptr)(uintptr_t)p,
                                (unsigned char)v, n, s));
}

/* ---- Streams ---- */

cudaError_t
cudaStreamCreateWithFlags(cudaStream_t *out, unsigned flags)
{
    lt_erec(LT_I_cudaStreamCreateWithFlags);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    return cerr(cuStreamCreate(out, flags));
}

cudaError_t
cudaStreamDestroy(cudaStream_t s)
{
    lt_erec(LT_I_cudaStreamDestroy);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    return cerr(cuStreamDestroy_v2(s));
}

cudaError_t
cudaStreamSynchronize(cudaStream_t s)
{
    lt_erec(LT_I_cudaStreamSynchronize);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    return cerr(cuStreamSynchronize(s));
}

cudaError_t
cudaStreamWaitEvent(cudaStream_t s, cudaEvent_t e, unsigned flags)
{
    CUresult r;

    lt_erec(LT_I_cudaStreamWaitEvent);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    (void)flags;
    if (start() != cudaSuccess) return LASTE;
    r = cuStreamQuery(s);
    if (r != CUDA_SUCCESS) return cerr(r);
    return cerr(cuEventQuery(e));
}

cudaError_t
cudaStreamIsCapturing(cudaStream_t s, int *out)
{
    CUresult r;

    lt_erec(LT_I_cudaStreamIsCapturing);

    assert(LT_MAX_CFAT > 0u);
    assert(cudaStreamCaptureStatusNone == 0);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    r = cuStreamQuery(s);
    if (r != CUDA_SUCCESS) return cerr(r);
    *out = cudaStreamCaptureStatusNone;
    return cudaSuccess;
}

/* ---- Events ---- */

cudaError_t
cudaEventCreateWithFlags(cudaEvent_t *out, unsigned flags)
{
    lt_erec(LT_I_cudaEventCreateWithFlags);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    return cerr(cuEventCreate(out, flags));
}

cudaError_t
cudaEventDestroy(cudaEvent_t e)
{
    lt_erec(LT_I_cudaEventDestroy);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    return cerr(cuEventDestroy_v2(e));
}

cudaError_t
cudaEventRecord(cudaEvent_t e, cudaStream_t s)
{
    lt_erec(LT_I_cudaEventRecord);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    return cerr(cuEventRecord(e, s));
}

cudaError_t
cudaEventSynchronize(cudaEvent_t e)
{
    lt_erec(LT_I_cudaEventSynchronize);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    return cerr(cuEventSynchronize(e));
}

/* ---- Device ---- */

cudaError_t
cudaGetDevice(int *out)
{
    lt_erec(LT_I_cudaGetDevice);

    assert(LT_MAX_CFAT > 0u);
    assert(CURDEV == 0);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    *out = CURDEV;
    return cudaSuccess;
}

cudaError_t
cudaSetDevice(int dev)
{
    lt_erec(LT_I_cudaSetDevice);

    assert(LT_MAX_CFAT > 0u);
    assert(CURDEV == 0);

    if (start() != cudaSuccess) return LASTE;
    if (dev != 0) return keep(cudaErrorInvalidDevice);
    CURDEV = dev;
    return cudaSuccess;
}

cudaError_t
cudaGetDeviceCount(int *out)
{
    lt_erec(LT_I_cudaGetDeviceCount);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(int) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    return cerr(cuDeviceGetCount(out));
}

cudaError_t
cudaDeviceGetAttribute(int *out, int attr, int dev)
{
    lt_erec(LT_I_cudaDeviceGetAttribute);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(int) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    if (dev != 0)    return keep(cudaErrorInvalidDevice);
    return cerr(cuDeviceGetAttribute(out, attr, dev)); /* per probe obj/crt/prop.jrnl */
}

static void pu32(uint8_t *p, uint32_t off, int v)
{
    assert(p != NULL);
    assert(off + 4u <= LT_CP_SIZE);

    memcpy(p + off, &v, sizeof v);
}

static void pu64(uint8_t *p, uint32_t off, uint64_t v)
{
    assert(p != NULL);
    assert(off + 8u <= LT_CP_SIZE);

    memcpy(p + off, &v, sizeof v);
}

static void pdims(uint8_t *p)
{
    int v = 0;

    assert(p != NULL);
    assert(LT_CP_GDIM > LT_CP_BDIM);

    for (uint32_t i = 0; i < 3u; i++) {
        (void)cuDeviceGetAttribute(&v, (int)(2u + i), 0);
        pu32(p, LT_CP_BDIM + 4u * i, v);
        (void)cuDeviceGetAttribute(&v, (int)(5u + i), 0);
        pu32(p, LT_CP_GDIM + 4u * i, v);
    }
}

cudaError_t
cudaGetDeviceProperties_v2(void *prop, int dev)
{
    uint8_t *p = (uint8_t *)prop;
    size_t   fr = 0u, tot = 0u;
    int      v = 0;

    lt_erec(LT_I_cudaGetDeviceProperties_v2);

    assert(LT_CP_SIZE > LT_CP_SHMRSV);
    assert(LT_CP_NAME == 0u);

    if (start() != cudaSuccess) return LASTE;
    if (p == NULL) return keep(cudaErrorInvalidValue);
    if (dev != 0)  return keep(cudaErrorInvalidDevice);

    memset(p, 0, LT_CP_SIZE);
    (void)cuDeviceGetName((char *)p + LT_CP_NAME, 256, 0);
    (void)cuDeviceGetUuid((CUuuid *)(void *)(p + LT_CP_UUID), 0);
    (void)cuMemGetInfo_v2(&fr, &tot);
    pu64(p, LT_CP_TOTAL, tot);
    (void)cuDeviceGetAttribute(&v, 10, 0); pu32(p, LT_CP_WARP, v);
    (void)cuDeviceGetAttribute(&v, 1, 0);  pu32(p, LT_CP_MAXTHR, v);
    (void)cuDeviceGetAttribute(&v, 75, 0); pu32(p, LT_CP_MAJOR, v);
    (void)cuDeviceGetAttribute(&v, 76, 0); pu32(p, LT_CP_MINOR, v);
    (void)cuDeviceGetAttribute(&v, 16, 0); pu32(p, LT_CP_NMP, v);
    pdims(p);
    return cudaSuccess;
}

cudaError_t
cudaDeviceGetPCIBusId(char *buf, int len, int dev)
{
    int dom = 0, bus = 0, slot = 0;
    char s[16];

    lt_erec(LT_I_cudaDeviceGetPCIBusId);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof s == 16u);

    if (start() != cudaSuccess) return LASTE;
    if (buf == NULL || len <= 0) return keep(cudaErrorInvalidValue);
    if (dev != 0)                return keep(cudaErrorInvalidDevice);
    (void)cuDeviceGetAttribute(&dom, 50, 0);
    (void)cuDeviceGetAttribute(&bus, 33, 0);
    (void)cuDeviceGetAttribute(&slot, 34, 0);
    (void)snprintf(s, sizeof s, "%04X:%02X:%02X.0", (unsigned)dom & 0xffffu,
                   (unsigned)bus & 0xffu, (unsigned)slot & 0xffu);
    if ((size_t)len <= strlen(s)) return keep(cudaErrorInvalidValue);
    memcpy(buf, s, strlen(s) + 1u);
    return cudaSuccess;
}

cudaError_t
cudaDeviceSynchronize(void)
{
    lt_erec(LT_I_cudaDeviceSynchronize);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(void *) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    return cerr(cuCtxSynchronize());
}

cudaError_t
cudaSetDeviceFlags(unsigned flags)
{
    lt_erec(LT_I_cudaSetDeviceFlags);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof flags == 4u);

    (void)flags;
    if (start() != cudaSuccess) return LASTE;
    return cudaSuccess;
}

cudaError_t
cudaDeviceCanAccessPeer(int *out, int dev, int peer)
{
    lt_erec(LT_I_cudaDeviceCanAccessPeer);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof(int) >= 4u);

    if (start() != cudaSuccess) return LASTE;
    if (out == NULL) return keep(cudaErrorInvalidValue);
    if (dev != 0 || peer != 0) return keep(cudaErrorInvalidDevice);
    *out = 0;
    return cudaSuccess;
}

cudaError_t
cudaDeviceEnablePeerAccess(int peer, unsigned flags)
{
    lt_erec(LT_I_cudaDeviceEnablePeerAccess);

    assert(LT_MAX_CFAT > 0u);
    assert(sizeof flags == 4u);

    (void)flags;
    if (start() != cudaSuccess) return LASTE;
    (void)peer;
    (void)LT_W0(LT_W_CNOPEER, LT_EHOLE);
    return keep(cudaErrorInvalidDevice);
}
