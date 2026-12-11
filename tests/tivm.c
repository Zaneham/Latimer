/*
 * tivm.c — tests for the deterministic Lingua IR virtual machine and
 * in-memory configuration helpers (lt_ivm, lt_cfset, lt_cfput).
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_ivm.h"
#include "lt_cfg.h"
#include "lt_dbg.h"
#include "lt_obs.h"
#include "lt_why.h"
#include "lt_xlat.h"
#include "lt_sass.h"
#include "lt_nv.h"
#include "lt_prm.h"

#define IV_SCR  (1u << 20)
#define IV_HEAD (1u << 19)

static lt_blk_t  B;
static lt_ivm_t  VM;
static lt_lnch_t LN;
static uint8_t   IMG[65536];
static char      PTX[16384];
static uint8_t   SEED[IV_SCR];
static uint8_t   SCR[IV_SCR];
static uint8_t   PBLK[1024];
static uint8_t   GSEG[LT_MAX_GDAT];
static lt_img_t  EM;
static lt_pmod_t PM;
static lt_kprm_t PR;
static int       STEPV;
static uint32_t  NSTP;

static lt_res_t
drive(void)
{
    lt_res_t rc;
    int      more = 1;

    NSTP = 0u;
    if (!STEPV) return lt_ivrun(&VM, &LN);
    rc = lt_ivbeg(&VM, &LN);
    while (rc == LT_OK && more && NSTP < 100000u) {
        rc = lt_ivstp(&VM, &LN, &more);
        NSTP++;
    }
    return rc;
}

/*
 * em0 — emit a 0-operand Lingua instruction into B.
 *
 * @op:  Lingua opcode.
 * @ty:  Lingua type.
 * @imm: immediate payload.
 */
static void
em0(uint32_t op, uint32_t ty, int64_t imm)
{
    (void)lt_bemit(&B, op, ty, NULL, 0u, imm, B.nins + 1u);
}

/*
 * em1 — emit a 1-operand Lingua instruction into B.
 *
 * @op:  Lingua opcode.
 * @ty:  Lingua type.
 * @a0:  first operand.
 * @imm: immediate payload.
 */
static void
em1(uint32_t op, uint32_t ty, int32_t a0, int64_t imm)
{
    int32_t a[1];

    a[0] = a0;
    (void)lt_bemit(&B, op, ty, a, 1u, imm, B.nins + 1u);
}

/*
 * em2 — emit a 2-operand Lingua instruction into B.
 *
 * @op:  Lingua opcode.
 * @ty:  Lingua type.
 * @a0:  first operand.
 * @a1:  second operand.
 * @imm: immediate payload.
 */
static void
em2(uint32_t op, uint32_t ty, int32_t a0, int32_t a1, int64_t imm)
{
    int32_t a[2];

    a[0] = a0; a[1] = a1;
    (void)lt_bemit(&B, op, ty, a, 2u, imm, B.nins + 1u);
}

/*
 * em3 — emit a 3-operand Lingua instruction into B.
 *
 * @op:  Lingua opcode.
 * @ty:  Lingua type.
 * @a0:  first operand.
 * @a1:  second operand.
 * @a2:  third operand.
 * @imm: immediate payload.
 */
static void
em3(uint32_t op, uint32_t ty, int32_t a0, int32_t a1, int32_t a2, int64_t imm)
{
    int32_t a[3];

    a[0] = a0; a[1] = a1; a[2] = a2;
    (void)lt_bemit(&B, op, ty, a, 3u, imm, B.nins + 1u);
}

/*
 * em4 — emit a 4-operand Lingua instruction into B.
 *
 * @op:  Lingua opcode.
 * @ty:  Lingua type.
 * @a0:  first operand.
 * @a1:  second operand.
 * @a2:  third operand.
 * @a3:  fourth operand.
 * @imm: immediate payload.
 */
static void
em4(uint32_t op, uint32_t ty, int32_t a0, int32_t a1, int32_t a2, int32_t a3,
    int64_t imm)
{
    int32_t a[4];

    a[0] = a0; a[1] = a1; a[2] = a2; a[3] = a3;
    (void)lt_bemit(&B, op, ty, a, 4u, imm, B.nins + 1u);
}

/*
 * em5 — emit a 5-operand Lingua instruction into B.
 *
 * @op:  Lingua opcode.
 * @ty:  Lingua type.
 * @a0:  first operand.
 * @a1:  second operand.
 * @a2:  third operand.
 * @a3:  fourth operand.
 * @a4:  fifth operand.
 * @imm: immediate payload.
 */
static void
em5(uint32_t op, uint32_t ty, int32_t a0, int32_t a1, int32_t a2, int32_t a3,
    int32_t a4, int64_t imm)
{
    int32_t a[5];

    a[0] = a0; a[1] = a1; a[2] = a2; a[3] = a3; a[4] = a4;
    (void)lt_bemit(&B, op, ty, a, 5u, imm, B.nins + 1u);
}

/*
 * kc — allocate an SSA slot and emit LT_IR_CONST with @ty and @imm.
 *
 * @ty:  Lingua type.
 * @imm: immediate constant bits.
 * Returns the allocated SSA slot index.
 */
static int32_t
kc(uint32_t ty, int64_t imm)
{
    int32_t v = lt_bval(&B);

    em1(LT_IR_CONST, ty, v, imm);
    return v;
}

/*
 * fnv64 — compute 64-bit FNV-1a digest over a byte buffer.
 *
 * @p: byte pointer.
 * @n: byte count.
 * Returns the 64-bit FNV-1a hash.
 */
static uint64_t
fnv64(const uint8_t *p, uint32_t n)
{
    uint64_t h = 0xCBF29CE484222325ull;

    for (uint32_t i = 0u; i < n; i++) {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

/* ---- 1. Programmatic configuration (lt_cfset / lt_cfput) ---- */

/*
 * ivm01 — verify programmatic LT_OPT and knob configuration in memory.
 */
static void
ivm01(void)
{
    char big[LT_MAX_CVAL + 8u];

    CHEQ(lt_cfset(NULL), LT_OK);
    CHEQ(lt_clvl(), 0u);
    CHEQ(lt_copt(), 0u);
    CHSTR(lt_cwant(), "");

    CHEQ(lt_cfset(""), LT_OK);
    CHEQ(lt_cfset("2"), LT_OK);
    CHEQ(lt_clvl(), 2u);
    CHSTR(lt_cwant(), "2");

    if (lt_cfg_optn > 0u) {
        char buf[64];

        (void)snprintf(buf, sizeof buf, "1,-%s", lt_cfg_opt[0].name);
        CHEQ(lt_cfset(buf), LT_OK);
        (void)snprintf(buf, sizeof buf, "+%s", lt_cfg_opt[0].name);
        CHEQ(lt_cfset(buf), LT_OK);
        CHECK((lt_copt() & lt_cfg_opt[0].bit) != 0u);
    }

    CHEQ(lt_cfset("+"), LT_EBAD);
    CHEQ(lt_cfset("1,2"), LT_EBAD);
    CHEQ(lt_cfset("nosuchopt"), LT_EHOLE);

    memset(big, 'a', sizeof big - 1u);
    big[sizeof big - 1u] = '\0';
    CHEQ(lt_cfset(big), LT_EFULL);

    CHEQ(lt_cfput(LT_CV_COUNT, "x"), LT_EBAD);
    if (LT_CV_COUNT > 0u) {
        CHEQ(lt_cfput(0u, "hello"), LT_OK);
        CHSTR(lt_cval(0u), "hello");
        CHEQ(lt_cfput(0u, NULL), LT_OK);
        CHECK(lt_cval(0u) == NULL);
        CHEQ(lt_cfput(0u, big), LT_EFULL);
    }
    (void)lt_cfset(NULL);
    PASS();
}
TH_REG("ivm", 1, "lt_cfset and lt_cfput configure switches in memory", ivm01)

/* ---- 2. Integer, bit, select, and comparison evaluation ---- */

/*
 * ivm02 — verify integer arithmetic, bitwise, mulh, div/rem, mov, and sel ops.
 */
static void
ivm02(void)
{
    int32_t a, b, z, n1, mn, r[32];

    lt_bini(&B);
    a  = kc(LT_IT_I32, -20);
    b  = kc(LT_IT_I32, 6);
    z  = kc(LT_IT_I32, 0);
    n1 = kc(LT_IT_I64, -1);
    mn = kc(LT_IT_I64, (int64_t)0x8000000000000000ull);
    for (int i = 0; i < 32; i++) r[i] = lt_bval(&B);

    em3(LT_IR_IADD,  LT_IT_I32, r[0],  a, b, 0);
    em3(LT_IR_ISUB,  LT_IT_I32, r[1],  a, b, 0);
    em3(LT_IR_IMUL,  LT_IT_I32, r[2],  a, b, 0);
    em2(LT_IR_INEG,  LT_IT_I32, r[3],  a, 0);
    em3(LT_IR_IMIN,  LT_IT_I32, r[4],  a, b, 0);
    em3(LT_IR_IMAX,  LT_IT_I32, r[5],  a, b, 0);
    em3(LT_IR_IMIN,  LT_IT_U32, r[6],  a, b, 0);
    em3(LT_IR_IMAX,  LT_IT_U32, r[7],  a, b, 0);
    em3(LT_IR_IDIV,  LT_IT_I32, r[8],  a, b, 0);
    em3(LT_IR_IREM,  LT_IT_I32, r[9],  a, b, 0);
    em3(LT_IR_IDIV,  LT_IT_U32, r[10], b, b, 0);
    em3(LT_IR_IREM,  LT_IT_U32, r[11], b, b, 0);
    em3(LT_IR_IDIV,  LT_IT_I32, r[12], a, z, 0);
    em3(LT_IR_IREM,  LT_IT_I32, r[13], a, z, 0);
    em3(LT_IR_IDIV,  LT_IT_I64, r[14], mn, n1, 0);
    em3(LT_IR_IREM,  LT_IT_I64, r[15], mn, n1, 0);
    em3(LT_IR_IMULH, LT_IT_I32, r[16], a, b, 0);
    em3(LT_IR_IMULH, LT_IT_U32, r[17], a, b, 0);
    em3(LT_IR_IMULH, LT_IT_I64, r[18], mn, n1, 0);
    em3(LT_IR_IMULH, LT_IT_U64, r[19], mn, n1, 0);
    em3(LT_IR_BAND,  LT_IT_U32, r[20], a, b, 0);
    em3(LT_IR_BOR,   LT_IT_U32, r[21], a, b, 0);
    em3(LT_IR_BXOR,  LT_IT_U32, r[22], a, b, 0);
    em2(LT_IR_BNOT,  LT_IT_U8,  r[23], b, 0);
    em3(LT_IR_BSHL,  LT_IT_U32, r[24], b, b, 0);
    em3(LT_IR_BSHR,  LT_IT_U32, r[25], a, b, 0);
    em3(LT_IR_BSAR,  LT_IT_I32, r[26], a, b, 0);
    em2(LT_IR_BPOPC, LT_IT_U32, r[27], b, 0);
    em2(LT_IR_BCLZ,  LT_IT_U32, r[28], z, 0);
    em2(LT_IR_BBREV, LT_IT_U8,  r[29], b, 0);
    em2(LT_IR_MOV,   LT_IT_I32, r[30], a, 0);
    em4(LT_IR_SEL,   LT_IT_I32, r[31], a, b, z, 0);
    em0(LT_IR_EXIT,  LT_IT_NONE, 0);

    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, r[0]), -14);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, r[1]), -26);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, r[2]), -120);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, r[3]), 20);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, r[4]), -20);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, r[5]), 6);
    CHEQ((uint32_t)lt_ivval(&VM, &LN, 0u, r[6]), 6u);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, r[8]), -3);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, r[9]), -2);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[12]), 0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[13]), 0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[15]), 0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[23]), 0xF9u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[27]), 2u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[28]), 32u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[29]), 0x60u);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, r[31]), 6);
    PASS();
}
TH_REG("ivm", 2, "integer, bitwise, mulh, div/rem, mov, and sel ops", ivm02)

/* ---- 3. Floating-point, half-precision, soft, cmp, and cvt ---- */

/*
 * ivm03 — verify IEEE-754 float, half-precision, lt_soft, and cvt operations.
 */
static void
ivm03(void)
{
    int32_t f1, f2, fn, h1, h2, hs, b1, d1, d2, i1, u1;
    int32_t r[40];

    lt_bini(&B);
    f1 = kc(LT_IT_F32, 0x3FC00000); /* 1.5f */
    f2 = kc(LT_IT_F32, 0x40000000); /* 2.0f */
    fn = kc(LT_IT_F32, 0x7FC00001); /* NaN with payload */
    h1 = kc(LT_IT_F16, 0x3E00);     /* 1.5h */
    h2 = kc(LT_IT_F16, 0x0001);     /* smallest f16 subnormal */
    hs = kc(LT_IT_F16, 0x7C00);     /* +inf f16 */
    b1 = kc(LT_IT_BF16, 0x3FC0);    /* 1.5 bf16 */
    d1 = kc(LT_IT_F64, (int64_t)0x3FF8000000000000ull);
    d2 = kc(LT_IT_F64, (int64_t)0x4000000000000000ull);
    i1 = kc(LT_IT_I32, -5);
    u1 = kc(LT_IT_U32, 0x03020100);
    for (int i = 0; i < 40; i++) r[i] = lt_bval(&B);

    em3(LT_IR_FADD,    LT_IT_F32, r[0],  f1, f2, LT_RM_RNE);
    em3(LT_IR_FSUB,    LT_IT_F32, r[1],  f2, f1, LT_RM_RNE);
    em3(LT_IR_FMUL,    LT_IT_F32, r[2],  f1, f2, LT_RM_RNE);
    em3(LT_IR_FDIV,    LT_IT_F32, r[3],  f2, f1, LT_RM_RNE);
    em4(LT_IR_FMA,     LT_IT_F32, r[4],  f1, f2, f1, LT_RM_RNE);
    em3(LT_IR_FADD,    LT_IT_F64, r[5],  d1, d2, LT_RM_RNE);
    em3(LT_IR_FSUB,    LT_IT_F64, r[6],  d2, d1, LT_RM_RNE);
    em3(LT_IR_FMUL,    LT_IT_F64, r[7],  d1, d2, LT_RM_RNE);
    em3(LT_IR_FDIV,    LT_IT_F64, r[8],  d2, d1, LT_RM_RNE);
    em4(LT_IR_FMA,     LT_IT_F64, r[9],  d1, d2, d1, LT_RM_RNE);
    em3(LT_IR_FMIN,    LT_IT_F32, r[10], f1, f2, 0);
    em3(LT_IR_FMAX,    LT_IT_F32, r[11], f1, f2, 0);
    em3(LT_IR_FMIN,    LT_IT_F32, r[12], fn, f1, 0);
    em3(LT_IR_FMAX,    LT_IT_F64, r[13], d1, d2, 0);
    em2(LT_IR_FSQRT,   LT_IT_F32, r[14], f2, LT_RM_RNE);
    em2(LT_IR_FRCP,    LT_IT_F32, r[15], f2, 0);
    em2(LT_IR_FLOG2,   LT_IT_F32, r[16], f2, 0);
    em2(LT_IR_FEXP2,   LT_IT_F32, r[17], f2, 0);
    em2(LT_IR_FSIN,    LT_IT_F32, r[18], f1, 0);
    em2(LT_IR_FCOS,    LT_IT_F32, r[19], f1, 0);
    em2(LT_IR_FTANH,   LT_IT_F32, r[20], f1, 0);
    em2(LT_IR_FFLOOR,  LT_IT_F32, r[21], f1, 0);
    em2(LT_IR_FCEIL,   LT_IT_F32, r[22], f1, 0);
    em2(LT_IR_FROUND,  LT_IT_F32, r[23], f1, 0);
    em2(LT_IR_FTRUNC,  LT_IT_F32, r[24], f1, 0);
    em2(LT_IR_FNEG,    LT_IT_F32, r[25], fn, 0);
    em2(LT_IR_FABS,    LT_IT_F32, r[26], r[25], 0);
    em2(LT_IR_FFTZ,    LT_IT_F16, r[27], h2, 0);
    em2(LT_IR_FFTZ,    LT_IT_BF16, r[28], b1, 0);
    em2(LT_IR_FSAT,    LT_IT_F16, r[29], h1, 0);
    em3(LT_IR_FLDEXP,  LT_IT_F32, r[30], f1, i1, 0);
    em2(LT_IR_FFREXPM, LT_IT_F32, r[31], f2, 0);
    em2(LT_IR_FFREXPE, LT_IT_F16, r[32], h1, 0);
    em3(LT_IR_FMINNUM, LT_IT_F32, r[33], fn, f1, 0);
    em3(LT_IR_FMAXNUM, LT_IT_F32, r[34], fn, f2, 0);
    em3(LT_IR_FCLASS,  LT_IT_F16, r[35], hs, u1, 0);
    em4(LT_IR_BPERM,   LT_IT_U32, r[36], u1, u1, u1, 0);
    em2(LT_IR_CVT,     LT_IT_F16, r[37], fn, LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,     LT_IT_BF16, r[38], fn, LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,     LT_IT_I8,  r[39], d2, LT_CPACK(LT_RM_RNE, LT_IT_F64));
    em0(LT_IR_EXIT,    LT_IT_NONE, 0);

    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[0]), 0x40600000ull);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[4]), 0x40900000ull);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[12]), 0x7FC00000ull);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[25]), 0xFFC00001ull);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[26]), 0x7FC00001ull);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[27]), 0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[28]), 0x3FC0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[29]), 0x3C00u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[33]), 0x3FC00000ull);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[37]), 0x7E00u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[38]), 0x7FC0u);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, r[39]), 2);
    PASS();
}
TH_REG("ivm", 3, "floating-point, half-precision, lt_soft, and cvt ops", ivm03)

/* ---- 4. All comparison modes and clamped cvt edge cases ---- */

/*
 * ivm04 — verify all comparison modes and clamped float-to-int conversions.
 */
static void
ivm04(void)
{
    int32_t f1, f2, fn, big, neg, z, i1, i2, c[28];

    lt_bini(&B);
    f1  = kc(LT_IT_F32, 0x3F800000);  /*  1.0f */
    f2  = kc(LT_IT_F32, 0x40000000);  /*  2.0f */
    fn  = kc(LT_IT_F32, 0x7FC00000);  /*  NaN  */
    big = kc(LT_IT_F64, (int64_t)0x47EFFFFFE0000000ull); /* ~3.4e38 */
    neg = kc(LT_IT_F64, (int64_t)0xC7EFFFFFE0000000ull); /* -3.4e38 */
    z   = kc(LT_IT_I32, 0);
    i1  = kc(LT_IT_I32, -3);
    i2  = kc(LT_IT_I32, 4);
    for (int k = 0; k < 28; k++) c[k] = lt_bval(&B);

    for (int m = 0; m < (int)LT_CM_COUNT; m++)
        em3(LT_IR_CMP, LT_IT_F32, c[m], f1, (m >= 6) ? fn : f2, m);
    for (int m = 0; m < 6; m++)
        em3(LT_IR_CMP, LT_IT_I32, c[14 + m], i1, i2, m);

    em2(LT_IR_CVT, LT_IT_I8,   c[20], big, LT_CPACK(LT_RM_RNE, LT_IT_F64));
    em2(LT_IR_CVT, LT_IT_I8,   c[21], neg, LT_CPACK(LT_RM_RNE, LT_IT_F64));
    em2(LT_IR_CVT, LT_IT_U8,   c[22], big, LT_CPACK(LT_RM_RNE, LT_IT_F64));
    em2(LT_IR_CVT, LT_IT_U8,   c[23], neg, LT_CPACK(LT_RM_RNE, LT_IT_F64));
    em2(LT_IR_CVT, LT_IT_I32,  c[24], fn,  LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT, LT_IT_PRED, c[25], i2,  LT_CPACK(LT_RM_RNE, LT_IT_I32));
    em2(LT_IR_CVT, LT_IT_PRED, c[26], f1,  LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT, LT_IT_F64,  c[27], z,   LT_CPACK(LT_RM_RNE, LT_IT_U32));
    em0(LT_IR_EXIT, LT_IT_NONE, 0);

    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[LT_CM_LT]), 1u);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[LT_CM_GT]), 0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[LT_CM_EQU]), 1u);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[LT_CM_NAN]), 1u);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[14 + LT_CM_LT]), 1u);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, c[20]), 127);
    CHEQ((int32_t)lt_ivval(&VM, &LN, 0u, c[21]), -128);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[22]), 255u);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[23]), 0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[24]), 0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[25]), 1u);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[26]), 1u);
    CHEQ(lt_ivval(&VM, &LN, 0u, c[27]), 0u);
    PASS();
}
TH_REG("ivm", 4, "all integer/float cmp modes and clamped cvt bounds", ivm04)

/* ---- 5. Memory spaces, atomics, barriers, exec stack, call/ret, lane ---- */

/*
 * ivm05 — verify shared/local/global memory, atomics, exec stack, call, and wave ops.
 */
static void
ivm05(void)
{
    uint32_t buf[16];
    int32_t  k0, k4, k1, base, lid, p, s0, l0, g0, a0, a1, sh, bl, rd;
    int32_t  sr[LT_SR_COUNT];
    int32_t  l_sub, l_end;

    memset(buf, 0, sizeof buf);
    lt_bini(&B);
    B.wave = 4u;
    B.smem = 64u;
    B.lmem = 32u;
    B.gmem = 16u;

    l_sub = lt_bget(&B, "sub", 3u);
    l_end = lt_bget(&B, "end", 3u);

    k0   = kc(LT_IT_U64, 0);
    k4   = kc(LT_IT_U64, 4);
    k1   = kc(LT_IT_U32, 1);
    base = lt_bval(&B);
    em2(LT_IR_ARG, LT_IT_U64, base, k0, 0);

    for (uint32_t i = 0u; i < (uint32_t)LT_SR_COUNT; i++) {
        sr[i] = lt_bval(&B);
        em1(LT_IR_SREG, LT_IT_U64, sr[i], (int64_t)i);
    }
    lid = sr[LT_SR_LID_X];
    p   = lt_bval(&B);
    em3(LT_IR_CMP, LT_IT_U64, p, lid, k0, LT_CM_EQ);

    em0(LT_IR_NOP, LT_IT_NONE, 0);
    em0(LT_IR_FENCE, LT_IT_NONE, LT_MPACK(LT_MO_SC, LT_MS_GROUP));
    em1(LT_IR_WAIT, LT_IT_U32, k1, LT_MPACK(LT_MO_ACQUIRE, LT_MS_GROUP));

    /* Local & shared memory round-trip across barrier */
    em3(LT_IR_LSTORE, LT_IT_U32, k0, k0, k1, LT_MPACK(LT_MO_RELAXED, LT_MS_LANE));
    l0 = lt_bval(&B);
    em3(LT_IR_LLOAD, LT_IT_U32, l0, k0, k0, LT_MPACK(LT_MO_RELAXED, LT_MS_LANE));

    em0(LT_IR_PUSHEXEC, LT_IT_NONE, 0);
    em1(LT_IR_ANDEXEC, LT_IT_PRED, p, 0);
    em3(LT_IR_SSTORE, LT_IT_U32, k0, k0, k1, LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    em0(LT_IR_ELSEEXEC, LT_IT_NONE, 0);
    em3(LT_IR_SSTORE, LT_IT_U32, k4, k0, l0, LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    em0(LT_IR_ALLEXEC, LT_IT_NONE, 0);
    em0(LT_IR_POPEXEC, LT_IT_NONE, 0);

    em0(LT_IR_BAR, LT_IT_NONE, 0);
    s0 = lt_bval(&B);
    em3(LT_IR_SLOAD, LT_IT_U32, s0, k0, k0, LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));

    /* Global store/load and atomics */
    a0 = lt_bval(&B);
    a1 = lt_bval(&B);
    em4(LT_IR_ATOMADD, LT_IT_U32, a0, base, k0, k1, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em5(LT_IR_ATOMCAS, LT_IT_U32, a1, base, k4, k0, k1, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    g0 = lt_bval(&B);
    em3(LT_IR_LOAD, LT_IT_U32, g0, base, k4, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));

    /* Wave cross-lane ballot, shuffle, reduction */
    bl = lt_bval(&B);
    sh = lt_bval(&B);
    rd = lt_bval(&B);
    em2(LT_IR_BALLOT,  LT_IT_U64, bl, p, 0);
    em3(LT_IR_SHUFFLE, LT_IT_U32, sh, s0, k0, 0);
    em2(LT_IR_REDADD,  LT_IT_U32, rd, k1, 0);

    /* Subroutine call + return, then exit */
    em1(LT_IR_CALL, LT_IT_NONE, l_sub, 0);
    em1(LT_IR_BR,   LT_IT_NONE, l_end, 0);

    (void)lt_bmark(&B, "sub", 3u);
    em3(LT_IR_STORE, LT_IT_U32, base, kc(LT_IT_U64, 8), rd,
        LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em0(LT_IR_RET, LT_IT_NONE, 0);

    (void)lt_bmark(&B, "end", 3u);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);

    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = 4u;
    LN.arg[0] = (uint64_t)(uintptr_t)buf;
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);

    CHEQ(buf[0], 4u);
    CHEQ(buf[1], 1u);
    CHEQ(buf[2], 4u);
    CHEQ(lt_ivval(&VM, &LN, 0u, bl), 1u);
    CHEQ(lt_ivval(&VM, &LN, 3u, rd), 4u);
    CHEQ(lt_ivval(&VM, &LN, 99u, 0), 0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, -1), 0u);
    CHEQ(lt_ivmsk(&VM, &LN, 99u), 0u);
    PASS();
}
TH_REG("ivm", 5, "shared/local/global memory, atomics, exec, call, and wave ops", ivm05)

/* ---- 6. Validation refusals, debugger stepping, fences, and trap ---- */

/*
 * ivm06 — verify validation refusals, debugger stepping, fences, and trap.
 */
static void
ivm06(void)
{
    uint32_t buf[4] = { 10u, 20u, 0u, 0u };
    int32_t  k0, base, v0;

    /* Bad exec pop underflow in lt_ivini */
    lt_bini(&B);
    em0(LT_IR_POPEXEC, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EBAD);

    /* Unclosed pushexec in lt_ivini */
    lt_bini(&B);
    em0(LT_IR_PUSHEXEC, LT_IT_NONE, 0);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EBAD);

    /* Lane op without wave width */
    lt_bini(&B);
    k0 = kc(LT_IT_U32, 1);
    v0 = lt_bval(&B);
    em2(LT_IR_REDADD, LT_IT_U32, v0, k0, 0);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EHOLE);

    /* Single-stepping with lt_dbg + lt_obs */
    lt_bini(&B);
    k0   = kc(LT_IT_U64, 0);
    base = lt_bval(&B);
    v0   = lt_bval(&B);
    em2(LT_IR_ARG,  LT_IT_U64, base, k0, 0);
    em3(LT_IR_LOAD, LT_IT_U32, v0, base, k0, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em0(LT_IR_EXIT, LT_IT_NONE, 0);

    CHEQ(lt_ivini(&VM, &B), LT_OK);
    lt_oclr();
    lt_oarm(LT_OC_ALL);
    lt_dbarm(1);
    lt_dbfnc(0u, (uint64_t)(uintptr_t)buf, (uint64_t)(uintptr_t)buf + sizeof buf);
    lt_dbbud(2);

    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = 2u;
    LN.arg[0] = (uint64_t)(uintptr_t)buf;
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    CHEQ(lt_dbhit(), 1);
    CHEQ(lt_dbran(), 2u);
    CHECK(lt_ivmsk(&VM, &LN, 0u) != 0u);
    CHECK(lt_on() >= 2u);

    /* Out-of-bounds pointer caught cleanly by fence */
    lt_dbbud(100);
    LN.arg[0] = (uint64_t)(uintptr_t)buf + 4096u;
    CHEQ(lt_ivrun(&VM, &LN), LT_EBAD);
    CHEQ(lt_dbwld(), 1);
    lt_dbarm(0);
    lt_oarm(0u);

    /* Active LT_IR_TRAP returns LT_EBAD and records LT_W_TRAPPED */
    lt_bini(&B);
    em0(LT_IR_TRAP, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    lt_wclr();
    CHEQ(lt_ivrun(&VM, &LN), LT_EBAD);
    CHECK(lt_wn() > 0u);
    PASS();
}
TH_REG("ivm", 6, "validation errors, debugger budget, memory fence, and trap", ivm06)

/* ---- 7. Cross-vendor tri_vadd.{ptx,cubin,hsaco} FNV-1a equivalence ---- */

/*
 * run_tri — load, lower, and evaluate a vector_add artefact on lt_ivm.
 *
 * @path: filesystem path to .ptx, .cubin, or .hsaco kernel.
 * @isa:  guest ISA of @path.
 * Returns 64-bit FNV-1a digest over SCR, or 0u on error.
 */
static uint64_t
run_tri(const char *path, lt_isa_t isa)
{
    FILE     *f = fopen(path, "rb");
    uint32_t  n, used = 0u, gap, nbuf = 0u;
    lt_xreq_t q;

    if (f == NULL) return 0u;
    if (isa == LT_ISA_PTX) {
        n = (uint32_t)fread(PTX, 1u, sizeof PTX - 1u, f);
        PTX[n] = '\0';
    } else {
        n = (uint32_t)fread(IMG, 1u, sizeof IMG, f);
    }
    (void)fclose(f);

    for (uint32_t i = 0u; i < IV_SCR; i++) SEED[i] = (uint8_t)(i * 7u + 3u);
    memcpy(SCR, SEED, IV_SCR);
    memset(&LN, 0, sizeof LN);
    memset(&q, 0, sizeof q);
    q.isa = isa;

    if (isa == LT_ISA_PTX) {
        if (lt_pmod(&PM, PTX, n) != LT_OK) return 0u;
        q.mod  = &PM;
        q.fn   = 0u;
        q.name = PM.fns[0].name;
    } else {
        if (lt_load(&EM, IMG, n) != LT_OK) return 0u;
        q.img  = &EM;
        q.name = "vector_add";
        if (isa == LT_ISA_SASS) {
            lt_stgt_t sm;
            if (lt_stgt(&EM, &sm) != LT_OK) return 0u;
            q.tgt = (uint32_t)sm;
            q.opt = LT_NV_PBASE;
        } else {
            lt_gtgt_t gt = lt_gtgt(EM.eflags);
            if (gt == LT_G_UNK) return 0u;
            q.tgt = (uint32_t)gt;
        }
    }
    if (lt_xlate(&B, &q) != LT_OK) return 0u;
    if (lt_ivini(&VM, &B) != LT_OK) return 0u;

    memcpy(GSEG, B.gdat, B.gmem);
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    LN.lsz[0] = 64u;
    LN.gsz[0] = 1u;

    if (isa == LT_ISA_PTX) {
        const lt_pfn_t *fn = &PM.fns[0];
        for (uint32_t i = 0u; i < fn->nparam; i++)
            if (fn->psz[i] == 8u) nbuf++;
        gap = ((IV_SCR - IV_HEAD) / nbuf) & ~(LT_K_ALIGN - 1u);
        for (uint32_t i = 0u, j = 0u; i < fn->nparam; i++)
            LN.arg[i] = (fn->psz[i] == 8u)
                ? (uint64_t)(uintptr_t)(SCR + IV_HEAD) + (uint64_t)j++ * gap
                : LT_K_VALUE;
    } else {
        lt_res_t rc = (isa == LT_ISA_GCN)
            ? lt_gprm(&PR, &EM, "vector_add")
            : lt_sshp(&PR, &EM, "vector_add", LT_NV_PBASE);
        if (rc != LT_OK) return 0u;
        gap = lt_kgap(&PR, IV_SCR - IV_HEAD);
        memset(PBLK, 0, sizeof PBLK);
        if (lt_kfill(PBLK, (uint32_t)sizeof PBLK, &used, &PR,
                     (uint64_t)(uintptr_t)(SCR + IV_HEAD), gap) != LT_OK)
            return 0u;
        LN.arg[0] = (uint64_t)(uintptr_t)PBLK;
    }
    if (drive() != LT_OK) return 0u;
    return fnv64(SCR, IV_SCR);
}

/*
 * ivm07 — verify bit-identical FNV-1a digests across PTX, SASS, and AMDGCN.
 */
static void
ivm07(void)
{
    uint64_t hp = run_tri("tests/kernels/tri_vadd.ptx",   LT_ISA_PTX);
    uint64_t hc = run_tri("tests/kernels/tri_vadd.cubin", LT_ISA_SASS);
    uint64_t hg = run_tri("tests/kernels/tri_vadd.hsaco", LT_ISA_GCN);

    CHNE(hp, 0u);
    CHEQ(hp, hc);
    CHEQ(hp, hg);
    PASS();
}
TH_REG("ivm", 7, "tri_vadd.ptx, .cubin, and .hsaco produce identical digests", ivm07)

/* ---- 8. Exhaustive f16/bf16/f64 rounding, subnormals, NaNs, and cvt ---- */

/*
 * ivm08 — verify f16/bf16/f64 rounding ties, subnormals, NaNs, and cvt bounds.
 */
static void
ivm08(void)
{
    int32_t hz, hsub, hinf, hnan, hnorm, b1, b2, bnan;
    int32_t fovf, fund, fsub_dn, fsub_tie, fsub_up, fn_tie, fn_up, finf, fnan;
    int32_t d1, d2, dnan, i64_lo, i64_hi, u64_hi, u64_ok;
    int32_t p1, z32, nz32, fz, r[36];

    lt_bini(&B);
    hz       = kc(LT_IT_F16, 0x0000);
    hsub     = kc(LT_IT_F16, 0x0001);
    hinf     = kc(LT_IT_F16, 0x7C00);
    hnan     = kc(LT_IT_F16, 0x7E00);
    hnorm    = kc(LT_IT_F16, 0x3C00);
    b1       = kc(LT_IT_BF16, 0x3FC0);
    b2       = kc(LT_IT_BF16, 0x4000);
    bnan     = kc(LT_IT_BF16, 0x7FC1);
    fovf     = kc(LT_IT_F32, 0x47800000); /* 65536.0f -> f16 inf */
    fund     = kc(LT_IT_F32, 0x32800000); /* < 2^-25 -> f16 0 */
    fsub_dn  = kc(LT_IT_F32, 0x34200000); /* subnormal exact tie to even (q=2) -> stays even */
    fsub_tie = kc(LT_IT_F32, 0x33C00000); /* subnormal exact tie to odd -> round up */
    fsub_up  = kc(LT_IT_F32, 0x33C00001); /* subnormal rem > rbit -> round up */
    fn_tie   = kc(LT_IT_F32, 0x3F803000); /* normal tie to odd -> round up */
    fn_up    = kc(LT_IT_F32, 0x3F801001); /* normal rem > 0x1000 -> round up */
    finf     = kc(LT_IT_F32, 0x7F800000); /* +inf */
    fnan     = kc(LT_IT_F32, 0x7FC00005); /* NaN */
    fz       = kc(LT_IT_F32, 0x00000000);
    d1       = kc(LT_IT_F64, (int64_t)0x3FF8000000000000ull); /* 1.5 */
    d2       = kc(LT_IT_F64, (int64_t)0x4000000000000000ull); /* 2.0 */
    dnan     = kc(LT_IT_F64, (int64_t)0x7FF8000000000001ull);
    i64_lo   = kc(LT_IT_F64, (int64_t)0xC3F0000000000000ull); /* -2^64 */
    i64_hi   = kc(LT_IT_F64, (int64_t)0x43E0000000000000ull); /* +2^63 */
    u64_hi   = kc(LT_IT_F64, (int64_t)0x43F0000000000000ull); /* +2^64 */
    u64_ok   = kc(LT_IT_F64, (int64_t)0x4024000000000000ull); /* 10.0 */
    p1       = kc(LT_IT_I32, 1);
    z32      = kc(LT_IT_U32, 0);
    nz32     = kc(LT_IT_U32, 8);
    for (int i = 0; i < 36; i++) r[i] = lt_bval(&B);

    em3(LT_IR_FADD,  LT_IT_F16,  r[0],  hz, hsub, LT_RM_RNE);
    em3(LT_IR_FADD,  LT_IT_F16,  r[1],  hinf, hnorm, LT_RM_RNE);
    em3(LT_IR_FADD,  LT_IT_F16,  r[2],  hnan, hnorm, LT_RM_RNE);
    em3(LT_IR_FADD,  LT_IT_BF16, r[3],  b1, b2, LT_RM_RNE);
    em3(LT_IR_FADD,  LT_IT_BF16, r[4],  bnan, b1, LT_RM_RNE);
    em2(LT_IR_CVT,   LT_IT_F16,  r[5],  fovf,     LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_F16,  r[6],  fund,     LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_F16,  r[7],  fsub_dn,  LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_F16,  r[8],  fsub_tie, LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_F16,  r[9],  fsub_up,  LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_F16,  r[10], fn_tie,   LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_F16,  r[10], kc(LT_IT_F32, 0x3F801000), LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_F16,  r[7],  kc(LT_IT_F32, 0x33800001), LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_FSAT,  LT_IT_BF16, r[13], b1, 0);
    em2(LT_IR_CVT,   LT_IT_F16,  r[11], fn_up,    LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_F16,  r[12], finf,     LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_BF16, r[13], fovf,     LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em3(LT_IR_FMIN,  LT_IT_F64,  r[14], d2, d1, 0);
    em3(LT_IR_FMIN,  LT_IT_F64,  r[15], d1, dnan, 0);
    em3(LT_IR_FMAX,  LT_IT_F64,  r[16], d2, d1, 0);
    em3(LT_IR_FMAX,  LT_IT_F64,  r[17], dnan, d1, 0);
    em3(LT_IR_FMAX,  LT_IT_F64,  r[18], d1, dnan, 0);
    em2(LT_IR_FSQRT, LT_IT_F64,  r[19], d2, LT_RM_RNE);
    em2(LT_IR_FRCP,  LT_IT_F64,  r[20], d2, 0);
    em2(LT_IR_FLOG2, LT_IT_F64,  r[21], d2, 0);
    em2(LT_IR_FEXP2, LT_IT_F64,  r[22], d2, 0);
    em2(LT_IR_FSIN,  LT_IT_F64,  r[23], d1, 0);
    em2(LT_IR_FCOS,  LT_IT_F64,  r[24], d1, 0);
    em2(LT_IR_FTANH, LT_IT_F64,  r[25], d1, 0);
    em2(LT_IR_FFTZ,  LT_IT_F32,  r[26], fz, 0);
    em2(LT_IR_FFTZ,  LT_IT_F64,  r[27], d1, 0);
    em2(LT_IR_BCLZ,  LT_IT_U32,  r[28], nz32, 0);
    em4(LT_IR_SEL,   LT_IT_I32,  r[29], p1, z32, p1, 0);
    em2(LT_IR_CVT,   LT_IT_I64,  r[30], i64_lo, LT_CPACK(LT_RM_RNE, LT_IT_F64));
    em2(LT_IR_CVT,   LT_IT_I64,  r[31], i64_hi, LT_CPACK(LT_RM_RNE, LT_IT_F64));
    em2(LT_IR_CVT,   LT_IT_U64,  r[32], u64_hi, LT_CPACK(LT_RM_RNE, LT_IT_F64));
    em2(LT_IR_CVT,   LT_IT_U64,  r[33], u64_ok, LT_CPACK(LT_RM_RNE, LT_IT_F64));
    em2(LT_IR_CVT,   LT_IT_F64,  r[34], p1,     LT_CPACK(LT_RM_RNE, LT_IT_I32));
    em2(LT_IR_CVT,   LT_IT_PRED, r[35], fnan,   LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_PRED, r[35], fz,     LT_CPACK(LT_RM_RNE, LT_IT_F32));
    em2(LT_IR_CVT,   LT_IT_PRED, r[35], z32,    LT_CPACK(LT_RM_RNE, LT_IT_U32));
    em0(LT_IR_EXIT,  LT_IT_NONE, 0);

    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[3]), 0x4060u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[4]), 0x7FC0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[5]), 0x7C00u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[6]), 0u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[12]), 0x7C00u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[28]), 28u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[29]), 1u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[30]), 0x8000000000000000ull);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[31]), 0x7FFFFFFFFFFFFFFFull);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[32]), ~0ull);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[33]), 10u);
    CHEQ(lt_ivval(&VM, &LN, 0u, r[35]), 0u);
    PASS();
}
TH_REG("ivm", 8, "exhaustive f16, bf16, f64 rounding, subnormals, and cvt", ivm08)

/* ---- 9. Exhaustive comparison outcomes, mulh signs, and min/max pairs ---- */

/*
 * ivm09 — verify exhaustive float/signed/unsigned cmp pairs and imulh signs.
 */
static void
ivm09(void)
{
    int32_t fv[4], si[3], ui[3], i64_p, i64_n, tmp;

    lt_bini(&B);
    fv[0] = kc(LT_IT_F32, 0x3F800000); /* 1.0 */
    fv[1] = kc(LT_IT_F32, 0x40000000); /* 2.0 */
    fv[2] = kc(LT_IT_F32, 0x3F800000); /* 1.0 */
    fv[3] = kc(LT_IT_F32, 0x7FC00000); /* NaN */
    si[0] = kc(LT_IT_I32, -5);
    si[1] = kc(LT_IT_I32, 7);
    si[2] = kc(LT_IT_I32, -5);
    ui[0] = kc(LT_IT_U32, 2);
    ui[1] = kc(LT_IT_U32, 9);
    ui[2] = kc(LT_IT_U32, 2);
    i64_p = kc(LT_IT_I64, 5);
    i64_n = kc(LT_IT_I64, -3);

    for (int m = 0; m < (int)LT_CM_COUNT; m++) {
        for (int a = 0; a < 4; a++) {
            for (int b = 0; b < 4; b++) {
                tmp = lt_bval(&B);
                em3(LT_IR_CMP, LT_IT_F32, tmp, fv[a], fv[b], m);
            }
        }
    }
    for (int m = 0; m < 6; m++) {
        for (int a = 0; a < 3; a++) {
            for (int b = 0; b < 3; b++) {
                tmp = lt_bval(&B);
                em3(LT_IR_CMP, LT_IT_I32, tmp, si[a], si[b], m);
                tmp = lt_bval(&B);
                em3(LT_IR_CMP, LT_IT_U32, tmp, ui[a], ui[b], m);
            }
        }
    }
    tmp = lt_bval(&B); em3(LT_IR_IMIN,  LT_IT_I32, tmp, si[1], si[0], 0);
    tmp = lt_bval(&B); em3(LT_IR_IMAX,  LT_IT_I32, tmp, si[1], si[0], 0);
    tmp = lt_bval(&B); em3(LT_IR_IMIN,  LT_IT_U32, tmp, ui[0], ui[1], 0);
    tmp = lt_bval(&B); em3(LT_IR_IMAX,  LT_IT_U32, tmp, ui[0], ui[1], 0);
    tmp = lt_bval(&B); em3(LT_IR_IDIV,  LT_IT_I64, tmp, i64_n, i64_p, 0);
    tmp = lt_bval(&B); em3(LT_IR_IREM,  LT_IT_I64, tmp, i64_n, i64_p, 0);
    tmp = lt_bval(&B); em3(LT_IR_IDIV,  LT_IT_I64, tmp, kc(LT_IT_I64, (int64_t)0x8000000000000000ull), i64_p, 0);
    tmp = lt_bval(&B); em3(LT_IR_IREM,  LT_IT_I64, tmp, kc(LT_IT_I64, (int64_t)0x8000000000000000ull), i64_p, 0);
    tmp = lt_bval(&B); em3(LT_IR_IMULH, LT_IT_I64, tmp, i64_p, i64_p, 0);
    tmp = lt_bval(&B); em3(LT_IR_IMULH, LT_IT_I64, tmp, i64_p, i64_n, 0);
    tmp = lt_bval(&B); em3(LT_IR_IMULH, LT_IT_I64, tmp, i64_n, i64_p, 0);
    /* Fall off end of block without explicit terminator to cover pc >= nins */
    B.nterm = 1u;

    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    PASS();
}
TH_REG("ivm", 9, "all float/signed/unsigned cmp pairs, imulh signs, and fallthrough", ivm09)

/* ---- 10. All atomics, brc/brcu, inactive predication, matmul/frag ---- */

/*
 * ivm10 — verify all atomics, inactive predication, brc/brcu, matmul, and masks.
 */
static void
ivm10(void)
{
    uint32_t buf[16];
    int32_t  k0, k4, k3, base, lid, p0, pz, v, l1, l2;
    int32_t  ma, mb, mc, md;

    memset(buf, 0, sizeof buf);
    buf[0] = 0xFFu;
    buf[1] = 0x10u;

    lt_bini(&B);
    B.wave = 64u;
    B.gmem = 16u;
    l1 = lt_bget(&B, "tkn", 3u);
    l2 = lt_bget(&B, "fin", 3u);

    k0   = kc(LT_IT_U64, 0);
    k4   = kc(LT_IT_U64, 4);
    k3   = kc(LT_IT_U32, 3);
    pz   = kc(LT_IT_PRED, 0);
    base = lt_bval(&B);
    em2(LT_IR_ARG, LT_IT_U64, base, k0, 0);
    lid  = lt_bval(&B);
    em1(LT_IR_SREG, LT_IT_U64, lid, LT_SR_LID_X);
    p0   = lt_bval(&B);
    em3(LT_IR_CMP, LT_IT_U64, p0, lid, k0, LT_CM_EQ);

    /* Inactive predication across wrv, mload, mstor, matom, and trap */
    em0(LT_IR_PUSHEXEC, LT_IT_NONE, 0);
    em1(LT_IR_ANDEXEC, LT_IT_PRED, pz, 0);
    v = lt_bval(&B);
    em3(LT_IR_IADD,    LT_IT_U32, v, k3, k3, 0);
    em3(LT_IR_GLOAD,   LT_IT_U32, v, base, k0, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em3(LT_IR_GSTORE,  LT_IT_U32, base, k0, k3, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em4(LT_IR_ATOMADD, LT_IT_U32, v, base, k0, k3, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em0(LT_IR_TRAP,    LT_IT_NONE, 0);
    em0(LT_IR_POPEXEC, LT_IT_NONE, 0);

    /* Active GLOAD, GSTORE, and all remaining ATOM* opcodes + CAS miss */
    em3(LT_IR_GSTORE,  LT_IT_U32, base, kc(LT_IT_U64, 8), k3, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em3(LT_IR_GLOAD,   LT_IT_U32, v, base, kc(LT_IT_U64, 8), LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em4(LT_IR_ATOMAND, LT_IT_U32, v, base, k0, k3, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em4(LT_IR_ATOMOR,  LT_IT_U32, v, base, k0, k3, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em4(LT_IR_ATOMXOR, LT_IT_U32, v, base, k0, k3, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em4(LT_IR_ATOMMIN, LT_IT_U32, v, base, k0, k3, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em4(LT_IR_ATOMMAX, LT_IT_U32, v, base, k0, k3, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em4(LT_IR_ATOMXCH, LT_IT_U32, v, base, k0, k3, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em5(LT_IR_ATOMCAS, LT_IT_U32, v, base, k4, k3, k3, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));

    /* Wave matmul / frag and 1-arg lane op (readexec) */
    ma = kc(LT_IT_U32, 0);
    mb = kc(LT_IT_U32, 0);
    mc = kc(LT_IT_F32, 0);
    md = lt_bval(&B);
    em1(LT_IR_READEXEC, LT_IT_U64, md, 0);
    if (lt_ir_mtxn > 0u)
        em4(LT_IR_MATMUL, LT_IT_F32, md, ma, mb, mc, LT_MMPACK(0, 0));
    if (lt_ir_fragn > 0u)
        em4(LT_IR_FRAG, LT_IT_F32, md, ma, mb, mc, LT_MMPACK(0, 0));

    /* Divergent BRC & BRCU across lanes so lane 0 parks at later sync ops while lanes 1..63 hit mpc */
    {
        int32_t l_mid = lt_bget(&B, "mid", 3u);
        em2(LT_IR_BRC,  LT_IT_NONE, p0, l_mid, 0);
        em0(LT_IR_BAR,  LT_IT_NONE, 0);
        em1(LT_IR_READEXEC, LT_IT_U64, md, 0);
        (void)lt_bmark(&B, "mid", 3u);
        em0(LT_IR_BAR,  LT_IT_NONE, 0);
        em1(LT_IR_READEXEC, LT_IT_U64, md, 0);
    }
    em2(LT_IR_BRC,  LT_IT_NONE, p0, l1, 0);
    em2(LT_IR_BRCU, LT_IT_NONE, pz, l1, 0);
    em0(LT_IR_BAR,  LT_IT_NONE, 0);
    em1(LT_IR_READEXEC, LT_IT_U64, md, 0);
    em1(LT_IR_BR,   LT_IT_NONE, l2, 0);

    (void)lt_bmark(&B, "tkn", 3u);
    em0(LT_IR_RET, LT_IT_NONE, 0); /* top-level RET with cdep == 0 retires lane */

    (void)lt_bmark(&B, "fin", 3u);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);

    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    /* Query before launch when slab == 0 */
    CHEQ(lt_ivval(&VM, &LN, 0u, 0), 0u);
    CHEQ(lt_ivmsk(&VM, &LN, 0u), 0u);

    LN.lsz[0] = 64u;
    LN.arg[0] = (uint64_t)(uintptr_t)buf;
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    CHEQ(lt_ivval(&VM, &LN, 0u, 9999), 0u);
    PASS();
}
TH_REG("ivm", 10, "all atomics, inactive predication, brc/brcu, matmul, and masks", ivm10)

/* ---- 11. Exhaustive chkop/prep/fence/sync1 edge cases ---- */

/*
 * ivm11 — verify ceiling checks, sync1 debugger stops, and fence boundaries.
 */
static void
ivm11(void)
{
    uint32_t buf[4] = { 1u, 2u, 3u, 4u };
    int32_t  v0, v1, k0;

    /* Block ceiling checks: nval > LT_MAX_BVAL and nlbl > LT_MAX_BLBL */
    lt_bini(&B);
    B.nval = LT_MAX_BVAL + 1u;
    CHEQ(lt_ivini(&VM, &B), LT_EFULL);

    lt_bini(&B);
    B.nlbl = LT_MAX_BLBL + 1u;
    CHEQ(lt_ivini(&VM, &B), LT_EFULL);

    /* Unresolved label fails lt_bfix; undefined SSA slot fails lt_bdef */
    lt_bini(&B);
    v0 = lt_bget(&B, "unres", 5u);
    em1(LT_IR_BR, LT_IT_NONE, v0, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EHOLE);

    lt_bini(&B);
    B.nval = 2u;
    em2(LT_IR_MOV, LT_IT_U32, 0, 1, 0);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EHOLE);

    /* ARG with non-const slot & out-of-range arg index */
    lt_bini(&B);
    v0 = lt_bval(&B);
    v1 = lt_bval(&B);
    em1(LT_IR_SREG, LT_IT_U32, v0, LT_SR_LID_X);
    em2(LT_IR_ARG,  LT_IT_U64, v1, v0, 0);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EHOLE);

    lt_bini(&B);
    k0 = kc(LT_IT_I32, -1);
    v1 = lt_bval(&B);
    em2(LT_IR_ARG, LT_IT_U64, v1, k0, 0);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EHOLE);

    lt_bini(&B);
    k0 = kc(LT_IT_I32, (int64_t)LT_MAX_KARG);
    v1 = lt_bval(&B);
    em2(LT_IR_ARG, LT_IT_U64, v1, k0, 0);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EHOLE);

    /* SREG LT_SR_LANE with wave == 0, and lane op with wave > 64 / non-pow2 */
    lt_bini(&B);
    v0 = lt_bval(&B);
    em1(LT_IR_SREG, LT_IT_U32, v0, LT_SR_LANE);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EHOLE);

    lt_bini(&B);
    B.wave = 128u;
    v0 = lt_bval(&B);
    em1(LT_IR_READEXEC, LT_IT_U64, v0, 0);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EHOLE);

    lt_bini(&B);
    B.wave = 48u;
    v0 = lt_bval(&B);
    em1(LT_IR_READEXEC, LT_IT_U64, v0, 0);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EHOLE);

    /* PUSHEXEC nesting depth overflow (> LT_MAX_IDEP) */
    lt_bini(&B);
    for (uint32_t i = 0u; i <= LT_MAX_IDEP; i++) em0(LT_IR_PUSHEXEC, LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_EBAD);

    /* Launch ceiling checks: ln > LT_MAX_ILAN and slab overflow */
    lt_bini(&B);
    B.wave = 4u;
    B.gmem = 16u;
    B.smem = 16u;
    k0 = kc(LT_IT_U64, 0);
    v0 = lt_bval(&B);
    v1 = lt_bval(&B);
    em2(LT_IR_ARG,      LT_IT_U64, v0, k0, 0);
    em1(LT_IR_READEXEC, LT_IT_U64, v1, 0);
    em3(LT_IR_SSTORE,   LT_IT_U32, k0, k0, k0, LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    em4(LT_IR_ATOMADD,  LT_IT_U32, v1, v0, k0, k0, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em3(LT_IR_STORE,    LT_IT_U64, v0, k0, k0, LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    em0(LT_IR_EXIT,     LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_OK);

    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = LT_MAX_ILAN + 1u;
    CHEQ(lt_ivrun(&VM, &LN), LT_EFULL);

    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = 4u;
    LN.dsh    = LT_MAX_ISLB;
    CHEQ(lt_ivrun(&VM, &LN), LT_EFULL);

    /* Debugger budget stops inside sync1 (lane op & sstore) + gmem fence + NULL/straddle fences */
    lt_dbarm(1);
    lt_dbfnc(0u, (uint64_t)(uintptr_t)buf, (uint64_t)(uintptr_t)buf + sizeof buf);

    /* Budget stop inside wlane sync1 */
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = 2u;
    LN.arg[0] = (uint64_t)(uintptr_t)buf;
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    lt_dbbud(4);
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);

    /* Budget stop inside sstore sync1 */
    lt_dbbud(6);
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);

    /* NULL pointer access caught by ad == 0 */
    lt_dbbud(100);
    LN.arg[0] = 0u;
    CHEQ(lt_ivrun(&VM, &LN), LT_EBAD);

    /* Access below fence (ad < flo) */
    lt_dbbud(100);
    LN.arg[0] = (uint64_t)(uintptr_t)buf - 16u;
    CHEQ(lt_ivrun(&VM, &LN), LT_EBAD);

    /* Straddling end of fence (ad <= fhi but fhi - ad < nb on 8-byte store) */
    lt_dbbud(100);
    LN.arg[0] = (uint64_t)(uintptr_t)buf + sizeof buf - 4u;
    CHEQ(lt_ivrun(&VM, &LN), LT_EBAD);

    /* SSTORE out-of-bounds fence stop inside sync1, gmem == 0 with armed debugger,
       unhit debugger completion, and 65-lane lt_ivmsk with retired + inactive lanes */
    lt_bini(&B);
    B.smem = 16u;
    k0 = kc(LT_IT_U64, 1u << 24);
    em3(LT_IR_SSTORE, LT_IT_U32, k0, k0, kc(LT_IT_U32, 1), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    em0(LT_IR_EXIT,   LT_IT_NONE, 0);
    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = 2u;
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    lt_dbbud(100);
    CHEQ(lt_ivrun(&VM, &LN), LT_EBAD);

    lt_bini(&B);
    {
        int32_t lid = lt_bval(&B), p0 = lt_bval(&B), p1 = lt_bval(&B), lr = lt_bget(&B, "ret0", 4u);
        em1(LT_IR_SREG, LT_IT_U64, lid, LT_SR_LID_X);
        em3(LT_IR_CMP,  LT_IT_U64, p0, lid, kc(LT_IT_U64, 0), LT_CM_EQ);
        em3(LT_IR_CMP,  LT_IT_U64, p1, lid, kc(LT_IT_U64, 1), LT_CM_NE);
        em2(LT_IR_BRC,  LT_IT_NONE, p0, lr, 0);
        em0(LT_IR_PUSHEXEC, LT_IT_NONE, 0);
        em1(LT_IR_ANDEXEC,  LT_IT_PRED, p1, 0);
        em0(LT_IR_BAR,      LT_IT_NONE, 0);
        em0(LT_IR_POPEXEC,  LT_IT_NONE, 0);
        (void)lt_bmark(&B, "ret0", 4u);
        em0(LT_IR_EXIT, LT_IT_NONE, 0);
    }
    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = 65u;
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    lt_dbbud(10000);
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    /* Pause right at BAR so lane 0 is done, lane 1 has exec==0, lanes 2..64 have exec==1 */
    lt_dbbud(65 * 7 + 1);
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    CHECK((lt_ivmsk(&VM, &LN, 0u) & 3ull) == 0u);
    CHECK((lt_ivmsk(&VM, &LN, 0u) & 4ull) != 0u);

    lt_dbarm(0);
    PASS();
}
TH_REG("ivm", 11, "ceiling checks, sync1 debugger stops, and fence boundaries", ivm11)

static void
ivm12(void)
{
    uint64_t whole, step;

    whole = run_tri("tests/kernels/tri_vadd.hsaco", LT_ISA_GCN);
    STEPV = 1;
    step  = run_tri("tests/kernels/tri_vadd.hsaco", LT_ISA_GCN);
    STEPV = 0;

    CHNE(whole, 0u);
    CHEQ(step, whole);
    CHECK(NSTP > 1u);
    printf("  %u steps\n", NSTP);
    PASS();
}
TH_REG("ivm", 12, "stepping one guest instruction at a time ends where a whole run ends", ivm12)

static void
ivm13(void)
{
    int32_t x, y, z, r;

    lt_bini(&B);
    x = kc(LT_IT_F32, 0x1A000001);
    y = kc(LT_IT_F32, 0x19FFFFFE);
    z = kc(LT_IT_F32, 0x00400001);
    r = lt_bval(&B);
    em4(LT_IR_FMA, LT_IT_F32, r, x, y, z, LT_RM_RNE);
    em0(LT_IR_EXIT, LT_IT_NONE, 0);

    CHEQ(lt_ivini(&VM, &B), LT_OK);
    memset(&LN, 0, sizeof LN);
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    CHEQ(lt_ivval(&VM, &LN, 0u, r), 0x00400001ull);
    PASS();
}
TH_REG("ivm", 13, "an f32 fma that lands just under a tie between two subnormals rounds once", ivm13)
