/*
 * tmtx.c — one block, every back end.
 *
 * The claim is that a host back end sees Lingua and nothing else. This
 * drives the same blocks through every one of them, asserts the four
 * that are complete, and tests/mtx.want records what each accepted.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_x86.h"
#include "lt_sve.h"
#include "lt_rv.h"
#include "lt_amd.h"
#include "lt_spv.h"
#include "lt_nv.h"
#include "lt_gcn.h"
#include "lt_ptx.h"
#include "lt_why.h"
#include "lt_lane.h"
#include <string.h>
#include <math.h>

#define MB_X86  0u
#define MB_A64  1u
#define MB_AMD  2u
#define MB_SPV  3u
#define MB_NV   4u
#define MB_RV   5u
#define MB_N    6u
#define MB_DONE 4u

#define MK_VADD 0u
#define MK_CBR  1u
#define MK_SHM  2u
#define MK_ATOM 3u
#define MK_MATH 4u
#define MK_N    5u

static lt_blk_t  B;
static lt_xmod_t X;
static lt_smod_t SM;
static lt_rmod_t RM;
static lt_amod_t AM;
static lt_kmod_t KM;
static lt_nmod_t NM;
static lt_img_t  IM;
static lt_lnch_t LN;

static const uint32_t LSZ[3] = { 8u, 1u, 1u };

static int32_t IA[8], IB[8], IO[8], IC[2];
static float   FA[8], FO[8];

/* ---- Building ---- */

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

static int32_t fkon(lt_blk_t *b, float v)
{
    union { float f; uint32_t u; } c;

    c.f = v;
    return kon(b, (int64_t)c.u, LT_IT_F32);
}

static void put(lt_blk_t *b, int32_t p, int32_t o, int32_t v, lt_itype_t t)
{
    int32_t st[3];

    st[0] = p; st[1] = o; st[2] = v;
    (void)lt_bemit(b, LT_IR_STORE, t, st, 3u, 0, 0u);
}

/* ---- The five blocks ---- */

static void mkvadd(lt_blk_t *b)
{
    lt_bini(b);
    int32_t pa = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t pb = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 1, LT_IT_U32), 0);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 2, LT_IT_U32), 0);
    int32_t i  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t of = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));
    int32_t x  = bin(b, LT_IR_LOAD, LT_IT_I32, pa, of);
    int32_t y  = bin(b, LT_IR_LOAD, LT_IT_I32, pb, of);

    put(b, po, of, bin(b, LT_IR_IADD, LT_IT_I32, x, y), LT_IT_I32);
}

static void mkcbr(lt_blk_t *b)
{
    int32_t br[2];

    lt_bini(b);
    int32_t pa = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 2, LT_IT_U32), 0);
    int32_t i  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t of = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));
    int32_t x  = bin(b, LT_IR_LOAD, LT_IT_I32, pa, of);
    int32_t c  = bin(b, LT_IR_CMP, LT_IT_I32, x, kon(b, 3, LT_IT_I32));
    int32_t hi = lt_bget(b, "$hi", 3u);
    int32_t en = lt_bget(b, "$en", 3u);

    b->ins[b->nins - 1u].imm = (int64_t)LT_CM_LT;
    br[0] = c; br[1] = hi;
    (void)lt_bemit(b, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    put(b, po, of, kon(b, 70, LT_IT_I32), LT_IT_I32);
    (void)lt_bemit(b, LT_IR_BR, LT_IT_NONE, &en, 1u, 0, 0u);
    (void)lt_bmark(b, "$hi", 3u);
    put(b, po, of, kon(b, 7, LT_IT_I32), LT_IT_I32);
    (void)lt_bmark(b, "$en", 3u);
}

static void mkshm(lt_blk_t *b)
{
    int32_t st[3];

    lt_bini(b);
    int32_t pa = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 2, LT_IT_U32), 0);
    int32_t i  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t of = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));
    int32_t v  = bin(b, LT_IR_LOAD, LT_IT_I32, pa, of);
    int32_t z  = kon(b, 0, LT_IT_U64);

    st[0] = z; st[1] = of; st[2] = v;
    (void)lt_bemit(b, LT_IR_SSTORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(b, LT_IR_BAR, LT_IT_NONE, NULL, 0u, 0, 0u);

    int32_t j  = bin(b, LT_IR_IADD, LT_IT_U64, i, kon(b, 1, LT_IT_U64));
    int32_t m  = bin(b, LT_IR_BAND, LT_IT_U64, j, kon(b, 7, LT_IT_U64));
    int32_t o2 = bin(b, LT_IR_IMUL, LT_IT_U64, m, kon(b, 4, LT_IT_U64));

    put(b, po, of, bin(b, LT_IR_SLOAD, LT_IT_I32, z, o2), LT_IT_I32);
    (void)lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    b->smem = 32u;
}

static void mkatom(lt_blk_t *b)
{
    int32_t at[4];

    lt_bini(b);
    int32_t pc = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 3, LT_IT_U32), 0);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 2, LT_IT_U32), 0);
    int32_t i  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t of = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));

    at[1] = pc;
    at[2] = kon(b, 0, LT_IT_U64);
    at[3] = kon(b, 3, LT_IT_I32);
    at[0] = lt_bval(b);
    (void)lt_bemit(b, LT_IR_ATOMADD, LT_IT_I32, at, 4u, 0, 0u);
    put(b, po, of, at[0], LT_IT_I32);
}

static void mkmath(lt_blk_t *b)
{
    lt_bini(b);
    int32_t pa = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 2, LT_IT_U32), 0);
    int32_t i  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t of = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));
    int32_t v  = bin(b, LT_IR_LOAD, LT_IT_F32, pa, of);
    int32_t a  = bin(b, LT_IR_FMUL, LT_IT_F32, v, fkon(b, 3.0f));
    int32_t s  = bin(b, LT_IR_FADD, LT_IT_F32, a, fkon(b, 0.25f));
    int32_t n  = un(b, LT_IR_CVT, LT_IT_I32, s,
                    LT_CPACK(LT_RM_RNE, LT_IT_F32));
    int32_t m  = bin(b, LT_IR_IMUL, LT_IT_I32, n, kon(b, 2, LT_IT_I32));
    int32_t q  = bin(b, LT_IR_IDIV, LT_IT_I32, m, kon(b, 3, LT_IT_I32));
    int32_t r  = bin(b, LT_IR_IREM, LT_IT_I32, q, kon(b, 7, LT_IT_I32));
    int32_t u  = bin(b, LT_IR_IMAX, LT_IT_I32, r, kon(b, 0, LT_IT_I32));
    int32_t w  = bin(b, LT_IR_IMIN, LT_IT_I32, u, kon(b, 5, LT_IT_I32));
    int32_t z  = un(b, LT_IR_CVT, LT_IT_F32, w,
                    LT_CPACK(LT_RM_RNE, LT_IT_I32));
    int32_t c  = un(b, LT_IR_FSQRT, LT_IT_F32, s, 0);
    int32_t d  = un(b, LT_IR_FRCP, LT_IT_F32, c, 0);
    int32_t e  = un(b, LT_IR_FABS, LT_IT_F32, un(b, LT_IR_FNEG, LT_IT_F32, d, 0), 0);
    int32_t g  = bin(b, LT_IR_FMIN, LT_IT_F32, e, fkon(b, 0.5f));
    int32_t h  = bin(b, LT_IR_FMAX, LT_IT_F32, g, fkon(b, 0.05f));

    put(b, po, of, bin(b, LT_IR_FADD, LT_IT_F32, z, h), LT_IT_F32);
}

static void mkblk(lt_blk_t *b, uint32_t w)
{
    switch (w) {
    case MK_VADD: mkvadd(b); break;
    case MK_CBR:  mkcbr(b);  break;
    case MK_SHM:  mkshm(b);  break;
    case MK_ATOM: mkatom(b); break;
    default:      mkmath(b); break;
    }
}

/* ---- Driving every host ---- */

static void drive(const lt_blk_t *b, lt_res_t *r)
{
    lt_xini(&X);
    r[MB_X86] = lt_xemit(&X, b);
    lt_sini(&SM);
    r[MB_A64] = lt_semit(&SM, b);
    lt_aini(&AM, LT_G_GFX1100);
    r[MB_AMD] = lt_aemit(&AM, b);
    lt_kini(&KM);
    r[MB_SPV] = lt_kemit(&KM, b, LSZ);
    lt_nini(&NM, "mtx", 4u);
    r[MB_NV] = lt_nemit(&NM, b);
    lt_rini(&RM);
    r[MB_RV] = lt_remit(&RM, b);
}

static int known(uint32_t opc)
{
    for (uint32_t i = 0; i < lt_spv_opn; i++)
        if (lt_spv_ops[i].num == opc) return 1;
    return 0;
}

static int gknown(uint32_t in)
{
    for (uint32_t i = 0; i < lt_spv_gln; i++)
        if (lt_spv_glsl[i].num == in) return 1;
    return 0;
}

static int spvok(void)
{
    uint32_t at = 5u;

    if (KM.nerr != 0u || KM.nword <= 5u) return 0;
    if (KM.word[0] != 0x07230203u) return 0;
    while (at < KM.nword) {
        uint32_t wc  = KM.word[at] >> 16;
        uint32_t opc = KM.word[at] & 0xFFFFu;

        if (wc == 0u || at + wc > KM.nword) return 0;
        if (!known(opc)) { printf("  unknown opcode %u at %u\n", opc, at); return 0; }
        if (opc == LT_SO_EXTINST && !gknown(KM.word[at + 4u])) return 0;
        at += wc;
    }
    return at == KM.nword;
}

static int amdok(void)
{
    if (AM.nerr != 0u || AM.clen == 0u) return 0;
    if (lt_ahsa(&AM, "mtx") != LT_OK) return 0;
    if (lt_load(&IM, AM.obj, AM.olen) != LT_OK) return 0;
    if (IM.isa != LT_ISA_GCN) return 0;
    if (lt_gtgt(IM.eflags) != LT_G_GFX1100) return 0;
    return lt_sect(&IM, ".text") != NULL;
}

/* ---- Inputs and answers ---- */

static void pre(uint32_t w)
{
    for (int k = 0; k < 8; k++) {
        IA[k] = k;
        IB[k] = 100 * k;
        IO[k] = -1;
        FA[k] = (float)(k + 1);
        FO[k] = -1.0f;
    }
    IC[0] = 0;
    IC[1] = 0;

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)((w == MK_MATH) ? (void *)FA : (void *)IA);
    LN.arg[1] = (uint64_t)(uintptr_t)IB;
    LN.arg[2] = (uint64_t)(uintptr_t)((w == MK_MATH) ? (void *)FO : (void *)IO);
    LN.arg[3] = (uint64_t)(uintptr_t)IC;
    LN.lsz[0] = 8u;
    LN.gsz[0] = 1u;
}

static float mref(int k)
{
    float v = (float)(k + 1);
    float s = v * 3.0f + 0.25f;
    int   n = (int)s;
    int   q = (n * 2) / 3;
    int   r = q % 7;
    float h = 1.0f / sqrtf(s);

    if (r < 0) r = 0;
    if (r > 5) r = 5;
    if (h > 0.5f) h = 0.5f;
    if (h < 0.05f) h = 0.05f;
    return (float)r + h;
}

static int iwant(uint32_t w, int k)
{
    switch (w) {
    case MK_VADD: return 101 * k;
    case MK_CBR:  return (k < 3) ? 7 : 70;
    case MK_SHM:  return (k + 1) & 7;
    default:      return 3 * k;
    }
}

static int post(uint32_t w)
{
    int bad = 0;

    for (int k = 0; k < 8; k++) {
        if (w == MK_MATH) {
            float d = FO[k] - mref(k);

            if ((d < 0.0f ? -d : d) < 1e-5f) continue;
            printf("  lane %d: %g, wanted %g\n", k, (double)FO[k], (double)mref(k));
        } else {
            if (IO[k] == iwant(w, k)) continue;
            printf("  lane %d: %d, wanted %d\n", k, IO[k], iwant(w, k));
        }
        bad++;
    }
    if (w == MK_ATOM && IC[0] != 24) { printf("  cell %d\n", IC[0]); bad++; }
    return bad;
}

/* ---- One block through all four ---- */

#if defined(__x86_64__) || defined(_M_X64)
#define GO(r) CHEQI((r), LT_OK)
#else
#define GO(r) do { lt_res_t _r = (r); \
    if (_r == LT_EISA) SKIP("not an x86-64 host"); \
    CHEQI(_r, LT_OK); } while (0)
#endif

static void one(uint32_t w)
{
    lt_res_t r[MB_N];

    mkblk(&B, w);
    CHNE(B.nins, 0u);
    drive(&B, r);
    CHEQI(r[MB_X86], LT_OK);
    CHEQI(r[MB_A64], LT_OK);
    CHEQI(r[MB_AMD], LT_OK);
    CHEQI(r[MB_SPV], LT_OK);
    CHECK(spvok());
    CHECK(amdok());
    pre(w);
    GO(lt_xrun(&X, &LN));
    CHEQI(post(w), 0);
    PASS();
}

static void mtx01(void) { one(MK_VADD); }
TH_REG("mtx", 1, "a vector add through all four hosts", mtx01)

static void mtx02(void) { one(MK_CBR); }
TH_REG("mtx", 2, "a compare and a branch through all four hosts", mtx02)

static void mtx03(void) { one(MK_SHM); }
TH_REG("mtx", 3, "a barrier and shared memory through all four hosts", mtx03)

static void mtx04(void) { one(MK_ATOM); }
TH_REG("mtx", 4, "an atomic add through all four hosts", mtx04)

static void mtx05(void) { one(MK_MATH); }
TH_REG("mtx", 5, "float and integer maths through all four hosts", mtx05)

static void mtx13(void)
{
#if defined(__riscv)
    for (uint32_t w = 0; w < MK_N; w++) {
        mkblk(&B, w);
        lt_rini(&RM);
        CHEQI(lt_remit(&RM, &B), LT_OK);
        pre(w);
        CHEQI(lt_rrun(&RM, &LN), LT_OK);
        CHEQI(post(w), 0);
    }
    PASS();
#else
    SKIP("not an RV64 host");
#endif
}
TH_REG("mtx", 13, "every block runs on RV64 and answers the same", mtx13)

static void mtx06(void)
{
#if defined(__aarch64__)
    for (uint32_t w = 0; w < MK_N; w++) {
        mkblk(&B, w);
        lt_sini(&SM);
        CHEQI(lt_semit(&SM, &B), LT_OK);
        pre(w);
        CHEQI(lt_srun(&SM, &LN), LT_OK);
        CHEQI(post(w), 0);
    }
    PASS();
#else
    SKIP("not an aarch64 host");
#endif
}
TH_REG("mtx", 6, "every block runs on aarch64 and answers the same", mtx06)

/* ---- The refusal matrix ---- */

static const uint8_t MTY[LT_IR_COUNT] = {
    [LT_IR_CONST]    = LT_IT_U32,  [LT_IR_SREG]     = LT_IT_U32,
    [LT_IR_ARG]      = LT_IT_U64,
    [LT_IR_IADD]     = LT_IT_I32,  [LT_IR_ISUB]     = LT_IT_I32,
    [LT_IR_IMUL]     = LT_IT_I32,  [LT_IR_IMULH]    = LT_IT_I32,
    [LT_IR_IDIV]     = LT_IT_I32,  [LT_IR_IREM]     = LT_IT_I32,
    [LT_IR_INEG]     = LT_IT_I32,  [LT_IR_IMIN]     = LT_IT_I32,
    [LT_IR_IMAX]     = LT_IT_I32,
    [LT_IR_FADD]     = LT_IT_F32,  [LT_IR_FSUB]     = LT_IT_F32,
    [LT_IR_FMUL]     = LT_IT_F32,  [LT_IR_FDIV]     = LT_IT_F32,
    [LT_IR_FMA]      = LT_IT_F32,  [LT_IR_FNEG]     = LT_IT_F32,
    [LT_IR_FABS]     = LT_IT_F32,  [LT_IR_FMIN]     = LT_IT_F32,
    [LT_IR_FMAX]     = LT_IT_F32,  [LT_IR_FSQRT]    = LT_IT_F32,
    [LT_IR_FMINNUM]  = LT_IT_F32,  [LT_IR_FMAXNUM]  = LT_IT_F32,
    [LT_IR_FRCP]     = LT_IT_F32,  [LT_IR_FLOG2]    = LT_IT_F32,
    [LT_IR_FEXP2]    = LT_IT_F32,  [LT_IR_FSIN]     = LT_IT_F32,
    [LT_IR_FCOS]     = LT_IT_F32,  [LT_IR_FTANH]    = LT_IT_F32,
    [LT_IR_FFLOOR]   = LT_IT_F32,
    [LT_IR_FCEIL]    = LT_IT_F32,  [LT_IR_FROUND]   = LT_IT_F32,
    [LT_IR_FTRUNC]   = LT_IT_F32,  [LT_IR_FFTZ]     = LT_IT_F32,
    [LT_IR_FLDEXP]   = LT_IT_F32,  [LT_IR_FFREXPM]  = LT_IT_F32,
    [LT_IR_FSAT]     = LT_IT_F32,
    [LT_IR_FFREXPE]  = LT_IT_F32,
    [LT_IR_BAND]     = LT_IT_B32,  [LT_IR_BOR]      = LT_IT_B32,
    [LT_IR_BXOR]     = LT_IT_B32,  [LT_IR_BNOT]     = LT_IT_B32,
    [LT_IR_BSHL]     = LT_IT_B32,  [LT_IR_BSHR]     = LT_IT_B32,
    [LT_IR_BSAR]     = LT_IT_B32,  [LT_IR_BPOPC]    = LT_IT_B32,
    [LT_IR_BCLZ]     = LT_IT_B32,  [LT_IR_BBREV]    = LT_IT_B32,
    [LT_IR_BPERM]    = LT_IT_B32,
    [LT_IR_MOV]      = LT_IT_B32,  [LT_IR_CVT]      = LT_IT_F32,
    [LT_IR_CMP]      = LT_IT_I32,  [LT_IR_SEL]      = LT_IT_I32,
    [LT_IR_FCLASS]   = LT_IT_F32,
    [LT_IR_LOAD]     = LT_IT_I32,  [LT_IR_STORE]    = LT_IT_I32,
    [LT_IR_SLOAD]    = LT_IT_I32,  [LT_IR_SSTORE]   = LT_IT_I32,
    [LT_IR_LLOAD]    = LT_IT_I32,  [LT_IR_LSTORE]   = LT_IT_I32,
    [LT_IR_GLOAD]    = LT_IT_I32,  [LT_IR_GSTORE]   = LT_IT_I32,
    [LT_IR_ATOMADD]  = LT_IT_I32,  [LT_IR_ATOMAND]  = LT_IT_I32,
    [LT_IR_ATOMOR]   = LT_IT_I32,  [LT_IR_ATOMXOR]  = LT_IT_I32,
    [LT_IR_ATOMMIN]  = LT_IT_I32,  [LT_IR_ATOMMAX]  = LT_IT_I32,
    [LT_IR_ATOMXCH]  = LT_IT_I32,  [LT_IR_ATOMCAS]  = LT_IT_I32,
    [LT_IR_BRC]      = LT_IT_PRED, [LT_IR_BRCU]     = LT_IT_PRED,
    [LT_IR_ANDEXEC]  = LT_IT_PRED,
    [LT_IR_READEXEC] = LT_IT_U32,
    [LT_IR_WAIT]     = LT_IT_U32,
    [LT_IR_BALLOT]   = LT_IT_U32,  [LT_IR_VANY]     = LT_IT_PRED,
    [LT_IR_VALL]     = LT_IT_PRED, [LT_IR_SHUFFLE]  = LT_IT_U32,
    [LT_IR_GANY]     = LT_IT_PRED, [LT_IR_GALL]     = LT_IT_PRED,
    [LT_IR_GPOPC]    = LT_IT_U32,
    [LT_IR_READLANE] = LT_IT_U32, [LT_IR_READFRST] = LT_IT_U32,
    [LT_IR_REDADD]   = LT_IT_U32,  [LT_IR_REDAND]   = LT_IT_B32,
    [LT_IR_REDOR]    = LT_IT_B32,  [LT_IR_REDXOR]   = LT_IT_B32,
    [LT_IR_REDMIN]   = LT_IT_I32,  [LT_IR_REDMAX]   = LT_IT_I32,
    [LT_IR_MATMUL]   = LT_IT_F32,  [LT_IR_LPERM]    = LT_IT_U32,
    [LT_IR_SHFLOWN]  = LT_IT_U32,   [LT_IR_FRAG]     = LT_IT_F32
};

typedef struct {
    const char *tag;
    uint8_t     op;
    uint8_t     ty;
    uint8_t     md;
} mvar_t;

static const mvar_t MVAR[] = {
    { "cmp.f32.eq",   LT_IR_CMP,    LT_IT_F32,  LT_CM_EQ  },
    { "cmp.f32.ne",   LT_IR_CMP,    LT_IT_F32,  LT_CM_NE  },
    { "cmp.f32.lt",   LT_IR_CMP,    LT_IT_F32,  LT_CM_LT  },
    { "cmp.f32.le",   LT_IR_CMP,    LT_IT_F32,  LT_CM_LE  },
    { "cmp.f32.gt",   LT_IR_CMP,    LT_IT_F32,  LT_CM_GT  },
    { "cmp.f32.ge",   LT_IR_CMP,    LT_IT_F32,  LT_CM_GE  },
    { "cmp.f32.equ",  LT_IR_CMP,    LT_IT_F32,  LT_CM_EQU },
    { "cmp.f32.neu",  LT_IR_CMP,    LT_IT_F32,  LT_CM_NEU },
    { "cmp.f32.ltu",  LT_IR_CMP,    LT_IT_F32,  LT_CM_LTU },
    { "cmp.f32.leu",  LT_IR_CMP,    LT_IT_F32,  LT_CM_LEU },
    { "cmp.f32.gtu",  LT_IR_CMP,    LT_IT_F32,  LT_CM_GTU },
    { "cmp.f32.geu",  LT_IR_CMP,    LT_IT_F32,  LT_CM_GEU },
    { "cmp.f32.num",  LT_IR_CMP,    LT_IT_F32,  LT_CM_NUM },
    { "cmp.f32.nan",  LT_IR_CMP,    LT_IT_F32,  LT_CM_NAN },
    { "cmp.f64.lt",   LT_IR_CMP,    LT_IT_F64,  LT_CM_LT  },
    { "cmp.f64.ltu",  LT_IR_CMP,    LT_IT_F64,  LT_CM_LTU },
    { "cmp.f16.lt",   LT_IR_CMP,    LT_IT_F16,  LT_CM_LT  },
    { "iadd.i64",     LT_IR_IADD,   LT_IT_I64,  0 },
    { "imul.i64",     LT_IR_IMUL,   LT_IT_I64,  0 },
    { "imulh.i64",    LT_IR_IMULH,  LT_IT_I64,  0 },
    { "idiv.i64",     LT_IR_IDIV,   LT_IT_I64,  0 },
    { "irem.i64",     LT_IR_IREM,   LT_IT_I64,  0 },
    { "imin.i64",     LT_IR_IMIN,   LT_IT_I64,  0 },
    { "imax.i64",     LT_IR_IMAX,   LT_IT_I64,  0 },
    { "band.b64",     LT_IR_BAND,   LT_IT_B64,  0 },
    { "bshl.b64",     LT_IR_BSHL,   LT_IT_B64,  0 },
    { "bpopc.b64",    LT_IR_BPOPC,  LT_IT_B64,  0 },
    { "bclz.b64",     LT_IR_BCLZ,   LT_IT_B64,  0 },
    { "bbrev.b64",    LT_IR_BBREV,  LT_IT_B64,  0 },
    { "fadd.f64",     LT_IR_FADD,   LT_IT_F64,  0 },
    { "fdiv.f64",     LT_IR_FDIV,   LT_IT_F64,  0 },
    { "fsqrt.f64",    LT_IR_FSQRT,  LT_IT_F64,  0 },
    { "flog2.f64",    LT_IR_FLOG2,  LT_IT_F64,  0 },
    { "ftanh.f64",    LT_IR_FTANH,  LT_IT_F64,  0 },
    { "fadd.f16",     LT_IR_FADD,   LT_IT_F16,  0 },
    { "fadd.bf16",    LT_IR_FADD,   LT_IT_BF16, 0 },
    { "cvt.u64.u32",  LT_IR_CVT,    LT_IT_U64,  LT_IT_U32 },
    { "cvt.u64.f32",  LT_IR_CVT,    LT_IT_U64,  LT_IT_F32 },
    { "cvt.i64.f32",  LT_IR_CVT,    LT_IT_I64,  LT_IT_F32 },
    { "cvt.u64.f64",  LT_IR_CVT,    LT_IT_U64,  LT_IT_F64 },
    { "cvt.i64.f64",  LT_IR_CVT,    LT_IT_I64,  LT_IT_F64 },
    { "cvt.u16.u32",  LT_IR_CVT,    LT_IT_U16,  LT_IT_U32 },
    { "cvt.f16",      LT_IR_CVT,    LT_IT_F16,  0 },
    { "cvt.f16.f64",  LT_IR_CVT,    LT_IT_F16,  LT_IT_F64 },
    { "cvt.f16.f32",  LT_IR_CVT,    LT_IT_F16,  LT_IT_F32 },
    { "cvt.f32.f16",  LT_IR_CVT,    LT_IT_F32,  LT_IT_F16 },
    { "cvt.bf16.i32", LT_IR_CVT,    LT_IT_BF16, LT_IT_I32 },
    { "cvt.bf16.f32", LT_IR_CVT,    LT_IT_BF16, LT_IT_F32 },
    { "fma.f16",      LT_IR_FMA,    LT_IT_F16,  0 },
    { "fma.bf16",     LT_IR_FMA,    LT_IT_BF16, 0 },
    { "fsqrt.f16",    LT_IR_FSQRT,  LT_IT_F16,  0 },
    { "cmp.bf16.lt",  LT_IR_CMP,    LT_IT_BF16, LT_CM_LT },
    { "load.b64",     LT_IR_LOAD,   LT_IT_B64,  0 },
    { "sload.b64",    LT_IR_SLOAD,  LT_IT_B64,  0 },
    { "sstore.b64",   LT_IR_SSTORE, LT_IT_B64,  0 },
    { "lload.b64",    LT_IR_LLOAD,  LT_IT_B64,  0 },
    { "lstore.b64",   LT_IR_LSTORE, LT_IT_B64,  0 },
    { "iadd.f32",     LT_IR_IADD,   LT_IT_F32,  0 },
    { "fadd.i32",     LT_IR_FADD,   LT_IT_I32,  0 },
    { "band.f32",     LT_IR_BAND,   LT_IT_F32,  0 },
    { "sreg.lmem",    LT_IR_SREG,   LT_IT_U64,  LT_SR_LMEM  },
    { "sreg.stack",   LT_IR_SREG,   LT_IT_U32,  LT_SR_STACK },
    { "sreg.gmem",    LT_IR_SREG,   LT_IT_U64,  LT_SR_GMEM  },
    { "redadd.i8",    LT_IR_REDADD, LT_IT_I8,   0 },
    { "redadd.u64",   LT_IR_REDADD, LT_IT_U64,  0 },
    { "redmax.u32",   LT_IR_REDMAX, LT_IT_U32,  0 },
    { "redand.b64",   LT_IR_REDAND, LT_IT_B64,  0 },
    { "redadd.f32",   LT_IR_REDADD, LT_IT_F32,  0 },
    { "redxor.u32",   LT_IR_REDXOR, LT_IT_U32,  0 },
    { "frag.i16816s", LT_IR_FRAG,   LT_IT_I32,  LT_FG_NV_I16816S },
    { "frag.i16832s", LT_IR_FRAG,   LT_IT_I32,  LT_FG_NV_I16832S },
    { "frag.h16816h", LT_IR_FRAG,   LT_IT_F16,  LT_FG_NV_H16816H },
    { "frag.h16816bf", LT_IR_FRAG,  LT_IT_F32,  LT_FG_NV_H16816BF },
    { "frag.h16816bh", LT_IR_FRAG,  LT_IT_F16,  LT_FG_NV_H16816BH }
};

#define MVARN ((uint32_t)(sizeof MVAR / sizeof MVAR[0]))

static void mkmisc(lt_blk_t *b, uint32_t op, lt_itype_t ty, uint32_t md)
{
    int32_t a[2];

    if (op == LT_IR_NOP) { (void)lt_bemit(b, op, ty, NULL, 0u, 0, 0u); return; }
    if (op == LT_IR_ARG) {
        a[1] = kon(b, 0, LT_IT_U32);
        a[0] = lt_bval(b);
        (void)lt_bemit(b, op, ty, a, 2u, 0, 0u);
        return;
    }
    a[0] = lt_bval(b);
    (void)lt_bemit(b, op, ty, a, 1u,
                   (op == LT_IR_SREG) ? (int64_t)md : 7, 0u);
}

static void mkval(lt_blk_t *b, uint32_t op, lt_itype_t ty, uint32_t md)
{
    uint32_t   na  = lt_ir_ops[op].arity;
    lt_itype_t sty = ty;
    int64_t    im  = (op == LT_IR_CMP) ? (int64_t)md : 0;

    if (op == LT_IR_CVT) {
        sty = (md != 0u) ? (lt_itype_t)md
            : ((ty == LT_IT_I32) ? LT_IT_F32 : LT_IT_I32);
        im  = LT_CPACK(LT_RM_RNE, sty);
    }
    int32_t    a[LT_MAX_LARG];

    for (uint32_t k = 1u; k < na; k++) a[k] = kon(b, 1, sty);
    if (op == LT_IR_SEL) a[3] = kon(b, 1, LT_IT_PRED);
    a[0] = lt_bval(b);
    (void)lt_bemit(b, op, ty, a, na, im, 0u);
}

static void mkmem(lt_blk_t *b, uint32_t op, lt_itype_t ty)
{
    uint32_t na = lt_ir_ops[op].arity;
    int      sh = (op == LT_IR_SLOAD || op == LT_IR_SSTORE);
    int      lm = (op == LT_IR_LLOAD || op == LT_IR_LSTORE);
    int32_t  a[LT_MAX_LARG];
    int32_t  base, off;

    base = (sh || lm) ? kon(b, 0, LT_IT_U64)
                      : un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    off  = kon(b, 0, LT_IT_U64);
    if (sh) b->smem = 64u;
    if (lm) b->lmem = 64u;

    if ((lt_ir_ops[op].flags & LT_IF_SINK) != 0u) {
        a[0] = base; a[1] = off; a[2] = kon(b, 1, ty);
        (void)lt_bemit(b, op, ty, a, na, 0, 0u);
        return;
    }
    a[1] = base;
    a[2] = off;
    for (uint32_t k = 3u; k < na; k++) a[k] = kon(b, 1, ty);
    a[0] = lt_bval(b);
    (void)lt_bemit(b, op, ty, a, na, 0, 0u);
}

static void mkctrl(lt_blk_t *b, uint32_t op, lt_itype_t ty)
{
    int32_t a[2], l;

    if (op == LT_IR_BR || op == LT_IR_CALL || op == LT_IR_BRC
        || op == LT_IR_BRCU || op == LT_IR_BRX) {
        uint32_t na = lt_ir_ops[op].arity;

        l = lt_bget(b, "$e", 2u);
        a[0] = (na == 2u) ? kon(b, 1, LT_IT_PRED) : l;
        a[na - 1u] = l;
        (void)lt_bemit(b, op, ty, a, na, 0, 0u);
        (void)lt_bmark(b, "$e", 2u);
        return;
    }
    if (op == LT_IR_POPEXEC || op == LT_IR_ANDEXEC || op == LT_IR_ELSEEXEC)
        (void)lt_bemit(b, LT_IR_PUSHEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    if (op == LT_IR_ANDEXEC || op == LT_IR_ELSEEXEC) {
        uint32_t na = lt_ir_ops[op].arity;

        if (na != 0u) a[0] = kon(b, 1, LT_IT_PRED);
        (void)lt_bemit(b, op, ty, a, na, 0, 0u);
        (void)lt_bemit(b, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
        return;
    }
    if (op == LT_IR_WAIT) {
        a[0] = kon(b, 0, LT_IT_U32);
        (void)lt_bemit(b, op, ty, a, 1u, 0, 0u);
        return;
    }
    (void)lt_bemit(b, op, ty, NULL, 0u, 0, 0u);
}

static void mklane(lt_blk_t *b, uint32_t op, lt_itype_t ty, uint32_t md)
{
    uint32_t   na  = lt_ir_ops[op].arity;
    lt_itype_t sty = (op == LT_IR_BALLOT || op == LT_IR_VANY
                      || op == LT_IR_VALL || op == LT_IR_GANY
                      || op == LT_IR_GALL || op == LT_IR_GPOPC)
                   ? LT_IT_PRED : ty;
    int32_t    a[LT_MAX_LARG];

    a[1] = kon(b, 1, sty);
    if (na > 2u) a[2] = kon(b, 0, LT_IT_U32);
    if (op == LT_IR_MATMUL) {
        a[1] = kon(b, 1, LT_IT_B64);
        a[2] = kon(b, 1, LT_IT_B64);
        a[3] = kon(b, 0, ty);
    }
    if (op == LT_IR_FRAG) {
        a[1] = kon(b, 1, LT_IT_B32);
        a[2] = kon(b, 1, LT_IT_B32);
        a[3] = kon(b, 0, ty);
    }
    a[0] = lt_bval(b);
    (void)lt_bemit(b, op, ty, a, na,
                   (op == LT_IR_MATMUL) ? LT_MMPACK(LT_MX_M16N16K16F16, 0)
                   : (op == LT_IR_FRAG) ? LT_MMPACK(md, 0) : 0,
                   0u);
}

static void mkop(lt_blk_t *b, uint32_t op, lt_itype_t ty, uint32_t md)
{
    lt_bini(b);
    b->wave = 32u;
    switch (lt_ir_ops[op].cls) {
    case LT_IC_MISC:  mkmisc(b, op, ty, md); break;
    case LT_IC_MEM:
    case LT_IC_ATOM:  mkmem(b, op, ty);  break;
    case LT_IC_CTRL:
    case LT_IC_SYNC:
    case LT_IC_EXEC:  mkctrl(b, op, ty); break;
    case LT_IC_LANE:  mklane(b, op, ty, md); break;
    case LT_IC_ARITH:
    case LT_IC_BIT:
    case LT_IC_MOVE:
    case LT_IC_CVT:
    case LT_IC_CMP:
    case LT_IC_SEL:   mkval(b, op, ty, md); break;
    case LT_IC_COUNT:
    default:          break;
    }
}

/* ---- The matrix against tests/mtx.want ---- */

static char WANT[16384];
static char GOT[16384];
static char *WL[LT_IR_COUNT + MVARN + 2u];
static char *GL[LT_IR_COUNT + MVARN + 2u];

static const char *rnm(lt_res_t r)
{
    switch (r) {
    case LT_OK:     return "ok";
    case LT_EBAD:   return "bad";
    case LT_ETRUNC: return "trunc";
    case LT_EFULL:  return "full";
    case LT_EISA:   return "isa";
    case LT_EHOLE:  return "hole";
    default:        return "?";
    }
}

static uint32_t slurp(const char *path, char *dst, uint32_t max)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) return 0u;
    n = fread(dst, 1u, max - 1u, f);
    (void)fclose(f);
    dst[n] = '\0';
    return (uint32_t)n;
}

static uint32_t addrow(char *out, uint32_t n, uint32_t max, const char *tag)
{
    lt_res_t r[MB_N];
    int      w;

    drive(&B, r);
    w = snprintf(out + n, max - n, "%-14s %-6s%-6s%-6s%-6s%-6s%s\n", tag,
                 rnm(r[MB_X86]), rnm(r[MB_A64]), rnm(r[MB_AMD]),
                 rnm(r[MB_SPV]), rnm(r[MB_NV]), rnm(r[MB_RV]));
    if (w < 0 || (uint32_t)w >= max - n) return 0u;
    return n + (uint32_t)w;
}

static uint32_t nowid(char *out, uint32_t n, uint32_t max)
{
    int32_t a[2];

    lt_bini(&B);
    a[0] = lt_bval(&B);
    a[1] = LT_V_NONE;
    (void)lt_bemit(&B, LT_IR_CONST, LT_IT_PRED, a, 1u, 1, 0u);
    a[1] = a[0];
    a[0] = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_BALLOT, LT_IT_U32, a, 2u, 0, 0u);
    n = addrow(out, n, max, "ballot.nowidth");
    if (n == 0u) return 0u;

    lt_bini(&B);
    a[0] = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_READEXEC, LT_IT_U32, a, 1u, 0, 0u);
    return addrow(out, n, max, "readexec.nowidth");
}

static uint32_t table(char *out, uint32_t max)
{
    uint32_t n = 0u;

    for (uint32_t op = 0; op < lt_ir_opn; op++) {
        mkop(&B, op, (lt_itype_t)MTY[op], LT_CM_EQ);
        n = addrow(out, n, max, lt_irnm(op));
        if (n == 0u) return 0u;
    }
    for (uint32_t i = 0; i < MVARN; i++) {
        mkop(&B, MVAR[i].op, (lt_itype_t)MVAR[i].ty, MVAR[i].md);
        n = addrow(out, n, max, MVAR[i].tag);
        if (n == 0u) return 0u;
    }
    return nowid(out, n, max);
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
        while (z > p && (z[-1] == ' ' || z[-1] == '\t' || z[-1] == '\r')) *--z = '\0';
        if (*p != '\0' && *p != '#') v[n++] = p;
        if (e == NULL) break;
        p = e + 1;
    }
    return n;
}

static void mtx07(void)
{
    uint32_t nw, ng, bad = 0u;

    CHNE(slurp("tests/mtx.want", WANT, sizeof WANT), 0u);
    CHNE(table(GOT, sizeof GOT), 0u);
    nw = lines(WANT, WL, LT_IR_COUNT + MVARN + 2u);
    ng = lines(GOT, GL, LT_IR_COUNT + MVARN + 2u);
    CHEQ(ng, lt_ir_opn + MVARN + 2u);
    CHEQ(nw, ng);

    for (uint32_t i = 0; i < ng; i++) {
        if (strcmp(WL[i], GL[i]) == 0) continue;
        printf("  want  %s\n  got   %s\n", WL[i], GL[i]);
        bad++;
    }
    CHEQ(bad, 0u);
    PASS();
}
TH_REG("mtx", 7, "the refusal matrix is what tests/mtx.want says", mtx07)

static int has(const lt_blk_t *b, uint32_t op)
{
    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)op) return 1;
    return 0;
}

static void mtx08(void)
{
    for (uint32_t op = 0; op < lt_ir_opn; op++) {
        mkop(&B, op, (lt_itype_t)MTY[op], LT_CM_EQ);
        if (has(&B, op)) continue;
        printf("  %s never reached its block\n", lt_irnm(op));
        nfail++;
        return;
    }
    for (uint32_t i = 0; i < MVARN; i++) {
        mkop(&B, MVAR[i].op, (lt_itype_t)MVAR[i].ty, MVAR[i].md);
        if (has(&B, MVAR[i].op)) continue;
        printf("  %s never reached its block\n", MVAR[i].tag);
        nfail++;
        return;
    }
    PASS();
}
TH_REG("mtx", 8, "every operation reaches the block built for it", mtx08)

/* ---- The same kernel from two guests ---- */

static lt_blk_t  B2;
static uint8_t   HSA[8192];
static char      PTX[8192];
static lt_img_t  GM;
static lt_vmap_t VM;
static lt_glow_t GW;
static lt_pmod_t PM;
static uint64_t  KARG[5];
static float     GA[16], GB[16], GC[16], GS[16];

static uint32_t rdbin(const char *path, uint8_t *dst, uint32_t max)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) return 0u;
    n = fread(dst, 1u, max, f);
    (void)fclose(f);
    return (uint32_t)n;
}

static lt_res_t lowg(lt_blk_t *b)
{
    lt_gkd_t kd;
    uint32_t n = rdbin("tests/kernels/mtx_vadd.hsaco", HSA, sizeof HSA);

    if (n == 0u) return LT_ETRUNC;
    if (lt_load(&GM, HSA, n) != LT_OK) return LT_EBAD;
    if (lt_gtgt(GM.eflags) != LT_G_GFX1100) return LT_EISA;
    if (lt_gkd(&kd, &GM, "vector_add") != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    lt_glini(&GW, b, &VM, LT_G_GFX1100);
    return lt_gkern(&GW, HSA + kd.code, kd.size, &kd);
}

static lt_res_t lowp(lt_blk_t *b)
{
    lt_plex_t lx;
    lt_pel_t  e;
    uint32_t  n = slurp("tests/kernels/mtx_vadd.ptx", PTX, sizeof PTX);

    if (n == 0u) return LT_ETRUNC;
    if (lt_pmod(&PM, PTX, n) != LT_OK) return LT_EBAD;
    if (PM.nfn != 1u || PM.fns[0].nparam != 5u) return LT_EBAD;
    if (lt_pseek(&PM, 0u, &lx) != LT_OK) return LT_EBAD;

    lt_bini(b);
    lt_vini(&VM);
    for (uint32_t k = 0; k < LT_MAX_BINS; k++) {
        if (lt_pel(&lx, &e) != LT_OK) return LT_EBAD;
        if (e.kind == LT_PE_END) break;
        if (lt_pemit(b, &VM, &PM.fns[0], &e) != LT_OK) return LT_EBAD;
    }
    return lt_bfix(b);
}

static void kpre(int gst)
{
    for (int k = 0; k < 16; k++) {
        GA[k] = (float)k;
        GB[k] = 0.25f * (float)k;
        GC[k] = -1.0f;
    }
    KARG[0] = (uint64_t)(uintptr_t)GA;
    KARG[1] = (uint64_t)(uintptr_t)GB;
    KARG[2] = (uint64_t)(uintptr_t)GC;
    KARG[3] = 16u;
    KARG[4] = 8u;

    memset(&LN, 0, sizeof LN);
    if (gst == 0) LN.arg[0] = (uint64_t)(uintptr_t)KARG;
    else for (uint32_t k = 0; k < 5u; k++) LN.arg[k] = KARG[k];
    LN.lsz[0] = 8u;
    LN.gsz[0] = 2u;
}

static lt_res_t krun(const lt_blk_t *b, int gst)
{
    lt_res_t r;

    lt_xini(&X);
    r = lt_xemit(&X, b);
    if (r != LT_OK) return r;
    kpre(gst);
    for (uint32_t g = 0; g < 2u; g++) {
        LN.gid[0] = g;
        r = lt_xrun(&X, &LN);
        if (r != LT_OK) return r;
    }
    return LT_OK;
}

#if defined(__aarch64__)
static lt_res_t arun(const lt_blk_t *b, int gst)
{
    lt_res_t r;

    lt_sini(&SM);
    r = lt_semit(&SM, b);
    if (r != LT_OK) return r;
    kpre(gst);
    for (uint32_t g = 0; g < 2u; g++) {
        LN.gid[0] = g;
        r = lt_srun(&SM, &LN);
        if (r != LT_OK) return r;
    }
    return LT_OK;
}
#endif

static void mtx09(void)
{
    CHEQI(lowg(&B), LT_OK);
    CHEQI(lowp(&B2), LT_OK);

    GO(krun(&B, 0));
    memcpy(GS, GC, sizeof GS);
    GO(krun(&B2, 1));

    for (int k = 0; k < 16; k++) {
        CHECK(GC[k] == GS[k]);
        CHECK(GC[k] == GA[k] + GB[k]);
    }
    PASS();
}
TH_REG("mtx", 9, "an hsaco and a PTX of one kernel agree on x86", mtx09)

static void mtx10(void)
{
#if defined(__aarch64__)
    CHEQI(lowg(&B), LT_OK);
    CHEQI(lowp(&B2), LT_OK);

    CHEQI(arun(&B, 0), LT_OK);
    memcpy(GS, GC, sizeof GS);
    CHEQI(arun(&B2, 1), LT_OK);

    for (int k = 0; k < 16; k++) {
        CHECK(GC[k] == GS[k]);
        CHECK(GC[k] == GA[k] + GB[k]);
    }
    PASS();
#else
    SKIP("not an aarch64 host");
#endif
}
TH_REG("mtx", 10, "an hsaco and a PTX of one kernel agree on aarch64", mtx10)

static void mtx11(void)
{
    lt_res_t r[MB_N];

    CHEQI(lowg(&B), LT_OK);
    drive(&B, r);
    for (uint32_t k = 0; k < MB_DONE; k++) CHEQI(r[k], LT_OK);
    CHECK(spvok());
    CHECK(amdok());

    CHEQI(lowp(&B2), LT_OK);
    drive(&B2, r);
    for (uint32_t k = 0; k < MB_DONE; k++) CHEQI(r[k], LT_OK);
    CHECK(spvok());
    CHECK(amdok());
    PASS();
}
TH_REG("mtx", 11, "both lowered kernels emit for all four hosts", mtx11)

static uint32_t ncnt(const lt_blk_t *b, uint32_t op)
{
    uint32_t n = 0u;

    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)op) n++;
    return n;
}

static void mtx12(void)
{
    CHEQI(lowg(&B), LT_OK);
    CHEQI(lowp(&B2), LT_OK);

    printf("  hsaco %u instructions, %u values; ptx %u, %u\n",
           B.nins, B.nval, B2.nins, B2.nval);

    CHEQ(ncnt(&B, LT_IR_FADD), 1u);
    CHEQ(ncnt(&B2, LT_IR_FADD), 1u);
    CHEQ(ncnt(&B, LT_IR_STORE), 1u);
    CHEQ(ncnt(&B2, LT_IR_STORE), 1u);
    CHEQ(ncnt(&B, LT_IR_EXIT), 1u);
    CHEQ(ncnt(&B2, LT_IR_EXIT), 1u);
    CHEQ(ncnt(&B, LT_IR_ARG), 1u);
    CHEQ(ncnt(&B2, LT_IR_ARG), 5u);
    CHEQ(ncnt(&B, LT_IR_CVT), 0u);
    CHEQ(ncnt(&B2, LT_IR_CVT), 3u);
    PASS();
}
TH_REG("mtx", 12, "the two blocks reach the same answer by different shapes", mtx12)

/* ---- The fragment descriptor computes the right product ---- */

#define FRW  256u
static uint8_t FRB[64u * FRW];
static int32_t FRA[16][32];
static int32_t FRC[16][32];

static uint16_t f2h(float f)
{
    union { float f; uint32_t u; } c;
    uint32_t u, s;
    int32_t  e;

    c.f = f;
    u = c.u;
    s = (u >> 16) & 0x8000u;
    e = (int32_t)((u >> 23) & 0xFFu) - 127 + 15;
    if (e <= 0)  return (uint16_t)s;
    if (e >= 31) return (uint16_t)(s | 0x7C00u);
    return (uint16_t)(s | ((uint32_t)e << 10) | ((u & 0x7FFFFFu) >> 13));
}

static uint16_t f2hn(float f)
{
    union { float f; uint32_t u; } c;
    uint32_t u, s, m, r, rem, sh;
    int32_t  e;

    c.f = f;
    u = c.u;
    s = (u >> 16) & 0x8000u;
    e = (int32_t)((u >> 23) & 0xFFu);
    m = u & 0x7FFFFFu;

    if (e == 255u) return (uint16_t)((m != 0u) ? 0x7E00u : (s | 0x7C00u));
    e = e - 112;
    if (e >= 31) return (uint16_t)(s | 0x7C00u);
    if (e <= 0) {
        if (e < -10) return (uint16_t)s;
        m |= 0x800000u;
        sh = (uint32_t)(14 - e);
        r = m >> sh;
        rem = m & ((1u << sh) - 1u);
        if (rem > (1u << (sh - 1u)) || (rem == (1u << (sh - 1u)) && (r & 1u))) r++;
        return (uint16_t)(s | r);
    }
    r = m >> 13;
    rem = m & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (r & 1u))) r++;
    return (uint16_t)(s | ((uint32_t)e << 10) | r);
}

static uint32_t f32b(float f)
{
    union { float f; uint32_t u; } c;

    c.f = f;
    return c.u;
}

static uint32_t cbits(uint32_t flt, uint32_t tcb, int32_t v)
{
    if (!flt) return (uint32_t)v & ((tcb >= 32u) ? 0xFFFFFFFFu : (1u << tcb) - 1u);
    return (tcb == 16u) ? (uint32_t)f2hn((float)v) : f32b((float)v);
}

static uint32_t fwant(const lt_frag_t *x, uint32_t flt, uint32_t tcb,
                      uint32_t row, uint32_t col, int32_t cv)
{
    if (row >= x->m || col >= x->n) return cbits(flt, tcb, cv);
    if (flt) {
        float f = (float)cv;

        for (uint32_t k = 0; k < x->k; k++)
            f += (float)FRA[row][k] * (float)((int32_t)((k + 3u * col) % 5u) - 2);
        return (tcb == 16u) ? (uint32_t)f2hn(f) : f32b(f);
    }
    {
        int32_t s = cv;

        for (uint32_t k = 0; k < x->k; k++)
            s += FRA[row][k] * ((int32_t)((k + 3u * col) % 5u) - 2);
        return (uint32_t)s;
    }
}

static void fdig(const lt_fmap_t *y, uint32_t i0, uint32_t i1,
                 uint32_t *lane, uint32_t *e)
{
    uint32_t rl = 0u, re = 0u;

    for (uint32_t j = 0; j < y->nt; j++) {
        const lt_fterm_t *t = &y->t[j];
        uint32_t s = (t->idx == 0u) ? i0 : i1;
        uint32_t d = (s >> t->at) & ((1u << t->w) - 1u);

        if (t->src == LT_FG_LANE) rl |= d << t->sh;
        else                      re |= d << t->sh;
    }
    *lane = rl;
    *e = re;
}

static void ffwd(const lt_fmap_t *y, uint32_t lane, uint32_t e,
                 uint32_t *i0, uint32_t *i1)
{
    uint32_t r0 = 0u, r1 = 0u;

    for (uint32_t j = 0; j < y->nt; j++) {
        const lt_fterm_t *t = &y->t[j];
        uint32_t v = (t->src == LT_FG_LANE) ? lane : e;
        uint32_t d = (v >> t->sh) & ((1u << t->w) - 1u);

        if (t->idx == 0u) r0 |= d << t->at;
        else              r1 |= d << t->at;
    }
    *i0 = r0;
    *i1 = r1;
}

static void fput(uint64_t base, uint32_t rw, uint32_t bits, uint32_t it,
                 uint64_t val)
{
    uint32_t ipr = rw / bits;
    uint64_t off = base + (uint64_t)(it / ipr) * 8u;
    uint64_t w;

    memcpy(&w, FRB + off, 8u);
    w |= (val & (((uint64_t)1 << bits) - 1u)) << ((it % ipr) * bits);
    memcpy(FRB + off, &w, 8u);
}

static uint64_t felt(uint32_t ty, float f)
{
    if (ty == (uint32_t)LT_IT_BF16) return (uint64_t)(f32b(f) >> 16);
    if (ty == (uint32_t)LT_IT_TF32) return (uint64_t)f32b(f);
    return f2h(f);
}

static void fragchk(uint32_t shp)
{
    const lt_frag_t *x  = &lt_ir_frag[shp];
    uint32_t         flt = (lt_itcls(x->tc) == LT_TC_FLOAT);
    uint32_t         ab  = lt_itbits(x->ta);
    uint32_t         tcb, epr, ndr, msk;
    lt_lnch_t        L;

    memset(FRB, 0, sizeof FRB);
    for (uint32_t r = 0; r < x->m; r++)
        for (uint32_t k = 0; k < x->k; k++)
            FRA[r][k] = (int32_t)((r + 2u * k) % 7u) - 3;
    for (uint32_t r = 0; r < x->m; r++)
        for (uint32_t col = 0; col < x->n; col++)
            FRC[r][col] = (int32_t)(r * 3u + col);

    /* scatter A and B into fragment order the same map reads them from */
    for (uint32_t r = 0; r < x->m; r++)
        for (uint32_t k = 0; k < x->k; k++) {
            uint32_t la, ia;
            uint64_t v = flt ? felt(x->ta, (float)FRA[r][k])
                             : (uint64_t)(FRA[r][k] & 0xFF);
            fdig(&x->a, r, k, &la, &ia);
            fput((uint64_t)la * FRW + 0u, x->rw, ab, ia, v);
        }
    for (uint32_t k = 0; k < x->k; k++)
        for (uint32_t col = 0; col < x->n; col++) {
            uint32_t lb, ib;
            int32_t  bval = (int32_t)((k + 3u * col) % 5u) - 2;
            uint64_t v = flt ? felt(x->tb, (float)bval) : (uint64_t)(bval & 0xFF);
            fdig(&x->b, k, col, &lb, &ib);
            fput((uint64_t)lb * FRW + 64u, x->rw, ab, ib, v);
        }

    memset(&L, 0, sizeof L);
    L.slab = (uint64_t)(uintptr_t)FRB;
    L.xlst = FRW;
    L.xstr = (uint64_t)x->w * FRW;
    L.xwid = x->w;
    L.lsz[0] = x->w;
    L.xop  = LT_IR_FRAG;
    L.xty  = x->tc;
    L.xexe = LT_X_ALL;
    L.xa   = 0u;
    L.xb   = 64u;
    L.xc   = 200u;
    L.xstp = 8u;
    L.xsrc = shp;

    tcb = lt_itbits(x->tc);
    epr = (uint32_t)x->cw / tcb;
    ndr = (uint32_t)x->nd / epr;
    msk = (tcb >= 32u) ? 0xFFFFFFFFu : (1u << tcb) - 1u;

    for (uint32_t ll = 0; ll < x->w; ll++)
        for (uint32_t r = 0; r < ndr; r++) {
            uint32_t cel[2], cwd = 0u;
            uint64_t got;

            for (uint32_t h = 0; h < epr; h++) {
                uint32_t row, col;

                ffwd(&x->d, ll, r * epr + h, &row, &col);
                cel[h] = cbits(flt, tcb,
                               (row < x->m && col < x->n) ? FRC[row][col] : 0);
                cwd |= cel[h] << (h * tcb);
            }
            memcpy(FRB + (uint64_t)ll * FRW + 200u, &cwd, 4u);
            L.xcur = ll;
            L.xlan = r;
            got = lt_lane(&L);

            for (uint32_t h = 0; h < epr; h++) {
                uint32_t row, col;
                uint32_t gh = (uint32_t)(got >> (h * tcb)) & msk;

                ffwd(&x->d, ll, r * epr + h, &row, &col);
                CHECK(gh == fwant(x, flt, tcb, row, col,
                                  (row < x->m && col < x->n) ? FRC[row][col] : 0));
            }
        }
}

static void mtx15(void)
{
    fragchk(LT_FG_NV_H16816F);
    fragchk(LT_FG_NV_H16816H);
    fragchk(LT_FG_NV_H16816BF);
    fragchk(LT_FG_NV_H16816BH);
    fragchk(LT_FG_NV_I16816S);
    fragchk(LT_FG_NV_I16832S);
    fragchk(LT_FG_NV_W83216F);
    fragchk(LT_FG_NV_T1688F);
    PASS();
}
TH_REG("mtx", 15, "the NVIDIA fragment shapes reach the true matrix product", mtx15)

static uint32_t tfone(uint32_t xa, uint32_t yb)
{
    const lt_frag_t *x = &lt_ir_frag[LT_FG_NV_T1688F];
    lt_lnch_t        L;

    memset(FRB, 0, sizeof FRB);
    for (uint32_t l = 0; l < x->w; l++) {
        for (uint32_t i = 0; i < x->na; i++)
            fput((uint64_t)l * FRW + 0u, x->rw, 32u, i, xa);
        for (uint32_t i = 0; i < x->nb; i++)
            fput((uint64_t)l * FRW + 64u, x->rw, 32u, i, yb);
    }
    memset(&L, 0, sizeof L);
    L.slab = (uint64_t)(uintptr_t)FRB;
    L.xlst = FRW;
    L.xstr = (uint64_t)x->w * FRW;
    L.xwid = x->w;
    L.lsz[0] = x->w;
    L.xop  = LT_IR_FRAG;
    L.xty  = x->tc;
    L.xexe = LT_X_ALL;
    L.xa   = 0u;
    L.xb   = 64u;
    L.xc   = 200u;
    L.xstp = 8u;
    L.xsrc = LT_FG_NV_T1688F;
    return (uint32_t)lt_lane(&L);
}

static void mtx17(void)
{
    static const uint32_t CARD[7][3] = {
        { 0x3F800001u, 0x3F800000u, 0x41000000u },
        { 0x3F801800u, 0x3F800000u, 0x41000000u },
        { 0x3F803000u, 0x3F800000u, 0x41002000u },
        { 0x3F800000u, 0x3F801800u, 0x41000000u },
        { 0xBF801800u, 0x3F800000u, 0xC1000000u },
        { 0x3F802000u, 0x3F802000u, 0x41004008u },
        { 0x40490FDBu, 0x402DF854u, 0x428884E0u }
    };

    for (uint32_t k = 0; k < 7u; k++)
        CHEQX(tfone(CARD[k][0], CARD[k][1]), CARD[k][2]);
    PASS();
}
TH_REG("mtx", 17, "a tf32 multiplicand loses its low thirteen bits, as on the card", mtx17)

static void mtx16(void)
{
    fragchk(LT_FG_AMD_H1616F);
    PASS();
}
TH_REG("mtx", 16, "the AMD shape in the general descriptor agrees too", mtx16)

/* ---- A value nothing defines ---- */

static int32_t GHOST;

static void mkghost(lt_blk_t *b)
{
    int32_t a[3];

    lt_bini(b);
    b->wave = 32u;
    a[0] = lt_bval(b);
    a[1] = kon(b, 0, LT_IT_U32);
    (void)lt_bemit(b, LT_IR_ARG, LT_IT_U64, a, 2u, 0, 0x10u);
    GHOST = lt_bval(b);
    a[0] = lt_bval(b);
    a[1] = GHOST;
    a[2] = kon(b, 1, LT_IT_I32);
    (void)lt_bemit(b, LT_IR_IADD, LT_IT_I32, a, 3u, 0, 0x20u);
    (void)lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0x30u);
}

static void mtx14(void)
{
    lt_res_t r[MB_N];

    mkghost(&B);
    lt_wclr();
    drive(&B, r);

    CHEQ(lt_wn(), (uint32_t)MB_N);
    for (uint32_t h = 0; h < (uint32_t)MB_N; h++) {
        const lt_wrec_t *w = lt_wat(h);

        CHEQI(r[h], LT_EHOLE);
        CHNE(w, NULL);
        CHEQI(w->code, LT_W_NOSLOT);
        CHNE(w->what, NULL);
        CHSTR(w->what, "iadd");
        CHEQ(w->at, 0x20u);
        CHEQ(w->a, (uint32_t)GHOST);
        CHEQ(w->b, B.nval);
    }
    printf("  %s %s, %s, got %u wanted %u, on all %u hosts\n",
           lt_wname(LT_W_NOSLOT), lt_wtext(LT_W_NOSLOT), "iadd",
           (uint32_t)GHOST, B.nval, (uint32_t)MB_N);
    PASS();
}
TH_REG("mtx", 14, "a value nothing defines refuses on every host", mtx14)
