/*
 * ltdemo.c — a CUDA driver API program that owns none of Latimer.
 *
 * It loads the driver by bare name, the way a program that expected a card
 * would, and adds two vectors. Nothing here is linked against the
 * translator, so whichever library answers is the one the loader found.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef _WIN32
#define _GNU_SOURCE
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#include "lt.h"

#ifdef _WIN32
#  include <windows.h>
#  define DM_DRV "nvcuda.dll"
#else
#  include <dlfcn.h>
#  include <link.h>
#  define DM_DRV "libcuda.so.1"
#endif

/* ---- Ceilings ---- */

#define DM_MAX_N    1024u
#define DM_MAX_PATH 4096u

/* ---- Driver entry points ---- */

typedef int CUresult;
typedef unsigned long long CUdptr;
typedef void (*dm_void_t)(void);

typedef CUresult (*dm_init_t)(unsigned);
typedef CUresult (*dm_dev_t)(int *, int);
typedef CUresult (*dm_name_t)(char *, int, int);
typedef CUresult (*dm_ctx_t)(void **, unsigned, int);
typedef CUresult (*dm_dtor_t)(void *);
typedef CUresult (*dm_modl_t)(void **, const void *);
typedef CUresult (*dm_func_t)(void **, void *, const char *);
typedef CUresult (*dm_aloc_t)(CUdptr *, size_t);
typedef CUresult (*dm_h2d_t)(CUdptr, const void *, size_t);
typedef CUresult (*dm_d2h_t)(void *, CUdptr, size_t);
typedef CUresult (*dm_lnch_t)(void *, unsigned, unsigned, unsigned,
                              unsigned, unsigned, unsigned, unsigned,
                              void *, void **, void **);
typedef CUresult (*dm_sync_t)(void);
typedef CUresult (*dm_estr_t)(CUresult, const char **);
typedef CUresult (*dm_gph_t)(void **, unsigned);

static dm_init_t f_init;
static dm_dev_t  f_dev;
static dm_name_t f_name;
static dm_ctx_t  f_ctx;
static dm_dtor_t f_ctxd;
static dm_modl_t f_modl;
static dm_func_t f_func;
static dm_aloc_t f_aloc;
static dm_h2d_t  f_h2d;
static dm_d2h_t  f_d2h;
static dm_lnch_t f_lnch;
static dm_sync_t f_sync;
static dm_estr_t f_estr;
static dm_gph_t  f_gph;

/* ---- State ---- */

static unsigned char IMG[LT_MAX_IMG];
static uint32_t      A[DM_MAX_N];
static uint32_t      B[DM_MAX_N];
static uint32_t      C[DM_MAX_N];
static char          WHO[DM_MAX_PATH];

/* ---- Dynamic loading ---- */

static void *drv(void)
{
#ifdef _WIN32
    return (void *)LoadLibraryA(DM_DRV);
#else
    return dlopen(DM_DRV, RTLD_NOW);
#endif
}

static const char *whom(void *lib)
{
#ifdef _WIN32
    DWORD n = GetModuleFileNameA((HMODULE)lib, WHO, (DWORD)sizeof WHO - 1u);

    if (n == 0u || n >= sizeof WHO - 1u) return "unknown";
    WHO[n] = '\0';
    return WHO;
#else
    struct link_map *m = NULL;

    if (dlinfo(lib, RTLD_DI_LINKMAP, &m) != 0 || m == NULL) return "unknown";
    if (m->l_name == NULL || m->l_name[0] == '\0')          return DM_DRV;
    strncpy(WHO, m->l_name, sizeof WHO - 1u);
    WHO[sizeof WHO - 1u] = '\0';
    return WHO;
#endif
}

static dm_void_t sym(void *lib, const char *n)
{
#ifdef _WIN32
    union { FARPROC p; dm_void_t f; } u;
    u.p = GetProcAddress((HMODULE)lib, n);
#else
    union { void *p; dm_void_t f; } u;
    u.p = dlsym(lib, n);
#endif
    return u.f;
}

static int hook(void *lib)
{
    f_init = (dm_init_t)sym(lib, "cuInit");
    f_dev  = (dm_dev_t) sym(lib, "cuDeviceGet");
    f_name = (dm_name_t)sym(lib, "cuDeviceGetName");
    f_ctx  = (dm_ctx_t) sym(lib, "cuCtxCreate_v2");
    f_ctxd = (dm_dtor_t)sym(lib, "cuCtxDestroy_v2");
    f_modl = (dm_modl_t)sym(lib, "cuModuleLoadData");
    f_func = (dm_func_t)sym(lib, "cuModuleGetFunction");
    f_aloc = (dm_aloc_t)sym(lib, "cuMemAlloc_v2");
    f_h2d  = (dm_h2d_t) sym(lib, "cuMemcpyHtoD_v2");
    f_d2h  = (dm_d2h_t) sym(lib, "cuMemcpyDtoH_v2");
    f_lnch = (dm_lnch_t)sym(lib, "cuLaunchKernel");
    f_sync = (dm_sync_t)sym(lib, "cuCtxSynchronize");
    f_estr = (dm_estr_t)sym(lib, "cuGetErrorString");
    f_gph  = (dm_gph_t) sym(lib, "cuGraphCreate");

    return f_init && f_dev && f_name && f_ctx && f_ctxd && f_modl && f_func
        && f_aloc && f_h2d && f_d2h && f_lnch && f_sync;
}

static const char *why(CUresult r)
{
    const char *s = NULL;

    if (f_estr != NULL && f_estr(r, &s) == 0 && s != NULL) return s;
    return "no description";
}

static int step(const char *what, CUresult r)
{
    if (r == 0) return 0;
    fprintf(stderr, "ltdemo: %s failed, %d, %s\n", what, r, why(r));
    return 1;
}

/* ---- The kernel's image ---- */

static uint32_t slurp(const char *path)
{
    FILE    *f = fopen(path, "rb");
    uint32_t n;

    if (f == NULL) { fprintf(stderr, "ltdemo: cannot read %s\n", path); return 0u; }
    n = (uint32_t)fread(IMG, 1u, sizeof IMG - 1u, f);
    if (n == sizeof IMG - 1u && fgetc(f) != EOF) {
        fprintf(stderr, "ltdemo: %s is over %u MB, raise LT_MAX_IMG\n",
                path, LT_MAX_IMG >> 20);
        fclose(f);
        return 0u;
    }
    fclose(f);
    IMG[n] = '\0';
    if (n == 0u) fprintf(stderr, "ltdemo: %s is empty\n", path);
    return n;
}

/* ---- The run ---- */

static int OLDV;

typedef union { uint32_t u; float f; } dm_w_t;

static void fill(uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        dm_w_t a, b;

        if (OLDV) { a.u = i; b.u = i * 3u + 1u; }
        else      { a.f = (float)i; b.f = 0.25f * (float)i; }
        A[i] = a.u; B[i] = b.u; C[i] = 0u;
    }
}

static uint32_t want(uint32_t i)
{
    dm_w_t a, b, w;

    a.u = A[i]; b.u = B[i];
    if (OLDV) w.u = a.u + b.u; else w.f = a.f + b.f;
    return w.u;
}

static void show(uint32_t i, char *out, size_t cap)
{
    dm_w_t v;

    v.u = C[i];
    if (OLDV) (void)snprintf(out, cap, "%u", v.u);
    else      (void)snprintf(out, cap, "%g", (double)v.f);
}

static int vadd(void *fn, uint32_t n)
{
    CUdptr   da = 0u, db = 0u, dc = 0u;
    void    *args[5];
    uint32_t cnt = n, wide = n;
    size_t   w = (size_t)n * sizeof A[0];
    char     s0[32], s1[32], sl[32];

    fill(n);
    if (step("cuMemAlloc dst", f_aloc(&dc, w)))  return 1;
    if (step("cuMemAlloc a",   f_aloc(&da, w)))  return 1;
    if (step("cuMemAlloc b",   f_aloc(&db, w)))  return 1;
    if (step("cuMemcpyHtoD a", f_h2d(da, A, w))) return 1;
    if (step("cuMemcpyHtoD b", f_h2d(db, B, w))) return 1;

    if (OLDV) { args[0] = &dc; args[1] = &da; args[2] = &db; }
    else      { args[0] = &da; args[1] = &db; args[2] = &dc; }
    args[3] = &cnt; args[4] = &wide;
    if (step("cuLaunchKernel",
             f_lnch(fn, 1u, 1u, 1u, n, 1u, 1u, 0u, NULL, args, NULL)))
        return 1;
    if (step("cuCtxSynchronize", f_sync()))      return 1;
    if (step("cuMemcpyDtoH",     f_d2h(C, dc, w))) return 1;

    for (uint32_t i = 0; i < n; i++) {
        if (C[i] == want(i)) continue;
        fprintf(stderr, "ltdemo: lane %u is %08x, wanted %08x\n", i, C[i],
                want(i));
        return 1;
    }
    show(0u, s0, sizeof s0);
    show(1u, s1, sizeof s1);
    show(n - 1u, sl, sizeof sl);
    printf("ltdemo: %u lanes, c[0]=%s c[1]=%s c[%u]=%s, all agree\n",
           n, s0, s1, n - 1u, sl);
    return 0;
}

/* ---- A name with nothing behind it ---- */

static void hole(void)
{
    void    *g = NULL;
    CUresult r;

    if (f_gph == NULL) { printf("ltdemo: cuGraphCreate is not exported\n"); return; }
    r = f_gph(&g, 0u);
    printf("ltdemo: cuGraphCreate returned %d, %s\n", r, why(r));
}

int main(int argc, char **argv)
{
    void    *lib, *mod = NULL, *fn = NULL, *ctx = NULL;
    char     dev[128];
    const char *knm;
    uint32_t n;
    int      d = 0, k = 1;

    if (argc > 1 && (strcmp(argv[1], "-v") == 0
                     || strcmp(argv[1], "--vadd") == 0)) { OLDV = 1; k = 2; }
    knm = (argc > k + 1) ? argv[k + 1] : "vector_add";
    n   = (argc > k + 2) ? (uint32_t)strtoul(argv[k + 2], NULL, 10) : 64u;

    if (argc <= k) {
        fprintf(stderr,
                "usage: ltdemo [-i] image.cubin [kernel] [lanes]\n"
                "  -i  the kernel adds uint32, not float32\n"
                "\n"
                "Adds two vectors through the CUDA driver API, loading the\n"
                "driver by bare name so whichever library the loader finds\n"
                "is the one that answers. The kernel defaults to vector_add,\n"
                "which is what tests/kernels/tri_vadd.cubin holds.\n"
                "\n"
                "  ltdemo tests/kernels/tri_vadd.cubin\n");
        return 2;
    }
    if (n == 0u || n > DM_MAX_N) n = 64u;

    lib = drv();
    if (lib == NULL) {
        fprintf(stderr, "ltdemo: no %s on the loader's path\n", DM_DRV);
        return 3;
    }
    printf("ltdemo: driver is %s\n", whom(lib));
    if (!hook(lib)) { fprintf(stderr, "ltdemo: %s is missing entry points\n", DM_DRV); return 3; }

    if (slurp(argv[k]) == 0u) return 4;

    if (step("cuInit", f_init(0u)))                 return 5;
    if (step("cuDeviceGet", f_dev(&d, 0)))          return 5;
    if (step("cuDeviceGetName", f_name(dev, (int)sizeof dev, d))) return 5;
    printf("ltdemo: device is %s\n", dev);
    if (step("cuCtxCreate", f_ctx(&ctx, 0u, d)))    return 5;
    if (step("cuModuleLoadData", f_modl(&mod, IMG))) return 5;
    if (step("cuModuleGetFunction", f_func(&fn, mod, knm))) return 5;

    if (vadd(fn, n) != 0) return 6;
    hole();
    (void)f_ctxd(ctx);
    return 0;
}
