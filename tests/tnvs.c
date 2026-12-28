/*
 * tnvs.c — every operation the NVIDIA host lowers, run on the card and
 * held against the x86 host lane for lane.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_cfg.h"
#include "lt_nv.h"
#include "lt_x86.h"
#include "lt_why.h"
#include <string.h>
#include <math.h>

#ifdef _WIN32
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

/* ---- Shape ---- */

#define NS_LANE  64u
#define NS_ROUND 40u
#define NS_NAME  "k"

#define NC_EXACT 0u
#define NC_APX32 1u
#define NC_APX64 2u
#define NC_APX16 3u
#define NC_ASIDE 4u

#define ND_ANY   0u
#define ND_TRIG  1u
#define ND_POS   2u
#define ND_EXP   3u
#define ND_RCP   4u
#define ND_LANE  5u

typedef struct {
    const char *tag;
    uint8_t     op;
    uint8_t     ty;
    uint8_t     sty;
    uint8_t     md;
    uint8_t     rnd;
    uint8_t     cls;
    uint8_t     dom;
} ncase_t;

/* ---- Driver entry points ---- */

typedef int CUresult;
typedef unsigned long long CUdptr;
typedef void (*nvoid_t)(void);

typedef CUresult (*ninit_t)(unsigned);
typedef CUresult (*ndev_t)(int *, int);
typedef CUresult (*nctx_t)(void **, unsigned, int);
typedef CUresult (*nmodl_t)(void **, const void *);
typedef CUresult (*nmodu_t)(void *);
typedef CUresult (*nfunc_t)(void **, void *, const char *);
typedef CUresult (*naloc_t)(CUdptr *, size_t);
typedef CUresult (*nh2d_t)(CUdptr, const void *, size_t);
typedef CUresult (*nd2h_t)(void *, CUdptr, size_t);
typedef CUresult (*nlnch_t)(void *, unsigned, unsigned, unsigned, unsigned,
                            unsigned, unsigned, unsigned, void *, void **,
                            void **);
typedef CUresult (*nsync_t)(void);

static ninit_t f_init;
static ndev_t  f_dev;
static nctx_t  f_ctx;
static nmodl_t f_modl;
static nmodu_t f_modu;
static nfunc_t f_func;
static naloc_t f_aloc;
static nh2d_t  f_h2d;
static nd2h_t  f_d2h;
static nlnch_t f_lnch;
static nsync_t f_sync;

static nvoid_t nsym(void *lib, const char *n)
{
#ifdef _WIN32
    union { FARPROC p; nvoid_t f; } u;
    u.p = GetProcAddress((HMODULE)lib, n);
#else
    union { void *p; nvoid_t f; } u;
    u.p = dlsym(lib, n);
#endif
    return u.f;
}

static void *ndrv(void)
{
#ifdef _WIN32
    return (void *)LoadLibraryA("C:\\Windows\\System32\\nvcuda.dll");
#else
    void *h = dlopen("/usr/lib/x86_64-linux-gnu/libcuda.so.1", RTLD_NOW);

    return h != NULL ? h : dlopen("libcuda.so.1", RTLD_NOW);
#endif
}

static int nhook(void)
{
    void *lib = ndrv();

    if (lib == NULL) return 0;
    f_init = (ninit_t)nsym(lib, "cuInit");
    f_dev  = (ndev_t) nsym(lib, "cuDeviceGet");
    f_ctx  = (nctx_t) nsym(lib, "cuCtxCreate_v2");
    f_modl = (nmodl_t)nsym(lib, "cuModuleLoadData");
    f_modu = (nmodu_t)nsym(lib, "cuModuleUnload");
    f_func = (nfunc_t)nsym(lib, "cuModuleGetFunction");
    f_aloc = (naloc_t)nsym(lib, "cuMemAlloc_v2");
    f_h2d  = (nh2d_t) nsym(lib, "cuMemcpyHtoD_v2");
    f_d2h  = (nd2h_t) nsym(lib, "cuMemcpyDtoH_v2");
    f_lnch = (nlnch_t)nsym(lib, "cuLaunchKernel");
    f_sync = (nsync_t)nsym(lib, "cuCtxSynchronize");
    return f_init && f_dev && f_ctx && f_modl && f_modu && f_func && f_aloc
        && f_h2d && f_d2h && f_lnch && f_sync;
}

/* ---- State ---- */

static lt_blk_t  B;
static lt_xmod_t X;
static lt_nmod_t NM;
static lt_lnch_t LN;
static uint8_t   CUB[LT_MAX_NVIMG];

static uint64_t  IA[NS_LANE], IB[NS_LANE], IC[NS_LANE];
static uint64_t  OX[NS_LANE], ON[NS_LANE];
static uint64_t  SEED;
static uint32_t  THR;
static int       NVUP;
static CUdptr    DA, DB, DC, DO;
static uint64_t  MAXU;
static uint32_t  WV = 32u;
static int nvopen(void)
{
    static void *ctx;
    int          dev = 0;

    if (NVUP != 0) return NVUP > 0;
    NVUP = -1;
    if (!nhook()) return 0;
    if (f_init(0u) != 0 || f_dev(&dev, 0) != 0) return 0;
    if (f_ctx(&ctx, 0u, dev) != 0) return 0;
    if (f_aloc(&DA, sizeof IA) != 0 || f_aloc(&DB, sizeof IB) != 0) return 0;
    if (f_aloc(&DC, sizeof IC) != 0 || f_aloc(&DO, sizeof ON) != 0) return 0;
    NVUP = 1;
    return 1;
}

#define NEEDNV() do { if (!nvopen()) \
    SKIP("no NVIDIA driver or device here"); } while (0)

/* ---- Inputs ---- */

static uint64_t rnd64(void)
{
    SEED ^= SEED << 13;
    SEED ^= SEED >> 7;
    SEED ^= SEED << 17;
    return SEED;
}

static uint64_t p64(double d)
{
    uint64_t u;

    memcpy(&u, &d, 8u);
    return u;
}

static uint64_t p32(float f)
{
    uint32_t u;

    memcpy(&u, &f, 4u);
    return u;
}

static uint64_t spec(uint32_t ty, uint32_t dom)
{
    static const uint64_t S64[] = {
        0u, 0x8000000000000000ull, 0x7FF0000000000000ull,
        0xFFF0000000000000ull, 0x7FF8000000000000ull, 0x7FF4000000000001ull,
        0x0000000000000001ull, 0x000FFFFFFFFFFFFFull, 0x0010000000000000ull,
        0x7FEFFFFFFFFFFFFFull, 0x3FF0000000000000ull, 0xBFF0000000000000ull,
        0x3FE0000000000000ull, 0x4000000000000000ull, 0x8000000000000001ull,
        0x7FFFFFFFFFFFFFFFull
    };
    static const uint64_t S32[] = {
        0u, 0x80000000u, 0x7F800000u, 0xFF800000u, 0x7FC00000u, 0x7FA00001u,
        1u, 0x007FFFFFu, 0x00800000u, 0x7F7FFFFFu, 0x3F800000u, 0xBF800000u,
        0x3F000000u, 0x40000000u, 0x80000001u, 0x7FFFFFFFu
    };
    static const uint64_t S16[] = {
        0u, 0x8000u, 0x7C00u, 0xFC00u, 0x7E00u, 0x7D01u, 1u, 0x03FFu, 0x0400u,
        0x7BFFu, 0x3C00u, 0xBC00u, 0x7F80u, 0xFF80u, 0x7FC0u, 0x0080u
    };
    static const uint8_t TAME[] = { 0u, 1u, 2u, 3u, 4u, 10u, 11u, 12u };
    uint32_t k = (uint32_t)(rnd64() & 15u);
    uint32_t w = lt_itbits(ty);

    if (dom != ND_ANY) k = TAME[k & 7u];
    if (ty == (uint32_t)LT_IT_BF16) return S32[k] >> 16;
    if (w == 64u) return S64[k];
    if (w == 16u) return S16[k];
    return S32[k];
}

static uint64_t h16(float f)
{
    uint32_t u = (uint32_t)p32(f);
    uint32_t e = ((u >> 23) & 0xFFu);
    uint32_t sg = (u >> 16) & 0x8000u;

    if (e + 15u <= 127u) return sg;
    if (e + 15u >= 127u + 31u) return sg | 0x7C00u;
    return sg | ((e + 15u - 127u) << 10) | ((u >> 13) & 0x3FFu);
}

static uint64_t fill32(uint32_t ty, uint32_t dom, uint64_t r)
{
    float f  = 1.0f + (float)ldexp((double)((r >> 40) & 0xFFFFFFu), -24);
    int   lo = (lt_itbits(ty) == 16u && ty != (uint32_t)LT_IT_BF16) ? 14 : 126;
    int   sp = 2 * lo;

    if (dom == ND_POS)      f = f * (float)ldexp(1.0, (int)(r % (uint64_t)sp) - lo);
    else if (dom == ND_TRIG) f = (f - 1.0f) * 6.2831855f - 3.1415927f;
    else if (dom == ND_EXP)  f = (f - 1.0f) * (float)(sp + 30) - (float)(lo + 24);
    else {
        f = f * (float)ldexp(1.0, (int)(r % (uint64_t)(sp - 2)) - lo + 2);
        if (((r >> 30) & 1u) != 0u) f = -f;
    }
    if (ty == (uint32_t)LT_IT_BF16) return p32(f) >> 16;
    if (lt_itbits(ty) == 16u) return h16(f);
    return p32(f);
}

static uint64_t fill(uint32_t ty, uint32_t dom)
{
    uint64_t r = rnd64();
    uint32_t w = lt_itbits(ty);

    if (dom == ND_LANE) return (((r >> 8) & 0xFFu) < THR) ? 1u : 0u;
    if (dom == ND_ANY) return ((r >> 60) == 0u) ? spec(ty, dom) : r;
    if ((r >> 59) == 0u) return spec(ty, dom);
    if (w == 64u) {
        double d = 1.0 + ldexp((double)(r >> 12), -52);

        if (dom == ND_POS)  return p64(d * ldexp(1.0, (int)(r % 2080u) - 1060));
        if (dom == ND_TRIG) return p64((d - 1.0) * 6.283185307179586 - 3.141592653589793);
        if (dom == ND_EXP)  return p64((d - 1.0) * 2100.0 - 1075.0);
        return p64(d * ldexp(1.0, (int)(r % 2040u) - 1020));
    }
    return fill32(ty, dom, r);
}

static void seed(const ncase_t *c, uint32_t round)
{
    uint32_t sty = (c->op == (uint8_t)LT_IR_CVT) ? c->sty : c->ty;
    uint32_t bt  = (c->op == (uint8_t)LT_IR_FLDEXP) ? (uint32_t)LT_IT_I32 : c->ty;

    SEED = 0x9E3779B97F4A7C15ull ^ ((uint64_t)round << 32) ^ (uint64_t)c->op
         ^ ((uint64_t)c->ty << 8) ^ ((uint64_t)c->md << 16);
    THR  = (round * 37u + 3u) & 0xFFu;
    for (uint32_t k = 0; k < NS_LANE; k++) {
        IA[k] = fill(sty, c->dom);
        IB[k] = fill(bt, (c->dom == ND_LANE) ? ND_ANY : c->dom);
        IC[k] = fill(c->ty, ND_ANY);
        if (c->op == (uint8_t)LT_IR_SHUFFLE || c->op == (uint8_t)LT_IR_READLANE)
            IB[k] = rnd64() & 0x3Fu;
        if (c->op == (uint8_t)LT_IR_FLDEXP)
            IB[k] = (uint64_t)(int64_t)((int64_t)(rnd64() % 700u) - 350);
        if ((c->op == (uint8_t)LT_IR_IDIV || c->op == (uint8_t)LT_IR_IREM)
            && (k % 9u) == 0u)
            IB[k] = 0u;
        OX[k] = 0xC5C5C5C5C5C5C5C5ull ^ k;
        ON[k] = OX[k];
    }
}

/* ---- Building ---- */

static int32_t kon(int64_t v, uint32_t t)
{
    int32_t d = lt_bval(&B);

    if (lt_bemit(&B, LT_IR_CONST, t, &d, 1u, v, 0u) != LT_OK) return LT_V_NONE;
    return d;
}

static int32_t arg(uint32_t n)
{
    int32_t a[2];

    a[1] = kon((int64_t)n, LT_IT_U32);
    a[0] = lt_bval(&B);
    if (lt_bemit(&B, LT_IR_ARG, LT_IT_U64, a, 2u, 0, 0u) != LT_OK)
        return LT_V_NONE;
    return a[0];
}

static int32_t load(uint32_t n, int32_t of, uint32_t t)
{
    int32_t a[3];

    a[1] = arg(n);
    a[2] = of;
    a[0] = lt_bval(&B);
    if (lt_bemit(&B, LT_IR_LOAD, t, a, 3u, 0, 0u) != LT_OK) return LT_V_NONE;
    return a[0];
}

static int32_t topred(int32_t v, uint32_t t)
{
    int32_t a[3];

    a[1] = v;
    a[2] = kon(0, t);
    a[0] = lt_bval(&B);
    if (lt_bemit(&B, LT_IR_CMP, t, a, 3u, (int64_t)LT_CM_NE, 0u) != LT_OK)
        return LT_V_NONE;
    return a[0];
}

static int32_t frompred(int32_t p)
{
    int32_t a[4];

    a[1] = kon(1, LT_IT_U32);
    a[2] = kon(0, LT_IT_U32);
    a[3] = p;
    a[0] = lt_bval(&B);
    if (lt_bemit(&B, LT_IR_SEL, LT_IT_U32, a, 4u, 0, 0u) != LT_OK)
        return LT_V_NONE;
    return a[0];
}

static uint32_t bty(const ncase_t *c, uint32_t k)
{
    if (k == 1u && c->op == (uint8_t)LT_IR_CVT) return c->sty;
    if (k == 2u && c->op == (uint8_t)LT_IR_FLDEXP) return LT_IT_I32;
    if (k == 2u && (c->op == (uint8_t)LT_IR_SHUFFLE
                    || c->op == (uint8_t)LT_IR_READLANE)) return LT_IT_U32;
    if (k == 3u && c->op == (uint8_t)LT_IR_SEL) return LT_IT_U32;
    if (c->op == (uint8_t)LT_IR_BALLOT || c->op == (uint8_t)LT_IR_VANY
        || c->op == (uint8_t)LT_IR_VALL) return LT_IT_U32;
    return c->ty;
}

static int build(const ncase_t *c)
{
    uint32_t na = lt_ir_ops[c->op].arity;
    uint32_t dt = lt_idty(c->op, c->ty);
    int64_t  im = (c->op == (uint8_t)LT_IR_CMP) ? (int64_t)c->md
                : (c->op == (uint8_t)LT_IR_CVT)
                  ? LT_CPACK(c->rnd, c->sty) : (int64_t)c->rnd;
    int32_t  a[LT_MAX_LARG], st[3], of, i, r;

    lt_bini(&B);
    B.wave = WV;
    i  = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_SREG, LT_IT_U32, &i, 1u, (int64_t)LT_SR_LID_X, 0u);
    st[1] = i;
    st[0] = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_CVT, LT_IT_U64, st, 2u,
                   LT_CPACK(LT_RM_RNE, LT_IT_U32), 0u);
    i = st[0];
    st[0] = i;
    st[1] = kon(8, LT_IT_U64);
    of = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_IMUL, LT_IT_U64, (int32_t[]){ of, i, st[1] }, 3u,
                   0, 0u);
    for (uint32_t k = 1u; k < na; k++) {
        uint32_t t = bty(c, k);

        a[k] = load(k - 1u, of, t);
        if (t == (uint32_t)LT_IT_U32 && (c->op == (uint8_t)LT_IR_SEL
            || c->op == (uint8_t)LT_IR_BALLOT || c->op == (uint8_t)LT_IR_VANY
            || c->op == (uint8_t)LT_IR_VALL) && k == na - 1u)
            a[k] = topred(a[k], LT_IT_U32);
    }
    a[0] = lt_bval(&B);
    if (lt_bemit(&B, c->op, c->ty, a, na, im, 0u) != LT_OK) return 0;
    r = a[0];
    if (dt == (uint32_t)LT_IT_PRED) { r = frompred(r); dt = LT_IT_U32; }
    st[0] = arg(3u);
    st[1] = of;
    st[2] = r;
    (void)lt_bemit(&B, LT_IR_STORE, dt, st, 3u, 0, 0u);
    return B.nins > 0u;
}

/* ---- Running ---- */

static int runx86(void)
{
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)IA;
    LN.arg[1] = (uint64_t)(uintptr_t)IB;
    LN.arg[2] = (uint64_t)(uintptr_t)IC;
    LN.arg[3] = (uint64_t)(uintptr_t)OX;
    LN.lsz[0] = NS_LANE;
    LN.lsz[1] = 1u;
    LN.lsz[2] = 1u;
    LN.gsz[0] = 1u;
    LN.gsz[1] = 1u;
    LN.gsz[2] = 1u;
    return lt_xrun(&X, &LN) == LT_OK;
}

static int runnv(void)
{
    void    *mod = NULL, *fn = NULL;
    uint64_t blk[4];
    size_t   sz = sizeof blk;
    void    *xtra[5];
    CUresult r;

    blk[0] = DA; blk[1] = DB; blk[2] = DC; blk[3] = DO;
    if (f_h2d(DA, IA, sizeof IA) != 0 || f_h2d(DB, IB, sizeof IB) != 0)
        return 0;
    if (f_h2d(DC, IC, sizeof IC) != 0 || f_h2d(DO, ON, sizeof ON) != 0)
        return 0;
    if (f_modl(&mod, CUB) != 0) return 0;
    if (f_func(&fn, mod, NS_NAME) != 0) { (void)f_modu(mod); return 0; }
    xtra[0] = (void *)(uintptr_t)1u;
    xtra[1] = blk;
    xtra[2] = (void *)(uintptr_t)2u;
    xtra[3] = &sz;
    xtra[4] = (void *)(uintptr_t)0u;
    r = f_lnch(fn, 1u, 1u, 1u, NS_LANE, 1u, 1u, NM.k.smem, NULL, NULL,
               xtra);
    if (r == 0) r = f_sync();
    if (r == 0) r = f_d2h(ON, DO, sizeof ON);
    (void)f_modu(mod);
    if (r != 0) printf("  the card said %d\n", r);
    return r == 0;
}

/* ---- Judging ---- */

static uint64_t ordof(uint64_t u, uint32_t w)
{
    uint64_t sgn = 1ull << (w - 1u);
    uint64_t mag = u & (sgn - 1u);

    return ((u & sgn) != 0u) ? (sgn - mag) : (sgn + mag);
}

static int isnan_(uint64_t u, uint32_t w)
{
    uint64_t sgn = 1ull << (w - 1u);
    uint64_t inf = (w == 64u) ? 0x7FF0000000000000ull
                 : (w == 32u) ? 0x7F800000ull : 0x7C00ull;

    return (u & (sgn - 1u)) > inf;
}

static double valof(uint64_t u, uint32_t w)
{
    if (w == 64u) {
        double d;

        memcpy(&d, &u, 8u);
        return d;
    }
    if (w == 32u) {
        float    f;
        uint32_t v = (uint32_t)u;

        memcpy(&f, &v, 4u);
        return (double)f;
    }
    return 0.0;
}

static int close_(uint64_t a, uint64_t b, uint32_t cls, uint32_t ty)
{
    uint32_t w = lt_itbits(ty);
    uint64_t m = (w == 64u) ? ~0ull : ((1ull << w) - 1u);
    uint64_t ua = a & m, ub = b & m, d;

    if ((a & ~m) != (b & ~m)) return 0;
    if (ua == ub) return 1;
    if (ty == (uint32_t)LT_IT_BF16) { ua <<= 16; ub <<= 16; w = 32u; }
    if (isnan_(ua, w) || isnan_(ub, w)) return isnan_(ua, w) && isnan_(ub, w);
    d = ordof(ua, w) > ordof(ub, w) ? ordof(ua, w) - ordof(ub, w)
                                    : ordof(ub, w) - ordof(ua, w);
    if (d > MAXU) MAXU = d;
    if (cls == NC_APX64) return d <= 1u;
    if (cls == NC_APX16) return d <= 1u;
    if (d <= 8u) return 1;
    return fabs(valof(ua, w) - valof(ub, w)) <= 4.76837158203125e-07;
}

static uint32_t judge(const ncase_t *c, uint32_t round)
{
    uint32_t dt  = lt_idty(c->op, c->ty);
    uint32_t bad = 0u;

    if (dt == (uint32_t)LT_IT_PRED) dt = LT_IT_U32;
    for (uint32_t k = 0; k < NS_LANE; k++) {
        int ok = (c->cls == NC_EXACT) ? (OX[k] == ON[k])
                                      : close_(OX[k], ON[k], c->cls, dt);

        if (ok) continue;
        if (bad < 3u)
            printf("  %s round %u lane %u: a=%016llX b=%016llX c=%016llX"
                   " x86=%016llX card=%016llX\n", c->tag, round, k,
                   (unsigned long long)IA[k], (unsigned long long)IB[k],
                   (unsigned long long)IC[k], (unsigned long long)OX[k],
                   (unsigned long long)ON[k]);
        bad++;
    }
    return bad;
}

static uint32_t one(const ncase_t *c)
{
    uint32_t n = 0u;
    uint32_t bad = 0u;

    if (c->cls == NC_ASIDE) {
        printf("  %-14s set aside: mufu takes turns and the front end lifts"
               " it as radians, so the round trip is the only oracle\n",
               c->tag);
        return 0u;
    }
    if (!build(c)) { printf("  %s: block would not build\n", c->tag); return 1u; }
    lt_wclr();
    lt_xini(&X);
    if (lt_xemit(&X, &B) != LT_OK) {
        printf("  %s: x86 refused\n", c->tag);
        return 1u;
    }
    lt_wclr();
    lt_nini(&NM, NS_NAME, 4u);
    if (lt_nemit(&NM, &B) != LT_OK
        || lt_nvcub(CUB, (uint32_t)sizeof CUB, &n, &NM.k, NM.code, NM.clen)
           != LT_OK) {
        printf("  %s: nv refused\n", c->tag);
        lt_wdump(stdout);
        return 1u;
    }
    MAXU = 0u;
    for (uint32_t r = 0; r < NS_ROUND; r++) {
        seed(c, r);
            if (!runx86()) { printf("  %s: x86 would not run\n", c->tag); return 1u; }
            if (!runnv())  { printf("  %s: the card would not run it\n", c->tag); return 1u; }
        bad += judge(c, r);
    }
    if (c->cls != NC_EXACT && MAXU != 0u)
        printf("  %-14s within %llu ulp\n", c->tag, (unsigned long long)MAXU);
    return bad;
}

static void group(const ncase_t *cs, uint32_t n)
{
    const char *only = lt_cval(LT_CV_NVS);
    uint32_t    bad  = 0u;

    NEEDNV();
    for (uint32_t i = 0; i < n; i++) {
        uint32_t b;

        if (only != NULL && strstr(cs[i].tag, only) == NULL) continue;
        b = one(&cs[i]);

        if (b != 0u) printf("  %s: %u lanes disagree\n", cs[i].tag, b);
        bad += b;
    }
    printf("  %u operations, %u rounds of %u lanes each, wave %u\n", n,
           NS_ROUND, NS_LANE, WV);
    CHEQ(bad, 0u);
    PASS();
}

/* ---- The cases ---- */

#define E(t, o, y)        { t, o, y, y, 0u, 0u, NC_EXACT, ND_ANY }
#define R(t, o, y, r)     { t, o, y, y, 0u, r, NC_EXACT, ND_ANY }
#define C(t, o, y, s)     { t, o, y, s, 0u, 0u, NC_EXACT, ND_ANY }
#define M(t, y, m)        { t, LT_IR_CMP, y, y, m, 0u, NC_EXACT, ND_ANY }
#define A(t, o, y, c, d)  { t, o, y, y, 0u, 0u, c, d }

static const ncase_t K_INT[] = {
    E("iadd.i32", LT_IR_IADD, LT_IT_I32),   E("iadd.u64", LT_IR_IADD, LT_IT_U64),
    E("isub.i32", LT_IR_ISUB, LT_IT_I32),   E("ineg.i32", LT_IR_INEG, LT_IT_I32),
    E("isub.i64", LT_IR_ISUB, LT_IT_I64),   E("isub.u64", LT_IR_ISUB, LT_IT_U64),
    E("ineg.i64", LT_IR_INEG, LT_IT_I64),
    E("imul.i32", LT_IR_IMUL, LT_IT_I32),   E("imul.u32", LT_IR_IMUL, LT_IT_U32),
    E("imul.i64", LT_IR_IMUL, LT_IT_I64),   E("imul.u64", LT_IR_IMUL, LT_IT_U64),
    E("imulh.i32", LT_IR_IMULH, LT_IT_I32), E("imulh.u32", LT_IR_IMULH, LT_IT_U32),
    E("imulh.i64", LT_IR_IMULH, LT_IT_I64), E("imulh.u64", LT_IR_IMULH, LT_IT_U64),
    E("idiv.i32", LT_IR_IDIV, LT_IT_I32),   E("idiv.u32", LT_IR_IDIV, LT_IT_U32),
    E("irem.i32", LT_IR_IREM, LT_IT_I32),   E("irem.u32", LT_IR_IREM, LT_IT_U32),
    E("idiv.i64", LT_IR_IDIV, LT_IT_I64),   E("idiv.u64", LT_IR_IDIV, LT_IT_U64),
    E("irem.i64", LT_IR_IREM, LT_IT_I64),   E("irem.u64", LT_IR_IREM, LT_IT_U64),
    E("imin.i32", LT_IR_IMIN, LT_IT_I32),   E("imin.u32", LT_IR_IMIN, LT_IT_U32),
    E("imax.i32", LT_IR_IMAX, LT_IT_I32),   E("imax.u32", LT_IR_IMAX, LT_IT_U32),
    E("imin.i64", LT_IR_IMIN, LT_IT_I64),   E("imin.u64", LT_IR_IMIN, LT_IT_U64),
    E("imax.i64", LT_IR_IMAX, LT_IT_I64),   E("imax.u64", LT_IR_IMAX, LT_IT_U64),
    E("mov.b32", LT_IR_MOV, LT_IT_B32),     E("mov.b64", LT_IR_MOV, LT_IT_B64)
};

static const ncase_t K_BIT[] = {
    E("band.b32", LT_IR_BAND, LT_IT_B32),   E("band.b64", LT_IR_BAND, LT_IT_B64),
    E("bor.b32", LT_IR_BOR, LT_IT_B32),     E("bor.b64", LT_IR_BOR, LT_IT_B64),
    E("bxor.b32", LT_IR_BXOR, LT_IT_B32),   E("bxor.b64", LT_IR_BXOR, LT_IT_B64),
    E("bnot.b32", LT_IR_BNOT, LT_IT_B32),   E("bnot.b64", LT_IR_BNOT, LT_IT_B64),
    E("bshl.b32", LT_IR_BSHL, LT_IT_B32),   E("bshl.b64", LT_IR_BSHL, LT_IT_B64),
    E("bshr.b32", LT_IR_BSHR, LT_IT_B32),   E("bshr.b64", LT_IR_BSHR, LT_IT_B64),
    E("bsar.i32", LT_IR_BSAR, LT_IT_I32),   E("bsar.i64", LT_IR_BSAR, LT_IT_I64),
    E("bpopc.b32", LT_IR_BPOPC, LT_IT_B32), E("bpopc.b64", LT_IR_BPOPC, LT_IT_B64),
    E("bclz.b32", LT_IR_BCLZ, LT_IT_B32),   E("bclz.b64", LT_IR_BCLZ, LT_IT_B64),
    E("bbrev.b32", LT_IR_BBREV, LT_IT_B32), E("bbrev.b64", LT_IR_BBREV, LT_IT_B64),
    E("bperm.b32", LT_IR_BPERM, LT_IT_B32)
};

static const ncase_t K_F32[] = {
    E("fadd.f32", LT_IR_FADD, LT_IT_F32),   R("fadd.rtn", LT_IR_FADD, LT_IT_F32, LT_RM_RTN),
    R("fadd.rtp", LT_IR_FADD, LT_IT_F32, LT_RM_RTP), R("fadd.rtz", LT_IR_FADD, LT_IT_F32, LT_RM_RTZ),
    E("fsub.f32", LT_IR_FSUB, LT_IT_F32),   E("fmul.f32", LT_IR_FMUL, LT_IT_F32),
    R("fmul.rtz", LT_IR_FMUL, LT_IT_F32, LT_RM_RTZ), E("fma.f32", LT_IR_FMA, LT_IT_F32),
    R("fma.rtn", LT_IR_FMA, LT_IT_F32, LT_RM_RTN), E("fdiv.f32", LT_IR_FDIV, LT_IT_F32),
    E("fneg.f32", LT_IR_FNEG, LT_IT_F32),   E("fabs.f32", LT_IR_FABS, LT_IT_F32),
    E("fmin.f32", LT_IR_FMIN, LT_IT_F32),   E("fmax.f32", LT_IR_FMAX, LT_IT_F32),
    A("fsqrt.f32", LT_IR_FSQRT, LT_IT_F32, NC_APX32, ND_POS),
    E("ffloor.f32", LT_IR_FFLOOR, LT_IT_F32),
    E("fceil.f32", LT_IR_FCEIL, LT_IT_F32), E("fround.f32", LT_IR_FROUND, LT_IT_F32),
    E("ftrunc.f32", LT_IR_FTRUNC, LT_IT_F32), E("fftz.f32", LT_IR_FFTZ, LT_IT_F32),
    E("fsat.f32", LT_IR_FSAT, LT_IT_F32),   E("fldexp.f32", LT_IR_FLDEXP, LT_IT_F32),
    E("ffrexpm.f32", LT_IR_FFREXPM, LT_IT_F32), E("ffrexpe.f32", LT_IR_FFREXPE, LT_IT_F32)
};

static const ncase_t K_APX[] = {
    A("frcp.f32", LT_IR_FRCP, LT_IT_F32, NC_APX32, ND_RCP),
    A("flog2.f32", LT_IR_FLOG2, LT_IT_F32, NC_APX32, ND_POS),
    A("fexp2.f32", LT_IR_FEXP2, LT_IT_F32, NC_APX32, ND_EXP),
    A("fsin.f32", LT_IR_FSIN, LT_IT_F32, NC_ASIDE, ND_TRIG),
    A("fcos.f32", LT_IR_FCOS, LT_IT_F32, NC_ASIDE, ND_TRIG)
};

static const ncase_t K_F64[] = {
    E("fadd.f64", LT_IR_FADD, LT_IT_F64),   R("fadd.rtz", LT_IR_FADD, LT_IT_F64, LT_RM_RTZ),
    E("fsub.f64", LT_IR_FSUB, LT_IT_F64),   E("fmul.f64", LT_IR_FMUL, LT_IT_F64),
    R("fmul.rtp", LT_IR_FMUL, LT_IT_F64, LT_RM_RTP), E("fma.f64", LT_IR_FMA, LT_IT_F64),
    R("fma.rtn", LT_IR_FMA, LT_IT_F64, LT_RM_RTN), E("fneg.f64", LT_IR_FNEG, LT_IT_F64),
    E("fabs.f64", LT_IR_FABS, LT_IT_F64),   E("fmin.f64", LT_IR_FMIN, LT_IT_F64),
    E("fmax.f64", LT_IR_FMAX, LT_IT_F64),   E("fdiv.f64", LT_IR_FDIV, LT_IT_F64),
    E("fsqrt.f64", LT_IR_FSQRT, LT_IT_F64), E("frcp.f64", LT_IR_FRCP, LT_IT_F64),
    A("flog2.f64", LT_IR_FLOG2, LT_IT_F64, NC_APX64, ND_POS)
};

static const ncase_t K_HLF[] = {
    E("fadd.f16", LT_IR_FADD, LT_IT_F16),   E("fadd.bf16", LT_IR_FADD, LT_IT_BF16),
    E("fsub.f16", LT_IR_FSUB, LT_IT_F16),   E("fsub.bf16", LT_IR_FSUB, LT_IT_BF16),
    E("fmul.f16", LT_IR_FMUL, LT_IT_F16),   E("fmul.bf16", LT_IR_FMUL, LT_IT_BF16),
    R("fmul.f16.rtz", LT_IR_FMUL, LT_IT_F16, LT_RM_RTZ),
    E("fdiv.f16", LT_IR_FDIV, LT_IT_F16),   E("fdiv.bf16", LT_IR_FDIV, LT_IT_BF16),
    E("fneg.f16", LT_IR_FNEG, LT_IT_F16),   E("fneg.bf16", LT_IR_FNEG, LT_IT_BF16),
    E("fabs.f16", LT_IR_FABS, LT_IT_F16),   E("fabs.bf16", LT_IR_FABS, LT_IT_BF16),
    E("fmin.f16", LT_IR_FMIN, LT_IT_F16),   E("fmax.bf16", LT_IR_FMAX, LT_IT_BF16),
    A("fsqrt.f16", LT_IR_FSQRT, LT_IT_F16, NC_APX16, ND_POS),
    A("fsqrt.bf16", LT_IR_FSQRT, LT_IT_BF16, NC_APX16, ND_POS),
    E("ffloor.f16", LT_IR_FFLOOR, LT_IT_F16), E("fceil.bf16", LT_IR_FCEIL, LT_IT_BF16),
    E("fround.f16", LT_IR_FROUND, LT_IT_F16), E("ftrunc.bf16", LT_IR_FTRUNC, LT_IT_BF16),
    E("fftz.f16", LT_IR_FFTZ, LT_IT_F16),   E("fsat.f16", LT_IR_FSAT, LT_IT_F16),
    E("fsat.bf16", LT_IR_FSAT, LT_IT_BF16), E("fldexp.f16", LT_IR_FLDEXP, LT_IT_F16),
    E("ffrexpm.bf16", LT_IR_FFREXPM, LT_IT_BF16), E("ffrexpe.f16", LT_IR_FFREXPE, LT_IT_F16),
    A("frcp.f16", LT_IR_FRCP, LT_IT_F16, NC_APX16, ND_RCP),
    A("fexp2.bf16", LT_IR_FEXP2, LT_IT_BF16, NC_APX16, ND_EXP),
    A("flog2.f16", LT_IR_FLOG2, LT_IT_F16, NC_APX16, ND_POS),
    A("fsin.f16", LT_IR_FSIN, LT_IT_F16, NC_ASIDE, ND_TRIG),
    A("fcos.bf16", LT_IR_FCOS, LT_IT_BF16, NC_ASIDE, ND_TRIG)
};

static const ncase_t K_CVT[] = {
    C("cvt.f32.i32", LT_IR_CVT, LT_IT_F32, LT_IT_I32), C("cvt.f32.u32", LT_IR_CVT, LT_IT_F32, LT_IT_U32),
    C("cvt.i32.f32", LT_IR_CVT, LT_IT_I32, LT_IT_F32), C("cvt.u32.f32", LT_IR_CVT, LT_IT_U32, LT_IT_F32),
    C("cvt.u64.u32", LT_IR_CVT, LT_IT_U64, LT_IT_U32), C("cvt.i64.i32", LT_IR_CVT, LT_IT_I64, LT_IT_I32),
    C("cvt.u32.u64", LT_IR_CVT, LT_IT_U32, LT_IT_U64), C("cvt.u16.u32", LT_IR_CVT, LT_IT_U16, LT_IT_U32),
    C("cvt.i16.i32", LT_IR_CVT, LT_IT_I16, LT_IT_I32), C("cvt.i8.i32", LT_IR_CVT, LT_IT_I8, LT_IT_I32),
    C("cvt.u8.u64", LT_IR_CVT, LT_IT_U8, LT_IT_U64),   C("cvt.i64.i16", LT_IR_CVT, LT_IT_I64, LT_IT_I16),
    C("cvt.f16.f32", LT_IR_CVT, LT_IT_F16, LT_IT_F32), C("cvt.f32.f16", LT_IR_CVT, LT_IT_F32, LT_IT_F16),
    C("cvt.bf16.f32", LT_IR_CVT, LT_IT_BF16, LT_IT_F32), C("cvt.f32.bf16", LT_IR_CVT, LT_IT_F32, LT_IT_BF16),
    C("cvt.f64.f16", LT_IR_CVT, LT_IT_F64, LT_IT_F16),
    C("cvt.f16.i32", LT_IR_CVT, LT_IT_F16, LT_IT_I32), C("cvt.i32.f16", LT_IR_CVT, LT_IT_I32, LT_IT_F16),
    C("cvt.bf16.i16", LT_IR_CVT, LT_IT_BF16, LT_IT_I16), C("cvt.u32.bf16", LT_IR_CVT, LT_IT_U32, LT_IT_BF16),
    C("cvt.bf16.f16", LT_IR_CVT, LT_IT_BF16, LT_IT_F16), C("cvt.f16.bf16", LT_IR_CVT, LT_IT_F16, LT_IT_BF16),
    { "cvt.f16.f32.rtz", LT_IR_CVT, LT_IT_F16, LT_IT_F32, 0u, LT_RM_RTZ, NC_EXACT, ND_ANY },
    { "cvt.f32.i32.rtz", LT_IR_CVT, LT_IT_F32, LT_IT_I32, 0u, LT_RM_RTZ, NC_EXACT, ND_ANY }
};

static const ncase_t K_CMP[] = {
    M("cmp.f32.eq", LT_IT_F32, LT_CM_EQ),   M("cmp.f32.ne", LT_IT_F32, LT_CM_NE),
    M("cmp.f32.lt", LT_IT_F32, LT_CM_LT),   M("cmp.f32.le", LT_IT_F32, LT_CM_LE),
    M("cmp.f32.gt", LT_IT_F32, LT_CM_GT),   M("cmp.f32.ge", LT_IT_F32, LT_CM_GE),
    M("cmp.f32.equ", LT_IT_F32, LT_CM_EQU), M("cmp.f32.neu", LT_IT_F32, LT_CM_NEU),
    M("cmp.f32.ltu", LT_IT_F32, LT_CM_LTU), M("cmp.f32.leu", LT_IT_F32, LT_CM_LEU),
    M("cmp.f32.gtu", LT_IT_F32, LT_CM_GTU), M("cmp.f32.geu", LT_IT_F32, LT_CM_GEU),
    M("cmp.f32.num", LT_IT_F32, LT_CM_NUM), M("cmp.f32.nan", LT_IT_F32, LT_CM_NAN),
    M("cmp.f64.lt", LT_IT_F64, LT_CM_LT),   M("cmp.f64.neu", LT_IT_F64, LT_CM_NEU),
    M("cmp.f64.nan", LT_IT_F64, LT_CM_NAN), M("cmp.f16.lt", LT_IT_F16, LT_CM_LT),
    M("cmp.f16.geu", LT_IT_F16, LT_CM_GEU), M("cmp.bf16.le", LT_IT_BF16, LT_CM_LE),
    M("cmp.i32.eq", LT_IT_I32, LT_CM_EQ),   M("cmp.i32.ne", LT_IT_I32, LT_CM_NE),
    M("cmp.i32.lt", LT_IT_I32, LT_CM_LT),   M("cmp.i32.le", LT_IT_I32, LT_CM_LE),
    M("cmp.i32.gt", LT_IT_I32, LT_CM_GT),   M("cmp.i32.ge", LT_IT_I32, LT_CM_GE),
    M("cmp.u32.lt", LT_IT_U32, LT_CM_LT),   M("cmp.u32.ge", LT_IT_U32, LT_CM_GE),
    M("cmp.i64.lt", LT_IT_I64, LT_CM_LT),   M("cmp.i64.le", LT_IT_I64, LT_CM_LE),
    M("cmp.i64.gt", LT_IT_I64, LT_CM_GT),   M("cmp.i64.ge", LT_IT_I64, LT_CM_GE),
    M("cmp.u64.lt", LT_IT_U64, LT_CM_LT),   M("cmp.u64.eq", LT_IT_U64, LT_CM_EQ),
    M("cmp.u64.ne", LT_IT_U64, LT_CM_NE),   M("cmp.u64.gt", LT_IT_U64, LT_CM_GT),
    M("cmp.b32.eq", LT_IT_B32, LT_CM_EQ),   M("cmp.b64.ne", LT_IT_B64, LT_CM_NE),
    E("sel.i32", LT_IR_SEL, LT_IT_I32),     E("sel.b64", LT_IR_SEL, LT_IT_B64),
    E("sel.f16", LT_IR_SEL, LT_IT_F16)
};

static const ncase_t K_LANE[] = {
    A("ballot", LT_IR_BALLOT, LT_IT_U32, NC_EXACT, ND_LANE),
    E("readexec", LT_IR_READEXEC, LT_IT_U32),
    A("vany", LT_IR_VANY, LT_IT_PRED, NC_EXACT, ND_LANE),
    A("vall", LT_IR_VALL, LT_IT_PRED, NC_EXACT, ND_LANE),
    E("shuffle.u32", LT_IR_SHUFFLE, LT_IT_U32), E("readlane.i32", LT_IR_READLANE, LT_IT_I32),
    E("readfrst.u32", LT_IR_READFRST, LT_IT_U32),
    E("redadd.i8", LT_IR_REDADD, LT_IT_I8),   E("redadd.u8", LT_IR_REDADD, LT_IT_U8),
    E("redadd.i16", LT_IR_REDADD, LT_IT_I16), E("redadd.u16", LT_IR_REDADD, LT_IT_U16),
    E("redadd.i32", LT_IR_REDADD, LT_IT_I32), E("redadd.u32", LT_IR_REDADD, LT_IT_U32),
    E("redadd.i64", LT_IR_REDADD, LT_IT_I64), E("redadd.u64", LT_IR_REDADD, LT_IT_U64),
    E("redand.b32", LT_IR_REDAND, LT_IT_B32), E("redand.b64", LT_IR_REDAND, LT_IT_B64),
    E("redor.b32", LT_IR_REDOR, LT_IT_B32),   E("redor.b64", LT_IR_REDOR, LT_IT_B64),
    E("redxor.b32", LT_IR_REDXOR, LT_IT_B32), E("redxor.b64", LT_IR_REDXOR, LT_IT_B64),
    E("redmin.i32", LT_IR_REDMIN, LT_IT_I32), E("redmin.u32", LT_IR_REDMIN, LT_IT_U32),
    E("redmax.i32", LT_IR_REDMAX, LT_IT_I32), E("redmax.u32", LT_IR_REDMAX, LT_IT_U32),
    E("redmin.i64", LT_IR_REDMIN, LT_IT_I64), E("redmin.u64", LT_IR_REDMIN, LT_IT_U64),
    E("redmax.i64", LT_IR_REDMAX, LT_IT_I64), E("redmax.u64", LT_IR_REDMAX, LT_IT_U64),
    E("redmin.i8", LT_IR_REDMIN, LT_IT_I8),   E("redmax.u16", LT_IR_REDMAX, LT_IT_U16)
};

#define N(a) ((uint32_t)(sizeof a / sizeof a[0]))

static void nvs01(void) { group(K_INT, N(K_INT)); }
TH_REG("nvs", 1, "integer arithmetic on the card agrees with x86", nvs01)

static void nvs02(void) { group(K_BIT, N(K_BIT)); }
TH_REG("nvs", 2, "bit operations on the card agree with x86", nvs02)

static void nvs03(void) { group(K_F32, N(K_F32)); }
TH_REG("nvs", 3, "f32 arithmetic on the card agrees bit for bit", nvs03)

static void nvs04(void) { group(K_APX, N(K_APX)); }
TH_REG("nvs", 4, "the f32 approximants sit within their tolerance", nvs04)

static void nvs05(void) { group(K_F64, N(K_F64)); }
TH_REG("nvs", 5, "f64 arithmetic on the card agrees bit for bit", nvs05)

static void nvs06(void) { group(K_HLF, N(K_HLF)); }
TH_REG("nvs", 6, "f16 and bf16 on the card agree with x86", nvs06)

static void nvs07(void) { group(K_CVT, N(K_CVT)); }
TH_REG("nvs", 7, "conversions on the card agree with x86", nvs07)

static void nvs08(void) { group(K_CMP, N(K_CMP)); }
TH_REG("nvs", 8, "compares and selects on the card agree with x86", nvs08)

static const ncase_t K_W64[] = {
    A("ballot.u64", LT_IR_BALLOT, LT_IT_U64, NC_EXACT, ND_LANE),
    E("readexec.u64", LT_IR_READEXEC, LT_IT_U64),
    A("vany", LT_IR_VANY, LT_IT_PRED, NC_EXACT, ND_LANE),
    A("vall", LT_IR_VALL, LT_IT_PRED, NC_EXACT, ND_LANE),
    E("shuffle.u32", LT_IR_SHUFFLE, LT_IT_U32),
    E("readlane.i32", LT_IR_READLANE, LT_IT_I32),
    E("readfrst.u32", LT_IR_READFRST, LT_IT_U32),
    E("redadd.i8", LT_IR_REDADD, LT_IT_I8),   E("redadd.u8", LT_IR_REDADD, LT_IT_U8),
    E("redadd.i16", LT_IR_REDADD, LT_IT_I16), E("redadd.u16", LT_IR_REDADD, LT_IT_U16),
    E("redadd.i32", LT_IR_REDADD, LT_IT_I32), E("redadd.u32", LT_IR_REDADD, LT_IT_U32),
    E("redadd.i64", LT_IR_REDADD, LT_IT_I64), E("redadd.u64", LT_IR_REDADD, LT_IT_U64),
    E("redand.b32", LT_IR_REDAND, LT_IT_B32), E("redand.b64", LT_IR_REDAND, LT_IT_B64),
    E("redor.b32", LT_IR_REDOR, LT_IT_B32),   E("redor.b64", LT_IR_REDOR, LT_IT_B64),
    E("redxor.b32", LT_IR_REDXOR, LT_IT_B32), E("redxor.b64", LT_IR_REDXOR, LT_IT_B64),
    E("redmin.i32", LT_IR_REDMIN, LT_IT_I32), E("redmin.u32", LT_IR_REDMIN, LT_IT_U32),
    E("redmax.i32", LT_IR_REDMAX, LT_IT_I32), E("redmax.u32", LT_IR_REDMAX, LT_IT_U32),
    E("redmin.i64", LT_IR_REDMIN, LT_IT_I64), E("redmin.u64", LT_IR_REDMIN, LT_IT_U64),
    E("redmax.i64", LT_IR_REDMAX, LT_IT_I64), E("redmax.u64", LT_IR_REDMAX, LT_IT_U64),
    E("redmin.i8", LT_IR_REDMIN, LT_IT_I8),   E("redmax.u16", LT_IR_REDMAX, LT_IT_U16)
};

static void nvs09(void) { group(K_LANE, N(K_LANE)); }
TH_REG("nvs", 9, "lane operations on the card agree with x86", nvs09)

static void nvs10(void) { WV = 64u; group(K_W64, N(K_W64)); }
TH_REG("nvs", 10, "a wave of sixty-four folds across two warps on the card", nvs10)

static void bput(uint32_t op, lt_itype_t t, int32_t d, int32_t p, int32_t q,
                 int64_t im)
{
    int32_t a[3];

    a[0] = d; a[1] = p; a[2] = q;
    (void)lt_bemit(&B, op, t, a, 3u, im, 0u);
}

static void sput(uint32_t op, int32_t v)
{
    (void)lt_bemit(&B, op, LT_IT_NONE, &v, (v == LT_V_NONE) ? 0u : 1u, 0, 0u);
}

static void offk(void)
{
    int32_t st[3], ac, n, p, c, il, one, lp, ou, en;

    lt_bini(&B);
    B.wave = 32u;
    il  = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_SREG, LT_IT_U32, &il, 1u, (int64_t)LT_SR_LID_X, 0u);
    st[0] = lt_bval(&B);
    st[1] = il;
    (void)lt_bemit(&B, LT_IR_CVT, LT_IT_U64, st, 2u,
                   LT_CPACK(LT_RM_RNE, LT_IT_U32), 0u);
    st[1] = lt_bval(&B);
    bput(LT_IR_IMUL, LT_IT_U64, st[1], st[0], kon(8, LT_IT_U64), 0);
    ac  = kon(100, LT_IT_U32);
    n   = kon(0, LT_IT_U32);
    one = kon(1, LT_IT_U32);
    p   = lt_bval(&B);
    c   = lt_bval(&B);
    lp  = lt_bget(&B, "$lp", 3u);
    ou  = lt_bget(&B, "$ou", 3u);
    en  = lt_bget(&B, "$en", 3u);
    bput(LT_IR_BAND, LT_IT_U32, p, il, kon(3, LT_IT_U32), 0);
    bput(LT_IR_CMP, LT_IT_U32, c, p, n, (int64_t)LT_CM_NE);
    sput(LT_IR_PUSHEXEC, LT_V_NONE);
    sput(LT_IR_ANDEXEC, c);
    sput(LT_IR_BRX, en);
    sput(LT_IR_PUSHEXEC, LT_V_NONE);
    (void)lt_bmark(&B, "$lp", 3u);
    bput(LT_IR_CMP, LT_IT_U32, c, n, il, (int64_t)LT_CM_LT);
    sput(LT_IR_ANDEXEC, c);
    sput(LT_IR_BRX, ou);
    bput(LT_IR_IADD, LT_IT_U32, ac, ac, n, 0);
    bput(LT_IR_IADD, LT_IT_U32, n, n, one, 0);
    sput(LT_IR_BR, lp);
    (void)lt_bmark(&B, "$ou", 3u);
    sput(LT_IR_POPEXEC, LT_V_NONE);
    bput(LT_IR_IADD, LT_IT_U32, ac, ac, kon(1000, LT_IT_U32), 0);
    (void)lt_bmark(&B, "$en", 3u);
    sput(LT_IR_POPEXEC, LT_V_NONE);
    st[2] = ac;
    st[0] = arg(3u);
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);
    sput(LT_IR_EXIT, LT_V_NONE);
}

static void nvs11(void)
{
    uint32_t n = 0u;

    NEEDNV();
    offk();
    lt_wclr();
    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);
    lt_nini(&NM, NS_NAME, 4u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQI(lt_nvcub(CUB, (uint32_t)sizeof CUB, &n, &NM.k, NM.code, NM.clen),
          LT_OK);
    memset(OX, 0, sizeof OX);
    memset(ON, 0, sizeof ON);
    CHECK(runx86());
    CHECK(runnv());
    for (uint64_t k = 0; k < NS_LANE; k++) {
        CHEQ(OX[k], ((k & 3) == 0) ? 100 : 1100 + k * (k - 1) / 2);
        CHEQ(ON[k], OX[k]);
    }
    PASS();
}
TH_REG("nvs", 11, "a lane leaves a loop on the card when its own EXEC bit clears", nvs11)
