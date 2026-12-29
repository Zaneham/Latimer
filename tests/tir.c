/*
 * tir.c — Lingua's vocabulary.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_ir.h"
#include "lt_blk.h"
#include <string.h>
#include <stdio.h>

static lt_blk_t IB;

static void dumpb(FILE *f, const void *arg)
{
    lt_bdump(f, (const lt_blk_t *)arg);
}

static void ir01(void)
{
    CHEQ(lt_ir_opn, (uint32_t)LT_IR_COUNT);
    CHNE(lt_ir_opn, 0u);
    PASS();
}
TH_REG("ir", 1, "the table and the enum agree on size", ir01)

static void ir02(void)
{
    for (uint32_t i = 0; i < lt_ir_opn; i++) {
        CHNE(lt_ir_ops[i].name, NULL);
        CHNE(lt_ir_ops[i].name[0], '\0');
        CHECK(lt_ir_ops[i].arity <= LT_MAX_LARG);
        CHECK(lt_ir_ops[i].cls < LT_IC_COUNT);
    }
    PASS();
}
TH_REG("ir", 2, "every operation is named, sized and classed", ir02)

static void ir03(void)
{
    CHSTR(lt_irnm(LT_IR_IADD), "iadd");
    CHSTR(lt_irnm(LT_IR_FMA), "fma");
    CHSTR(lt_irnm(LT_IR_COUNT), "");
    CHSTR(lt_irnm(9999u), "");
    PASS();
}
TH_REG("ir", 3, "operations name themselves back", ir03)

static void ir04(void)
{
    CHEQX(lt_ir_ops[LT_IR_BR].flags & LT_IF_TERM, LT_IF_TERM);
    CHEQX(lt_ir_ops[LT_IR_RET].flags & LT_IF_TERM, LT_IF_TERM);
    CHEQX(lt_ir_ops[LT_IR_EXIT].flags & LT_IF_TERM, LT_IF_TERM);
    CHEQX(lt_ir_ops[LT_IR_IADD].flags & LT_IF_TERM, 0u);
    PASS();
}
TH_REG("ir", 4, "terminators are marked and arithmetic is not", ir04)

static void ir16(void)
{
    CHEQX(lt_ir_ops[LT_IR_BR].flags & LT_IF_UNIF, LT_IF_UNIF);
    CHEQX(lt_ir_ops[LT_IR_BRCU].flags & LT_IF_UNIF, LT_IF_UNIF);
    CHEQX(lt_ir_ops[LT_IR_BRC].flags & LT_IF_UNIF, 0u);
    CHEQX(lt_ir_ops[LT_IR_BRCU].flags & LT_IF_LABEL, LT_IF_LABEL);
    CHEQI(lt_ir_ops[LT_IR_BRCU].arity, lt_ir_ops[LT_IR_BRC].arity);
    CHEQI(lt_ir_ops[LT_IR_ALLEXEC].arity, 0u);
    CHEQI((uint32_t)lt_ir_ops[LT_IR_ALLEXEC].cls, (uint32_t)LT_IC_EXEC);
    PASS();
}
TH_REG("ir", 16, "a branch says whether the whole wave takes it", ir16)

static void ir05(void)
{
    for (uint32_t i = 0; i < lt_ir_opn; i++)
        for (uint32_t j = i + 1u; j < lt_ir_opn; j++)
            CHECK(strcmp(lt_ir_ops[i].name, lt_ir_ops[j].name) != 0);
    CHNE(lt_ir_src, NULL);
    CHNE(lt_ir_src[0], '\0');
    PASS();
}
TH_REG("ir", 5, "no operation name repeats, and the source is stated", ir05)

static void ir06(void)
{
    CHNE((uint32_t)LT_IT_COUNT, 0u);
    CHSTR(lt_itnm(LT_IT_I32), "i32");
    CHSTR(lt_itnm(LT_IT_F32), "f32");
    CHSTR(lt_itnm(LT_IT_NONE), "none");
    CHSTR(lt_itnm(LT_IT_COUNT), "");
    PASS();
}
TH_REG("ir", 6, "types name themselves back", ir06)

static void ir07(void)
{
    CHNE((uint32_t)LT_CM_COUNT, 0u);
    CHSTR(lt_cmnm(LT_CM_LT), "lt");
    CHSTR(lt_cmnm(LT_CM_NAN), "nan");
    CHSTR(lt_cmnm(LT_CM_COUNT), "");
    for (uint32_t i = 0; i < (uint32_t)LT_CM_COUNT; i++)
        for (uint32_t j = i + 1u; j < (uint32_t)LT_CM_COUNT; j++)
            CHECK(strcmp(lt_cm_nm[i], lt_cm_nm[j]) != 0);
    PASS();
}
TH_REG("ir", 7, "comparison modes name themselves back", ir07)

static void ir08(void)
{
    int32_t a[3] = { 0, 1, 2 };

    lt_bini(&IB);
    CHEQX(lt_ir_ops[LT_IR_CMP].flags & LT_IF_MODE, LT_IF_MODE);
    CHEQI(lt_bemit(&IB, LT_IR_CMP, LT_IT_I32, a, 3u, (int64_t)LT_CM_COUNT, 1u),
          LT_EBAD);
    CHEQI(lt_bemit(&IB, LT_IR_CMP, LT_IT_I32, a, 3u, -1, 1u), LT_EBAD);
    CHEQI(lt_bemit(&IB, LT_IR_CMP, LT_IT_I32, a, 3u, (int64_t)LT_CM_GE, 1u),
          LT_OK);
    CHEQ(IB.nins, 1u);
    PASS();
}
TH_REG("ir", 8, "a compare outside the mode list is refused", ir08)

static void ir09(void)
{
    int32_t a[1] = { 0 };

    lt_bini(&IB);
    CHEQI(lt_bemit(&IB, LT_IR_BR, LT_IT_NONE, a, 1u, 0, 1u), LT_EBAD);
    CHEQ(lt_bget(&IB, "$L0", 3u), 0);
    CHEQI(lt_bemit(&IB, LT_IR_BR, LT_IT_NONE, a, 1u, 0, 1u), LT_OK);

    CHEQI(lt_bmark(&IB, "$L0", 3u), LT_OK);
    CHEQI(lt_bmark(&IB, "$L0", 3u), LT_EBAD);
    CHEQ(IB.nlbl, 1u);
    PASS();
}
TH_REG("ir", 9, "a branch cannot name a label the block does not have", ir09)

static void ir10(void)
{
    int32_t a[1] = { 0 };

    CHNE((uint32_t)LT_SR_COUNT, 0u);
    CHSTR(lt_srnm(LT_SR_GID_X), "gid.x");
    CHSTR(lt_srnm(LT_SR_LANE), "lane");
    CHSTR(lt_srnm(LT_SR_COUNT), "");

    lt_bini(&IB);
    CHEQI(lt_bemit(&IB, LT_IR_SREG, LT_IT_U32, a, 1u, (int64_t)LT_SR_COUNT, 1u),
          LT_EBAD);
    CHEQI(lt_bemit(&IB, LT_IR_SREG, LT_IT_U32, a, 1u, (int64_t)LT_SR_LSZ_Y, 1u),
          LT_OK);
    PASS();
}
TH_REG("ir", 10, "special registers name themselves back", ir10)

static void ir11(void)
{
    CHEQ((uint32_t)LT_RM_COUNT, 4u);
    CHEQ((uint32_t)LT_RM_RNE, 0u);
    CHSTR(lt_rmnm(LT_RM_RNE), "rne");
    CHSTR(lt_rmnm(LT_RM_RTN), "rtn");
    CHSTR(lt_rmnm(LT_RM_RTP), "rtp");
    CHSTR(lt_rmnm(LT_RM_RTZ), "rtz");
    CHSTR(lt_rmnm(LT_RM_COUNT), "");
    for (uint32_t i = 0; i < (uint32_t)LT_RM_COUNT; i++)
        for (uint32_t j = i + 1u; j < (uint32_t)LT_RM_COUNT; j++)
            CHECK(strcmp(lt_rm_nm[i], lt_rm_nm[j]) != 0);
    PASS();
}
TH_REG("ir", 11, "four rounding modes, named apart, nearest-even at zero", ir11)

static void ir12(void)
{
    static const uint8_t OPS[7] = {
        LT_IR_FADD, LT_IR_FSUB, LT_IR_FMUL, LT_IR_FDIV,
        LT_IR_FMA, LT_IR_FSQRT, LT_IR_CVT
    };

    for (uint32_t i = 0; i < 7u; i++)
        CHNE(lt_ir_ops[OPS[i]].flags & LT_IF_RND, 0u);
    for (uint32_t i = 0; i < lt_ir_opn; i++) {
        int want = 0;

        for (uint32_t k = 0; k < 7u; k++) if (OPS[k] == i) want = 1;
        CHEQI((lt_ir_ops[i].flags & LT_IF_RND) != 0u, want);
        if (want)
            CHEQ(lt_ir_ops[i].flags & (LT_IF_MODE | LT_IF_IMM | LT_IF_SYSREG),
                 0u);
    }
    PASS();
}
TH_REG("ir", 12, "only the correctly rounded seven carry a rounding mode", ir12)

static void ir13(void)
{
    int32_t  a[3];

    lt_bini(&IB);
    a[0] = lt_bval(&IB); a[1] = lt_bval(&IB); a[2] = lt_bval(&IB);

    for (uint32_t r = 0; r < (uint32_t)LT_RM_COUNT; r++)
        CHEQI(lt_bemit(&IB, LT_IR_FADD, LT_IT_F32, a, 3u, (int64_t)r, 1u),
              LT_OK);
    CHEQI(lt_bemit(&IB, LT_IR_FADD, LT_IT_F32, a, 3u,
                   (int64_t)LT_RM_COUNT, 1u), LT_EBAD);
    CHEQI(lt_bemit(&IB, LT_IR_FADD, LT_IT_F32, a, 3u, -1, 1u), LT_EBAD);
    PASS();
}
TH_REG("ir", 13, "a rounding mode outside the four is not an instruction", ir13)

static void ir14(void)
{
    int32_t  a[2];

    lt_bini(&IB);
    a[0] = lt_bval(&IB); a[1] = lt_bval(&IB);

    CHEQI(lt_bemit(&IB, LT_IR_CVT, LT_IT_F32, a, 2u,
                   LT_CPACK(LT_RM_RTZ, LT_IT_F64), 1u), LT_OK);
    CHEQI(lt_bemit(&IB, LT_IR_CVT, LT_IT_I32, a, 2u,
                   LT_CPACK(LT_RM_RNE, LT_IT_F32), 1u), LT_OK);
    CHEQI(lt_bemit(&IB, LT_IR_CVT, LT_IT_I32, a, 2u,
                   LT_CPACK(LT_RM_RTZ, LT_IT_F32), 1u), LT_EBAD);
    CHEQI(lt_bemit(&IB, LT_IR_CVT, LT_IT_U64, a, 2u,
                   LT_CPACK(LT_RM_RTP, LT_IT_F64), 1u), LT_EBAD);
    PASS();
}
TH_REG("ir", 14, "nothing but a float destination has anything to round", ir14)

static void ir17(void)
{
    int32_t a[2];

    lt_bini(&IB);
    a[0] = lt_bval(&IB); a[1] = lt_bval(&IB);

    for (uint32_t i = 0; i < lt_ir_opn; i++)
        CHEQI((lt_ir_ops[i].flags & LT_IF_STY) != 0u,
              i == (uint32_t)LT_IR_CVT);

    CHEQI(lt_bemit(&IB, LT_IR_CVT, LT_IT_F32, a, 2u, (int64_t)LT_RM_RNE, 1u),
          LT_EBAD);
    CHEQI(lt_bemit(&IB, LT_IR_CVT, LT_IT_F32, a, 2u,
                   LT_CPACK(LT_RM_RNE, LT_IT_COUNT), 1u), LT_EBAD);
    CHEQI(lt_bemit(&IB, LT_IR_CVT, LT_IT_F32, a, 2u,
                   LT_CPACK(LT_RM_RTZ, LT_IT_I32), 1u), LT_OK);
    CHEQ(LT_CRND(IB.ins[IB.nins - 1u].imm), (uint32_t)LT_RM_RTZ);
    CHEQ(LT_CSTY(IB.ins[IB.nins - 1u].imm), (uint32_t)LT_IT_I32);
    PASS();
}
TH_REG("ir", 17, "cvt carries what it converts from, and nought is not a type",
       ir17)

static void ir15(void)
{
    int32_t  a[3];
    char     buf[512];

    lt_bini(&IB);
    a[0] = lt_bval(&IB); a[1] = lt_bval(&IB); a[2] = lt_bval(&IB);
    CHEQI(lt_bemit(&IB, LT_IR_FMUL, LT_IT_F32, a, 3u, (int64_t)LT_RM_RTP, 1u),
          LT_OK);
    CHECK(th_cap(dumpb, &IB, buf, (int)sizeof buf) > 0);
    CHSUB(buf, "rtp");
    PASS();
}
TH_REG("ir", 15, "a dump says which rounding an operation asked for", ir15)

/* ---- The printf ring ---- */

static uint8_t RING[256];
static char    PTXT[64];
static char    POUT[256];
static uint32_t PLOST;

static uint32_t prrec(uint32_t at, const char *fmt, uint32_t n,
                      const void *arg, uint32_t len)
{
    uint64_t fp = (uint64_t)(uintptr_t)fmt;

    memcpy(RING + 8u + at, &fp, 8u);
    memcpy(RING + 16u + at, &n, 4u);
    memcpy(RING + 24u + at, arg, len);
    return at + 16u + 8u * n;
}

static uint32_t prgo(uint32_t used)
{
    lt_prng_t r[1];

    r[0].at  = (uint64_t)(uintptr_t)PTXT;
    r[0].len = sizeof PTXT;
    r[0].p   = (const uint8_t *)PTXT;
    memcpy(RING, &used, 4u);
    return lt_bprn(RING, (uint32_t)sizeof RING, r, 1u, POUT,
                   (uint32_t)sizeof POUT, &PLOST);
}

static void ir18(void)
{
    struct { uint64_t s; int32_t d; uint32_t pad; double f; int64_t q; } a;
    int32_t  b = -7;
    uint32_t at;

    memset(RING, 0, sizeof RING);
    memset(PTXT, 0, sizeof PTXT);
    strcpy(PTXT, "%s:%d %5.2f %lld%%\n");
    strcpy(PTXT + 32, "here");
    strcpy(PTXT + 40, "<%3d>");
    memset(&a, 0, sizeof a);
    a.s = (uint64_t)(uintptr_t)(PTXT + 32);
    a.d = -3; a.f = 1.5; a.q = -5000000000ll;
    at = prrec(0u, PTXT, 4u, &a, (uint32_t)sizeof a);
    at = prrec(at, PTXT + 40, 1u, &b, 4u);

    CHEQI(prgo(at), 32u);
    CHSTR(POUT, "here:-3  1.50 -5000000000%\n< -7>");
    CHEQI(prgo(at), 0u);
    PASS();
}
TH_REG("ir", 18, "a drained ring reads back as the lines the kernel printed, once", ir18)

static void ir19(void)
{
    uint64_t far = 16u;
    uint32_t at;

    memset(RING, 0, sizeof RING);
    memset(PTXT, 0, sizeof PTXT);
    strcpy(PTXT, "a%sb\n");
    at = prrec(0u, PTXT, 1u, &far, 8u);
    CHEQI(prgo(at), 5u);
    CHSTR(POUT, "a%sb\n");

    at = prrec(0u, (const char *)(uintptr_t)16u, 1u, &far, 8u);
    CHEQI(prgo(at), 0u);

    at = prrec(0u, PTXT, 1u, &far, 8u);
    CHEQI(prgo(at + 4096u), 5u);
    CHEQI(prgo(8u), 0u);
    PASS();
}
TH_REG("ir", 19, "a string or a format the host cannot reach prints nothing it has not got", ir19)
