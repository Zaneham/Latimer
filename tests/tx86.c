/*
 * tx86.c — the x86-64 back end.
 *
 * (c) 2026 Zane Hambly.
 */

#define _GNU_SOURCE
#include "tharns.h"
#include "lt_x86.h"
#include "lt_ptx.h"
#include "lt_why.h"
#include "lt_cfg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static lt_blk_t  B;
static lt_pmod_t XPM;
static lt_xmod_t X;
static lt_lnch_t LN;

#if defined(__x86_64__) || defined(_M_X64)
#define GO(r) CHEQI((r), LT_OK)
#else
#define GO(r) do { lt_res_t _r = (r);     if (_r == LT_EISA) SKIP("not an x86-64 host");     CHEQI(_r, LT_OK); } while (0)
#endif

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

static void x8601(void)
{
    static int32_t va[8], vb[8], vo[8];

    lt_bini(&B);
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t pb = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 2, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t x = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t y = bin(&B, LT_IR_LOAD, LT_IT_I32, pb, off);
    int32_t z = bin(&B, LT_IR_IADD, LT_IT_I32, x, y);
    int32_t st[3];

    st[0] = po; st[1] = off; st[2] = z;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);

    for (int k = 0; k < 8; k++) { va[k] = k; vb[k] = 100 * k; vo[k] = -1; }

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)va;
    LN.arg[1] = (uint64_t)(uintptr_t)vb;
    LN.arg[2] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 8u;
    LN.gsz[0] = 1u;

    GO(lt_xrun(&X, &LN));
    for (int k = 0; k < 8; k++) CHEQI(vo[k], 101 * k);
    PASS();
}
TH_REG("x86", 1, "a vector add runs and the numbers come out right", x8601)

static void x8602(void)
{
    static int32_t va[6], vo[6];
    int32_t st[3];

    lt_bini(&B);
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t x  = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t c  = bin(&B, LT_IR_CMP, LT_IT_I32, x, kon(&B, 3, LT_IT_I32));
    int32_t hi = lt_bget(&B, "$hi", 3u);
    int32_t en = lt_bget(&B, "$en", 3u);
    int32_t br[2];

    B.ins[B.nins - 1u].imm = (int64_t)LT_CM_LT;

    br[0] = c; br[1] = hi;
    CHEQI(lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u), LT_OK);

    st[0] = po; st[1] = off; st[2] = kon(&B, 70, LT_IT_I32);
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_BR, LT_IT_NONE, &en, 1u, 0, 0u), LT_OK);

    CHEQI(lt_bmark(&B, "$hi", 3u), LT_OK);
    st[2] = kon(&B, 7, LT_IT_I32);
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    CHEQI(lt_bmark(&B, "$en", 3u), LT_OK);

    for (int k = 0; k < 6; k++) { va[k] = k; vo[k] = -1; }

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)va;
    LN.arg[1] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 6u;
    LN.gsz[0] = 1u;

    GO(lt_xrun(&X, &LN));
    for (int k = 0; k < 6; k++) CHEQI(vo[k], (k < 3) ? 7 : 70);
    PASS();
}
TH_REG("x86", 2, "a compare and a branch pick the right side", x8602)

static void x8603(void)
{
    static int32_t vo[4];
    int32_t st[3];

    lt_bini(&B);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));

    st[0] = po; st[1] = off; st[2] = kon(&B, 11, LT_IT_I32);
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);
    st[2] = kon(&B, 99, LT_IT_I32);
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);

    for (int k = 0; k < 4; k++) vo[k] = -1;

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 4u;
    LN.gsz[0] = 1u;

    GO(lt_xrun(&X, &LN));
    for (int k = 0; k < 4; k++) CHEQI(vo[k], 11);
    PASS();
}
TH_REG("x86", 3, "exit ends the lane, not the launch", x8603)

static int32_t fkon(lt_blk_t *b, float v)
{
    union { float f; uint32_t u; } c;

    c.f = v;
    return kon(b, (int64_t)c.u, LT_IT_F32);
}

static void setup(lt_blk_t *b, int32_t *pa, int32_t *po, int32_t *off)
{
    int32_t i;

    lt_bini(b);
    *pa = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    *po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 1, LT_IT_U32), 0);
    i   = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    *off = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));
}

static lt_res_t go(const float *in, float *out, uint32_t n)
{
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)in;
    LN.arg[1] = (uint64_t)(uintptr_t)out;
    LN.lsz[0] = n;
    LN.gsz[0] = 1u;

    lt_xini(&X);
    if (lt_xemit(&X, &B) != LT_OK) return LT_EBAD;
    return lt_xrun(&X, &LN);
}

static int near(float a, float b)
{
    float d = a - b;

    return (d < 0.0f ? -d : d) < 1e-5f;
}

static void x8604(void)
{
    static const float in[4] = { 1.5f, 2.25f, -3.0f, 0.5f };
    static float out[4];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_F32, pa, off);
    int32_t w = bin(&B, LT_IR_FMUL, LT_IT_F32, v, fkon(&B, 3.0f));
    int32_t z = bin(&B, LT_IR_FADD, LT_IT_F32, w, fkon(&B, 0.25f));

    st[0] = po; st[1] = off; st[2] = z;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_F32, st, 3u, 0, 0u), LT_OK);
    GO(go(in, out, 4u));
    for (int k = 0; k < 4; k++) CHECK(near(out[k], in[k] * 3.0f + 0.25f));
    PASS();
}
TH_REG("x86", 4, "float multiply and add come out of SSE", x8604)

static void x8605(void)
{
    static const float in[4] = { 4.0f, 9.0f, 2.25f, 16.0f };
    static float out[4];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_F32, pa, off);
    int32_t r = un(&B, LT_IR_FSQRT, LT_IT_F32, v, 0);
    int32_t g = un(&B, LT_IR_FNEG, LT_IT_F32, r, 0);
    int32_t h = un(&B, LT_IR_FABS, LT_IT_F32, g, 0);
    int32_t q = un(&B, LT_IR_FRCP, LT_IT_F32, h, 0);

    st[0] = po; st[1] = off; st[2] = q;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_F32, st, 3u, 0, 0u), LT_OK);
    GO(go(in, out, 4u));
    CHECK(near(out[0], 0.5f));
    CHECK(near(out[1], 1.0f / 3.0f));
    CHECK(near(out[2], 1.0f / 1.5f));
    CHECK(near(out[3], 0.25f));
    PASS();
}
TH_REG("x86", 5, "sqrt, negate, absolute and reciprocal", x8605)

static void x8606(void)
{
    static const float in[4] = { 1.0f, 5.0f, 2.0f, 9.0f };
    static float out[4];
    int32_t pa, po, off, st[3], br[2];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_F32, pa, off);
    int32_t c = bin(&B, LT_IR_CMP, LT_IT_F32, v, fkon(&B, 3.0f));
    int32_t hi = lt_bget(&B, "$hi", 3u);
    int32_t en = lt_bget(&B, "$en", 3u);

    B.ins[B.nins - 1u].imm = (int64_t)LT_CM_LT;
    br[0] = c; br[1] = hi;
    CHEQI(lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u), LT_OK);

    st[0] = po; st[1] = off; st[2] = fkon(&B, -1.0f);
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_F32, st, 3u, 0, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_BR, LT_IT_NONE, &en, 1u, 0, 0u), LT_OK);
    CHEQI(lt_bmark(&B, "$hi", 3u), LT_OK);
    st[2] = fkon(&B, 1.0f);
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_F32, st, 3u, 0, 0u), LT_OK);
    CHEQI(lt_bmark(&B, "$en", 3u), LT_OK);

    GO(go(in, out, 4u));
    CHECK(near(out[0], 1.0f));
    CHECK(near(out[1], -1.0f));
    CHECK(near(out[2], 1.0f));
    CHECK(near(out[3], -1.0f));
    PASS();
}
TH_REG("x86", 6, "an ordered float compare branches the right way", x8606)

static void x8607(void)
{
    static const float in[4] = { 2.75f, -3.5f, 7.9f, 0.4f };
    static float out[4];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_F32, pa, off);
    int32_t i = un(&B, LT_IR_CVT, LT_IT_I32, v,
                   LT_CPACK(LT_RM_RNE, LT_IT_F32));
    int32_t j = bin(&B, LT_IR_IADD, LT_IT_I32, i, kon(&B, 10, LT_IT_I32));
    int32_t f = un(&B, LT_IR_CVT, LT_IT_F32, j,
                   LT_CPACK(LT_RM_RNE, LT_IT_I32));

    st[0] = po; st[1] = off; st[2] = f;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_F32, st, 3u, 0, 0u), LT_OK);
    GO(go(in, out, 4u));
    CHECK(near(out[0], 12.0f));
    CHECK(near(out[1], 7.0f));
    CHECK(near(out[2], 17.0f));
    CHECK(near(out[3], 10.0f));
    PASS();
}
TH_REG("x86", 7, "conversion both ways knows the source width", x8607)

static void x8608(void)
{
    static const float in[3] = { 1.0f, 2.0f, 3.0f };
    static float out[3];
    int32_t pa, po, off, st[3], a[4];
    lt_res_t r;

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_F32, pa, off);

    a[0] = lt_bval(&B);
    a[1] = v;
    a[2] = fkon(&B, 4.0f);
    a[3] = fkon(&B, 0.5f);
    CHEQI(lt_bemit(&B, LT_IR_FMA, LT_IT_F32, a, 4u, 0, 0u), LT_OK);

    st[0] = po; st[1] = off; st[2] = a[0];
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_F32, st, 3u, 0, 0u), LT_OK);

    r = go(in, out, 3u);
    if (r == LT_EISA) SKIP("no FMA on this host");
    CHEQI(r, LT_OK);
    CHNE(X.nfma, 0u);
    for (int k = 0; k < 3; k++) CHECK(near(out[k], in[k] * 4.0f + 0.5f));
    PASS();
}
TH_REG("x86", 8, "a fused multiply add is fused, or refused", x8608)

static const char VADD[] =
    ".version 8.0\n"
    ".target sm_89\n"
    ".address_size 64\n"
    ".entry vadd (\n"
    "\t.param .u64 pa,\n"
    "\t.param .u64 pb,\n"
    "\t.param .u64 po\n"
    ")\n"
    "{\n"
    "\t.reg .u64 %rd<9>;\n"
    "\t.reg .f32 %f<4>;\n"
    "\tld.param.u64 %rd1, [pa];\n"
    "\tld.param.u64 %rd2, [pb];\n"
    "\tld.param.u64 %rd3, [po];\n"
    "\tmov.u64 %rd4, %tid.x;\n"
    "\tmul.lo.u64 %rd5, %rd4, 4;\n"
    "\tadd.u64 %rd6, %rd1, %rd5;\n"
    "\tld.global.f32 %f1, [%rd6];\n"
    "\tadd.u64 %rd7, %rd2, %rd5;\n"
    "\tld.global.f32 %f2, [%rd7];\n"
    "\tadd.f32 %f3, %f1, %f2;\n"
    "\tadd.u64 %rd8, %rd3, %rd5;\n"
    "\tst.global.f32 [%rd8], %f3;\n"
    "\texit;\n"
    "}\n";

static void x8609(void)
{
    static lt_vmap_t VM;
    static const float ia[5] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
    static const float ib[5] = { 0.5f, 0.25f, -1.0f, 10.0f, 0.0f };
    static float out[5];
    lt_plex_t lx;
    lt_pel_t  e;

    CHEQI(lt_pmod(&XPM, VADD, (uint32_t)(sizeof VADD - 1u)), LT_OK);
    CHEQ(XPM.nfn, 1u);
    CHEQ(XPM.fns[0].nparam, 3u);
    CHEQI(lt_pseek(&XPM, 0u, &lx), LT_OK);

    lt_bini(&B);
    lt_vini(&VM);
    for (;;) {
        CHEQI(lt_pel(&lx, &e), LT_OK);
        if (e.kind == LT_PE_END) break;
        CHEQI(lt_pemit(&B, &VM, &XPM.fns[0], &e), LT_OK);
    }
    CHEQI(lt_bfix(&B), LT_OK);

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)ia;
    LN.arg[1] = (uint64_t)(uintptr_t)ib;
    LN.arg[2] = (uint64_t)(uintptr_t)out;
    LN.lsz[0] = 5u;
    LN.gsz[0] = 1u;

    GO(lt_xrun(&X, &LN));
    for (int k = 0; k < 5; k++) CHECK(near(out[k], ia[k] + ib[k]));
    PASS();
}
TH_REG("x86", 9, "a PTX kernel goes in and the answers come out", x8609)

static void x8610(void)
{
    static const float in[4] = { 1.0f, 8.0f, 0.5f, 64.0f };
    static float out[4];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_F32, pa, off);
    int32_t l = un(&B, LT_IR_FLOG2, LT_IT_F32, v, 0);
    int32_t e = un(&B, LT_IR_FEXP2, LT_IT_F32, l, 0);
    int32_t c = un(&B, LT_IR_FCOS, LT_IT_F32, e, 0);

    st[0] = po; st[1] = off; st[2] = c;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_F32, st, 3u, 0, 0u), LT_OK);
    GO(go(in, out, 4u));
    for (int k = 0; k < 4; k++) CHECK(near(out[k], cosf(in[k])));
    PASS();
}
TH_REG("x86", 10, "log2, exp2 and cos reach libm and come back", x8610)

static void x8611(void)
{
    static int32_t cell[2];
    static int32_t got[8];
    int32_t st[3], at[4];

    lt_bini(&B);
    int32_t pc = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t pg = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t z  = kon(&B, 0, LT_IT_U64);

    at[0] = lt_bval(&B);
    at[1] = pc;
    at[2] = z;
    at[3] = kon(&B, 3, LT_IT_I32);
    CHEQI(lt_bemit(&B, LT_IR_ATOMADD, LT_IT_I32, at, 4u, 0, 0u), LT_OK);

    st[0] = pg; st[1] = off; st[2] = at[0];
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);

    cell[0] = 0; cell[1] = 0;
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)cell;
    LN.arg[1] = (uint64_t)(uintptr_t)got;
    LN.lsz[0] = 8u;
    LN.gsz[0] = 1u;

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);
    GO(lt_xrun(&X, &LN));

    CHEQI(cell[0], 24);
    CHEQI(cell[1], 0);
    for (int k = 0; k < 8; k++) CHEQI(got[k], 3 * k);
    PASS();
}
TH_REG("x86", 11, "an atomic add accumulates and returns the old value", x8611)

static lt_res_t goi(const int32_t *in, int32_t *out, uint32_t n)
{
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)in;
    LN.arg[1] = (uint64_t)(uintptr_t)out;
    LN.lsz[0] = n;
    LN.gsz[0] = 1u;

    lt_xini(&X);
    if (lt_xemit(&X, &B) != LT_OK) return LT_EBAD;
    return lt_xrun(&X, &LN);
}

static void x8612(void)
{
    static const int32_t in[5] = { 17, -9, 0, 100, 3 };
    static int32_t out[5];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t q = bin(&B, LT_IR_IDIV, LT_IT_I32, v, kon(&B, 4, LT_IT_I32));
    int32_t r = bin(&B, LT_IR_IREM, LT_IT_I32, v, kon(&B, 5, LT_IT_I32));
    int32_t z = bin(&B, LT_IR_IADD, LT_IT_I32, q, r);

    st[0] = po; st[1] = off; st[2] = z;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    GO(goi(in, out, 5u));
    for (int k = 0; k < 5; k++) CHEQI(out[k], in[k] / 4 + in[k] % 5);
    PASS();
}
TH_REG("x86", 12, "signed divide and remainder", x8612)

static void x8613(void)
{
    static const int32_t in[3] = { 7, -7, 0 };
    static int32_t out[3];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t q = bin(&B, LT_IR_IDIV, LT_IT_I32, kon(&B, 42, LT_IT_I32), v);

    st[0] = po; st[1] = off; st[2] = q;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    GO(goi(in, out, 3u));
    CHEQI(out[0], 6);
    CHEQI(out[1], -6);
    CHEQI(out[2], 0);
    PASS();
}
TH_REG("x86", 13, "dividing by zero yields zero rather than a trap", x8613)

static void x8614(void)
{
    static const int32_t in[4] = { 5, -5, 40, 0 };
    static int32_t out[4];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t a = bin(&B, LT_IR_IMIN, LT_IT_I32, v, kon(&B, 10, LT_IT_I32));
    int32_t b = bin(&B, LT_IR_IMAX, LT_IT_I32, a, kon(&B, -2, LT_IT_I32));

    st[0] = po; st[1] = off; st[2] = b;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    GO(goi(in, out, 4u));
    CHEQI(out[0], 5);
    CHEQI(out[1], -2);
    CHEQI(out[2], 10);
    CHEQI(out[3], 0);
    PASS();
}
TH_REG("x86", 14, "min and max clamp on the signed side", x8614)

static void x8615(void)
{
    static const int32_t in[4] = { 0, 1, 0, 9 };
    static int32_t out[4];
    int32_t pa, po, off, st[3], se[4];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);

    se[0] = lt_bval(&B);
    se[1] = kon(&B, 111, LT_IT_I32);
    se[2] = kon(&B, 222, LT_IT_I32);
    se[3] = v;
    CHEQI(lt_bemit(&B, LT_IR_SEL, LT_IT_I32, se, 4u, 0, 0u), LT_OK);

    st[0] = po; st[1] = off; st[2] = se[0];
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    GO(goi(in, out, 4u));
    CHEQI(out[0], 222);
    CHEQI(out[1], 111);
    CHEQI(out[2], 222);
    CHEQI(out[3], 111);
    PASS();
}
TH_REG("x86", 15, "select takes the predicate's side", x8615)

static void x8616(void)
{
    static const int32_t in[3] = { 65536, 3, -1 };
    static int32_t out[3];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_U32, pa, off);
    int32_t h = bin(&B, LT_IR_IMULH, LT_IT_U32, v, kon(&B, 65536, LT_IT_U32));

    st[0] = po; st[1] = off; st[2] = h;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u), LT_OK);
    GO(goi(in, out, 3u));
    for (int k = 0; k < 3; k++) {
        uint64_t w = (uint64_t)(uint32_t)in[k] * 65536u;
        CHEQI((uint32_t)out[k], (uint32_t)(w >> 32));
    }
    PASS();
}
TH_REG("x86", 16, "the high half of a multiply is the high half", x8616)

static void x8617(void)
{
    static const int32_t in[4] = { 0, 1, 0x0F0F0F0F, -1 };
    static int32_t out[4];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t c = un(&B, LT_IR_BPOPC, LT_IT_B32, v, 0);

    st[0] = po; st[1] = off; st[2] = c;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_B32, st, 3u, 0, 0u), LT_OK);
    if (goi(in, out, 4u) == LT_EISA) SKIP("no popcnt on this host");
    CHEQI(out[0], 0);
    CHEQI(out[1], 1);
    CHEQI(out[2], 16);
    CHEQI(out[3], 32);
    PASS();
}
TH_REG("x86", 17, "population count", x8617)

static void x8618(void)
{
    static const int32_t in[4] = { 0, 1, 0x40000000, -1 };
    static int32_t out[4];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t c = un(&B, LT_IR_BCLZ, LT_IT_B32, v, 0);

    st[0] = po; st[1] = off; st[2] = c;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_B32, st, 3u, 0, 0u), LT_OK);
    GO(goi(in, out, 4u));
    CHEQI(out[0], 32);
    CHEQI(out[1], 31);
    CHEQI(out[2], 1);
    CHEQI(out[3], 0);
    PASS();
}
TH_REG("x86", 18, "leading zero count, zero included", x8618)

static void x8619(void)
{
    static const int32_t in[3] = { 1, 0x0000000F, (int32_t)0x80000000 };
    static int32_t out[3];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t c = un(&B, LT_IR_BBREV, LT_IT_B32, v, 0);

    st[0] = po; st[1] = off; st[2] = c;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_B32, st, 3u, 0, 0u), LT_OK);
    GO(goi(in, out, 3u));
    CHEQI((uint32_t)out[0], 0x80000000u);
    CHEQI((uint32_t)out[1], 0xF0000000u);
    CHEQI((uint32_t)out[2], 1u);
    PASS();
}
TH_REG("x86", 19, "bit reversal", x8619)

static void x8620(void)
{
    static int32_t cell[8];
    static int32_t got[4];
    int32_t st[3], at[4];
    static const uint32_t ops[4] = {
        LT_IR_ATOMAND, LT_IR_ATOMOR, LT_IR_ATOMMAX, LT_IR_ATOMXCH
    };
    static const int32_t seed[4] = { 0x0F, 0x10, 3, 77 };
    static const int32_t want[4] = { 0x0C, 0x1C, 9, 55 };

    for (int k = 0; k < 4; k++) {
        lt_bini(&B);
        int32_t pc = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
        int32_t pg = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
        int32_t z  = kon(&B, 0, LT_IT_U64);

        at[0] = lt_bval(&B);
        at[1] = pc;
        at[2] = z;
        at[3] = kon(&B, (k == 3) ? 55 : ((k == 2) ? 9 : 0x1C), LT_IT_I32);
        CHEQI(lt_bemit(&B, ops[k], LT_IT_I32, at, 4u, 0, 0u), LT_OK);

        st[0] = pg; st[1] = z; st[2] = at[0];
        CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);

        cell[0] = seed[k];
        memset(&LN, 0, sizeof LN);
        LN.arg[0] = (uint64_t)(uintptr_t)cell;
        LN.arg[1] = (uint64_t)(uintptr_t)&got[k];
        LN.lsz[0] = 1u;
        LN.gsz[0] = 1u;

        lt_xini(&X);
        CHEQI(lt_xemit(&X, &B), LT_OK);
        GO(lt_xrun(&X, &LN));
        CHEQI(got[k], seed[k]);
        CHEQI(cell[0], want[k]);
    }
    PASS();
}
TH_REG("x86", 20, "atomic and, or, max and exchange return the old value", x8620)

static void x8621(void)
{
    static int32_t cell[2];
    static int32_t got[2];
    int32_t st[3], at[5];

    lt_bini(&B);
    int32_t pc = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t pg = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t z  = kon(&B, 0, LT_IT_U64);

    at[0] = lt_bval(&B);
    at[1] = pc;
    at[2] = z;
    at[3] = kon(&B, 5, LT_IT_I32);
    at[4] = kon(&B, 99, LT_IT_I32);
    CHEQI(lt_bemit(&B, LT_IR_ATOMCAS, LT_IT_I32, at, 5u, 0, 0u), LT_OK);

    st[0] = pg; st[1] = z; st[2] = at[0];
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);

    cell[0] = 5;
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)cell;
    LN.arg[1] = (uint64_t)(uintptr_t)got;
    LN.lsz[0] = 1u;
    LN.gsz[0] = 1u;

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);
    GO(lt_xrun(&X, &LN));
    CHEQI(got[0], 5);
    CHEQI(cell[0], 99);

    cell[0] = 7;
    GO(lt_xrun(&X, &LN));
    CHEQI(got[0], 7);
    CHEQI(cell[0], 7);
    PASS();
}
TH_REG("x86", 21, "compare and swap only swaps when it matches", x8621)

static void x8622(void)
{
    static const float in[4] = { 2.75f, -2.75f, 3.0f, -0.5f };
    static float out[4];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_F32, pa, off);
    int32_t a = un(&B, LT_IR_FFLOOR, LT_IT_F32, v, 0);
    int32_t c = un(&B, LT_IR_FCEIL, LT_IT_F32, v, 0);
    int32_t z = bin(&B, LT_IR_FADD, LT_IT_F32, a, c);

    st[0] = po; st[1] = off; st[2] = z;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_F32, st, 3u, 0, 0u), LT_OK);
    if (go(in, out, 4u) == LT_EISA) SKIP("no SSE4.1 on this host");
    CHECK(near(out[0], 2.0f + 3.0f));
    CHECK(near(out[1], -3.0f + -2.0f));
    CHECK(near(out[2], 6.0f));
    CHECK(near(out[3], -1.0f + 0.0f));
    PASS();
}
TH_REG("x86", 22, "floor and ceiling round the right way", x8622)

static void x8623(void)
{
    static int32_t cell[1];
    static int32_t log[8];
    int32_t st[3], at[4];

    lt_bini(&B);
    int32_t pc = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t pl = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t z  = kon(&B, 0, LT_IT_U64);
    int32_t f4 = kon(&B, 4, LT_IT_U64);

    at[0] = lt_bval(&B); at[1] = pc; at[2] = z; at[3] = kon(&B, 1, LT_IT_I32);
    CHEQI(lt_bemit(&B, LT_IR_ATOMADD, LT_IT_I32, at, 4u, 0, 0u), LT_OK);
    int32_t o1 = bin(&B, LT_IR_IMUL, LT_IT_U64, at[0], f4);
    st[0] = pl; st[1] = o1; st[2] = i;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);

    CHEQI(lt_bemit(&B, LT_IR_BAR, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);

    at[0] = lt_bval(&B); at[1] = pc; at[2] = z; at[3] = kon(&B, 1, LT_IT_I32);
    CHEQI(lt_bemit(&B, LT_IR_ATOMADD, LT_IT_I32, at, 4u, 0, 0u), LT_OK);
    int32_t o2 = bin(&B, LT_IR_IMUL, LT_IT_U64, at[0], f4);
    st[0] = pl; st[1] = o2; st[2] = i;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);

    cell[0] = 0;
    for (int k = 0; k < 8; k++) log[k] = -9;
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)cell;
    LN.arg[1] = (uint64_t)(uintptr_t)log;
    LN.lsz[0] = 4u;
    LN.gsz[0] = 1u;

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);
    GO(lt_xrun(&X, &LN));

    CHEQI(cell[0], 8);
    for (int k = 0; k < 4; k++) CHEQI(log[k], k);
    for (int k = 0; k < 4; k++) CHEQI(log[4 + k], k);
    PASS();
}
TH_REG("x86", 23, "a barrier splits the lanes into two ordered rounds", x8623)

static void x8624(void)
{
    static const int32_t in[4] = { 10, 20, 30, 40 };
    static int32_t out[4];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t z = kon(&B, 0, LT_IT_U64);

    st[0] = z; st[1] = off; st[2] = v;
    CHEQI(lt_bemit(&B, LT_IR_SSTORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_BAR, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);

    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t j  = bin(&B, LT_IR_IADD, LT_IT_U64, i, kon(&B, 1, LT_IT_U64));
    int32_t m  = bin(&B, LT_IR_BAND, LT_IT_U64, j, kon(&B, 3, LT_IT_U64));
    int32_t o2 = bin(&B, LT_IR_IMUL, LT_IT_U64, m, kon(&B, 4, LT_IT_U64));
    int32_t w  = bin(&B, LT_IR_SLOAD, LT_IT_I32, z, o2);

    st[0] = po; st[1] = off; st[2] = w;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);

    B.smem = 16u;

    GO(goi(in, out, 4u));
    CHEQI(out[0], 20);
    CHEQI(out[1], 30);
    CHEQI(out[2], 40);
    CHEQI(out[3], 10);
    PASS();
}
TH_REG("x86", 24, "a lane reads what a later lane wrote to shared", x8624)

static void x8625(void)
{
    static const int32_t in[3] = { -1, 5, -1 };
    static int32_t out[3];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_U32, pa, off);
    int32_t c = bin(&B, LT_IR_CMP, LT_IT_U32, v, kon(&B, -1, LT_IT_U32));
    B.ins[B.nins - 1u].imm = (int64_t)LT_CM_EQ;

    st[0] = po; st[1] = off; st[2] = c;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    GO(goi(in, out, 3u));
    CHEQI(out[0], 1);
    CHEQI(out[1], 0);
    CHEQI(out[2], 1);
    PASS();
}
TH_REG("x86", 25, "a u32 constant of minus one equals a u32 minus one", x8625)

/* ---- What one lane can see of the others ---- */

static int32_t pred(lt_blk_t *b, int32_t i, int64_t k, uint32_t mode)
{
    int32_t a[3];

    a[0] = lt_bval(b);
    a[1] = i;
    a[2] = kon(b, k, LT_IT_U64);
    if (lt_bemit(b, LT_IR_CMP, LT_IT_U64, a, 3u, (int64_t)mode, 0u) != LT_OK)
        return LT_V_NONE;
    return a[0];
}

static int wave(lt_blk_t *b, int32_t v, uint32_t *out)
{
    int32_t i  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t st[3];

    b->wave = 8u;

    st[0] = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    st[1] = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));
    st[2] = v;
    if (lt_bemit(b, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u) != LT_OK) return 1;

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)out;
    LN.lsz[0] = 8u;
    LN.gsz[0] = 1u;
    lt_xini(&X);
    return lt_xemit(&X, b) != LT_OK;
}

static void x8626(void)
{
    static uint32_t vo[8];
    int32_t i, c, v;

    lt_bini(&B);
    i = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    c = pred(&B, i, 4, LT_CM_LT);
    v = un(&B, LT_IR_BALLOT, LT_IT_U32, c, 0);
    CHEQI(wave(&B, v, vo), 0);
    GO(lt_xrun(&X, &LN));

    for (int k = 0; k < 8; k++) CHEQX(vo[k], 0x0Fu);
    PASS();
}
TH_REG("x86", 26, "ballot answers for the whole wave, not for one lane", x8626)

static void x8627(void)
{
    static uint32_t vo[8];
    int32_t i, s, d, v;

    lt_bini(&B);
    i = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    d = bin(&B, LT_IR_IMUL, LT_IT_U32, i, kon(&B, 100, LT_IT_U32));
    s = bin(&B, LT_IR_ISUB, LT_IT_U32, kon(&B, 7, LT_IT_U32), i);
    v = bin(&B, LT_IR_SHUFFLE, LT_IT_U32, d, s);
    CHEQI(wave(&B, v, vo), 0);
    GO(lt_xrun(&X, &LN));

    for (int k = 0; k < 8; k++) CHEQX(vo[k], (uint32_t)((7 - k) * 100));
    PASS();
}
TH_REG("x86", 27, "shuffle reads the lane it was asked for", x8627)

static void x8628(void)
{
    static uint32_t vo[8];
    int32_t i, c, v;

    lt_bini(&B);
    i = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    c = pred(&B, i, 4, LT_CM_LT);
    v = un(&B, LT_IR_VANY, LT_IT_U32, c, 0);
    CHEQI(wave(&B, v, vo), 0);
    GO(lt_xrun(&X, &LN));

    for (int k = 0; k < 8; k++) CHEQX(vo[k], 1u);
    PASS();
}
TH_REG("x86", 28, "any is true in a lane where the condition is not", x8628)

static void x8629(void)
{
    static uint32_t vo[8];
    int32_t i, c, v;

    lt_bini(&B);
    i = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    c = pred(&B, i, 4, LT_CM_LT);
    v = un(&B, LT_IR_VALL, LT_IT_U32, c, 0);
    CHEQI(wave(&B, v, vo), 0);
    GO(lt_xrun(&X, &LN));

    for (int k = 0; k < 8; k++) CHEQX(vo[k], 0u);
    PASS();
}
TH_REG("x86", 29, "all is false in a lane where the condition is true", x8629)

static void x8630(void)
{
    int32_t po, i, off, st[3];

    lt_bini(&B);
    po  = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    i   = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    st[0] = po; st[1] = off; st[2] = kon(&B, 1, LT_IT_I32);
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = LT_MAX_XSLAB;
    LN.gsz[0] = 1u;

    lt_wclr();
    {
        lt_res_t r = lt_xrun(&X, &LN);

#if !defined(__x86_64__) && !defined(_M_X64)
        if (r == LT_EISA) SKIP("not an x86-64 host");
#endif
        CHEQI(r, LT_EFULL);
    }
    CHNE(lt_wn(), 0u);
    CHNE(lt_wat(0), NULL);
    CHEQI(lt_wat(0)->code, LT_W_TOOLANE);
    PASS();
}
TH_REG("x86", 30, "a launch whose lanes will not fit the slab is refused", x8630)

static void x8631(void)
{
    static int32_t va[6], vo[6];
    int32_t st[3];

    lt_bini(&B);
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t x  = bin(&B, LT_IR_LOAD, LT_IT_B32, pa, off);
    int32_t c  = bin(&B, LT_IR_CMP, LT_IT_I32, x, kon(&B, 0, LT_IT_I32));
    int32_t z;

    B.ins[B.nins - 1u].imm = (int64_t)LT_CM_LT;
    z = un(&B, LT_IR_CVT, LT_IT_I32, c, LT_CPACK(LT_RM_RNE, LT_IT_PRED));

    st[0] = po; st[1] = off; st[2] = z;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);

    va[0] = -8; va[1] = 4; va[2] = -1; va[3] = 0; va[4] = 2147483647;
    va[5] = -2147483647 - 1;
    for (int k = 0; k < 6; k++) vo[k] = -1;

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)va;
    LN.arg[1] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 6u;
    LN.gsz[0] = 1u;

    GO(lt_xrun(&X, &LN));
    for (int k = 0; k < 6; k++) CHEQI(vo[k], va[k] < 0 ? 1 : 0);
    PASS();
}
TH_REG("x86", 31, "a negative loaded from memory compares as negative", x8631)

static void x8632(void)
{
    static int32_t va[4], vo[4];
    int32_t st[3];

    lt_bini(&B);
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t x  = bin(&B, LT_IR_LOAD, LT_IT_B32, pa, off);
    int32_t z  = bin(&B, LT_IR_IMIN, LT_IT_I32, x, kon(&B, 0, LT_IT_I32));

    st[0] = po; st[1] = off; st[2] = z;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);

    va[0] = -8; va[1] = 4; va[2] = -2147483647 - 1; va[3] = 7;
    for (int k = 0; k < 4; k++) vo[k] = 99;

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)va;
    LN.arg[1] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 4u;
    LN.gsz[0] = 1u;

    GO(lt_xrun(&X, &LN));
    for (int k = 0; k < 4; k++) CHEQI(vo[k], va[k] < 0 ? va[k] : 0);
    PASS();
}
TH_REG("x86", 32, "imin on a loaded negative picks the negative", x8632)

static int32_t binr(lt_blk_t *b, uint32_t op, lt_itype_t t, int32_t p,
                    int32_t q, int64_t rm)
{
    int32_t a[3];

    a[0] = lt_bval(b);
    a[1] = p;
    a[2] = q;
    if (lt_bemit(b, op, t, a, 3u, rm, 0u) != LT_OK) return LT_V_NONE;
    return a[0];
}

static void put32(lt_blk_t *b, int32_t po, int64_t off, int32_t v,
                  lt_itype_t t)
{
    int32_t st[3];

    st[0] = po;
    st[1] = kon(b, off, LT_IT_U64);
    st[2] = v;
    (void)lt_bemit(b, LT_IR_STORE, t, st, 3u, 0, 0u);
}

static void x8633(void)
{
    static const uint32_t W32[LT_RM_COUNT][3] = {
        { 0x3EAAAAABu, 0xBEAAAAABu, 0x3FB504F3u },
        { 0x3EAAAAAAu, 0xBEAAAAABu, 0x3FB504F3u },
        { 0x3EAAAAABu, 0xBEAAAAAAu, 0x3FB504F4u },
        { 0x3EAAAAAAu, 0xBEAAAAAAu, 0x3FB504F3u }
    };
    static const uint64_t W64[LT_RM_COUNT] = {
        0x3FD5555555555555ull, 0x3FD5555555555555ull,
        0x3FD5555555555556ull, 0x3FD5555555555555ull
    };
    static uint64_t vo[4];

    for (uint32_t m = 0; m < (uint32_t)LT_RM_COUNT; m++) {
        int32_t po, one, three, mone, two, dl, dh;

        lt_bini(&B);
        po    = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
        one   = kon(&B, 0x3F800000, LT_IT_F32);
        three = kon(&B, 0x40400000, LT_IT_F32);
        mone  = kon(&B, 0xBF800000, LT_IT_F32);
        two   = kon(&B, 0x40000000, LT_IT_F32);
        dl    = kon(&B, 0x3FF0000000000000ll, LT_IT_F64);
        dh    = kon(&B, 0x4008000000000000ll, LT_IT_F64);

        put32(&B, po, 0, binr(&B, LT_IR_FDIV, LT_IT_F32, one, three, m),
              LT_IT_B32);
        put32(&B, po, 4, binr(&B, LT_IR_FDIV, LT_IT_F32, mone, three, m),
              LT_IT_B32);
        put32(&B, po, 8, un(&B, LT_IR_FSQRT, LT_IT_F32, two, (int64_t)m),
              LT_IT_B32);
        put32(&B, po, 16, binr(&B, LT_IR_FDIV, LT_IT_F64, dl, dh, m),
              LT_IT_B64);

        memset(vo, 0, sizeof vo);
        lt_xini(&X);
        CHEQI(lt_xemit(&X, &B), LT_OK);

        memset(&LN, 0, sizeof LN);
        LN.arg[0] = (uint64_t)(uintptr_t)vo;
        LN.lsz[0] = 1u;
        LN.gsz[0] = 1u;
        GO(lt_xrun(&X, &LN));

        CHEQX((uint32_t)vo[0], W32[m][0]);
        CHEQX((uint32_t)(vo[0] >> 32), W32[m][1]);
        CHEQX((uint32_t)vo[1], W32[m][2]);
        CHEQX(vo[2], W64[m]);
    }
    PASS();
}
TH_REG("x86", 33, "MXCSR carries all four rounding modes at f32 and f64", x8633)

static void x8634(void)
{
    static const uint32_t W[LT_RM_COUNT][2] = {
        { 0x3C01u, 0xBC01u }, { 0x3C00u, 0xBC01u },
        { 0x3C01u, 0xBC00u }, { 0x3C00u, 0xBC00u }
    };
    static uint32_t vo[2];

    for (uint32_t m = 0; m < (uint32_t)LT_RM_COUNT; m++) {
        int32_t po;

        lt_bini(&B);
        po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
        put32(&B, po, 0,
              binr(&B, LT_IR_FADD, LT_IT_F16, kon(&B, 0x3C00, LT_IT_F16),
                   kon(&B, 0x1200, LT_IT_F16), m), LT_IT_B16);
        put32(&B, po, 4,
              binr(&B, LT_IR_FADD, LT_IT_F16, kon(&B, 0xBC00, LT_IT_F16),
                   kon(&B, 0x9200, LT_IT_F16), m), LT_IT_B16);

        memset(vo, 0, sizeof vo);
        lt_xini(&X);
        CHEQI(lt_xemit(&X, &B), LT_OK);

        memset(&LN, 0, sizeof LN);
        LN.arg[0] = (uint64_t)(uintptr_t)vo;
        LN.lsz[0] = 1u;
        LN.gsz[0] = 1u;
        GO(lt_xrun(&X, &LN));

        CHEQX(vo[0] & 0xFFFFu, W[m][0]);
        CHEQX(vo[1] & 0xFFFFu, W[m][1]);
    }
    PASS();
}
TH_REG("x86", 34, "half precision narrows through MXCSR, so it rounds too", x8634)

static void x8635(void)
{
    int32_t one, q;

    lt_bini(&B);
    one = kon(&B, 0x3F80, LT_IT_BF16);
    q   = kon(&B, 0x3B00, LT_IT_BF16);
    (void)binr(&B, LT_IR_FADD, LT_IT_BF16, one, q, LT_RM_RTP);

    lt_wclr();
    lt_xini(&X);
    CHNE(lt_xemit(&X, &B), LT_OK);
    CHNE(lt_wn(), 0u);
    CHNE(lt_wat(0), NULL);
    CHEQI(lt_wat(0)->code, LT_W_NORND);
    PASS();
}
TH_REG("x86", 35, "bf16 narrows by hand at nearest-even, so it refuses", x8635)

static void x8636(void)
{
    static uint32_t vo[8];
    int32_t i, v;

    lt_bini(&B);
    i = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    v = un(&B, LT_IR_REDADD, LT_IT_U32, i, 0);
    CHEQI(wave(&B, v, vo), 0);
    GO(lt_xrun(&X, &LN));

    for (int k = 0; k < 8; k++) CHEQX(vo[k], 28u);
    PASS();
}
TH_REG("x86", 36, "redadd sums the whole wave and hands every lane the sum", x8636)

static void x8637(void)
{
    static uint32_t vo[8];
    int32_t i, v;

    lt_bini(&B);
    i = un(&B, LT_IR_SREG, LT_IT_I32, LT_V_NONE, LT_SR_LID_X);
    i = bin(&B, LT_IR_ISUB, LT_IT_I32, kon(&B, 3, LT_IT_I32), i);
    v = un(&B, LT_IR_REDMIN, LT_IT_I32, i, 0);
    CHEQI(wave(&B, v, vo), 0);
    GO(lt_xrun(&X, &LN));

    for (int k = 0; k < 8; k++) CHEQX(vo[k], 0xFFFFFFFCu);
    PASS();
}
TH_REG("x86", 37, "redmin at i32 minds the sign, and unsigned would not", x8637)

static void x8638(void)
{
    static uint32_t vo[8];
    int32_t i, c, v, a[1];

    lt_bini(&B);
    i = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    c = pred(&B, un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X),
             4, LT_CM_LT);
    a[0] = LT_V_NONE;
    CHEQI(lt_bemit(&B, LT_IR_PUSHEXEC, LT_IT_NONE, a, 0u, 0, 0u), LT_OK);
    a[0] = c;
    CHEQI(lt_bemit(&B, LT_IR_ANDEXEC, LT_IT_PRED, a, 1u, 0, 0u), LT_OK);
    v = un(&B, LT_IR_REDADD, LT_IT_U32, i, 0);
    a[0] = LT_V_NONE;
    CHEQI(lt_bemit(&B, LT_IR_POPEXEC, LT_IT_NONE, a, 0u, 0, 0u), LT_OK);

    for (int k = 0; k < 8; k++) vo[k] = 0xDEADu;
    CHEQI(wave(&B, v, vo), 0);
    GO(lt_xrun(&X, &LN));

    for (int k = 0; k < 4; k++) CHEQX(vo[k], 6u);
    for (int k = 4; k < 8; k++) CHEQX(vo[k], 0u);
    PASS();
}
TH_REG("x86", 38, "a lane whose bit is clear puts the identity in, not its value", x8638)

static void x8639(void)
{
    static uint32_t vo[4];
    int32_t po;

    lt_bini(&B);
    po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    put32(&B, po, 0,
          bin(&B, LT_IR_FLDEXP, LT_IT_F32, kon(&B, 0x0D800000, LT_IT_F32),
              kon(&B, 140, LT_IT_I32)), LT_IT_B32);
    put32(&B, po, 4,
          bin(&B, LT_IR_FLDEXP, LT_IT_F32, kon(&B, 0x3F800000, LT_IT_F32),
              kon(&B, -140, LT_IT_I32)), LT_IT_B32);
    put32(&B, po, 8,
          bin(&B, LT_IR_FLDEXP, LT_IT_F32, kon(&B, 0x3F800000, LT_IT_F32),
              kon(&B, 200, LT_IT_I32)), LT_IT_B32);
    put32(&B, po, 12,
          bin(&B, LT_IR_FLDEXP, LT_IT_F32, kon(&B, 0xBF800000, LT_IT_F32),
              kon(&B, -200, LT_IT_I32)), LT_IT_B32);

    memset(vo, 0, sizeof vo);
    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 1u;
    LN.gsz[0] = 1u;
    GO(lt_xrun(&X, &LN));

    CHEQX(vo[0], 0x53800000u);
    CHEQX(vo[1], 0x00000200u);
    CHEQX(vo[2], 0x7F800000u);
    CHEQX(vo[3], 0x80000000u);
    PASS();
}
TH_REG("x86", 39, "fldexp reaches a finite answer where a scaled multiply gives infinity", x8639)

static void x8640(void)
{
    static uint32_t vo[6];
    int32_t po;

    lt_bini(&B);
    po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    put32(&B, po, 0,
          un(&B, LT_IR_FFREXPM, LT_IT_F32, kon(&B, 1, LT_IT_F32), 0),
          LT_IT_B32);
    put32(&B, po, 4,
          un(&B, LT_IR_FFREXPE, LT_IT_F32, kon(&B, 1, LT_IT_F32), 0),
          LT_IT_I32);
    put32(&B, po, 8,
          un(&B, LT_IR_FFREXPM, LT_IT_F32, kon(&B, 0x80000000, LT_IT_F32), 0),
          LT_IT_B32);
    put32(&B, po, 12,
          un(&B, LT_IR_FFREXPE, LT_IT_F32, kon(&B, 0x80000000, LT_IT_F32), 0),
          LT_IT_I32);
    put32(&B, po, 16,
          un(&B, LT_IR_FFREXPM, LT_IT_F32, kon(&B, 0x7F800000, LT_IT_F32), 0),
          LT_IT_B32);
    put32(&B, po, 20,
          un(&B, LT_IR_FFREXPE, LT_IT_F32, kon(&B, 0x7FC00001, LT_IT_F32), 0),
          LT_IT_I32);

    memset(vo, 0, sizeof vo);
    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 1u;
    LN.gsz[0] = 1u;
    GO(lt_xrun(&X, &LN));

    CHEQX(vo[0], 0x3F000000u);
    CHEQX(vo[1], (uint32_t)(-148));
    CHEQX(vo[2], 0x80000000u);
    CHEQX(vo[3], 0u);
    CHEQX(vo[4], 0x7F800000u);
    CHEQX(vo[5], 0u);
    PASS();
}
TH_REG("x86", 40, "frexp normalises a subnormal, keeps a zero's sign and an infinity", x8640)

static void x8641(void)
{
    static uint32_t vo[3];
    int32_t po, a[4];
    int32_t lo, hi;

    lt_bini(&B);
    po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    lo = kon(&B, 0x03020100, LT_IT_B32);
    hi = kon(&B, 0x07060504, LT_IT_B32);

    a[1] = lo; a[2] = hi; a[3] = kon(&B, 0x0C0D0704, LT_IT_B32);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_BPERM, LT_IT_B32, a, 4u, 0, 0u), LT_OK);
    put32(&B, po, 0, a[0], LT_IT_B32);

    a[1] = kon(&B, 0x00008000, LT_IT_B32); a[2] = hi;
    a[3] = kon(&B, 0x08080808, LT_IT_B32);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_BPERM, LT_IT_B32, a, 4u, 0, 0u), LT_OK);
    put32(&B, po, 4, a[0], LT_IT_B32);

    a[1] = kon(&B, 0x00000000, LT_IT_B32); a[2] = hi;
    a[3] = kon(&B, 0x08080808, LT_IT_B32);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_BPERM, LT_IT_B32, a, 4u, 0, 0u), LT_OK);
    put32(&B, po, 8, a[0], LT_IT_B32);

    memset(vo, 0, sizeof vo);
    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 1u;
    LN.gsz[0] = 1u;
    GO(lt_xrun(&X, &LN));

    CHEQX(vo[0], 0x00FF0704u);
    CHEQX(vo[1], 0xFFFFFFFFu);
    CHEQX(vo[2], 0x00000000u);
    PASS();
}
TH_REG("x86", 41, "bperm names bytes low end first, and 8 through 13 are not bytes", x8641)

static void x8642(void)
{
    static const uint32_t IN[6] = {
        0xBF800000u, 0x3F000000u, 0x40000000u, 0x7FC00000u,
        0x80000000u, 0x7F800000u
    };
    static const uint32_t W[6] = {
        0u, 0x3F000000u, 0x3F800000u, 0u, 0u, 0x3F800000u
    };
    static uint32_t vo[6];
    int32_t po;

    lt_bini(&B);
    po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    for (uint32_t j = 0; j < 6u; j++)
        put32(&B, po, (int64_t)j * 4,
              un(&B, LT_IR_FSAT, LT_IT_F32,
                 kon(&B, (int64_t)IN[j], LT_IT_F32), 0), LT_IT_B32);

    memset(vo, 0, sizeof vo);
    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 1u;
    LN.gsz[0] = 1u;
    GO(lt_xrun(&X, &LN));

    for (uint32_t j = 0; j < 6u; j++) CHEQX(vo[j], W[j]);
    PASS();
}
TH_REG("x86", 42, "fsat clamps to nought and one, and a NaN and a minus nought come out plus nought", x8642)

static void x8643(void)
{
    static uint32_t vo[8];
    int32_t i, v;

    lt_bini(&B);
    i = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    v = un(&B, LT_IR_REDADD, LT_IT_U32, i, 0);
    CHEQI(wave(&B, v, vo), 0);
    B.wave = 4u;
    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);
    GO(lt_xrun(&X, &LN));

    for (int k = 0; k < 4; k++) CHEQX(vo[k], 6u);
    for (int k = 4; k < 8; k++) CHEQX(vo[k], 22u);
    PASS();
}
TH_REG("x86", 43, "a block of eight holds two waves of four, and each sums its own", x8643)

static void x8644(void)
{
    static uint32_t vo[8];
    int32_t v;

    lt_bini(&B);
    v = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LANE);
    CHEQI(wave(&B, v, vo), 0);
    B.wave = 2u;
    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);
    GO(lt_xrun(&X, &LN));

    for (int k = 0; k < 8; k++) CHEQX(vo[k], (uint32_t)k % 2u);
    PASS();
}
TH_REG("x86", 44, "sreg lane counts within the wave, not within the block", x8644)

static void x8645(void)
{
    static const uint16_t W[2] = { LT_W_NOWIDTH, LT_W_BADWIDTH };
    static uint32_t vo[8];
    int32_t i, v;

    for (uint32_t k = 0; k < 2u; k++) {
        lt_bini(&B);
        i = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
        v = un(&B, LT_IR_REDADD, LT_IT_U32, i, 0);
        CHEQI(wave(&B, v, vo), 0);
        B.wave = (k == 0u) ? 0u : 6u;

        lt_wclr();
        lt_xini(&X);
        CHNE(lt_xemit(&X, &B), LT_OK);
        CHNE(lt_wn(), 0u);
        CHNE(lt_wat(0), NULL);
        CHEQI(lt_wat(0)->code, W[k]);
    }
    PASS();
}
TH_REG("x86", 45, "a block that never said and one that said six both refuse", x8645)

static const char LPICK[] =
    ".version 8.0\n"
    ".target sm_89\n"
    ".entry lpick (\n"
    "\t.param .u64 po\n"
    ")\n"
    "{\n"
    "\t.reg .u32 %r<6>;\n"
    "\t.reg .u64 %rd<6>;\n"
    "\t.local .align 4 .b8 pad[8];\n"
    "\t.local .align 4 .b8 buf[16];\n"
    "\tld.param.u64 %rd1, [po];\n"
    "\tmov.u32 %r1, %tid.x;\n"
    "\tmov.u64 %rd2, buf;\n"
    "\tmul.lo.u32 %r2, %r1, 10;\n"
    "\tst.local.u32 [%rd2+4], %r2;\n"
    "\tld.local.u32 %r3, [buf+4];\n"
    "\tcvt.u64.u32 %rd4, %r1;\n"
    "\tmad.lo.u64 %rd3, %rd4, 4, %rd1;\n"
    "\tst.global.u32 [%rd3], %r3;\n"
    "\texit;\n"
    "}\n";

static uint64_t lslab[4096];

static lt_res_t lfill(uint32_t *vo, uint8_t fill)
{
    memset(lslab, fill, sizeof lslab);
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)vo;
    LN.slab   = (uint64_t)(uintptr_t)lslab;
    LN.lsz[0] = 8u;
    LN.gsz[0] = 1u;
    return lt_xrun(&X, &LN);
}

static void x8646(void)
{
    static lt_vmap_t vm;
    static uint32_t  z[8], f[8];

    CHEQI(lt_pmod(&XPM, LPICK, (uint32_t)(sizeof LPICK - 1u)), LT_OK);
    CHEQI(lt_pkern(&B, &vm, &XPM, 0u), LT_OK);
    CHEQ(B.lmem, 24u);

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    GO(lfill(z, 0x00u));
    GO(lfill(f, 0xA5u));

    for (int k = 0; k < 8; k++) CHEQX(z[k], (uint32_t)k * 10u);
    for (int k = 0; k < 8; k++) CHEQX(f[k], z[k]);
    PASS();
}
TH_REG("x86", 46, "a local array addresses its own frame whatever the slab was left holding", x8646)

static void x8647(void)
{
    static const uint32_t IN[16] = {
        0x7FC00000u, 0x40400000u,  0x40400000u, 0x7FC00000u,
        0x7FC00000u, 0x7FC00000u,  0x7F800001u, 0x40400000u,
        0x40400000u, 0x7F800001u,  0x80000000u, 0x00000000u,
        0x00000000u, 0x80000000u,  0xBF800000u, 0x40000000u
    };
    static const uint32_t W[16] = {
        0x40400000u, 0x40400000u,  0x40400000u, 0x40400000u,
        0x7FC00000u, 0x7FC00000u,  0x7FC00000u, 0x7FC00000u,
        0x7FC00000u, 0x7FC00000u,  0x80000000u, 0x00000000u,
        0x80000000u, 0x00000000u,  0xBF800000u, 0x40000000u
    };
    static uint32_t vo[16];
    int32_t po;

    lt_bini(&B);
    po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    for (uint32_t j = 0; j < 8u; j++) {
        int32_t p = kon(&B, (int64_t)IN[j * 2u], LT_IT_F32);
        int32_t q = kon(&B, (int64_t)IN[j * 2u + 1u], LT_IT_F32);

        put32(&B, po, (int64_t)j * 8,
              bin(&B, LT_IR_FMINNUM, LT_IT_F32, p, q), LT_IT_B32);
        put32(&B, po, (int64_t)j * 8 + 4,
              bin(&B, LT_IR_FMAXNUM, LT_IT_F32, p, q), LT_IT_B32);
    }

    memset(vo, 0, sizeof vo);
    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 1u;
    LN.gsz[0] = 1u;
    GO(lt_xrun(&X, &LN));

    for (uint32_t j = 0; j < 16u; j++) CHEQX(vo[j], W[j]);
    PASS();
}
TH_REG("x86", 47, "a number beats a NaN, a signalling one beats nothing, and minus nought is below plus", x8647)

/* ---- Lanes that meet at a fold ---- */

static void xopt(const char *v)
{
    static char e[48];

    (void)snprintf(e, sizeof e, "LT_OPT=%s", v);
    (void)putenv(e);
    (void)lt_cfini();
}

static int skfold(void)
{
    int32_t i, c, g, v, po, off, sk, en, st[3], br[2];

    lt_bini(&B);
    B.wave = 8u;
    po  = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    i   = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    sk  = lt_bget(&B, "$sk", 3u);
    en  = lt_bget(&B, "$en", 3u);
    c   = pred(&B, i, 4, LT_CM_LT);
    br[0] = c; br[1] = sk;
    if (lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u) != LT_OK) return 1;
    g = pred(&B, i, 4, LT_CM_GE);
    v = un(&B, LT_IR_VALL, LT_IT_U32, g, 0);
    st[0] = po; st[1] = off; st[2] = v;
    if (lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u) != LT_OK) return 1;
    if (lt_bemit(&B, LT_IR_BR, LT_IT_NONE, &en, 1u, 0, 0u) != LT_OK) return 1;
    if (lt_bmark(&B, "$sk", 3u) != LT_OK) return 1;
    st[2] = kon(&B, 9, LT_IT_U32);
    if (lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u) != LT_OK) return 1;
    return lt_bmark(&B, "$en", 3u) != LT_OK;
}

static int uloop(void)
{
    int32_t i, n, one, q, t, p, po, off, top, a[3], br[2];

    lt_bini(&B);
    B.wave = 8u;
    po  = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    i   = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    n   = kon(&B, 0, LT_IT_U32);
    one = kon(&B, 1, LT_IT_U32);
    top = lt_bget(&B, "$tp", 3u);
    if (lt_bmark(&B, "$tp", 3u) != LT_OK) return 1;
    a[0] = n; a[1] = n; a[2] = one;
    if (lt_bemit(&B, LT_IR_IADD, LT_IT_U32, a, 3u, 0, 0u) != LT_OK) return 1;
    q = pred(&B, n, 3, LT_CM_LT);
    t = un(&B, LT_IR_VANY, LT_IT_U32, q, 0);
    p = pred(&B, i, 2, LT_CM_LT);
    if (lt_bemit(&B, LT_IR_ANDEXEC, LT_IT_PRED, &p, 1u, 0, 0u) != LT_OK) return 1;
    br[0] = t; br[1] = top;
    if (lt_bemit(&B, LT_IR_BRCU, LT_IT_PRED, br, 2u, 0, 0u) != LT_OK) return 1;
    if (lt_bemit(&B, LT_IR_ALLEXEC, LT_IT_NONE, NULL, 0u, 0, 0u) != LT_OK) return 1;
    a[0] = po; a[1] = off; a[2] = n;
    return lt_bemit(&B, LT_IR_STORE, LT_IT_U32, a, 3u, 0, 0u) != LT_OK;
}

static lt_res_t xgo(uint32_t *out)
{
    lt_res_t r;

    memset(out, 0xEE, 8u * sizeof *out);
    lt_xini(&X);
    r = lt_xemit(&X, &B);
    if (r != LT_OK) return r;
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)out;
    LN.lsz[0] = 8u;
    LN.gsz[0] = 1u;
    return lt_xrun(&X, &LN);
}

static int32_t u64cv(lt_blk_t *b, int32_t po, uint64_t v, lt_itype_t t,
                     int64_t at)
{
    int32_t st[3];

    st[0] = po;
    st[1] = kon(b, at, LT_IT_U64);
    st[2] = un(b, LT_IR_CVT, t, kon(b, (int64_t)v, LT_IT_U64),
               LT_CPACK(LT_RM_RNE, LT_IT_U64));
    return lt_bemit(b, LT_IR_STORE, t, st, 3u, 0, 0u) == LT_OK;
}

static void x8648(void)
{
    static uint32_t vo[8];

    CHEQI(skfold(), 0);
    GO(xgo(vo));
    for (int k = 0; k < 4; k++) CHEQX(vo[k], 9u);
    for (int k = 4; k < 8; k++) CHEQX(vo[k], 1u);
    PASS();
}
TH_REG("x86", 48, "a fold a branch can skip folds the lanes that reached it", x8648)

static void x8649(void)
{
    static uint32_t vo[8];

    CHEQI(uloop(), 0);
    GO(xgo(vo));
    CHEQX(vo[0], 3u);
    CHEQX(vo[1], 3u);
    for (int k = 2; k < 8; k++) CHEQX(vo[k], 1u);
    PASS();
}
TH_REG("x86", 49, "a lane that is off leaves a uniform loop with the lanes that are on", x8649)

static void x8650(void)
{
    static uint32_t vo[8];
    lt_res_t        r;

    xopt("+wide");
    r = (skfold() == 0) ? xgo(vo) : LT_EBAD;
    if (r == LT_OK) {
        for (int k = 0; k < 4; k++) if (vo[k] != 9u) r = LT_EBAD;
        for (int k = 4; k < 8; k++) if (vo[k] != 1u) r = LT_EBAD;
    }
    if (r == LT_OK) {
        r = (uloop() == 0) ? xgo(vo) : LT_EBAD;
        if (r == LT_OK && (vo[0] != 3u || vo[1] != 3u || vo[7] != 1u))
            r = LT_EBAD;
    }
    xopt("");
    GO(r);
    PASS();
}
TH_REG("x86", 50, "both rendezvous shapes give the same answers with wide switched on", x8650)

static void x8651(void)
{
    static const float in[1] = { 0.0f };
    static float out[8];
    double d[3];
    float  f;
    int32_t pa, po, off;

    setup(&B, &pa, &po, &off);
    CHECK(u64cv(&B, po, 12345u, LT_IT_F64, 0));
    CHECK(u64cv(&B, po, 0x8000000000000001ull, LT_IT_F64, 8));
    CHECK(u64cv(&B, po, 0xFFFFFFFFFFFFFFFFull, LT_IT_F64, 16));
    CHECK(u64cv(&B, po, 0xFFFFFFFFFFFFF800ull, LT_IT_F32, 24));

    memset(out, 0, sizeof out);
    GO(go(in, out, 1u));
    memcpy(d, out, sizeof d);
    memcpy(&f, (char *)out + 24, sizeof f);
    CHECK(d[0] == 12345.0);
    CHECK(d[1] == 9223372036854775808.0);
    CHECK(d[2] == 18446744073709551616.0);
    CHECK(f == 18446744073709551616.0f);
    PASS();
}
TH_REG("x86", 51, "an unsigned 64-bit integer converts to float above two to the sixty-three", x8651)

static void x8652(void)
{
    static int32_t cell[1];
    static int32_t log[4u * 201u];
    int32_t st[3], at[4];

    lt_bini(&B);
    int32_t pc = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t pl = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t z  = kon(&B, 0, LT_IT_U64);
    int32_t f4 = kon(&B, 4, LT_IT_U64);

    for (uint32_t r = 0; r <= 200u; r++) {
        at[0] = lt_bval(&B); at[1] = pc; at[2] = z; at[3] = kon(&B, 1, LT_IT_I32);
        CHEQI(lt_bemit(&B, LT_IR_ATOMADD, LT_IT_I32, at, 4u, 0, 0u), LT_OK);
        st[0] = pl; st[1] = bin(&B, LT_IR_IMUL, LT_IT_U64, at[0], f4); st[2] = i;
        CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
        if (r < 200u)
            CHEQI(lt_bemit(&B, LT_IR_BAR, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);
    }
    CHEQI(lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);

    cell[0] = 0;
    for (uint32_t k = 0; k < 4u * 201u; k++) log[k] = -9;
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)cell;
    LN.arg[1] = (uint64_t)(uintptr_t)log;
    LN.lsz[0] = 4u;
    LN.gsz[0] = 1u;

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);
    CHEQ(X.nbar, 200u);
    GO(lt_xrun(&X, &LN));

    CHEQI(cell[0], 4 * 201);
    for (uint32_t k = 0; k < 4u * 201u; k++) CHEQI(log[k], (int32_t)(k % 4u));
    PASS();
}
TH_REG("x86", 52, "two hundred barriers resume through a table, each round in lane order", x8652)

static void x8653(void)
{
    static const int32_t in[8] = { -1, 0, -2147483647 - 1, 2147483647,
                                   -3, 1, -1000000, 7 };
    static float out[8];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_B32, pa, off);
    int32_t m = bin(&B, LT_IR_BAND, LT_IT_B32, v, kon(&B, -1, LT_IT_B32));
    int32_t f = un(&B, LT_IR_CVT, LT_IT_F32, m,
                   LT_CPACK(LT_RM_RNE, LT_IT_I32));

    st[0] = po; st[1] = off; st[2] = f;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_F32, st, 3u, 0, 0u), LT_OK);
    GO(go((const float *)(const void *)in, out, 8u));
    for (int k = 0; k < 8; k++) CHECK(out[k] == (float)in[k]);
    PASS();
}
TH_REG("x86", 53, "a negative s32 a bit operation defined comes back negative",
       x8653)

static void x8654(void)
{
    static uint32_t vo[24];
    int32_t pa, i, y, z, o, t, v, st[3];

    lt_bini(&B);
    pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    y  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_Y);
    z  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_Z);

    o = bin(&B, LT_IR_IMUL, LT_IT_U64, y, kon(&B, 4, LT_IT_U64));
    o = bin(&B, LT_IR_IADD, LT_IT_U64, o, i);
    t = bin(&B, LT_IR_IMUL, LT_IT_U64, z, kon(&B, 12, LT_IT_U64));
    o = bin(&B, LT_IR_IADD, LT_IT_U64, o, t);
    o = bin(&B, LT_IR_IMUL, LT_IT_U64, o, kon(&B, 4, LT_IT_U64));

    v = bin(&B, LT_IR_IMUL, LT_IT_U32, i, kon(&B, 100, LT_IT_U32));
    t = bin(&B, LT_IR_IMUL, LT_IT_U32, y, kon(&B, 10, LT_IT_U32));
    v = bin(&B, LT_IR_IADD, LT_IT_U32, v, t);
    v = bin(&B, LT_IR_IADD, LT_IT_U32, v, z);

    st[0] = pa; st[1] = o; st[2] = v;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u), LT_OK);

    for (uint32_t k = 0; k < 24u; k++) vo[k] = 0xFFFFFFFFu;
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 4u; LN.lsz[1] = 3u; LN.lsz[2] = 2u;
    LN.gsz[0] = 1u; LN.gsz[1] = 1u; LN.gsz[2] = 1u;

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);
    GO(lt_xrun(&X, &LN));

    for (uint32_t k = 0; k < 24u; k++)
        CHEQX(vo[k], (k % 4u) * 100u + ((k / 4u) % 3u) * 10u + k / 12u);
    PASS();
}
TH_REG("x86", 54, "a block of four by three by two numbers its lanes as CUDA does",
       x8654)

static void x8655(void)
{
    static uint32_t vo[16];
    int32_t pa, i, y, c, o, v, st[3];

    lt_bini(&B);
    B.wave = 8u;
    pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    y  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_Y);

    o = bin(&B, LT_IR_IMUL, LT_IT_U64, y, kon(&B, 8, LT_IT_U64));
    o = bin(&B, LT_IR_IADD, LT_IT_U64, o, i);
    o = bin(&B, LT_IR_IMUL, LT_IT_U64, o, kon(&B, 4, LT_IT_U64));

    c = pred(&B, y, 0, LT_CM_EQ);
    v = un(&B, LT_IR_BALLOT, LT_IT_U32, c, 0);

    st[0] = pa; st[1] = o; st[2] = v;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u), LT_OK);

    for (uint32_t k = 0; k < 16u; k++) vo[k] = 0xFFFFFFFFu;
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)vo;
    LN.lsz[0] = 8u; LN.lsz[1] = 2u; LN.lsz[2] = 1u;
    LN.gsz[0] = 1u; LN.gsz[1] = 1u; LN.gsz[2] = 1u;

    lt_xini(&X);
    CHEQI(lt_xemit(&X, &B), LT_OK);
    GO(lt_xrun(&X, &LN));

    for (uint32_t k = 0; k < 8u; k++)  CHEQX(vo[k], 0xFFu);
    for (uint32_t k = 8; k < 16u; k++) CHEQX(vo[k], 0u);
    PASS();
}
TH_REG("x86", 55, "a wave is a run of lanes in that numbering, not a row of the block",
       x8655)

static int grp16(lt_blk_t *b, int32_t o, int32_t v, int32_t w,
                 uint32_t *vo, uint32_t *wo)
{
    int32_t st[3];

    st[0] = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    st[1] = o; st[2] = v;
    if (lt_bemit(b, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u) != LT_OK) return 1;
    st[0] = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 1, LT_IT_U32), 0);
    st[1] = o; st[2] = w;
    if (lt_bemit(b, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u) != LT_OK) return 1;

    for (uint32_t k = 0; k < 16u; k++) vo[k] = wo[k] = 0xFFFFFFFFu;
    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)vo;
    LN.arg[1] = (uint64_t)(uintptr_t)wo;
    LN.lsz[0] = 8u; LN.lsz[1] = 2u; LN.lsz[2] = 1u;
    LN.gsz[0] = 1u; LN.gsz[1] = 1u; LN.gsz[2] = 1u;
    lt_xini(&X);
    return lt_xemit(&X, b) != LT_OK;
}

static int32_t off16(lt_blk_t *b, int32_t *y)
{
    int32_t i = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t o;

    *y = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_Y);
    o = bin(b, LT_IR_IMUL, LT_IT_U64, *y, kon(b, 8, LT_IT_U64));
    o = bin(b, LT_IR_IADD, LT_IT_U64, o, i);
    return bin(b, LT_IR_IMUL, LT_IT_U64, o, kon(b, 4, LT_IT_U64));
}

static void x8656(void)
{
    static uint32_t vo[16], wo[16];
    int32_t y, o, c;

    lt_bini(&B);
    B.wave = 8u;
    o = off16(&B, &y);
    c = pred(&B, y, 1, LT_CM_EQ);
    CHEQI(grp16(&B, o, un(&B, LT_IR_GANY, LT_IT_U32, c, 0),
                un(&B, LT_IR_VANY, LT_IT_U32, c, 0), vo, wo), 0);
    GO(lt_xrun(&X, &LN));

    for (uint32_t k = 0; k < 16u; k++) CHEQX(vo[k], 1u);
    for (uint32_t k = 0; k < 8u; k++)  CHEQX(wo[k], 0u);
    for (uint32_t k = 8; k < 16u; k++) CHEQX(wo[k], 1u);
    PASS();
}
TH_REG("x86", 56, "gany answers for the group where vany answers for a wave",
       x8656)

static void x8657(void)
{
    static uint32_t vo[16], wo[16];
    int32_t y, o, c;

    lt_bini(&B);
    B.wave = 8u;
    o = off16(&B, &y);
    c = pred(&B, y, 1, LT_CM_EQ);
    CHEQI(grp16(&B, o, un(&B, LT_IR_GPOPC, LT_IT_U32, c, 0),
                un(&B, LT_IR_GALL, LT_IT_U32, c, 0), vo, wo), 0);
    GO(lt_xrun(&X, &LN));

    for (uint32_t k = 0; k < 16u; k++) CHEQX(vo[k], 8u);
    for (uint32_t k = 0; k < 16u; k++) CHEQX(wo[k], 0u);
    PASS();
}
TH_REG("x86", 57, "gpopc counts the group and gall wants every lane of it",
       x8657)

static void x8658(void)
{
    static uint32_t vo[8];
    int32_t k, h, f, z, st[3], a[3];

    lt_bini(&B);
    B.lmem = 16u;
    z = kon(&B, 0, LT_IT_U64);
    st[0] = z; st[1] = kon(&B, 0, LT_IT_U64); st[2] = kon(&B, 0x12345A3Cll, LT_IT_B32);
    CHEQI(lt_bemit(&B, LT_IR_LSTORE, LT_IT_B32, st, 3u, 0, 0u), LT_OK);
    a[0] = lt_bval(&B); a[1] = z; a[2] = kon(&B, 0, LT_IT_U64);
    CHEQI(lt_bemit(&B, LT_IR_LLOAD, LT_IT_U16, a, 3u, 0, 0u), LT_OK);
    k = a[0];
    h = un(&B, LT_IR_MOV, LT_IT_F16, k, 0);
    f = un(&B, LT_IR_CVT, LT_IT_F32, h, LT_CPACK(LT_RM_RNE, LT_IT_F16));
    CHEQI(wave(&B, f, vo), 0);
    GO(lt_xrun(&X, &LN));

    for (int i = 0; i < 8; i++) CHEQX(vo[i], 0x43478000u);
    PASS();
}
TH_REG("x86", 58, "a half loaded as sixteen bits converts to the float it is",
       x8658)

static void x8659(void)
{
    static uint32_t vo[8];
    int32_t k, h, f;

    lt_bini(&B);
    k = kon(&B, 0xBF800000ll, LT_IT_F32);
    h = un(&B, LT_IR_CVT, LT_IT_F16, k, LT_CPACK(LT_RM_RNE, LT_IT_F32));
    f = un(&B, LT_IR_CVT, LT_IT_F32, h, LT_CPACK(LT_RM_RNE, LT_IT_F16));
    CHEQI(wave(&B, f, vo), 0);
    GO(lt_xrun(&X, &LN));

    for (int i = 0; i < 8; i++) CHEQX(vo[i], 0xBF800000u);
    PASS();
}
TH_REG("x86", 59, "minus one survives a trip through a half", x8659)

static void x8660(void)
{
    static const int32_t in[4] = { 10, 20, 30, 40 };
    static int32_t out[4];
    int32_t pa, po, off, st[3];

    setup(&B, &pa, &po, &off);
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t z = kon(&B, 0, LT_IT_U64);

    st[0] = z; st[1] = off; st[2] = v;
    CHEQI(lt_bemit(&B, LT_IR_SSTORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);

    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t j  = bin(&B, LT_IR_IADD, LT_IT_U64, i, kon(&B, 1, LT_IT_U64));
    int32_t m  = bin(&B, LT_IR_BAND, LT_IT_U64, j, kon(&B, 3, LT_IT_U64));
    int32_t o2 = bin(&B, LT_IR_IMUL, LT_IT_U64, m, kon(&B, 4, LT_IT_U64));
    int32_t w  = bin(&B, LT_IR_SLOAD, LT_IT_I32, z, o2);

    st[0] = po; st[1] = off; st[2] = w;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);

    B.smem = 16u;

    GO(goi(in, out, 4u));
    CHEQI(out[0], 20);
    CHEQI(out[1], 30);
    CHEQI(out[2], 40);
    CHEQI(out[3], 10);
    PASS();
}
TH_REG("x86", 60, "a shared store is seen by every lane before the next instruction, barrier or not", x8660)

static void x8661(void)
{
    static uint32_t vo[8];
    int32_t i, k, v, br[2];

    lt_bini(&B);
    i = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    k = lt_bget(&B, "$on", 3u);
    br[0] = pred(&B, i, 3, LT_CM_LT); br[1] = k;
    CHEQI(lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);
    CHEQI(lt_bmark(&B, "$on", 3u), LT_OK);
    v = un(&B, LT_IR_REDADD, LT_IT_U32, kon(&B, 1, LT_IT_U32), 0);
    for (int j = 0; j < 8; j++) vo[j] = 99u;
    CHEQI(wave(&B, v, vo), 0);
    GO(lt_xrun(&X, &LN));

    for (int j = 0; j < 8; j++) CHEQI(vo[j], (j < 3) ? 3u : 99u);
    PASS();
}
TH_REG("x86", 61, "a lane that has left has no part in a later sum", x8661)
