/*
 * tvk.c — the SPIR-V back end on a real Vulkan device.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef _WIN32
#define _GNU_SOURCE
#endif

#include "tharns.h"
#include "lt_vk.h"
#include "lt_cfg.h"
#include "lt_why.h"
#include "lt_x86.h"
#include "lt_gcn.h"
#include <stdlib.h>
#include <string.h>

static lt_blk_t  B;
static lt_kmod_t S;
static lt_vk_t   V;
static lt_lnch_t LN;
static lt_vbuf_t BF[LT_MAX_VBUF];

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

static int32_t bin(lt_blk_t *b, uint32_t op, lt_itype_t t, int32_t p, int32_t q)
{
    int32_t a[3];

    a[0] = lt_bval(b);
    a[1] = p;
    a[2] = q;
    if (lt_bemit(b, op, t, a, 3u, 0, 0u) != LT_OK) return LT_V_NONE;
    return a[0];
}

static void vadd(void)
{
    int32_t st[3];

    lt_bini(&B);
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t pb = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 2, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t x = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t y = bin(&B, LT_IR_LOAD, LT_IT_I32, pb, off);
    int32_t z = bin(&B, LT_IR_IADD, LT_IT_I32, x, y);

    st[0] = po; st[1] = off; st[2] = z;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void cbr(void)
{
    int32_t st[3], br[2];

    lt_bini(&B);
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t x  = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t c  = bin(&B, LT_IR_CMP, LT_IT_I32, x, kon(&B, 3, LT_IT_I32));
    int32_t hi = lt_bget(&B, "$hi", 3u);
    int32_t en = lt_bget(&B, "$en", 3u);

    B.ins[B.nins - 1u].imm = (int64_t)LT_CM_LT;
    br[0] = c; br[1] = hi;
    (void)lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    st[0] = po; st[1] = off; st[2] = kon(&B, 70, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_BR, LT_IT_NONE, &en, 1u, 0, 0u);
    (void)lt_bmark(&B, "$hi", 3u);
    st[2] = kon(&B, 7, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bmark(&B, "$en", 3u);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void xlane(void)
{
    int32_t st[3];

    lt_bini(&B);
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i0 = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i0, kon(&B, 4, LT_IT_U64));
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t z = kon(&B, 0, LT_IT_U64);

    st[0] = z; st[1] = off; st[2] = v;
    (void)lt_bemit(&B, LT_IR_SSTORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_BAR, LT_IT_NONE, NULL, 0u, 0, 0u);

    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t j  = bin(&B, LT_IR_IADD, LT_IT_U64, i, kon(&B, 1, LT_IT_U64));
    int32_t m  = bin(&B, LT_IR_BAND, LT_IT_U64, j, kon(&B, 7, LT_IT_U64));
    int32_t o2 = bin(&B, LT_IR_IMUL, LT_IT_U64, m, kon(&B, 4, LT_IT_U64));
    int32_t w  = bin(&B, LT_IR_SLOAD, LT_IT_I32, z, o2);

    st[0] = po; st[1] = off; st[2] = w;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    B.smem = 32u;
}

static void lane(void)
{
    int32_t st[3];

    lt_bini(&B);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t l  = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LANE);

    st[0] = po; st[1] = off; st[2] = l;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void bset(uint32_t i, void *host, uint32_t size, int32_t arg)
{
    BF[i].host = host;
    BF[i].size = size;
    BF[i].arg  = arg;
    BF[i].into = -1;
    BF[i].off  = 0u;
}

static void lset(uint32_t lx, uint32_t gx)
{
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = lx;
    LN.lsz[1] = 1u;
    LN.lsz[2] = 1u;
    LN.gsz[0] = gx;
    LN.gsz[1] = 1u;
    LN.gsz[2] = 1u;
}

static void vk01(void)
{
    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");
    CHNE(V.name[0], 0);
    CHNE(V.base, 0u);
    CHECK(V.api >= VK_API_VERSION_1_2);
    printf("  device: %s (api %u.%u.%u, queue family %u)\n", V.name,
           V.api >> 22, (V.api >> 12) & 0x3FFu, V.api & 0xFFFu, V.qfam);
    PASS();
}
TH_REG("vk", 1, "the loader opens and names a compute device", vk01)

static void vk02(void)
{
    static int32_t a[16], b[16], c[16];
    uint32_t       lsz[3] = { 16u, 1u, 1u };

    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");
    vadd();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, lsz), LT_OK);

    for (int k = 0; k < 16; k++) { a[k] = k; b[k] = 100 * k; c[k] = -1; }
    bset(0u, a, sizeof a, 0);
    bset(1u, b, sizeof b, 1);
    bset(2u, c, sizeof c, 2);
    lset(16u, 1u);
    CHEQI(lt_vkrun(&V, &S, &LN, BF, 3u), LT_OK);
    for (int k = 0; k < 16; k++) CHEQI(c[k], 101 * k);
    PASS();
}
TH_REG("vk", 2, "a vector add emitted for SPIR-V runs on the GPU", vk02)

static void vk03(void)
{
    static int32_t a[8], o[8];
    uint32_t       lsz[3] = { 8u, 1u, 1u };

    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");
    cbr();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, lsz), LT_OK);

    for (int k = 0; k < 8; k++) { a[k] = k; o[k] = -1; }
    bset(0u, a, sizeof a, 0);
    bset(1u, o, sizeof o, 1);
    lset(8u, 1u);
    CHEQI(lt_vkrun(&V, &S, &LN, BF, 2u), LT_OK);
    for (int k = 0; k < 8; k++) CHEQI(o[k], (k < 3) ? 7 : 70);
    PASS();
}
TH_REG("vk", 3, "the compare-and-branch block takes both arms", vk03)

static lt_res_t onx86(const int32_t *a, int32_t *o, uint32_t n)
{
    static lt_xmod_t X;
    static lt_lnch_t XL;

    lt_xini(&X);
    if (lt_xemit(&X, &B) != LT_OK) return LT_EBAD;
    memset(&XL, 0, sizeof XL);
    XL.arg[0] = (uint64_t)(uintptr_t)a;
    XL.arg[1] = (uint64_t)(uintptr_t)o;
    XL.lsz[0] = n;
    XL.gsz[0] = 1u;
    return lt_xrun(&X, &XL);
}

static void vk04(void)
{
    static int32_t a[8], o[8], x[8];
    uint32_t       lsz[3] = { 8u, 1u, 1u };

    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");
    xlane();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, lsz), LT_OK);

    for (int k = 0; k < 8; k++) { a[k] = 10 + k; o[k] = -1; x[k] = -2; }
    if (onx86(a, x, 8u) != LT_OK) SKIP("no x86 host to compare against");

    bset(0u, a, sizeof a, 0);
    bset(1u, o, sizeof o, 1);
    lset(8u, 1u);
    CHEQI(lt_vkrun(&V, &S, &LN, BF, 2u), LT_OK);
    for (int k = 0; k < 8; k++) CHEQI(o[k], x[k]);
    for (int k = 0; k < 8; k++) CHEQI(o[k], 10 + ((k + 1) & 7));
    PASS();
}
TH_REG("vk", 4, "the barrier block reads across lanes as x86 does", vk04)

static uint8_t  IMG[8192];
static lt_img_t M;
static lt_glow_t G;
static lt_vmap_t VM;

static uint32_t slurp(const char *path)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) return 0u;
    n = fread(IMG, 1u, sizeof IMG, f);
    (void)fclose(f);
    return (uint32_t)n;
}

static void vk05(void)
{
    static float    a[16], b[16], c[16];
    static uint64_t karg[5];
    uint32_t        lsz[3] = { 8u, 1u, 1u };
    lt_gkd_t        kd;
    uint32_t        n;

    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");
    n = slurp("tests/kernels/tri_vadd.hsaco");
    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQ(lt_gtgt(M.eflags), LT_G_GFX1100);
    CHEQI(lt_gkd(&kd, &M, "vector_add"), LT_OK);

    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&G, &B, &VM, LT_G_GFX1100);
    CHEQI(lt_gkern(&G, IMG + kd.code, kd.size, &kd), LT_OK);

    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, lsz), LT_OK);

    for (int k = 0; k < 16; k++) { a[k] = (float)k; b[k] = 0.25f * (float)k; c[k] = -1.0f; }
    karg[0] = 0u; karg[1] = 0u; karg[2] = 0u; karg[3] = 16u; karg[4] = 8u;

    bset(0u, karg, sizeof karg, 0);
    bset(1u, a, sizeof a, -1);
    bset(2u, b, sizeof b, -1);
    bset(3u, c, sizeof c, -1);
    BF[1].into = 0; BF[1].off = 0u;
    BF[2].into = 0; BF[2].off = 8u;
    BF[3].into = 0; BF[3].off = 16u;

    lset(8u, 2u);
    CHEQI(lt_vkrun(&V, &S, &LN, BF, 4u), LT_OK);
    for (int k = 0; k < 16; k++) CHEQ(c[k], a[k] + b[k]);
    PASS();
}
TH_REG("vk", 5, "tri_vadd.hsaco decoded from AMD runs on this GPU", vk05)

static void lmem(int bar)
{
    int32_t st[3], nx;

    lt_bini(&B);
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i0 = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i0, kon(&B, 4, LT_IT_U64));
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t z = kon(&B, 0, LT_IT_U64);

    st[0] = z; st[1] = kon(&B, 8, LT_IT_U64); st[2] = v;
    (void)lt_bemit(&B, LT_IR_LSTORE, LT_IT_I32, st, 3u, 0, 0u);
    if (bar) {
        (void)lt_bemit(&B, LT_IR_BAR, LT_IT_NONE, NULL, 0u, 0, 0u);
    } else {
        nx = lt_bget(&B, "$nx", 3u);
        (void)lt_bemit(&B, LT_IR_BR, LT_IT_NONE, &nx, 1u, 0, 0u);
        (void)lt_bmark(&B, "$nx", 3u);
    }

    int32_t w = bin(&B, LT_IR_LLOAD, LT_IT_I32, z, kon(&B, 8, LT_IT_U64));

    st[0] = po; st[1] = off; st[2] = w;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    B.lmem = 64u;
}

static void vk06(void)
{
    static int32_t a[16], c[16];
    uint32_t       lsz[3] = { 16u, 1u, 1u };

    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");
    lmem(1);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, lsz), LT_OK);

    for (int k = 0; k < 16; k++) { a[k] = 7 * k + 1; c[k] = -1; }
    bset(0u, a, sizeof a, 0);
    bset(1u, c, sizeof c, 1);
    lset(16u, 1u);
    CHEQI(lt_vkrun(&V, &S, &LN, BF, 2u), LT_OK);
    for (int k = 0; k < 16; k++) CHEQI(c[k], 7 * k + 1);
    PASS();
}
TH_REG("vk", 6, "a local slab is private to the lane across a barrier on the GPU", vk06)

static void vk08(void)
{
    static int32_t a[16], c[16];
    uint32_t       lsz[3] = { 16u, 1u, 1u };

    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");
    lmem(0);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, lsz), LT_OK);

    for (int k = 0; k < 16; k++) { a[k] = 7 * k + 1; c[k] = -1; }
    bset(0u, a, sizeof a, 0);
    bset(1u, c, sizeof c, 1);
    lset(16u, 1u);
    CHEQI(lt_vkrun(&V, &S, &LN, BF, 2u), LT_OK);
    for (int k = 0; k < 16; k++) CHEQI(c[k], 7 * k + 1);
    PASS();
}
TH_REG("vk", 8, "a local slab survives the branch that splits the block", vk08)

/* ---- Which device ---- */

static void vk07(void)
{
    static lt_vk_t W;
    lt_res_t       r;

    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");

#ifdef _WIN32
    (void)_putenv("LT_VKDEV=no such adapter");
#else
    (void)setenv("LT_VKDEV", "no such adapter", 1);
#endif
    (void)lt_cfini();
    lt_wclr();
    r = lt_vkini(&W);
#ifdef _WIN32
    (void)_putenv("LT_VKDEV=");
#else
    (void)unsetenv("LT_VKDEV");
#endif
    (void)lt_cfini();

    CHEQI(r, LT_EISA);
    CHNE(lt_wn(), 0u);
    CHEQI(lt_wat(lt_wn() - 1u)->code, LT_W_NOVKDEV);
    PASS();
}
TH_REG("vk", 7, "a device name nothing answers to refuses rather than falling back", vk07)

static void vk09(void)
{
    static uint32_t o[16];
    uint32_t        lsz[3] = { 16u, 1u, 1u };
    uint32_t        w;

    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");
    w = (V.sgmn != 0u) ? V.sgmn : V.sgsz;
    w = (w >= 2u) ? w / 2u : 0u;
    if (w == 0u) SKIP("the device names no subgroup width to fall short of");

    lane();
    B.wave = w;
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, lsz), LT_OK);
    CHEQ(S.wave, w);

    memset(o, 0, sizeof o);
    bset(0u, o, sizeof o, 0);
    lset(16u, 1u);
    lt_wclr();
    CHEQI(lt_vkrun(&V, &S, &LN, BF, 1u), LT_EISA);
    CHNE(lt_wn(), 0u);
    CHEQI(lt_wat(0)->code, LT_W_BADWIDTH);
    printf("  %s offers %u and reaches %u to %u, and %u is named as short\n",
           V.name, V.sgsz, V.sgmn, V.sgmx, w);
    PASS();
}
TH_REG("vk", 9, "a wave narrower than the device reaches refuses by name", vk09)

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
    st[0] = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    il  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    st[1] = bin(&B, LT_IR_IMUL, LT_IT_U64, il, kon(&B, 4, LT_IT_U64));
    il  = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    ac  = kon(&B, 100, LT_IT_U32);
    n   = kon(&B, 0, LT_IT_U32);
    one = kon(&B, 1, LT_IT_U32);
    p   = lt_bval(&B);
    c   = lt_bval(&B);
    lp  = lt_bget(&B, "$lp", 3u);
    ou  = lt_bget(&B, "$ou", 3u);
    en  = lt_bget(&B, "$en", 3u);
    bput(LT_IR_BAND, LT_IT_U32, p, il, kon(&B, 3, LT_IT_U32), 0);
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
    bput(LT_IR_IADD, LT_IT_U32, ac, ac, kon(&B, 1000, LT_IT_U32), 0);
    (void)lt_bmark(&B, "$en", 3u);
    sput(LT_IR_POPEXEC, LT_V_NONE);
    st[2] = ac;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);
    sput(LT_IR_EXIT, LT_V_NONE);
}

static void offrun(uint32_t *flow)
{
    static int32_t o[32];
    uint32_t       lsz[3] = { 32u, 1u, 1u };

    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, lsz), LT_OK);
    *flow = S.sflow;
    for (int k = 0; k < 32; k++) o[k] = -1;
    bset(0u, o, sizeof o, 0);
    lset(32u, 1u);
    CHEQI(lt_vkrun(&V, &S, &LN, BF, 1u), LT_OK);
    for (int k = 0; k < 32; k++) CHEQI(o[k], ((k & 3) == 0) ? 100 : 1100 + k * (k - 1) / 2);
}

static void vk10(void)
{
    static char on[]  = "LT_OPT=+spvflow";
    static char off[] = "LT_OPT=";
    uint32_t    flow  = 0u;

    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");
    offk();
    offrun(&flow);
    CHEQ(flow, 0u);
    (void)putenv(on);
    (void)lt_cfini();
    offrun(&flow);
    (void)putenv(off);
    (void)lt_cfini();
    CHEQ(flow, 1u);
    PASS();
}
TH_REG("vk", 10, "a lane leaves a loop on the GPU when its own EXEC bit clears", vk10)

static void vk11(void)
{
    static const uint32_t w[27] = {
        0xF4080100u, 0xF8000000u, 0x30020082u, 0x36040083u,
        0x7E080280u, 0x7C98008Cu, 0xBF89FC07u, 0xBE89206Au,
        0xBFA50010u, 0xBE880080u, 0x7E060208u, 0x7C860503u,
        0xBE8A206Au, 0xBFA50008u, 0x300A0682u, 0xDC520000u,
        0x06040005u, 0x81088108u, 0xBF8903F7u, 0x4A080D04u,
        0x8C7E0A7Eu, 0xBFA0FFF4u, 0x8C7E0A7Eu, 0xDC6A0000u,
        0x00060401u, 0x8C7E097Eu, 0xBFB00000u
    };
    static const int32_t sum[4] = { 10, 30, 60, 100 };
    static int32_t  in[16], out[16];
    static uint64_t karg[2];
    lt_gkd_t        kd = { 0u, 0u, 0x0008u, 0u, 0x84u, 40u, 0u, 0u };
    uint32_t        lsz[3] = { 16u, 1u, 1u };

    if (lt_vkini(&V) != LT_OK) SKIP("no Vulkan device with device addresses");
    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&G, &B, &VM, LT_G_GFX1100);
    CHEQI(lt_gkern(&G, (const uint8_t *)w, (uint32_t)sizeof w, &kd), LT_OK);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, lsz), LT_OK);

    for (int k = 0; k < 16; k++) { in[k] = (k + 1) * 10; out[k] = 0x5A; }
    bset(0u, karg, sizeof karg, 0);
    bset(1u, in, sizeof in, -1);
    bset(2u, out, sizeof out, -1);
    BF[1].into = 0; BF[1].off = 0u;
    BF[2].into = 0; BF[2].off = 8u;
    lset(16u, 1u);
    CHEQI(lt_vkrun(&V, &S, &LN, BF, 3u), LT_OK);
    for (int k = 0; k < 12; k++)  CHEQI(out[k], sum[k & 3]);
    for (int k = 12; k < 16; k++) CHEQI(out[k], 0x5A);
    PASS();
}
TH_REG("vk", 11, "an AMD loop left on s_cbranch_execz runs on this GPU", vk11)
