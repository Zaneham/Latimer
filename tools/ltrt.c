/*
 * ltrt.c — a cubin, lowered and emitted back out, against the original.
 *
 *   ltrt kernel.cubin ...      lower to IR, emit SASS, run both, compare
 *   ltrt -l kernel.cubin ...   the original's own code in our container
 *   ltrt -v kernel.cubin ...   a line per kernel
 *   ltrt -n kernel.cubin ...   no card, refusals only
 *
 * A refusal is a to-do. A disagreement is a bug. Bugs are bad (kinda).
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_sass.h"
#include "lt_nv.h"
#include "lt_why.h"
#include "lt_cfg.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>

#ifdef _WIN32
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

/* ---- Ceilings ---- */

#define RT_SCRAT    (256u * 1024u)
#define RT_HEAD     (64u * 1024u)
#define RT_MAX_BKT  256u
#define RT_MAX_PRM  1024u
#define RT_NLAY     4u

/* ---- Driver entry points ---- */

typedef int CUresult;
typedef unsigned long long CUdptr;
typedef void (*rt_void_t)(void);

typedef CUresult (*rt_init_t)(unsigned);
typedef CUresult (*rt_dev_t)(int *, int);
typedef CUresult (*rt_name_t)(char *, int, int);
typedef CUresult (*rt_ctx_t)(void **, unsigned, int);
typedef CUresult (*rt_dtor_t)(void *);
typedef CUresult (*rt_modl_t)(void **, const void *);
typedef CUresult (*rt_alloc_t)(CUdptr *, size_t);
typedef CUresult (*rt_func_t)(void **, void *, const char *);
typedef CUresult (*rt_h2d_t)(CUdptr, const void *, size_t);
typedef CUresult (*rt_d2h_t)(void *, CUdptr, size_t);
typedef CUresult (*rt_lnch_t)(void *, unsigned, unsigned, unsigned,
                              unsigned, unsigned, unsigned, unsigned,
                              void *, void **, void **);
typedef CUresult (*rt_sync_t)(void);
typedef CUresult (*rt_estr_t)(CUresult, const char **);

static rt_init_t  f_init;
static rt_dev_t   f_dev;
static rt_name_t  f_name;
static rt_ctx_t   f_ctx;
static rt_dtor_t  f_ctxd;
static rt_modl_t  f_modl;
static rt_dtor_t  f_umod;
static rt_func_t  f_func;
static rt_alloc_t f_alloc;
static rt_h2d_t   f_h2d;
static rt_d2h_t   f_d2h;
static rt_lnch_t  f_lnch;
static rt_sync_t  f_sync;
static rt_estr_t  f_estr;

/* ---- State ---- */

typedef enum {
    RT_NOKD = 0,
    RT_FE,
    RT_BE,
    RT_PACK,
    RT_BUILT,
    RT_COUNT
} stage_t;

typedef enum {
    RT_AGREE = 0,
    RT_QUIET,
    RT_DIFF,
    RT_FAULT,
    RT_NOLD,
    RT_WOBB,
    RT_OCOUNT
} out_t;

typedef struct {
    uint32_t    lay;
    uint16_t    code;
    const char *what;
    uint32_t    key;
    uint32_t    a;
    uint32_t    b;
    uint32_t    n;
} bkt_t;

static bkt_t    BKT[RT_MAX_BKT];
static uint32_t NBKT;

static uint8_t    IMG[LT_MAX_IMG];
static uint8_t    CUB[LT_MAX_NVIMG];
static uint8_t    SEED[RT_SCRAT];
static uint8_t    GOT1[RT_SCRAT];
static uint8_t    GOT2[RT_SCRAT];
static uint8_t    PBLK[RT_MAX_PRM];
static uint8_t    CBLK[8];

static lt_img_t   M;
static lt_skd_t   KD;
static lt_kprm_t  PR;
static uint32_t   PLEN;
static lt_blk_t   B;
static lt_vmap_t  VM;
static lt_slw_t   S;
static lt_nmod_t  NM;

static void      *CTX;
static CUdptr     DSCR, DPRM;
static int        DEV;

static uint32_t NFILE, NBADF, NKERN, NIMG, NST[RT_COUNT], NOUT[RT_OCOUNT];
static int      VERB, LIFT, NOCARD;
static char    *ARGV0;

static const char *const LAY[RT_NLAY] = {
    "descriptor", "front end", "back end", "container"
};

static const char *const OUTN[RT_OCOUNT] = {
    "agreed", "agreed, but neither wrote anything", "DISAGREED",
    "faulted on the card", "the original would not run", "not repeatable"
};

#ifdef _WIN32
static const char QUOT[] = "\"";
#else
static const char QUOT[] = "";
#endif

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

static rt_void_t sym(void *lib, const char *n)
{
#ifdef _WIN32
    union { FARPROC p; rt_void_t f; } u;
    u.p = GetProcAddress((HMODULE)lib, n);
#else
    union { void *p; rt_void_t f; } u;
    u.p = dlsym(lib, n);
#endif
    return u.f;
}

static int hook(void *lib)
{
    f_init  = (rt_init_t) sym(lib, "cuInit");
    f_dev   = (rt_dev_t)  sym(lib, "cuDeviceGet");
    f_name  = (rt_name_t) sym(lib, "cuDeviceGetName");
    f_ctx   = (rt_ctx_t)  sym(lib, "cuCtxCreate_v2");
    f_ctxd  = (rt_dtor_t) sym(lib, "cuCtxDestroy_v2");
    f_modl  = (rt_modl_t) sym(lib, "cuModuleLoadData");
    f_umod  = (rt_dtor_t) sym(lib, "cuModuleUnload");
    f_func  = (rt_func_t) sym(lib, "cuModuleGetFunction");
    f_alloc = (rt_alloc_t)sym(lib, "cuMemAlloc_v2");
    f_h2d   = (rt_h2d_t)  sym(lib, "cuMemcpyHtoD_v2");
    f_d2h   = (rt_d2h_t)  sym(lib, "cuMemcpyDtoH_v2");
    f_lnch  = (rt_lnch_t) sym(lib, "cuLaunchKernel");
    f_sync  = (rt_sync_t) sym(lib, "cuCtxSynchronize");
    f_estr  = (rt_estr_t) sym(lib, "cuGetErrorString");

    return f_init && f_dev && f_ctx && f_ctxd && f_modl && f_umod && f_func
        && f_alloc && f_h2d && f_d2h && f_lnch && f_sync;
}

static const char *why(CUresult r)
{
    const char *s = NULL;

    if (f_estr != NULL && f_estr(r, &s) == 0 && s != NULL) return s;
    return "no description";
}

/* ---- The card ---- */

static int arena(void)
{
    if (f_alloc(&DSCR, RT_SCRAT) != 0) return 1;
    if (f_alloc(&DPRM, RT_MAX_PRM) != 0) return 1;
    return 0;
}

static int cardnm(int say)
{
    void *lib = drv();
    char  nm[256];

    if (lib == NULL || !hook(lib)) {
        fprintf(stderr, "ltrt: no driver here\n");
        return 1;
    }
    if (f_init(0u) != 0 || f_dev(&DEV, 0) != 0) {
        fprintf(stderr, "ltrt: no device\n");
        return 1;
    }
    nm[0] = '\0';
    if (say && f_name != NULL && f_name(nm, (int)sizeof nm, DEV) == 0)
        printf("ltrt: %s\n", nm);
    return 0;
}

static int cardup(void)
{
    if (cardnm(0) != 0) return 1;
    if (f_ctx(&CTX, 0u, DEV) != 0) return 1;
    return arena();
}

/* ---- What both sides are handed ---- */

static void seed(void)
{
    for (uint32_t k = 0; k < RT_SCRAT / 4u; k++) {
        uint32_t w = 0x3F800000u | (k & 0xFFFFu);

        memcpy(SEED + k * 4u, &w, 4u);
    }
}

static int pfill(void)
{
    uint32_t gap  = lt_kgap(&PR, RT_SCRAT - RT_HEAD);
    uint32_t used = 0u;

    memcpy(CBLK, &DPRM, 8u);
    if (gap == 0u) return 1;
    return lt_kfill(PBLK, (uint32_t)sizeof PBLK, &used, &PR,
                    (uint64_t)DSCR + RT_HEAD, gap) == LT_OK ? 0 : 1;
}

/* ---- One launch ---- */

static int launch(void *fn, void *blk, uint32_t sz, uint32_t sm)
{
    void  *xtra[5];
    size_t n = sz;

    xtra[0] = (void *)(uintptr_t)1u;
    xtra[1] = blk;
    xtra[2] = (void *)(uintptr_t)2u;
    xtra[3] = &n;
    xtra[4] = (void *)(uintptr_t)0u;
    return f_lnch(fn, 1u, 1u, 1u, 1u, 1u, 1u, sm, NULL, NULL, xtra);
}

static int runone(const uint8_t *img, const char *nm, void *blk, uint32_t sz,
                  uint32_t sm, uint8_t *got)
{
    void    *mod = NULL, *fn = NULL;
    CUresult r;

    if (f_modl(&mod, img) != 0) return -2;
    if (f_func(&fn, mod, nm) != 0) { f_umod(mod); return -2; }

    r = f_h2d(DSCR, SEED, RT_SCRAT);
    if (r == 0) r = f_h2d(DPRM, PBLK, sizeof PBLK);
    if (r == 0) r = launch(fn, blk, sz, sm);
    if (r == 0) r = f_sync();
    if (r == 0) r = f_d2h(got, DSCR, RT_SCRAT);
    f_umod(mod);

    if (r == 0) return 0;
    if (VERB) printf("        the card said %d, %s\n", r, why(r));
    return -1;
}

/* ---- Tally ---- */

static void tally(uint32_t lay, const lt_wrec_t *r)
{
    uint32_t key = (r->what == NULL) ? r->a : 0u;

    for (uint32_t k = 0; k < NBKT; k++) {
        if (BKT[k].lay != lay || BKT[k].code != r->code) continue;
        if (BKT[k].key != key) continue;
        if ((BKT[k].what == NULL) != (r->what == NULL)) continue;
        if (r->what != NULL && strcmp(BKT[k].what, r->what) != 0) continue;
        BKT[k].n++;
        return;
    }
    if (NBKT >= RT_MAX_BKT) return;

    BKT[NBKT].lay  = lay;
    BKT[NBKT].code = r->code;
    BKT[NBKT].what = r->what;
    BKT[NBKT].key  = key;
    BKT[NBKT].a    = r->a;
    BKT[NBKT].b    = r->b;
    BKT[NBKT].n    = 1u;
    NBKT++;
}

static void note(uint32_t lay)
{
    uint32_t n = lt_wn();

    for (uint32_t k = 0; k < n; k++) {
        const lt_wrec_t *r = lt_wat(k);

        if (r != NULL) tally(lay, r);
    }
    if (!VERB) return;
    if (n == 0u) { printf("  %s refused, no reason recorded\n", LAY[lay]); return; }
    for (uint32_t k = 0; k < n; k++) {
        const lt_wrec_t *r = lt_wat(k);

        if (r == NULL) continue;
        printf("  %s: W%03u %s %s\n", LAY[lay], r->code, lt_wname(r->code),
               r->what != NULL ? r->what : lt_wtext(r->code));
    }
}

/* ---- Lower it, emit it back ---- */

static int rdfile(const char *path)
{
    FILE *f = fopen(path, "rb");

    if (f == NULL) { fprintf(stderr, "ltrt: cannot read %s\n", path); return 1; }
    NIMG = (uint32_t)fread(IMG, 1u, sizeof IMG, f);
    if (NIMG == sizeof IMG && fgetc(f) != EOF) {
        fprintf(stderr, "ltrt: %s is over %u MB, raise LT_MAX_IMG\n",
                path, LT_MAX_IMG >> 20);
        fclose(f);
        return 1;
    }
    fclose(f);
    return NIMG == 0u ? 1 : 0;
}

static stage_t shape(const char *nm)
{
    lt_wclr();
    if (lt_skd(&KD, &M, nm, LT_NV_PBASE) != LT_OK) { note(0u); return RT_NOKD; }
    lt_wclr();
    if (lt_sshp(&PR, &M, nm, LT_NV_PBASE) != LT_OK) { note(0u); return RT_NOKD; }
    PLEN = PR.size;
    return RT_BUILT;
}

static stage_t build(const char *nm, uint32_t *len)
{
    lt_stgt_t sm;

    if (shape(nm) != RT_BUILT) return RT_NOKD;
    if (lt_stgt(&M, &sm) != LT_OK) { note(0u); return RT_NOKD; }

    lt_bini(&B);
    lt_vini(&VM);
    lt_slini(&S, &B, &VM, sm, &KD);
    lt_wclr();
    if (lt_slimg(&S, &M, nm) != LT_OK) {
        note(1u);
        return RT_FE;
    }

    lt_nini(&NM, nm, 1u);
    lt_wclr();
    if (lt_nemit(&NM, &B) != LT_OK) { note(2u); return RT_BE; }

    lt_wclr();
    if (lt_nvcub(CUB, (uint32_t)sizeof CUB, len, &NM.k, NM.code, NM.clen)
        != LT_OK) {
        note(3u);
        return RT_PACK;
    }
    return RT_BUILT;
}

static stage_t relift(const char *nm, uint32_t *len)
{
    lt_nvk_t k;
    uint32_t o = 0u;

    if (shape(nm) != RT_BUILT) return RT_NOKD;

    memset(&k, 0, sizeof k);
    k.name = nm;
    k.nreg = LT_MAX_NVREG;
    k.smem = KD.smem;

    lt_wclr();
    if (PR.n > LT_MAX_NVPRM) {
        lt_wput(LT_W_PRMFULL, LT_EFULL, nm, 0u, PR.n, LT_MAX_NVPRM);
        note(3u);
        return RT_PACK;
    }
    for (uint32_t i = 0; i < PR.n; i++) {
        uint32_t w = PR.a[i].siz;

        if (w == 0u || w > 8u || (w & (w - 1u)) != 0u) w = 0u;
        else o = (o + w - 1u) & ~(w - 1u);
        if (w == 0u || o != PR.a[i].off) {
            lt_wput(LT_W_PRMOVER, LT_EBAD, nm, i, PR.a[i].off, o);
            note(3u);
            return RT_PACK;
        }
        k.psz[k.np++] = (uint8_t)w;
        o += w;
    }
    PLEN = o;
    if (lt_nvcub(CUB, (uint32_t)sizeof CUB, len, &k, M.data + KD.code,
                 KD.size) != LT_OK) {
        note(3u);
        return RT_PACK;
    }
    return RT_BUILT;
}

/* ---- Run both, compare ---- */

static uint32_t diffat(const uint8_t *a, const uint8_t *b)
{
    for (uint32_t k = 0; k < RT_SCRAT; k++)
        if (a[k] != b[k]) return k;
    return RT_SCRAT;
}

static void differ(const char *path, const char *nm, uint32_t at)
{
    uint32_t w = at & ~3u;
    uint32_t x = 0, y = 0;

    memcpy(&x, GOT1 + w, 4u);
    memcpy(&y, GOT2 + w, 4u);
    printf("\nltrt: DISAGREED  %s  %s\n", path, nm);
    printf("      byte %+d from the pointer, original %08X, round trip %08X\n",
           (int)w - (int)RT_HEAD, x, y);
}

static out_t judge(const char *path, const char *nm, uint32_t csz)
{
    uint32_t at;

    if (pfill() != 0) return RT_NOLD;
    if (runone(IMG, nm, PBLK, PR.size, KD.smem, GOT1) != 0) return RT_NOLD;
    if (runone(IMG, nm, PBLK, PR.size, KD.smem, GOT2) != 0
        || memcmp(GOT1, GOT2, RT_SCRAT) != 0) return RT_WOBB;
    if (runone(CUB, nm, LIFT ? PBLK : CBLK, LIFT ? csz : 8u, KD.smem,
               GOT2) != 0) return RT_FAULT;

    at = diffat(GOT1, GOT2);
    if (at != RT_SCRAT) { differ(path, nm, at); return RT_DIFF; }
    return diffat(SEED, GOT1) == RT_SCRAT ? RT_QUIET : RT_AGREE;
}

/* ---- One kernel ---- */

static void spawn(const char *path, uint32_t k)
{
    char cmd[1024];
    int  r, n;

    n = snprintf(cmd, sizeof cmd, "%s\"%s\" -1 %s%s\"%s\" %u%s", QUOT, ARGV0,
                 LIFT ? "-l " : "", VERB ? "-v " : "", path, k, QUOT);
    if (n <= 0 || (size_t)n >= sizeof cmd) { NOUT[RT_FAULT]++; return; }

    fflush(stdout);
    r = system(cmd);
#ifndef _WIN32
    r = (r >= 0 && (r & 0x7F) == 0) ? ((r >> 8) & 0xFF) : -1;
#endif
    if (r >= 0 && r < (int)RT_OCOUNT) NOUT[r]++;
    else                              NOUT[RT_FAULT]++;
    if (VERB && r >= 0 && r < (int)RT_OCOUNT) printf("  %s\n", OUTN[r]);
}

static void kernel(const char *path, uint32_t k, const char *nm)
{
    uint32_t len = 0;
    stage_t  st;

    NKERN++;
    if (VERB) printf("%s  %s\n", path, nm);

    st = LIFT ? relift(nm, &len) : build(nm, &len);
    NST[st]++;
    if (st != RT_BUILT) return;
    if (VERB)
        printf("  round tripped, %u bytes of SASS, %u parameters in %u bytes\n",
               LIFT ? KD.size : NM.clen, PR.n, PR.size);
    if (!NOCARD) spawn(path, k);
}

/* ---- One file ---- */

static void file1(const char *path)
{
    if (rdfile(path) != 0) return;

    lt_wclr();
    if (lt_load(&M, IMG, NIMG) != LT_OK) {
        note(0u);
        NBADF++;
        return;
    }
    NFILE++;
    for (uint32_t k = 0; k < lt_snkr(&M); k++) {
        const char *nm = lt_sknm(&M, k);

        if (nm != NULL) kernel(path, k, nm);
    }
}

/* ---- Report ---- */

static void reasons(uint32_t lay)
{
    uint32_t any = 0;

    for (;;) {
        uint32_t best = 0u, at = RT_MAX_BKT;

        for (uint32_t k = 0; k < NBKT; k++)
            if (BKT[k].lay == lay && BKT[k].n > best) { best = BKT[k].n; at = k; }
        if (at == RT_MAX_BKT) break;
        if (any++ == 0u) printf("\n%s\n%6s  %-4s %-9s %s\n", LAY[lay],
                                "count", "code", "name", "what");

        printf("%6u  W%03u %-9s ", BKT[at].n, BKT[at].code,
               lt_wname(BKT[at].code));
        if (BKT[at].what != NULL) printf("%s", BKT[at].what);
        else                      printf("%#x", BKT[at].a);
        if (BKT[at].b != 0u) printf("  (got %u wanted %u)", BKT[at].a, BKT[at].b);
        printf("\n");
        BKT[at].n = 0u;
    }
}

static void report(void)
{
    printf("\nltrt: %u files (%u would not load), %u kernels\n",
           NFILE, NBADF, NKERN);
    printf("ltrt: %u round tripped, %u refused by the front end, "
           "%u by the back end\n",
           NST[RT_BUILT], NST[RT_FE], NST[RT_BE]);
    printf("ltrt: %u refused by the container, %u had no descriptor\n",
           NST[RT_PACK], NST[RT_NOKD]);
    for (uint32_t lay = 0; lay < RT_NLAY; lay++) reasons(lay);
    if (NOCARD) return;
    printf("\non the card\n");
    for (uint32_t o = 0; o < RT_OCOUNT; o++)
        printf("%6u  %s\n", NOUT[o], OUTN[o]);
    if (NOUT[RT_DIFF] != 0u)
        printf("ltrt: a disagreement is a bug in the front end or the "
               "back end\n");
}

/* ---- One kernel, in a process of its own ---- */

static int child(const char *path, const char *idx)
{
    uint32_t k = (uint32_t)strtoul(idx, NULL, 0);
    uint32_t len = 0;
    stage_t  st;

    if (rdfile(path) != 0 || lt_load(&M, IMG, NIMG) != LT_OK) return RT_NOLD;
    if (k >= lt_snkr(&M) || lt_sknm(&M, k) == NULL) return RT_NOLD;

    st = LIFT ? relift(lt_sknm(&M, k), &len) : build(lt_sknm(&M, k), &len);
    if (st != RT_BUILT) return RT_NOLD;
    if (cardup() != 0) return RT_NOLD;
    return (int)judge(path, lt_sknm(&M, k), PLEN);
}

int main(int argc, char **argv)
{
    int k = 1, one = 0;

    if (lt_cfini() != LT_OK) { lt_wdump(stderr); return 2; }
    ARGV0 = argv[0];
    while (k < argc && argv[k][0] == '-' && argv[k][1] != '\0') {
        if (strcmp(argv[k], "-v") == 0)      VERB = 1;
        else if (strcmp(argv[k], "-l") == 0) LIFT = 1;
        else if (strcmp(argv[k], "-n") == 0) NOCARD = 1;
        else if (strcmp(argv[k], "-1") == 0) one = 1;
        else { fprintf(stderr, "ltrt: no such option %s\n", argv[k]); return 2; }
        k++;
    }
    seed();
    if (one) {
        if (k + 2 > argc) return (int)RT_NOLD;
        return child(argv[k], argv[k + 1]);
    }
    if (k >= argc) {
        fprintf(stderr, "usage: ltrt [-v] [-l] [-n] kernel.cubin ...\n");
        return 2;
    }
    if (!NOCARD && cardnm(1) != 0) return 1;

    for (; k < argc; k++) file1(argv[k]);
    report();
    return NOUT[RT_DIFF] != 0u ? 1 : 0;
}
