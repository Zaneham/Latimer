/*
 * amdrt.c — put Latimer's own gfx942 output on a real card and see what
 * it does. Needs ROCm, so build it with hipcc on a machine that has an AMD GPU.
 *
 *   amdrt guest.hsaco kernel = translate that kernel and run both halves
 *   amdrt -b                 = run a block built here, against a host answer
 *   amdrt -s list.txt dir    = every kernel of every cubin, run, keep what it wrote
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_gcn.h"
#include "lt_sass.h"
#include "lt_nv.h"
#include "lt_amd.h"
#include "lt_blk.h"
#include "lt_prm.h"
#include "lt_why.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <fenv.h>
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>

/* ---- The card ---- */

typedef int hipError_t;
typedef void *hipModule_t;
typedef void *hipFunction_t;
typedef void *hipStream_t;

extern hipError_t hipInit(unsigned);
extern hipError_t hipGetDeviceCount(int *);
extern hipError_t hipSetDevice(int);
extern hipError_t hipMalloc(void **, size_t);
extern hipError_t hipFree(void *);
extern hipError_t hipMemcpyHtoD(void *, const void *, size_t);
extern hipError_t hipMemcpyDtoH(void *, const void *, size_t);
extern hipError_t hipModuleLoadData(hipModule_t *, const void *);
extern hipError_t hipModuleGetFunction(hipFunction_t *, hipModule_t, const char *);
extern hipError_t hipModuleLaunchKernel(hipFunction_t, unsigned, unsigned,
                                        unsigned, unsigned, unsigned, unsigned,
                                        unsigned, hipStream_t, void **, void **);
extern hipError_t hipDeviceSynchronize(void);
extern const char *hipGetErrorString(hipError_t);

#define N     256u

#define SW_SCR   (1u << 20)
#define SW_HEAD  (1u << 19)

static uint8_t   IMG[8u * 1024u * 1024u];
static lt_img_t  M;
static lt_gkd_t  KD;
static lt_glow_t G;
static lt_blk_t  B;
static lt_vmap_t VM;
static lt_amod_t A;

static uint8_t   SEED[SW_SCR];
static uint8_t   GOT1[SW_SCR];
static uint8_t   GOT2[SW_SCR];
static uint8_t   PBLK[LT_MAX_KBLK];
static lt_kprm_t PR;
static char      ODIR[256];

/* ---- Running one ---- */

static int ck(const char *what, hipError_t e)
{
    if (e == 0) return 0;
    fprintf(stderr, "amdrt: %s: %s\n", what, hipGetErrorString(e));
    return 1;
}

static int amup(void)
{
    static int done;

    if (done) return 0;
    if (ck("init", hipInit(0u))) return 1;
    done = 1;
    return 0;
}

/* ---- What shape the parameters are ---- */

static void seedscr(void)
{
    for (uint32_t i = 0; i < SW_SCR; i++) SEED[i] = (uint8_t)(i * 7u + 3u);
}

static int gshape(const char *name)
{
    lt_wclr();
    if (lt_gprm(&PR, &M, name) == LT_OK) return 0;
    lt_wdump(stderr);
    return 1;
}

static int sshape(const char *name)
{
    lt_wclr();
    if (lt_sshp(&PR, &M, name, LT_NV_PBASE) == LT_OK) return 0;
    lt_wdump(stderr);
    return 1;
}

static int pfill(uint64_t p)
{
    uint32_t gap  = lt_kgap(&PR, SW_SCR - SW_HEAD);
    uint32_t used = 0u;

    if (gap == 0u) return 1;
    if (lt_kfill(PBLK, (uint32_t)sizeof PBLK, &used, &PR, p, gap) == LT_OK)
        return 0;
    lt_wdump(stderr);
    return 1;
}

/* ---- One launch, against a seeded scratch ---- */

static int oncard(const void *img, const char *name, int byref, uint8_t *got)
{
    hipModule_t   mod;
    hipFunction_t fn;
    void         *dscr, *dblk = NULL;
    struct { void *p; }  ref;
    void         *blk;
    size_t        sz;
    void         *cfg[5];

    if (ck("load", hipModuleLoadData(&mod, img))) return 1;
    if (ck("getfunc", hipModuleGetFunction(&fn, mod, name))) return 1;
    if (ck("malloc", hipMalloc(&dscr, SW_SCR))) return 1;
    if (ck("htod", hipMemcpyHtoD(dscr, SEED, SW_SCR))) return 1;
    if (pfill((uint64_t)(uintptr_t)dscr + SW_HEAD)) return 1;

    if (byref) {
        if (ck("malloc", hipMalloc(&dblk, sizeof PBLK))) return 1;
        if (ck("htod", hipMemcpyHtoD(dblk, PBLK, sizeof PBLK))) return 1;
        ref.p = dblk;
        blk   = &ref;
        sz    = sizeof ref;
    } else {
        blk = PBLK;
        sz  = PR.size;
    }

    cfg[0] = (void *)1; cfg[1] = blk; cfg[2] = (void *)2;
    cfg[3] = &sz;       cfg[4] = (void *)3;

    if (ck("launch", hipModuleLaunchKernel(fn, 1u, 1u, 1u, 64u, 1u, 1u,
                                           0u, NULL, NULL, cfg))) return 1;
    if (ck("sync", hipDeviceSynchronize())) return 1;
    if (ck("dtoh", hipMemcpyDtoH(got, dscr, SW_SCR))) return 1;
    hipFree(dscr);
    if (dblk != NULL) hipFree(dblk);
    return 0;
}

/* ---- A block of our own ---- */

static int32_t kon(lt_blk_t *b, int64_t v, lt_itype_t t)
{
    int32_t d = lt_bval(b);

    if (lt_bemit(b, LT_IR_CONST, t, &d, 1u, v, 0u) != LT_OK) return LT_V_NONE;
    return d;
}

static int32_t un(lt_blk_t *b, uint32_t op, lt_itype_t t, int32_t s, int64_t im)
{
    int32_t a[2];

    a[0] = lt_bval(b);
    a[1] = s;
    if (lt_bemit(b, op, t, a, (s == LT_V_NONE) ? 1u : 2u, im, 0u) != LT_OK)
        return LT_V_NONE;
    return a[0];
}

static int32_t bin(lt_blk_t *b, uint32_t op, lt_itype_t t, int32_t p, int32_t q,
                   int64_t im)
{
    int32_t a[3];

    a[0] = lt_bval(b);
    a[1] = p;
    a[2] = q;
    if (lt_bemit(b, op, t, a, 3u, im, 0u) != LT_OK) return LT_V_NONE;
    return a[0];
}

static int32_t tri(lt_blk_t *b, uint32_t op, lt_itype_t t, int32_t p, int32_t q,
                   int32_t r)
{
    int32_t a[4];

    a[0] = lt_bval(b);
    a[1] = p;
    a[2] = q;
    a[3] = r;
    if (lt_bemit(b, op, t, a, 4u, 0, 0u) != LT_OK) return LT_V_NONE;
    return a[0];
}

static uint32_t want(uint32_t i)
{
    uint32_t x = i * 3u + 7u;
    uint32_t y = x ^ 0x5Au;
    uint32_t z = (y << 2) | (y >> 3);
    uint32_t m = z < 100000u ? z : 100000u;
    uint32_t g = m > 5u ? m : 5u;
    float    f = (float)g * 1.5f + 2.0f;

    if (i < 128u) return 0xDEADu;
    return (uint32_t)f + x / 7u + x % 7u
         + (uint32_t)((float)g / 3.0f) + (uint32_t)sqrtf((float)g)
         + 2u;
}

static int build(void)
{
    int32_t st[3];
    int32_t p, lid, gid, i, x, y, z, m, g, f, u, c, s, off;

    lt_bini(&B);
    p   = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    lid = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    gid = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_GID_X);
    i   = bin(&B, LT_IR_IADD, LT_IT_U32,
              bin(&B, LT_IR_IMUL, LT_IT_U32, gid, kon(&B, 64, LT_IT_U32), 0),
              lid, 0);

    x = bin(&B, LT_IR_IADD, LT_IT_U32,
            bin(&B, LT_IR_IMUL, LT_IT_U32, i, kon(&B, 3, LT_IT_U32), 0),
            kon(&B, 7, LT_IT_U32), 0);
    y = bin(&B, LT_IR_BXOR, LT_IT_U32, x, kon(&B, 0x5A, LT_IT_U32), 0);
    z = bin(&B, LT_IR_BOR, LT_IT_U32,
            bin(&B, LT_IR_BSHL, LT_IT_U32, y, kon(&B, 2, LT_IT_U32), 0),
            bin(&B, LT_IR_BSHR, LT_IT_U32, y, kon(&B, 3, LT_IT_U32), 0), 0);
    m = bin(&B, LT_IR_IMIN, LT_IT_U32, z, kon(&B, 100000, LT_IT_U32), 0);
    g = bin(&B, LT_IR_IMAX, LT_IT_U32, m, kon(&B, 5, LT_IT_U32), 0);

    f = un(&B, LT_IR_CVT, LT_IT_F32, g, LT_CPACK(LT_RM_RNE, LT_IT_U32));
    f = bin(&B, LT_IR_FMUL, LT_IT_F32, f, kon(&B, 0x3FC00000, LT_IT_F32), 0);
    f = bin(&B, LT_IR_FADD, LT_IT_F32, f, kon(&B, 0x40000000, LT_IT_F32), 0);
    u = un(&B, LT_IR_CVT, LT_IT_U32, f, LT_CPACK(LT_RM_RNE, LT_IT_F32));

    c = bin(&B, LT_IR_CMP, LT_IT_U32, i, kon(&B, 128, LT_IT_U32), LT_CM_LT);
    s = tri(&B, LT_IR_SEL, LT_IT_U32,
            bin(&B, LT_IR_IADD, LT_IT_U32, u, kon(&B, 1, LT_IT_U32), 0),
            bin(&B, LT_IR_IADD, LT_IT_U32, u, kon(&B, 2, LT_IT_U32), 0), c);

    s = bin(&B, LT_IR_IADD, LT_IT_U32, s,
            bin(&B, LT_IR_IDIV, LT_IT_U32, x, kon(&B, 7, LT_IT_U32), 0), 0);
    s = bin(&B, LT_IR_IADD, LT_IT_U32, s,
            bin(&B, LT_IR_IREM, LT_IT_U32, x, kon(&B, 7, LT_IT_U32), 0), 0);
    s = bin(&B, LT_IR_IADD, LT_IT_U32, s,
            un(&B, LT_IR_CVT, LT_IT_U32,
               bin(&B, LT_IR_FDIV, LT_IT_F32,
                   un(&B, LT_IR_CVT, LT_IT_F32, g,
                      LT_CPACK(LT_RM_RNE, LT_IT_U32)),
                   kon(&B, 0x40400000, LT_IT_F32), 0),
               LT_CPACK(LT_RM_RNE, LT_IT_F32)), 0);
    s = bin(&B, LT_IR_IADD, LT_IT_U32, s,
            un(&B, LT_IR_CVT, LT_IT_U32,
               un(&B, LT_IR_FSQRT, LT_IT_F32,
                  un(&B, LT_IR_CVT, LT_IT_F32, g,
                     LT_CPACK(LT_RM_RNE, LT_IT_U32)), 0),
               LT_CPACK(LT_RM_RNE, LT_IT_F32)), 0);

    off = bin(&B, LT_IR_IMUL, LT_IT_U32, i, kon(&B, 4, LT_IT_U32), 0);
    st[0] = p; st[1] = off; st[2] = s;
    if (lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u) != LT_OK) return 1;

    if (lt_bemit(&B, LT_IR_PUSHEXEC, LT_IT_NONE, st, 0u, 0, 0u) != LT_OK) return 1;
    st[0] = c;
    if (lt_bemit(&B, LT_IR_ANDEXEC, LT_IT_PRED, st, 1u, 0, 0u) != LT_OK) return 1;
    st[0] = p; st[1] = off; st[2] = kon(&B, 0xDEAD, LT_IT_U32);
    if (lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u) != LT_OK) return 1;
    if (lt_bemit(&B, LT_IR_POPEXEC, LT_IT_NONE, st, 0u, 0, 0u) != LT_OK) return 1;
    return 0;
}

/* ---- Translating ---- */

static int lower(const char *name, lt_gtgt_t t)
{
    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&G, &B, &VM, t);
    lt_wclr();

    if (lt_gkd(&KD, &M, name) != LT_OK) {
        fprintf(stderr, "amdrt: no kernel descriptor\n"); return 1;
    }
    lt_glvw(&G, &M, M.data, M.size, KD.code);
    if (lt_gkern(&G, M.data + KD.code, KD.size, &KD) != LT_OK) {
        fprintf(stderr, "amdrt: will not lower\n");
        lt_wdump(stderr);
        return 1;
    }
    lt_aini(&A, t);
    if (lt_aemit(&A, &B) != LT_OK || lt_ahsa(&A, name) != LT_OK) {
        fprintf(stderr, "amdrt: will not emit\n");
        lt_wdump(stderr);
        return 1;
    }
    return 0;
}

static int runb(const void *img, const char *name, uint32_t *out)
{
    hipModule_t   mod;
    hipFunction_t fn;
    void         *db;
    struct { void *o; } ka;
    size_t        sz = sizeof ka;
    void         *cfg[5];

    if (ck("load", hipModuleLoadData(&mod, img))) return 1;
    if (ck("getfunc", hipModuleGetFunction(&fn, mod, name))) return 1;
    if (ck("malloc", hipMalloc(&db, N * 4u))) return 1;

    memset(out, 0, N * 4u);
    if (ck("htod", hipMemcpyHtoD(db, out, N * 4u))) return 1;
    ka.o = db;

    cfg[0] = (void *)1; cfg[1] = &ka; cfg[2] = (void *)2;
    cfg[3] = &sz;       cfg[4] = (void *)3;

    if (ck("launch", hipModuleLaunchKernel(fn, N / 64u, 1u, 1u, 64u, 1u, 1u,
                                           0u, NULL, NULL, cfg))) return 1;
    if (ck("sync", hipDeviceSynchronize())) return 1;
    if (ck("dtoh", hipMemcpyDtoH(out, db, N * 4u))) return 1;
    hipFree(db);
    return 0;
}

/* ---- Rounding, against the host under the same mode ---- */

#define R_ONE   0x3F800000
#define R_QULP  0x33C00000
#define R_NONE  0xBF800000
#define R_NQULP 0xB3C00000
#define R_UP1   0x3F800001
#define R_THREE 0x40400000
#define R_TINY  0x33800000
#define R_THIRD 0x3FD5555555555555ll
#define R_BIG   33554435

static const int RMAP[4] = {
    FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO
};

static uint32_t f2u(float f)
{
    uint32_t u;

    memcpy(&u, &f, 4u);
    return u;
}

static float u2f(uint32_t u)
{
    float f;

    memcpy(&f, &u, 4u);
    return f;
}

static double b2d(uint64_t u)
{
    double d;

    memcpy(&d, &u, 8u);
    return d;
}

static const uint32_t H16[4][2] = {
    { 0x3C01u, 0xBC01u }, { 0x3C00u, 0xBC01u },
    { 0x3C01u, 0xBC00u }, { 0x3C00u, 0xBC00u }
};

static void hwant(uint32_t rm, uint32_t *w)
{
    volatile float  a, b;
    volatile double p, q;

    (void)fesetround(RMAP[rm]);
    a = u2f(R_ONE);   b = u2f(R_QULP);   w[0] = f2u(a + b);
    a = u2f(R_NONE);  b = u2f(R_NQULP);  w[1] = f2u(a + b);
    a = u2f(R_UP1);   b = u2f(R_THREE);  w[2] = f2u(a * b);
    { volatile int32_t g = R_BIG;  w[3] = f2u((float)g); }
    { volatile int32_t g = -R_BIG; w[4] = f2u((float)g); }
    p = b2d((uint64_t)R_THIRD);          w[5] = f2u((float)p);
    p = b2d((uint64_t)R_THIRD | (1ull << 63)); w[6] = f2u((float)p);
    a = u2f(R_UP1); b = u2f(R_THREE); p = u2f(R_TINY);
    w[7] = f2u((float)(a * b) + (float)p);
    p = b2d(0x3FF0000000000000ull); q = b2d(0x3CA8000000000000ull);
    { double r = p + q; uint64_t u; memcpy(&u, &r, 8u);
      w[8] = (uint32_t)u; w[9] = (uint32_t)(u >> 32); }
    p = b2d(0xBFF0000000000000ull); q = b2d(0xBCA8000000000000ull);
    { double r = p + q; uint64_t u; memcpy(&u, &r, 8u);
      w[10] = (uint32_t)u; w[11] = (uint32_t)(u >> 32); }
    w[12] = H16[rm][0];
    w[13] = H16[rm][1];
    (void)fesetround(FE_TONEAREST);
}

static void rst(lt_blk_t *b, int32_t p, int64_t off, int32_t v, lt_itype_t t)
{
    int32_t st[3];

    st[0] = p;
    st[1] = kon(b, off, LT_IT_U64);
    st[2] = v;
    (void)lt_bemit(b, LT_IR_STORE, t, st, 3u, 0, 0u);
}

static int rbuild(int64_t m)
{
    int32_t p, f;

    lt_bini(&B);
    p = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);

    rst(&B, p, 0, bin(&B, LT_IR_FADD, LT_IT_F32, kon(&B, R_ONE, LT_IT_F32),
                      kon(&B, R_QULP, LT_IT_F32), m), LT_IT_B32);
    rst(&B, p, 4, bin(&B, LT_IR_FADD, LT_IT_F32, kon(&B, R_NONE, LT_IT_F32),
                      kon(&B, R_NQULP, LT_IT_F32), m), LT_IT_B32);
    rst(&B, p, 8, bin(&B, LT_IR_FMUL, LT_IT_F32, kon(&B, R_UP1, LT_IT_F32),
                      kon(&B, R_THREE, LT_IT_F32), m), LT_IT_B32);
    rst(&B, p, 12, un(&B, LT_IR_CVT, LT_IT_F32,
                      kon(&B, R_BIG, LT_IT_I32),
                      LT_CPACK(m, LT_IT_I32)), LT_IT_B32);
    rst(&B, p, 16, un(&B, LT_IR_CVT, LT_IT_F32,
                      kon(&B, -R_BIG, LT_IT_I32),
                      LT_CPACK(m, LT_IT_I32)), LT_IT_B32);
    rst(&B, p, 20, un(&B, LT_IR_CVT, LT_IT_F32,
                      kon(&B, R_THIRD, LT_IT_F64),
                      LT_CPACK(m, LT_IT_F64)), LT_IT_B32);
    rst(&B, p, 24, un(&B, LT_IR_CVT, LT_IT_F32,
                      kon(&B, (int64_t)((uint64_t)R_THIRD | (1ull << 63)),
                          LT_IT_F64), LT_CPACK(m, LT_IT_F64)), LT_IT_B32);
    f = bin(&B, LT_IR_FMUL, LT_IT_F32, kon(&B, R_UP1, LT_IT_F32),
            kon(&B, R_THREE, LT_IT_F32), m);
    rst(&B, p, 28, bin(&B, LT_IR_FADD, LT_IT_F32, f,
                       kon(&B, R_TINY, LT_IT_F32), m), LT_IT_B32);
    rst(&B, p, 32, bin(&B, LT_IR_FADD, LT_IT_F64,
                       kon(&B, 0x3FF0000000000000ll, LT_IT_F64),
                       kon(&B, 0x3CA8000000000000ll, LT_IT_F64), m), LT_IT_B64);
    rst(&B, p, 40, bin(&B, LT_IR_FADD, LT_IT_F64,
                       kon(&B, (int64_t)0xBFF0000000000000ull, LT_IT_F64),
                       kon(&B, (int64_t)0xBCA8000000000000ull, LT_IT_F64), m),
        LT_IT_B64);
    rst(&B, p, 48, bin(&B, LT_IR_FADD, LT_IT_F16, kon(&B, 0x3C00, LT_IT_F16),
                       kon(&B, 0x1200, LT_IT_F16), m), LT_IT_B16);
    rst(&B, p, 52, bin(&B, LT_IR_FADD, LT_IT_F16, kon(&B, 0xBC00, LT_IT_F16),
                       kon(&B, 0x9200, LT_IT_F16), m), LT_IT_B16);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    return lt_bfix(&B) != LT_OK;
}

static int rounds(void)
{
    static const char *const NM[4] = { "rne", "rtn", "rtp", "rtz" };
    uint32_t got[N], w[14], bad = 0u;
    int nd = 0;

    if (amup()) return 1;
    if (ck("count", hipGetDeviceCount(&nd))) return 1;
    if (ck("setdev", hipSetDevice(0))) return 1;

    for (uint32_t m = 0; m < 4u; m++) {
        if (rbuild((int64_t)m)) { fprintf(stderr, "amdrt: no block\n"); return 1; }
        lt_aini(&A, LT_G_GFX942);
        if (lt_aemit(&A, &B) != LT_OK || lt_ahsa(&A, "rnd") != LT_OK) {
            fprintf(stderr, "amdrt: %s will not emit\n", NM[m]);
            lt_wdump(stderr);
            return 1;
        }
        if (runb(A.obj, "rnd", got)) return 1;
        hwant(m, w);
        printf("%s ", NM[m]);
        for (uint32_t k = 0; k < 14u; k++) {
            printf("%08x%s", got[k], got[k] == w[k] ? "" : "!");
            if (got[k] != w[k]) {
                bad++;
                printf("(want %08x)", w[k]);
            }
            printf(k == 13u ? "\n" : " ");
        }
    }
    printf("amdrt: %u of 56 values disagree with the host\n", bad);
    return bad == 0u ? 0 : 1;
}

static int block(void)
{
    uint32_t got[N], wrong = 0u;
    FILE    *f;

    if (build()) { fprintf(stderr, "amdrt: will not build\n"); return 1; }
    lt_aini(&A, LT_G_GFX942);
    if (lt_aemit(&A, &B) != LT_OK || lt_ahsa(&A, "probe") != LT_OK) {
        fprintf(stderr, "amdrt: will not emit\n");
        lt_wdump(stderr);
        return 1;
    }
    printf("amdrt: block is %u operations, %u bytes of code\n",
           B.nins, A.clen);

    f = fopen("probe.hsaco", "wb");
    if (f != NULL) { fwrite(A.obj, 1u, A.olen, f); fclose(f); }

    { int nd = 0;
      if (amup()) return 1;
      if (ck("count", hipGetDeviceCount(&nd))) return 1;
      if (ck("setdev", hipSetDevice(0))) return 1; }

    if (runb(A.obj, "probe", got)) return 1;

    for (uint32_t i = 0; i < N; i++) if (got[i] != want(i)) wrong++;
    printf("amdrt: lane 0 %u want %u, lane 200 %u want %u\n",
           got[0], want(0), got[200], want(200));
    printf("amdrt: %u of %u lanes wrong\n", wrong, N);
    return wrong == 0u ? 0 : 1;
}

/* ---- A cubin, on an AMD card ---- */

static lt_skd_t SKD;
static lt_slw_t SLW;

static uint32_t moved(const uint8_t *got)
{
    uint32_t n = 0u;

    for (uint32_t i = 0; i < SW_SCR; i++) if (got[i] != SEED[i]) n++;
    return n;
}

static int keep(const char *dir, const char *path, int k, const uint8_t *got)
{
    const char *base = strrchr(path, '/');
    char        dp[512];
    FILE       *f;

    base = (base != NULL) ? base + 1 : path;
    if (k < 0) snprintf(dp, sizeof dp, "%s/%s.bin", dir, base);
    else       snprintf(dp, sizeof dp, "%s/%s.%d.bin", dir, base, k);
    f = fopen(dp, "wb");
    if (f == NULL) return 1;
    fwrite(got, 1u, SW_SCR, f);
    fclose(f);
    return 0;
}

static int togfx(const char *name)
{
    lt_stgt_t sm;
    lt_wclr();
    if (lt_skd(&SKD, &M, name, LT_NV_PBASE) != LT_OK) return 1;
    if (sshape(name)) return 1;
    if (lt_stgt(&M, &sm) != LT_OK) return 1;

    lt_bini(&B);
    lt_vini(&VM);
    lt_slini(&SLW, &B, &VM, sm, &SKD);
    lt_wclr();
    if (lt_slimg(&SLW, &M, name) != LT_OK) return 2;

    lt_aini(&A, LT_G_GFX942);
    lt_wclr();
    if (lt_aemit(&A, &B) != LT_OK || lt_ahsa(&A, name) != LT_OK) return 3;
    return 0;
}

static int cubin(const char *path, const char *name)
{
    FILE    *f;
    uint32_t n;
    int      rc;

    f = fopen(path, "rb");
    if (f == NULL) { fprintf(stderr, "amdrt: cannot read %s\n", path); return 1; }
    n = (uint32_t)fread(IMG, 1u, sizeof IMG, f);
    fclose(f);

    if (lt_load(&M, IMG, n) != LT_OK) { fprintf(stderr, "amdrt: not a cubin\n"); return 1; }
    rc = togfx(name);
    if (rc != 0) {
        fprintf(stderr, "amdrt: stopped at stage %d\n", rc);
        lt_wdump(stderr);
        return 1;
    }
    printf("amdrt: %s %s, %u sass bytes in, %u operations, %u gfx942 bytes out\n",
           path, name, SKD.size, B.nins, A.clen);
    printf("amdrt: %u parameters in %u bytes, %u of them buffers\n",
           PR.n, PR.size, lt_kbufs(&PR));

    f = fopen("cubin.hsaco", "wb");
    if (f != NULL) { fwrite(A.obj, 1u, A.olen, f); fclose(f); }

    { int nd = 0;
      if (amup()) return 1;
      if (ck("count", hipGetDeviceCount(&nd))) return 1;
      if (ck("setdev", hipSetDevice(0))) return 1; }

    seedscr();
    if (oncard(A.obj, name, 1, GOT1)) return 1;
    printf("amdrt: %u of %u scratch bytes changed\n", moved(GOT1), SW_SCR);
    return keep(".", path, -1, GOT1);
}

/* ---- Every cubin, on the card ---- */

enum { SW_KEPT, SW_FE, SW_BE, SW_CARD, SW_CRASH, SW_HUNG, SW_SKIP, SW_N };

#define SW_SECS 20u

static int child(const char *path, uint32_t k)
{
    const char *name;
    FILE    *f;
    uint32_t n;
    int      rc;

    f = fopen(path, "rb");
    if (f == NULL) return SW_SKIP;
    n = (uint32_t)fread(IMG, 1u, sizeof IMG, f);
    fclose(f);

    lt_wclr();
    if (lt_load(&M, IMG, n) != LT_OK || lt_snkr(&M) <= k) return SW_SKIP;
    name = lt_sknm(&M, k);
    if (name == NULL) return SW_SKIP;

    rc = togfx(name);
    if (rc == 1 || rc == 2) return SW_FE;
    if (rc != 0)            return SW_BE;

    { int nd = 0;
      if (amup() || hipGetDeviceCount(&nd) != 0 || hipSetDevice(0) != 0) return SW_CARD; }
    (void)alarm(SW_SECS);
    if (oncard(A.obj, name, 1, GOT1)) return SW_CARD;
    return keep(ODIR, path, (int)k, GOT1) == 0 ? SW_KEPT : SW_CARD;
}

static uint32_t nkern(const char *path)
{
    FILE    *f = fopen(path, "rb");
    uint32_t n;

    if (f == NULL) return 0u;
    n = (uint32_t)fread(IMG, 1u, sizeof IMG, f);
    fclose(f);
    lt_wclr();
    if (lt_load(&M, IMG, n) != LT_OK) return 0u;
    return lt_snkr(&M);
}

static void one(const char *path, uint32_t k, uint32_t *tally)
{
    pid_t pid = fork();
    int   st  = 0;

    if (pid == 0) _exit(child(path, k));
    if (pid < 0) return;
    waitpid(pid, &st, 0);

    if (WIFEXITED(st) && WEXITSTATUS(st) < SW_N) { tally[WEXITSTATUS(st)]++; return; }
    if (WIFSIGNALED(st) && WTERMSIG(st) == SIGALRM) {
        tally[SW_HUNG]++;
        printf("  hung  %s %u\n", path, k);
        return;
    }
    tally[SW_CRASH]++;
    printf("  died  %s %u\n", path, k);
}

static int sweep(const char *lst, const char *out)
{
    char     line[512];
    FILE    *f = fopen(lst, "r");
    uint32_t tally[SW_N];

    if (f == NULL) { fprintf(stderr, "amdrt: cannot read %s\n", lst); return 1; }
    snprintf(ODIR, sizeof ODIR, "%s", out);
    seedscr();
    memset(tally, 0, sizeof tally);

    while (fgets(line, sizeof line, f) != NULL) {
        size_t   k = strlen(line);
        uint32_t nk;

        while (k > 0u && (line[k - 1] == '\n' || line[k - 1] == '\r')) line[--k] = 0;
        if (k == 0u) continue;
        nk = nkern(line);
        if (nk == 0u) { tally[SW_SKIP]++; continue; }
        for (uint32_t j = 0; j < nk; j++) one(line, j, tally);
        (void)fflush(stdout);
    }
    fclose(f);

    printf("amdrt: %u kernels through gfx942 and onto the card\n",
           tally[SW_KEPT] + tally[SW_FE] + tally[SW_BE] + tally[SW_CARD] +
           tally[SW_CRASH] + tally[SW_HUNG] + tally[SW_SKIP]);
    printf("  %4u kept\n", tally[SW_KEPT]);
    printf("  %4u the front end would not lower\n", tally[SW_FE]);
    printf("  %4u the back end would not emit\n", tally[SW_BE]);
    printf("  %4u would not run on the card\n", tally[SW_CARD]);
    printf("  %4u took the process down\n", tally[SW_CRASH]);
    printf("  %4u still running after %u seconds\n", tally[SW_HUNG], SW_SECS);
    printf("  %4u not a cubin\n", tally[SW_SKIP]);
    return 0;
}

int main(int argc, char **argv)
{
    const char *name;
    FILE       *f;
    lt_gtgt_t   t;
    uint32_t    n, bad = 0u;

    if (argc == 2 && strcmp(argv[1], "-b") == 0) return block();
    if (argc == 2 && strcmp(argv[1], "-r") == 0) return rounds();
    if (argc == 4 && strcmp(argv[1], "-c") == 0) return cubin(argv[2], argv[3]);
    if (argc == 4 && strcmp(argv[1], "-s") == 0) return sweep(argv[2], argv[3]);
    if (argc < 3) { fprintf(stderr, "usage: amdrt k.hsaco kernel\n"); return 2; }

    f = fopen(argv[1], "rb");
    if (f == NULL) { fprintf(stderr, "amdrt: cannot read %s\n", argv[1]); return 1; }
    n = (uint32_t)fread(IMG, 1u, sizeof IMG, f);
    fclose(f);

    if (lt_load(&M, IMG, n) != LT_OK) { fprintf(stderr, "amdrt: not an image\n"); return 1; }
    name = argv[2];
    t = lt_gtgt(M.eflags);
    printf("amdrt: %s, kernel %s, target %u\n", argv[1], name, (unsigned)t);

    if (gshape(name)) return 1;
    printf("amdrt: %u parameters in %u bytes, %u of them buffers\n",
           PR.n, PR.size, lt_kbufs(&PR));
    if (lower(name, t)) return 1;
    printf("amdrt: ours is %u bytes of code, %u bytes of object\n", A.clen, A.olen);

    f = fopen("ours.hsaco", "wb");
    if (f != NULL) { fwrite(A.obj, 1u, A.olen, f); fclose(f); }

    { int nd = 0;
      if (amup()) return 1;
      if (ck("count", hipGetDeviceCount(&nd))) return 1;
      if (ck("setdev", hipSetDevice(0))) return 1; }

    seedscr();
    if (oncard(IMG, name, 0, GOT1)) { fprintf(stderr, "amdrt: the original would not run\n"); return 1; }
    if (oncard(A.obj, name, 1, GOT2)) { fprintf(stderr, "amdrt: ours would not run\n"); return 1; }

    for (uint32_t i = 0; i < SW_SCR; i++) if (GOT1[i] != GOT2[i]) bad++;
    printf("amdrt: the original changed %u bytes, ours changed %u\n",
           moved(GOT1), moved(GOT2));
    printf("amdrt: %s  (%u of %u scratch bytes differ)\n",
           bad == 0u ? "AGREED" : "DISAGREED", bad, SW_SCR);
    return bad == 0u ? 0 : 1;
}
