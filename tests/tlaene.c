/*
 * tlaene.c — one workload over devices backed by unlike engines, with the
 * only route between them a copy the program asks for.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_laene.h"
#include "lt_nvd.h"
#include "lt_gcn.h"
#include "lt_why.h"
#include "aql_ids.h"
#include "kfd_ids.h"
#include "gcn_tgt.h"
#include <math.h>

/* ---- The workload ---- */

#define LA_N    64u
#define LA_T    16u
#define LA_E    (LA_N * LA_N)
#define LA_B    (LA_E * 4u)
#define LA_TILE (LA_N / LA_T)
#define LA_HALF (LA_TILE / 2u)
#define LA_LANE (LA_T * LA_T)
#define LA_KRN  "tsgemm"
#define LA_IMG  "tests/kernels/tile_sgemm_942.hsaco"

#define LA_GPU0 0x1E1Eu
#define LA_GPU1 0x1E1Fu
#define LA_RING 4096u
#define LA_CODE 65536u
#define LA_FLAG (LT_KC_ALLOC_MEM_FLAGS_GTT | LT_KC_ALLOC_MEM_FLAGS_WRITABLE)
#define LA_XFLG (LT_KC_ALLOC_MEM_FLAGS_GTT | LT_KC_ALLOC_MEM_FLAGS_EXECUTABLE)

/* ---- What one device was lent ---- */

typedef struct {
    lt_dvst_t *d;
    uint64_t   a, b, c, karg, kd;
    uint32_t   qid;
} lae_t;

static uint8_t  IMG[1u << 20];
static float    MA[LA_E], MB[LA_E];
static float    GOT[LA_E], REF0[LA_E], REF1[LA_E];
static lt_img_t EM;

/* ---- Inputs ---- */

static float pat(uint32_t k)
{
    union { uint32_t u; float f; } c;

    c.u = 0x3F800000u | ((k * 2654435761u) >> 9);
    return c.f - 1.5f;
}

static void seed(void)
{
    for (uint32_t k = 0; k < LA_E; k++) {
        MA[k] = pat(k + 1u);
        MB[k] = pat(k + 0x5000u);
    }
}

static uint32_t bits(float v)
{
    uint32_t u;

    memcpy(&u, &v, sizeof u);
    return u;
}

static uint32_t rdbin(const char *path, void *dst, uint32_t max)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) return 0u;
    n = fread(dst, 1u, max, f);
    (void)fclose(f);
    return (uint32_t)n;
}

/* ---- The image, as its own program headers place it ---- */

static uint64_t rd(const uint8_t *p, uint32_t w)
{
    uint64_t v = 0u;

    for (uint32_t i = 0u; i < w; i++) v |= (uint64_t)p[i] << (8u * i);
    return v;
}

static uint32_t segs(const uint8_t *f, uint32_t n, uint8_t *dst, uint32_t max)
{
    uint64_t phoff = rd(f + 32, 8u), top = 0u;
    uint32_t phnum = (uint32_t)rd(f + 56, 2u), phsz = (uint32_t)rd(f + 54, 2u);

    for (uint32_t i = 0u; i < phnum; i++) {
        const uint8_t *ph = f + phoff + (uint64_t)i * phsz;
        uint64_t off = rd(ph + 8, 8u), va = rd(ph + 16, 8u);
        uint64_t fsz = rd(ph + 32, 8u), msz = rd(ph + 40, 8u);

        if (rd(ph, 4u) != 1u) continue;
        if (va + msz > max || off + fsz > n) return 0u;
        memcpy(dst + va, f + off, (size_t)fsz);
        if (va + msz > top) top = va + msz;
    }
    return (uint32_t)top;
}

static void saywhy(void)
{
    uint32_t n = lt_wn();

    for (uint32_t k = 0; k < n; k++) {
        const lt_wrec_t *r = lt_wat(k);

        if (r == NULL) continue;
        printf("  W%03u %s at %u a %u b %u %s\n", r->code, lt_wname(r->code),
               r->at, r->a, r->b,
               r->what != NULL ? r->what : lt_wtext(r->code));
    }
}

/* ---- Bringing one device up and lending it what it needs ---- */

static int up(lae_t *L, uint32_t gpu, lt_laene_eng_t eng)
{
    uint64_t h = 0u, code = 0u, ring = 0u;
    uint32_t n = rdbin(LA_IMG, IMG, (uint32_t)sizeof IMG);
    const lt_sym_t *s;

    memset(L, 0, sizeof *L);
    if (n == 0u) return 0;
    if (lt_load(&EM, IMG, n) != LT_OK) return 0;
    if (lt_gtgt(EM.eflags) != LT_G_GFX942) return 0;
    s = lt_symb(&EM, LA_KRN, ".kd");
    if (s == NULL) return 0;

    if (lt_laene_add(gpu, (uint32_t)LT_G_GFX942, eng, &L->d) != LT_OK)
        return 0;
    if (lt_dvacq(L->d, 1u) != LT_OK) return 0;
    if (lt_dvrun(L->d, LT_KC_RUNTIME_ENABLE_MODE_ENABLE_MASK) != LT_OK)
        return 0;

    if (lt_laene_new(L->d, LA_CODE, LA_XFLG, &h, &code) != LT_OK) return 0;
    if (segs(IMG, n, (uint8_t *)(uintptr_t)code, LA_CODE) == 0u) return 0;
    L->kd = code + s->val;

    if (lt_laene_new(L->d, LA_B, LA_FLAG, &h, &L->a) != LT_OK) return 0;
    if (lt_laene_new(L->d, LA_B, LA_FLAG, &h, &L->b) != LT_OK) return 0;
    if (lt_laene_new(L->d, LA_B, LA_FLAG, &h, &L->c) != LT_OK) return 0;
    if (lt_laene_new(L->d, LA_RING, LA_FLAG, &h, &L->karg) != LT_OK) return 0;
    if (lt_laene_new(L->d, 3u * LA_RING, LA_FLAG, &h, &ring) != LT_OK)
        return 0;

    return lt_dvqn(L->d, LT_KC_QUEUE_TYPE_COMPUTE_AQL, ring, LA_RING,
                   ring + LA_RING, ring + 2u * LA_RING, &L->qid, &h) == LT_OK;
}

static int pair(lae_t *x, lae_t *y, lt_laene_eng_t ex, lt_laene_eng_t ey)
{
    lt_wclr();
    lt_laene_reset();
    return up(x, LA_GPU0, ex) && up(y, LA_GPU1, ey);
}

/* ---- One dispatch, over as many tile rows as it was given ---- */

static int fire(const lae_t *L, uint64_t a, uint64_t c, uint32_t rows)
{
    uint8_t  pkt[LT_AQ_Z_DISPATCH];
    uint64_t *k = (uint64_t *)(uintptr_t)L->karg;
    uint32_t  n = LA_N;

    memset(k, 0, 32u);
    k[0] = a;
    k[1] = L->b;
    k[2] = c;
    memcpy(k + 3, &n, 4u);

    memset(pkt, 0, sizeof pkt);
    lt_dvp64(pkt, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_DISPATCH);
    lt_dvp64(pkt, LT_AQ_DISPATCH_SETUP, 2u);
    lt_dvp64(pkt, LT_AQ_DISPATCH_WORKGROUP_SIZE_X, LA_LANE);
    lt_dvp64(pkt, LT_AQ_DISPATCH_WORKGROUP_SIZE_Y, 1u);
    lt_dvp64(pkt, LT_AQ_DISPATCH_WORKGROUP_SIZE_Z, 1u);
    lt_dvp64(pkt, LT_AQ_DISPATCH_GRID_SIZE_X, LA_TILE * LA_LANE);
    lt_dvp64(pkt, LT_AQ_DISPATCH_GRID_SIZE_Y, rows);
    lt_dvp64(pkt, LT_AQ_DISPATCH_GRID_SIZE_Z, 1u);
    lt_dvp64(pkt, LT_AQ_DISPATCH_KERNEL_OBJECT, L->kd);
    lt_dvp64(pkt, LT_AQ_DISPATCH_KERNARG_ADDRESS, L->karg);
    return lt_dvpkt(L->d, L->qid, pkt) == LT_OK;
}

static void inputs(const lae_t *L)
{
    memcpy((void *)(uintptr_t)L->a, MA, LA_B);
    memcpy((void *)(uintptr_t)L->b, MB, LA_B);
    memset((void *)(uintptr_t)L->c, 0, LA_B);
}

static int whole(const lae_t *L, float *out)
{
    inputs(L);
    lt_wclr();
    if (!fire(L, L->a, L->c, LA_TILE)) { saywhy(); return 0; }
    memcpy(out, (const void *)(uintptr_t)L->c, LA_B);
    return 1;
}


/* ---- What the answer should be ---- */

static double mref(uint32_t r, uint32_t c, double *mag)
{
    double s = 0.0, m = 0.0;

    for (uint32_t l = 0; l < LA_N; l++) {
        double a = (double)MA[r * LA_N + l];
        double b = (double)MB[l * LA_N + c];

        s += a * b;
        m += fabs(a * b);
    }
    *mag = m;
    return s;
}

static int held(const float *w)
{
    double   nu  = (double)(LA_N + 4u) * 5.9604644775390625e-08;
    double   gam = nu / (1.0 - nu);
    double   wr  = 0.0;
    uint32_t bad = 0u;

    for (uint32_t r = 0; r < LA_N; r++)
        for (uint32_t c = 0; c < LA_N; c++) {
            double mag = 0.0, want = mref(r, c, &mag);
            double e   = fabs((double)w[r * LA_N + c] - want);

            if (mag > 0.0 && e / mag > wr) wr = e / mag;
            if (e <= gam * mag) continue;
            if (bad++ < 4u)
                printf("  [%u][%u]: %.9g, wanted %.9g\n", r, c,
                       (double)w[r * LA_N + c], want);
        }
    printf("  %ux%ux%u, bound %.3g, worst %.3g, %u outside\n", LA_N, LA_N,
           LA_N, gam, wr, bad);
    return bad == 0u;
}

static uint32_t differ(const float *x, const float *y)
{
    uint32_t bad = 0u;

    for (uint32_t k = 0; k < LA_E; k++) {
        if (bits(x[k]) == bits(y[k])) continue;
        if (bad++ < 4u)
            printf("  [%u]: %.9g and %.9g\n", k, (double)x[k], (double)y[k]);
    }
    return bad;
}

/* ---- What has to be here ---- */

#define NEEDCARD() do { if (!lt_ndup()) \
    SKIP("no NVIDIA driver or device here"); } while (0)
#define NEEDIMG(r) do { if (!(r)) SKIP("no " LA_IMG); } while (0)

static void lae01(void)
{
    lae_t x, y;

    TH_NEEDHOST();
    NEEDCARD();
    NEEDIMG(pair(&x, &y, LT_LAENE_CARD, LT_LAENE_HOST));

    CHEQI(lt_dvn(), 2);
    CHEQI(lt_dveng(x.d), LT_LAENE_CARD);
    CHEQI(lt_dveng(y.d), LT_LAENE_HOST);
    CHNE(lt_dvnod(x.d)->gpu, lt_dvnod(y.d)->gpu);
    CHEQI(lt_dvnod(x.d)->tgt, LT_G_GFX942);
    CHEQI(lt_dvnod(y.d)->tgt, LT_G_GFX942);
    CHEQI(lt_dvnod(x.d)->gfxver, 90402);
    CHSUB(lt_dvnod(x.d)->isa, "gfx942");
    CHECK(strcmp(lt_dvenm(LT_LAENE_CARD), lt_dvenm(LT_LAENE_HOST)) != 0);
    printf("  device 0 presents %s backed by %s\n", lt_dvnod(x.d)->isa,
           lt_dvenm(lt_dveng(x.d)));
    printf("  device 1 presents %s backed by %s\n", lt_dvnod(y.d)->isa,
           lt_dvenm(lt_dveng(y.d)));
    PASS();
}
TH_REG("lae", 1, "two devices present one target and are backed by two engines",
       lae01)

static void lae02(void)
{
    lae_t x, y;

    TH_NEEDHOST();
    NEEDCARD();
    NEEDIMG(pair(&x, &y, LT_LAENE_CARD, LT_LAENE_HOST));

    CHNE(x.a, y.a);
    CHECK(lt_dvat(x.d, y.a, LA_B) == NULL);
    CHECK(lt_dvat(y.d, x.a, LA_B) == NULL);
    CHEQI(lt_laene_copy(x.d, y.a, y.d, y.a, LA_B), LT_EBAD);
    CHEQI(lt_wat(lt_wn() - 1u)->code, LT_W_LXDEV);
    CHEQI(lt_laene_copy(x.d, x.a, y.d, y.a, LA_B + 1u), LT_EBAD);
    CHEQI(lt_wat(lt_wn() - 1u)->code, LT_W_LXSIZE);
    PASS();
}
TH_REG("lae", 2, "an address of one device resolves in no other", lae02)

static void lae03(void)
{
    lae_t x, y;

    TH_NEEDHOST();
    NEEDCARD();
    NEEDIMG(pair(&x, &y, LT_LAENE_CARD, LT_LAENE_HOST));
    seed();

    memcpy((void *)(uintptr_t)x.a, MA, LA_B);
    memset((void *)(uintptr_t)y.a, 0, LA_B);
    CHEQI(lt_laene_copy(x.d, x.a, y.d, y.a, LA_B), LT_OK);
    CHEQI(memcmp((const void *)(uintptr_t)y.a, MA, LA_B), 0);

    memset((void *)(uintptr_t)x.b, 0, LA_B);
    CHEQI(lt_laene_copy(y.d, y.a, x.d, x.b, LA_B), LT_OK);
    CHEQI(memcmp((const void *)(uintptr_t)x.b, MA, LA_B), 0);
    PASS();
}
TH_REG("lae", 3, "a copy carries bytes from one backing engine to the other",
       lae03)

static void lae04(void)
{
    lae_t x, y;

    TH_NEEDHOST();
    NEEDCARD();
    NEEDIMG(pair(&x, &y, LT_LAENE_CARD, LT_LAENE_HOST));
    seed();

    CHECK(whole(&x, REF0));
    CHECK(held(REF0));
    CHECK(whole(&y, REF1));
    CHEQ(differ(REF0, REF1), 0u);
    printf("  whole on %s and on %s, no element differs\n",
           lt_dvenm(lt_dveng(x.d)), lt_dvenm(lt_dveng(y.d)));
    PASS();
}
TH_REG("lae", 4, "the same sgemm on either device alone gives the same bits",
       lae04)

static void lae05(void)
{
    lae_t    x, y;
    uint64_t half = (uint64_t)(LA_N / 2u) * LA_N * 4u;

    TH_NEEDHOST();
    NEEDCARD();
    NEEDIMG(pair(&x, &y, LT_LAENE_CARD, LT_LAENE_HOST));
    seed();

    CHECK(whole(&x, REF0));

    inputs(&x);
    memset((void *)(uintptr_t)y.a, 0, LA_B);
    memset((void *)(uintptr_t)y.b, 0, LA_B);
    memset((void *)(uintptr_t)y.c, 0, LA_B);
    CHEQI(lt_laene_copy(x.d, x.a, y.d, y.a, LA_B), LT_OK);
    CHEQI(lt_laene_copy(x.d, x.b, y.d, y.b, LA_B), LT_OK);

    CHECK(fire(&x, x.a, x.c, LA_HALF));
    CHECK(fire(&y, y.a + half, y.c + half, LA_HALF));
    CHEQI(lt_laene_copy(x.d, x.c, y.d, y.c, half), LT_OK);

    memcpy(GOT, (const void *)(uintptr_t)y.c, LA_B);
    CHECK(held(GOT));
    CHEQ(differ(GOT, REF0), 0u);
    printf("  %u rows on %s, %u on %s, %u bytes lent across\n", LA_N / 2u,
           lt_dvenm(lt_dveng(x.d)), LA_N / 2u, lt_dvenm(lt_dveng(y.d)),
           (unsigned)(2u * LA_B + half));
    PASS();
}
TH_REG("lae", 5, "half the sgemm on each device answers what either answers whole",
       lae05)

static void lae06(void)
{
    lae_t x, y;

    TH_NEEDHOST();
    NEEDIMG(pair(&x, &y, LT_LAENE_HOST, LT_LAENE_EMU));
    seed();

    CHECK(whole(&x, REF0));
    CHECK(held(REF0));
    CHECK(whole(&y, REF1));
    CHEQ(differ(REF0, REF1), 0u);
    printf("  whole on %s and on the %s, no element differs\n",
           lt_dvenm(lt_dveng(x.d)), lt_dvenm(lt_dveng(y.d)));
    PASS();
}
TH_REG("lae", 6, "a device backed by the emulator answers the sgemm as the host does",
       lae06)
