/*
 * tnv.c — the NVIDIA host back end.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_nv.h"
#include "lt_gcn.h"
#include "lt_why.h"
#include <string.h>

static lt_blk_t  B;
static lt_nmod_t NM;
static lt_img_t  IM;
static uint8_t   CUB[LT_MAX_NVIMG];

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

static void mkst(lt_blk_t *b)
{
    int32_t a[3];

    lt_bini(b);
    a[0] = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    a[1] = kon(b, 0, LT_IT_U64);
    a[2] = kon(b, 42, LT_IT_I32);
    (void)lt_bemit(b, LT_IR_STORE, LT_IT_I32, a, 3u, 0, 0u);
    (void)lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static int found(uint16_t code, const char *what)
{
    for (uint32_t k = 0; k < lt_wn(); k++) {
        const lt_wrec_t *r = lt_wat(k);

        if (r == NULL || r->code != code || r->what == NULL) continue;
        if (strcmp(r->what, what) == 0) return 1;
    }
    return 0;
}

/* ---- Emission ---- */

static void nv01(void)
{
    mkst(&B);
    lt_nini(&NM, "st", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQI(NM.nerr, 0u);
    CHEQ(NM.clen % 16u, 0u);
    CHECK(NM.clen >= 128u);
    PASS();
}
TH_REG("nv", 1, "a store and an exit become SASS", nv01)

static void nv02(void)
{
    int32_t a[2];

    lt_bini(&B);
    a[1] = kon(&B, 1, LT_IT_F64);
    a[0] = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_FEXP2, LT_IT_F64, a, 2u, 0, 0u);

    lt_wclr();
    lt_nini(&NM, "ex2", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_EHOLE);
    CHNE(NM.nerr, 0u);
    CHECK(found(LT_W_NOTYPE, "fexp2"));
    PASS();
}
TH_REG("nv", 2, "an operation it cannot express is refused by name", nv02)

static void nv03(void)
{
    uint64_t w[2];

    memset(w, 0, sizeof w);
    lt_nvput(w, 11u, 0u, 0x123u);
    CHEQX(w[0] & 0xFFFu, 0x123u);
    lt_nvput(w, 71u, 64u, 0xABu);
    CHEQX(w[1] & 0xFFu, 0xABu);
    lt_nvput(w, 11u, 0u, 0u);
    CHEQX(w[0] & 0xFFFu, 0u);
    CHEQX(w[1] & 0xFFu, 0xABu);
    PASS();
}
TH_REG("nv", 3, "a field goes where it was asked and nowhere else", nv03)

static void nv04(void)
{
    uint32_t n = 0u;

    mkst(&B);
    lt_nini(&NM, "st", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQI(lt_nvcub(CUB, sizeof CUB, &n, &NM.k, NM.code, NM.clen), LT_OK);
    CHNE(n, 0u);
    CHEQI(lt_load(&IM, CUB, n), LT_OK);
    CHEQI(IM.isa, LT_ISA_SASS);
    CHNE(lt_sect(&IM, ".text.st"), NULL);
    CHNE(lt_sect(&IM, ".nv.constant0.st"), NULL);
    PASS();
}
TH_REG("nv", 4, "the cubin it writes loads back through the container", nv04)

static void nv05(void)
{
    lt_bini(&B);
    (void)kon(&B, 1, LT_IT_U32);
    lt_nini(&NM, "w32", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQI(NM.nreg, LT_NV_NSCR + 1u);

    lt_bini(&B);
    (void)kon(&B, 1, LT_IT_U64);
    lt_nini(&NM, "w64", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQI(NM.nreg, LT_NV_NSCR + 2u);
    PASS();
}
TH_REG("nv", 5, "a 64-bit value takes the register pair", nv05)

/* ---- Branches ---- */

static uint64_t fld(const lt_nmod_t *m, uint32_t at, uint32_t hb, uint32_t lb)
{
    uint64_t w[2];
    uint64_t v = 0;

    memcpy(w, m->code + at, 16u);
    for (uint32_t b = lb; b <= hb; b++)
        v |= ((w[b >> 6] >> (b & 63u)) & 1ull) << (b - lb);
    return v;
}

static uint32_t opat(const lt_nmod_t *m, uint32_t op)
{
    for (uint32_t at = 0; at + 16u <= m->clen; at += 16u)
        if ((uint32_t)fld(m, at, 11u, 0u) == op) return at;
    return m->clen;
}

static uint32_t nbar(const lt_nmod_t *m)
{
    uint32_t n = 0u;

    for (uint32_t at = 0; at + 16u <= m->clen; at += 16u)
        if ((uint32_t)fld(m, at, 11u, 0u) == 0x992u) n++;
    return n;
}

static void nv06(void)
{
    int32_t a[1];

    lt_bini(&B);
    CHEQI(lt_bmark(&B, "L", 1u), LT_OK);
    (void)kon(&B, 7, LT_IT_U32);
    a[0] = lt_bget(&B, "L", 1u);
    CHEQI(lt_bemit(&B, LT_IR_BR, LT_IT_NONE, a, 1u, 0, 0u), LT_OK);

    lt_nini(&NM, "back", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQX(fld(&NM, 16u, 11u, 0u), 0x947u);
    CHEQX(fld(&NM, 16u, 81u, 34u), (uint64_t)(-8) & 0xFFFFFFFFFFFFull);
    PASS();
}
TH_REG("nv", 6, "a branch resolves to its label by dword", nv06)

static void nv07(void)
{
    int32_t a[3];
    int32_t cb, o0, o1, l0;

    lt_bini(&B);
    cb = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    o0 = kon(&B, 0, LT_IT_U64);
    o1 = kon(&B, 8, LT_IT_U64);

    a[0] = lt_bval(&B); a[1] = cb; a[2] = o0;
    l0 = a[0];
    CHEQI(lt_bemit(&B, LT_IR_LOAD, LT_IT_U32, a, 3u, 0, 0u), LT_OK);
    a[0] = lt_bval(&B); a[1] = cb; a[2] = o1;
    CHEQI(lt_bemit(&B, LT_IR_LOAD, LT_IT_U32, a, 3u, 0, 0u), LT_OK);
    a[0] = cb; a[1] = o0; a[2] = l0;
    CHEQI(lt_bemit(&B, LT_IR_STORE, LT_IT_U32, a, 3u, 0, 0u), LT_OK);

    lt_nini(&NM, "two", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQX(fld(&NM, 112u, 11u, 0u), 0x981u);
    CHEQX(fld(&NM, 128u, 11u, 0u), 0x981u);
    CHEQX(fld(&NM, 144u, 11u, 0u), 0x986u);
    CHNE((uint32_t)fld(&NM, 112u, 112u, 110u),
         (uint32_t)fld(&NM, 128u, 112u, 110u));
    CHNE((uint32_t)fld(&NM, 144u, 121u, 116u)
         & (1u << fld(&NM, 112u, 112u, 110u)), 0u);
    PASS();
}
TH_REG("nv", 7, "each load in flight owns a barrier and the reader waits", nv07)

static void nv08(void)
{
    lt_bini(&B);
    (void)kon(&B, 1, LT_IT_U32);
    (void)kon(&B, 2, LT_IT_U64);
    (void)kon(&B, 3, LT_IT_U32);
    (void)kon(&B, 4, LT_IT_U64);

    lt_nini(&NM, "pairs", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQ(NM.reg[1] % 2u, 0u);
    CHEQ(NM.reg[3] % 2u, 0u);
    PASS();
}
TH_REG("nv", 8, "a register pair starts on an even register", nv08)

/* ---- Registers ---- */

static void nv09(void)
{
    lt_bini(&B);
    for (uint32_t k = 0; k < 64u; k++)
        CHNE(kon(&B, (int64_t)k, LT_IT_U32), LT_V_NONE);

    lt_nini(&NM, "many", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQI(NM.nreg, LT_NV_NSCR + 1u);
    PASS();
}
TH_REG("nv", 9, "values that never overlap share one register", nv09)

static void nv10(void)
{
    int32_t a[3];
    int32_t v0, v1, v2, v3;

    lt_bini(&B);
    v0 = kon(&B, 7, LT_IT_U32);
    CHEQI(lt_bmark(&B, "L", 1u), LT_OK);
    v1 = kon(&B, 1, LT_IT_U32);
    v2 = kon(&B, 2, LT_IT_U32);
    a[0] = lt_bval(&B); a[1] = v0; a[2] = v1;
    v3 = a[0];
    CHEQI(lt_bemit(&B, LT_IR_IADD, LT_IT_U32, a, 3u, 0, 0u), LT_OK);
    a[0] = lt_bget(&B, "L", 1u);
    CHEQI(lt_bemit(&B, LT_IR_BR, LT_IT_NONE, a, 1u, 0, 0u), LT_OK);

    lt_nini(&NM, "loop", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQ(NM.reg[v2], NM.reg[v3]);
    CHNE(NM.reg[v0], NM.reg[v1]);
    CHNE(NM.reg[v0], NM.reg[v2]);
    PASS();
}
TH_REG("nv", 10, "a value read after the back branch keeps its register", nv10)

/* ---- Launch state ---- */

static void nv11(void)
{
    lt_bini(&B);
    (void)un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_STACK);

    lt_nini(&NM, "stk", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQI(NM.nerr, 0u);
    CHEQX(fld(&NM, 0u, 11u, 0u), 0xA02u);
    CHEQX(fld(&NM, 0u, 58u, 54u), 0u);
    CHEQX(fld(&NM, 0u, 53u, 38u), 0x28u);
    PASS();
}
TH_REG("nv", 11, "the frame top is the constant bank word the driver filled in", nv11)

static uint32_t rndf(const lt_nmod_t *m, uint32_t op)
{
    for (uint32_t at = 0; at + 16u <= m->clen; at += 16u) {
        uint64_t lo = 0u, hi = 0u;

        for (uint32_t k = 0; k < 8u; k++) {
            lo |= (uint64_t)m->code[at + k] << (k * 8u);
            hi |= (uint64_t)m->code[at + 8u + k] << (k * 8u);
        }
        if ((lo & 0x1FFu) != op) continue;
        return (uint32_t)((hi >> (78u - 64u)) & 3u);
    }
    return 0xFFu;
}

static void nv12(void)
{
    static const uint32_t WANT[LT_RM_COUNT] = { 0u, 1u, 2u, 3u };

    for (uint32_t r = 0; r < (uint32_t)LT_RM_COUNT; r++) {
        int32_t a[3];

        lt_bini(&B);
        a[1] = kon(&B, 0x3F800000, LT_IT_F32);
        a[2] = kon(&B, 0x40400000, LT_IT_F32);
        a[0] = lt_bval(&B);
        CHEQI(lt_bemit(&B, LT_IR_FMUL, LT_IT_F32, a, 3u, (int64_t)r, 0u),
              LT_OK);
        CHEQI(lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);

        lt_wclr();
        lt_nini(&NM, "rz", 1u);
        CHEQI(lt_nemit(&NM, &B), LT_OK);
        CHEQI(rndf(&NM, 0x020u), WANT[r]);
    }
    PASS();
}
TH_REG("nv", 12, "fmul carries all four rounding modes into the encoding", nv12)

static void nv13(void)
{
    int32_t a[2];

    lt_bini(&B);
    a[1] = kon(&B, 0x40000000, LT_IT_F32);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_FSQRT, LT_IT_F32, a, 2u, LT_RM_RTP, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);

    lt_wclr();
    lt_nini(&NM, "sq", 1u);
    CHNE(lt_nemit(&NM, &B), LT_OK);
    CHNE(lt_wn(), 0u);
    CHNE(lt_wat(0), NULL);
    CHEQI(lt_wat(0)->code, LT_W_NORND);
    PASS();
}
TH_REG("nv", 13, "the approximate unit has no rounding mode to carry", nv13)

static void nv14(void)
{
    int32_t  a[3];
    uint32_t r;

    lt_bini(&B);
    B.wave = 32u;
    a[1] = kon(&B, 7, LT_IT_U32);
    a[2] = kon(&B, 0, LT_IT_U32);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_SHUFFLE, LT_IT_U32, a, 3u, 0, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);

    lt_nini(&NM, "shf", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    r = opat(&NM, 0x589u);
    CHNE(r, NM.clen);
    CHEQX(fld(&NM, r, 59u, 58u), 0u);
    CHEQX(fld(&NM, r, 52u, 40u), 0x1Fu);
    CHEQX(fld(&NM, r - 16u, 11u, 0u), 0x80Cu);
    CHEQX(fld(&NM, r - 16u, 63u, 32u), 32u);
    CHEQX(fld(&NM, r - 16u, 78u, 76u), 6u);
    CHEQX(fld(&NM, r + 16u, 11u, 0u), 0x207u);
    CHEQX(fld(&NM, r + 16u, 39u, 32u), fld(&NM, r, 23u, 16u));
    PASS();
}
TH_REG("nv", 14, "a lane out of range answers nought and not the reader's own word", nv14)

static void mkmem(lt_blk_t *b, uint32_t op, lt_itype_t ty)
{
    int32_t a[3];

    lt_bini(b);
    b->wave = 32u;
    b->smem = 256u;
    b->lmem = 256u;
    a[0] = kon(b, 0, LT_IT_U32);
    a[1] = kon(b, 32, LT_IT_U64);
    a[2] = kon(b, 1, ty);
    (void)lt_bemit(b, op, ty, a, 3u, 0, 0u);
    (void)lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void nv15(void)
{
    uint32_t n = 0u;

    mkmem(&B, LT_IR_LSTORE, LT_IT_B32);
    lt_nini(&NM, "lst", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHNE(opat(&NM, 0x387u), NM.clen);
    CHEQX(fld(&NM, opat(&NM, 0x387u), 63u, 40u), 32u);
    CHEQX(fld(&NM, opat(&NM, 0x387u), 75u, 73u), 4u);
    CHEQI(NM.k.lmem, 256u);

    CHEQI(lt_nvcub(CUB, sizeof CUB, &n, &NM.k, NM.code, NM.clen), LT_OK);
    CHEQI(lt_load(&IM, CUB, n), LT_OK);
    CHNE(lt_sect(&IM, ".nv.info"), NULL);
    CHEQ(lt_sect(&IM, ".nv.info")->size, 24u);
    PASS();
}
TH_REG("nv", 15, "a local store lands in the frame the cubin declares", nv15)

static void nv16(void)
{
    mkmem(&B, LT_IR_SSTORE, LT_IT_U16);
    lt_nini(&NM, "sst", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHNE(opat(&NM, 0x388u), NM.clen);
    CHEQX(fld(&NM, opat(&NM, 0x388u), 75u, 73u), 2u);
    PASS();
}
TH_REG("nv", 16, "a shared store carries its width in the type field", nv16)

static void nv17(void)
{
    int32_t a[3];
    uint32_t lo, hi;

    lt_bini(&B);
    a[1] = kon(&B, 1, LT_IT_U64);
    a[2] = kon(&B, 2, LT_IT_U64);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_CMP, LT_IT_U64, a, 3u, LT_CM_LT, 0u), LT_OK);

    lt_nini(&NM, "c64", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    lo = opat(&NM, 0x20Cu);
    CHNE(lo, NM.clen);
    hi = lo + 16u;
    CHEQX(fld(&NM, lo, 11u, 0u), 0x20Cu);
    CHEQX(fld(&NM, lo, 72u, 72u), 0u);
    CHEQX(fld(&NM, hi, 11u, 0u), 0x20Cu);
    CHEQX(fld(&NM, hi, 72u, 72u), 1u);
    CHEQX(fld(&NM, hi, 70u, 68u), fld(&NM, lo, 83u, 81u));
    PASS();
}
TH_REG("nv", 17, "a 64-bit compare carries the low answer into the high one", nv17)

static void nv18(void)
{
    int32_t a[2];
    uint32_t r;

    lt_bini(&B);
    B.wave = 32u;
    a[1] = kon(&B, 7, LT_IT_U32);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_REDADD, LT_IT_U32, a, 2u, 0, 0u), LT_OK);

    lt_nini(&NM, "rd", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    r = opat(&NM, 0x3C4u);
    CHNE(r, NM.clen);
    CHEQX(fld(&NM, r, 80u, 78u), 3u);
    CHEQX(fld(&NM, r + 16u, 11u, 0u), 0xC02u);
    CHEQX(fld(&NM, r + 16u, 37u, 32u), fld(&NM, r, 21u, 16u));
    PASS();
}
TH_REG("nv", 18, "a reduction answers in a uniform register and is moved back", nv18)

static void nv19(void)
{
    int32_t  a[2];
    uint32_t r;

    lt_bini(&B);
    B.wave = 32u;
    a[1] = kon(&B, 1, LT_IT_PRED);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_VALL, LT_IT_PRED, a, 2u, 0, 0u), LT_OK);

    lt_nini(&NM, "va", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    r = opat(&NM, 0x806u);
    CHNE(r, NM.clen);
    CHEQX(fld(&NM, r, 73u, 72u), 0u);
    CHEQX(fld(&NM, r, 23u, 16u), 255u);
    CHNE((uint32_t)fld(&NM, r, 83u, 81u), 7u);
    PASS();
}
TH_REG("nv", 19, "vall reads the vote's predicate and not its ballot", nv19)

static void nv20(void)
{
    int32_t  a[2];
    uint32_t r;

    lt_bini(&B);
    B.wave = 32u;
    a[1] = kon(&B, 7, LT_IT_B64);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_REDAND, LT_IT_B64, a, 2u, 0, 0u), LT_OK);

    lt_nini(&NM, "rd", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    r = opat(&NM, 0x3C4u);
    CHNE(r, NM.clen);
    CHEQX(fld(&NM, r, 80u, 78u), 0u);
    CHEQX(fld(&NM, r + 32u, 11u, 0u), 0x3C4u);
    CHEQX(fld(&NM, r + 32u, 31u, 24u), fld(&NM, r, 31u, 24u) + 1u);
    PASS();
}
TH_REG("nv", 20, "a bitwise fold at 64 bits is one reduction per half", nv20)

static void nv21(void)
{
    int32_t  a[2];
    uint32_t r, n = 0u;

    lt_bini(&B);
    B.wave = 32u;
    a[1] = kon(&B, 7, LT_IT_U64);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_REDADD, LT_IT_U64, a, 2u, 0, 0u), LT_OK);

    lt_wclr();
    lt_nini(&NM, "rd", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    for (r = 0; r < NM.clen; r += 16u)
        if (fld(&NM, r, 11u, 0u) == 0x3C4u) n++;
    CHEQ(n, 4u);
    PASS();
}
TH_REG("nv", 21, "a sum at 64 bits is four folds of sixteen bits, so no carry is lost", nv21)

static void nv22(void)
{
    int32_t  a[4];
    uint32_t r;

    lt_bini(&B);
    B.wave = 32u;
    a[1] = kon(&B, 1, LT_IT_B32);
    a[2] = kon(&B, 2, LT_IT_B32);
    a[3] = kon(&B, 3, LT_IT_B32);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_BPERM, LT_IT_B32, a, 4u, 0, 0u), LT_OK);

    lt_wclr();
    lt_nini(&NM, "bp", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    r = opat(&NM, 0x216u);
    CHNE(r, NM.clen);
    CHEQX(fld(&NM, r, 74u, 72u), 0u);
    CHEQX(fld(&NM, r + 16u, 11u, 0u), 0x212u);
    PASS();
}
TH_REG("nv", 22, "bperm is one prmt with the constants masked in after it", nv22)

static void nv23(void)
{
    int32_t a[1];

    lt_bini(&B);
    B.wave = 32u;
    a[0] = lt_bget(&B, "$e", 2u);
    CHEQI(lt_bemit(&B, LT_IR_CALL, LT_IT_NONE, a, 1u, 0, 0u), LT_OK);
    CHEQI(lt_bmark(&B, "$e", 2u), LT_OK);

    lt_wclr();
    lt_nini(&NM, "cl", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_EBAD);
    CHECK(found(LT_W_NOCALL, "call"));
    PASS();
}
TH_REG("nv", 23, "the host's ret ends the lane, so a call has nowhere to go", nv23)

/* ---- Convergence ---- */

static uint32_t nop(const lt_nmod_t *m, uint32_t op)
{
    uint32_t n = 0u;

    for (uint32_t at = 0; at + 16u <= m->clen; at += 16u)
        if ((uint32_t)fld(m, at, 11u, 0u) == op) n++;
    return n;
}

static int coded(uint16_t code)
{
    for (uint32_t k = 0; k < lt_wn(); k++) {
        const lt_wrec_t *r = lt_wat(k);

        if (r != NULL && r->code == code) return 1;
    }
    return 0;
}

static void brto(lt_blk_t *b, const char *l)
{
    int32_t a[2];

    a[0] = kon(b, 1, LT_IT_PRED);
    a[1] = lt_bget(b, l, 1u);
    (void)lt_bemit(b, LT_IR_BRC, LT_IT_PRED, a, 2u, 0, 0u);
}

static void nv40(void)
{
    uint32_t bs, bj, br;

    lt_bini(&B);
    brto(&B, "J");
    (void)kon(&B, 2, LT_IT_U32);
    CHEQI(lt_bmark(&B, "J", 1u), LT_OK);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);

    lt_nini(&NM, "iff", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    bs = opat(&NM, 0x945u);
    bj = opat(&NM, 0x941u);
    br = opat(&NM, 0x947u);
    CHEQ(bs, 0u);
    CHNE(bj, NM.clen);
    CHEQX(fld(&NM, bs, 19u, 16u), 0u);
    CHEQX(fld(&NM, bj, 19u, 16u), 0u);
    CHEQX(fld(&NM, bs, 63u, 34u), (uint64_t)(bj / 4u));
    CHEQX(fld(&NM, br, 81u, 34u), (uint64_t)((bj - br - 16u) / 4u));
    CHEQX(fld(&NM, bj + 16u, 11u, 0u), 0x94Du);
    PASS();
}
TH_REG("nv", 40, "a divergent branch opens a barrier and its join closes it", nv40)

static void nv41(void)
{
    uint32_t bs, bj, br;

    lt_bini(&B);
    CHEQI(lt_bmark(&B, "H", 1u), LT_OK);
    brto(&B, "H");
    (void)kon(&B, 3, LT_IT_U32);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);

    lt_nini(&NM, "loop", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    bs = opat(&NM, 0x945u);
    bj = opat(&NM, 0x941u);
    br = opat(&NM, 0x947u);
    CHEQ(bs, 0u);
    CHNE(bj, NM.clen);
    CHEQX(fld(&NM, bs, 63u, 34u), (uint64_t)(bj / 4u));
    CHEQX(fld(&NM, br, 81u, 34u),
          (uint64_t)(int64_t)(-(int64_t)br / 4) & 0xFFFFFFFFFFFFull);
    CHEQX(fld(&NM, bj + 16u, 11u, 0u), 0x802u);
    PASS();
}
TH_REG("nv", 41, "a loop sets its barrier once and the back edge lands past it", nv41)

static void nv42(void)
{
    uint32_t b0, b1;

    lt_bini(&B);
    brto(&B, "J");
    brto(&B, "K");
    (void)kon(&B, 2, LT_IT_U32);
    CHEQI(lt_bmark(&B, "K", 1u), LT_OK);
    (void)kon(&B, 3, LT_IT_U32);
    CHEQI(lt_bmark(&B, "J", 1u), LT_OK);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);

    lt_nini(&NM, "nest", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQ(nop(&NM, 0x945u), 2u);
    CHEQ(nop(&NM, 0x941u), 2u);
    b0 = opat(&NM, 0x945u);
    b1 = b0 + 16u;
    while (b1 < NM.clen && fld(&NM, b1, 11u, 0u) != 0x945u) b1 += 16u;
    CHNE(fld(&NM, b0, 19u, 16u), fld(&NM, b1, 19u, 16u));
    PASS();
}
TH_REG("nv", 42, "nested regions take barriers of their own", nv42)

static void nv43(void)
{
    lt_bini(&B);
    brto(&B, "L");
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    CHEQI(lt_bmark(&B, "L", 1u), LT_OK);
    (void)kon(&B, 2, LT_IT_U32);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);

    lt_nini(&NM, "skip", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQ(nop(&NM, 0x945u), 0u);
    CHEQ(nop(&NM, 0x941u), 0u);
    PASS();
}
TH_REG("nv", 43, "lanes that only part to leave need no barrier", nv43)

static void nv44(void)
{
    int32_t p;

    lt_bini(&B);
    B.wave = 32u;
    p = kon(&B, 1, LT_IT_PRED);
    brto(&B, "L");
    (void)un(&B, LT_IR_BALLOT, LT_IT_U32, p, 0);
    CHEQI(lt_bmark(&B, "L", 1u), LT_OK);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);

    lt_nini(&NM, "div", 0u);
    lt_wclr();
    CHEQI(lt_nemit(&NM, &B), LT_EHOLE);
    CHECK(coded(LT_W_LANEDIV));
    PASS();
}
TH_REG("nv", 44, "a cross-lane operation a branch can skip is refused", nv44)

static void nv45(void)
{
    uint32_t bk;

    lt_bini(&B);
    CHEQI(lt_bmark(&B, "H", 1u), LT_OK);
    brto(&B, "M");
    brto(&B, "X");
    CHEQI(lt_bmark(&B, "M", 1u), LT_OK);
    brto(&B, "H");
    CHEQI(lt_bmark(&B, "X", 1u), LT_OK);
    (void)kon(&B, 3, LT_IT_U32);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);

    lt_nini(&NM, "brk", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQ(nop(&NM, 0x945u), 2u);
    CHEQ(nop(&NM, 0x942u), 1u);
    bk = opat(&NM, 0x942u);
    CHEQX(fld(&NM, bk, 89u, 87u), (uint64_t)LT_NV_P0);
    CHEQX(fld(&NM, bk + 16u, 11u, 0u), 0x947u);
    CHEQX(fld(&NM, bk + 16u, 89u, 87u), (uint64_t)LT_NV_P0);
    PASS();
}
TH_REG("nv", 45, "a lane leaving a region early takes itself off its barrier", nv45)

static void mkann(lt_blk_t *b, uint32_t op, lt_itype_t t, int64_t md)
{
    uint32_t na = lt_ir_ops[op].arity;
    int      gl = (op == (uint32_t)LT_IR_LOAD || op == (uint32_t)LT_IR_STORE
                   || lt_ir_ops[op].cls == LT_IC_ATOM);
    int32_t  a[LT_MAX_LARG];
    int32_t  ba, of;

    lt_bini(b);
    b->smem = 256u;
    b->lmem = 256u;
    ba = kon(b, 0, LT_IT_U32);
    if (gl) ba = un(b, LT_IR_ARG, LT_IT_U64, ba, 0);
    of = kon(b, 0, LT_IT_U64);
    if ((lt_ir_ops[op].flags & LT_IF_SINK) != 0u) {
        a[0] = ba;
        a[1] = of;
        a[2] = kon(b, 42, t);
    } else {
        a[1] = ba;
        a[2] = of;
        for (uint32_t k = 3u; k < na; k++) a[k] = kon(b, 1, t);
        a[0] = lt_bval(b);
    }
    (void)lt_bemit(b, op, t, a, na, md, 0u);
    (void)lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static uint64_t ordat(uint32_t op)
{
    return fld(&NM, opat(&NM, op), 80u, 77u);
}

static void nv46(void)
{
    static const uint8_t SC[3] = { LT_MS_GROUP, LT_MS_AGENT, LT_MS_SYSTEM };
    static const uint8_t WV[3] = { 0x5u, 0x7u, 0xAu };

    for (uint32_t k = 0; k < 3u; k++) {
        mkann(&B, LT_IR_LOAD, LT_IT_U32,
              LT_MPACK(LT_MO_RELAXED, SC[k]));
        lt_nini(&NM, "ld", 1u);
        CHEQI(lt_nemit(&NM, &B), LT_OK);
        CHEQX(ordat(0x981u), (uint64_t)WV[k]);

        mkann(&B, LT_IR_STORE, LT_IT_U32,
              LT_MPACK(LT_MO_RELAXED, SC[k]));
        lt_nini(&NM, "st", 1u);
        CHEQI(lt_nemit(&NM, &B), LT_OK);
        CHEQX(ordat(0x986u), (uint64_t)WV[k]);
    }
    PASS();
}
TH_REG("nv", 46, "a relaxed access carries the scope the IR asked for", nv46)

static void nv47(void)
{
    mkann(&B, LT_IR_LOAD, LT_IT_U32, LT_MPACK(LT_MO_WEAK, LT_MS_SYSTEM));
    lt_nini(&NM, "wk", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQX(ordat(0x981u), 0u);
    PASS();
}
TH_REG("nv", 47, "a weak access has no scope to carry", nv47)

static void nv48(void)
{
    static const uint8_t OD[4] = { LT_MO_ACQUIRE, LT_MO_RELEASE,
                                   LT_MO_ACQREL, LT_MO_SC };

    for (uint32_t k = 0; k < 4u; k++) {
        mkann(&B, LT_IR_LOAD, LT_IT_U32, LT_MPACK(OD[k], LT_MS_AGENT));
        lt_wclr();
        lt_nini(&NM, "ord", 1u);
        CHEQI(lt_nemit(&NM, &B), LT_OK);
        CHEQX(ordat(0x981u), 0x7u);
        CHEQX(fld(&NM, opat(&NM, 0x992u), 78u, 76u), 2u);
    }
    PASS();
}
TH_REG("nv", 48, "an ordering NVIDIA has no bit for is a barrier beside the access",
       nv48)

static void nv49(void)
{
    static const uint8_t SC[3] = { LT_MS_LANE, LT_MS_WAVE, LT_MS_CLUSTER };
    static const uint8_t WV[3] = { 0x5u, 0x5u, 0x7u };

    for (uint32_t k = 0; k < 3u; k++) {
        mkann(&B, LT_IR_STORE, LT_IT_U32, LT_MPACK(LT_MO_RELAXED, SC[k]));
        lt_wclr();
        lt_nini(&NM, "scp", 1u);
        CHEQI(lt_nemit(&NM, &B), LT_OK);
        CHEQX(ordat(0x986u), (uint64_t)WV[k]);
    }
    PASS();
}
TH_REG("nv", 49, "a scope NVIDIA does not name takes the narrowest that holds it",
       nv49)

static void nv50(void)
{
    mkann(&B, LT_IR_ATOMADD, LT_IT_U32, LT_MPACK(LT_MO_WEAK, LT_MS_LANE));
    lt_nini(&NM, "at", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQX(ordat(0x9A8u), 0x7u);

    mkann(&B, LT_IR_ATOMADD, LT_IT_U32, LT_MPACK(LT_MO_RELAXED, LT_MS_SYSTEM));
    lt_nini(&NM, "at", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQX(ordat(0x9A8u), 0xAu);
    PASS();
}
TH_REG("nv", 50, "an atomic the IR left weak is still strong at GPU scope",
       nv50)

static void nv51(void)
{
    uint32_t at;

    mkann(&B, LT_IR_SSTORE, LT_IT_U32, LT_MPACK(LT_MO_RELAXED, LT_MS_SYSTEM));
    lt_nini(&NM, "sts", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    at = opat(&NM, 0x388u);
    CHECK(at < NM.clen);
    CHEQX(fld(&NM, at, 79u, 78u), 0u);
    PASS();
}
TH_REG("nv", 51, "a shared access has no strength field to write", nv51)


static lt_vmap_t GVM;
static lt_glow_t GLW;

static const lt_gkd_t GKD = { 0u, 0u, 0x0008u, 0u, 0x84u, 40u, 0u, 0u };

static uint32_t mbrat(const uint32_t *w, uint32_t ndw)
{
    static uint8_t code[16];

    memcpy(code, w, ndw * 4u);
    lt_bini(&B);
    lt_vini(&GVM);
    lt_glini(&GLW, &B, &GVM, LT_G_GFX942);
    if (lt_gkern(&GLW, code, ndw * 4u, &GKD) != LT_OK) return 0xFFFFu;
    lt_nini(&NM, "gfen", 1u);
    if (lt_nemit(&NM, &B) != LT_OK) return 0xFFFEu;
    return (uint32_t)fld(&NM, opat(&NM, 0x992u), 78u, 76u);
}

static void nv52(void)
{
    static const uint32_t SYS[2] = { 0xE0A4C000u, 0u };  /* per llvm-mc gfx942 */
    static const uint32_t GRP[2] = { 0xE0A44000u, 0u };  /* per llvm-mc gfx942 */
    static const uint32_t AGT[2] = { 0xE0A48000u, 0u };  /* per llvm-mc gfx942 */

    CHEQX(mbrat(SYS, 2u), 3u);
    CHEQX(mbrat(AGT, 2u), 2u);
    CHEQX(mbrat(GRP, 2u), 0u);
    PASS();
}
TH_REG("nv", 52, "a gfx942 acquire reaches the card at the scope its bits ask for",
       nv52)

static void nv53(void)
{
    mkann(&B, LT_IR_LOAD, LT_IT_U32, LT_MPACK(LT_MO_ACQUIRE, LT_MS_SYSTEM));
    lt_nini(&NM, "acq", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHECK(opat(&NM, 0x992u) > opat(&NM, 0x981u));

    mkann(&B, LT_IR_STORE, LT_IT_U32, LT_MPACK(LT_MO_RELEASE, LT_MS_SYSTEM));
    lt_nini(&NM, "rel", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHECK(opat(&NM, 0x992u) < opat(&NM, 0x986u));
    PASS();
}
TH_REG("nv", 53, "the barrier falls on the side the ordering asks for", nv53)

static void nv54(void)
{
    mkann(&B, LT_IR_ATOMADD, LT_IT_U32, LT_MPACK(LT_MO_ACQREL, LT_MS_AGENT));
    lt_nini(&NM, "ar", 1u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQX(ordat(0x9A8u), 0x7u);
    CHECK(opat(&NM, 0x992u) < opat(&NM, 0x9A8u));
    CHECK(nbar(&NM) == 2u);
    PASS();
}
TH_REG("nv", 54, "an acqrel atomic is barriered on both sides", nv54)

static uint32_t gacc(const uint32_t *w, uint32_t ndw, uint32_t op)
{
    static uint8_t code[64];

    memcpy(code, w, ndw * 4u);
    lt_bini(&B);
    lt_vini(&GVM);
    lt_glini(&GLW, &B, &GVM, LT_G_GFX942);
    if (lt_gkern(&GLW, code, ndw * 4u, &GKD) != LT_OK) return 0xFFFFu;
    lt_nini(&NM, "gacc", 2u);
    if (lt_nemit(&NM, &B) != LT_OK) return 0xFFFEu;
    return (uint32_t)fld(&NM, opat(&NM, op), 80u, 77u);
}

/* per llvm-mc gfx942 v_mov_b32_e32 */
#define NV_PRO 0x7E000280u, 0x7E020280u, 0x7E040280u

static void nv55(void)
{
    static const uint32_t at[6] = { NV_PRO, 0xDD088000u, 0x007F0200u,
                                    0xBF810000u };
    static const uint32_t a1[6] = { NV_PRO, 0xDF088000u, 0x007F0200u,
                                    0xBF810000u };
    static const uint32_t ld[6] = { NV_PRO, 0xDC508000u, 0x037F0000u,
                                    0xBF810000u };
    static const uint32_t l1[6] = { NV_PRO, 0xDE508000u, 0x037F0000u,
                                    0xBF810000u };

    CHEQX(gacc(at, 6u, 0x9A8u), 0x7u);
    CHEQX(gacc(a1, 6u, 0x9A8u), 0xAu);
    CHEQX(gacc(ld, 6u, 0x981u), 0x5u);
    CHEQX(gacc(l1, 6u, 0x981u), 0x7u);
    PASS();
}
TH_REG("nv", 55, "a gfx942 atomic reaches the card at the scope its bits ask for",
       nv55)

static void nv56(void)
{
    lt_bini(&B);
    for (uint32_t i = 0; i < LT_NV_NOIX; i++)
        CHEQI(lt_bemit(&B, LT_IR_NOP, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);
    CHEQI(lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u), LT_OK);

    lt_wclr();
    lt_nini(&NM, "long", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_EHOLE);
    CHNE(lt_wat(0), NULL);
    CHEQI(lt_wat(0)->code, LT_W_TOOIDX);
    CHEQ(lt_wat(0)->a, LT_NV_NOIX + 1u);
    PASS();
}
TH_REG("nv", 56, "a block past the host's sixteen-bit index is refused, not wrapped", nv56)

static void nv57(void)
{
    int32_t  p, l;
    uint32_t br;

    lt_bini(&B);
    p = kon(&B, 1, LT_IT_PRED);
    l = lt_bget(&B, "J", 1u);
    (void)lt_bemit(&B, LT_IR_PUSHEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_ANDEXEC, LT_IT_PRED, &p, 1u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_BRX, LT_IT_NONE, &l, 1u, 0, 0u);
    (void)kon(&B, 2, LT_IT_U32);
    CHEQI(lt_bmark(&B, "J", 1u), LT_OK);
    (void)lt_bemit(&B, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);

    lt_nini(&NM, "brx", 0u);
    CHEQI(lt_nemit(&NM, &B), LT_OK);
    CHEQ(nop(&NM, 0x945u), 1u);
    CHEQ(nop(&NM, 0x941u), 1u);
    br = opat(&NM, 0x947u);
    CHEQX(fld(&NM, br, 89u, 87u), (uint64_t)LT_NV_P0);
    CHEQX(fld(&NM, br, 14u, 12u), (uint64_t)LT_NV_PT);
    CHEQX(fld(&NM, br, 81u, 34u),
          (uint64_t)((opat(&NM, 0x941u) - br - 16u) / 4u));
    PASS();
}
TH_REG("nv", 57, "a branch on a clear EXEC bit parts the warp the way brc does", nv57)
