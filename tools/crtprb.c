/*
 * crtprb.c — put questions to the installed CUDA runtime.
 *
 * The runtime that shipped with the driver answers what its error numbers
 * are called, what cudaDeviceProp holds at which offset, whether its device
 * attribute numbering is the driver's, and which cudaMemcpyKind is which.
 * The journals under obj/crt are what src/dev/api cites.
 *
 * (c) 2026 Zane Hambly.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <windows.h>

/* ---- Ceilings ---- */

#define PB_MAXE   1200
#define PB_PROP   4096u
#define PB_MAXA   140
#define PB_COPY   256u
#define PB_FATN   64
#define PB_FUNC   1024u
#define PB_MAXF   32
#define PB_KRN    4
#define PB_FAT    8192u

typedef void (*pb_void_t)(void);
typedef const char *(*pb_nm_t)(int);
typedef int (*pb_pr_t)(void *, int);
typedef int (*pb_at_t)(int *, int, int);
typedef int (*pb_cn_t)(int *);
typedef int (*pb_mi_t)(size_t *, size_t *);
typedef int (*pb_ml_t)(void **, size_t);
typedef int (*pb_cp_t)(void *, const void *, size_t, int);
typedef int (*pb_sc_t)(void *, unsigned);
typedef int (*pb_si_t)(void *, int *);
typedef int (*pb_sd_t)(void *);
typedef int (*pb_ini_t)(unsigned);
typedef int (*pb_dg_t)(int *, int);
typedef int (*pb_fa_t)(void *, const void *);
typedef void **(*pb_rb_t)(void *);
typedef void (*pb_re_t)(void **);
typedef void (*pb_rf_t)(void **, const char *, char *, const char *, int,
                        void *, void *, void *, void *, int *);
typedef int (*pb_md_t)(void **, const void *);
typedef int (*pb_mf_t)(void **, void *, const char *);
typedef int (*pb_ga_t)(int *, int, void *);

typedef struct { const char *nm; unsigned off; unsigned w; int attr; } pb_f_t;

static const pb_f_t FLD[] = {
    { "totalGlobalMem",       288u, 8u,  0 },
    { "sharedMemPerBlock",    296u, 8u,  8 },
    { "regsPerBlock",         304u, 4u, 12 },
    { "warpSize",             308u, 4u, 10 },
    { "memPitch",             312u, 8u, 11 },
    { "maxThreadsPerBlock",   320u, 4u,  1 },
    { "maxThreadsDim0",       324u, 4u,  2 },
    { "maxThreadsDim1",       328u, 4u,  3 },
    { "maxThreadsDim2",       332u, 4u,  4 },
    { "maxGridSize0",         336u, 4u,  5 },
    { "maxGridSize1",         340u, 4u,  6 },
    { "maxGridSize2",         344u, 4u,  7 },
    { "clockRate",            348u, 4u, 13 },
    { "totalConstMem",        352u, 8u,  9 },
    { "major",                360u, 4u, 75 },
    { "minor",                364u, 4u, 76 },
    { "textureAlignment",     368u, 8u, 14 },
    { "multiProcessorCount",  388u, 4u, 16 },
    { "memoryClockRate",      608u, 4u, 36 },
    { "memoryBusWidth",       612u, 4u, 37 },
    { "l2CacheSize",          616u, 4u, 38 },
    { "maxThreadsPerMP",      624u, 4u, 39 },
    { "sharedMemPerMP",       640u, 4u, 81 },
    { "sharedMemPerBlockOpt", 696u, 4u, 97 },
    { "reservedSharedMem",    712u, 4u,106 },
};

#define FLD_N ((int)(sizeof FLD / sizeof FLD[0]))

static unsigned char P0[PB_PROP];
static unsigned char P1[PB_PROP];
static unsigned char HB[PB_COPY];
static unsigned char F0[PB_FUNC];
static unsigned char F1[PB_FUNC];
static unsigned char FATB[PB_FAT];
static const char    FSTB[PB_KRN];
static char          FNM[PB_KRN][8] = { "fa_nul", "fa_shr", "fa_loc", "fa_cst" };

static const char FPTX[] =
    ".version 8.0\n"
    ".target sm_89\n"
    ".address_size 64\n"
    ".const .align 4 .u32 fa_tbl[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,"
    " 13, 14, 15, 16};\n"
    ".visible .entry fa_nul ()\n"
    "{\n"
    "\tret;\n"
    "}\n"
    ".visible .entry fa_shr (.param .u64 p0)\n"
    "{\n"
    "\t.reg .u64 %rd<3>;\n"
    "\t.reg .u32 %r<3>;\n"
    "\t.shared .align 4 .b8 sh[1024];\n"
    "\tld.param.u64 %rd1, [p0];\n"
    "\tmov.u64 %rd2, sh;\n"
    "\tmov.u32 %r1, %tid.x;\n"
    "\tst.shared.u32 [%rd2], %r1;\n"
    "\tbar.sync 0;\n"
    "\tld.shared.u32 %r2, [%rd2];\n"
    "\tst.global.u32 [%rd1], %r2;\n"
    "\tret;\n"
    "}\n"
    ".visible .entry fa_loc (.param .u64 p0)\n"
    "{\n"
    "\t.reg .u64 %rd<5>;\n"
    "\t.reg .u32 %r<4>;\n"
    "\t.local .align 4 .b8 lc[256];\n"
    "\tld.param.u64 %rd1, [p0];\n"
    "\tmov.u64 %rd2, lc;\n"
    "\tmov.u32 %r1, %tid.x;\n"
    "\tand.b32 %r1, %r1, 63;\n"
    "\tmul.wide.u32 %rd3, %r1, 4;\n"
    "\tadd.u64 %rd3, %rd2, %rd3;\n"
    "\tst.local.u32 [%rd3], %r1;\n"
    "\tld.global.u32 %r2, [%rd1];\n"
    "\tand.b32 %r2, %r2, 63;\n"
    "\tmul.wide.u32 %rd4, %r2, 4;\n"
    "\tadd.u64 %rd4, %rd2, %rd4;\n"
    "\tld.local.u32 %r3, [%rd4];\n"
    "\tst.global.u32 [%rd1], %r3;\n"
    "\tret;\n"
    "}\n"
    ".visible .entry fa_cst (.param .u64 p0)\n"
    "{\n"
    "\t.reg .u64 %rd<4>;\n"
    "\t.reg .u32 %r<3>;\n"
    "\tld.param.u64 %rd1, [p0];\n"
    "\tmov.u64 %rd2, fa_tbl;\n"
    "\tmov.u32 %r1, %tid.x;\n"
    "\tand.b32 %r1, %r1, 15;\n"
    "\tmul.wide.u32 %rd3, %r1, 4;\n"
    "\tadd.u64 %rd3, %rd2, %rd3;\n"
    "\tld.const.u32 %r2, [%rd3];\n"
    "\tst.global.u32 [%rd1], %r2;\n"
    "\tret;\n"
    "}\n";

/* Where the installed runtime lives is this machine's business, not the
   tree's, so it is asked for rather than assumed. */
static const char *DLL;
static const char *GGML;

static pb_void_t pick(HMODULE h, const char *n)
{
    union { FARPROC p; pb_void_t f; } u;

    u.p = GetProcAddress(h, n);
    return u.f;
}

/* ---- What the error numbers are called ---- */

static int errs(HMODULE h, FILE *f)
{
    pb_nm_t nm = (pb_nm_t)pick(h, "cudaGetErrorName");
    pb_nm_t st = (pb_nm_t)pick(h, "cudaGetErrorString");
    int     n  = 0;

    if (nm == NULL || st == NULL) return 0;
    fprintf(f, "# cudaGetErrorName and cudaGetErrorString over 0..%d\n",
            PB_MAXE);
    for (int i = 0; i <= PB_MAXE; i++) {
        const char *a = nm(i), *b = st(i);

        if (a == NULL) continue;
        if (strcmp(a, "cudaErrorUnknown") == 0 && i != 999) continue;
        fprintf(f, "err %d %s | %s\n", i, a, b ? b : "");
        n++;
    }
    return n;
}

/* ---- Where the fields of cudaDeviceProp sit ---- */

static void pfld(HMODULE h, FILE *f, pb_at_t at)
{
    pb_mi_t mi = (pb_mi_t)pick(h, "cudaMemGetInfo");
    size_t  fr = 0u, tot = 0u;

    if (mi != NULL) (void)mi(&fr, &tot);
    for (int i = 0; i < FLD_N; i++) {
        uint64_t got = 0u;
        int64_t  wnt;
        int      v = 0;

        memcpy(&got, P0 + FLD[i].off, FLD[i].w);
        if (FLD[i].attr == 0) wnt = (int64_t)tot;
        else if (at(&v, FLD[i].attr, 0) == 0) wnt = v;
        else continue;
        fprintf(f, "field %-22s off %3u width %u attr %3d is %lld want %lld %s\n",
                FLD[i].nm, FLD[i].off, FLD[i].w, FLD[i].attr,
                (long long)got, (long long)wnt,
                ((int64_t)got == wnt) ? "agree" : "DISAGREE");
    }
}

static int props(HMODULE h, FILE *f)
{
    pb_pr_t pr = (pb_pr_t)pick(h, "cudaGetDeviceProperties_v2");
    pb_at_t at = (pb_at_t)pick(h, "cudaDeviceGetAttribute");
    pb_cn_t cn = (pb_cn_t)pick(h, "cudaGetDeviceCount");
    int     nd = 0, hits = 0;
    unsigned end = 0u;

    if (pr == NULL || at == NULL || cn == NULL) return 0;
    if (cn(&nd) != 0 || nd < 1) { fprintf(f, "# no device\n"); return 0; }

    memset(P0, 0xAA, sizeof P0);
    memset(P1, 0x55, sizeof P1);
    if (pr(P0, 0) != 0 || pr(P1, 0) != 0) return 0;

    for (unsigned i = 0; i < PB_PROP; i++)
        if (P0[i] == P1[i]) end = i + 1u;
    fprintf(f, "propsize %u\n", end);
    fprintf(f, "name %s\n", (const char *)P0);

    for (int a = 1; a < PB_MAXA; a++) {
        int v = 0, seen = -1, many = 0;

        if (at(&v, a, 0) != 0) continue;
        for (unsigned o = 0; o + 4u <= PB_PROP; o += 4u) {
            int w;

            memcpy(&w, P0 + o, sizeof w);
            if (w != v) continue;
            if (seen < 0) seen = (int)o; else many++;
        }
        fprintf(f, "attr %d value %d offsets %d first %d\n",
                a, v, many + (seen >= 0), seen);
        hits++;
    }
    pfld(h, f, at);
    return hits;
}

/* ---- The runtime enum against the driver enum ---- */

static int enums(HMODULE h, FILE *f)
{
    HMODULE  d = LoadLibraryA("C:/Windows/System32/nvcuda.dll");
    pb_at_t  ra = (pb_at_t)pick(h, "cudaDeviceGetAttribute");
    pb_ini_t in;
    pb_dg_t  dg;
    pb_at_t  da;
    int      dev = 0, same = 0, diff = 0;

    if (d == NULL || ra == NULL) return 0;
    in = (pb_ini_t)pick(d, "cuInit");
    dg = (pb_dg_t)pick(d, "cuDeviceGet");
    da = (pb_at_t)pick(d, "cuDeviceGetAttribute");
    if (in == NULL || dg == NULL || da == NULL) return 0;
    if (in(0u) != 0 || dg(&dev, 0) != 0) return 0;

    for (int a = 1; a < PB_MAXA; a++) {
        int r = 0, v = 0;

        if (ra(&r, a, 0) != 0 || da(&v, a, dev) != 0) continue;
        if (r == v) same++;
        else { diff++; fprintf(f, "enum %d runtime %d driver %d DISAGREE\n",
                               a, r, v); }
    }
    fprintf(f, "enums %d agree %d disagree\n", same, diff);
    return same;
}

/* ---- Which cudaMemcpyKind is which ---- */

static void kinds(HMODULE h, FILE *f)
{
    pb_ml_t ml = (pb_ml_t)pick(h, "cudaMalloc");
    pb_cp_t cp = (pb_cp_t)pick(h, "cudaMemcpy");
    pb_sc_t sc = (pb_sc_t)pick(h, "cudaStreamCreateWithFlags");
    pb_si_t si = (pb_si_t)pick(h, "cudaStreamIsCapturing");
    pb_sd_t sd = (pb_sd_t)pick(h, "cudaStreamDestroy");
    void   *dv = NULL, *st = NULL;
    int     cap = -1;

    if (ml == NULL || cp == NULL || ml(&dv, PB_COPY) != 0) return;
    for (int k = 0; k < 6; k++)
        fprintf(f, "kind %d h2h %d h2d %d d2h %d\n", k,
                cp(HB, HB, PB_COPY, k), cp(dv, HB, PB_COPY, k),
                cp(HB, dv, PB_COPY, k));
    if (sc == NULL || si == NULL || sc(&st, 0u) != 0) return;
    (void)si(st, &cap);
    fprintf(f, "capture idle %d\n", cap);
    if (sd != NULL) (void)sd(st);
}

/* ---- The container the kernels arrive in ---- */

static int fatb(FILE *f)
{
    FILE          *g = (GGML != NULL) ? fopen(GGML, "rb") : NULL;
    unsigned char *b;
    long           n = 0, at = -1;
    int            k = 0;

    if (g == NULL) return 0;
    b = (unsigned char *)malloc(0x1000000u);
    if (b == NULL) { fclose(g); return 0; }
    n = (long)fread(b, 1u, 0x1000000u, g);
    fclose(g);
    for (long i = 0; i + 4 <= n; i++)
        if (b[i] == 0x50u && b[i+1] == 0xedu && b[i+2] == 0x55u
            && b[i+3] == 0xbau) { at = i; break; }
    if (at < 0) { free(b); return 0; }

    fprintf(f, "# %s\n", GGML);
    fprintf(f, "magic %02x%02x%02x%02x hdrsize %u fatsize %u\n",
            b[at+3], b[at+2], b[at+1], b[at],
            (unsigned)(b[at+6] | (b[at+7] << 8)),
            (unsigned)(b[at+8] | (b[at+9] << 8) | (b[at+10] << 16)));
    for (long p = at + 16; k < PB_FATN && p + 64 <= n; k++) {
        unsigned kind = (unsigned)(b[p] | (b[p+1] << 8));
        unsigned eh   = (unsigned)(b[p+4] | (b[p+5] << 8) | (b[p+6] << 16));
        unsigned pad  = (unsigned)(b[p+8] | (b[p+9] << 8) | (b[p+10] << 16));
        unsigned csz  = (unsigned)(b[p+16] | (b[p+17] << 8) | (b[p+18] << 16));
        unsigned dsz  = (unsigned)(b[p+56] | (b[p+57] << 8) | (b[p+58] << 16));
        unsigned mn   = (unsigned)(b[p+24] | (b[p+25] << 8));
        unsigned mj   = (unsigned)(b[p+26] | (b[p+27] << 8));
        unsigned ar   = (unsigned)(b[p+28] | (b[p+29] << 8));
        const unsigned char *q = b + p + eh;

        if (eh < 64u || p + (long)eh + (long)pad > n) break;
        fprintf(f, "entry %d kind %u ehdr %u padded %u csize %u dsize %u "
                   "ver %u.%u sm_%u first %02x%02x%02x%02x %s\n",
                k, kind, eh, pad, csz, dsz, mj, mn, ar,
                q[3], q[2], q[1], q[0],
                (q[0] == 0x28u && q[1] == 0xb5u && q[2] == 0x2fu
                 && q[3] == 0xfdu) ? "zstd" : "plain");
        p += (long)eh + (long)pad;
    }
    free(b);
    return k;
}

/* ---- What cudaFuncAttributes holds ---- */

static void put16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v & 0xffu);
    p[1] = (unsigned char)((v >> 8) & 0xffu);
}

static void put32(unsigned char *p, unsigned v)
{
    put16(p, v & 0xffffu);
    put16(p + 2, (v >> 16) & 0xffffu);
}

static unsigned fwrap(void)
{
    unsigned n = (unsigned)sizeof FPTX - 1u, pad = (n + 8u) & ~7u;

    if (pad + 96u > sizeof FATB) return 0u;
    memset(FATB, 0, sizeof FATB);
    put32(FATB, 0xba55ed50u);
    put16(FATB + 4, 1u);
    put16(FATB + 6, 16u);
    put32(FATB + 8, 80u + pad);

    put16(FATB + 16, 1u);
    put16(FATB + 18, 0x0101u);
    put32(FATB + 20, 80u);
    put32(FATB + 24, pad);
    put32(FATB + 32, n);
    put32(FATB + 36, 0x40u);
    put16(FATB + 42, 8u);
    put32(FATB + 44, 89u);
    put32(FATB + 56, 0x41u);
    put32(FATB + 80, 0x48u);

    memcpy(FATB + 96, FPTX, n);
    return 96u + pad;
}

static int fone(FILE *f, pb_fa_t fa, pb_ga_t ga, void *fn, int k)
{
    unsigned end = 0u;
    int      hits = 0;

    memset(F0, 0xAA, sizeof F0);
    memset(F1, 0x55, sizeof F1);
    if (fa(F0, &FSTB[k]) != 0 || fa(F1, &FSTB[k]) != 0) {
        fprintf(f, "func %s refused\n", FNM[k]);
        return 0;
    }
    for (unsigned i = 0; i < PB_FUNC; i++)
        if (F0[i] == F1[i]) end = i + 1u;
    fprintf(f, "func %s size %u\n", FNM[k], end);
    for (unsigned o = 0; o + 4u <= end; o += 4u) {
        int w;

        memcpy(&w, F0 + o, sizeof w);
        fprintf(f, "func %s word %u is %d\n", FNM[k], o, w);
    }
    for (int a = 0; a < PB_MAXF && fn != NULL && ga != NULL; a++) {
        int v = 0, seen = -1, many = 0;

        if (ga(&v, a, fn) != 0) continue;
        for (unsigned o = 0; o + 4u <= end; o += 4u) {
            int w;

            memcpy(&w, F0 + o, sizeof w);
            if (w != v) continue;
            if (seen < 0) seen = (int)o; else many++;
        }
        fprintf(f, "func %s attr %d value %d offsets %d first %d\n",
                FNM[k], a, v, many + (seen >= 0), seen);
        hits++;
    }
    return hits;
}

static int funcs(HMODULE h, FILE *f)
{
    struct { int magic; int version; const void *data; void *filename; } w;
    HMODULE  d  = LoadLibraryA("C:/Windows/System32/nvcuda.dll");
    pb_rb_t  rb = (pb_rb_t)pick(h, "__cudaRegisterFatBinary");
    pb_re_t  re = (pb_re_t)pick(h, "__cudaRegisterFatBinaryEnd");
    pb_rf_t  rf = (pb_rf_t)pick(h, "__cudaRegisterFunction");
    pb_re_t  ub = (pb_re_t)pick(h, "__cudaUnregisterFatBinary");
    pb_fa_t  fa = (pb_fa_t)pick(h, "cudaFuncGetAttributes");
    pb_md_t  md = (d != NULL) ? (pb_md_t)pick(d, "cuModuleLoadData") : NULL;
    pb_mf_t  mf = (d != NULL) ? (pb_mf_t)pick(d, "cuModuleGetFunction") : NULL;
    pb_ga_t  ga = (d != NULL) ? (pb_ga_t)pick(d, "cuFuncGetAttribute") : NULL;
    void   **hd;
    void    *mod = NULL;
    int      hits = 0, r = -1;

    if (rb == NULL || re == NULL || rf == NULL || ub == NULL || fa == NULL)
        return 0;
    if (fwrap() == 0u) return 0;
    w.magic = 0x466243b1; w.version = 1; w.data = FATB; w.filename = NULL;
    hd = rb(&w);
    if (hd == NULL) { fprintf(f, "# the fatbin was refused\n"); return 0; }
    for (int k = 0; k < PB_KRN; k++)
        rf(hd, &FSTB[k], FNM[k], FNM[k], -1, NULL, NULL, NULL, NULL, NULL);
    re(hd);

    fprintf(f, "# cudaFuncGetAttributes against cuFuncGetAttribute over 0..%d\n",
            PB_MAXF - 1);
    if (md != NULL && mf != NULL) r = md(&mod, FPTX);
    if (r != 0) fprintf(f, "# the driver would not load the module, %d\n", r);
    for (int k = 0; k < PB_KRN; k++) {
        void *fn = NULL;

        if (r == 0 && mf(&fn, mod, FNM[k]) != 0) fn = NULL;
        hits += fone(f, fa, ga, fn, k);
    }
    ub(hd);
    return hits;
}

int main(int argc, char **argv)
{
    HMODULE h;
    FILE   *fe, *fp, *ff, *fu;
    int     ne, np, nf, nu;

    DLL  = (argc > 1) ? argv[1] : getenv("LT_CUDART");
    GGML = getenv("LT_GGML");
    if (DLL == NULL) {
        fprintf(stderr, "crtprb: set LT_CUDART to the installed cudart64_12.dll,"
                        " or name it on the command line\n");
        return 2;
    }
    h = LoadLibraryA(DLL);
    if (h == NULL) { fprintf(stderr, "crtprb: cannot load %s\n", DLL); return 2; }

    (void)CreateDirectoryA("obj", NULL);
    (void)CreateDirectoryA("obj/crt", NULL);
    fe = fopen("obj/crt/err.jrnl", "w");
    fp = fopen("obj/crt/prop.jrnl", "w");
    ff = fopen("obj/crt/fatbin.jrnl", "w");
    fu = fopen("obj/crt/func.jrnl", "w");
    if (fe == NULL || fp == NULL || ff == NULL || fu == NULL) {
        fprintf(stderr, "crtprb: cannot write obj/crt, mkdir it first\n");
        return 3;
    }
    fprintf(fe, "# %s\n", DLL);
    fprintf(fp, "# %s\n", DLL);
    ne = errs(h, fe);
    np = props(h, fp);
    (void)enums(h, fp);
    kinds(h, fp);
    nf = fatb(ff);
    fprintf(fu, "# %s\n", DLL);
    nu = funcs(h, fu);
    fclose(fe); fclose(fp); fclose(ff); fclose(fu);
    printf("crtprb: %d error numbers, %d attributes, %d fatbin entries, "
           "%d function attributes\n", ne, np, nf, nu);
    return 0;
}
