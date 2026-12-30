/*
 * mlrun.c — a cubin on the card across many lanes, optionally patched, with
 * every lane's input given and every lane's answer read back on its own.
 *
 *   mlrun kernel.cubin name [block=X,Y,Z] [grid=X,Y,Z] [words=N] [show=N]
 *         [in=W,W,..] [inL=W,W,..] [wait:AT] [AT:LO:HI ..]
 *
 * (c) 2026 Zane Hambly.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <assert.h>

#include "lt.h"

#ifdef _WIN32
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

/* ---- Ceilings ---- */

#define ML_NWORD    16u
#define ML_MAXLN    1024u
#define ML_WAITM    0x03F0000000000000ull

/* ---- Driver entry points ---- */

typedef int CUresult;
typedef unsigned long long CUdptr;
typedef void (*ml_void_t)(void);

typedef CUresult (*ml_init_t)(unsigned);
typedef CUresult (*ml_dev_t)(int *, int);
typedef CUresult (*ml_name_t)(char *, int, int);
typedef CUresult (*ml_ctx_t)(void **, unsigned, int);
typedef CUresult (*ml_dtor_t)(void *);
typedef CUresult (*ml_modl_t)(void **, const void *);
typedef CUresult (*ml_func_t)(void **, void *, const char *);
typedef CUresult (*ml_alloc_t)(CUdptr *, size_t);
typedef CUresult (*ml_free_t)(CUdptr);
typedef CUresult (*ml_h2d_t)(CUdptr, const void *, size_t);
typedef CUresult (*ml_d2h_t)(void *, CUdptr, size_t);
typedef CUresult (*ml_lnch_t)(void *, unsigned, unsigned, unsigned,
                              unsigned, unsigned, unsigned, unsigned,
                              void *, void **, void **);
typedef CUresult (*ml_sync_t)(void);
typedef CUresult (*ml_estr_t)(CUresult, const char **);

static ml_init_t  f_init;
static ml_dev_t   f_dev;
static ml_name_t  f_name;
static ml_ctx_t   f_ctx;
static ml_dtor_t  f_ctxd;
static ml_modl_t  f_modl;
static ml_func_t  f_func;
static ml_alloc_t f_alloc;
static ml_free_t  f_free;
static ml_h2d_t   f_h2d;
static ml_d2h_t   f_d2h;
static ml_lnch_t  f_lnch;
static ml_sync_t  f_sync;
static ml_estr_t  f_estr;

static uint8_t  IMG[LT_MAX_IMG];
static uint32_t INW[ML_MAXLN * ML_NWORD];
static uint32_t OUTW[ML_MAXLN * ML_NWORD];
static uint32_t IMGN;
static uint32_t BLK[3] = { 1u, 1u, 1u };
static uint32_t GRD[3] = { 1u, 1u, 1u };
static uint32_t NLANE = 1u;
static uint32_t NSHOW = 64u;
static uint32_t NCOL  = 8u;

/* ---- Dynamic loading ---- */

static void *drv(void)
{
#ifdef _WIN32
    return (void *)LoadLibraryA("C:\\Windows\\System32\\nvcuda.dll");
#else
    void *h = dlopen("/usr/lib/x86_64-linux-gnu/libcuda.so.1", RTLD_NOW);
    return h != NULL ? h : dlopen("libcuda.so.1", RTLD_NOW);
#endif
}

static ml_void_t sym(void *lib, const char *n)
{
#ifdef _WIN32
    union { FARPROC p; ml_void_t f; } u;
    assert(lib != NULL);
    assert(n != NULL);
    u.p = GetProcAddress((HMODULE)lib, n);
#else
    union { void *p; ml_void_t f; } u;
    assert(lib != NULL);
    assert(n != NULL);
    u.p = dlsym(lib, n);
#endif
    return u.f;
}

static int hook(void *lib)
{
    assert(lib != NULL);
    assert(f_init == NULL);

    f_init  = (ml_init_t) sym(lib, "cuInit");
    f_dev   = (ml_dev_t)  sym(lib, "cuDeviceGet");
    f_name  = (ml_name_t) sym(lib, "cuDeviceGetName");
    f_ctx   = (ml_ctx_t)  sym(lib, "cuCtxCreate_v2");
    f_ctxd  = (ml_dtor_t) sym(lib, "cuCtxDestroy_v2");
    f_modl  = (ml_modl_t) sym(lib, "cuModuleLoadData");
    f_func  = (ml_func_t) sym(lib, "cuModuleGetFunction");
    f_alloc = (ml_alloc_t)sym(lib, "cuMemAlloc_v2");
    f_free  = (ml_free_t) sym(lib, "cuMemFree_v2");
    f_h2d   = (ml_h2d_t)  sym(lib, "cuMemcpyHtoD_v2");
    f_d2h   = (ml_d2h_t)  sym(lib, "cuMemcpyDtoH_v2");
    f_lnch  = (ml_lnch_t) sym(lib, "cuLaunchKernel");
    f_sync  = (ml_sync_t) sym(lib, "cuCtxSynchronize");
    f_estr  = (ml_estr_t) sym(lib, "cuGetErrorString");

    return f_init && f_dev && f_ctx && f_modl && f_func && f_alloc
        && f_h2d && f_d2h && f_lnch && f_sync;
}

static const char *why(CUresult r)
{
    const char *s = NULL;

    if (f_estr != NULL && f_estr(r, &s) == 0 && s != NULL) return s;
    return "no description";
}

static int fail(const char *what, CUresult r)
{
    assert(what != NULL);
    assert(r != 0);
    fprintf(stderr, "mlrun: %s failed, %d, %s\n", what, r, why(r));
    return 1;
}

/* ---- Patching ---- */

static int at_ok(unsigned long long at)
{
    if (at + 16ull > (unsigned long long)IMGN || (at & 15ull) != 0ull) {
        fprintf(stderr, "mlrun: offset %#llx is outside the image\n", at);
        return 0;
    }
    assert(IMGN >= 16u);
    return 1;
}

static int patch(const char *spec)
{
    unsigned long long at, lo, hi;

    assert(spec != NULL);
    if (sscanf(spec, "%llx:%llx:%llx", &at, &lo, &hi) != 3) {
        fprintf(stderr, "mlrun: cannot read patch %s\n", spec);
        return 1;
    }
    if (!at_ok(at)) return 1;
    memcpy(IMG + at, &lo, 8u);
    memcpy(IMG + at + 8u, &hi, 8u);
    printf("mlrun: patched %#llx to %016llX %016llX\n", at, lo, hi);
    return 0;
}

static int waitall(const char *spec)
{
    unsigned long long at, hi;

    assert(spec != NULL);
    if (sscanf(spec, "%llx", &at) != 1) {
        fprintf(stderr, "mlrun: cannot read wait %s\n", spec);
        return 1;
    }
    if (!at_ok(at)) return 1;
    memcpy(&hi, IMG + at + 8u, 8u);
    hi |= ML_WAITM;
    memcpy(IMG + at + 8u, &hi, 8u);
    printf("mlrun: %#llx now waits on all six, high word %016llX\n", at, hi);
    return 0;
}

/* ---- Arguments ---- */

static uint32_t shape(const char *spec, uint32_t *d)
{
    const char *p = spec;

    assert(spec != NULL);
    assert(d != NULL);
    d[0] = 1u; d[1] = 1u; d[2] = 1u;
    for (uint32_t k = 0; k < 3u && *p != '\0'; k++) {
        unsigned long v = strtoul(p, NULL, 0);

        d[k] = v == 0ul ? 1u : (uint32_t)v;
        while (*p != '\0' && *p != ',') p++;
        if (*p == ',') p++;
    }
    return d[0] * d[1] * d[2];
}

static void words(const char *spec, uint32_t lane)
{
    const char *p = spec;

    assert(spec != NULL);
    assert(lane < ML_MAXLN);
    for (uint32_t k = 0; k < ML_NWORD && *p != '\0'; k++) {
        INW[lane * ML_NWORD + k] = (uint32_t)strtoul(p, NULL, 0);
        while (*p != '\0' && *p != ',') p++;
        if (*p == ',') p++;
    }
}

static void every(const char *spec)
{
    assert(spec != NULL);
    assert(NLANE <= ML_MAXLN);
    for (uint32_t l = 0; l < ML_MAXLN; l++) words(spec, l);
}

static int one_arg(const char *a)
{
    unsigned long lane;

    assert(a != NULL);
    if (strncmp(a, "block=", 6) == 0) { (void)shape(a + 6, BLK); return 0; }
    if (strncmp(a, "grid=", 5) == 0)  { (void)shape(a + 5, GRD); return 0; }
    if (strncmp(a, "words=", 6) == 0) {
        NCOL = (uint32_t)strtoul(a + 6, NULL, 0);
        if (NCOL == 0u || NCOL > ML_NWORD) NCOL = ML_NWORD;
        return 0;
    }
    if (strncmp(a, "show=", 5) == 0) {
        NSHOW = (uint32_t)strtoul(a + 5, NULL, 0);
        return 0;
    }
    if (strncmp(a, "in=", 3) == 0) { every(a + 3); return 0; }
    if (strncmp(a, "in", 2) == 0 && a[2] >= '0' && a[2] <= '9') {
        const char *eq = strchr(a, '=');

        lane = strtoul(a + 2, NULL, 0);
        if (eq == NULL || lane >= ML_MAXLN) {
            fprintf(stderr, "mlrun: cannot read input %s\n", a);
            return 1;
        }
        words(eq + 1, (uint32_t)lane);
        return 0;
    }
    if (strncmp(a, "wait:", 5) == 0) return waitall(a + 5);
    return patch(a);
}

/* ---- Reporting ---- */

static void report(void)
{
    uint32_t cap = NSHOW < NLANE ? NSHOW : NLANE;

    assert(NCOL <= ML_NWORD);
    assert(NLANE <= ML_MAXLN);
    printf("mlrun: block %u,%u,%u grid %u,%u,%u, %u lanes, %u words\n",
           BLK[0], BLK[1], BLK[2], GRD[0], GRD[1], GRD[2], NLANE, NCOL);
    for (uint32_t l = 0; l < cap; l++) {
        printf("  %4u ", l);
        for (uint32_t k = 0; k < NCOL; k++)
            printf(" %08X", OUTW[l * ML_NWORD + k]);
        printf("\n");
    }
    if (cap < NLANE) printf("  ... %u more lanes\n", NLANE - cap);

    printf("mlrun: flat");
    for (uint32_t k = 0; k < NCOL; k++) {
        uint32_t v = OUTW[k], same = 1u;

        for (uint32_t l = 1u; l < NLANE; l++)
            if (OUTW[l * ML_NWORD + k] != v) same = 0u;
        printf(" %c", same != 0u ? '=' : '*');
    }
    printf("\n");
}

/* ---- Running ---- */

static int run(void *fn)
{
    CUdptr   dout = 0, din = 0;
    void    *args[2];
    CUresult r;

    assert(fn != NULL);
    assert(NLANE <= ML_MAXLN);
    r = f_alloc(&dout, sizeof OUTW);
    if (r != 0) return fail("cuMemAlloc out", r);
    r = f_alloc(&din, sizeof INW);
    if (r != 0) return fail("cuMemAlloc in", r);

    memset(OUTW, 0, sizeof OUTW);
    r = f_h2d(dout, OUTW, sizeof OUTW);
    if (r != 0) return fail("cuMemcpyHtoD out", r);
    r = f_h2d(din, INW, sizeof INW);
    if (r != 0) return fail("cuMemcpyHtoD in", r);

    args[0] = &dout;
    args[1] = &din;
    r = f_lnch(fn, GRD[0], GRD[1], GRD[2], BLK[0], BLK[1], BLK[2],
               0u, NULL, args, NULL);
    if (r != 0) return fail("cuLaunchKernel", r);
    r = f_sync();
    if (r != 0) return fail("cuCtxSynchronize", r);

    r = f_d2h(OUTW, dout, sizeof OUTW);
    if (r != 0) return fail("cuMemcpyDtoH", r);

    if (f_free != NULL) { f_free(dout); f_free(din); }
    return 0;
}

static int open1(const char *path)
{
    FILE *f = fopen(path, "rb");

    assert(path != NULL);
    if (f == NULL) { fprintf(stderr, "mlrun: cannot read %s\n", path); return 1; }
    IMGN = (uint32_t)fread(IMG, 1u, sizeof IMG, f);
    if (IMGN == sizeof IMG && fgetc(f) != EOF) {
        fprintf(stderr, "mlrun: %s is over %u MB, raise LT_MAX_IMG\n",
                path, LT_MAX_IMG >> 20);
        fclose(f);
        return 1;
    }
    fclose(f);
    if (IMGN == 0u) { fprintf(stderr, "mlrun: %s is empty\n", path); return 1; }
    assert(IMGN <= LT_MAX_IMG);
    return 0;
}

int main(int argc, char **argv)
{
    void    *lib, *ctx = NULL, *mod = NULL, *fn = NULL;
    char     name[256];
    int      dev = 0;
    CUresult r;

    if (argc < 3) {
        fprintf(stderr, "usage: mlrun kernel.cubin name [block=X,Y,Z] "
                        "[grid=X,Y,Z] [words=N] [show=N] [in=W,..] [inL=W,..] "
                        "[wait:AT] [AT:LO:HI ..]\n");
        return 2;
    }
    for (uint32_t l = 0; l < ML_MAXLN; l++)
        for (uint32_t k = 0; k < ML_NWORD; k++)
            INW[l * ML_NWORD + k] = (l << 16) | (k + 1u);

    if (open1(argv[1]) != 0) return 1;
    for (int k = 3; k < argc; k++)
        if (one_arg(argv[k]) != 0) return 1;

    NLANE = BLK[0] * BLK[1] * BLK[2] * GRD[0] * GRD[1] * GRD[2];
    if (NLANE == 0u || NLANE > ML_MAXLN) {
        fprintf(stderr, "mlrun: %u lanes, the ceiling is %u\n", NLANE, ML_MAXLN);
        return 1;
    }

    lib = drv();
    if (lib == NULL) { fprintf(stderr, "mlrun: no driver here\n"); return 1; }
    if (!hook(lib)) { fprintf(stderr, "mlrun: the driver is missing an entry point\n"); return 1; }

    r = f_init(0u);
    if (r != 0) return fail("cuInit", r);
    r = f_dev(&dev, 0);
    if (r != 0) return fail("cuDeviceGet", r);
    name[0] = '\0';
    if (f_name != NULL && f_name(name, (int)sizeof name, dev) == 0)
        printf("mlrun: %s\n", name);
    r = f_ctx(&ctx, 0u, dev);
    if (r != 0) return fail("cuCtxCreate", r);
    r = f_modl(&mod, IMG);
    if (r != 0) return fail("cuModuleLoadData", r);
    r = f_func(&fn, mod, argv[2]);
    if (r != 0) return fail("cuModuleGetFunction", r);

    if (run(fn) != 0) { f_ctxd(ctx); return 1; }
    report();
    f_ctxd(ctx);
    return 0;
}
