/*
 * hwrun.c — put a cubin on the card, optionally patched, and read the answer.
 *
 *   hwrun kernel.cubin name [in=W,W,...] [at:LO:HI ...]
 *
 * The driver reads one pointer for every argument the kernel declares and
 * does not tell you how many that is, so every slot has to be real. There
 * were two, which worked for as long as nothing had three arguments.
 *
 * (c) 2026 Zane Hambly.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>

#include "lt.h"

#ifdef _WIN32
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

/* ---- Ceilings ---- */

#define HR_NWORD    16u
#define HR_MAX_PAT  16u
#define HR_MAX_ARG  32u

/* ---- Driver entry points ---- */

typedef int CUresult;
typedef unsigned long long CUdptr;
typedef void (*hr_void_t)(void);

typedef CUresult (*hr_init_t)(unsigned);
typedef CUresult (*hr_dev_t)(int *, int);
typedef CUresult (*hr_name_t)(char *, int, int);
typedef CUresult (*hr_ctx_t)(void **, unsigned, int);
typedef CUresult (*hr_dtor_t)(void *);
typedef CUresult (*hr_modl_t)(void **, const void *);
typedef CUresult (*hr_func_t)(void **, void *, const char *);
typedef CUresult (*hr_alloc_t)(CUdptr *, size_t);
typedef CUresult (*hr_free_t)(CUdptr);
typedef CUresult (*hr_h2d_t)(CUdptr, const void *, size_t);
typedef CUresult (*hr_d2h_t)(void *, CUdptr, size_t);
typedef CUresult (*hr_lnch_t)(void *, unsigned, unsigned, unsigned,
                              unsigned, unsigned, unsigned, unsigned,
                              void *, void **, void **);
typedef CUresult (*hr_sync_t)(void);
typedef CUresult (*hr_estr_t)(CUresult, const char **);

static hr_init_t  f_init;
static hr_dev_t   f_dev;
static hr_name_t  f_name;
static hr_ctx_t   f_ctx;
static hr_dtor_t  f_ctxd;
static hr_modl_t  f_modl;
static hr_func_t  f_func;
static hr_alloc_t f_alloc;
static hr_free_t  f_free;
static hr_h2d_t   f_h2d;
static hr_d2h_t   f_d2h;
static hr_lnch_t  f_lnch;
static hr_sync_t  f_sync;
static hr_estr_t  f_estr;

static uint8_t  IMG[LT_MAX_IMG];
static uint32_t INW[HR_NWORD];
static uint32_t OUTW[HR_NWORD];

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

static hr_void_t sym(void *lib, const char *n)
{
#ifdef _WIN32
    union { FARPROC p; hr_void_t f; } u;
    u.p = GetProcAddress((HMODULE)lib, n);
#else
    union { void *p; hr_void_t f; } u;
    u.p = dlsym(lib, n);
#endif
    return u.f;
}

static int hook(void *lib)
{
    f_init  = (hr_init_t) sym(lib, "cuInit");
    f_dev   = (hr_dev_t)  sym(lib, "cuDeviceGet");
    f_name  = (hr_name_t) sym(lib, "cuDeviceGetName");
    f_ctx   = (hr_ctx_t)  sym(lib, "cuCtxCreate_v2");
    f_ctxd  = (hr_dtor_t) sym(lib, "cuCtxDestroy_v2");
    f_modl  = (hr_modl_t) sym(lib, "cuModuleLoadData");
    f_func  = (hr_func_t) sym(lib, "cuModuleGetFunction");
    f_alloc = (hr_alloc_t)sym(lib, "cuMemAlloc_v2");
    f_free  = (hr_free_t) sym(lib, "cuMemFree_v2");
    f_h2d   = (hr_h2d_t)  sym(lib, "cuMemcpyHtoD_v2");
    f_d2h   = (hr_d2h_t)  sym(lib, "cuMemcpyDtoH_v2");
    f_lnch  = (hr_lnch_t) sym(lib, "cuLaunchKernel");
    f_sync  = (hr_sync_t) sym(lib, "cuCtxSynchronize");
    f_estr  = (hr_estr_t) sym(lib, "cuGetErrorString");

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
    fprintf(stderr, "hwrun: %s failed, %d, %s\n", what, r, why(r));
    return 1;
}

/* ---- Patching ---- */

static int patch(uint32_t n, const char *spec)
{
    unsigned long long at, lo, hi;

    if (sscanf(spec, "%llx:%llx:%llx", &at, &lo, &hi) != 3) {
        fprintf(stderr, "hwrun: cannot read patch %s\n", spec);
        return 1;
    }
    if (at + 16u > n || (at & 15u) != 0u) {
        fprintf(stderr, "hwrun: patch at %#llx is outside the image\n", at);
        return 1;
    }
    memcpy(IMG + at, &lo, 8u);
    memcpy(IMG + at + 8u, &hi, 8u);
    printf("hwrun: patched %#llx to %016llX %016llX\n", at, lo, hi);
    return 0;
}

static void inputs(const char *spec)
{
    const char *p = spec;

    for (uint32_t k = 0; k < HR_NWORD && *p != '\0'; k++) {
        INW[k] = (uint32_t)strtoul(p, NULL, 0);
        while (*p != '\0' && *p != ',') p++;
        if (*p == ',') p++;
    }
}

/* ---- Running ---- */

int main(int argc, char **argv)
{
    void    *lib, *ctx = NULL, *mod = NULL, *fn = NULL;
    FILE    *f;
    uint32_t n;
    CUdptr   dout = 0, din = 0, dpad = 0;
    void    *args[HR_MAX_ARG];
    char     name[256];
    int      dev = 0;
    CUresult r;

    if (argc < 3) {
        fprintf(stderr, "usage: hwrun kernel.cubin name [in=W,W,..] [at:LO:HI ..]\n");
        return 2;
    }

    for (uint32_t k = 0; k < HR_NWORD; k++) INW[k] = k + 1u;

    f = fopen(argv[1], "rb");
    if (f == NULL) { fprintf(stderr, "hwrun: cannot read %s\n", argv[1]); return 1; }
    n = (uint32_t)fread(IMG, 1u, sizeof IMG, f);
    if (n == sizeof IMG && fgetc(f) != EOF) {
        fprintf(stderr, "hwrun: %s is over %u MB, raise LT_MAX_IMG\n",
                argv[1], LT_MAX_IMG >> 20);
        fclose(f);
        return 1;
    }
    fclose(f);
    if (n == 0u) { fprintf(stderr, "hwrun: %s is empty\n", argv[1]); return 1; }

    for (int k = 3; k < argc; k++) {
        if (strncmp(argv[k], "in=", 3) == 0) inputs(argv[k] + 3);
        else if (patch(n, argv[k]) != 0) return 1;
    }

    lib = drv();
    if (lib == NULL) { fprintf(stderr, "hwrun: no driver here\n"); return 1; }
    if (!hook(lib)) { fprintf(stderr, "hwrun: the driver is missing an entry point\n"); return 1; }

    r = f_init(0u);
    if (r != 0) return fail("cuInit", r);
    r = f_dev(&dev, 0);
    if (r != 0) return fail("cuDeviceGet", r);

    name[0] = '\0';
    if (f_name != NULL && f_name(name, (int)sizeof name, dev) == 0)
        printf("hwrun: %s\n", name);

    r = f_ctx(&ctx, 0u, dev);
    if (r != 0) return fail("cuCtxCreate", r);

    r = f_modl(&mod, IMG);
    if (r != 0) return fail("cuModuleLoadData", r);
    r = f_func(&fn, mod, argv[2]);
    if (r != 0) return fail("cuModuleGetFunction", r);

    r = f_alloc(&dout, sizeof OUTW);
    if (r != 0) return fail("cuMemAlloc out", r);
    r = f_alloc(&din, sizeof INW);
    if (r != 0) return fail("cuMemAlloc in", r);
    r = f_alloc(&dpad, sizeof OUTW);
    if (r != 0) return fail("cuMemAlloc pad", r);

    memset(OUTW, 0, sizeof OUTW);
    r = f_h2d(dout, OUTW, sizeof OUTW);
    if (r != 0) return fail("cuMemcpyHtoD out", r);
    r = f_h2d(din, INW, sizeof INW);
    if (r != 0) return fail("cuMemcpyHtoD in", r);

    /* The driver reads one pointer an argument the kernel declares, and it
       does not tell us how many that is, so every slot has to be real. */
    args[0] = &dout;
    args[1] = &din;
    for (uint32_t k = 2u; k < HR_MAX_ARG; k++) args[k] = &dpad;
    r = f_lnch(fn, 1u, 1u, 1u, 1u, 1u, 1u, 0u, NULL, args, NULL);
    if (r != 0) return fail("cuLaunchKernel", r);
    r = f_sync();
    if (r != 0) return fail("cuCtxSynchronize", r);

    r = f_d2h(OUTW, dout, sizeof OUTW);
    if (r != 0) return fail("cuMemcpyDtoH", r);

    printf("hwrun: in ");
    for (uint32_t k = 0; k < 4u; k++) printf("%08X ", INW[k]);
    printf("\nhwrun: out");
    for (uint32_t k = 0; k < 8u; k++) printf(" %08X", OUTW[k]);
    printf("\n");

    if (f_free != NULL) { f_free(dout); f_free(din); f_free(dpad); }
    f_ctxd(ctx);
    return 0;
}
