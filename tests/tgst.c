/*
 * tgst.c — every guest, every host.
 *
 * One kernel in three guest binaries against five host back ends.
 * tests/gst.want records what became of each of the fifteen cells, and
 * gst12 fails when one of them changes state.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_sass.h"
#include "lt_nv.h"
#include "lt_ptx.h"
#include "lt_gcn.h"
#include "lt_x86.h"
#include "lt_sve.h"
#include "lt_amd.h"
#include "lt_spv.h"
#include "lt_vk.h"
#include "lt_why.h"
#include "lt_xlat.h"
#include <string.h>
#include <math.h>

#ifdef _WIN32
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

/* ---- The fifteen cells ---- */

#define GG_SASS 0u
#define GG_PTX  1u
#define GG_GCN  2u
#define GG_N    3u

#define GH_X86  0u
#define GH_A64  1u
#define GH_AMD  2u
#define GH_SPV  3u
#define GH_NV   4u
#define GH_N    5u

#define GT_LANE 8u
#define GT_GRID 2u
#define GT_N    16u
#define GT_PSZ  32u
#define GT_SW   16u

static const char *const GNM[GG_N] = { "sass", "ptx", "gcn" };
static const uint32_t    GNP[GG_N] = { 1u, 5u, 1u };

/* ---- Driver entry points ---- */

typedef int CUresult;
typedef unsigned long long CUdptr;
typedef void (*gvoid_t)(void);

typedef CUresult (*ginit_t)(unsigned);
typedef CUresult (*gdev_t)(int *, int);
typedef CUresult (*gctx_t)(void **, unsigned, int);
typedef CUresult (*gmodl_t)(void **, const void *);
typedef CUresult (*gfunc_t)(void **, void *, const char *);
typedef CUresult (*galoc_t)(CUdptr *, size_t);
typedef CUresult (*gh2d_t)(CUdptr, const void *, size_t);
typedef CUresult (*gd2h_t)(void *, CUdptr, size_t);
typedef CUresult (*glnch_t)(void *, unsigned, unsigned, unsigned, unsigned,
                            unsigned, unsigned, unsigned, void *, void **,
                            void **);
typedef CUresult (*gsync_t)(void);

static ginit_t f_init;
static gdev_t  f_dev;
static gctx_t  f_ctx;
static gmodl_t f_modl;
static gfunc_t f_func;
static galoc_t f_aloc;
static gh2d_t  f_h2d;
static gd2h_t  f_d2h;
static glnch_t f_lnch;
static gsync_t f_sync;

/* ---- State ---- */

static uint8_t   IMG[65536];
static char      TXT[65536];
static uint8_t   CUB[LT_MAX_NVIMG];

static lt_img_t  M;
static lt_skd_t  KD;
static lt_blk_t  B;
static lt_vmap_t VM;
static lt_slw_t  SL;
static lt_pmod_t PM;
static lt_glow_t GW;

static lt_xmod_t X;
static lt_smod_t SM;
static lt_amod_t AM;
static lt_kmod_t KM;
static lt_nmod_t NM;
static lt_img_t  RM;

static lt_vk_t   V;
static lt_lnch_t LN;
static lt_vbuf_t BF[LT_MAX_VBUF];

static float    GA[GT_N], GB[GT_N], GC[GT_N], REF[GT_N];
static uint8_t  PBLK[GT_PSZ];
static uint64_t KARG[5];

static int VKUP, NVUP;

/* ---- Inputs ---- */

static float pat(uint32_t k)
{
    union { uint32_t u; float f; } c;

    c.u = 0x3F800000u | k;
    return c.f;
}

static void seed(void)
{
    uint64_t z = 0u;
    uint32_t u;

    for (uint32_t k = 0; k < GT_N; k++) {
        GA[k]  = pat(k);
        GB[k]  = pat(k + 64u);
        GC[k]  = -1.0f;
        REF[k] = GA[k] + GB[k];
    }
    memcpy(PBLK, &z, 8u);
    memcpy(PBLK + 8u, &z, 8u);
    memcpy(PBLK + 16u, &z, 8u);
    u = GT_N;    memcpy(PBLK + 24u, &u, 4u);
    u = GT_LANE; memcpy(PBLK + 28u, &u, 4u);
    KARG[0] = 0u;
    KARG[1] = 0u;
    KARG[2] = 0u;
    KARG[3] = GT_N;
    KARG[4] = GT_LANE;
}

static int agreed(void)
{
    int bad = 0;

    for (uint32_t k = 0; k < GT_N; k++) {
        if (GC[k] == REF[k]) continue;
        printf("  lane %u: %g, wanted %g\n", k, (double)GC[k], (double)REF[k]);
        bad++;
    }
    return bad == 0;
}

/* ---- The three guests ---- */

static uint32_t rdbin(const char *path, void *dst, uint32_t max)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) return 0u;
    n = fread(dst, 1u, max, f);
    (void)fclose(f);
    return (uint32_t)n;
}

static lt_res_t lowsass(lt_blk_t *b)
{
    uint32_t n = rdbin("tests/kernels/tri_vadd.cubin", IMG, sizeof IMG);

    if (n == 0u) return LT_ETRUNC;
    if (lt_load(&M, IMG, n) != LT_OK) return LT_EBAD;
    if (lt_skd(&KD, &M, "vector_add", LT_NV_PBASE) != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    lt_slini(&SL, b, &VM, LT_S_SM89, &KD);
    return lt_slkrn(&SL, M.data + KD.code, KD.size);
}

static lt_res_t lowptx(lt_blk_t *b)
{
    lt_plex_t lx;
    lt_pel_t  e;
    uint32_t  n = rdbin("tests/kernels/tri_vadd.ptx", TXT, sizeof TXT - 1u);

    if (n == 0u) return LT_ETRUNC;
    TXT[n] = '\0';
    if (lt_pmod(&PM, TXT, n) != LT_OK) return LT_EBAD;
    if (PM.nfn != 1u || PM.fns[0].nparam != 5u) return LT_EBAD;
    if (lt_pseek(&PM, 0u, &lx) != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    for (uint32_t k = 0; k < LT_MAX_BINS; k++) {
        lt_res_t r = lt_pel(&lx, &e);

        if (r != LT_OK) return r;
        if (e.kind == LT_PE_END) break;
        r = lt_pemit(b, &VM, &PM.fns[0], &e);
        if (r != LT_OK) return r;
    }
    return lt_bfix(b);
}

static lt_res_t lowgcn(lt_blk_t *b)
{
    lt_gkd_t kd;
    uint32_t n = rdbin("tests/kernels/tri_vadd.hsaco", IMG, sizeof IMG);

    if (n == 0u) return LT_ETRUNC;
    if (lt_load(&M, IMG, n) != LT_OK) return LT_EBAD;
    if (lt_gtgt(M.eflags) != LT_G_GFX1100) return LT_EISA;
    if (lt_gkd(&kd, &M, "vector_add") != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    lt_glini(&GW, b, &VM, LT_G_GFX1100);
    return lt_gkern(&GW, IMG + kd.code, kd.size, &kd);
}

static lt_res_t lower(lt_blk_t *b, uint32_t g)
{
    switch (g) {
    case GG_SASS: return lowsass(b);
    case GG_PTX:  return lowptx(b);
    default:      return lowgcn(b);
    }
}

/* ---- The five hosts, emitting ---- */

static lt_res_t emamd1(const lt_blk_t *b, lt_gtgt_t t)
{
    lt_res_t r;

    lt_aini(&AM, t);
    r = lt_aemit(&AM, b);
    if (r != LT_OK) return r;
    if (AM.nerr != 0u || AM.clen == 0u) return LT_EBAD;
    r = lt_ahsa(&AM, "vector_add");
    if (r != LT_OK) return r;
    if (lt_load(&RM, AM.obj, AM.olen) != LT_OK) return LT_EBAD;
    if (RM.isa != LT_ISA_GCN) return LT_EISA;
    if (lt_gtgt(RM.eflags) != t) return LT_EISA;
    return lt_sect(&RM, ".text") != NULL ? LT_OK : LT_EBAD;
}

static lt_res_t emamd(const lt_blk_t *b)
{
    return emamd1(b, LT_G_GFX1100);
}

static lt_res_t emspv(const lt_blk_t *b)
{
    uint32_t lsz[3];
    lt_res_t r;

    lsz[0] = GT_LANE;
    lsz[1] = 1u;
    lsz[2] = 1u;
    lt_kini(&KM);
    r = lt_kemit(&KM, b, lsz);
    if (r != LT_OK) return r;
    if (KM.nerr != 0u || KM.nword <= 5u) return LT_EBAD;
    return KM.word[0] == 0x07230203u ? LT_OK : LT_EBAD;
}

static lt_res_t emnv(const lt_blk_t *b, const char *nm, uint32_t np,
                     uint32_t *len)
{
    lt_res_t r;

    lt_nini(&NM, nm, np);
    r = lt_nemit(&NM, b);
    if (r != LT_OK) return r;
    return lt_nvcub(CUB, (uint32_t)sizeof CUB, len, &NM.k, NM.code, NM.clen);
}

static lt_res_t emit1(const lt_blk_t *b, uint32_t h, uint32_t np)
{
    uint32_t len = 0u;

    switch (h) {
    case GH_X86: lt_xini(&X); return lt_xemit(&X, b);
    case GH_A64: lt_sini(&SM); return lt_semit(&SM, b);
    case GH_AMD: return emamd(b);
    case GH_SPV: return emspv(b);
    default:     return emnv(b, "vector_add", np, &len);
    }
}

/* ---- x86 ---- */

static void argset(uint32_t g, uint64_t a, uint64_t b, uint64_t c)
{
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = GT_LANE;
    LN.lsz[1] = 1u;
    LN.lsz[2] = 1u;
    LN.gsz[0] = GT_GRID;
    LN.gsz[1] = 1u;
    LN.gsz[2] = 1u;
    if (g == GG_PTX) {
        LN.arg[0] = a;
        LN.arg[1] = b;
        LN.arg[2] = c;
        LN.arg[3] = GT_N;
        LN.arg[4] = GT_LANE;
        return;
    }
    if (g == GG_SASS) {
        memcpy(PBLK, &a, 8u);
        memcpy(PBLK + 8u, &b, 8u);
        memcpy(PBLK + 16u, &c, 8u);
        LN.arg[0] = (uint64_t)(uintptr_t)PBLK;
        return;
    }
    KARG[0] = a;
    KARG[1] = b;
    KARG[2] = c;
    LN.arg[0] = (uint64_t)(uintptr_t)KARG;
}

static int runx86(uint32_t g)
{
    seed();
    argset(g, (uint64_t)(uintptr_t)GA, (uint64_t)(uintptr_t)GB,
           (uint64_t)(uintptr_t)GC);
    for (uint32_t k = 0; k < GT_GRID; k++) {
        LN.gid[0] = k;
        if (lt_xrun(&X, &LN) != LT_OK) return 0;
    }
    return agreed();
}

/* ---- SPIR-V through Vulkan ---- */

static void bset(uint32_t i, void *host, uint32_t size, int32_t arg,
                 int32_t into, uint32_t off)
{
    BF[i].host = host;
    BF[i].size = size;
    BF[i].arg  = arg;
    BF[i].into = into;
    BF[i].off  = off;
}

static uint32_t vbind(uint32_t g)
{
    if (g == GG_PTX) {
        bset(0u, GA, sizeof GA, 0, -1, 0u);
        bset(1u, GB, sizeof GB, 1, -1, 0u);
        bset(2u, GC, sizeof GC, 2, -1, 0u);
        LN.arg[3] = GT_N;
        LN.arg[4] = GT_LANE;
        return 3u;
    }
    if (g == GG_SASS) bset(0u, PBLK, sizeof PBLK, 0, -1, 0u);
    else              bset(0u, KARG, sizeof KARG, 0, -1, 0u);
    bset(1u, GA, sizeof GA, -1, 0, 0u);
    bset(2u, GB, sizeof GB, -1, 0, 8u);
    bset(3u, GC, sizeof GC, -1, 0, 16u);
    return 4u;
}

static int vkopen(void)
{
    if (VKUP != 0) return VKUP > 0;
    VKUP = (lt_vkini(&V) == LT_OK) ? 1 : -1;
    return VKUP > 0;
}

static int runspv(uint32_t g)
{
    uint32_t nb;

    seed();
    argset(g, 0u, 0u, 0u);
    nb = vbind(g);
    if (lt_vkrun(&V, &KM, &LN, BF, nb) != LT_OK) return 0;
    return agreed();
}

/* ---- NVIDIA on the card ---- */

static gvoid_t gsym(void *lib, const char *n)
{
#ifdef _WIN32
    union { FARPROC p; gvoid_t f; } u;
    u.p = GetProcAddress((HMODULE)lib, n);
#else
    union { void *p; gvoid_t f; } u;
    u.p = dlsym(lib, n);
#endif
    return u.f;
}

static void *gdrv(void)
{
#ifdef _WIN32
    return (void *)LoadLibraryA("C:\\Windows\\System32\\nvcuda.dll");
#else
    void *h = dlopen("/usr/lib/x86_64-linux-gnu/libcuda.so.1", RTLD_NOW);

    return h != NULL ? h : dlopen("libcuda.so.1", RTLD_NOW);
#endif
}

static int ghook(void)
{
    void *lib = gdrv();

    if (lib == NULL) return 0;
    f_init = (ginit_t) gsym(lib, "cuInit");
    f_dev  = (gdev_t)  gsym(lib, "cuDeviceGet");
    f_ctx  = (gctx_t)  gsym(lib, "cuCtxCreate_v2");
    f_modl = (gmodl_t) gsym(lib, "cuModuleLoadData");
    f_func = (gfunc_t) gsym(lib, "cuModuleGetFunction");
    f_aloc = (galoc_t) gsym(lib, "cuMemAlloc_v2");
    f_h2d  = (gh2d_t)  gsym(lib, "cuMemcpyHtoD_v2");
    f_d2h  = (gd2h_t)  gsym(lib, "cuMemcpyDtoH_v2");
    f_lnch = (glnch_t) gsym(lib, "cuLaunchKernel");
    f_sync = (gsync_t) gsym(lib, "cuCtxSynchronize");
    return f_init && f_dev && f_ctx && f_modl && f_func && f_aloc && f_h2d
        && f_d2h && f_lnch && f_sync;
}

static int nvopen(void)
{
    static void *ctx;
    int          dev = 0;

    if (NVUP != 0) return NVUP > 0;
    NVUP = -1;
    if (!ghook()) return 0;
    if (f_init(0u) != 0 || f_dev(&dev, 0) != 0) return 0;
    if (f_ctx(&ctx, 0u, dev) != 0) return 0;
    NVUP = 1;
    return 1;
}

static int nvpblk(uint32_t g, uint8_t *blk, size_t *sz, CUdptr a, CUdptr b,
                  CUdptr c, CUdptr k)
{
    uint64_t v;

    memset(blk, 0, 64u);
    if (g == GG_PTX) {
        v = a;       memcpy(blk, &v, 8u);
        v = b;       memcpy(blk + 8u, &v, 8u);
        v = c;       memcpy(blk + 16u, &v, 8u);
        v = GT_N;    memcpy(blk + 24u, &v, 8u);
        v = GT_LANE; memcpy(blk + 32u, &v, 8u);
        *sz = 40u;
        return 1;
    }
    if (g == GG_SASS) {
        memcpy(PBLK, &a, 8u);
        memcpy(PBLK + 8u, &b, 8u);
        memcpy(PBLK + 16u, &c, 8u);
        if (f_h2d(k, PBLK, sizeof PBLK) != 0) return 0;
    } else {
        KARG[0] = a;
        KARG[1] = b;
        KARG[2] = c;
        if (f_h2d(k, KARG, sizeof KARG) != 0) return 0;
    }
    v = k;
    memcpy(blk, &v, 8u);
    *sz = 8u;
    return 1;
}

static int nvlnch(void *fn, void *blk, size_t *sz)
{
    void *xtra[5];

    xtra[0] = (void *)(uintptr_t)1u;
    xtra[1] = blk;
    xtra[2] = (void *)(uintptr_t)2u;
    xtra[3] = sz;
    xtra[4] = (void *)(uintptr_t)0u;
    if (f_lnch(fn, GT_GRID, 1u, 1u, GT_LANE, 1u, 1u, NM.k.smem, NULL, NULL,
               xtra) != 0)
        return 0;
    return f_sync() == 0;
}

static int runnv(uint32_t g)
{
    CUdptr  da = 0, db = 0, dc = 0, dk = 0;
    void   *mod = NULL, *fn = NULL;
    uint8_t blk[64];
    size_t  sz = 0u;

    if (f_aloc(&da, sizeof GA) != 0 || f_aloc(&db, sizeof GB) != 0) return 0;
    if (f_aloc(&dc, sizeof GC) != 0 || f_aloc(&dk, 64u) != 0) return 0;
    if (f_h2d(da, GA, sizeof GA) != 0 || f_h2d(db, GB, sizeof GB) != 0)
        return 0;
    if (f_h2d(dc, GC, sizeof GC) != 0) return 0;
    if (f_modl(&mod, CUB) != 0) return 0;
    if (f_func(&fn, mod, "vector_add") != 0) return 0;
    if (!nvpblk(g, blk, &sz, da, db, dc, dk)) return 0;
    if (!nvlnch(fn, blk, &sz)) return 0;
    if (f_d2h(GC, dc, sizeof GC) != 0) return 0;
    return agreed();
}

/* ---- One cell ---- */

static int live(uint32_t h)
{
    switch (h) {
#if defined(__x86_64__) || defined(_M_X64)
    case GH_X86: return 1;
#else
    case GH_X86: return 0;
#endif
#if defined(__aarch64__)
    case GH_A64: return 1;
#else
    case GH_A64: return 0;
#endif
    case GH_AMD: return 0;
    case GH_SPV: return VKUP > 0;
    default:     return nvopen();
    }
}

static int run1(uint32_t g, uint32_t h)
{
    switch (h) {
    case GH_X86: return runx86(g);
    case GH_SPV: return runspv(g);
    case GH_NV:  seed(); return runnv(g);
    default:     return 0;
    }
}

static void wnm(char *out, uint32_t max, const char *pfx)
{
    const lt_wrec_t *r = lt_wat(0);

    (void)snprintf(out, max, "%s%s", pfx,
                   r != NULL ? lt_wname(r->code) : "none");
}

static void cell(char *out, uint32_t max, uint32_t g, uint32_t h)
{
    lt_wclr();
    if (lower(&B, g) != LT_OK) { wnm(out, max, "fe."); return; }
    lt_wclr();
    if (emit1(&B, h, GNP[g]) != LT_OK) { wnm(out, max, "be."); return; }
    if (!live(h)) { (void)snprintf(out, max, "emit"); return; }
    (void)snprintf(out, max, "%s", run1(g, h) ? "ran" : "wrong");
}

/* ---- The table against tests/gst.want ---- */

static char  WANT[4096];
static char  GOT[2048];
static char *WL[GG_N];
static char *GL[GG_N];

static uint32_t table(char *out, uint32_t max)
{
    char     s[GH_N][GT_SW];
    uint32_t n = 0u;

    for (uint32_t g = 0; g < GG_N; g++) {
        int w;

        for (uint32_t h = 0; h < GH_N; h++) cell(s[h], GT_SW, g, h);
        w = snprintf(out + n, max - n, "%-8s %-10s%-10s%-10s%-10s%s\n",
                     GNM[g], s[0], s[1], s[2], s[3], s[4]);
        if (w < 0 || (uint32_t)w >= max - n) return 0u;
        n += (uint32_t)w;
    }
    return n;
}

static uint32_t lines(char *t, char **v, uint32_t max)
{
    uint32_t n = 0u;
    char    *p = t;

    while (*p != '\0' && n < max) {
        char *e = strchr(p, '\n');
        char *z;

        if (e != NULL) *e = '\0';
        z = p + strlen(p);
        while (z > p && (z[-1] == ' ' || z[-1] == '\t' || z[-1] == '\r'))
            *--z = '\0';
        if (*p != '\0' && *p != '#') v[n++] = p;
        if (e == NULL) break;
        p = e + 1;
    }
    return n;
}

static void prwhy(void)
{
    uint32_t n = lt_wn();

    for (uint32_t k = 0; k < n; k++) {
        const lt_wrec_t *r = lt_wat(k);

        if (r == NULL) continue;
        printf("  W%03u %s %s\n", r->code, lt_wname(r->code),
               r->what != NULL ? r->what : lt_wtext(r->code));
    }
}

/* ---- The cells ---- */

#define NEEDX86() do { if (!live(GH_X86)) SKIP("not an x86-64 host"); } while (0)
#define NEEDVK()  do { if (!vkopen()) \
    SKIP("no Vulkan device with device addresses"); } while (0)
#define NEEDNV()  do { if (!nvopen()) \
    SKIP("no NVIDIA driver or device here"); } while (0)

static void gst01(void)
{
    for (uint32_t g = 0; g < GG_N; g++) {
        CHEQI(lower(&B, g), LT_OK);
        CHNE(B.nins, 0u);
        printf("  %-4s %u instructions, %u values\n", GNM[g], B.nins, B.nval);
    }
    PASS();
}
TH_REG("gst", 1, "one kernel in three guest binaries lowers", gst01)

static void onx86(uint32_t g)
{
    CHEQI(lower(&B, g), LT_OK);
    CHEQI(emit1(&B, GH_X86, GNP[g]), LT_OK);
    CHECK(runx86(g));
    PASS();
}

static void gst02(void) { NEEDX86(); onx86(GG_SASS); }
TH_REG("gst", 2, "a cubin runs as x86 and answers right", gst02)

static void gst03(void) { NEEDX86(); onx86(GG_PTX); }
TH_REG("gst", 3, "a PTX runs as x86 and answers right", gst03)

static void gst04(void) { NEEDX86(); onx86(GG_GCN); }
TH_REG("gst", 4, "an hsaco runs as x86 and answers right", gst04)

static void onspv(uint32_t g)
{
    CHEQI(lower(&B, g), LT_OK);
    CHEQI(emit1(&B, GH_SPV, GNP[g]), LT_OK);
    CHECK(runspv(g));
    PASS();
}

static void gst05(void) { NEEDVK(); onspv(GG_SASS); }
TH_REG("gst", 5, "a cubin runs as SPIR-V on this GPU", gst05)

static void gst06(void) { NEEDVK(); onspv(GG_PTX); }
TH_REG("gst", 6, "a PTX runs as SPIR-V on this GPU", gst06)

static void gst07(void) { NEEDVK(); onspv(GG_GCN); }
TH_REG("gst", 7, "an hsaco runs as SPIR-V on this GPU", gst07)

static void onnv(uint32_t g)
{
    NEEDNV();
    CHEQI(lower(&B, g), LT_OK);
    lt_wclr();
    CHEQI(emit1(&B, GH_NV, GNP[g]), LT_OK);
    prwhy();
    CHEQ(lt_wn(), 0u);
    seed();
    CHECK(runnv(g));
    PASS();
}

static void gst08(void) { onnv(GG_SASS); }
TH_REG("gst", 8, "a cubin runs as SASS on this card", gst08)

static void gst09(void) { onnv(GG_PTX); }
TH_REG("gst", 9, "a PTX runs as SASS on this card", gst09)

static void gst10(void) { onnv(GG_GCN); }
TH_REG("gst", 10, "an hsaco runs as SASS on this card", gst10)

static void gst11(void)
{
    for (uint32_t g = 0; g < GG_N; g++) {
        CHEQI(lower(&B, g), LT_OK);
        CHEQI(emit1(&B, GH_A64, GNP[g]), LT_OK);
        CHNE(SM.clen, 0u);
        CHEQI(emit1(&B, GH_AMD, GNP[g]), LT_OK);
        CHNE(AM.clen, 0u);
        printf("  %-4s a64 %u words, amd %u bytes for gfx1100", GNM[g],
               SM.clen, AM.clen);
        CHEQI(emamd1(&B, LT_G_GFX942), LT_OK);
        printf(", %u for gfx942\n", AM.clen);
    }
    PASS();
}
TH_REG("gst", 11, "every guest emits for the two hosts with no silicon here", gst11)

static void gst12(void)
{
    uint32_t nw, ng, bad = 0u;

    NEEDX86();
    NEEDVK();
    NEEDNV();
    CHNE(rdbin("tests/gst.want", WANT, (uint32_t)sizeof WANT - 1u), 0u);
    CHNE(table(GOT, (uint32_t)sizeof GOT), 0u);
    nw = lines(WANT, WL, GG_N);
    ng = lines(GOT, GL, GG_N);
    CHEQ(ng, GG_N);
    CHEQ(nw, ng);

    for (uint32_t i = 0; i < ng; i++) {
        if (strcmp(WL[i], GL[i]) == 0) continue;
        printf("  want  %s\n  got   %s\n", WL[i], GL[i]);
        bad++;
    }
    CHEQ(bad, 0u);
    PASS();
}
TH_REG("gst", 12, "the guest matrix is what tests/gst.want says", gst12)

/* ---- A tiled sgemm through LDS ---- */

#define MT_N   64u
#define MT_T   16u
#define MT_E   (MT_N * MT_N)
#define MT_LDS 2048u

static float    MA[MT_E], MB[MT_E], MW[MT_E], MV[MT_E];
static uint8_t  MKA[32];
static lt_blk_t MB2;
static lt_gkd_t MKD;

static uint32_t mbits(float v)
{
    uint32_t u;

    memcpy(&u, &v, sizeof u);
    return u;
}

static float mpat(uint32_t k)
{
    union { uint32_t u; float f; } c;

    c.u = 0x3F800000u | ((k * 2654435761u) >> 9);
    return c.f - 1.5f;
}

static void mseed(void)
{
    for (uint32_t k = 0; k < MT_E; k++) {
        MA[k] = mpat(k + 1u);
        MB[k] = mpat(k + 0x5000u);
        MW[k] = 0.0f;
    }
}

static double mref(uint32_t r, uint32_t c, double *mag)
{
    double s = 0.0, m = 0.0;

    for (uint32_t l = 0; l < MT_N; l++) {
        double a = (double)MA[r * MT_N + l];
        double b = (double)MB[l * MT_N + c];

        s += a * b;
        m += fabs(a * b);
    }
    *mag = m;
    return s;
}

static int magreed(void)
{
    double nu  = (double)(MT_N + 4u) * 5.9604644775390625e-08;
    double gam = nu / (1.0 - nu);
    double wr  = 0.0;
    uint32_t bad = 0u;

    for (uint32_t r = 0; r < MT_N; r++)
        for (uint32_t c = 0; c < MT_N; c++) {
            double mag = 0.0, w = mref(r, c, &mag);
            double e   = fabs((double)MW[r * MT_N + c] - w);

            if (mag > 0.0 && e / mag > wr) wr = e / mag;
            if (e <= gam * mag) continue;
            if (bad++ < 4u)
                printf("  [%u][%u]: %.9g, wanted %.9g, off by %.3g\n", r, c,
                       (double)MW[r * MT_N + c], w, e);
        }
    printf("  %ux%ux%u, bound %.3g, worst %.3g, %u outside\n", MT_N, MT_N,
           MT_N, gam, wr, bad);
    return bad == 0u;
}

static lt_res_t mlower(lt_blk_t *b)
{
    uint32_t n = rdbin("tests/kernels/tile_sgemm_942.hsaco", IMG, sizeof IMG);

    if (n == 0u) return LT_ETRUNC;
    if (lt_load(&M, IMG, n) != LT_OK) return LT_EBAD;
    if (lt_gtgt(M.eflags) != LT_G_GFX942) return LT_EISA;
    if (lt_gkd(&MKD, &M, "tsgemm") != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    lt_glini(&GW, b, &VM, LT_G_GFX942);
    return lt_gkern(&GW, IMG + MKD.code, MKD.size, &MKD);
}

static void mkarg(CUdptr a, CUdptr b, CUdptr c)
{
    uint64_t v;
    uint32_t n = MT_N;

    memset(MKA, 0, sizeof MKA);
    v = a; memcpy(MKA, &v, 8u);
    v = b; memcpy(MKA + 8u, &v, 8u);
    v = c; memcpy(MKA + 16u, &v, 8u);
    memcpy(MKA + 24u, &n, 4u);
}

static int mfire(void *fn, void *blk, size_t *sz)
{
    void *xtra[5];

    xtra[0] = (void *)(uintptr_t)1u;
    xtra[1] = blk;
    xtra[2] = (void *)(uintptr_t)2u;
    xtra[3] = sz;
    xtra[4] = (void *)(uintptr_t)0u;
    if (f_lnch(fn, MT_N / MT_T, MT_N / MT_T, 1u, MT_T * MT_T, 1u, 1u, 0u,
               NULL, NULL, xtra) != 0)
        return 0;
    return f_sync() == 0;
}

static int mcard(void)
{
    CUdptr  da = 0, db = 0, dc = 0, dk = 0;
    void   *mod = NULL, *fn = NULL;
    uint8_t blk[64];
    size_t  sz = 8u;
    uint64_t v;

    if (f_aloc(&da, sizeof MA) != 0 || f_aloc(&db, sizeof MB) != 0) return 0;
    if (f_aloc(&dc, sizeof MW) != 0 || f_aloc(&dk, 64u) != 0) return 0;
    if (f_h2d(da, MA, sizeof MA) != 0 || f_h2d(db, MB, sizeof MB) != 0)
        return 0;
    if (f_h2d(dc, MW, sizeof MW) != 0) return 0;
    mkarg(da, db, dc);
    if (f_h2d(dk, MKA, sizeof MKA) != 0) return 0;
    if (f_modl(&mod, CUB) != 0) return 0;
    if (f_func(&fn, mod, "tsgemm") != 0) return 0;
    memset(blk, 0, sizeof blk);
    v = dk;
    memcpy(blk, &v, 8u);
    if (!mfire(fn, blk, &sz)) return 0;
    return f_d2h(MW, dc, sizeof MW) == 0;
}

static void gst13(void)
{
    uint32_t len = 0u;

    CHEQI(mlower(&MB2), LT_OK);
    CHNE(MB2.nins, 0u);
    CHEQ(MB2.smem, MT_LDS);
    printf("  gcn  %u instructions, %u values, %u bytes of LDS\n", MB2.nins,
           MB2.nval, MB2.smem);
    lt_xini(&X); CHEQI(lt_xemit(&X, &MB2), LT_OK);
    lt_sini(&SM); CHEQI(lt_semit(&SM, &MB2), LT_OK);
    CHEQI(emspv(&MB2), LT_OK);
    CHEQI(emnv(&MB2, "tsgemm", 1u, &len), LT_OK);
    CHNE(len, 0u);
    CHEQI(emamd1(&MB2, LT_G_GFX942), LT_OK);
    CHEQ(AM.nspl, 0u);
    printf("  amd  %u bytes, %u vgprs, %u spills\n", AM.clen, AM.nvgpr,
           AM.nspl);
    printf("  x86 %u bytes, a64 %u words, spv %u words, nv %u bytes\n", X.clen,
           SM.clen, KM.nword, len);
    PASS();
}
TH_REG("gst", 13, "a tiled sgemm hsaco lowers and five hosts take it", gst13)

static void gst14(void)
{
    uint32_t len = 0u;

    NEEDNV();
    mseed();
    CHEQI(mlower(&MB2), LT_OK);
    CHEQI(emnv(&MB2, "tsgemm", 1u, &len), LT_OK);
    CHNE(len, 0u);
    CHECK(mcard());
    CHECK(magreed());
    PASS();
}
TH_REG("gst", 14, "the tiled sgemm runs on this card and holds the sgemm bound", gst14)

static int mx86(void)
{
    uint64_t k[4];

    k[0] = (uint64_t)(uintptr_t)MA;
    k[1] = (uint64_t)(uintptr_t)MB;
    k[2] = (uint64_t)(uintptr_t)MW;
    k[3] = MT_N;
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = MT_T * MT_T;
    LN.lsz[1] = 1u;
    LN.lsz[2] = 1u;
    LN.gsz[0] = MT_N / MT_T;
    LN.gsz[1] = MT_N / MT_T;
    LN.gsz[2] = 1u;
    LN.arg[0] = (uint64_t)(uintptr_t)k;
    for (uint32_t y = 0; y < MT_N / MT_T; y++)
        for (uint32_t x = 0; x < MT_N / MT_T; x++) {
            LN.gid[0] = x;
            LN.gid[1] = y;
            if (lt_xrun(&X, &LN) != LT_OK) return 0;
        }
    return 1;
}

static void gst15(void)
{
    NEEDX86();
    mseed();
    CHEQI(mlower(&MB2), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &MB2), LT_OK);
    CHECK(mx86());
    CHECK(magreed());
    PASS();
}
TH_REG("gst", 15, "the same tiled sgemm answers on the x86 host", gst15)

static void gst16(void)
{
    uint32_t bad = 0u, len = 0u;

    NEEDX86();
    NEEDNV();
    mseed();
    CHEQI(mlower(&MB2), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &MB2), LT_OK);
    CHECK(mx86());
    memcpy(MV, MW, sizeof MW);
    mseed();
    CHEQI(emnv(&MB2, "tsgemm", 1u, &len), LT_OK);
    CHECK(mcard());
    for (uint32_t k = 0; k < MT_E; k++) {
        if (mbits(MV[k]) == mbits(MW[k])) continue;
        if (bad++ < 4u)
            printf("  [%u]: x86 %.9g, card %.9g\n", k, (double)MV[k],
                   (double)MW[k]);
    }
    printf("  %u of %u differ\n", bad, MT_E);
    CHEQ(bad, 0u);
    PASS();
}
TH_REG("gst", 16, "x86 and the card agree bit for bit on the tiled sgemm", gst16)

/* ---- The sgemm blas12 emits, on the card ---- */

#define MP_P 14u

static lt_res_t plower(lt_blk_t *b)
{
    lt_plex_t lx;
    lt_pel_t  e;
    uint32_t  n = rdbin("tests/kernels/tri_sgemm.ptx", TXT, sizeof TXT - 1u);

    if (n == 0u) return LT_ETRUNC;
    TXT[n] = '\0';
    if (lt_pmod(&PM, TXT, n) != LT_OK) return LT_EBAD;
    if (PM.nfn != 1u || PM.fns[0].nparam != MP_P) return LT_EBAD;
    if (lt_pseek(&PM, 0u, &lx) != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    for (uint32_t k = 0; k < LT_MAX_BINS; k++) {
        lt_res_t r = lt_pel(&lx, &e);

        if (r != LT_OK) return r;
        if (e.kind == LT_PE_END) break;
        r = lt_pemit(b, &VM, &PM.fns[0], &e);
        if (r != LT_OK) return r;
    }
    return lt_bfix(b);
}

static void pset(uint8_t *blk, uint32_t i, uint64_t v)
{
    memcpy(blk + i * 8u, &v, 8u);
}

static void pblk(uint8_t *blk, CUdptr a, CUdptr b, CUdptr c)
{
    memset(blk, 0, MP_P * 8u);
    pset(blk, 0u, b);
    pset(blk, 1u, a);
    pset(blk, 2u, c);
    pset(blk, 3u, mbits(1.0f));
    pset(blk, 4u, mbits(0.0f));
    pset(blk, 5u, MT_N);
    pset(blk, 6u, MT_N);
    pset(blk, 7u, MT_N);
    pset(blk, 8u, 1u);
    pset(blk, 9u, MT_N);
    pset(blk, 10u, 1u);
    pset(blk, 11u, MT_N);
    pset(blk, 12u, MT_N);
    pset(blk, 13u, 1u);
}

static int pcard(void)
{
    CUdptr  da = 0, db = 0, dc = 0;
    void   *mod = NULL, *fn = NULL;
    uint8_t blk[MP_P * 8u];
    size_t  sz = sizeof blk;
    void   *xtra[5];

    if (f_aloc(&da, sizeof MA) != 0 || f_aloc(&db, sizeof MB) != 0) return 0;
    if (f_aloc(&dc, sizeof MW) != 0) return 0;
    if (f_h2d(da, MA, sizeof MA) != 0 || f_h2d(db, MB, sizeof MB) != 0)
        return 0;
    if (f_h2d(dc, MW, sizeof MW) != 0) return 0;
    if (f_modl(&mod, CUB) != 0) return 0;
    if (f_func(&fn, mod, "sgemm") != 0) return 0;

    pblk(blk, da, db, dc);
    xtra[0] = (void *)(uintptr_t)1u;
    xtra[1] = blk;
    xtra[2] = (void *)(uintptr_t)2u;
    xtra[3] = &sz;
    xtra[4] = (void *)(uintptr_t)0u;
    if (f_lnch(fn, 1u, MT_N, 1u, MT_N, 1u, 1u, 0u, NULL, NULL, xtra) != 0)
        return 0;
    if (f_sync() != 0) return 0;
    return f_d2h(MW, dc, sizeof MW) == 0;
}

static void gst17(void)
{
    uint32_t len = 0u;

    NEEDNV();
    mseed();
    CHEQI(plower(&B), LT_OK);
    CHNE(B.nins, 0u);
    CHEQI(emnv(&B, "sgemm", MP_P, &len), LT_OK);
    CHNE(len, 0u);
    printf("  ptx  %u instructions, %u values, nv %u bytes\n", B.nins,
           B.nval, len);
    CHECK(pcard());
    CHECK(magreed());
    PASS();
}
TH_REG("gst", 17, "the sgemm block blas12 emits runs on this card", gst17)

/* ---- The same sgemm compiled for RDNA3 ---- */

static lt_res_t rlower(lt_blk_t *b)
{
    uint32_t n = rdbin("tests/kernels/tile_sgemm_1100.hsaco", IMG, sizeof IMG);

    if (n == 0u) return LT_ETRUNC;
    if (lt_load(&M, IMG, n) != LT_OK) return LT_EBAD;
    if (lt_gtgt(M.eflags) != LT_G_GFX1100) return LT_EISA;
    if (lt_gkd(&MKD, &M, "tsgemm") != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    lt_glini(&GW, b, &VM, LT_G_GFX1100);
    return lt_gkern(&GW, IMG + MKD.code, MKD.size, &MKD);
}

static void gst18(void)
{
    uint32_t len = 0u;

    CHEQI(rlower(&MB2), LT_OK);
    CHNE(MB2.nins, 0u);
    CHEQ(MB2.smem, MT_LDS);
    printf("  gcn  %u instructions, %u values, %u bytes of LDS, wave %u\n",
           MB2.nins, MB2.nval, MB2.smem, MB2.wave);
    lt_xini(&X); CHEQI(lt_xemit(&X, &MB2), LT_OK);
    lt_sini(&SM); CHEQI(lt_semit(&SM, &MB2), LT_OK);
    CHEQI(emspv(&MB2), LT_OK);
    CHEQI(emnv(&MB2, "tsgemm", 1u, &len), LT_OK);
    CHNE(len, 0u);
    printf("  x86 %u bytes, a64 %u words, spv %u words, nv %u bytes\n", X.clen,
           SM.clen, KM.nword, len);
    PASS();
}
TH_REG("gst", 18, "the same sgemm built for RDNA3 lowers and four hosts take it", gst18)

static void gst19(void)
{
    uint32_t len = 0u;

    NEEDNV();
    mseed();
    CHEQI(rlower(&MB2), LT_OK);
    CHEQI(emnv(&MB2, "tsgemm", 1u, &len), LT_OK);
    CHNE(len, 0u);
    CHECK(mcard());
    CHECK(magreed());
    PASS();
}
TH_REG("gst", 19, "the RDNA3 sgemm runs on this card and holds the sgemm bound", gst19)

static void gst20(void)
{
    NEEDX86();
    mseed();
    CHEQI(rlower(&MB2), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &MB2), LT_OK);
    CHECK(mx86());
    CHECK(magreed());
    PASS();
}
TH_REG("gst", 20, "the RDNA3 sgemm answers on the x86 host", gst20)

static void gst21(void)
{
    uint32_t bad = 0u, len = 0u;

    NEEDX86();
    NEEDNV();
    mseed();
    CHEQI(rlower(&MB2), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &MB2), LT_OK);
    CHECK(mx86());
    memcpy(MV, MW, sizeof MW);
    mseed();
    CHEQI(emnv(&MB2, "tsgemm", 1u, &len), LT_OK);
    CHECK(mcard());
    for (uint32_t k = 0; k < MT_E; k++) {
        if (mbits(MV[k]) == mbits(MW[k])) continue;
        if (bad++ < 4u)
            printf("  [%u]: x86 %.9g, card %.9g\n", k, (double)MV[k],
                   (double)MW[k]);
    }
    printf("  %u of %u differ\n", bad, MT_E);
    CHEQ(bad, 0u);
    PASS();
}
TH_REG("gst", 21, "x86 and the card agree bit for bit on the RDNA3 sgemm", gst21)

/* ---- And for RDNA4, where the barrier is two instructions ---- */

static lt_res_t qlower(lt_blk_t *b)
{
    uint32_t n = rdbin("tests/kernels/tile_sgemm_1200.hsaco", IMG, sizeof IMG);

    if (n == 0u) return LT_ETRUNC;
    if (lt_load(&M, IMG, n) != LT_OK) return LT_EBAD;
    if (lt_gtgt(M.eflags) != LT_G_GFX1200) return LT_EISA;
    if (lt_gkd(&MKD, &M, "tsgemm") != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    lt_glini(&GW, b, &VM, LT_G_GFX1200);
    return lt_gkern(&GW, IMG + MKD.code, MKD.size, &MKD);
}

static uint32_t nbar(const lt_blk_t *b)
{
    uint32_t n = 0u;

    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)LT_IR_BAR) n++;
    return n;
}

static void gst22(void)
{
    uint32_t len = 0u;

    CHEQI(qlower(&MB2), LT_OK);
    CHEQ(MB2.smem, MT_LDS);
    CHEQ(nbar(&MB2), 2u);
    printf("  gcn  %u instructions, %u values, %u barriers\n", MB2.nins,
           MB2.nval, nbar(&MB2));
    lt_xini(&X); CHEQI(lt_xemit(&X, &MB2), LT_OK);
    lt_sini(&SM); CHEQI(lt_semit(&SM, &MB2), LT_OK);
    CHEQI(emspv(&MB2), LT_OK);
    CHEQI(emnv(&MB2, "tsgemm", 1u, &len), LT_OK);
    CHNE(len, 0u);
    PASS();
}
TH_REG("gst", 22, "the RDNA4 sgemm lowers, and its split barriers are two bars", gst22)

static void gst23(void)
{
    uint32_t bad = 0u, len = 0u;

    NEEDX86();
    NEEDNV();
    mseed();
    CHEQI(qlower(&MB2), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &MB2), LT_OK);
    CHECK(mx86());
    CHECK(magreed());
    memcpy(MV, MW, sizeof MW);
    mseed();
    CHEQI(emnv(&MB2, "tsgemm", 1u, &len), LT_OK);
    CHECK(mcard());
    CHECK(magreed());
    for (uint32_t k = 0; k < MT_E; k++)
        if (mbits(MV[k]) != mbits(MW[k])) bad++;
    printf("  %u of %u differ\n", bad, MT_E);
    CHEQ(bad, 0u);
    PASS();
}
TH_REG("gst", 23, "the RDNA4 sgemm runs on both hosts, holds the bound and agrees bit for bit", gst23)

/* ---- The idiom the loader's own copy kernel is built from ---- */

static const uint32_t XW[6] = {
    0x7E020280u, 0x7C920300u, 0x8BFE6A7Eu, 0xBEFE01C1u, 0xBFA4FFFCu,
    0xBFB00000u
};

static uint32_t opat(const lt_blk_t *b, uint32_t op)
{
    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)op) return i;
    return b->nins;
}

static int hasop(const lt_blk_t *b, uint32_t op)
{
    return opat(b, op) != b->nins;
}

static lt_res_t lowidiom(lt_blk_t *b)
{
    lt_gkd_t kd;
    lt_res_t r;

    memset(&kd, 0, sizeof kd);
    memcpy(IMG, XW, sizeof XW);
    lt_bini(b);
    lt_vini(&VM);
    lt_glini(&GW, b, &VM, LT_G_GFX1100);
    r = lt_gkern(&GW, IMG, (uint32_t)sizeof XW, &kd);
    b->wave = 32u;
    return r;
}

static void gst24(void)
{
    static const lt_res_t want[GH_N] = {
        LT_OK, LT_OK, LT_OK, LT_OK, LT_OK
    };
    uint32_t at;

    CHEQI(lowidiom(&B), LT_OK);
    CHEQI(hasop(&B, LT_IR_ALLEXEC), 1);
    CHEQI(hasop(&B, LT_IR_ANDEXEC), 1);
    CHEQI(hasop(&B, LT_IR_VANY), 1);
    at = opat(&B, LT_IR_BRCU);
    CHNE(at, B.nins);
    for (uint32_t h = 0; h < GH_N; h++) CHEQI(emit1(&B, h, 1u), want[h]);

    B.ins[at].op = (uint8_t)LT_IR_BRC;
    CHEQI(emit1(&B, GH_NV, 1u), LT_EHOLE);
    PASS();
}
TH_REG("gst", 24, "a wave fold inside a uniform loop reaches every host, and only the card refuses it on a branch that claims nothing", gst24)

static void gst25(void)
{
    uint32_t n32, n64;

    CHEQI(lowidiom(&B), LT_OK);
    CHEQI(emit1(&B, GH_NV, 1u), LT_OK);
    n32 = NM.clen;
    CHEQ(NM.k.smem, 0u);
    B.wave = 64u;
    lt_wclr();
    CHEQI(emit1(&B, GH_NV, 1u), LT_OK);
    n64 = NM.clen;
    CHEQ(lt_wn(), 0u);
    CHEQ(NM.k.smem, LT_NV_MAXWV * LT_NV_WSLOT);
    printf("  %u dwords at wave 32, %u at wave 64, %u bytes of scratch\n",
           n32 / 16u, n64 / 16u, NM.k.smem);
    CHECK(n64 > n32);
    PASS();
}
TH_REG("gst", 25, "the same fold emits at wave 64 with nothing refused", gst25)

/* ---- The loader's own copy kernel, whole ---- */

#define CP_N   64u
#define CP_SZ  2048u
#define CP_HD  64u
#define CP_WD  1024u
#define CP_DW  256u
#define CP_TL  40u
#define CP_B1  CP_HD
#define CP_B2  (CP_B1 + CP_WD)
#define CP_B3  (CP_B2 + CP_DW)
#define CP_END (CP_B3 + CP_TL)

static const uint32_t CPW[125] = {
    0xF4080100u, 0xF8000000u, 0xF4080200u, 0xF8000010u, 0xF4080300u,
    0xF8000020u, 0xF4080400u, 0xF8000030u, 0xF4080500u, 0xF8000040u,
    0xF4000600u, 0xF8000050u, 0xBF89FC07u, 0x84028602u, 0xD7006A00u,
    0x00020002u, 0x7E060205u, 0xD7006A02u, 0x00000900u, 0xD5206A03u,
    0x01A90103u, 0x7E0A0207u, 0xD7006A04u, 0x00000D00u, 0xD5206A05u,
    0x01A90105u, 0xD459006Au, 0x00001102u, 0xBFA3000Fu, 0x8BFE6A7Eu,
    0xDC400000u, 0x017C0002u, 0xBF8903F7u, 0xD7006A02u, 0x00003102u,
    0xD5206A03u, 0x01A90103u, 0xDC600000u, 0x007C0104u, 0xD7006A04u,
    0x00003104u, 0xD5206A05u, 0x01A90105u, 0xBFA0FFEEu, 0xBEFE01C1u,
    0x84198418u, 0x30020084u, 0x7E060209u, 0xD7006A02u, 0x00001101u,
    0xD5206A03u, 0x01A90103u, 0x7E0A020Bu, 0xD7006A04u, 0x00001501u,
    0xD5206A05u, 0x01A90105u, 0xD459006Au, 0x00001902u, 0xBFA3000Eu,
    0xDC5C0000u, 0x087C0002u, 0xD7006A02u, 0x00003302u, 0xD5206A03u,
    0x01A90103u, 0xBF8903F7u, 0xDC740000u, 0x007C0804u, 0xD7006A04u,
    0x00003304u, 0xD5206A05u, 0x01A90105u, 0xBFA0FFEFu, 0x84198218u,
    0x30020082u, 0x7E06020Du, 0xD7006A02u, 0x00001901u, 0xD5206A03u,
    0x01A90103u, 0x7E0A020Fu, 0xD7006A04u, 0x00001D01u, 0xD5206A05u,
    0x01A90105u, 0xD459006Au, 0x00002102u, 0xBFA3000Fu, 0x8BFE6A7Eu,
    0xDC500000u, 0x017C0002u, 0xD7006A02u, 0x00003302u, 0xD5206A03u,
    0x01A90103u, 0xBF8903F7u, 0xDC680000u, 0x007C0104u, 0xD7006A04u,
    0x00003304u, 0xD5206A05u, 0x01A90105u, 0xBFA0FFEEu, 0xBEFE01C1u,
    0x7E060211u, 0xD7006A02u, 0x00002100u, 0xD5206A03u, 0x01A90103u,
    0x7E0A0213u, 0xD7006A04u, 0x00002500u, 0xD5206A05u, 0x01A90105u,
    0xD459006Au, 0x00002902u, 0xBFA30006u, 0x8BFE6A7Eu, 0xDC400000u,
    0x017C0002u, 0xBF8903F7u, 0xDC600000u, 0x007C0104u, 0xBFB00000u,
};

static uint8_t  CPS[CP_SZ], CPD[CP_SZ];
static uint64_t CPA[11];

static lt_res_t cplow(void)
{
    lt_gkd_t kd;

    memset(&kd, 0, sizeof kd);
    kd.kprop = 0x0008u;   /* per gfx10-retarget kernel_code_properties */
    kd.rsrc2 = 0x0084u;   /* per gfx10-retarget compute_pgm_rsrc2 */
    memcpy(IMG, CPW, sizeof CPW);
    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&GW, &B, &VM, LT_G_GFX1100);
    return lt_gkern(&GW, IMG, (uint32_t)sizeof CPW, &kd);
}

static uint32_t opsat(uint32_t op)
{
    uint32_t n = 0u;

    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)op) n++;
    return n;
}

static void gst27(void)
{
    lt_wclr();
    CHEQI(cplow(), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQ(B.wave, 64u);
    CHEQI(opsat(LT_IR_ALLEXEC), 2u);
    CHEQI(opsat(LT_IR_ANDEXEC), 3u);
    CHEQI(opsat(LT_IR_POPEXEC), 0u);
    CHEQI(opsat(LT_IR_BRCU), 4u);
    lt_wclr();
    CHEQI(emit1(&B, GH_NV, 1u), LT_OK);
    CHEQ(lt_wn(), 0u);
    printf("  %u operations, %u dwords, %u bytes of scratch\n",
           B.nins, NM.clen / 16u, NM.k.smem);
    PASS();
}
TH_REG("gst", 27, "the loader's copy kernel lowers whole and the card's host takes it", gst27)

static void cpseed(void)
{
    for (uint32_t k = 0; k < CP_SZ; k++) {
        CPS[k] = (uint8_t)(k * 7u + 11u);
        CPD[k] = 0xA5u;
    }
}

static int cplnch(void *fn, void *blk, size_t *sz)
{
    void *xtra[5];

    xtra[0] = (void *)(uintptr_t)1u;
    xtra[1] = blk;
    xtra[2] = (void *)(uintptr_t)2u;
    xtra[3] = sz;
    xtra[4] = (void *)(uintptr_t)0u;
    if (f_lnch(fn, 1u, 1u, 1u, CP_N, 1u, 1u, NM.k.smem, NULL, NULL, xtra) != 0)
        return 0;
    return f_sync() == 0;
}

static int cprun(void)
{
    CUdptr   ds = 0, dd = 0, dk = 0;
    void    *mod = NULL, *fn = NULL;
    uint8_t  blk[64];
    size_t   sz = 8u;
    uint64_t v;

    if (f_aloc(&ds, CP_SZ) != 0 || f_aloc(&dd, CP_SZ) != 0) return 0;
    if (f_aloc(&dk, sizeof CPA) != 0) return 0;
    if (f_h2d(ds, CPS, CP_SZ) != 0 || f_h2d(dd, CPD, CP_SZ) != 0) return 0;

    CPA[0] = ds;          CPA[1] = dd;
    CPA[2] = ds + CP_B1;  CPA[3] = dd + CP_B1;
    CPA[4] = ds + CP_B2;  CPA[5] = dd + CP_B2;
    CPA[6] = ds + CP_B3;  CPA[7] = dd + CP_B3;
    CPA[8] = ds + CP_END; CPA[9] = 0u;
    CPA[10] = CP_N;
    if (f_h2d(dk, CPA, sizeof CPA) != 0) return 0;

    if (f_modl(&mod, CUB) != 0) return 0;
    if (f_func(&fn, mod, "vector_add") != 0) return 0;
    memset(blk, 0, sizeof blk);
    v = dk;
    memcpy(blk, &v, 8u);
    if (!cplnch(fn, blk, &sz)) return 0;
    return f_d2h(CPD, dd, CP_SZ) == 0;
}

static void gst28(void)
{
    if (!nvopen()) SKIP("no NVIDIA driver here");
    CHEQI(cplow(), LT_OK);
    CHEQI(emit1(&B, GH_NV, 1u), LT_OK);
    cpseed();
    CHECK(cprun());
    CHEQI(memcmp(CPS, CPD, CP_END), 0);
    for (uint32_t k = CP_END; k < CP_SZ; k++) CHEQ(CPD[k], 0xA5u);
    printf("  %u bytes copied by ROCm's own kernel on the card, %u past it left alone\n",
           CP_END, CP_SZ - CP_END);
    PASS();
}
TH_REG("gst", 28, "ROCm's copy kernel copies on the card, tail lanes masked off", gst28)

static void gst33(void)
{
    lt_wclr();
    CHEQI(cplow(), LT_OK);
    CHEQI(emspv(&B), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQ(KM.nerr, 0u);
    printf("  %u operations, %u values, %u SPIR-V words\n", B.nins, B.nval,
           KM.nword);
    PASS();
}
TH_REG("gst", 33, "the SPIR-V host takes the copy kernel whole, nothing undefined", gst33)

/* ---- A wave of sixty-four, from a CDNA guest, on the card ---- */

#define GW_N   64u
#define GW_RD  40u

static uint32_t WIN[GW_N], WOUT[GW_N], WREF[GW_N];
static uint64_t WKA[2];

static void wseed(uint32_t big)
{
    uint32_t any = 0u;

    for (uint32_t k = 0; k < GW_N; k++) {
        WIN[k]  = big != 0u ? k * 100u + 7u : k * 7u + 1u;
        WOUT[k] = 0xDEADBEEFu;
        if (WIN[k] > 1000u) any = 1u;
    }
    for (uint32_t k = 0; k < GW_N; k++)
        WREF[k] = k + WIN[GW_RD] + (any != 0u ? 100u : 0u);
}

static lt_res_t loww64(lt_blk_t *b)
{
    lt_gkd_t kd;
    uint32_t n = rdbin("tests/kernels/w64_lane.hsaco", IMG, sizeof IMG);

    if (n == 0u) return LT_ETRUNC;
    if (lt_load(&M, IMG, n) != LT_OK) return LT_EBAD;
    if (lt_gkd(&kd, &M, "lane_mix") != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    lt_glini(&GW, b, &VM, lt_gtgt(M.eflags));
    return lt_gkern(&GW, IMG + kd.code, kd.size, &kd);
}

static int wruns(uint32_t big)
{
    CUdptr   di = 0, dou = 0, dk = 0;
    void    *mod = NULL, *fn = NULL;
    uint64_t blk[1];
    size_t   sz = sizeof blk;
    void    *xtra[5];

    wseed(big);
    if (f_aloc(&di, sizeof WIN) != 0 || f_aloc(&dou, sizeof WOUT) != 0)
        return 0;
    if (f_aloc(&dk, sizeof WKA) != 0) return 0;
    WKA[0] = dou;
    WKA[1] = di;
    if (f_h2d(di, WIN, sizeof WIN) != 0) return 0;
    if (f_h2d(dou, WOUT, sizeof WOUT) != 0) return 0;
    if (f_h2d(dk, WKA, sizeof WKA) != 0) return 0;
    blk[0] = dk;
    if (f_modl(&mod, CUB) != 0) return 0;
    if (f_func(&fn, mod, "vector_add") != 0) return 0;
    xtra[0] = (void *)(uintptr_t)1u;
    xtra[1] = blk;
    xtra[2] = (void *)(uintptr_t)2u;
    xtra[3] = &sz;
    xtra[4] = (void *)(uintptr_t)0u;
    if (f_lnch(fn, 1u, 1u, 1u, GW_N, 1u, 1u, NM.k.smem, NULL, NULL, xtra) != 0)
        return 0;
    if (f_sync() != 0) return 0;
    return f_d2h(WOUT, dou, sizeof WOUT) == 0;
}

static uint32_t wjudge(uint32_t big)
{
    uint32_t bad = 0u;

    for (uint32_t k = 0; k < GW_N; k++) {
        if (WOUT[k] == WREF[k]) continue;
        if (bad < 4u)
            printf("  big %u lane %u: card %u, wanted %u\n", big, k,
                   WOUT[k], WREF[k]);
        bad++;
    }
    return bad;
}

static void gst26(void)
{
    uint32_t len = 0u, bad = 0u;

    NEEDNV();
    CHEQI(loww64(&B), LT_OK);
    CHEQ(B.wave, 64u);
    lt_wclr();
    CHEQI(emnv(&B, "vector_add", 1u, &len), LT_OK);
    prwhy();
    CHEQ(lt_wn(), 0u);
    printf("  %u operations, %u dwords, %u registers, %u bytes of scratch\n",
           B.nins, NM.clen / 16u, NM.k.nreg, NM.k.smem);
    for (uint32_t big = 0; big < 2u; big++) {
        CHECK(wruns(big));
        bad += wjudge(big);
    }
    CHEQ(bad, 0u);
    PASS();
}
TH_REG("gst", 26, "a wave64 CDNA guest that reads other lanes runs on the card", gst26)

/* ---- A ggml kernel, as Booth compiled it ---- */

#define CT_K   5u
#define CT_CO  4u
#define CT_CI  3u
#define CT_L   8u
#define CT_PL  2u
#define CT_OL  17u
#define CT_S0  2
#define CT_P0  1
#define CT_D0  1
#define CT_KE  (CT_K * CT_CO * CT_CI)
#define CT_IE  (CT_L * CT_CI * CT_PL)
#define CT_OE  (CT_OL * CT_CO * CT_PL)
#define CT_NP  19u
#define CT_LSZ 64u
#define CT_GSZ 3u
#define CT_NM  "conv_transpose_1d_kernel"

static float    CTK[CT_KE], CTI[CT_IE], CTO[CT_OE], CTV[CT_OE];
static uint64_t CTA[CT_NP];
static uint8_t  CTB[CT_NP * 8u];

static void ctseed(void)
{
    for (uint32_t k = 0; k < CT_KE; k++) CTK[k] = mpat(k + 3u);
    for (uint32_t k = 0; k < CT_IE; k++) CTI[k] = mpat(k + 0x9000u);
    for (uint32_t k = 0; k < CT_OE; k++) CTO[k] = -1.0f;
}

static double ctref(uint32_t g, double *mag)
{
    uint32_t ot = g % CT_OL;
    uint32_t oc = (g / CT_OL) % CT_CO;
    uint32_t pl = g / (CT_OL * CT_CO);
    double   s  = 0.0;

    *mag = 0.0;
    for (uint32_t c = 0; c < CT_CI; c++) {
        uint32_t ko = CT_K * (oc + CT_CO * c);
        uint32_t io = CT_L * (c + CT_CI * pl);

        for (uint32_t k = 0; k < CT_K; k++) {
            int32_t v = (int32_t)ot + CT_P0 - (int32_t)k * CT_D0;
            double  p;

            if (v < 0 || v % CT_S0 != 0) continue;
            if (v / CT_S0 >= (int32_t)CT_L) continue;
            p = (double)CTK[ko + k]
              * (double)CTI[io + (uint32_t)(v / CT_S0)];
            s    += p;
            *mag += fabs(p);
        }
    }
    return s;
}

static int ctagree(void)
{
    double   nu  = (double)(CT_CI * CT_K + 4u) * 5.9604644775390625e-08;
    double   gam = nu / (1.0 - nu);
    double   wr  = 0.0;
    uint32_t bad = 0u;

    for (uint32_t g = 0; g < CT_OE; g++) {
        double mag = 0.0, w = ctref(g, &mag);
        double e   = fabs((double)CTO[g] - w);

        if (mag > 0.0 && e / mag > wr) wr = e / mag;
        if (e <= gam * mag) continue;
        if (bad++ < 4u)
            printf("  [%u]: %.9g, wanted %.9g, off by %.3g\n", g,
                   (double)CTO[g], w, e);
    }
    printf("  %u outputs, bound %.3g, worst %.3g, %u outside\n", CT_OE, gam,
           wr, bad);
    return bad == 0u;
}

static lt_res_t ctlower(lt_blk_t *b)
{
    lt_plex_t lx;
    lt_pel_t  e;
    uint32_t  n = rdbin("tests/kernels/ggml_ct1d.ptx", TXT, sizeof TXT - 1u);

    if (n == 0u) return LT_ETRUNC;
    TXT[n] = '\0';
    if (lt_pmod(&PM, TXT, n) != LT_OK) return LT_EBAD;
    if (PM.nfn != 1u || PM.fns[0].nparam != CT_NP) return LT_EBAD;
    if (lt_pseek(&PM, 0u, &lx) != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    for (uint32_t k = 0; k < LT_MAX_BINS; k++) {
        lt_res_t r = lt_pel(&lx, &e);

        if (r != LT_OK) return r;
        if (e.kind == LT_PE_END) break;
        r = lt_pemit(b, &VM, &PM.fns[0], &e);
        if (r != LT_OK) return r;
    }
    return lt_bfix(b);
}

static void ctargs(uint64_t k, uint64_t i, uint64_t d)
{
    CTA[0]  = (uint64_t)CT_S0; CTA[1]  = (uint64_t)CT_P0;
    CTA[2]  = (uint64_t)CT_D0; CTA[3]  = CT_OE;
    CTA[4]  = CT_K;            CTA[5]  = CT_CO;
    CTA[6]  = CT_CI;           CTA[7]  = 1u;
    CTA[8]  = CT_L;            CTA[9]  = CT_CI;
    CTA[10] = CT_PL;           CTA[11] = 1u;
    CTA[12] = CT_OL;           CTA[13] = CT_CO;
    CTA[14] = CT_PL;           CTA[15] = 1u;
    CTA[16] = k;               CTA[17] = i;
    CTA[18] = d;
}

static int ctx86(void)
{
    ctargs((uint64_t)(uintptr_t)CTK, (uint64_t)(uintptr_t)CTI,
           (uint64_t)(uintptr_t)CTO);
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = CT_LSZ;
    LN.lsz[1] = 1u;
    LN.lsz[2] = 1u;
    LN.gsz[0] = CT_GSZ;
    LN.gsz[1] = 1u;
    LN.gsz[2] = 1u;
    for (uint32_t k = 0; k < CT_NP; k++) LN.arg[k] = CTA[k];
    for (uint32_t g = 0; g < CT_GSZ; g++) {
        LN.gid[0] = g;
        if (lt_xrun(&X, &LN) != LT_OK) return 0;
    }
    return 1;
}

static int ctcard(void)
{
    CUdptr  dk = 0, di = 0, dd = 0;
    void   *mod = NULL, *fn = NULL;
    size_t  sz = sizeof CTB;
    void   *xtra[5];

    if (f_aloc(&dk, sizeof CTK) != 0 || f_aloc(&di, sizeof CTI) != 0)
        return 0;
    if (f_aloc(&dd, sizeof CTO) != 0) return 0;
    if (f_h2d(dk, CTK, sizeof CTK) != 0 || f_h2d(di, CTI, sizeof CTI) != 0)
        return 0;
    if (f_h2d(dd, CTO, sizeof CTO) != 0) return 0;
    if (f_modl(&mod, CUB) != 0) return 0;
    if (f_func(&fn, mod, CT_NM) != 0) return 0;
    ctargs(dk, di, dd);
    for (uint32_t k = 0; k < CT_NP; k++) memcpy(CTB + k * 8u, &CTA[k], 8u);
    xtra[0] = (void *)(uintptr_t)1u;
    xtra[1] = CTB;
    xtra[2] = (void *)(uintptr_t)2u;
    xtra[3] = &sz;
    xtra[4] = (void *)(uintptr_t)0u;
    if (f_lnch(fn, CT_GSZ, 1u, 1u, CT_LSZ, 1u, 1u, NM.k.smem, NULL, NULL,
               xtra) != 0)
        return 0;
    if (f_sync() != 0) return 0;
    return f_d2h(CTO, dd, sizeof CTO) == 0;
}

static void gst29(void)
{
    uint32_t len = 0u;

    lt_wclr();
    CHEQI(ctlower(&B), LT_OK);
    CHNE(B.nins, 0u);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    lt_sini(&SM); CHEQI(lt_semit(&SM, &B), LT_OK);
    CHEQI(emspv(&B), LT_OK);
    CHEQI(emamd1(&B, LT_G_GFX1100), LT_OK);
    CHEQI(emnv(&B, CT_NM, CT_NP, &len), LT_OK);
    CHNE(len, 0u);
    prwhy();
    CHEQ(lt_wn(), 0u);
    printf("  ptx  %u instructions, %u values, %u parameters\n", B.nins,
           B.nval, PM.fns[0].nparam);
    printf("  x86 %u bytes, a64 %u words, spv %u words, amd %u bytes, nv %u bytes\n",
           X.clen, SM.clen, KM.nword, AM.clen, len);
    PASS();
}
TH_REG("gst", 29, "a ggml kernel Booth compiled lowers and five hosts take it", gst29)

static void gst30(void)
{
    uint32_t len = 0u;

    NEEDNV();
    ctseed();
    CHEQI(ctlower(&B), LT_OK);
    CHEQI(emnv(&B, CT_NM, CT_NP, &len), LT_OK);
    CHNE(len, 0u);
    CHECK(ctcard());
    CHECK(ctagree());
    PASS();
}
TH_REG("gst", 30, "the ggml kernel runs on this card and holds the dot bound", gst30)

static void gst31(void)
{
    NEEDX86();
    ctseed();
    CHEQI(ctlower(&B), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    CHECK(ctx86());
    CHECK(ctagree());
    PASS();
}
TH_REG("gst", 31, "the same ggml kernel answers on the x86 host", gst31)

static void gst32(void)
{
    uint32_t bad = 0u, len = 0u;

    NEEDX86();
    NEEDNV();
    ctseed();
    CHEQI(ctlower(&B), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    CHECK(ctx86());
    memcpy(CTV, CTO, sizeof CTO);
    ctseed();
    CHEQI(emnv(&B, CT_NM, CT_NP, &len), LT_OK);
    CHECK(ctcard());
    for (uint32_t k = 0; k < CT_OE; k++) {
        if (mbits(CTV[k]) == mbits(CTO[k])) continue;
        if (bad++ < 4u)
            printf("  [%u]: x86 %.9g, card %.9g\n", k, (double)CTV[k],
                   (double)CTO[k]);
    }
    printf("  %u of %u differ\n", bad, CT_OE);
    CHEQ(bad, 0u);
    PASS();
}
TH_REG("gst", 32, "x86 and the card agree bit for bit on the ggml kernel", gst32)

/* ---- One MFMA tile ---- */

#define FM_W  64u
#define FM_H  (FM_W * 4u)
#define FM_E  (32u * 32u)

static uint16_t FMA[FM_H], FMB[FM_H];
static float    FMO[FM_E], FMR[FM_E];

static uint16_t hint(uint32_t v)
{
    uint32_t p = 0u;

    if (v == 0u) return 0u;
    while (p < 10u && (v >> (p + 1u)) != 0u) p++;
    return (uint16_t)(((15u + p) << 10) | ((v - (1u << p)) << (10u - p)));
}

static void fmput(uint16_t *dst, uint32_t l, uint32_t e, uint16_t h)
{
    /* per cdna3-isa 7.1.4 */
    dst[(l * 2u + e / 2u) * 2u + (e % 2u)] = h;
}

static void fmseed(uint32_t m, uint32_t k)
{
    uint32_t kl = k / (FM_W / m);

    memset(FMA, 0, sizeof FMA);
    memset(FMB, 0, sizeof FMB);
    memset(FMO, 0, sizeof FMO);
    for (uint32_t i = 0; i < m; i++)
        for (uint32_t q = 0; q < k; q++) {
            /* per cdna3-isa 7.1.4.1 */
            fmput(FMA, i + m * (q / kl), q % kl, hint((i + q) % 7u));
            fmput(FMB, i + m * (q / kl), q % kl, hint((q * 3u + i) % 5u));
        }
    for (uint32_t i = 0; i < m; i++)
        for (uint32_t j = 0; j < m; j++) {
            float s = 0.0f;

            for (uint32_t q = 0; q < k; q++)
                s += (float)((i + q) % 7u) * (float)((q * 3u + j) % 5u);
            FMR[i * m + j] = s;
        }
}

static uint32_t fmjudge(uint32_t m, uint32_t cb)
{
    uint32_t nd = m * m / FM_W;
    uint32_t bad = 0u;

    for (uint32_t l = 0; l < FM_W; l++)
        for (uint32_t e = 0; e < nd; e++) {
            /* per cdna3-isa 7.1.4.2 */
            uint32_t i = cb * (e / 4u) + 4u * (l / m) + (e % 4u);
            float    w = FMR[i * m + (l % m)];

            if (mbits(FMO[l * nd + e]) == mbits(w)) continue;
            if (bad < 4u)
                printf("  lane %u item %u: %.9g, wanted %.9g\n", l, e,
                       (double)FMO[l * nd + e], (double)w);
            bad++;
        }
    return bad;
}

static lt_res_t fmlower(lt_blk_t *b, const char *nm)
{
    lt_gkd_t kd;
    uint32_t n = rdbin("tests/kernels/mfma_942.hsaco", IMG, sizeof IMG);

    if (n == 0u) return LT_ETRUNC;
    if (lt_load(&M, IMG, n) != LT_OK) return LT_EBAD;
    if (lt_gtgt(M.eflags) != LT_G_GFX942) return LT_EISA;
    if (lt_gkd(&kd, &M, nm) != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    lt_glini(&GW, b, &VM, LT_G_GFX942);
    return lt_gkern(&GW, IMG + kd.code, kd.size, &kd);
}

static uint32_t fmcount(const lt_blk_t *b)
{
    uint32_t n = 0u;

    for (uint32_t k = 0; k < b->nins; k++)
        if (b->ins[k].op == (uint8_t)LT_IR_MATMUL) n++;
    return n;
}

static uint32_t mfmas(const lt_amod_t *a)
{
    uint32_t n = 0u;

    for (uint32_t k = 0; k + 8u <= a->clen; k += 4u) {
        uint32_t w = (uint32_t)a->code[k + 3u] << 24
                   | (uint32_t)a->code[k + 2u] << 16;

        /* per cdna3-isa 13.3.6.1 */
        if ((w >> 23) == 0x1A7u) { n++; k += 4u; }
    }
    return n;
}

static uint32_t fmwhy(void)
{
    const lt_wrec_t *r = lt_wat(0u);

    return r != NULL ? r->code : 0u;
}

static int fmrun(const void *a, const void *bb)
{
    uint64_t k[3];

    k[0] = (uint64_t)(uintptr_t)FMO;
    k[1] = (uint64_t)(uintptr_t)a;
    k[2] = (uint64_t)(uintptr_t)bb;
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = FM_W;
    LN.lsz[1] = 1u;
    LN.lsz[2] = 1u;
    LN.gsz[0] = 1u;
    LN.gsz[1] = 1u;
    LN.gsz[2] = 1u;
    LN.arg[0] = (uint64_t)(uintptr_t)k;
    return lt_xrun(&X, &LN) == LT_OK;
}

static int fmx86(void)
{
    return fmrun(FMA, FMB);
}

static void fmruns(const char *nm, uint32_t m, uint32_t k, uint32_t cb)
{
    NEEDX86();
    fmseed(m, k);
    CHEQI(fmlower(&B, nm), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    CHEQ(X.nerr, 0u);
    CHECK(fmx86());
    CHEQ(fmjudge(m, cb), 0u);
    printf("  x86 %u bytes, %u matmul, %ux%ux%u exact\n", X.clen,
           fmcount(&B), m, m, k);
    PASS();
}

static void gst34(void)
{
    lt_wclr();
    CHEQI(fmlower(&B, "mfma_tile"), LT_OK);
    CHEQ(B.wave, FM_W);
    prwhy();
    CHEQ(lt_wn(), 0u);
    CHEQ(fmcount(&B), 4u);
    lt_wclr();
    CHEQI(fmlower(&B, "mfma_big"), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQ(fmcount(&B), 16u);
    printf("  gcn  %u instructions, %u values, %u matmul\n", B.nins, B.nval,
           fmcount(&B));
    PASS();
}
TH_REG("gst", 34, "a gfx942 MFMA lowers to one matmul an accumulator register", gst34)

static void gst35(void) { fmruns("mfma_tile", 16u, 16u, 16u); }
TH_REG("gst", 35, "a 16x16x16 MFMA runs on the x86 host and answers the matrix", gst35)

static void gst36(void) { fmruns("mfma_big", 32u, 8u, 8u); }
TH_REG("gst", 36, "a 32x32x8 MFMA answers it too, on the other accumulator layout", gst36)

static void gst37(void)
{
    uint32_t len = 0u;

    CHEQI(fmlower(&B, "mfma_tile"), LT_OK);
    lt_sini(&SM); CHEQI(lt_semit(&SM, &B), LT_OK);
    lt_wclr();
    CHEQI(emspv(&B), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQI(emamd1(&B, LT_G_GFX942), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQI(emnv(&B, "mfma_tile", 1u, &len), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQ(mfmas(&AM), 1u);
    printf("  a64 %u words, spv %u words, gfx942 %u bytes and one MFMA\n",
           SM.clen, KM.nword, AM.clen);
    PASS();
}
TH_REG("gst", 37, "every host takes the gfx942 MFMA, matrix hardware or not", gst37)

static void gst38(void)
{
    NEEDX86();
    fmseed(16u, 16u);
    lt_wclr();
    CHEQI(fmlower(&B, "mfma_half"), LT_OK);
    CHEQ(lt_wn(), 0u);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    CHECK(fmx86());
    /* per cdna3-isa 7.1.2 */
    for (uint32_t l = 0; l < FM_W; l++)
        CHEQX(mbits(FMO[l * 4u]), mbits(FMR[4u * (l / 16u) * 16u + l % 16u]));
    PASS();
}
TH_REG("gst", 38, "an MFMA under a narrowed wave has every lane all the same", gst38)

static int32_t FMI[FM_E];
static uint8_t FMC[FM_W * 4u], FMD[FM_W * 4u];

static void fiseed(void)
{
    memset(FMC, 0, sizeof FMC);
    memset(FMD, 0, sizeof FMD);
    memset(FMI, 0, sizeof FMI);
    for (uint32_t i = 0; i < 16u; i++)
        for (uint32_t q = 0; q < 16u; q++) {
            /* per cdna3-isa 7.1.4.1 */
            FMC[(i + 16u * (q / 4u)) * 4u + q % 4u] = (uint8_t)((i + q) % 7u);
            FMD[(i + 16u * (q / 4u)) * 4u + q % 4u] =
                (uint8_t)(int8_t)-(int32_t)((q * 3u + i) % 5u);
        }
}

static uint32_t fijudge(void)
{
    uint32_t bad = 0u;

    for (uint32_t l = 0; l < FM_W; l++)
        for (uint32_t e = 0; e < 4u; e++) {
            /* per cdna3-isa 7.1.4.2 */
            uint32_t i = 4u * (l / 16u) + e;
            int32_t  w = 0;

            for (uint32_t q = 0; q < 16u; q++)
                w -= (int32_t)((i + q) % 7u) * (int32_t)((q * 3u + l % 16u) % 5u);
            if (FMI[l * 4u + e] == w) continue;
            if (bad < 4u)
                printf("  lane %u item %u: %d, wanted %d\n", l, e,
                       FMI[l * 4u + e], w);
            bad++;
        }
    return bad;
}

static lt_res_t filower(lt_blk_t *b)
{
    lt_gkd_t kd;
    uint32_t n = rdbin("tests/kernels/mfma_90a.hsaco", IMG, sizeof IMG);

    if (n == 0u) return LT_ETRUNC;
    if (lt_load(&M, IMG, n) != LT_OK) return LT_EBAD;
    if (lt_gtgt(M.eflags) != LT_G_GFX90A) return LT_EISA;
    if (lt_gkd(&kd, &M, "mfma_i8") != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    lt_glini(&GW, b, &VM, LT_G_GFX90A);
    return lt_gkern(&GW, IMG + kd.code, kd.size, &kd);
}

static void firun(uint64_t *k)
{
    k[0] = (uint64_t)(uintptr_t)FMI;
    k[1] = (uint64_t)(uintptr_t)FMC;
    k[2] = (uint64_t)(uintptr_t)FMD;
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = FM_W; LN.lsz[1] = 1u; LN.lsz[2] = 1u;
    LN.gsz[0] = 1u; LN.gsz[1] = 1u; LN.gsz[2] = 1u;
    LN.arg[0] = (uint64_t)(uintptr_t)k;
}

static void gst39(void)
{
    uint64_t k[3];

    NEEDX86();
    fiseed();
    lt_wclr();
    CHEQI(filower(&B), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQ(fmcount(&B), 4u);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    firun(k);
    CHEQI(lt_xrun(&X, &LN), LT_OK);
    CHEQ(fijudge(), 0u);
    printf("  x86 %u bytes, gfx90a 16x16x16 i8 exact and signed\n", X.clen);
    PASS();
}
TH_REG("gst", 39, "the same shape at i8 on gfx90a, added as a spec row", gst39)

static float FSA[FM_W], FSB[FM_W];

static void fsseed(void)
{
    memset(FSA, 0, sizeof FSA);
    memset(FSB, 0, sizeof FSB);
    memset(FMO, 0, sizeof FMO);
    for (uint32_t i = 0; i < 16u; i++)
        for (uint32_t q = 0; q < 4u; q++) {
            /* per cdna3-isa 7.1.4.1 */
            FSA[i + 16u * q] = (float)((i + q) % 7u);
            FSB[i + 16u * q] = (float)((q * 3u + i) % 5u);
        }
    for (uint32_t i = 0; i < 16u; i++)
        for (uint32_t j = 0; j < 16u; j++) {
            float t = 0.0f;

            for (uint32_t q = 0; q < 4u; q++)
                t += (float)((i + q) % 7u) * (float)((q * 3u + j) % 5u);
            FMR[i * 16u + j] = t;
        }
}

static void gst40(void)
{
    uint64_t k[3];

    NEEDX86();
    fsseed();
    CHEQI(fmlower(&B, "mfma_sgl"), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    k[0] = (uint64_t)(uintptr_t)FMO;
    k[1] = (uint64_t)(uintptr_t)FSA;
    k[2] = (uint64_t)(uintptr_t)FSB;
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = FM_W; LN.lsz[1] = 1u; LN.lsz[2] = 1u;
    LN.gsz[0] = 1u; LN.gsz[1] = 1u; LN.gsz[2] = 1u;
    LN.arg[0] = (uint64_t)(uintptr_t)k;
    CHEQI(lt_xrun(&X, &LN), LT_OK);
    CHEQ(fmjudge(16u, 16u), 0u);
    printf("  x86 %u bytes, 16x16x4 f32 exact, one register of A a lane\n",
           X.clen);
    PASS();
}
TH_REG("gst", 40, "the f32 shape, where a lane holds one element of A", gst40)

/* ---- The same tile on the card ---- */

static float FMV[FM_E];

static int fmcard(const char *nm, void *out, uint32_t osz, const void *a,
                  uint32_t asz, const void *bb, uint32_t bsz)
{
    CUdptr   dd = 0, da = 0, db = 0, dk = 0;
    void    *mod = NULL, *fn = NULL;
    void    *xtra[5];
    uint64_t k[3];
    uint8_t  blk[8];
    size_t   sz = 8u;

    if (f_aloc(&dd, osz) != 0 || f_aloc(&da, asz) != 0) return 0;
    if (f_aloc(&db, bsz) != 0 || f_aloc(&dk, sizeof k) != 0) return 0;
    if (f_h2d(dd, out, osz) != 0 || f_h2d(da, a, asz) != 0) return 0;
    if (f_h2d(db, bb, bsz) != 0) return 0;
    k[0] = dd; k[1] = da; k[2] = db;
    if (f_h2d(dk, k, sizeof k) != 0) return 0;
    memcpy(blk, &dk, 8u);
    if (f_modl(&mod, CUB) != 0) return 0;
    if (f_func(&fn, mod, nm) != 0) return 0;
    xtra[0] = (void *)(uintptr_t)1u;
    xtra[1] = blk;
    xtra[2] = (void *)(uintptr_t)2u;
    xtra[3] = &sz;
    xtra[4] = (void *)(uintptr_t)0u;
    if (f_lnch(fn, 1u, 1u, 1u, FM_W, 1u, 1u, NM.k.smem, NULL, NULL, xtra) != 0)
        return 0;
    if (f_sync() != 0) return 0;
    return f_d2h(out, dd, osz) == 0;
}

static uint32_t fmdiff(uint32_t ne)
{
    uint32_t bad = 0u;

    for (uint32_t k = 0; k < ne; k++) {
        if (mbits(FMV[k]) == mbits(FMO[k])) continue;
        if (bad < 4u)
            printf("  [%u]: x86 %.9g, card %.9g\n", k, (double)FMV[k],
                   (double)FMO[k]);
        bad++;
    }
    return bad;
}

static void fmboth(const char *nm, uint32_t m, uint32_t k, uint32_t cb,
                   const void *a, uint32_t asz, const void *bb, uint32_t bsz)
{
    uint32_t len = 0u;

    NEEDX86();
    NEEDNV();
    CHEQI(fmlower(&B, nm), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    CHECK(fmrun(a, bb));
    CHEQ(fmjudge(m, cb), 0u);
    memcpy(FMV, FMO, sizeof FMO);
    memset(FMO, 0, sizeof FMO);
    CHEQI(emnv(&B, nm, 1u, &len), LT_OK);
    CHECK(fmcard(nm, FMO, (uint32_t)sizeof FMO, a, asz, bb, bsz));
    CHEQ(fmjudge(m, cb), 0u);
    CHEQ(fmdiff(m * m), 0u);
    printf("  card %u bytes, %u smem, %ux%ux%u exact against x86\n", NM.clen,
           NM.k.smem, m, m, k);
}

/* ---- Reading another lane ---- */

#define DP_W  64u
#define DP_N  16u
#define DP_R  6u

static uint32_t DIN[DP_W], DOUT[DP_N * DP_W];

static int32_t dpsrc(uint32_t c, uint32_t l)
{
    uint32_t r = l & 15u, n = c & 15u;

    /* per cdna3-isa 13.3.9 */
    if (c <= 0xFFu)  return (int32_t)((l & 0x3Cu) + ((c >> ((l & 3u) * 2u)) & 3u));
    if (c <= 0x10Fu) return r < 16u - n ? (int32_t)(l + n) : -1;
    if (c <= 0x11Fu) return r >= n ? (int32_t)(l - n) : -1;
    if (c <= 0x12Fu) return (int32_t)(r >= n ? l - n : l + 16u - n);
    if (c == 0x130u) return l < DP_W - 1u ? (int32_t)(l + 1u) : -1;
    if (c == 0x134u) return (int32_t)(l < DP_W - 1u ? l + 1u : 0u);
    if (c == 0x138u) return l > 0u ? (int32_t)(l - 1u) : -1;
    if (c == 0x13Cu) return (int32_t)(l > 0u ? l - 1u : DP_W - 1u);
    if (c == 0x140u) return (int32_t)((l & ~15u) + (15u - r));
    if (c == 0x141u) return (int32_t)((l & ~7u) + (7u - (l & 7u)));
    if (c == 0x142u) return l > 15u ? (int32_t)((l & 0x30u) - 1u) : -1;
    if (c == 0x143u) return l > 31u ? (int32_t)((l & 0x20u) - 1u) : -1;
    if (c <= 0x15Fu) return (int32_t)((l & ~15u) + n);
    return (int32_t)((l & ~15u) + (r ^ n));
}

static int32_t dp8src(uint32_t s, uint32_t l)
{
    /* per rdna2-isa 13.3.10 */
    return (int32_t)((l & ~7u) + ((s >> ((l & 7u) * 3u)) & 7u));
}

static uint32_t dpref(uint32_t k, uint32_t l)
{
    static const uint32_t CTL[13] = { 0x01B, 0x04A, 0x104, 0x111, 0x123,
                                      0x140, 0x141, 0x142, 0x143, 0x130,
                                      0x138, 0x134, 0x13C };
    uint32_t v = DIN[l];
    int32_t  s;

    if (k < 13u) { s = dpsrc(CTL[k], l); return s < 0 ? 0u : DIN[s]; }
    if (k == 13u) { s = dpsrc(0x115u, l); return s < 0 ? (0xDEAD0000u | l)
                                                       : DIN[s]; }
    if (k == 14u) return ((v >> 8) & 0xFFu) + (v & 0xFFFFu);
    return 0x5678u | ((((v >> 16) & 0xFFu) + ((v >> 24) & 0xFFu)) << 16);
}

static uint32_t d8pack(const uint8_t *sel)
{
    uint32_t v = 0u;

    /* per rdna2-isa 13.3.10 */
    for (uint32_t k = 0; k < 8u; k++) v |= (uint32_t)sel[k] << (k * 3u);
    return v;
}

static uint32_t dprref(uint32_t k, uint32_t l)
{
    static const uint32_t CTL[4] = { 0x155, 0x165, 0x150, 0x16F };
    static const uint8_t  S0[8] = { 7u, 6u, 5u, 4u, 3u, 2u, 1u, 0u };
    static const uint8_t  S1[8] = { 1u, 1u, 3u, 3u, 5u, 5u, 7u, 7u };
    int32_t s;

    if (k < 4u) { s = dpsrc(CTL[k], l); return s < 0 ? 0u : DIN[s]; }
    return DIN[dp8src(d8pack(k == 4u ? S0 : S1), l)];
}

static lt_res_t dplow(lt_blk_t *b, const char *path, const char *nm,
                      lt_gtgt_t want)
{
    lt_gkd_t kd;
    uint32_t n = rdbin(path, IMG, sizeof IMG);

    if (n == 0u) return LT_ETRUNC;
    if (lt_load(&M, IMG, n) != LT_OK) return LT_EBAD;
    if (lt_gtgt(M.eflags) != want) return LT_EISA;
    if (lt_gkd(&kd, &M, nm) != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    lt_glini(&GW, b, &VM, want);
    return lt_gkern(&GW, IMG + kd.code, kd.size, &kd);
}

static int dpx86(uint32_t ns)
{
    uint64_t k[2];

    for (uint32_t l = 0; l < DP_W; l++) DIN[l] = 0x03020100u + l * 0x01010101u;
    memset(DOUT, 0, sizeof DOUT);
    k[0] = (uint64_t)(uintptr_t)DOUT;
    k[1] = (uint64_t)(uintptr_t)DIN;
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = DP_W; LN.lsz[1] = 1u; LN.lsz[2] = 1u;
    LN.gsz[0] = 1u; LN.gsz[1] = 1u; LN.gsz[2] = 1u;
    LN.arg[0] = (uint64_t)(uintptr_t)k;
    (void)ns;
    return lt_xrun(&X, &LN) == LT_OK;
}

static uint32_t dpcount(const lt_blk_t *b)
{
    uint32_t n = 0u;

    for (uint32_t k = 0; k < b->nins; k++)
        if (b->ins[k].op == (uint8_t)LT_IR_LPERM) n++;
    return n;
}

static uint32_t dpjudge(uint32_t ns, int rdna)
{
    uint32_t bad = 0u;

    for (uint32_t k = 0; k < ns; k++)
        for (uint32_t l = 0; l < DP_W; l++) {
            uint32_t w = rdna != 0 ? dprref(k, l) : dpref(k, l);

            if (DOUT[k * DP_W + l] == w) continue;
            if (bad < 6u)
                printf("  slot %u lane %u: %08x, wanted %08x\n", k, l,
                       DOUT[k * DP_W + l], w);
            bad++;
        }
    return bad;
}

static void dpruns(const char *path, const char *nm, lt_gtgt_t t, uint32_t ns,
                   int rdna)
{
    NEEDX86();
    lt_wclr();
    CHEQI(dplow(&B, path, nm, t), LT_OK);
    prwhy();
    CHEQ(lt_wn(), 0u);
    CHEQ(B.wave, DP_W);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    CHEQ(X.nerr, 0u);
    CHECK(dpx86(ns));
    CHEQ(dpjudge(ns, rdna), 0u);
    printf("  x86 %u bytes, %u lperm, %u controls exact over %u lanes\n",
           X.clen, dpcount(&B), ns, DP_W);
    PASS();
}

static void gst41(void)
{
    fsseed();
    fmboth("mfma_sgl", 16u, 4u, 16u, FSA, (uint32_t)sizeof FSA, FSB,
           (uint32_t)sizeof FSB);
}
TH_REG("gst", 41, "a CDNA 16x16x4 f32 MFMA runs on the NVIDIA card", gst41)

static void gst42(void)
{
    fmseed(16u, 16u);
    fmboth("mfma_tile", 16u, 16u, 16u, FMA, (uint32_t)sizeof FMA, FMB,
           (uint32_t)sizeof FMB);
}
TH_REG("gst", 42, "the f16 tile too, four halves a lane out of shared", gst42)

static void gst43(void)
{
    fmseed(32u, 8u);
    fmboth("mfma_big", 32u, 8u, 8u, FMA, (uint32_t)sizeof FMA, FMB,
           (uint32_t)sizeof FMB);
}
TH_REG("gst", 43, "and the 32x32x8 shape, sixteen accumulators a lane", gst43)

static int32_t FIV[FM_E];

static void gst44(void)
{
    uint64_t k[3];
    uint32_t len = 0u, bad = 0u;

    NEEDX86();
    NEEDNV();
    fiseed();
    CHEQI(filower(&B), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    firun(k);
    CHEQI(lt_xrun(&X, &LN), LT_OK);
    CHEQ(fijudge(), 0u);
    memcpy(FIV, FMI, sizeof FMI);
    memset(FMI, 0, sizeof FMI);
    CHEQI(emnv(&B, "mfma_i8", 1u, &len), LT_OK);
    CHECK(fmcard("mfma_i8", FMI, (uint32_t)sizeof FMI, FMC,
                 (uint32_t)sizeof FMC, FMD, (uint32_t)sizeof FMD));
    CHEQ(fijudge(), 0u);
    for (uint32_t q = 0; q < FM_W * 4u; q++)
        if (FIV[q] != FMI[q]) bad++;
    CHEQ(bad, 0u);
    printf("  card %u bytes, 16x16x16 i8 exact and signed\n", NM.clen);
    PASS();
}
TH_REG("gst", 44, "the i8 shape too, sign extended a byte at a time", gst44)

static void fpseed(void)
{
    memset(FMO, 0, sizeof FMO);
    for (uint32_t q = 0; q < FM_W; q++) {
        FSA[q] = pat(q * 8191u + 1u);
        FSB[q] = pat(q * 65537u + 3u);
    }
}

static void gst45(void)
{
    uint32_t len = 0u;

    NEEDX86();
    NEEDNV();
    fpseed();
    CHEQI(fmlower(&B, "mfma_sgl"), LT_OK);
    lt_xini(&X); CHEQI(lt_xemit(&X, &B), LT_OK);
    CHECK(fmrun(FSA, FSB));
    memcpy(FMV, FMO, sizeof FMO);
    memset(FMO, 0, sizeof FMO);
    CHEQI(emnv(&B, "mfma_sgl", 1u, &len), LT_OK);
    CHECK(fmcard("mfma_sgl", FMO, (uint32_t)sizeof FMO, FSA,
                 (uint32_t)sizeof FSA, FSB, (uint32_t)sizeof FSB));
    CHEQ(fmdiff(16u * 16u), 0u);
    printf("  256 products that round, x86 and card agree bit for bit\n");
    PASS();
}
TH_REG("gst", 45, "inputs that round, so the summation order has to match", gst45)

static void gst46(void)
{
    dpruns("tests/kernels/dpp_942.hsaco", "dpp_mix", LT_G_GFX942, DP_N, 0);
}
TH_REG("gst", 46, "every gfx9 DPP control and both SDWA sides answer on x86", gst46)

static void gst47(void)
{
    dpruns("tests/kernels/dpp_1100.hsaco", "dpp_rdna", LT_G_GFX1100, DP_R, 1);
}
TH_REG("gst", 47, "row_share, row_xmask and DPP8 answer on x86 at gfx1100", gst47)

static void gst48(void)
{
    uint32_t len = 0u;

    CHEQI(dplow(&B, "tests/kernels/dpp_942.hsaco", "dpp_mix", LT_G_GFX942), LT_OK);
    CHEQ(dpcount(&B), 14u);
    lt_wclr(); CHEQI(emamd1(&B, LT_G_GFX942), LT_OK);
    CHEQ(lt_wn(), 0u);
    lt_wclr(); CHEQI(emspv(&B), LT_OK);
    CHEQ(lt_wn(), 0u);
    lt_wclr(); (void)emnv(&B, "dpp_mix", 1u, &len);
    CHEQ(fmwhy(), (uint32_t)LT_W_BADWIDTH);
    lt_wclr();
    printf("  amd and spv take all 14, nv refuses the wave by name\n");
    PASS();
}
TH_REG("gst", 48, "the host with no wide lane permutation refuses it by name", gst48)

static void gst49(void)
{
    CHEQI(fmlower(&B, "mfma_tile"), LT_OK);
    lt_wclr();
    CHNE(emamd1(&B, LT_G_GFX1100), LT_OK);
    CHEQ(fmwhy(), (uint32_t)LT_W_BADWIDTH);
    lt_wclr();
    B.wave = 32u;
    CHNE(emamd1(&B, LT_G_GFX1100), LT_OK);
    CHEQ(fmwhy(), (uint32_t)LT_W_MATLAY);
    printf("  %s\n", lt_wtext((uint16_t)LT_W_MATLAY));
    lt_wclr();
    PASS();
}
TH_REG("gst", 49, "a CDNA fragment is not how gfx1100 holds one, so it says so", gst49)

static void gst50(void)
{
    lt_wclr();
    CHEQI(filower(&B), LT_OK);
    CHNE(emamd1(&B, LT_G_GFX942), LT_OK);
    CHEQ(fmwhy(), (uint32_t)LT_W_NOMATRIX);
    lt_wclr();
    CHEQI(emspv(&B), LT_OK);
    CHEQ(lt_wn(), 0u);
    printf("  gfx942 has no opcode for the gfx90a shape, SPIR-V needs none\n");
    PASS();
}
TH_REG("gst", 50, "a shape gfx942 dropped refuses there and lowers on SPIR-V", gst50)

static void mkmm(lt_blk_t *b, int gap)
{
    int32_t a[4], c[4], u, v;

    lt_bini(b);
    b->wave = 64u;
    u = lt_bval(b);
    (void)lt_bemit(b, LT_IR_CONST, LT_IT_B64, &u, 1u, 1, 0u);
    v = lt_bval(b);
    (void)lt_bemit(b, LT_IR_CONST, LT_IT_B64, &v, 1u, 1, 0u);
    for (uint32_t e = 0; e < 4u && !gap; e++) {
        c[e] = lt_bval(b);
        (void)lt_bemit(b, LT_IR_CONST, LT_IT_F32, &c[e], 1u, 0, 0u);
    }
    for (uint32_t e = 0; e < 4u; e++) {
        if (gap) {
            c[e] = lt_bval(b);
            (void)lt_bemit(b, LT_IR_CONST, LT_IT_F32, &c[e], 1u, 0, 0u);
        }
        a[0] = lt_bval(b);
        a[1] = u;
        a[2] = v;
        a[3] = c[e];
        (void)lt_bemit(b, LT_IR_MATMUL, LT_IT_F32, a, 4u,
                       LT_MMPACK(LT_MX_M16N16K16F16, e), 0u);
    }
    (void)lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void gst51(void)
{
    lt_wclr();
    mkmm(&B, 0);
    CHEQI(emamd1(&B, LT_G_GFX942), LT_OK);
    CHEQ(mfmas(&AM), 1u);
    mkmm(&B, 1);
    CHEQI(emamd1(&B, LT_G_GFX942), LT_OK);
    CHEQ(mfmas(&AM), 4u);
    CHEQ(lt_wn(), 0u);
    printf("  an accumulator defined inside the run costs four MFMA, not one\n");
    PASS();
}
TH_REG("gst", 51, "a run whose accumulator arrives late is not fused", gst51)

/* ---- fminnum, fmaxnum, fclass and lperm against the card ---- */

#define NW_N  64u
#define NW_M  0x30Bu
#define NW_FB 0xDEAD0000u

static uint32_t NWA[NW_N], NWB[NW_N], NWO[NW_N * 4u], NWV[NW_N * 4u];
static uint64_t NWK[3];

static const uint32_t NWSEED[16] = {
    0x00000000u, 0x80000000u, 0x7F800000u, 0xFF800000u,
    0x7FC00000u, 0x7F800001u, 0x00000001u, 0x807FFFFFu,
    0x3F800000u, 0xBF800000u, 0x40490FDBu, 0xC0490FDBu,
    0x00800000u, 0x80800000u, 0x7F7FFFFFu, 0xFF7FFFFFu
};

static void nwseed(void)
{
    for (uint32_t k = 0; k < NW_N; k++) {
        NWA[k] = NWSEED[k % 16u];
        NWB[k] = NWSEED[(k / 4u + 5u) % 16u];
    }
    memset(NWO, 0, sizeof NWO);
    memset(NWV, 0, sizeof NWV);
}

static int32_t nwk(int64_t v, lt_itype_t t)
{
    int32_t d = lt_bval(&B);

    if (lt_bemit(&B, LT_IR_CONST, t, &d, 1u, v, 0u) != LT_OK) return LT_V_NONE;
    return d;
}

static int32_t nwb(uint32_t op, lt_itype_t t, int32_t p, int32_t q, int64_t im)
{
    int32_t a[3];

    a[0] = lt_bval(&B);
    a[1] = p;
    a[2] = q;
    if (lt_bemit(&B, op, t, a, 3u, im, 0u) != LT_OK) return LT_V_NONE;
    return a[0];
}

static void nwst(int32_t base, int32_t off, int32_t v, lt_itype_t t)
{
    int32_t a[3];

    a[0] = base; a[1] = off; a[2] = v;
    (void)lt_bemit(&B, LT_IR_STORE, t, a, 3u, 0, 0u);
}

static void nwblk(void)
{
    int32_t p, o, av, bv, i, of, x, y, u, s[4];

    lt_bini(&B);
    B.wave = 32u;
    o = nwk(0, LT_IT_U32);
    p = lt_bval(&B);
    s[0] = p; s[1] = o;
    (void)lt_bemit(&B, LT_IR_ARG, LT_IT_U64, s, 2u, 0, 0u);
    av = nwb(LT_IR_LOAD, LT_IT_B64, p, nwk(8, LT_IT_U64), 0);
    bv = nwb(LT_IR_LOAD, LT_IT_B64, p, nwk(16, LT_IT_U64), 0);
    p  = nwb(LT_IR_LOAD, LT_IT_B64, p, nwk(0, LT_IT_U64), 0);
    s[0] = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_SREG, LT_IT_U32, s, 1u, (int64_t)LT_SR_LID_X, 0u);
    i = lt_bval(&B);
    s[1] = s[0];
    s[0] = i;
    (void)lt_bemit(&B, LT_IR_CVT, LT_IT_U64, s, 2u,
                   LT_CPACK(LT_RM_RNE, LT_IT_U32), 0u);
    of = nwb(LT_IR_IMUL, LT_IT_U64, i, nwk(4, LT_IT_U64), 0);
    x  = nwb(LT_IR_LOAD, LT_IT_F32, av, of, 0);
    y  = nwb(LT_IR_LOAD, LT_IT_F32, bv, of, 0);
    u  = nwb(LT_IR_LOAD, LT_IT_B32, av, of, 0);

    nwst(p, of, nwb(LT_IR_FMINNUM, LT_IT_F32, x, y, 0), LT_IT_F32);
    of = nwb(LT_IR_IADD, LT_IT_U64, of, nwk(NW_N * 4u, LT_IT_U64), 0);
    nwst(p, of, nwb(LT_IR_FMAXNUM, LT_IT_F32, x, y, 0), LT_IT_F32);
    of = nwb(LT_IR_IADD, LT_IT_U64, of, nwk(NW_N * 4u, LT_IT_U64), 0);
    s[0] = lt_bval(&B);
    s[1] = nwb(LT_IR_FCLASS, LT_IT_F32, x, nwk(NW_M, LT_IT_U32), 0);
    s[2] = nwk(1, LT_IT_I32);
    s[3] = nwk(0, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_SEL, LT_IT_I32, s, 4u, 0, 0u);
    nwst(p, of, s[0], LT_IT_I32);
    of = nwb(LT_IR_IADD, LT_IT_U64, of, nwk(NW_N * 4u, LT_IT_U64), 0);
    nwst(p, of, nwb(LT_IR_LPERM, LT_IT_U32, u, nwk(NW_FB, LT_IT_U32),
                    (int64_t)LT_LP_ROWSHR | (1 << 8)), LT_IT_U32);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    (void)lt_bfix(&B);
}

static uint32_t nwdiff(void)
{
    uint32_t bad = 0u;

    for (uint32_t k = 0; k < NW_N * 4u; k++) {
        if (NWV[k] == NWO[k]) continue;
        if (bad < 6u)
            printf("  [%u]: x86 %08x, card %08x\n", k, NWV[k], NWO[k]);
        bad++;
    }
    return bad;
}

static void gst52(void)
{
    uint32_t len = 0u;

    NEEDX86();
    NEEDNV();
    nwseed();
    nwblk();
    CHNE(B.nins, 0u);
    lt_xini(&X);
    lt_wclr();
    if (lt_xemit(&X, &B) != LT_OK) prwhy();
    CHEQ(X.nerr, 0u);
    NWK[0] = (uint64_t)(uintptr_t)NWO;
    NWK[1] = (uint64_t)(uintptr_t)NWA;
    NWK[2] = (uint64_t)(uintptr_t)NWB;
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)NWK;
    LN.lsz[0] = NW_N;
    LN.gsz[0] = 1u;
    CHEQI(lt_xrun(&X, &LN), LT_OK);
    memcpy(NWV, NWO, sizeof NWO);
    memset(NWO, 0, sizeof NWO);

    lt_wclr();
    if (emnv(&B, "numclass", 1u, &len) != LT_OK) prwhy();
    CHEQ(NM.nerr, 0u);
    CHNE(len, 0u);
    CHECK(fmcard("numclass", NWO, (uint32_t)sizeof NWO, NWA,
                 (uint32_t)sizeof NWA, NWB, (uint32_t)sizeof NWB));
    CHEQ(nwdiff(), 0u);
    printf("  card %u bytes, 256 answers agree with x86 bit for bit\n",
           NM.clen);
    PASS();
}
TH_REG("gst", 52, "fminnum, fmaxnum, fclass and lperm agree with x86 on the card", gst52)

static void gst53(void)
{
    static const uint32_t lsz[3] = { NW_N, 1u, 1u };
    lt_res_t rc;

    NEEDX86();
    NEEDVK();
    nwseed();
    nwblk();
    lt_xini(&X);
    lt_wclr();
    if (lt_xemit(&X, &B) != LT_OK) prwhy();
    CHEQ(X.nerr, 0u);
    NWK[0] = (uint64_t)(uintptr_t)NWO;
    NWK[1] = (uint64_t)(uintptr_t)NWA;
    NWK[2] = (uint64_t)(uintptr_t)NWB;
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)NWK;
    LN.lsz[0] = NW_N;
    LN.gsz[0] = 1u;
    CHEQI(lt_xrun(&X, &LN), LT_OK);
    memcpy(NWV, NWO, sizeof NWO);
    memset(NWO, 0, sizeof NWO);

    lt_kini(&KM);
    lt_wclr();
    if (lt_kemit(&KM, &B, lsz) != LT_OK) prwhy();
    CHEQ(KM.nerr, 0u);
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = NW_N;
    LN.gsz[0] = 1u;
    bset(0u, NWK, (uint32_t)sizeof NWK, 0, -1, 0u);
    bset(1u, NWO, (uint32_t)sizeof NWO, -1, 0, 0u);
    bset(2u, NWA, (uint32_t)sizeof NWA, -1, 0, 8u);
    bset(3u, NWB, (uint32_t)sizeof NWB, -1, 0, 16u);
    rc = lt_vkrun(&V, &KM, &LN, BF, 4u);
    if (rc == LT_EISA && fmwhy() == LT_W_BADWIDTH)
        SKIP("the Vulkan device here cannot run this wave width");
    CHEQI(rc, LT_OK);
    CHEQ(nwdiff(), 0u);
    printf("  spir-v %u words, 256 answers agree with x86 bit for bit\n",
           KM.nword);
    PASS();
}
TH_REG("gst", 53, "the same four operations agree through Vulkan", gst53)

static uint32_t wmmas(const lt_amod_t *a)
{
    uint32_t n = 0u;

    for (uint32_t k = 0; k + 8u <= a->clen; k += 4u) {
        uint32_t w = (uint32_t)a->code[k + 3u] << 24
                   | (uint32_t)a->code[k + 2u] << 16;
        uint32_t o = (w >> 16) & 0x7Fu;

        /* per llvm-mc gfx1100 */
        if ((w >> 26) == 0x33u && o >= 0x40u && o <= 0x45u) { n++; k += 4u; }
    }
    return n;
}

static void mkwm(lt_blk_t *b, int gap)
{
    int32_t a[4], c[8], u[4], v[4];

    lt_bini(b);
    b->wave = 32u;
    for (uint32_t k = 0; k < 4u; k++) u[k] = lt_bval(b);
    for (uint32_t k = 0; k < 4u; k++) v[k] = lt_bval(b);
    for (uint32_t k = 0; k < 4u; k++)
        if (!gap || k != 2u)
            (void)lt_bemit(b, LT_IR_CONST, LT_IT_B64, &u[k], 1u, 1, 0u);
    for (uint32_t k = 0; k < 4u; k++)
        (void)lt_bemit(b, LT_IR_CONST, LT_IT_B64, &v[k], 1u, 1, 0u);
    for (uint32_t e = 0; e < 8u; e++) {
        c[e] = lt_bval(b);
        (void)lt_bemit(b, LT_IR_CONST, LT_IT_F32, &c[e], 1u, 0, 0u);
    }
    for (uint32_t e = 0; e < 8u; e++) {
        if (gap && e == 1u)
            (void)lt_bemit(b, LT_IR_CONST, LT_IT_B64, &u[2], 1u, 1, 0u);
        a[0] = lt_bval(b);
        a[1] = u[0];
        a[2] = v[0];
        a[3] = c[e];
        (void)lt_bemit(b, LT_IR_MATMUL, LT_IT_F32, a, 4u,
                       LT_MMPACK(LT_MX_M16N16K16F16R32, e), 0u);
    }
    (void)lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void gst54(void)
{
    lt_wclr();
    mkwm(&B, 0);
    CHEQI(emamd1(&B, LT_G_GFX1100), LT_OK);
    CHEQ(wmmas(&AM), 1u);
    mkwm(&B, 1);
    CHEQI(emamd1(&B, LT_G_GFX1100), LT_OK);
    CHEQ(wmmas(&AM), 8u);
    CHEQ(lt_wn(), 0u);
    printf("  an A run member defined inside the run costs eight WMMA, not one\n");
    PASS();
}
TH_REG("gst", 54, "a run whose A arrives late is not fused either", gst54)

/* ---- A gfx1100 fragment on the x86 host ---- */

#define WM_W 32u
#define WM_N 16u

static uint16_t WMA[WM_W * WM_N];
static uint16_t WMB[WM_W * WM_N];
static float    WMO[WM_W * 8u];
static float    WMR[WM_N * WM_N];

static void wmseed(void)
{
    memset(WMO, 0, sizeof WMO);
    for (uint32_t l = 0; l < WM_W; l++)
        for (uint32_t q = 0; q < WM_N; q++) {
            WMA[l * WM_N + q] = hint(((l % WM_N) + q) % 7u);
            WMB[l * WM_N + q] = hint(((l % WM_N) * 3u + q) % 5u);
        }
    for (uint32_t i = 0; i < WM_N; i++)
        for (uint32_t j = 0; j < WM_N; j++) {
            float s = 0.0f;

            for (uint32_t q = 0; q < WM_N; q++)
                s += (float)((i + q) % 7u) * (float)((j * 3u + q) % 5u);
            WMR[i * WM_N + j] = s;
        }
}

static void wmload(int32_t *r, int32_t base, int32_t of)
{
    int32_t s[3];

    for (uint32_t k = 0; k < 4u; k++) {
        s[0] = r[k];
        s[1] = base;
        s[2] = nwb(LT_IR_IADD, LT_IT_U64, of, nwk(k * 8u, LT_IT_U64), 0);
        (void)lt_bemit(&B, LT_IR_LOAD, LT_IT_B64, s, 3u, 0, 0u);
    }
}

static void wmblk(void)
{
    int32_t p, pa, pb, po, i, of, ua[4], ub[4], d[8], s[4];

    lt_bini(&B);
    B.wave = WM_W;
    s[1] = nwk(0, LT_IT_U32);
    p = lt_bval(&B);
    s[0] = p;
    (void)lt_bemit(&B, LT_IR_ARG, LT_IT_U64, s, 2u, 0, 0u);
    po = nwb(LT_IR_LOAD, LT_IT_B64, p, nwk(0, LT_IT_U64), 0);
    pa = nwb(LT_IR_LOAD, LT_IT_B64, p, nwk(8, LT_IT_U64), 0);
    pb = nwb(LT_IR_LOAD, LT_IT_B64, p, nwk(16, LT_IT_U64), 0);
    s[0] = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_SREG, LT_IT_U32, s, 1u, (int64_t)LT_SR_LID_X, 0u);
    i = lt_bval(&B);
    s[1] = s[0];
    s[0] = i;
    (void)lt_bemit(&B, LT_IR_CVT, LT_IT_U64, s, 2u,
                   LT_CPACK(LT_RM_RNE, LT_IT_U32), 0u);
    of = nwb(LT_IR_IMUL, LT_IT_U64, i, nwk(WM_N * 2u, LT_IT_U64), 0);
    for (uint32_t k = 0; k < 4u; k++) ua[k] = lt_bval(&B);
    for (uint32_t k = 0; k < 4u; k++) ub[k] = lt_bval(&B);
    wmload(ua, pa, of);
    wmload(ub, pb, of);
    for (uint32_t e = 0; e < 8u; e++) {
        s[0] = lt_bval(&B);
        s[1] = ua[0];
        s[2] = ub[0];
        s[3] = nwk(0, LT_IT_F32);
        (void)lt_bemit(&B, LT_IR_MATMUL, LT_IT_F32, s, 4u,
                       LT_MMPACK(LT_MX_M16N16K16F16R32, e), 0u);
        d[e] = s[0];
    }
    for (uint32_t e = 0; e < 8u; e++)
        nwst(po, nwb(LT_IR_IADD, LT_IT_U64, of, nwk(e * 4u, LT_IT_U64), 0),
             d[e], LT_IT_F32);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    (void)lt_bfix(&B);
}

static int wmrun(void)
{
    uint64_t k[3];

    k[0] = (uint64_t)(uintptr_t)WMO;
    k[1] = (uint64_t)(uintptr_t)WMA;
    k[2] = (uint64_t)(uintptr_t)WMB;
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = WM_W;
    LN.lsz[1] = 1u;
    LN.lsz[2] = 1u;
    LN.gsz[0] = 1u;
    LN.gsz[1] = 1u;
    LN.gsz[2] = 1u;
    LN.arg[0] = (uint64_t)(uintptr_t)k;
    return lt_xrun(&X, &LN) == LT_OK;
}

static uint32_t wmjudge(void)
{
    uint32_t bad = 0u;

    for (uint32_t l = 0; l < WM_W; l++)
        for (uint32_t e = 0; e < 8u; e++) {
            /* per rdna3-isa 7.9 */
            uint32_t i = 2u * e + l / WM_N;
            float    w = WMR[i * WM_N + (l % WM_N)];

            if (mbits(WMO[l * 8u + e]) == mbits(w)) continue;
            if (bad < 4u)
                printf("  lane %u item %u: %.9g, wanted %.9g\n", l, e,
                       (double)WMO[l * 8u + e], (double)w);
            bad++;
        }
    return bad;
}

static void gst55(void)
{
    NEEDX86();
    wmseed();
    wmblk();
    CHNE(B.nins, 0u);
    lt_xini(&X);
    lt_wclr();
    CHEQI(lt_xemit(&X, &B), LT_OK);
    CHECK(wmrun());
    CHEQ(wmjudge(), 0u);
    printf("  x86 %u bytes, a 256-bit slice out of a run of four, 256 exact\n",
           X.clen);
    PASS();
}
TH_REG("gst", 55, "the replicated gfx1100 fragment computes on x86 out of a run", gst55)

static void gst56(void)
{
    lt_blk_t *b = &B;
    int32_t   v[2];

    lt_bini(b);
    b->wave = 64u;
    v[0] = lt_bval(b);
    CHNE(v[0], LT_V_NONE);
    CHEQI(lt_bemit(b, LT_IR_CONST, LT_IT_U32, v, 1u, 7, 11u), LT_OK);
    CHEQI(lt_bemit(b, LT_IR_TRAP, LT_IT_NONE, NULL, 0u, 0, 11u), LT_OK);
    CHEQI(lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 11u), LT_OK);

    lt_wclr();
    lt_aini(&AM, LT_G_GFX942);
    CHEQI(lt_aemit(&AM, b), LT_OK);
    CHEQ(AM.nerr, 0u);
    CHEQ(AM.trp, 1u);
    CHEQ(lt_wn(), 0u);
    CHEQI(lt_ahsa(&AM, "stopper"), LT_OK);
    CHEQ(AM.kd[2], (AM.narg + AM.gbl + 1u) * 8u
                   + (AM.usesz ? 24u : 0u));
    PASS();
}
TH_REG("gst", 56, "a trap takes a kernarg word and ends the wave", gst56)

/* ---- A warp fragment on the wave's own matrix unit ---- */

static void fgld(int32_t *r, uint32_t n, int32_t base, int32_t of)
{
    int32_t s[3];

    for (uint32_t k = 0; k < n; k++) {
        s[0] = r[k];
        s[1] = base;
        s[2] = nwb(LT_IR_IADD, LT_IT_U64, of, nwk(k * 4u, LT_IT_U64), 0);
        (void)lt_bemit(&B, LT_IR_LOAD, LT_IT_B32, s, 3u, 0, 0u);
    }
}

static void fgblk(void)
{
    int32_t p, pa, pb, po, i, oa, ob, z, ua[4], ub[2], d[4], s[4];

    lt_bini(&B);
    B.wave = 32u;
    s[1] = nwk(0, LT_IT_U32);
    p = lt_bval(&B);
    s[0] = p;
    (void)lt_bemit(&B, LT_IR_ARG, LT_IT_U64, s, 2u, 0, 0u);
    po = nwb(LT_IR_LOAD, LT_IT_B64, p, nwk(0, LT_IT_U64), 0);
    pa = nwb(LT_IR_LOAD, LT_IT_B64, p, nwk(8, LT_IT_U64), 0);
    pb = nwb(LT_IR_LOAD, LT_IT_B64, p, nwk(16, LT_IT_U64), 0);
    s[0] = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_SREG, LT_IT_U32, s, 1u, (int64_t)LT_SR_LID_X, 0u);
    i = lt_bval(&B);
    s[1] = s[0];
    s[0] = i;
    (void)lt_bemit(&B, LT_IR_CVT, LT_IT_U64, s, 2u,
                   LT_CPACK(LT_RM_RNE, LT_IT_U32), 0u);
    oa = nwb(LT_IR_IMUL, LT_IT_U64, i, nwk(16, LT_IT_U64), 0);
    ob = nwb(LT_IR_IMUL, LT_IT_U64, i, nwk(8, LT_IT_U64), 0);
    for (uint32_t k = 0; k < 4u; k++) ua[k] = lt_bval(&B);
    for (uint32_t k = 0; k < 2u; k++) ub[k] = lt_bval(&B);
    fgld(ua, 4u, pa, oa);
    fgld(ub, 2u, pb, ob);
    z = nwk(0, LT_IT_F32);
    for (uint32_t e = 0; e < 4u; e++) {
        s[0] = lt_bval(&B);
        s[1] = ua[0];
        s[2] = ub[0];
        s[3] = z;
        (void)lt_bemit(&B, LT_IR_FRAG, LT_IT_F32, s, 4u,
                       LT_MMPACK(LT_FG_NV_H16816F, e), 0u);
        d[e] = s[0];
    }
    for (uint32_t e = 0; e < 4u; e++)
        nwst(po, nwb(LT_IR_IADD, LT_IT_U64, oa, nwk(e * 4u, LT_IT_U64), 0),
             d[e], LT_IT_F32);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0u, 0u);
    (void)lt_bfix(&B);
}

static void gst57(void)
{
    fgblk();
    CHNE(B.nins, 0u);
    lt_wclr();
    CHEQI(emamd1(&B, LT_G_GFX942), LT_OK);
    CHEQ(AM.nerr, 0u);
    CHEQ(lt_wn(), 0u);
    CHEQ(mfmas(&AM), 2u);
    printf("  gfx942 %u bytes, two warps a wave so two MFMA\n", AM.clen);
    PASS();
}
TH_REG("gst", 57, "a warp fragment onto the wave's own matrix unit", gst57)

static void gst58(void)
{
    fgblk();
    lt_wclr();
    CHNE(emamd1(&B, LT_G_GFX1100), LT_OK);
    CHEQ(fmwhy(), (uint32_t)LT_W_MATLAY);
    printf("  %s\n", lt_wtext((uint16_t)LT_W_MATLAY));
    lt_wclr();
    PASS();
}
TH_REG("gst", 58, "gfx1100 states no fragment of its own, so it refuses", gst58)

/* ---- EXEC as a value, and addresses made from the PC ---- */

#define XM_W  64u

static uint32_t XIN[XM_W], XOUT[XM_W];
static uint8_t  XSEG[LT_MAX_GDAT] __attribute__((aligned(64)));
static uint8_t  XMEM[32768] __attribute__((aligned(4096)));
static uint8_t  XSCR[XM_W * 16u];
static lt_gkd_t XKD;

static uint32_t xmbit(uint64_t m, uint32_t l)
{
    return (uint32_t)(m >> l) & 1u;
}

static int xmgo(uint64_t gmem)
{
    static uint64_t k[2];

    k[0] = (uint64_t)(uintptr_t)XIN;
    k[1] = (uint64_t)(uintptr_t)XOUT;
    memset(XOUT, 0xA5, sizeof XOUT);
    memset(XSCR, 0, sizeof XSCR);
    lt_xini(&X);
    if (lt_xemit(&X, &B) != LT_OK || X.nerr != 0u) return 0;
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = XM_W; LN.lsz[1] = 1u; LN.lsz[2] = 1u;
    LN.gsz[0] = 1u;   LN.gsz[1] = 1u; LN.gsz[2] = 1u;
    LN.arg[0] = (uint64_t)(uintptr_t)k;
    LN.gmem   = gmem;
    return lt_xrun(&X, &LN) == LT_OK;
}

/* Out of the object, the way latimer run has it. */
static int xmrun(const char *nm)
{
    uint32_t n = rdbin("tests/kernels/mask_942.hsaco", IMG, sizeof IMG);

    for (uint32_t l = 0u; l < XM_W; l++) XIN[l] = l * 0x9E3779B1u >> 7;
    lt_wclr();
    if (n == 0u || lt_load(&M, IMG, n) != LT_OK) return 0;
    if (lt_gkd(&XKD, &M, nm) != LT_OK) return 0;
    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&GW, &B, &VM, LT_G_GFX942);
    lt_glvw(&GW, &M, IMG, n, XKD.code);
    if (lt_gkern(&GW, IMG + XKD.code, XKD.size, &XKD) != LT_OK) {
        prwhy();
        return 0;
    }
    memcpy(XSEG, B.gdat, B.gmem);
    return xmgo((uint64_t)(uintptr_t)XSEG) && lt_wn() == 0u;
}

/* One bit of a mask in, one of the other, one out. */
static uint32_t xmfn(uint32_t f, uint32_t a, uint32_t b)
{
    switch (f) {
    case 0u: return a & b;
    case 1u: return a | b;
    case 2u: return a ^ b;
    case 3u: return b & (a ^ 1u);
    case 4u: return b | (a ^ 1u);
    case 5u: return (a & b) ^ 1u;
    case 6u: return (a | b) ^ 1u;
    case 7u: return a ^ b ^ 1u;
    case 8u: return a & (b ^ 1u);
    default: return a | (b ^ 1u);
    }
}

static void gst59(void)
{
    /* per cdna3-isa 12.3 */
    static const struct { const char *nm; uint8_t f; uint8_t wr; } C[12] = {
        { "x_and", 0u, 0u },   { "x_or", 1u, 0u },    { "x_xor", 2u, 0u },
        { "x_andn2", 3u, 0u }, { "x_orn2", 4u, 0u },  { "x_nand", 5u, 0u },
        { "x_nor", 6u, 0u },   { "x_xnor", 7u, 0u },  { "x_andn1", 8u, 0u },
        { "x_orn1", 9u, 0u },  { "x_wr1", 8u, 1u },   { "x_wr2", 3u, 1u }
    };

    NEEDX86();
    for (uint32_t k = 0u; k < 12u; k++) {
        CHECK(xmrun(C[k].nm));
        for (uint32_t l = 0u; l < XM_W; l++) {
            uint32_t a = XIN[l] & 1u, b = XIN[l] >> 1 & 1u;
            uint32_t e = xmfn(C[k].f, a, b);

            CHEQX(XOUT[l], e | (C[k].wr != 0u ? e : a) << 1);
        }
    }
    PASS();
}
TH_REG("gst", 59, "every gfx9 saveexec and wrexec leaves the lanes it should and saves the mask it should", gst59)

static void gst60(void)
{
    static const struct { const char *nm; uint8_t f; } C[9] = {
        { "y_and", 0u },  { "y_or", 1u },   { "y_xor", 2u },  { "y_andn2", 8u },
        { "y_orn2", 9u }, { "y_nand", 5u }, { "y_nor", 6u },  { "y_xnor", 7u },
        { "y_rev", 3u }
    };

    NEEDX86();
    for (uint32_t k = 0u; k < 9u; k++) {
        CHECK(xmrun(C[k].nm));
        for (uint32_t l = 0u; l < XM_W; l++)
            CHEQX(XOUT[l], xmfn(C[k].f, XIN[l] & 1u, XIN[l] >> 1 & 1u));
    }
    CHECK(xmrun("y_imm"));
    for (uint32_t l = 0u; l < XM_W; l++)
        CHEQX(XOUT[l], XIN[l] & xmbit(0x3Cu, l));
    PASS();
}
TH_REG("gst", 60, "a scalar bitwise operation into EXEC takes it a lane at a time", gst60)

static void gst61(void)
{
    uint32_t first = XM_W;

    NEEDX86();
    CHECK(xmrun("m_inv"));
    for (uint32_t l = 0u; l < XM_W; l++) CHEQX(XOUT[l], (XIN[l] & 3u) ^ 3u);
    CHECK(xmrun("m_cmp"));
    for (uint32_t l = 0u; l < XM_W; l++)
        CHEQX(XOUT[l], XIN[l] & XIN[l] >> 1 & 1u);
    CHECK(xmrun("m_loop"));
    for (uint32_t l = 0u; l < XM_W; l++)
        CHEQX(XOUT[l], (XIN[l] & 1u) != 0u ? XIN[l] >> 2 & 63u : 0u);
    CHECK(xmrun("m_first"));
    for (uint32_t l = XM_W; l > 0u; l--)
        if ((XIN[l - 1u] & 1u) != 0u) first = l - 1u;
    CHECK(first != 0u && first != XM_W);
    for (uint32_t l = 0u; l < XM_W; l++) CHEQX(XOUT[l], XIN[first] + 1u);
    PASS();
}
TH_REG("gst", 61, "a turned mask, a narrowed compare, a pending loop and the first lane on", gst61)

static void gst62(void)
{
    uint32_t n = 0u;

    NEEDX86();
    CHECK(xmrun("m_count"));
    for (uint32_t l = 0u; l < XM_W; l++) {
        uint64_t t = ((uint64_t)1u << l) - 1u;
        uint32_t d = (uint32_t)__builtin_popcount(XIN[l] & (uint32_t)t)
                   + (uint32_t)__builtin_popcount(XIN[l] & (uint32_t)(t >> 32));

        CHEQX(XOUT[l], ((XIN[l] & 1u) != 0u ? n : 0u) | l << 8 | d << 16);
        n += XIN[l] >> 1 & 1u;
    }
    PASS();
}
TH_REG("gst", 62, "v_mbcnt counts a constant, a register and VCC, lanes off and all", gst62)

static void gst63(void)
{
    NEEDX86();
    CHECK(xmrun("m_scr"));
    for (uint32_t l = 0u; l < XM_W; l++) CHEQX(XOUT[l], XIN[l] + l);
    PASS();
}
TH_REG("gst", 63, "scratch with both address registers off is the offset alone", gst63)

static void xmcall(void)
{
    static const uint32_t T[8] = { 3u, 1u, 4u, 1u, 5u, 9u, 2u, 6u };

    for (uint32_t l = 0u; l < XM_W; l++) {
        uint32_t on = XIN[l] & 1u, b = XIN[l] >> 1 & 1u;

        CHEQX(XOUT[l], on == 0u ? 0u
                     : 0x20000u + (b == 0u ? 0x200u : 0u) + T[XIN[l] & 7u]);
    }
}

static void gst64(void)
{
    static lt_xreq_t q;
    static lt_gkd_t  kd;
    uint32_t         span = 0u, kva = 0u;

    NEEDX86();
    CHECK(xmrun("p_call"));
    xmcall();

    /* Laid out as a loader leaves it, with nothing but the address. */
    memset(XMEM, 0, sizeof XMEM);
    for (uint32_t k = 0u; k < M.nsect; k++) {
        const lt_sect_t *s = &M.sects[k];

        if ((s->flags & 2u) == 0u || s->type != 1u) continue;
        CHECK(s->addr + s->size <= sizeof XMEM);
        memcpy(XMEM + s->addr, IMG + s->off, (size_t)s->size);
        if (XKD.code >= s->off && XKD.code - s->off < s->size)
            kva = (uint32_t)(s->addr + XKD.code - s->off);
    }
    CHNE(kva, 0u);
    CHEQI(lt_gspan(XMEM + kva, (uint32_t)sizeof XMEM - kva, 0u, XKD.size,
                   LT_G_GFX942, &span), LT_OK);
    CHECK(span > XKD.size);
    memset(&q, 0, sizeof q);
    kd     = XKD;
    q.isa  = LT_ISA_GCN;
    q.tgt  = (uint32_t)LT_G_GFX942;
    q.name = "p_call";
    q.code = XMEM + kva;
    q.n    = span;
    q.gkd  = &kd;
    if (lt_xfrsh(&B, &q) != LT_OK) prwhy();
    CHEQI(lt_xfrsh(&B, &q), LT_OK);
    CHEQ(B.gmem, 0u);
    CHECK(xmgo((uint64_t)(uintptr_t)(XMEM + kva)));
    xmcall();

    /* And with no object and no address there is nothing to point at. */
    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&GW, &B, &VM, LT_G_GFX942);
    lt_wclr();
    CHNE(lt_gkern(&GW, IMG + XKD.code, XKD.size, &XKD), LT_OK);
    CHEQ(fmwhy(), (uint32_t)LT_W_PCDATA);
    lt_wclr();
    PASS();
}
TH_REG("gst", 64, "a call and a table reached from the PC answer from an object and from memory", gst64)
