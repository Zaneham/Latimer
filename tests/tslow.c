/*
 * tslow.c — SASS lowering.
 *
 * Instructions are built here bit by bit, decoded, lowered and run on the
 * x86 back end, so what is checked is the answer rather than the shape of
 * the block.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_sass.h"
#include "lt_why.h"
#include "lt_x86.h"

static lt_blk_t   B;
static lt_vmap_t  VM;
static lt_slw_t   S;
static lt_skd_t   KD;
static lt_sinst_t I;
static uint64_t   W[2];
static lt_stgt_t  SM = LT_S_SM70;

static uint64_t P[16];
static uint32_t OUT[8];
static uint8_t  CODE[512];

/* ---- Encoding ---- */

static void clr(void)
{
    W[0] = 0;
    W[1] = 0;
}

static void put(uint32_t hb, uint32_t lb, uint64_t v)
{
    for (uint32_t b = lb; b <= hb; b++) {
        uint64_t bit = (v >> (b - lb)) & 1ull;
        uint32_t i = b >> 6, s = b & 63u;
        W[i] = (W[i] & ~(1ull << s)) | (bit << s);
    }
}

static void ins(uint32_t op, uint32_t form)
{
    clr();
    put(11, 0, (uint64_t)op | ((uint64_t)form << 9));
    put(14, 12, 7u);
}

static void mvi(uint32_t form)
{
    ins(0x002, form);
    put(75, 72, 15u);
}

static void dst(uint32_t n)  { put(23, 16, n); }
static void areg(uint32_t n) { put(31, 24, n); }
static void breg(uint32_t n) { put(39, 32, n); }
static void creg(uint32_t n) { put(71, 64, n); }
static void bimm(uint32_t v) { put(63, 32, v); }

static void bcb(uint32_t bank, uint32_t off)
{
    put(53, 38, off);
    put(58, 54, bank);
}

static void addf(void)
{
    put(79, 77, 7u); put(80, 80, 1u);
    put(89, 87, 7u); put(90, 90, 1u);
    put(83, 81, 7u); put(86, 84, 7u);
}

/* ---- Lowering ---- */

static void begin(void)
{
    SM = LT_S_SM70;
    lt_bini(&B);
    lt_vini(&VM);
    memset(&KD, 0, sizeof KD);
    KD.cbank = 0u;
    KD.cbase = 0x160u;
    KD.psize = 64u;
    lt_slini(&S, &B, &VM, SM, &KD);
    (void)lt_slpre(&S);
}

static void begin89(void)
{
    begin();
    SM = LT_S_SM89;
    lt_slini(&S, &B, &VM, SM, &KD);
    (void)lt_slpre(&S);
}

static lt_res_t low(uint32_t at)
{
    lt_res_t rc = lt_sdec(&I, W[0], W[1], SM);

    if (rc != LT_OK) return rc;
    return lt_slem(&S, &I, at);
}

static void movi(uint32_t r, uint32_t v)
{
    mvi(4); dst(r); bimm(v);
    (void)low(0);
}

static void movcb(uint32_t r, uint32_t off)
{
    mvi(5); dst(r); bcb(0u, off);
    (void)low(0);
}

static void stg(uint32_t ra, uint32_t rb)
{
    if (SM == LT_S_SM70) {
        ins(0x386, 0); areg(ra); breg(rb);
        put(72, 72, 1u); put(75, 73, 4u);
    } else {
        ins(0x986, 0); areg(ra); breg(rb);
        put(90, 90, 1u); put(75, 73, 4u);
        put(69, 64, 63u); put(91, 91, 1u);
    }
    (void)low(0);
}

static void sexit(void)
{
    ins(0x94d, 0); put(89, 87, 7u);
    (void)low(0);
}

/* ---- Running ---- */

static lt_lnch_t LN;

static int runs(void)
{
    if (lt_bfix(&B) != LT_OK) return 0;
    if (!th_emit(&B)) return 0;

    memset(&LN, 0, sizeof LN);
    P[0] = (uint64_t)(uintptr_t)OUT;
    LN.arg[0] = (uint64_t)(uintptr_t)P;
    LN.lsz[0] = 1u;
    LN.gsz[0] = 1u;
    return th_go(&LN);
}

static int store2(uint32_t rb)
{
    movcb(4u, 0x160u);
    movcb(5u, 0x164u);
    stg(4u, rb);
    sexit();
    return runs();
}

static int store(void)
{
    return store2(0u);
}

static uint32_t count(uint32_t op)
{
    uint32_t n = 0;

    for (uint32_t k = 0; k < B.nins; k++)
        if (B.ins[k].op == op) n++;
    return n;
}

static int64_t rmof(uint32_t op)
{
    for (uint32_t k = 0; k < B.nins; k++)
        if (B.ins[k].op == op) return B.ins[k].imm;
    return -1;
}

/* ---- Tables ---- */

static void slow01(void)
{
    CHNE(lt_sass_lsrc, NULL);
    CHECK(strncmp(lt_sass_lsrc, "nak-mesa-", 9) == 0);
    CHNE(lt_sass_srsrc, NULL);
    CHECK(strncmp(lt_sass_srsrc, "nak-mesa-", 9) == 0);
    CHNE(lt_sass_lrulen, 0u);
    CHNE(lt_sass_sregn, 0u);
    PASS();
}
TH_REG("slow", 1, "the rules name the Mesa commit they came from", slow01)

static void slow02(void)
{
    static const char *const inc[11] = { "s2r", "imad64", "lop3", "shf",
                                         "f2i", "i2f", "uldc", "i2fc",
                                         "plop3", "f2f", "frnd" };

    for (uint32_t k = 0; k < lt_sass_lrulen; k++) {
        int seen = 0;

        for (uint32_t j = 0; j < lt_sinsn; j++)
            if (strcmp(lt_sins[j].mnem, lt_sass_lrule[k].base) == 0) seen = 1;
        CHECK(seen);
        for (uint32_t j = 0; j < 11u; j++)
            CHECK(strcmp(lt_sass_lrule[k].base, inc[j]) != 0);
    }
    PASS();
}
TH_REG("slow", 2, "every rule names a decodable instruction", slow02)

static void slow03(void)
{
    for (uint32_t k = 0; k < lt_sass_sregn; k++) {
        CHECK(lt_sass_sreg[k].sr < 14u);
        for (uint32_t j = 0; j < k; j++)
            CHNE(lt_sass_sreg[j].idx, lt_sass_sreg[k].idx);
    }
    PASS();
}
TH_REG("slow", 3, "no s2r index is claimed twice", slow03)

/* ---- Instructions ---- */

static void slow04(void)
{
    begin();
    ins(0x919, 0); dst(5u); put(79, 72, 0x21u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_SREG), 1u);

    for (uint32_t k = 0; k < B.nins; k++)
        if (B.ins[k].op == LT_IR_SREG) CHEQI(B.ins[k].imm, LT_SR_LID_X);

    ins(0x919, 0); dst(6u); put(79, 72, 0x40u);
    CHEQI(low(16u), LT_EHOLE);
    PASS();
}
TH_REG("slow", 4, "s2r becomes a special register, and an unknown one refuses", slow04)

static void slow05(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 7u);
    movi(2u, 11u);
    movi(3u, 100u);
    ins(0x010, 1); dst(0u); areg(1u); breg(2u); creg(3u); addf();
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 118u);
    PASS();
}
TH_REG("slow", 5, "iadd3 adds three sources and reaches memory", slow05)

static void slow06(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 6u);
    movi(2u, 7u);
    movi(3u, 5u);
    ins(0x024, 1); dst(0u); areg(1u); breg(2u); creg(3u); put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 47u);
    PASS();
}
TH_REG("slow", 6, "imad multiplies then adds", slow06)

static void slow07(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 3u);
    movi(2u, 100u);
    ins(0x011, 1); dst(0u); areg(1u); breg(2u); creg(255u);
    put(79, 75, 4u); put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 148u);
    PASS();
}
TH_REG("slow", 7, "lea shifts the first source then adds the second", slow07)

static void slow08(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 0x40400000u);
    movi(2u, 0x40800000u);
    ins(0x021, 1); dst(0u); areg(1u); breg(2u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x40E00000u);
    PASS();
}
TH_REG("slow", 8, "fadd in the register form adds source one", slow08)

static void slow09(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 0x40400000u);
    ins(0x021, 2); dst(0u); areg(1u); bimm(0x40800000u); creg(255u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x40E00000u);
    PASS();
}
TH_REG("slow", 9, "fadd in the immediate form adds source two", slow09)

/* ---- lop3 ---- */

static uint32_t lref(uint32_t lut, uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t r = 0;

    for (uint32_t k = 0; k < 32u; k++) {
        uint32_t x = (((a >> k) & 1u) << 2) | (((b >> k) & 1u) << 1)
                   | ((c >> k) & 1u);
        r |= ((lut >> x) & 1u) << k;
    }
    return r;
}

static int lop(uint32_t lut, uint32_t a, uint32_t b, uint32_t c)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    movi(3u, c);
    ins(0x012, 1); dst(0u); areg(1u); breg(2u); creg(3u);
    put(79, 72, lut); put(83, 81, 7u); put(89, 87, 7u); put(90, 90, 1u);
    if (low(0) != LT_OK) return 0;
    return store();
}

static void slow10(void)
{
    TH_NEEDHOST();
    for (uint32_t lut = 0; lut < 256u; lut++) {
        CHECK(lop(lut, 0xF0F0F0F0u, 0xCCCCCCCCu, 0xAAAAAAAAu));
        CHEQX(OUT[0], lref(lut, 0xF0F0F0F0u, 0xCCCCCCCCu, 0xAAAAAAAAu));
    }
    PASS();
}
TH_REG("slow", 10, "every one of the 256 lop3 tables is synthesised right", slow10)

static void slow11(void)
{
    TH_NEEDHOST();
    static const uint32_t v[3] = { 0x12345678u, 0x9ABCDEF0u, 0x0F0F1E1Eu };

    for (uint32_t lut = 0; lut < 256u; lut++) {
        CHECK(lop(lut, v[0], v[1], v[2]));
        CHEQX(OUT[0], lref(lut, v[0], v[1], v[2]));
    }
    PASS();
}
TH_REG("slow", 11, "and again on operands that share no bit pattern", slow11)

/* ---- shf ---- */

static void slow12(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 0x000ABCDEu);
    ins(0x019, 4); dst(0u); areg(1u); bimm(4u); creg(255u);
    put(74, 73, 3u); put(75, 75, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x00ABCDE0u);
    PASS();
}
TH_REG("slow", 12, "shf left is a shift when the high source is zero", slow12)

static void slow13(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 0xFF000000u);
    ins(0x019, 4); dst(0u); areg(255u); bimm(31u); creg(1u);
    put(74, 73, 2u); put(75, 75, 1u); put(76, 76, 1u); put(80, 80, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0xFFFFFFFFu);
    PASS();
}
TH_REG("slow", 13, "shf right high on a signed pair sign extends", slow13)

static void slow14(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 0x0000000Fu);
    movi(2u, 0xF0000000u);
    ins(0x019, 4); dst(0u); areg(2u); bimm(8u); creg(1u);
    put(74, 73, 1u); put(75, 75, 1u); put(76, 76, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x0FF00000u);
    PASS();
}
TH_REG("slow", 14, "shf right is a funnel across both sources", slow14)

/* ---- Wide multiply and the constant bank ---- */

static void slow15(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 0x10000u);
    movi(2u, 0x10000u);
    movi(4u, 5u);
    movi(5u, 0u);
    ins(0x025, 1); dst(0u); areg(1u); breg(2u); creg(4u); put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 5u);

    begin();
    movi(1u, 0x10000u);
    movi(2u, 0x10000u);
    movi(4u, 5u);
    movi(5u, 0u);
    ins(0x025, 1); dst(6u); areg(1u); breg(2u); creg(4u); put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    mvi(1); dst(0u); breg(7u);
    CHEQI(low(16u), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 1u);
    PASS();
}
TH_REG("slow", 15, "imad wide keeps the high half of the product", slow15)
static uint32_t wcarry(uint32_t cl, uint32_t ch)
{
    begin();
    movi(1u, 0xFFFFFFFFu);
    movi(2u, 0xFFFFFFFFu);
    movi(4u, cl);
    movi(5u, ch);
    movi(8u, 0u);
    movi(9u, 1u);
    ins(0x025, 1); dst(6u); areg(1u); breg(2u); creg(4u); put(83, 81, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    ins(0x007, 1); dst(0u); areg(9u); breg(8u); put(89, 87, 0u);
    if (low(16u) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow73(void)
{
    TH_NEEDHOST();
    CHEQX(wcarry(0xFFFFFFFFu, 0xFFFFFFFFu), 1u);
    CHEQX(wcarry(0u, 0u), 0u);
    PASS();
}
TH_REG("slow", 73, "imad wide hands its carry to the predicate", slow73)


static void slow16(void)
{
    TH_NEEDHOST();
    begin();
    movcb(0u, 0x164u);
    CHECK(store());
    CHEQX(OUT[0], (uint32_t)(((uint64_t)(uintptr_t)OUT) >> 32));

    begin();
    mvi(5); dst(0u); bcb(0u, 0x100u);
    CHEQI(low(0), LT_EHOLE);

    begin();
    mvi(5); dst(0u); bcb(1u, 0x160u);
    CHEQI(low(0), LT_EHOLE);

    begin();
    mvi(5); dst(0u); bcb(0u, 0x1A0u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 16, "the constant bank is the parameter block and nothing else", slow16)

/* ---- Predication ---- */

static void setp(uint32_t p, uint32_t cmp, uint32_t ra, uint32_t rb)
{
    ins(0x00c, 1); areg(ra); breg(rb);
    put(78, 76, cmp); put(83, 81, p); put(86, 84, 7u); put(89, 87, 7u);
    (void)low(0);
}

static void slow17(void)
{
    TH_NEEDHOST();
    begin();
    movi(0u, 1u);
    movi(1u, 9u);
    setp(0u, 5u, 1u, 255u);
    ins(0x010, 1); dst(0u); areg(1u); breg(255u); creg(255u); addf();
    put(14, 12, 0u);
    CHEQI(low(16u), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 9u);

    begin();
    movi(0u, 1u);
    movi(1u, 9u);
    setp(0u, 5u, 1u, 255u);
    ins(0x010, 1); dst(0u); areg(1u); breg(255u); creg(255u); addf();
    put(14, 12, 0u); put(15, 15, 1u);
    CHEQI(low(16u), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 1u);
    PASS();
}
TH_REG("slow", 17, "a predicate guards the write and its negation skips it", slow17)

static void slow18(void)
{
    TH_NEEDHOST();
    begin();
    movi(0u, 7u);
    ins(0x010, 1); dst(0u); areg(255u); breg(255u); creg(255u); addf();
    put(14, 12, 7u); put(15, 15, 1u);
    CHEQI(low(16u), LT_OK);
    CHEQI(count(LT_IR_IADD), 0u);
    CHECK(store());
    CHEQI(OUT[0], 7u);
    PASS();
}
TH_REG("slow", 18, "a never true predicate lowers to nothing at all", slow18)

/* ---- A whole kernel ---- */

static void word(uint32_t at)
{
    memcpy(CODE + at, W, 16u);
}

static void slow19(void)
{
    TH_NEEDHOST();
    lt_res_t rc;

    memset(CODE, 0, sizeof CODE);

    mvi(4); dst(1u); bimm(1u);                       word(0x00u);
    mvi(4); dst(2u); bimm(10u);                      word(0x10u);
    ins(0x010, 1); dst(1u); areg(1u); breg(2u); creg(255u);
    addf();                                                 word(0x20u);
    ins(0x00c, 4); areg(1u); bimm(100u);
    put(78, 76, 1u); put(83, 81, 0u); put(86, 84, 7u);
    put(89, 87, 7u);                                        word(0x30u);
    ins(0x947, 0); put(89, 87, 0u);
    put(81, 34, (uint64_t)(-12) & 0xFFFFFFFFFFFFull);       word(0x40u);
    mvi(5); dst(4u); bcb(0u, 0x160u);                word(0x50u);
    mvi(5); dst(5u); bcb(0u, 0x164u);                word(0x60u);
    ins(0x386, 0); areg(4u); breg(1u);
    put(72, 72, 1u); put(75, 73, 4u);                       word(0x70u);
    ins(0x94d, 0); put(89, 87, 7u);                         word(0x80u);

    lt_bini(&B);
    lt_vini(&VM);
    memset(&KD, 0, sizeof KD);
    KD.cbase = 0x160u;
    KD.psize = 64u;
    lt_slini(&S, &B, &VM, LT_S_SM70, &KD);

    rc = lt_slkrn(&S, CODE, 0x90u);
    CHEQI(rc, LT_OK);
    CHEQI(count(LT_IR_EXIT), 1u);
    CHEQI(count(LT_IR_BRC), 1u);
    CHNE(B.nlbl, 0u);

    OUT[0] = 0u;
    CHECK(runs());
    CHEQI(OUT[0], 101u);
    PASS();
}
TH_REG("slow", 19, "a loop with a backward branch runs to its fixed point", slow19)

/* ---- Refusals ---- */

static void slow20(void)
{
    begin();
    ins(0x021, 1); dst(0u); areg(1u); breg(2u); put(77, 77, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_FADD), 1u);
    CHEQI(count(LT_IR_FSAT), 1u);

    begin();
    ins(0x021, 1); dst(0u); areg(1u); breg(2u); put(80, 80, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_FFTZ), 3u);
    CHEQI(count(LT_IR_FADD), 1u);
    CHEQI(count(LT_IR_FSAT), 0u);

    begin();
    ins(0x021, 1); dst(0u); areg(1u); breg(2u);
    put(77, 77, 1u); put(80, 80, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_FFTZ), 3u);
    CHEQI(count(LT_IR_FSAT), 1u);
    PASS();
}
TH_REG("slow", 20, "saturation is a clamp on the result, flush to zero is not", slow20)

static void slow100(void)
{
    static const uint8_t WANT[4] = {
        LT_RM_RNE, LT_RM_RTN, LT_RM_RTP, LT_RM_RTZ
    };

    for (uint32_t r = 0; r < 4u; r++) {
        begin();
        ins(0x021, 1); dst(0u); areg(1u); breg(2u); put(79, 78, r);
        CHEQI(low(0), LT_OK);
        CHEQI(count(LT_IR_FADD), 1u);
        CHEQI(rmof(LT_IR_FADD), (int64_t)WANT[r]);

        begin();
        ins(0x020, 1); dst(0u); areg(1u); breg(2u);
        put(86, 84, 4u); put(79, 78, r);
        CHEQI(low(0), LT_OK);
        CHEQI(rmof(LT_IR_FMUL), (int64_t)WANT[r]);

        begin();
        ins(0x023, 1); dst(0u); areg(1u); breg(2u); creg(3u); put(79, 78, r);
        CHEQI(low(0), LT_OK);
        CHEQI(rmof(LT_IR_FMA), (int64_t)WANT[r]);
    }
    PASS();
}
TH_REG("slow", 100, "the four rounding modes reach fadd, fmul and ffma", slow100)

static void slow101(void)
{
    for (uint32_t r = 1u; r < 3u; r++) {
        begin();
        ins(0x021, 1); dst(0u); areg(1u); breg(2u);
        put(79, 78, r); put(80, 80, 1u);
        CHEQI(low(0), LT_EHOLE);
    }

    begin();
    ins(0x021, 1); dst(0u); areg(1u); breg(2u);
    put(79, 78, 3u); put(80, 80, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(rmof(LT_IR_FADD), (int64_t)LT_RM_RTZ);
    PASS();
}
TH_REG("slow", 101, "flush to zero and a directed rounding have no source", slow101)

static void slow21(void)
{
    begin();
    ins(0x381, 0); dst(0u); areg(2u); put(72, 72, 1u);
    put(75, 73, 6u); put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_LOAD), 2u);

    begin();
    ins(0x381, 0); dst(0u); areg(2u); put(72, 72, 1u);
    put(75, 73, 4u); put(83, 81, 0u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 21, "a 128 bit load is two, and a predicated one refuses", slow21)

static void slow22(void)
{
    begin();
    ins(0x108, 1); dst(0u); breg(1u); put(79, 74, 9u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_FTANH), 1u);

    begin();
    ins(0x00c, 1); areg(1u); breg(2u);
    put(78, 76, 2u); put(83, 81, 0u);
    put(86, 84, 1u); put(89, 87, 7u);
    CHEQI(low(0), LT_EHOLE);

    begin();
    ins(0x010, 1); dst(0u); areg(1u); breg(2u); creg(3u); addf();
    put(83, 81, 0u);
    CHEQI(low(0), LT_OK);
    CHEQX(count(LT_IR_CMP), 1u);
    PASS();
}
TH_REG("slow", 22, "tanh lowers, a compare with two destinations refuses, a carry over three sources lowers", slow22)

static void slow23(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 0x40800000u);
    ins(0x108, 1); dst(0u); breg(1u); put(79, 74, 8u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x40000000u);

    begin();
    movi(1u, 0x40800000u);
    ins(0x108, 1); dst(0u); breg(1u); put(79, 74, 4u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x3E800000u);
    PASS();
}
TH_REG("slow", 23, "mufu picks its function out of a field", slow23)

static void slow24(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 5u);
    movi(2u, 9u);
    setp(0u, 1u, 1u, 2u);
    ins(0x007, 1); dst(0u); areg(1u); breg(2u); put(89, 87, 0u);
    CHEQI(low(16u), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 5u);

    begin();
    movi(1u, 5u);
    movi(2u, 9u);
    setp(0u, 1u, 2u, 1u);
    ins(0x007, 1); dst(0u); areg(1u); breg(2u); put(89, 87, 0u);
    CHEQI(low(16u), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 9u);
    PASS();
}
TH_REG("slow", 24, "sel takes the first source when the predicate holds", slow24)

/* ---- Comparisons ---- */

static uint32_t seenp(uint32_t p, uint32_t at)
{
    movi(6u, 1u);
    movi(7u, 0u);
    ins(0x007, 1); dst(0u); areg(6u); breg(7u); put(89, 87, p);
    if (low(at) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static uint32_t seen(uint32_t at)
{
    return seenp(0u, at);
}

static uint32_t iset(uint32_t cmp, uint32_t sgn, uint32_t a, uint32_t b)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    ins(0x00c, 1); areg(1u); breg(2u);
    put(78, 76, cmp); put(73, 73, sgn);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 7u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    return seen(16u);
}

static uint32_t iref(uint32_t cmp, uint32_t sgn, uint32_t a, uint32_t b)
{
    int32_t x = (int32_t)a, y = (int32_t)b;

    if (sgn != 0u)
        return (uint32_t)(cmp == 1u ? x <  y : cmp == 2u ? x == y :
                          cmp == 3u ? x <= y : cmp == 4u ? x >  y :
                          cmp == 5u ? x != y : x >= y);
    return (uint32_t)(cmp == 1u ? a <  b : cmp == 2u ? a == b :
                      cmp == 3u ? a <= b : cmp == 4u ? a >  b :
                      cmp == 5u ? a != b : a >= b);
}

static void slow25(void)
{
    TH_NEEDHOST();
    static const uint32_t v[6] = { 1u, 2u, 0u, 0xFFFFFFFFu, 0x80000000u,
                                   0x7FFFFFFFu };

    for (uint32_t cmp = 1u; cmp <= 6u; cmp++)
        for (uint32_t sgn = 0u; sgn < 2u; sgn++)
            for (uint32_t j = 0; j < 6u; j++)
                for (uint32_t k = 0; k < 6u; k++)
                    CHEQX(iset(cmp, sgn, v[j], v[k]),
                          iref(cmp, sgn, v[j], v[k]));
    PASS();
}
TH_REG("slow", 25, "every integer compare agrees on both signednesses", slow25)

static uint32_t fb(float f)
{
    uint32_t u;

    memcpy(&u, &f, 4u);
    return u;
}

static uint32_t fset(uint32_t cmp, uint32_t a, uint32_t b)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    ins(0x00b, 1); areg(1u); breg(2u);
    put(79, 76, cmp);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 7u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    return seen(16u);
}

static uint32_t fref(uint32_t cmp, float x, float y)
{
    int un = (x != x) || (y != y);

    switch (cmp) {
    case 1u:  return (uint32_t)(x <  y);
    case 2u:  return (uint32_t)(x == y);
    case 3u:  return (uint32_t)(x <= y);
    case 4u:  return (uint32_t)(x >  y);
    case 5u:  return (uint32_t)(!un && x != y);
    case 6u:  return (uint32_t)(x >= y);
    case 7u:  return (uint32_t)(!un);
    case 8u:  return (uint32_t)un;
    case 9u:  return (uint32_t)(un || x <  y);
    case 10u: return (uint32_t)(un || x == y);
    case 11u: return (uint32_t)(un || x <= y);
    case 12u: return (uint32_t)(un || x >  y);
    case 13u: return (uint32_t)(un || x != y);
    default:  return (uint32_t)(un || x >= y);
    }
}

static void slow26(void)
{
    TH_NEEDHOST();
    static const float v[5] = { 1.0f, 2.0f, -1.0f, 0.0f, 0.0f };
    uint32_t w[5];

    for (uint32_t k = 0; k < 5u; k++) w[k] = fb(v[k]);
    w[4] = 0x7FC00000u;

    for (uint32_t cmp = 1u; cmp <= 14u; cmp++)
        for (uint32_t j = 0; j < 5u; j++)
            for (uint32_t k = 0; k < 5u; k++) {
                float x, y;

                memcpy(&x, &w[j], 4u);
                memcpy(&y, &w[k], 4u);
                CHEQX(fset(cmp, w[j], w[k]), fref(cmp, x, y));
            }
    PASS();
}
TH_REG("slow", 26, "every float compare agrees, unordered ones included", slow26)

/* ---- Widths ---- */

static void stgw(uint32_t ra, uint32_t rb, uint32_t off, uint32_t ty)
{
    ins(0x386, 0); areg(ra); breg(rb);
    put(72, 72, 1u); put(75, 73, ty); put(63, 40, off);
    (void)low(0);
}

static void ldgw(uint32_t rd, uint32_t ra, uint32_t off, uint32_t ty)
{
    ins(0x381, 0); dst(rd); areg(ra);
    put(72, 72, 1u); put(75, 73, ty); put(63, 40, off); put(83, 81, 7u);
    (void)low(0);
}

static uint32_t width(uint32_t ty, uint32_t v)
{
    begin();
    movcb(4u, 0x160u);
    movcb(5u, 0x164u);
    movi(0u, v);
    movi(1u, 0u);
    stgw(4u, 0u, 16u, ty);
    ldgw(2u, 4u, 16u, ty);
    stgw(4u, 2u, 0u, 4u);
    sexit();
    OUT[0] = 0xDEADBEEFu;
    if (!runs()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow27(void)
{
    TH_NEEDHOST();
    CHEQX(width(0u, 0x123456F8u), 0xF8u);
    CHEQX(width(1u, 0x123456F8u), 0xFFFFFFF8u);
    CHEQX(width(2u, 0x1234F678u), 0xF678u);
    CHEQX(width(3u, 0x1234F678u), 0xFFFFF678u);
    CHEQX(width(4u, 0x12345678u), 0x12345678u);
    CHEQX(width(5u, 0x12345678u), 0x12345678u);
    PASS();
}
TH_REG("slow", 27, "each load and store width keeps its own sign", slow27)

/* ---- Conversions ---- */

static uint32_t conv(uint32_t op, uint32_t sgn, uint32_t bit, uint32_t v)
{
    begin();
    movi(1u, v);
    ins(op, 1); dst(0u); breg(1u);
    put(bit, bit, sgn); put(76, 75, 2u); put(85, 84, 2u);
    if (op == 0x105u) { put(79, 78, 3u); put(77, 77, 1u); }
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow28(void)
{
    TH_NEEDHOST();
    CHEQX(conv(0x105u, 1u, 72u, fb(-3.5f)), 0xFFFFFFFDu);
    CHEQX(conv(0x105u, 0u, 72u, fb(3.5f)), 3u);
    CHEQX(conv(0x106u, 1u, 74u, 0xFFFFFFFFu), fb(-1.0f));
    CHEQX(conv(0x106u, 0u, 74u, 5u), fb(5.0f));
    PASS();
}
TH_REG("slow", 28, "f2i and i2f read their signedness out of a bit", slow28)

/* ---- The rest of the arithmetic ---- */

static void slow29(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, fb(3.0f));
    movi(2u, fb(7.0f));
    ins(0x009, 1); dst(0u); areg(1u); breg(2u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], fb(3.0f));

    begin();
    movi(1u, fb(3.0f));
    movi(2u, fb(7.0f));
    ins(0x009, 1); dst(0u); areg(1u); breg(2u);
    put(89, 87, 7u); put(90, 90, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], fb(7.0f));
    PASS();
}
TH_REG("slow", 29, "fmnmx is a minimum when its predicate holds", slow29)

static void slow30(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, fb(3.0f));
    movi(2u, fb(7.0f));
    ins(0x020, 1); dst(0u); areg(1u); breg(2u); put(86, 84, 4u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], fb(21.0f));

    begin();
    movi(1u, fb(3.0f));
    movi(2u, fb(7.0f));
    movi(3u, fb(2.0f));
    ins(0x023, 1); dst(0u); areg(1u); breg(2u); creg(3u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], fb(23.0f));
    PASS();
}
TH_REG("slow", 30, "fmul and ffma", slow30)

static void slow31(void)
{
    TH_NEEDHOST();
    begin();
    movcb(4u, 0x160u);
    movcb(5u, 0x164u);
    movi(0u, 5u);
    ins(0x3a8, 0); dst(255u); areg(4u); breg(0u);
    put(72, 72, 1u); put(83, 81, 7u); put(90, 87, 0u);
    CHEQI(low(0), LT_OK);
    sexit();
    OUT[0] = 100u;
    CHECK(runs());
    CHEQI(OUT[0], 105u);

    begin();
    movcb(4u, 0x160u);
    movcb(5u, 0x164u);
    movi(0u, 7u);
    ins(0x98e, 0); dst(255u); areg(4u); breg(0u);
    put(72, 72, 1u); put(89, 87, 0u);
    CHEQI(low(0), LT_OK);
    sexit();
    OUT[0] = 100u;
    CHECK(runs());
    CHEQI(OUT[0], 107u);
    PASS();
}
TH_REG("slow", 31, "atomg and red both add into memory", slow31)

static void slow32(void)
{
    TH_NEEDHOST();
    memset(CODE, 0, sizeof CODE);

    mvi(4); dst(1u); bimm(11u);                      word(0x00u);
    ins(0x947, 0); put(89, 87, 7u); put(81, 34, 4u);        word(0x10u);
    mvi(4); dst(1u); bimm(99u);                      word(0x20u);
    mvi(5); dst(4u); bcb(0u, 0x160u);                word(0x30u);
    mvi(5); dst(5u); bcb(0u, 0x164u);                word(0x40u);
    ins(0x386, 0); areg(4u); breg(1u);
    put(72, 72, 1u); put(75, 73, 4u);                       word(0x50u);
    ins(0x94d, 0); put(89, 87, 7u);                         word(0x60u);

    lt_bini(&B);
    lt_vini(&VM);
    memset(&KD, 0, sizeof KD);
    KD.cbase = 0x160u;
    KD.psize = 64u;
    lt_slini(&S, &B, &VM, LT_S_SM70, &KD);

    CHEQI(lt_slkrn(&S, CODE, 0x70u), LT_OK);
    CHEQI(count(LT_IR_BR), 1u);
    OUT[0] = 0u;
    CHECK(runs());
    CHEQI(OUT[0], 11u);
    PASS();
}
TH_REG("slow", 32, "an unconditional branch skips the instruction after it", slow32)

/* ---- From a container ---- */

static uint8_t  CB[8192];
static lt_img_t IM;

static void slow33(void)
{
    TH_NEEDHOST();
    uint32_t n;

    memset(CODE, 0, sizeof CODE);

    mvi(4); dst(1u); bimm(42u);                      word(0x00u);
    mvi(5); dst(4u); bcb(0u, 0x160u);                word(0x10u);
    mvi(5); dst(5u); bcb(0u, 0x164u);                word(0x20u);
    ins(0x386, 0); areg(4u); breg(1u);
    put(72, 72, 1u); put(75, 73, 4u);                       word(0x30u);
    ins(0x94d, 0); put(89, 87, 7u);                         word(0x40u);

    n = th_cub(CB, (uint32_t)sizeof CB, "addv", CODE, 0x50u, 0x168u, 0u, 0u);
    CHNE(n, 0u);
    CHEQI(lt_load(&IM, CB, n), LT_OK);
    CHEQI(lt_snkr(&IM), 1u);
    CHEQI(lt_skd(&KD, &IM, lt_sknm(&IM, 0), 0x160u), LT_OK);
    CHEQI(KD.psize, 8u);

    lt_bini(&B);
    lt_vini(&VM);
    lt_slini(&S, &B, &VM, LT_S_SM70, &KD);
    CHEQI(lt_slkrn(&S, IM.data + KD.code, KD.size), LT_OK);
    CHEQI(count(LT_IR_EXIT), 1u);

    OUT[0] = 0u;
    CHECK(runs());
    CHEQI(OUT[0], 42u);
    PASS();
}
TH_REG("slow", 33, "a cubin goes container to descriptor to IR to x86", slow33)

/* ---- Calls ---- */

#define TC_RETLO  56u
#define TC_RETHI  57u
#define TC_CALL   58u

static uint8_t  FCODE[256];
static uint8_t  CB2[16384];
static lt_img_t IM2;

static void fword(uint32_t at)
{
    memcpy(FCODE + at, W, 16u);
}

static void docall(uint32_t at)
{
    ins(0x143, 4); bimm(0u); word(at);
}

static void doret(uint32_t at)
{
    ins(0x150, 4); areg(20u); fword(at);
}

static void retaddr(uint32_t at, uint32_t site)
{
    mvi(4); dst(20u); bimm(0u); word(at);
    mvi(4); dst(21u); bimm(0u); word(at + 0x10u);
    (void)site;
}

static uint32_t build(const th_rel_t *rel, uint32_t nrel, uint32_t clen,
                      uint32_t flen)
{
    th_cub2_t d;

    memset(&d, 0, sizeof d);
    d.kn    = "caller";
    d.code  = CODE;
    d.clen  = clen;
    d.fnm   = "callee";
    d.fcode = FCODE;
    d.flen  = flen;
    d.rel   = rel;
    d.nrel  = nrel;
    d.cb0   = 0x168u;
    return th_cub2(CB2, (uint32_t)sizeof CB2, &d);
}

static int lower2(uint32_t n)
{
    if (n == 0u) return 0;
    if (lt_load(&IM2, CB2, n) != LT_OK) return 0;
    if (lt_skd(&KD, &IM2, "caller", 0x160u) != LT_OK) return 0;
    lt_bini(&B);
    lt_vini(&VM);
    lt_slini(&S, &B, &VM, LT_S_SM89, &KD);
    return 1;
}

static void slow87(void)
{
    TH_NEEDHOST();
    static const th_rel_t R[3] = {
        { 0x00u, TC_RETLO, 1u, 0x30 },
        { 0x10u, TC_RETHI, 1u, 0x30 },
        { 0x20u, TC_CALL,  2u, 0 }
    };
    uint32_t n;

    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);

    retaddr(0x00u, 0x30u);
    docall(0x20u);
    mvi(5); dst(4u); bcb(0u, 0x160u);           word(0x30u);
    mvi(5); dst(5u); bcb(0u, 0x164u);           word(0x40u);
    ins(0x986, 0); areg(4u); breg(1u);
    put(90, 90, 1u); put(75, 73, 4u);
    put(69, 64, 63u); put(91, 91, 1u);          word(0x50u);
    ins(0x94d, 0); put(89, 87, 7u);             word(0x60u);

    mvi(4); dst(1u); bimm(42u);                 fword(0x00u);
    doret(0x10u);

    n = build(R, 3u, 0x70u, 0x20u);
    CHECK(lower2(n));
    CHEQI(lt_slimg(&S, &IM2, "caller"), LT_OK);
    CHEQI(S.nfn, 2u);
    CHEQI(S.nsite, 1u);
    CHEQI(count(LT_IR_CALL), 0u);

    OUT[0] = 0u;
    CHECK(runs());
    CHEQI(OUT[0], 42u);
    PASS();
}
TH_REG("slow", 87, "a kernel calls a function in another section and gets its answer", slow87)

static void slow88(void)
{
    TH_NEEDHOST();
    static const th_rel_t R[6] = {
        { 0x10u, TC_RETLO, 1u, 0x40 },
        { 0x20u, TC_RETHI, 1u, 0x40 },
        { 0x30u, TC_CALL,  2u, 0 },
        { 0x40u, TC_RETLO, 1u, 0x70 },
        { 0x50u, TC_RETHI, 1u, 0x70 },
        { 0x60u, TC_CALL,  2u, 0 }
    };
    uint32_t n;

    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);

    mvi(4); dst(1u); bimm(0u);                  word(0x00u);
    retaddr(0x10u, 0x40u);
    docall(0x30u);
    retaddr(0x40u, 0x70u);
    docall(0x60u);
    mvi(5); dst(4u); bcb(0u, 0x160u);           word(0x70u);
    mvi(5); dst(5u); bcb(0u, 0x164u);           word(0x80u);
    ins(0x986, 0); areg(4u); breg(1u);
    put(90, 90, 1u); put(75, 73, 4u);
    put(69, 64, 63u); put(91, 91, 1u);          word(0x90u);
    ins(0x94d, 0); put(89, 87, 7u);             word(0xA0u);

    ins(0x010, 4); dst(1u); areg(1u); bimm(1u); creg(255u);
    put(79, 77, 7u); put(80, 80, 1u);
    put(89, 87, 7u); put(90, 90, 1u);
    put(83, 81, 7u); put(86, 84, 7u);           fword(0x00u);
    doret(0x10u);

    n = build(R, 6u, 0xB0u, 0x20u);
    CHECK(lower2(n));
    CHEQI(lt_slimg(&S, &IM2, "caller"), LT_OK);
    CHEQI(S.nfn, 2u);
    CHEQI(S.nsite, 2u);

    OUT[0] = 0u;
    CHECK(runs());
    CHEQI(OUT[0], 2u);
    PASS();
}
TH_REG("slow", 88, "two sites share one copy of the callee and each return lands home", slow88)

static void slow89(void)
{
    static const th_rel_t R[3] = {
        { 0x00u, TC_RETLO, 1u, 0x30 },
        { 0x10u, TC_RETHI, 1u, 0x30 },
        { 0x20u, TC_CALL,  1u, 0 }
    };
    uint32_t n;

    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);

    retaddr(0x00u, 0x30u);
    docall(0x20u);
    ins(0x94d, 0); put(89, 87, 7u);             word(0x30u);
    ins(0x94d, 0); put(89, 87, 7u);             fword(0x00u);

    n = build(R, 3u, 0x40u, 0x10u);
    CHECK(lower2(n));
    lt_wclr();
    CHNE(lt_slimg(&S, &IM2, "caller"), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_RECURSE);
    PASS();
}
TH_REG("slow", 89, "a kernel that calls itself is refused by name", slow89)

static void slow90(void)
{
    uint32_t n;

    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);

    ins(0x143, 1); areg(20u); breg(4u);         word(0x00u);
    ins(0x94d, 0); put(89, 87, 7u);             word(0x10u);
    ins(0x94d, 0); put(89, 87, 7u);             fword(0x00u);

    n = build(NULL, 0u, 0x20u, 0x10u);
    CHECK(lower2(n));
    lt_wclr();
    CHNE(lt_slimg(&S, &IM2, "caller"), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_INDCALL);
    PASS();
}
TH_REG("slow", 90, "a call through a register says so rather than guessing", slow90)

static void slow91(void)
{
    uint32_t n;

    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);

    docall(0x00u);
    ins(0x94d, 0); put(89, 87, 7u);             word(0x10u);
    ins(0x94d, 0); put(89, 87, 7u);             fword(0x00u);

    n = build(NULL, 0u, 0x20u, 0x10u);
    CHECK(lower2(n));
    lt_wclr();
    CHNE(lt_slimg(&S, &IM2, "caller"), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_NOCALLEE);
    PASS();
}
TH_REG("slow", 91, "a call with no relocation naming its target is refused", slow91)

static void slow92(void)
{
    uint32_t n;

    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);

    docall(0x00u);
    ins(0x94d, 0); put(89, 87, 7u);             word(0x10u);
    ins(0x94d, 0); put(89, 87, 7u);             fword(0x00u);

    n = build(NULL, 0u, 0x20u, 0x10u);
    CHECK(lower2(n));
    lt_wclr();
    CHNE(lt_slkrn(&S, CODE, 0x20u), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_NOIMAGE);
    PASS();
}
TH_REG("slow", 92, "without the image a call cannot say where it goes", slow92)

static void slow93(void)
{
    TH_NEEDHOST();
    static const th_rel_t R[3] = {
        { 0x00u, TC_RETLO, 1u, 0x30 },
        { 0x10u, TC_RETHI, 1u, 0x30 },
        { 0x20u, TC_CALL,  2u, 0 }
    };
    uint32_t n;

    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);

    retaddr(0x00u, 0x30u);
    docall(0x20u);
    mvi(5); dst(4u); bcb(0u, 0x160u);           word(0x30u);
    mvi(5); dst(5u); bcb(0u, 0x164u);           word(0x40u);
    ins(0x986, 0); areg(4u); breg(20u);
    put(90, 90, 1u); put(75, 73, 4u);
    put(69, 64, 63u); put(91, 91, 1u);          word(0x50u);
    ins(0x94d, 0); put(89, 87, 7u);             word(0x60u);

    mvi(4); dst(1u); bimm(7u);                  fword(0x00u);
    doret(0x10u);

    n = build(R, 3u, 0x70u, 0x20u);
    CHECK(lower2(n));
    CHEQI(lt_slimg(&S, &IM2, "caller"), LT_OK);

    OUT[0] = 0u;
    CHECK(runs());
    CHEQI(OUT[0], 0x30u);
    PASS();
}
TH_REG("slow", 93, "the return address is the offset of the instruction after the call", slow93)

/* ---- The uniform datapath ---- */

static void slow34(void)
{
    TH_NEEDHOST();
    begin89();
    ins(0x082, 4); put(21, 16, 4u); bimm(42u);
    CHEQI(low(0), LT_OK);
    mvi(6); dst(0u); put(37, 32, 4u);
    CHEQI(low(16u), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 42u);
    PASS();
}
TH_REG("slow", 34, "umov writes the uniform file and a mov reads it back", slow34)

static void slow35(void)
{
    TH_NEEDHOST();
    begin89();
    ins(0xab9, 0); put(21, 16, 6u); put(53, 38, 0x160u); put(58, 54, 0u);
    put(75, 73, 4u);
    CHEQI(low(0), LT_OK);
    mvi(6); dst(0u); put(37, 32, 6u);
    CHEQI(low(16u), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], (uint32_t)(uintptr_t)OUT);
    PASS();
}
TH_REG("slow", 35, "uldc pulls a parameter into a uniform register", slow35)

static void slow36(void)
{
    begin89();
    ins(0xab9, 0); put(21, 16, 6u); put(53, 38, 0x40u); put(58, 54, 0u);
    put(75, 73, 4u);
    CHEQI(low(0), LT_EHOLE);

    begin89();
    ins(0xab9, 0); put(21, 16, 6u); put(53, 38, 0x160u); put(58, 54, 0u);
    put(75, 73, 6u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 36, "uldc at no known offset, or wider than a pair, refuses", slow36)

static void slow38(void)
{
    TH_NEEDHOST();
    begin89();
    mvi(5); dst(0u); bcb(0u, 0u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_SREG), 1u);
    for (uint32_t k = 0; k < B.nins; k++)
        if (B.ins[k].op == LT_IR_SREG) CHEQI(B.ins[k].imm, LT_SR_LSZ_X);
    CHECK(store());
    CHEQI(OUT[0], 1u);
    PASS();
}
TH_REG("slow", 38, "the bank below the parameters is the launch, not memory", slow38)

static void slow39(void)
{
    TH_NEEDHOST();
    begin89();
    ins(0xab9, 0); put(21, 16, 4u); put(53, 38, 0x118u); put(58, 54, 0u);
    put(75, 73, 4u);
    CHEQI(low(0), LT_OK);
    mvi(6); dst(0u); put(37, 32, 4u);
    CHEQI(low(16u), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 0u);
    PASS();
}
TH_REG("slow", 39, "the global window base is nothing when addresses are flat", slow39)

static void slow37(void)
{
    begin89();
    ins(0x387, 0); areg(1u); breg(2u); put(75, 73, 4u); put(86, 84, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_LSTORE), 1u);
    CHEQI(lt_sdec(&I, W[0], W[1], LT_S_SM89), LT_OK);
    CHSTR(I.mnem, "stl");
    CHEQI(I.f[LT_SN_RA], 1u);
    CHEQI(I.f[LT_SN_RB], 2u);
    PASS();
}
TH_REG("slow", 37, "the local store decodes past Volta and becomes a local store", slow37)

/* ---- Wide comparisons ---- */

static uint32_t iset64(uint32_t cmp, uint32_t sgn, uint32_t ln, uint64_t a,
                       uint64_t b)
{
    begin();
    movi(1u, (uint32_t)a);
    movi(2u, (uint32_t)(a >> 32));
    movi(3u, (uint32_t)b);
    movi(4u, (uint32_t)(b >> 32));

    ins(0x00c, 1); areg(1u); breg(3u);
    put(78, 76, cmp); put(83, 81, 1u); put(86, 84, 7u); put(89, 87, 7u);
    put(70, 68, 7u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;

    ins(0x00c, 1); areg(2u); breg(4u);
    put(78, 76, cmp); put(73, 73, sgn); put(72, 72, 1u);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 7u);
    put(70, 68, 1u); put(71, 71, ln);
    if (low(16u) != LT_OK) return 0xFFFFFFFFu;
    return seen(32u);
}

static uint32_t iref64(uint32_t cmp, uint32_t sgn, uint64_t a, uint64_t b)
{
    int64_t x = (int64_t)a, y = (int64_t)b;

    if (sgn != 0u)
        return (uint32_t)(cmp == 1u ? x <  y : cmp == 2u ? x == y :
                          cmp == 3u ? x <= y : cmp == 4u ? x >  y :
                          cmp == 5u ? x != y : x >= y);
    return (uint32_t)(cmp == 1u ? a <  b : cmp == 2u ? a == b :
                      cmp == 3u ? a <= b : cmp == 4u ? a >  b :
                      cmp == 5u ? a != b : a >= b);
}

static void slow40(void)
{
    static const uint64_t v[7] = {
        0ull, 1ull, 0x0000000100000000ull, 0x0000000100000001ull,
        0x00000001FFFFFFFFull, 0x8000000000000000ull, 0xFFFFFFFFFFFFFFFFull
    };

    for (uint32_t cmp = 1u; cmp <= 6u; cmp++)
        for (uint32_t sgn = 0u; sgn < 2u; sgn++)
            for (uint32_t j = 0; j < 7u; j++)
                for (uint32_t k = 0; k < 7u; k++)
                    CHEQX(iset64(cmp, sgn, 0u, v[j], v[k]),
                          iref64(cmp, sgn, v[j], v[k]));
    PASS();
}
TH_REG("slow", 40, "two compares joined by ex answer one 64 bit compare", slow40)

static void slow41(void)
{
    static const uint64_t a = 0x0000000500000003ull;
    static const uint64_t b = 0x0000000500000009ull;

    for (uint32_t cmp = 1u; cmp <= 6u; cmp++) {
        CHEQX(iset64(cmp, 0u, 0u, a, b), iref64(cmp, 0u, a, b));
        CHEQX(iset64(cmp, 0u, 1u, a, b), iref64(cmp, 0u, a, b) ^ 1u);
    }
    PASS();
}
TH_REG("slow", 41, "the low compare arrives negated when ln is set", slow41)

static void slow42(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 5u);
    movi(2u, 5u);
    ins(0x00c, 1); areg(1u); breg(2u);
    put(78, 76, 1u); put(72, 72, 1u); put(70, 68, 7u);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQX(seen(16u), 1u);

    begin();
    movi(1u, 5u);
    movi(2u, 5u);
    ins(0x00c, 1); areg(1u); breg(2u);
    put(78, 76, 1u); put(72, 72, 1u); put(70, 68, 7u); put(71, 71, 1u);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQX(seen(16u), 0u);
    PASS();
}
TH_REG("slow", 42, "an equal pair under ex answers the low predicate itself", slow42)

static void slow43(void)
{
    begin();
    ins(0x00c, 1); areg(1u); breg(2u);
    put(78, 76, 0u); put(72, 72, 1u); put(70, 68, 7u);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 7u);
    CHEQI(low(0), LT_EHOLE);

    begin();
    ins(0x00c, 1); areg(1u); breg(2u);
    put(78, 76, 1u); put(72, 72, 1u); put(70, 68, 7u); put(75, 74, 3u);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 0u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 43, "ex with no comparison, or a fourth set operation, refuses", slow43)

static void slow44(void)
{
    TH_NEEDHOST();

    begin89();
    movi(1u, 5u);
    ins(0x045, 1); dst(0u); put(39, 32, 1u);
    put(74, 74, 1u); put(76, 75, 2u); put(85, 84, 2u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x40A00000u);

    begin89();
    movi(1u, 0xFFFFFFFDu);
    ins(0x045, 1); dst(0u); put(39, 32, 1u);
    put(74, 74, 1u); put(76, 75, 2u); put(85, 84, 2u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0xC0400000u);
    PASS();
}
TH_REG("slow", 44, "the fixed latency int to float agrees with the card", slow44)

/* ---- Idle fields ---- */

static void slow45(void)
{
    begin();
    ins(0x012, 1); dst(0u); areg(1u); breg(2u); creg(3u);
    put(79, 72, 0xC0u); put(83, 81, 7u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_CMP), 0u);

    begin();
    ins(0x3a8, 0); dst(255u); areg(4u); breg(0u);
    put(72, 72, 1u); put(75, 73, 2u); put(83, 81, 7u); put(90, 87, 0u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 45, "lop3 with nowhere to put a predicate skips the join, a wide atomic refuses", slow45)

/* ---- plop3 ---- */

static void pset(uint32_t p, uint32_t v)
{
    movi(1u, 5u);
    movi(2u, 5u);
    setp(p, v != 0u ? 2u : 5u, 1u, 2u);
}

static void plop(uint32_t l0, uint32_t l1, uint32_t p0, uint32_t p1,
                 uint32_t p2, uint32_t pd, uint32_t pd1)
{
    ins(0x81c, 0);
    put(83, 81, pd); put(86, 84, pd1);
    put(89, 87, p0); put(79, 77, p1); put(70, 68, p2);
    put(66, 64, l0 & 7u); put(76, 72, l0 >> 3); put(23, 16, l1);
}

static uint32_t plp3(uint32_t lut, uint32_t a, uint32_t b, uint32_t c)
{
    begin();
    pset(0u, a);
    pset(1u, b);
    pset(2u, c);
    plop(lut, 0u, 0u, 1u, 2u, 3u, 7u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    return seenp(3u, 0u);
}

static void slow46(void)
{
    TH_NEEDHOST();
    for (uint32_t lut = 0; lut < 256u; lut++)
        for (uint32_t k = 0; k < 8u; k++)
            CHEQX(plp3(lut, (k >> 2) & 1u, (k >> 1) & 1u, k & 1u),
                  (lut >> k) & 1u);
    PASS();
}
TH_REG("slow", 46, "every one of the 256 plop3 tables answers on every input", slow46)

static void slow47(void)
{
    TH_NEEDHOST();
    begin();
    pset(0u, 1u);
    pset(1u, 1u);
    plop(0xF0u, 0xCCu, 0u, 1u, 7u, 3u, 4u); put(90, 90, 1u);
    CHEQI(low(0), LT_OK);
    CHEQX(seenp(3u, 0u), 0u);

    begin();
    pset(0u, 1u);
    pset(1u, 1u);
    plop(0xF0u, 0xCCu, 0u, 1u, 7u, 7u, 4u); put(90, 90, 1u);
    CHEQI(low(0), LT_OK);
    CHEQX(seenp(4u, 0u), 1u);
    PASS();
}
TH_REG("slow", 47, "plop3 negates a source and writes its second destination", slow47)

static void slow48(void)
{
    uint32_t n;

    begin();
    plop(0xAAu, 0u, 0u, 1u, 2u, 3u, 7u); put(67, 67, 1u);
    CHEQI(low(0), LT_OK);

    begin();
    n = B.nins;
    plop(0xF0u, 0u, 0u, 1u, 2u, 7u, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI(B.nins, n);
    PASS();
}
TH_REG("slow", 48, "plop3 reads its third source from the uniform file and two idle destinations emit nothing", slow48)

/* ---- Reconvergence ---- */

static void slow49(void)
{
    uint32_t n0;

    begin();
    n0 = B.nins;
    ins(0x945, 0); put(19, 16, 1u); put(63, 34, 5u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI((int)(B.nins - n0), 1);
    CHEQI(B.ins[B.nins - 1u].op, (uint8_t)LT_IR_NOP);
    CHEQI(lt_sdec(&I, W[0], W[1], SM), LT_OK);
    CHSTR(I.mnem, "bssy");
    CHEQI(I.f[LT_SN_BAR], 1u);
    CHEQI(I.f[LT_SN_OFF], 5u);

    begin();
    n0 = B.nins;
    ins(0x941, 0); put(19, 16, 2u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI((int)(B.nins - n0), 1);
    CHEQI(B.ins[B.nins - 1u].op, (uint8_t)LT_IR_NOP);
    CHEQI(lt_sdec(&I, W[0], W[1], SM), LT_OK);
    CHSTR(I.mnem, "bsync");
    CHEQI(I.f[LT_SN_BAR], 2u);
    PASS();
}
TH_REG("slow", 49, "the reconvergence pair decodes and lowers to nothing", slow49)

/* ---- Predicate accumulate ---- */

static uint32_t accs(uint32_t cmp, uint32_t so, uint32_t ac, uint32_t an,
                     uint32_t p, uint32_t a, uint32_t b)
{
    begin();
    pset(0u, p);
    movi(1u, a);
    movi(2u, b);
    ins(0x00c, 1); areg(1u); breg(2u);
    put(78, 76, cmp); put(75, 74, so);
    put(83, 81, 1u); put(86, 84, 7u);
    put(89, 87, ac); put(90, 90, an);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    return seenp(1u, 16u);
}

static void slow50(void)
{
    TH_NEEDHOST();

    for (uint32_t p = 0; p < 2u; p++)
        for (uint32_t c = 0; c < 2u; c++) {
            uint32_t a = (c != 0u) ? 5u : 9u;

            CHEQX(accs(1u, 0u, 0u, 0u, p, a, 9u), c & p);
            CHEQX(accs(1u, 1u, 0u, 0u, p, a, 9u), c | p);
            CHEQX(accs(1u, 2u, 0u, 0u, p, a, 9u), c ^ p);
            CHEQX(accs(1u, 0u, 0u, 1u, p, a, 9u), c & (p ^ 1u));
            CHEQX(accs(1u, 1u, 0u, 1u, p, a, 9u), c | (p ^ 1u));
            CHEQX(accs(1u, 2u, 0u, 1u, p, a, 9u), c ^ (p ^ 1u));
        }
    PASS();
}
TH_REG("slow", 50, "a compare combines with the predicate it accumulates", slow50)

static void slow51(void)
{
    TH_NEEDHOST();
    CHEQX(accs(1u, 0u, 7u, 1u, 0u, 5u, 9u), 0u);
    CHEQX(accs(1u, 1u, 7u, 1u, 0u, 5u, 9u), 1u);
    CHEQX(accs(1u, 2u, 7u, 0u, 0u, 5u, 9u), 0u);
    CHEQX(accs(1u, 2u, 7u, 0u, 0u, 9u, 9u), 1u);
    PASS();
}
TH_REG("slow", 51, "an accumulator of seven is the constant its negate bit picks", slow51)

static void slow52(void)
{
    TH_NEEDHOST();

    for (uint32_t p = 0; p < 2u; p++) {
        begin();
        pset(0u, p);
        movi(1u, 5u);
        movi(2u, 5u);
        ins(0x00c, 1); areg(1u); breg(2u);
        put(78, 76, 1u); put(72, 72, 1u); put(70, 68, 7u); put(75, 74, 2u);
        put(83, 81, 1u); put(86, 84, 7u); put(89, 87, 0u);
        CHEQI(low(0), LT_OK);
        CHEQX(seenp(1u, 16u), p ^ 1u);
    }
    PASS();
}
TH_REG("slow", 52, "the low compare stands in for the answer and still accumulates", slow52)

static void slow53(void)
{
    static const uint8_t RND[4] = {
        LT_IR_FROUND, LT_IR_FFLOOR, LT_IR_FCEIL, LT_IR_FTRUNC
    };

    for (uint32_t r = 0; r < 4u; r++) {
        begin();
        ins(0x107, 1); dst(0u); breg(1u);
        put(76, 75, 2u); put(85, 84, 2u); put(79, 78, r);
        CHEQI(low(0), LT_OK);
        CHEQI(count(RND[r]), 1u);
    }

    begin();
    ins(0x107, 1); dst(0u); breg(1u);
    put(76, 75, 2u); put(85, 84, 2u); put(80, 80, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_FFTZ), 1u);
    PASS();
}
TH_REG("slow", 53, "frnd takes its rounding from the field and flushes what it rounds when asked", slow53)

/* ---- Double precision ---- */

static void dsrc(uint32_t r, uint32_t hi)
{
    movi(r, 0u);
    movi(r + 1u, hi);
}

static void slow54(void)
{
    TH_NEEDHOST();
    begin();
    dsrc(1u, 0x40080000u);
    dsrc(3u, 0x401C0000u);
    ins(0x028, 1); dst(0u); areg(1u); breg(3u);
    CHEQI(low(0), LT_OK);
    CHECK(store2(1u));
    CHEQX(OUT[0], 0x40350000u);

    begin();
    dsrc(1u, 0x40080000u);
    dsrc(3u, 0x401C0000u);
    ins(0x028, 1); dst(0u); areg(1u); breg(3u); put(79, 78, 2u);
    CHEQI(low(0), LT_OK);
    CHEQI(rmof(LT_IR_FMUL), (int64_t)LT_RM_RTP);
    PASS();
}
TH_REG("slow", 54, "dmul multiplies at double and carries its rounding mode", slow54)

static void slow55(void)
{
    TH_NEEDHOST();
    begin();
    dsrc(1u, 0x40080000u);
    dsrc(3u, 0x401C0000u);
    dsrc(6u, 0x3FF00000u);
    ins(0x02b, 1); dst(0u); areg(1u); breg(3u); creg(6u);
    CHEQI(low(0), LT_OK);
    CHECK(store2(1u));
    CHEQX(OUT[0], 0x40360000u);

    begin();
    dsrc(1u, 0x40080000u);
    dsrc(3u, 0x401C0000u);
    dsrc(6u, 0x3FF00000u);
    ins(0x02b, 1); dst(0u); areg(1u); breg(3u); creg(6u); put(79, 78, 3u);
    CHEQI(low(0), LT_OK);
    CHEQI(rmof(LT_IR_FMA), (int64_t)LT_RM_RTZ);
    PASS();
}
TH_REG("slow", 55, "dfma multiplies and adds without rounding in between", slow55)

static uint32_t dset(uint32_t cmp, uint32_t ah, uint32_t bh)
{
    begin();
    dsrc(1u, ah);
    dsrc(3u, bh);
    ins(0x02a, 1); areg(1u); breg(3u);
    put(79, 76, cmp);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 7u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    return seen(16u);
}

static void slow56(void)
{
    TH_NEEDHOST();
    CHEQX(dset(1u, 0x40080000u, 0x401C0000u), 1u);
    CHEQX(dset(1u, 0x401C0000u, 0x40080000u), 0u);
    CHEQX(dset(2u, 0x40080000u, 0x40080000u), 1u);
    CHEQX(dset(4u, 0x401C0000u, 0x40080000u), 1u);
    CHEQX(dset(6u, 0x40080000u, 0x40080000u), 1u);

    begin();
    pset(0u, 1u);
    dsrc(1u, 0x40080000u);
    dsrc(3u, 0x401C0000u);
    ins(0x02a, 1); areg(1u); breg(3u);
    put(79, 76, 4u); put(75, 74, 1u);
    put(83, 81, 1u); put(86, 84, 7u); put(89, 87, 0u);
    CHEQI(low(0), LT_OK);
    CHEQX(seenp(1u, 16u), 1u);

    begin();
    dsrc(1u, 0x40080000u);
    ins(0x02a, 3); areg(1u); bcb(0u, 0x160u);
    put(79, 76, 1u);
    put(83, 81, 1u); put(86, 84, 7u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_CMP), 1u);
    PASS();
}
TH_REG("slow", 56, "dsetp compares at double, and the constant form reads source two", slow56)

/* ---- Float to float ---- */

static void slow57(void)
{
    TH_NEEDHOST();
    begin();
    dsrc(1u, 0x400C0000u);
    ins(0x110, 1); dst(0u); breg(1u); put(76, 75, 2u); put(85, 84, 3u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x40600000u);

    begin();
    movi(1u, 0x40600000u);
    ins(0x110, 1); dst(0u); breg(1u); put(76, 75, 3u); put(85, 84, 2u);
    CHEQI(low(0), LT_OK);
    CHECK(store2(1u));
    CHEQX(OUT[0], 0x400C0000u);

    begin();
    movi(1u, 0x40600000u);
    ins(0x104, 1); dst(0u); breg(1u); put(76, 75, 2u); put(85, 84, 2u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x40600000u);

    begin();
    movi(1u, 0x40600000u);
    ins(0x110, 1); dst(0u); breg(1u); put(76, 75, 1u); put(85, 84, 2u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 57, "f2f reads both widths out of the word and will not take half", slow57)

/* ---- Decoded but not said ---- */

static void slow58(void)
{
    begin();
    movi(1u, 0u);
    movi(2u, 0u);
    ins(0x016, 1); dst(0u); areg(1u); breg(2u); creg(2u);
    CHEQI(lt_sdec(&I, W[0], W[1], SM), LT_OK);
    CHSTR(I.mnem, "prmt");
    CHEQI(I.f[LT_SN_PMOD], 0u);
    CHEQI(low(0), LT_OK);

    begin();
    ins(0x01a, 4); dst(0u); areg(1u); bimm(16u); put(73, 73, 1u);
    CHEQI(lt_sdec(&I, W[0], W[1], SM), LT_OK);
    CHSTR(I.mnem, "sgxt");
    CHEQI(I.f[LT_SN_SGN], 1u);
    CHEQI(low(0), LT_OK);
    PASS();
}
TH_REG("slow", 58, "a prmt whose selector is a register lowers, and so does sgxt", slow58)

static void slow59(void)
{
    uint32_t n0;

    begin();
    n0 = B.nins;
    ins(0x15d, 4); bimm(1000u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI((int)(B.nins - n0), 1);
    CHEQI(B.ins[B.nins - 1u].op, (uint8_t)LT_IR_NOP);
    CHEQI(lt_sdec(&I, W[0], W[1], SM), LT_OK);
    CHSTR(I.mnem, "nanosleep");
    CHEQI(I.src[1].imm, 1000u);

    begin();
    ins(0x15d, 1); breg(1u); put(89, 87, 7u); put(85, 85, 1u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 59, "nanosleep lowers to nothing and a mod it cannot read refuses", slow59)

/* ---- Find leading one ---- */

static uint32_t flov(uint32_t sgn, uint32_t rsa, uint32_t v)
{
    begin();
    movi(1u, v);
    ins(0x100, 1); dst(0u); breg(1u);
    put(73, 73, sgn); put(74, 74, rsa); put(83, 81, 7u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static uint32_t floref(uint32_t sgn, uint32_t rsa, uint32_t v)
{
    uint32_t x = (sgn != 0u && (v & 0x80000000u) != 0u) ? ~v : v;
    uint32_t n = 0;

    while (n < 32u && (x & (0x80000000u >> n)) == 0u) n++;
    return rsa != 0u ? n : 31u - n;
}

static void slow60(void)
{
    TH_NEEDHOST();
    static const uint32_t v[6] = { 1u, 2u, 0x80000000u, 0x7FFFFFFFu,
                                   0x0000FFFFu, 0xFFFF0000u };

    for (uint32_t sgn = 0u; sgn < 2u; sgn++)
        for (uint32_t rsa = 0u; rsa < 2u; rsa++)
            for (uint32_t k = 0; k < 6u; k++) {
                if (sgn != 0u && rsa != 0u) continue;
                CHEQX(flov(sgn, rsa, v[k]), floref(sgn, rsa, v[k]));
            }

    begin();
    movi(1u, 4u);
    ins(0x100, 1); dst(0u); breg(1u);
    put(73, 73, 1u); put(74, 74, 1u); put(83, 81, 7u);
    CHEQI(low(0), LT_EHOLE);

    begin();
    movi(1u, 4u);
    ins(0x100, 1); dst(0u); breg(1u); put(83, 81, 0u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 60, "flo counts either way round and will not give up its predicate", slow60)

/* ---- Flush to zero on a compare ---- */

static uint32_t fsetz(uint32_t cmp, uint32_t ftz, uint32_t a, uint32_t b)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    ins(0x00b, 1); areg(1u); breg(2u);
    put(79, 76, cmp); put(80, 80, ftz);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 7u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    return seen(16u);
}

static void slow61(void)
{
    TH_NEEDHOST();
    CHEQX(fsetz(4u, 0u, 1u, 0u), 1u);
    CHEQX(fsetz(4u, 1u, 1u, 0u), 0u);
    CHEQX(fsetz(2u, 0u, 1u, 0u), 0u);
    CHEQX(fsetz(2u, 1u, 1u, 0u), 1u);
    CHEQX(fsetz(4u, 1u, 0x40000000u, 0x3F800000u), 1u);

    begin();
    movi(1u, 1u);
    movi(2u, 0u);
    ins(0x00b, 1); areg(1u); breg(2u);
    put(79, 76, 4u);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    ins(0x00b, 1); areg(1u); breg(2u);
    put(79, 76, 2u); put(80, 80, 1u); put(75, 74, 0u);
    put(83, 81, 1u); put(86, 84, 7u); put(89, 87, 0u);
    CHEQI(low(1), LT_OK);
    CHEQX(seenp(1u, 16u), 1u);

    begin();
    movi(1u, 1u);
    movi(2u, 0u);
    ins(0x00b, 1); areg(1u); breg(2u);
    put(79, 76, 4u); put(80, 80, 1u);
    put(83, 81, 0u); put(86, 84, 7u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    ins(0x00b, 1); areg(1u); breg(2u);
    put(79, 76, 2u); put(80, 80, 1u); put(75, 74, 0u);
    put(83, 81, 1u); put(86, 84, 7u); put(89, 87, 0u);
    CHEQI(low(1), LT_OK);
    CHEQX(seenp(1u, 16u), 0u);
    PASS();
}
TH_REG("slow", 61, "a flushed compare loses the denormal and still accumulates", slow61)


/* ---- The carry chain ---- */

static uint32_t a3co(uint32_t a, uint32_t b, uint32_t na, uint32_t nb)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    ins(0x010, 1); dst(3u); areg(1u); breg(2u); creg(255u); addf();
    put(72, 72, na); put(63, 63, nb); put(83, 81, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    return seen(16u);
}

static uint32_t a3sum(uint32_t a, uint32_t b, uint32_t na, uint32_t nb)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    ins(0x010, 1); dst(0u); areg(1u); breg(2u); creg(255u); addf();
    put(72, 72, na); put(63, 63, nb); put(83, 81, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static uint32_t a3ci(uint32_t a, uint32_t b, uint32_t p, uint32_t c, uint32_t nb)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    movi(3u, p);
    setp(0u, 5u, 3u, 255u);
    ins(0x010, 1); dst(0u); areg(1u); breg(2u); creg(255u); addf();
    put(74, 74, 1u); put(63, 63, nb);
    if (c == 1u) { put(79, 77, 0u); put(80, 80, 0u); }
    if (c == 2u) { put(89, 87, 0u); put(90, 90, 0u); }
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow62(void)
{
    TH_NEEDHOST();
    CHEQX(a3co(1u, 1u, 0u, 0u), 0u);
    CHEQX(a3co(0xFFFFFFFFu, 1u, 0u, 0u), 1u);
    CHEQX(a3co(0x80000000u, 0x80000000u, 0u, 0u), 1u);
    CHEQX(a3co(0xFFFFFFFFu, 0u, 0u, 0u), 0u);
    CHEQX(a3sum(0xFFFFFFFFu, 1u, 0u, 0u), 0u);
    PASS();
}
TH_REG("slow", 62, "iadd3 hands its carry out to a predicate", slow62)

static void slow63(void)
{
    TH_NEEDHOST();
    CHEQX(a3co(5u, 3u, 0u, 1u), 1u);
    CHEQX(a3co(3u, 5u, 0u, 1u), 0u);
    CHEQX(a3co(7u, 7u, 0u, 1u), 1u);
    CHEQX(a3co(0u, 0u, 0u, 1u), 1u);
    CHEQX(a3co(3u, 5u, 1u, 0u), 1u);
    CHEQX(a3co(5u, 3u, 1u, 0u), 0u);
    CHEQX(a3co(0u, 0u, 1u, 0u), 1u);
    CHEQX(a3co(0u, 3u, 0u, 1u), 0u);
    CHEQX(a3co(3u, 0u, 1u, 0u), 0u);
    CHEQX(a3sum(5u, 3u, 0u, 1u), 2u);
    CHEQX(a3sum(3u, 5u, 1u, 0u), 2u);
    PASS();
}
TH_REG("slow", 63, "a negated source turns the carry into a borrow, and a negated zero still carries", slow63)

static void slow64(void)
{
    TH_NEEDHOST();
    CHEQX(a3ci(5u, 3u, 1u, 2u, 0u), 9u);
    CHEQX(a3ci(5u, 3u, 0u, 2u, 0u), 8u);
    CHEQX(a3ci(5u, 3u, 1u, 2u, 1u), 2u);
    CHEQX(a3ci(5u, 3u, 0u, 2u, 1u), 1u);
    CHEQX(a3ci(5u, 3u, 1u, 1u, 0u), 9u);
    CHEQX(a3ci(5u, 3u, 1u, 1u, 1u), 2u);
    CHEQX(a3ci(5u, 3u, 1u, 0u, 0u), 8u);
    CHEQX(a3ci(5u, 3u, 1u, 0u, 1u), 1u);
    PASS();
}
TH_REG("slow", 64, "iadd3.x adds its carry in, and there a negated source is a complement", slow64)

static uint32_t a3c3(uint32_t a, uint32_t b, uint32_t c, int which)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    movi(3u, c);
    ins(0x010, 1); dst(0u); areg(1u); breg(2u); creg(3u); addf();
    put(83, 81, 0u); put(86, 84, 1u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (which == 0) return store() ? OUT[0] : 0xFFFFFFFFu;
    return seenp((uint32_t)(which - 1), 16u);
}

static void slow65(void)
{
    TH_NEEDHOST();

    /* iadd3.x with both carries in sums five terms */
    begin();
    movi(1u, 5u);
    movi(2u, 3u);
    movi(3u, 100u);
    setp(0u, 5u, 1u, 255u);
    setp(1u, 5u, 2u, 255u);
    ins(0x010, 1); dst(0u); areg(1u); breg(2u); creg(3u); addf();
    put(74, 74, 1u);
    put(79, 77, 0u); put(80, 80, 0u);
    put(89, 87, 1u); put(90, 90, 0u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 110u);

    /* three sources and both carries out */
    CHEQX(a3c3(0xFFFFFFFFu, 0xFFFFFFFFu, 2u, 0), 0u);
    CHEQX(a3c3(0xFFFFFFFFu, 0xFFFFFFFFu, 2u, 1), 1u);
    CHEQX(a3c3(0xFFFFFFFFu, 0xFFFFFFFFu, 2u, 2), 1u);
    CHEQX(a3c3(0xFFFFFFFFu, 1u, 0u, 1), 1u);
    CHEQX(a3c3(0xFFFFFFFFu, 1u, 0u, 2), 0u);

    /* both sources negated, the carry out a rule could not reach */
    begin();
    movi(1u, 5u);
    movi(2u, 3u);
    ins(0x010, 1); dst(0u); areg(1u); breg(2u); creg(255u); addf();
    put(72, 72, 1u); put(63, 63, 1u); put(83, 81, 0u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0xFFFFFFF8u);

    /* the carry bits do nothing without the x bit */
    begin();
    movi(1u, 5u);
    movi(2u, 3u);
    ins(0x010, 1); dst(0u); areg(1u); breg(2u); creg(255u); addf();
    put(89, 87, 0u); put(90, 90, 0u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQI(OUT[0], 8u);
    PASS();
}
TH_REG("slow", 65, "the carry forms a rule cannot reach lower in the front end", slow65)

static void slow66(void)
{
    TH_NEEDHOST();
    begin();
    movi(1u, 0x10000u);
    movi(2u, 0x10000u);
    movi(3u, 0u);
    movi(4u, 5u);
    ins(0x027, 1); dst(0u); areg(1u); breg(2u); creg(3u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 6u);

    begin();
    movi(1u, 0x10001u);
    movi(2u, 0x10000u);
    movi(3u, 0xFFFF0000u);
    movi(4u, 0u);
    ins(0x027, 1); dst(0u); areg(1u); breg(2u); creg(3u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 2u);

    begin();
    movi(1u, 0x10001u);
    movi(2u, 0x10000u);
    movi(3u, 0xFFFEFFFFu);
    movi(4u, 0u);
    ins(0x027, 1); dst(0u); areg(1u); breg(2u); creg(3u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 1u);

    begin();
    movi(1u, 0xFFFFFFFFu);
    movi(2u, 0xFFFFFFFFu);
    ins(0x027, 1); dst(0u); areg(1u); breg(2u); creg(255u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0xFFFFFFFEu);

    begin();
    movi(1u, 0xFFFFFFFFu);
    movi(2u, 0xFFFFFFFFu);
    ins(0x027, 1); dst(0u); areg(1u); breg(2u); creg(255u);
    put(73, 73, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0u);
    PASS();
}
TH_REG("slow", 66, "imadhi adds a register pair, keeps the high half, and bit 73 signs the multiply", slow66)

static void slow67(void)
{
    begin();
    ins(0x108, 1); dst(0u); breg(1u); put(79, 74, 6u);
    CHEQI(low(0), LT_OK);

    begin();
    ins(0x108, 1); dst(0u); breg(1u); put(79, 74, 7u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 67, "the 64 bit rcp seed lowers and the rsqrt one refuses", slow67)

/* ---- Local memory ---- */

static void beginlm(uint32_t n)
{
    begin();
    SM = LT_S_SM89;
    KD.lmem = n;
    lt_slini(&S, &B, &VM, SM, &KD);
    (void)lt_slpre(&S);
}

static void stl(uint32_t ra, uint32_t rb, uint32_t off)
{
    ins(0x987, 0); areg(ra); breg(rb); put(75, 73, 4u);
    put(63, 40, off); put(69, 64, 63u); put(91, 91, 1u);
    (void)low(0);
}

static void ldl(uint32_t d, uint32_t ra, uint32_t off)
{
    ins(0x983, 0); dst(d); areg(ra); put(75, 73, 4u);
    put(63, 40, off); put(37, 32, 63u); put(91, 91, 1u);
    (void)low(0);
}

static void slow68(void)
{
    TH_NEEDHOST();
    beginlm(64u);
    movi(1u, 0u);
    movi(2u, 42u);
    stl(1u, 2u, 8u);
    ldl(0u, 1u, 8u);
    CHEQI(count(LT_IR_LSTORE), 1u);
    CHEQI(count(LT_IR_LLOAD), 1u);
    CHECK(store());
    CHEQI(OUT[0], 42u);
    PASS();
}
TH_REG("slow", 68, "a local store and a local load round trip through the slab", slow68)

static void slow69(void)
{
    TH_NEEDHOST();
    beginlm(256u);
    movcb(0u, 0x28u);
    CHEQI(count(LT_IR_SREG), 1u);
    for (uint32_t k = 0; k < B.nins; k++)
        if (B.ins[k].op == LT_IR_SREG) CHEQI(B.ins[k].imm, LT_SR_STACK);
    CHECK(store());
    CHEQI(OUT[0], 256u);
    PASS();
}
TH_REG("slow", 69, "the frame top is a register the host answers, and x86 answers with the slab", slow69)

static void slow70(void)
{
    beginlm(64u);
    mvi(5); dst(2u); bcb(0u, 0x20u);
    CHEQI(low(0), LT_OK);
    mvi(5); dst(3u); bcb(0u, 0x24u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_SREG), 2u);
    CHEQI(count(LT_IR_BSHR), 1u);
    for (uint32_t k = 0; k < B.nins; k++)
        if (B.ins[k].op == LT_IR_SREG) CHEQI(B.ins[k].imm, LT_SR_LMEM);
    PASS();
}
TH_REG("slow", 70, "the generic local base is one register read as two words", slow70)

static void slow71(void)
{
    TH_NEEDHOST();
    beginlm(64u);
    movi(1u, 0u);
    movi(2u, 0xFFu);
    stl(1u, 2u, 0u);
    ins(0x987, 0); areg(1u); breg(2u); put(75, 73, 0u);
    put(63, 40, 4u); put(69, 64, 63u); put(91, 91, 1u);
    CHEQI(low(0), LT_OK);
    ldl(0u, 1u, 0u);
    CHEQI(count(LT_IR_LSTORE), 2u);
    CHECK(store());
    CHEQI(OUT[0], 0xFFu);
    PASS();
}
TH_REG("slow", 71, "a byte wide local store leaves the word beside it alone", slow71)

static void slow72(void)
{
    beginlm(0u);
    movcb(0u, 0x28u);
    CHEQI(count(LT_IR_SREG), 1u);
    for (uint32_t k = 0; k < B.nins; k++)
        if (B.ins[k].op == LT_IR_SREG) CHEQI(B.ins[k].imm, LT_SR_STACK);
    PASS();
}
TH_REG("slow", 72, "a kernel with no frame still asks the host for its top, never a folded zero", slow72)

/* ---- The clamping shf ---- */

static void shfc(uint32_t ty, uint32_t n, uint32_t lo, uint32_t hi,
                 uint32_t right, uint32_t high)
{
    movi(1u, lo);
    movi(2u, hi);
    movi(3u, n);
    ins(0x019, 1); dst(0u); areg(1u); breg(3u); creg(2u);
    put(74, 73, ty); put(76, 76, right); put(80, 80, high);
}

static void slow74(void)
{
    TH_NEEDHOST();
    begin();
    shfc(3u, 32u, 0x87654321u, 0u, 0u, 0u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0u);

    begin();
    shfc(3u, 4u, 0x87654321u, 0u, 0u, 0u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x76543210u);
    PASS();
}
TH_REG("slow", 74, "a clamping shf past the width answers zero, not wrapped", slow74)

static void slow75(void)
{
    TH_NEEDHOST();
    begin();
    shfc(2u, 40u, 0u, 0x87654321u, 1u, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0xFFFFFFFFu);

    begin();
    shfc(3u, 40u, 0u, 0x87654321u, 1u, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0u);
    PASS();
}
TH_REG("slow", 75, "clamped right shifts fill from the sign or from zero", slow75)

static void slow76(void)
{
    TH_NEEDHOST();
    begin();
    shfc(1u, 64u, 0x87654321u, 0x87654321u, 0u, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0u);

    begin();
    shfc(1u, 33u, 0x87654321u, 0x87654321u, 0u, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x0ECA8642u);
    PASS();
}
TH_REG("slow", 76, "a 64-bit clamp stops at 64 and not at 63", slow76)

static void slow77(void)
{
    TH_NEEDHOST();
    begin();
    shfc(1u, 64u, 0x87654321u, 0x87654321u, 1u, 0u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0u);

    begin();
    shfc(1u, 63u, 0x87654321u, 0x87654321u, 1u, 0u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 1u);
    PASS();
}
TH_REG("slow", 77, "and the unsigned low half tells 63 from 64", slow77)

static void slow78(void)
{
    TH_NEEDHOST();
    begin();
    shfc(3u, 32u, 0x87654321u, 0u, 0u, 0u);
    put(75, 75, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0x87654321u);
    PASS();
}
TH_REG("slow", 78, "the wrapping shf still takes the count modulo the width", slow78)

/* ---- The uniform datapath ---- */

static void umovi(uint32_t ur, uint32_t v)
{
    ins(0x082, 4); put(21, 16, ur); bimm(v);
    (void)low(0);
}

static void movur(uint32_t r, uint32_t ur)
{
    ins(0x002, 6); dst(r); put(37, 32, ur); put(75, 72, 15u);
    (void)low(0);
}

static void slow79(void)
{
    TH_NEEDHOST();
    begin89();
    umovi(4u, 7u);
    umovi(5u, 6u);
    ins(0x0a4, 1); put(21, 16, 6u); areg(4u); breg(5u); creg(63u);
    put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    movur(0u, 6u);
    CHECK(store());
    CHEQX(OUT[0], 42u);
    PASS();
}
TH_REG("slow", 79, "uimad multiplies and adds on the uniform file", slow79)

static void slow80(void)
{
    TH_NEEDHOST();
    begin89();
    umovi(4u, 0xFFFFFFFFu);
    umovi(5u, 2u);
    ins(0x0a5, 1); put(21, 16, 6u); areg(4u); breg(5u); creg(63u);
    put(73, 73, 1u); put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    movur(0u, 7u);
    CHECK(store());
    CHEQX(OUT[0], 0xFFFFFFFFu);

    begin89();
    umovi(4u, 0xFFFFFFFFu);
    umovi(5u, 2u);
    ins(0x0a5, 1); put(21, 16, 6u); areg(4u); breg(5u); creg(63u);
    put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    movur(0u, 7u);
    CHECK(store());
    CHEQX(OUT[0], 1u);
    PASS();
}
TH_REG("slow", 80, "uimad64 keeps the high word and bit 73 signs it", slow80)

static void ufl(uint32_t v, uint32_t sgn, uint32_t rsa)
{
    umovi(4u, v);
    ins(0x0bd, 1); put(21, 16, 5u); breg(4u);
    put(73, 73, sgn); put(74, 74, rsa); put(83, 81, 7u);
}

static void slow81(void)
{
    TH_NEEDHOST();
    begin89();
    ufl(0xF0F0F0F0u, 0u, 0u);
    CHEQI(low(0), LT_OK);
    movur(0u, 5u);
    CHECK(store());
    CHEQX(OUT[0], 31u);

    begin89();
    ufl(0xF0F0F0F0u, 1u, 0u);
    CHEQI(low(0), LT_OK);
    movur(0u, 5u);
    CHECK(store());
    CHEQX(OUT[0], 27u);

    begin89();
    ufl(0u, 0u, 0u);
    CHEQI(low(0), LT_OK);
    movur(0u, 5u);
    CHECK(store());
    CHEQX(OUT[0], 0xFFFFFFFFu);
    PASS();
}
TH_REG("slow", 81, "uflo is the index of the highest set bit, -1 for none", slow81)

static void slow82(void)
{
    TH_NEEDHOST();
    begin89();
    ufl(0xF0F0F0F0u, 0u, 1u);
    CHEQI(low(0), LT_OK);
    movur(0u, 5u);
    CHECK(store());
    CHEQX(OUT[0], 0u);

    begin89();
    ufl(0u, 0u, 1u);
    CHEQI(low(0), LT_OK);
    movur(0u, 5u);
    CHECK(store());
    CHEQX(OUT[0], 0xFFFFFFFFu);

    begin89();
    ufl(0u, 1u, 1u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 82, "the shift amount form answers -1 at zero and refuses signed", slow82)

static void slow83(void)
{
    TH_NEEDHOST();
    begin89();
    umovi(4u, 0xF0F0F0F0u);
    ins(0x0bf, 1); put(21, 16, 5u); breg(4u);
    CHEQI(low(0), LT_OK);
    movur(0u, 5u);
    CHECK(store());
    CHEQX(OUT[0], 16u);
    PASS();
}
TH_REG("slow", 83, "upopc counts the bits of a uniform register", slow83)

static void slow84(void)
{
    TH_NEEDHOST();
    begin();
    ins(0x100, 4); dst(0u); bimm(0u); put(74, 74, 1u); put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0xFFFFFFFFu);
    PASS();
}
TH_REG("slow", 84, "flo's shift amount at zero is -1, which the card says too", slow84)

/* ---- Out of sight ---- */

static void slow85(void)
{
    uint32_t n, m;

    begin89();
    n = count(LT_IR_NOP);
    m = B.nins;
    ins(0x355, 0); dst(255u); areg(11u); put(84, 84, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_NOP), n + 1u);
    CHEQI(B.nins, m + 1u);

    ins(0x356, 0); put(23, 16, 11u); breg(0x47u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_NOP), n + 2u);
    CHEQI(B.nins, m + 2u);

    ins(0x355, 0); dst(0x45u); areg(0u); put(84, 84, 1u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 85, "a word moved out of sight is nothing, unless it comes back", slow85)

static void slow86(void)
{
    TH_NEEDHOST();
    begin();
    ins(0x805, 0); dst(0u); put(79, 72, 255u); put(80, 80, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store());
    CHEQX(OUT[0], 0u);

    begin();
    ins(0x805, 0); dst(0u); put(79, 72, 255u); put(80, 80, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store2(1u));
    CHEQX(OUT[0], 0u);

    begin();
    ins(0x805, 0); dst(0u); put(79, 72, 0x21u); put(80, 80, 1u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 86, "cs2r of the zero register makes a zero pair", slow86)

/* ---- fdivchk ---- */

static uint32_t fchk(uint32_t a, uint32_t b)
{
    begin89();
    movi(4u, a);
    movi(5u, b);
    movi(6u, 1u);
    ins(0x102, 1); areg(4u); breg(5u); put(83, 81, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    ins(0x007, 4); dst(0u); areg(6u); bimm(0u); put(89, 87, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFEu;
    return OUT[0];
}

static uint32_t f32(uint32_t e, uint32_t m, uint32_t s)
{
    return (s << 31) | ((e & 0xFFu) << 23) | (m & 0x7FFFFFu);
}

static uint32_t fchki(uint32_t a, uint32_t b)
{
    begin89();
    movi(4u, a);
    movi(6u, 1u);
    ins(0x102, 4); areg(4u); bimm(b); put(83, 81, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    ins(0x007, 4); dst(0u); areg(6u); bimm(0u); put(89, 87, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFEu;
    return OUT[0];
}

static void slow94(void)
{
    TH_NEEDHOST();
    CHEQX(fchk(f32(127u, 0u, 0u), f32(127u, 0u, 0u)), 0u);
    CHEQX(fchk(f32(24u, 0u, 0u), f32(127u, 0u, 0u)), 1u);
    CHEQX(fchk(f32(25u, 0u, 0u), f32(127u, 0u, 0u)), 0u);
    CHEQX(fchk(f32(253u, 0u, 0u), f32(127u, 0u, 0u)), 0u);
    CHEQX(fchk(f32(254u, 0u, 0u), f32(127u, 0u, 0u)), 1u);
    CHEQX(fchk(f32(127u, 0u, 0u), f32(1u, 0u, 0u)), 1u);
    CHEQX(fchk(f32(127u, 0u, 0u), f32(2u, 0u, 0u)), 0u);
    CHEQX(fchk(f32(127u, 0u, 0u), f32(251u, 0u, 0u)), 0u);
    CHEQX(fchk(f32(127u, 0u, 0u), f32(252u, 0u, 0u)), 1u);
    CHEQX(fchki(f32(127u, 0u, 0u), f32(127u, 0u, 0u)), 0u);
    CHEQX(fchki(f32(127u, 0u, 0u), f32(1u, 0u, 0u)), 1u);
    CHEQX(fchki(f32(150u, 0x38D1B7u, 0u), 0x38D1B717u), 0u);
    PASS();
}
TH_REG("slow", 94, "fdivchk holds the fast path over the band the card gave", slow94)

static void slow95(void)
{
    TH_NEEDHOST();
    CHEQX(fchk(f32(75u, 0u, 0u), f32(200u, 0u, 0u)), 1u);
    CHEQX(fchk(f32(76u, 0u, 0u), f32(200u, 0u, 0u)), 0u);
    CHEQX(fchk(f32(128u, 0u, 0u), f32(2u, 0u, 0u)), 0u);
    CHEQX(fchk(f32(129u, 0u, 0u), f32(2u, 0u, 0u)), 1u);
    CHEQX(fchk(f32(76u, 0x7FFFFFu, 1u), f32(200u, 0x7FFFFFu, 1u)), 0u);
    CHEQX(fchk(f32(75u, 0x7FFFFFu, 1u), f32(200u, 0u, 1u)), 1u);
    CHEQX(fchk(0u, f32(127u, 0u, 0u)), 1u);
    CHEQX(fchk(f32(127u, 0u, 0u), 0u), 1u);
    CHEQX(fchk(0x7F800000u, f32(127u, 0u, 0u)), 1u);
    CHEQX(fchk(0x7FC00000u, f32(127u, 0u, 0u)), 1u);
    PASS();
}
TH_REG("slow", 95, "the quotient band moves with the divisor, and neither mantissa reaches it", slow95)

/* ---- The thirteen words ---- */

static void slow96(void)
{
    uint32_t n, m;

    begin89();
    n = count(LT_IR_NOP);
    m = B.nins;
    ins(0x942, 0); put(19, 16, 1u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_NOP), n + 1u);
    CHEQI(B.nins, m + 1u);

    ins(0x942, 0); put(19, 16, 9u); put(89, 87, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_NOP), n + 2u);

    ins(0x946, 0); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_NOP), n + 3u);

    lt_wclr();
    ins(0x946, 0); put(89, 87, 1u);
    CHEQI(low(0), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_NOMOD);
    PASS();
}
TH_REG("slow", 96, "break and meet are both bookkeeping on a barrier that is already nothing", slow96)

static void slow97(void)
{
    begin89();
    ins(0x3c4, 0); put(21, 16, 4u); areg(2u); put(80, 78, 3u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_REDADD), 1u);

    lt_wclr();
    ins(0x589, 0); dst(15u); areg(3u); put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_SHFLOWN), 1u);
    PASS();
}
TH_REG("slow", 97, "a warp reduction has a word, and now a shuffle does too", slow97)

static void slow98(void)
{
    begin89();
    ins(0x355, 0); dst(255u); areg(11u); put(84, 84, 1u);
    CHEQI(low(0), LT_OK);

    lt_wclr();
    ins(0x355, 0); dst(0x45u); areg(0u); put(84, 84, 1u);
    CHEQI(low(0), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_NONAME);
    PASS();
}
TH_REG("slow", 98, "b2r with somewhere to put it refuses on the value, not on the rule", slow98)

static const struct { uint32_t a, b; uint8_t p; } FCK[80] = {
    { 0x41188EBBu, 0x5D8CA6C2u, 0u },
    { 0x0D9320ACu, 0x4A71ADE7u, 0u },
    { 0x9A53270Cu, 0x6F240BF5u, 1u },
    { 0xEA911CB2u, 0x733E47FAu, 0u },
    { 0x27713971u, 0xD147BCD2u, 0u },
    { 0x8FB6B5C2u, 0x993AEA1Cu, 0u },
    { 0x31C51F87u, 0xCA9FF6C9u, 0u },
    { 0x6CADFE2Cu, 0x1B8CD606u, 1u },
    { 0xC7815AD2u, 0x31FB5BD1u, 0u },
    { 0x5804CF4Bu, 0xAFD8F8EBu, 0u },
    { 0xBB8B0132u, 0x1C11F824u, 0u },
    { 0xE68F5692u, 0xA084050Fu, 1u },
    { 0x0B315ED3u, 0x449536F5u, 1u },
    { 0x0D6F913Fu, 0x8CB91B80u, 0u },
    { 0x1AF81318u, 0x8A2BC3F5u, 0u },
    { 0xCD8D0EDFu, 0xCE62C7BBu, 0u },
    { 0x8F6CB510u, 0xE655D939u, 1u },
    { 0x480C7CA7u, 0xF084FFFAu, 0u },
    { 0x7BF8615Au, 0x4CF0C9D5u, 0u },
    { 0x0E8E4380u, 0xD41CE377u, 1u },
    { 0x42E61A7Eu, 0x0B6B2FB0u, 0u },
    { 0x3A89068Eu, 0x66F276D6u, 0u },
    { 0x3999B548u, 0x1CF680D7u, 0u },
    { 0x1492E683u, 0x1AA4BFA5u, 0u },
    { 0x4AEE1EFBu, 0x4C50491Fu, 0u },
    { 0xCA3752E5u, 0x6ED9C499u, 0u },
    { 0xEDAD6EA5u, 0xF6C5AE07u, 0u },
    { 0xADAF546Bu, 0xB735F5ADu, 0u },
    { 0x5030C84Au, 0x83C2A47Eu, 1u },
    { 0x58C37E2Au, 0x02882BD5u, 1u },
    { 0x8FAD8B3Du, 0xC1962B9Eu, 0u },
    { 0x5DF97F5Eu, 0x49C6D16Fu, 0u },
    { 0x14671343u, 0x6DB49166u, 1u },
    { 0x99EDCD96u, 0xE1A7DE3Eu, 1u },
    { 0xEC011EEFu, 0x67553B82u, 0u },
    { 0xF1FF58FBu, 0xCCA2762Bu, 0u },
    { 0x1FEA77C5u, 0xA42C5161u, 0u },
    { 0x0B482C7Cu, 0x6DACD338u, 1u },
    { 0x64BE3F3Bu, 0x8C8CBF56u, 1u },
    { 0xC6AE64DDu, 0x2D8135DBu, 0u },
    { 0xB6F1952Bu, 0x2B9931F7u, 0u },
    { 0x44865FC5u, 0xBEB95834u, 0u },
    { 0x0F6121AFu, 0x6B851DB2u, 1u },
    { 0x4B10FB08u, 0xC65EC0BCu, 0u },
    { 0xA7942222u, 0x49F4D428u, 0u },
    { 0x8F983316u, 0x48976256u, 0u },
    { 0x019E81F7u, 0xF3FC3F93u, 1u },
    { 0x022EAE2Bu, 0x73CAB213u, 1u },
    { 0xBD52F5C2u, 0x9DA8FFBBu, 0u },
    { 0x54E041BBu, 0x726ECF21u, 0u },
    { 0xB6DBFD78u, 0x696CF5D8u, 0u },
    { 0xE5B35A6Eu, 0x0A31D539u, 1u },
    { 0x11D2D9AAu, 0xF69D05CBu, 1u },
    { 0xC71992D1u, 0x41C752D7u, 0u },
    { 0x1EF7B49Cu, 0xF538F3A2u, 1u },
    { 0x9B0AB01Du, 0xCE9058F2u, 0u },
    { 0x2C13B8A4u, 0xF635A696u, 1u },
    { 0x867A81EDu, 0x0704D1C6u, 1u },
    { 0xBD1A5D48u, 0xD0926C5Au, 0u },
    { 0x26FCF82Du, 0x9A975E83u, 0u },
    { 0x3A357CB5u, 0x6B1F5428u, 0u },
    { 0xB700D481u, 0xC3C9DE15u, 0u },
    { 0x1FCAF9D1u, 0x210526C7u, 0u },
    { 0xC315AC66u, 0x97671F6Cu, 0u },
    { 0xF68BB980u, 0xA5682BEAu, 1u },
    { 0x337797A8u, 0xED4387E5u, 0u },
    { 0x31F66807u, 0x1106EF23u, 0u },
    { 0xE46254A4u, 0x46AF4D30u, 0u },
    { 0x8BCBAB53u, 0xB237B7B6u, 1u },
    { 0xA277954Au, 0xDC4130A3u, 0u },
    { 0x6E3DC70Bu, 0x294F24F3u, 1u },
    { 0x53673580u, 0x0F0BD2AEu, 1u },
    { 0x1BE7DA67u, 0x0D114638u, 0u },
    { 0x9BC2DC70u, 0xC74BE173u, 0u },
    { 0xAD29CF2Du, 0x23E03DCEu, 0u },
    { 0x6831280Bu, 0x5186C275u, 0u },
    { 0x4F4FC88Au, 0x750A8CB3u, 0u },
    { 0xB18E957Bu, 0x6B86F1A3u, 0u },
    { 0x75402EEEu, 0x4A9A2105u, 0u },
    { 0x573A959Du, 0x09E4E1E8u, 1u }
};

static void slow99(void)
{
    TH_NEEDHOST();
    for (uint32_t k = 0; k < 80u; k++)
        CHEQX(fchk(FCK[k].a, FCK[k].b), (uint32_t)FCK[k].p);
    PASS();
}
TH_REG("slow", 99, "eighty pairs nobody chose, and the card and the rule agree on all of them", slow99)

static void slow102(void)
{
    static const uint8_t WANT[4] = {
        LT_RM_RNE, LT_RM_RTN, LT_RM_RTP, LT_RM_RTZ
    };

    for (uint32_t r = 0; r < 4u; r++) {
        begin();
        movi(1u, 0x00FFFFFFu);
        ins(0x106, 1); dst(0u); breg(1u);
        put(74, 74, 0u); put(76, 75, 2u); put(85, 84, 2u); put(79, 78, r);
        CHEQI(low(0), LT_OK);
        CHEQI(LT_CRND(rmof(LT_IR_CVT)), (int64_t)WANT[r]);

        begin();
        movi(1u, 0x40600000u);
        ins(0x104, 1); dst(0u); breg(1u);
        put(76, 75, 2u); put(85, 84, 2u); put(79, 78, r);
        CHEQI(low(0), LT_OK);
        CHEQI(LT_CRND(rmof(LT_IR_CVT)), (int64_t)WANT[r]);
    }
    PASS();
}
TH_REG("slow", 102, "i2f and f2f hand their rounding mode to the convert", slow102)

static void slow103(void)
{
    static const uint8_t WANT[4] = {
        LT_IR_FROUND, LT_IR_FFLOOR, LT_IR_FCEIL, LT_IR_NOP
    };

    for (uint32_t r = 0; r < 4u; r++) {
        begin();
        movi(1u, 0x40600000u);
        ins(0x105, 1); dst(0u); breg(1u);
        put(72, 72, 1u); put(76, 75, 2u); put(85, 84, 2u);
        put(77, 77, 1u); put(79, 78, r);
        CHEQI(low(0), LT_OK);
        CHEQI(LT_CRND(rmof(LT_IR_CVT)), (int64_t)LT_RM_RNE);
        if (r == 3u) CHEQI(count(LT_IR_FROUND) + count(LT_IR_FFLOOR)
                           + count(LT_IR_FCEIL), 0u);
        else         CHEQI(count(WANT[r]), 1u);
    }
    PASS();
}
TH_REG("slow", 103, "f2i keeps truncating and rounds to integral first instead", slow103)

/* ---- lop3's predicate ---- */

static uint32_t lpd(uint32_t lut, uint32_t a, uint32_t b, uint32_t c,
                    uint32_t pand, uint32_t ps, uint32_t pn, uint32_t sv)
{
    begin();
    if (ps != 7u) {
        movi(8u, 5u);
        movi(9u, 5u);
        setp(ps, sv != 0u ? 2u : 5u, 8u, 9u);
    }
    movi(1u, a);
    movi(2u, b);
    movi(3u, c);
    ins(0x012, 1); dst(255u); areg(1u); breg(2u); creg(3u);
    put(79, 72, lut); put(80, 80, pand); put(83, 81, 0u);
    put(89, 87, ps); put(90, 90, pn);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    return seenp(0u, 0u);
}

static void slow104(void)
{
    static const uint32_t Z[6] = {
        0u, 1u, 0x80000000u, 0x7FFFFFFFu, 0xFFFFFFFFu, 0x00010000u
    };

    TH_NEEDHOST();
    for (uint32_t lut = 0; lut < 256u; lut++) {
        uint32_t r = lref(lut, 0xF0F0F0F0u, 0xCCCCCCCCu, 0xAAAAAAAAu);

        CHEQX(lpd(lut, 0xF0F0F0F0u, 0xCCCCCCCCu, 0xAAAAAAAAu, 0u, 7u, 1u, 0u),
              r != 0u ? 1u : 0u);
    }
    for (uint32_t k = 0; k < 6u; k++) {
        CHEQX(lpd(0xF0u, Z[k], 0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 7u, 1u, 0u),
              Z[k] != 0u ? 1u : 0u);
        CHEQX(lpd(0x0Fu, ~Z[k], 0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 7u, 1u, 0u),
              Z[k] != 0u ? 1u : 0u);
    }
    PASS();
}
TH_REG("slow", 104, "lop3 sets its predicate exactly when the answer is not zero", slow104)

static void slow105(void)
{
    TH_NEEDHOST();
    for (uint32_t pand = 0; pand < 2u; pand++)
        for (uint32_t pn = 0; pn < 2u; pn++)
            for (uint32_t sv = 0; sv < 2u; sv++)
                for (uint32_t z = 0; z < 2u; z++) {
                    uint32_t q = pn != 0u ? 1u - sv : sv;
                    uint32_t w = pand != 0u ? (z & q) : (z | q);

                    CHEQX(lpd(z != 0u ? 0xFFu : 0x00u, 0u, 0u, 0u,
                              pand, 1u, pn, sv), w);
                }

    CHEQX(lpd(0x00u, 0u, 0u, 0u, 0u, 7u, 1u, 0u), 0u);
    CHEQX(lpd(0x00u, 0u, 0u, 0u, 0u, 7u, 0u, 0u), 1u);
    CHEQX(lpd(0xFFu, 0u, 0u, 0u, 1u, 7u, 1u, 0u), 0u);
    CHEQX(lpd(0xFFu, 0u, 0u, 0u, 1u, 7u, 0u, 0u), 1u);
    PASS();
}
TH_REG("slow", 105, "bit 80 ors the zero test with the read predicate, or ands it", slow105)

static void slow106(void)
{
    TH_NEEDHOST();
    for (uint32_t p = 0; p < 3u; p++) {
        begin();
        movi(1u, 1u);
        movi(2u, 0u);
        movi(3u, 0u);
        ins(0x012, 1); dst(255u); areg(1u); breg(2u); creg(3u);
        put(79, 72, 0xF0u); put(83, 81, p); put(89, 87, 7u); put(90, 90, 1u);
        CHEQI(low(0), LT_OK);
        CHEQX(seenp(p, 0u), 1u);
    }
    PASS();
}
TH_REG("slow", 106, "83:81 picks which predicate lop3 lands on", slow106)

/* ---- Reduction ---- */

static uint32_t NL = 1u;

static int runsn(void)
{
    if (lt_bfix(&B) != LT_OK) return 0;
    if (!th_emit(&B)) return 0;

    memset(&LN, 0, sizeof LN);
    memset(OUT, 0, sizeof OUT);
    P[0] = (uint64_t)(uintptr_t)OUT;
    LN.arg[0] = (uint64_t)(uintptr_t)P;
    LN.lsz[0] = NL;
    LN.gsz[0] = 1u;
    return th_go(&LN);
}

static void spread(uint32_t r, int32_t bias)
{
    ins(0x919, 0); dst(r); put(79, 72, 0x21u);
    (void)low(0);
    movi(2u, (uint32_t)bias);
    ins(0x010, 1); dst(r); areg(r); breg(2u); creg(255u); addf();
    (void)low(0);
}

static void redux(uint32_t ur, uint32_t ra, uint32_t rop, uint32_t sgn)
{
    ins(0x3c4, 0);
    put(21, 16, ur); put(31, 24, ra);
    put(80, 78, rop); put(73, 73, sgn); put(89, 87, 7u);
}

static uint32_t rdo(uint32_t rop, uint32_t sgn, int32_t bias, uint32_t nl)
{
    begin89();
    NL = nl;
    spread(1u, bias);
    redux(6u, 1u, rop, sgn);
    if (low(0) != LT_OK) return 0xDEADBEEFu;
    movur(0u, 6u);
    movcb(4u, 0x160u);
    movcb(5u, 0x164u);
    stg(4u, 0u);
    sexit();
    return runsn() ? OUT[0] : 0xDEADBEEFu;
}

static void slow107(void)
{
    TH_NEEDHOST();
    CHEQX(rdo(3u, 0u, 0, 4u), 6u);
    CHEQX(rdo(0u, 0u, 1, 4u), 0u);
    CHEQX(rdo(1u, 0u, 1, 4u), 7u);
    CHEQX(rdo(2u, 0u, 1, 4u), 4u);
    PASS();
}
TH_REG("slow", 107, "redux reads 80:78 for the operation and slot a for the value", slow107)

static void slow108(void)
{
    TH_NEEDHOST();
    CHEQX(rdo(4u, 1u, -2, 4u), 0xFFFFFFFEu);
    CHEQX(rdo(4u, 0u, -2, 4u), 0u);
    CHEQX(rdo(5u, 1u, -2, 4u), 1u);
    CHEQX(rdo(5u, 0u, -2, 4u), 0xFFFFFFFFu);
    PASS();
}
TH_REG("slow", 108, "bit 73 signs redux, and min and max both notice", slow108)

static void slow109(void)
{
    for (uint32_t k = 0; k < 3u; k++) {
        begin89();
        redux(6u, 1u, k, 1u);
        lt_wclr();
        CHNE(low(0), LT_OK);
        CHNE(lt_wn(), 0u);
        CHNE(lt_wat(0), NULL);
        CHEQI(lt_wat(0)->code, LT_W_NORULE);
    }
    for (uint32_t k = 6u; k < 8u; k++) {
        begin89();
        redux(6u, 1u, k, 0u);
        lt_wclr();
        CHNE(low(0), LT_OK);
        CHNE(lt_wn(), 0u);
        CHEQI(lt_wat(0)->code, LT_W_NORULE);
    }
    PASS();
}
TH_REG("slow", 109, "a signed and, or or xor refuses, and so do the two unread codes", slow109)

static void mbar(uint32_t scp, uint32_t mmio, uint32_t sc)
{
    begin();
    ins(0x992, 0);
    put(78, 76, scp);
    put(72, 72, mmio);
    put(80, 80, sc);
}

static void slow110(void)
{
    static const uint32_t SC[3] = { 0u, 2u, 3u };

    for (uint32_t k = 0; k < 3u; k++) {
        mbar(SC[k], 0u, 0u);
        CHEQI(low(0), LT_OK);
        CHEQI(count(LT_IR_FENCE), 1u);
    }
    for (uint32_t k = 1u; k < 8u; k++) {
        if (k == 2u || k == 3u) continue;
        mbar(k, 0u, 0u);
        lt_wclr();
        CHNE(low(0), LT_OK);
        CHEQI(lt_wat(0)->code, LT_W_NORULE);
    }
    mbar(2u, 1u, 0u);
    lt_wclr();
    CHNE(low(0), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_NOMOD);
    mbar(2u, 0u, 1u);
    lt_wclr();
    CHNE(low(0), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_NOMOD);
    PASS();
}
TH_REG("slow", 110, "membar fences at any scope NAK names and refuses the rest", slow110)

static void cas(uint32_t d, uint32_t cmp, uint32_t new)
{
    begin();
    movcb(4u, 0x160u);
    movcb(5u, 0x164u);
    movi(0u, cmp);
    movi(1u, new);
    ins(0x3a9, 0);
    dst(d); areg(4u); breg(0u); creg(1u);
    put(72, 72, 1u);
    put(83, 81, 7u);
}

static void slow111(void)
{
    TH_NEEDHOST();
    cas(2u, 100u, 7u);
    CHEQI(low(0), LT_OK);
    sexit();
    OUT[0] = 100u;
    CHECK(runs());
    CHEQI(OUT[0], 7u);

    cas(2u, 99u, 7u);
    CHEQI(low(0), LT_OK);
    sexit();
    OUT[0] = 100u;
    CHECK(runs());
    CHEQI(OUT[0], 100u);

    cas(2u, 100u, 7u);
    CHEQI(low(0), LT_OK);
    stg(4u, 2u);
    sexit();
    OUT[0] = 100u;
    CHECK(runs());
    CHEQI(OUT[0], 100u);
    PASS();
}
TH_REG("slow", 111, "atomgc swaps on a match, leaves the word alone otherwise, and hands back what was there", slow111)

/* ---- The predicate file and the lane mask ---- */

static uint32_t lmlt(uint32_t nl)
{
    begin89();
    NL = nl;
    ins(0x919, 0); dst(0u); put(79, 72, 0x39u);
    if (low(0) != LT_OK) return 0xDEADBEEFu;
    movcb(4u, 0x160u);
    movcb(5u, 0x164u);
    stg(4u, 0u);
    sexit();
    return runsn() ? OUT[0] : 0xDEADBEEFu;
}

static void slow112(void)
{
    TH_NEEDHOST();
    CHEQX(lmlt(1u), 0u);
    CHEQX(lmlt(2u), 1u);
    CHEQX(lmlt(4u), 7u);
    CHEQX(lmlt(8u), 0x7Fu);
    PASS();
}
TH_REG("slow", 112, "s2r 0x39 is the mask of the lanes below this one", slow112)

static uint32_t p2rv(uint32_t m, uint32_t pv)
{
    begin89();
    NL = 1u;
    for (uint32_t k = 0; k < 7u; k++) {
        movi(1u, (pv >> k) & 1u);
        setp(k, 5u, 1u, 255u);
    }
    movi(3u, 0xF0F0F0F0u);
    ins(0x003, 4); dst(0u); areg(3u); bimm(m);
    if (low(0) != LT_OK) return 0xDEADBEEFu;
    movcb(4u, 0x160u);
    movcb(5u, 0x164u);
    stg(4u, 0u);
    sexit();
    return runsn() ? OUT[0] : 0xDEADBEEFu;
}

static void slow113(void)
{
    TH_NEEDHOST();
    CHEQX(p2rv(0xFFFFFFFFu, 0x7Fu), 0xF0F0F07Fu);
    CHEQX(p2rv(0x0000000Fu, 0x7Fu), 0xF0F0F0FFu);
    CHEQX(p2rv(0x00000000u, 0x7Fu), 0xF0F0F0F0u);
    CHEQX(p2rv(0x000000F0u, 0x7Fu), 0xF0F0F070u);
    CHEQX(p2rv(0x000000AAu, 0x7Fu), 0xF0F0F07Au);
    CHEQX(p2rv(0x00000100u, 0x7Fu), 0xF0F0F0F0u);
    CHEQX(p2rv(0x000000FFu, 0x15u), 0xF0F0F015u);
    CHEQX(p2rv(0x000000FFu, 0x00u), 0xF0F0F000u);
    PASS();
}
TH_REG("slow", 113, "p2r masks the predicate file into a word and slot a keeps the rest", slow113)

static uint32_t imdx(uint32_t p, uint32_t xe, uint32_t ng)
{
    begin();
    movi(1u, 6u);
    movi(2u, 7u);
    movi(3u, 5u);
    movi(4u, p);
    setp(0u, 5u, 4u, 255u);
    ins(0x024, 1); dst(0u); areg(1u); breg(2u); creg(3u);
    put(83, 81, 7u); put(74, 74, xe); put(75, 75, ng);
    put(89, 87, 0u); put(90, 90, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow114(void)
{
    TH_NEEDHOST();
    CHEQX(imdx(1u, 0u, 0u), 47u);
    CHEQX(imdx(1u, 1u, 0u), 48u);
    CHEQX(imdx(0u, 1u, 0u), 47u);
    CHEQX(imdx(1u, 0u, 1u), 37u);
    CHEQX(imdx(1u, 1u, 1u), 37u);
    CHEQX(imdx(0u, 1u, 1u), 36u);
    PASS();
}
TH_REG("slow", 114, "imad takes a carry in when bit 74 says so and not before", slow114)

static uint32_t w64x(uint32_t p, uint32_t xe, uint32_t ng, uint32_t rb)
{
    begin();
    movi(1u, 3u);
    movi(2u, 5u);
    movi(4u, 7u);
    movi(5u, 0u);
    movi(6u, p);
    setp(0u, 5u, 6u, 255u);
    ins(0x025, 1); dst(8u); areg(1u); breg(2u); creg(4u);
    put(83, 81, 7u); put(74, 74, xe); put(75, 75, ng);
    put(89, 87, 0u); put(90, 90, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store2(rb)) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow115(void)
{
    TH_NEEDHOST();
    CHEQX(w64x(1u, 0u, 0u, 8u), 22u);
    CHEQX(w64x(1u, 1u, 0u, 8u), 23u);
    CHEQX(w64x(0u, 1u, 0u, 8u), 22u);
    CHEQX(w64x(1u, 0u, 1u, 8u), 8u);
    CHEQX(w64x(1u, 1u, 1u, 8u), 8u);
    CHEQX(w64x(0u, 1u, 1u, 8u), 7u);
    CHEQX(w64x(0u, 1u, 1u, 9u), 0u);
    CHEQX(w64x(1u, 0u, 1u, 9u), 0u);
    PASS();
}
TH_REG("slow", 115, "imad wide adds its carry and negates the whole addend pair", slow115)

static uint32_t leax(uint32_t p, uint32_t xe)
{
    begin();
    movi(1u, 3u);
    movi(2u, 5u);
    movi(3u, p);
    setp(0u, 5u, 3u, 255u);
    ins(0x011, 1); dst(0u); areg(1u); breg(2u); creg(255u);
    put(83, 81, 7u); put(79, 75, 0u); put(74, 74, xe);
    put(89, 87, 0u); put(90, 90, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow116(void)
{
    TH_NEEDHOST();
    CHEQX(leax(1u, 0u), 8u);
    CHEQX(leax(1u, 1u), 9u);
    CHEQX(leax(0u, 1u), 8u);
    PASS();
}
TH_REG("slow", 116, "lea takes the same carry its x bit already named", slow116)

/* ---- A hundred and twenty-eight bits ---- */

static void beginsm(uint32_t n)
{
    begin();
    SM = LT_S_SM89;
    KD.smem = n;
    lt_slini(&S, &B, &VM, SM, &KD);
    (void)lt_slpre(&S);
}

static void stg128(uint32_t ra, uint32_t rb, uint32_t off)
{
    ins(0x986, 0); areg(ra); breg(rb); put(75, 73, 6u);
    put(90, 90, 1u); put(63, 40, off); put(69, 64, 63u); put(91, 91, 1u);
    (void)low(0);
}

static void ldg128(uint32_t d, uint32_t ra, uint32_t off)
{
    ins(0x981, 0); dst(d); areg(ra); put(75, 73, 6u);
    put(90, 90, 1u); put(63, 40, off); put(37, 32, 63u); put(91, 91, 1u);
    put(83, 81, 7u);
    (void)low(0);
}

static void sts128(uint32_t ra, uint32_t rb, uint32_t off)
{
    ins(0x988, 0); areg(ra); breg(rb); put(75, 73, 6u);
    put(63, 40, off); put(69, 64, 63u); put(91, 91, 1u);
    (void)low(0);
}

static void lds128(uint32_t d, uint32_t ra, uint32_t off)
{
    ins(0x984, 0); dst(d); areg(ra); put(75, 73, 6u);
    put(63, 40, off); put(37, 32, 63u); put(91, 91, 1u);
    (void)low(0);
}

static const uint32_t W128[4] = {
    0x7FC00001u, 0x80000000u, 0xFF800000u, 0x00000001u
};

static void quad(void)
{
    for (uint32_t k = 0; k < 4u; k++) movi(k, W128[k]);
}

static void slow117(void)
{
    uint32_t n0;

    TH_NEEDHOST();
    begin89();
    movcb(8u, 0x160u);
    movcb(9u, 0x164u);
    quad();
    n0 = count(LT_IR_LOAD);
    stg128(8u, 0u, 0u);
    ldg128(4u, 8u, 0u);
    stg128(8u, 4u, 16u);
    sexit();
    CHEQI(count(LT_IR_STORE), 4u);
    CHEQI(count(LT_IR_LOAD) - n0, 2u);
    memset(OUT, 0, sizeof OUT);
    CHECK(runs());
    for (uint32_t k = 0; k < 4u; k++) {
        CHEQX(OUT[k], W128[k]);
        CHEQX(OUT[k + 4u], W128[k]);
    }
    PASS();
}
TH_REG("slow", 117, "a 128-bit global store and load move four words unchanged", slow117)

static void slow118(void)
{
    TH_NEEDHOST();
    beginsm(64u);
    movcb(8u, 0x160u);
    movcb(9u, 0x164u);
    movi(10u, 0u);
    quad();
    sts128(10u, 0u, 0u);
    lds128(4u, 10u, 0u);
    stg128(8u, 4u, 0u);
    sexit();
    CHEQI(count(LT_IR_SSTORE), 2u);
    CHEQI(count(LT_IR_SLOAD), 2u);
    memset(OUT, 0, sizeof OUT);
    CHECK(runs());
    for (uint32_t k = 0; k < 4u; k++) CHEQX(OUT[k], W128[k]);
    PASS();
}
TH_REG("slow", 118, "a 128-bit shared store and load move four words unchanged", slow118)

static void slow119(void)
{
    TH_NEEDHOST();
    beginlm(64u);
    movi(10u, 0u);
    quad();
    ins(0x987, 0); areg(10u); breg(0u); put(75, 73, 6u);
    put(63, 40, 0u); put(69, 64, 63u); put(91, 91, 1u);
    CHEQI(low(0), LT_OK);
    ins(0x983, 0); dst(12u); areg(10u); put(75, 73, 6u);
    put(63, 40, 0u); put(37, 32, 63u); put(91, 91, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_LSTORE), 2u);
    CHEQI(count(LT_IR_LLOAD), 2u);
    CHECK(store2(15u));
    CHEQX(OUT[0], W128[3]);
    PASS();
}
TH_REG("slow", 119, "a 128-bit local store and load pair the same way", slow119)

static void slow120(void)
{
    lt_lrule_t r;

    begin89();
    clr();
    ins(0x984, 0); dst(4u); areg(2u); put(75, 73, 6u);
    put(37, 32, 63u); put(91, 91, 1u);
    CHEQI(lt_sdec(&I, W[0], W[1], SM), LT_OK);
    CHEQI(lt_slrul(&I, &r), LT_OK);
    CHSTR(r.mod, "b128");
    CHEQI(r.ity, LT_IT_B64);
    CHEQI(r.nstep, 3u);
    CHEQI(lt_sass_lstep[r.step].a[0], LT_LA_FLD + LT_SN_DST);
    CHEQI(lt_sass_lstep[r.step + 2u].a[0], LT_LA_HFLD + LT_SN_DST);
    PASS();
}
TH_REG("slow", 120, "ty 6 picks a rule of two 64-bit accesses eight apart", slow120)

static int64_t aimm(uint32_t op)
{
    int64_t v = -1;

    for (uint32_t k = 0; k < B.nins; k++)
        if (B.ins[k].op == (uint8_t)op) v = B.ins[k].imm;
    return v;
}

static void ldg89(uint32_t o)
{
    ins(0x981, 0); dst(4u); areg(2u); put(75, 73, 4u);
    put(90, 90, 1u); put(37, 32, 63u); put(91, 91, 1u);
    put(83, 81, 7u); put(86, 84, 1u); put(80, 77, o);
    (void)low(0);
}

static void ldg70(uint32_t o, uint32_t c)
{
    ins(0x381, 0); dst(4u); areg(2u); put(75, 73, 4u);
    put(72, 72, 1u); put(83, 81, 7u); put(86, 84, 1u);
    put(78, 77, c); put(80, 79, o);
    (void)low(0);
}

static void slow121(void)
{
    begin89();
    ldg89(0x0u);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_WEAK, LT_MS_LANE));
    ldg89(0x4u);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_WEAK, LT_MS_LANE));
    ldg89(0x5u);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    ldg89(0x7u);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    ldg89(0xau);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_SYSTEM));
    PASS();
}
TH_REG("slow", 121, "the strength field on a global load is the reach it asked for", slow121)

static void slow122(void)
{
    begin();
    ldg70(1u, 0u);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_WEAK, LT_MS_LANE));
    ldg70(0u, 3u);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_WEAK, LT_MS_LANE));
    ldg70(2u, 0u);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    ldg70(2u, 2u);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    ldg70(2u, 3u);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_SYSTEM));
    PASS();
}
TH_REG("slow", 122, "below sm80 the strength and the scope are two fields", slow122)

static void slow123(void)
{
    begin89();
    lt_wclr();
    ldg89(0xcu);
    CHEQ(lt_wn(), 1u);
    CHEQI(lt_wat(0)->code, LT_W_NOSOURCE);
    lt_wclr();
    ldg89(0xdu);
    CHEQ(lt_wn(), 1u);
    CHEQI(lt_wat(0)->code, LT_W_NOSOURCE);
    begin();
    lt_wclr();
    ldg70(2u, 1u);
    CHEQ(lt_wn(), 1u);
    CHEQI(lt_wat(0)->code, LT_W_NOSOURCE);
    lt_wclr();
    ldg70(3u, 3u);
    CHEQ(lt_wn(), 1u);
    CHEQI(lt_wat(0)->code, LT_W_NOSOURCE);
    PASS();
}
TH_REG("slow", 123, "a strength no permitted source names refuses rather than reading weak", slow123)

static void slow124(void)
{
    begin89();
    ins(0x984, 0); dst(4u); areg(2u); put(75, 73, 4u);
    put(37, 32, 63u); put(91, 91, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(aimm(LT_IR_SLOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    ins(0x983, 0); dst(6u); areg(2u); put(75, 73, 4u);
    put(37, 32, 63u); put(91, 91, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(aimm(LT_IR_LLOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    PASS();
}
TH_REG("slow", 124, "shared and local carry no field and take the reach NAK asserts", slow124)

static void slow125(void)
{
    begin89();
    ins(0xb1d, 0); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_BAR), 1u);
    CHEQI(count(LT_IR_FENCE), 2u);
    CHEQI(B.ins[B.nins - 3u].op, (uint8_t)LT_IR_FENCE);
    CHEQI(B.ins[B.nins - 3u].imm, LT_MPACK(LT_MO_RELEASE, LT_MS_GROUP));
    CHEQI(B.ins[B.nins - 2u].op, (uint8_t)LT_IR_BAR);
    CHEQI(B.ins[B.nins - 1u].op, (uint8_t)LT_IR_FENCE);
    CHEQI(B.ins[B.nins - 1u].imm, LT_MPACK(LT_MO_ACQUIRE, LT_MS_GROUP));
    PASS();
}
TH_REG("slow", 125, "a barrier that orders memory says so on both sides of itself", slow125)
/* ---- The shared address stride ---- */

static void sts32(uint32_t ra, uint32_t rb, uint32_t off, uint32_t str)
{
    ins(0x988, 0); areg(ra); breg(rb); put(75, 73, 4u);
    put(63, 40, off); put(69, 64, 63u); put(91, 91, 1u); put(79, 78, str);
    (void)low(0);
}

static void lds32(uint32_t d, uint32_t ra, uint32_t off, uint32_t str)
{
    ins(0x984, 0); dst(d); areg(ra); put(75, 73, 4u);
    put(63, 40, off); put(37, 32, 63u); put(91, 91, 1u); put(79, 78, str);
    (void)low(0);
}

static const uint32_t STRV[4] = {
    0x11110004u, 0x22220010u, 0x33330020u, 0x44440040u
};

static const uint32_t STRO[4] = { 4u, 16u, 32u, 64u };

static void slow126(void)
{
    TH_NEEDHOST();
    for (uint32_t k = 0; k < 4u; k++) {
        beginsm(256u);
        for (uint32_t j = 0; j < 4u; j++) {
            movi(8u + j, STRV[j]);
            sts32(255u, 8u + j, STRO[j], 0u);
        }
        movi(2u, 4u);
        lds32(6u, 2u, 0u, k);
        memset(OUT, 0, sizeof OUT);
        CHECK(store2(6u));
        CHEQX(OUT[0], STRV[k]);
    }
    PASS();
}
TH_REG("slow", 126, "the offset stride scales the address register by 1, 4, 8 and 16", slow126)

static void slow127(void)
{
    TH_NEEDHOST();
    for (uint32_t k = 0; k < 4u; k++) {
        beginsm(256u);
        movi(8u, STRV[0]);
        sts32(255u, 8u, STRO[0], 0u);
        lds32(6u, 255u, STRO[0], k);
        memset(OUT, 0, sizeof OUT);
        CHECK(store2(6u));
        CHEQX(OUT[0], STRV[0]);
    }
    PASS();
}
TH_REG("slow", 127, "the immediate offset is not scaled, only the register is", slow127)

/* ---- The packed half set ---- */

#define H1  0x3C00u
#define H2  0x4000u
#define H3  0x4200u
#define H4  0x4400u
#define H6  0x4600u
#define H8  0x4800u
#define H9  0x4880u

static void h2op(uint32_t op, uint32_t d, uint32_t a, uint32_t b, uint32_t swb)
{
    ins(op, 1); dst(d); areg(a); breg(b); put(61, 60, swb);
    (void)low(0);
}

static void slow128(void)
{
    TH_NEEDHOST();
    begin89();
    movi(4u, (H2 << 16) | H1);
    movi(5u, (H4 << 16) | H3);
    h2op(0x032u, 6u, 4u, 5u, 0u);
    memset(OUT, 0, sizeof OUT);
    CHECK(store2(6u));
    CHEQX(OUT[0], (H8 << 16) | H3);
    PASS();
}
TH_REG("slow", 128, "hmul2 multiplies both halves and puts them back where they were", slow128)

static void slow129(void)
{
    TH_NEEDHOST();
    begin89();
    movi(4u, (H2 << 16) | H1);
    movi(5u, (H4 << 16) | H3);
    h2op(0x032u, 6u, 4u, 5u, 2u);
    memset(OUT, 0, sizeof OUT);
    CHECK(store2(6u));
    CHEQX(OUT[0], (H6 << 16) | H3);

    begin89();
    movi(4u, (H2 << 16) | H1);
    movi(5u, (H4 << 16) | H3);
    h2op(0x032u, 6u, 4u, 5u, 3u);
    memset(OUT, 0, sizeof OUT);
    CHECK(store2(6u));
    CHEQX(OUT[0], (H8 << 16) | H4);
    PASS();
}
TH_REG("slow", 129, "a source swizzle feeds one half of an operand to both halves of the answer", slow129)

static void slow130(void)
{
    lt_lrule_t r;

    begin89();
    ins(0x031u, 1); dst(6u); areg(4u); breg(5u); creg(7u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_FMA), 2u);
    CHEQI(count(LT_IR_BOR), 1u);

    clr();
    ins(0x031u, 1); dst(6u); areg(4u); breg(5u); creg(7u);
    CHEQI(lt_sdec(&I, W[0], W[1], SM), LT_OK);
    CHEQI(lt_slrul(&I, &r), LT_OK);
    CHEQI(r.ity, LT_IT_F16);
    CHEQI(r.nstep, 6u);
    CHEQI(lt_sass_lstep[r.step].a[1], LT_LA_LSLOT + 0);
    CHEQI(lt_sass_lstep[r.step + 1u].a[1], LT_LA_HSLOT + 0);
    CHEQI(lt_sass_lstep[r.step + 1u].a[3], LT_LA_HSLOT + 2);
    PASS();
}
TH_REG("slow", 130, "hfma2 fuses a half at a time, and the rule names both halves", slow130)

static void slow131(void)
{
    TH_NEEDHOST();
    begin89();
    movi(4u, (H2 << 16) | H1);
    movi(5u, (H4 << 16) | H3);
    ins(0x030u, 1); dst(6u); areg(4u); breg(5u); put(72, 72, 1u);
    CHEQI(low(0), LT_OK);
    memset(OUT, 0, sizeof OUT);
    CHECK(store2(6u));
    CHEQX(OUT[0], (H2 << 16) | H2);
    PASS();
}
TH_REG("slow", 131, "the negate on an fp16 slot sits where nothing else reads it", slow131)

static void slow132(void)
{
    begin89();
    lt_wclr();
    ins(0x030u, 1); dst(6u); areg(4u); breg(5u); put(78, 78, 1u);
    CHEQI(low(0), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_NOSOURCE);

    begin89();
    lt_wclr();
    ins(0x032u, 1); dst(6u); areg(4u); breg(5u); put(61, 60, 1u);
    CHEQI(low(0), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_NOSOURCE);
    PASS();
}
TH_REG("slow", 132, "the f32 bit outside the shape the card runs, and the swizzle NAK names for a scalar source", slow132)

static void slow133(void)
{
    TH_NEEDHOST();
    begin89();
    movi(4u, (H4 << 16) | H3);
    ins(0x030u, 1); dst(6u); areg(255u); breg(4u);
    put(72, 72, 1u); put(78, 78, 1u); put(61, 60, 2u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_CVT), 1u);
    memset(OUT, 0, sizeof OUT);
    CHECK(store2(6u));
    CHEQX(OUT[0], 0x40400000u);

    begin89();
    movi(4u, (H4 << 16) | H3);
    ins(0x030u, 1); dst(6u); areg(255u); breg(4u);
    put(72, 72, 1u); put(78, 78, 1u); put(61, 60, 3u);
    CHEQI(low(0), LT_OK);
    memset(OUT, 0, sizeof OUT);
    CHECK(store2(6u));
    CHEQX(OUT[0], 0x40800000u);
    PASS();
}
TH_REG("slow", 133, "hadd2 against a negated RZ with the f32 bit is a convert, and the swizzle picks the half", slow133)

/* ---- lea's high half and its carry ---- */

static uint32_t leahi(uint32_t a, uint32_t c, uint32_t b, uint32_t sh)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    movi(3u, c);
    ins(0x011, 1); dst(0u); areg(1u); breg(2u); creg(3u);
    put(83, 81, 7u); put(79, 75, sh); put(80, 80, 1u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow134(void)
{
    TH_NEEDHOST();
    CHEQX(leahi(0x80000000u, 3u, 1u, 2u), 0xFu);
    CHEQX(leahi(0x12345678u, 0x9ABCDEF0u, 0u, 8u), 0xBCDEF012u);
    CHEQX(leahi(0xFFFFFFFFu, 7u, 0u, 0u), 7u);
    PASS();
}
TH_REG("slow", 134, "lea.hi shifts the pair and keeps the high word", slow134)

static uint32_t leahix(uint32_t p)
{
    begin();
    movi(1u, 0x80000000u);
    movi(2u, 1u);
    movi(3u, 3u);
    movi(4u, p);
    setp(0u, 5u, 4u, 255u);
    ins(0x011, 1); dst(0u); areg(1u); breg(2u); creg(3u);
    put(83, 81, 7u); put(79, 75, 2u); put(80, 80, 1u); put(74, 74, 1u);
    put(89, 87, 0u); put(90, 90, 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow135(void)
{
    TH_NEEDHOST();
    CHEQX(leahix(1u), 0x10u);
    CHEQX(leahix(0u), 0xFu);
    PASS();
}
TH_REG("slow", 135, "lea.hi.x adds the carry the x bit named", slow135)

static uint32_t leacout(uint32_t a, uint32_t b, uint32_t sh)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    movi(8u, 0u);
    movi(9u, 1u);
    ins(0x011, 1); dst(6u); areg(1u); breg(2u); creg(255u);
    put(83, 81, 0u); put(79, 75, sh);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    ins(0x007, 1); dst(0u); areg(9u); breg(8u); put(89, 87, 0u);
    if (low(16u) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow136(void)
{
    TH_NEEDHOST();
    CHEQX(leacout(0x80000000u, 0x80000000u, 0u), 1u);
    CHEQX(leacout(1u, 0xFFFFFFFFu, 0u), 1u);
    CHEQX(leacout(0x40000000u, 0u, 2u), 0u);
    CHEQX(leacout(1u, 2u, 4u), 0u);
    PASS();
}
TH_REG("slow", 136, "lea hands the carry out of its add to the predicate", slow136)

/* ---- prmt ---- */

static uint32_t prmt(uint32_t a, uint32_t b, uint32_t sel)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    ins(0x016, 4); dst(0u); areg(1u); bimm(sel); creg(2u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow137(void)
{
    TH_NEEDHOST();
    CHEQX(prmt(0x11223344u, 0x55667788u, 0x5410u), 0x77883344u);
    CHEQX(prmt(0x11223344u, 0x55667788u, 0x3210u), 0x11223344u);
    CHEQX(prmt(0x11223344u, 0x55667788u, 0x7654u), 0x55667788u);
    PASS();
}
TH_REG("slow", 137, "prmt picks a byte per nibble out of the pair", slow137)

static uint32_t prmtr(uint32_t a, uint32_t b, uint32_t sel)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    movi(3u, sel);
    ins(0x016, 1); dst(0u); areg(1u); breg(3u); creg(2u);
    if (low(0) != LT_OK) return 0xDEADBEEFu;
    if (!store()) return 0xDEADBEEFu;
    return OUT[0];
}

static void slow166(void)
{
    static const uint32_t SV[10][2] = {
        { 0x3210u, 0x81726354u },     { 0x7654u, 0xC5B6A798u },
        { 0x5410u, 0xA7986354u },     { 0xBA98u, 0xFF000000u },
        { 0xFEDCu, 0xFFFFFFFFu },     { 0x0F8Cu, 0x54FF00FFu },
        { 0xFFFF3210u, 0x81726354u }, { 0x12345410u, 0xA7986354u },
        { 0x89ABu, 0x000000FFu },     { 0xCDEFu, 0xFFFFFFFFu }
    };

    TH_NEEDHOST();
    for (uint32_t k = 0; k < 10u; k++)
        CHEQX(prmtr(0x81726354u, 0xC5B6A798u, SV[k][0]), SV[k][1]);
    PASS();
}
TH_REG("slow", 166, "prmt with its selector in a register gives what the card gave", slow166)

static void slow138(void)
{
    TH_NEEDHOST();
    CHEQX(prmt(0x80FF0180u, 0u, 0xba98u), 0xFFFF00FFu);
    CHEQX(prmt(0x11223344u, 0x55667788u, 0x9410u), 0x00883344u);
    CHEQX(prmt(0x11223344u, 0x55667788u, 0xcccdu), 0xFFFFFF00u);
    PASS();
}
TH_REG("slow", 138, "a selector nibble past seven spreads the byte's top bit", slow138)

/* ---- fmnmx flushing ---- */

static uint32_t mnmx(uint32_t a, uint32_t b, uint32_t ftz, uint32_t mx)
{
    begin();
    movi(1u, a);
    movi(2u, b);
    ins(0x009, 1); dst(0u); areg(1u); breg(2u);
    put(80, 80, ftz); put(89, 87, 7u); put(90, 90, mx);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store()) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow139(void)
{
    TH_NEEDHOST();
    CHEQX(mnmx(1u, 0x3F800000u, 0u, 0u), 1u);
    CHEQX(mnmx(1u, 0x3F800000u, 1u, 0u), 0u);
    CHEQX(mnmx(1u, 0xBF800000u, 1u, 1u), 0u);
    PASS();
}
TH_REG("slow", 139, "fmnmx with the ftz bit flushes what it is handed", slow139)

static void slow140(void)
{
    begin89();
    ins(0x23c, 0); dst(8u); areg(16u); breg(24u); creg(255u);
    put(75, 75, 1u); put(76, 76, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_FRAG), 4u);

    begin89();
    ins(0x23c, 0); dst(8u); areg(16u); breg(24u); creg(255u);
    put(75, 75, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_FRAG), 2u);

    begin89();
    ins(0x237, 0); dst(8u); areg(16u); breg(24u); creg(255u);
    put(74, 74, 1u); put(76, 76, 1u); put(78, 78, 1u); put(86, 85, 2u);
    put(75, 75, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_FRAG), 4u);

    begin89();
    ins(0x83b, 0); dst(8u); areg(16u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_SLOAD), 1u);

    begin89();
    ins(0x23c, 0); dst(8u); areg(16u); breg(24u); creg(255u);
    put(76, 76, 1u); put(83, 82, 2u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_FRAG), 4u);

    begin89();
    ins(0x23c, 0); dst(8u); areg(16u); breg(24u); creg(255u);
    put(75, 75, 1u); put(76, 76, 1u); put(83, 82, 2u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 140, "hmma and imma reach frag, ldsm scatters, f16 accumulate lowers", slow140)

/* ---- Conversion widths ---- */

static uint32_t dbhi(double d)
{
    uint64_t u;

    memcpy(&u, &d, 8u);
    return (uint32_t)(u >> 32);
}

static uint32_t i2fw(uint32_t ss, uint32_t ds, uint32_t sg, uint32_t lo,
                     uint32_t hi)
{
    begin();
    movi(1u, lo);
    movi(2u, hi);
    ins((ss == 3u || ds == 3u) ? 0x112u : 0x106u, 1); dst(0u); breg(1u);
    put(74, 74, sg); put(76, 75, ds); put(85, 84, ss);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store2(ds == 3u ? 1u : 0u)) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow141(void)
{
    TH_NEEDHOST();
    CHEQX(i2fw(3u, 3u, 1u, 0xFFFFFFFDu, 0xFFFFFFFFu), dbhi(-3.0));
    CHEQX(i2fw(3u, 2u, 1u, 0xFFFFFFFDu, 0xFFFFFFFFu), fb(-3.0f));
    CHEQX(i2fw(3u, 3u, 1u, 0u, 1u), dbhi(4294967296.0));
    CHEQX(i2fw(2u, 3u, 0u, 0xFFFFFFFFu, 0u), dbhi(4294967295.0));
    CHEQX(i2fw(2u, 3u, 1u, 0xFFFFFFFFu, 0u), dbhi(-1.0));
    CHEQX(i2fw(1u, 3u, 1u, 0x1234F678u, 0u), dbhi(-2440.0));
    CHEQX(i2fw(1u, 2u, 0u, 0x1234F678u, 0u), fb(63096.0f));
    CHEQX(i2fw(0u, 2u, 0u, 0x123456F8u, 0u), fb(248.0f));
    CHEQX(i2fw(0u, 2u, 1u, 0x123456F8u, 0u), fb(-8.0f));
    PASS();
}
TH_REG("slow", 141, "i2f takes its integer width from ssz and its float from dsz", slow141)

static void slow168(void)
{
    static const uint32_t CARD[16][2] = {
        { 0u,          0x0000u }, { 1u,          0x3C00u },
        { 0xFFFFFFFFu, 0xBC00u }, { 33u,         0x5020u },
        { 2049u,       0x6800u }, { 2051u,       0x6802u },
        { 4097u,       0x6C00u }, { 65519u,      0x7BFFu },
        { 65520u,      0x7C00u }, { 100000u,     0x7C00u },
        { 0xFFFE7960u, 0xFC00u }, { 0x7FFFFFFFu, 0x7C00u },
        { 0x80000000u, 0xFC00u }, { 65504u,      0x7BFFu },
        { 65535u,      0x7C00u }, { 0xFFFF0010u, 0xFC00u }
    };

    TH_NEEDHOST();
    for (uint32_t k = 0; k < 16u; k++)
        CHEQX(i2fw(2u, 1u, 1u, CARD[k][0], 0u), CARD[k][1]);
    CHEQX(i2fw(2u, 1u, 0u, 1u, 0u), 0xFFFFFFFFu);
    CHEQX(i2fw(1u, 1u, 1u, 1u, 0u), 0xFFFFFFFFu);
    PASS();
}
TH_REG("slow", 168, "a signed word into f16 is what the card gave, zeros above it, and the unmeasured widths refuse", slow168)

static uint32_t f2iw(uint32_t op, uint32_t ss, uint32_t ds, uint32_t r,
                     uint32_t lo, uint32_t hi, uint32_t rb)
{
    begin();
    movi(1u, lo);
    movi(2u, hi);
    ins(op, 1); dst(0u); breg(1u);
    put(72, 72, 1u); put(76, 75, ds); put(79, 78, r); put(85, 84, ss);
    put(77, 77, op == 0x105u ? 1u : 0u);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store2(rb)) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow142(void)
{
    TH_NEEDHOST();
    CHEQX(f2iw(0x111u, 3u, 3u, 3u, 0u, 0xC00C0000u, 0u), 0xFFFFFFFDu);
    CHEQX(f2iw(0x111u, 3u, 3u, 3u, 0u, 0xC00C0000u, 1u), 0xFFFFFFFFu);
    CHEQX(f2iw(0x111u, 3u, 3u, 1u, 0u, 0xC00C0000u, 0u), 0xFFFFFFFCu);
    CHEQX(f2iw(0x111u, 3u, 3u, 3u, 0u, 0x41F00000u, 1u), 1u);
    CHEQX(f2iw(0x111u, 2u, 3u, 3u, fb(-3.5f), 0u, 0u), 0xFFFFFFFDu);
    CHEQX(f2iw(0x111u, 2u, 3u, 3u, fb(-3.5f), 0u, 1u), 0xFFFFFFFFu);
    CHEQX(f2iw(0x111u, 3u, 2u, 3u, 0u, 0xC00C0000u, 0u), 0xFFFFFFFDu);
    CHEQX(f2iw(0x105u, 2u, 2u, 3u, fb(-3.5f), 0u, 0u), 0xFFFFFFFDu);
    PASS();
}
TH_REG("slow", 142, "f2i writes a 64-bit integer from either float width", slow142)

static lt_res_t cvtw(uint32_t op, uint32_t ss, uint32_t ds, uint32_t ntz)
{
    begin();
    ins(op, 1); dst(0u); breg(1u);
    put(76, 75, ds); put(85, 84, ss); put(77, 77, ntz);
    return low(0);
}

static void slow143(void)
{
    static const uint8_t RND[4] = {
        LT_IR_FROUND, LT_IR_FFLOOR, LT_IR_FCEIL, LT_IR_FTRUNC
    };

    CHEQI(cvtw(0x111u, 3u, 1u, 0u), LT_EHOLE);
    CHEQI(cvtw(0x111u, 3u, 0u, 0u), LT_EHOLE);
    CHEQI(cvtw(0x111u, 3u, 3u, 1u), LT_OK);
    CHEQI(cvtw(0x105u, 2u, 2u, 0u), LT_OK);
    CHEQI(cvtw(0x111u, 1u, 3u, 0u), LT_OK);
    CHEQI(cvtw(0x106u, 2u, 1u, 0u), LT_EHOLE);
    CHEQI(cvtw(0x112u, 3u, 3u, 0u), LT_OK);
    CHEQI(cvtw(0x113u, 3u, 2u, 0u), LT_EHOLE);
    CHEQI(cvtw(0x107u, 1u, 1u, 0u), LT_EHOLE);

    for (uint32_t r = 0; r < 4u; r++) {
        begin();
        ins(0x113, 1); dst(0u); breg(1u);
        put(76, 75, 3u); put(85, 84, 3u); put(79, 78, r);
        CHEQI(low(0), LT_OK);
        CHEQI(count(RND[r]), 1u);
    }
    PASS();
}
TH_REG("slow", 143, "a width the card never wrote refuses, either ntz lowers, and frnd rounds at double", slow143)

static uint32_t f2in(uint32_t op, uint32_t ss, uint32_t ds, uint32_t sg,
                     uint32_t ntz, uint32_t lo, uint32_t hi, uint32_t rb)
{
    begin();
    movi(1u, lo);
    movi(2u, hi);
    ins(op, 1); dst(0u); breg(1u);
    put(72, 72, sg); put(76, 75, ds); put(79, 78, 3u); put(85, 84, ss);
    put(77, 77, ntz);
    if (low(0) != LT_OK) return 0xFFFFFFFFu;
    if (!store2(rb)) return 0xFFFFFFFFu;
    return OUT[0];
}

static void slow153(void)
{
    TH_NEEDHOST();
    CHEQX(f2in(0x105u, 2u, 2u, 1u, 1u, 0x7FC00000u, 0u, 0u), 0u);
    CHEQX(f2in(0x105u, 2u, 2u, 1u, 0u, 0x7FC00000u, 0u, 0u), 0x80000000u);
    CHEQX(f2in(0x105u, 2u, 2u, 0u, 0u, 0xFFC00000u, 0u, 0u), 0x80000000u);
    CHEQX(f2in(0x111u, 3u, 2u, 1u, 0u, 0u, 0x7FF80000u, 0u), 0x80000000u);
    CHEQX(f2in(0x111u, 3u, 3u, 0u, 0u, 0u, 0x7FF80000u, 0u), 0u);
    CHEQX(f2in(0x111u, 3u, 3u, 0u, 0u, 0u, 0x7FF80000u, 1u), 0x80000000u);
    CHEQX(f2in(0x111u, 2u, 3u, 1u, 1u, 0x7FC00000u, 0u, 1u), 0u);
    CHEQX(f2in(0x111u, 3u, 2u, 1u, 0u, 0u, 0xC00C0000u, 0u), 0xFFFFFFFDu);
    PASS();
}
TH_REG("slow", 153, "f2i gives a nan nought with ntz set and the top bit alone with it clear", slow153)

static void slow144(void)
{
    TH_NEEDHOST();
    begin();
    dsrc(1u, 0x40040000u);
    ins(0x113, 1); dst(0u); breg(1u);
    put(76, 75, 3u); put(85, 84, 3u); put(79, 78, 1u);
    CHEQI(low(0), LT_OK);
    CHECK(store2(1u));
    CHEQX(OUT[0], 0x40000000u);

    begin();
    dsrc(1u, 0xC00C0000u);
    ins(0x113, 1); dst(0u); breg(1u);
    put(76, 75, 3u); put(85, 84, 3u); put(79, 78, 2u);
    CHEQI(low(0), LT_OK);
    CHECK(store2(1u));
    CHEQX(OUT[0], 0xC0080000u);
    PASS();
}
TH_REG("slow", 144, "frnd floors and ceils a double in place", slow144)

/* ---- Calls through the constant bank ---- */

#define TC_RABS   2u

static uint8_t BANK[16];

static uint32_t build3(const th_rel_t *brel, const char *unm)
{
    th_cub2_t d;

    memset(&d, 0, sizeof d);
    d.kn    = "caller";
    d.code  = CODE;
    d.clen  = 0x50u;
    d.fnm   = "callee";
    d.fcode = FCODE;
    d.flen  = 0x20u;
    d.cb0   = 0x168u;
    d.bank  = BANK;
    d.blen  = (uint32_t)sizeof BANK;
    d.bnum  = 4u;
    d.brel  = brel;
    d.nbrel = 1u;
    d.unm   = unm;
    return th_cub2(CB2, (uint32_t)sizeof CB2, &d);
}

static void bankcd(void)
{
    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);
    memset(BANK, 0, sizeof BANK);

    mvi(4); dst(0u); bimm(8u);                  word(0x00u);
    ins(0xb82, 0); dst(2u); areg(0u);
    bcb(4u, 0u); put(75, 73, 5u);               word(0x10u);
    mvi(4); dst(0u); bimm(0u);                  word(0x20u);
    ins(0x143, 1); areg(2u); breg(0u);          word(0x30u);
    ins(0x94d, 0); put(89, 87, 7u);             word(0x40u);
    ins(0x94d, 0); put(89, 87, 7u);             fword(0x00u);
    ins(0x94d, 0); put(89, 87, 7u);             fword(0x10u);
}

static int gref(const th_rel_t *r, const char *unm, uint16_t code,
                const char *what)
{
    lt_res_t rc;

    if (!lower2(build3(r, unm))) return 0;
    lt_wclr();
    rc = lt_slgrf(&S, &IM2, "caller");
    if (rc == LT_OK || lt_wn() == 0u) return 0;
    if (lt_wat(0)->code != code) return 0;
    return what == NULL || (lt_wat(0)->what != NULL
                            && strcmp(lt_wat(0)->what, what) == 0);
}

static void slow145(void)
{
    static const th_rel_t R = { 8u, TC_RABS, 3u, 0 };

    bankcd();
    CHECK(lower2(build3(&R, "vprintf")));
    CHEQI(lt_slgrf(&S, &IM2, "caller"), LT_OK);
    CHEQI(S.nsite, 1u);
    CHEQI(S.site[0].callee, (uint32_t)LT_MAX_SFN);
    PASS();
}
TH_REG("slow", 145, "a call through a bank slot naming vprintf is device printf", slow145)

static void slow146(void)
{
    static const th_rel_t R = { 8u, TC_RABS, 3u, 0 };

    bankcd();
    CHECK(gref(&R, "puts", LT_W_NOCALLEE, "puts"));
    PASS();
}
TH_REG("slow", 146, "a bank slot naming a function with no body says which", slow146)

static void slow147(void)
{
    static const th_rel_t R = { 8u, TC_RABS, 2u, 0 };

    bankcd();
    CHECK(lower2(build3(&R, NULL)));
    CHEQI(lt_slgrf(&S, &IM2, "caller"), LT_OK);
    CHEQI(S.nfn, 2u);
    CHEQI(S.nsite, 1u);
    CHEQI(S.site[0].callee, 1u);
    PASS();
}
TH_REG("slow", 147, "a bank slot naming a function in the module is a call site", slow147)

static void slow148(void)
{
    static const th_rel_t R = { 8u, TC_RABS, 3u, 0 };

    bankcd();
    ins(0x010, 4); dst(0u); areg(1u); bimm(8u); creg(255u);
    put(79, 77, 7u); put(80, 80, 1u);
    put(89, 87, 7u); put(90, 90, 1u);
    put(83, 81, 7u); put(86, 84, 7u);           word(0x00u);
    CHECK(gref(&R, "vprintf", LT_W_INDCALL, NULL));

    bankcd();
    mvi(4); dst(3u); bimm(0u);                  word(0x20u);
    CHECK(gref(&R, "vprintf", LT_W_INDCALL, NULL));

    bankcd();
    mvi(4); dst(0u); bimm(16u);                 word(0x00u);
    CHECK(gref(&R, "vprintf", LT_W_NOCALLEE, "call"));
    PASS();
}
TH_REG("slow", 148, "a bank call refuses when the slot or its index is not plain", slow148)

/* ---- Reading a constant bank the module lays out ---- */

static uint8_t GLB[32];

static uint32_t build4(const th_rel_t *brel, uint32_t nbrel, const char *unm)
{
    th_cub2_t d;

    memset(&d, 0, sizeof d);
    d.kn    = "caller";
    d.code  = CODE;
    d.clen  = 0x60u;
    d.fnm   = "callee";
    d.fcode = FCODE;
    d.flen  = 0x20u;
    d.cb0   = 0x168u;
    d.bank  = BANK;
    d.blen  = (uint32_t)sizeof BANK;
    d.bnum  = 4u;
    d.brel  = brel;
    d.nbrel = nbrel;
    d.unm   = unm;
    d.glb   = GLB;
    d.glen  = (uint32_t)sizeof GLB;
    d.gval  = 8u;
    return th_cub2(CB2, (uint32_t)sizeof CB2, &d);
}

static void bkcode(uint32_t bank, uint32_t o0, uint32_t o1)
{
    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);
    memset(BANK, 0, sizeof BANK);
    memset(GLB, 0, sizeof GLB);

    mvi(5); dst(4u); bcb(0u, 0x160u);           word(0x00u);
    mvi(5); dst(5u); bcb(0u, 0x164u);           word(0x10u);
    mvi(5); dst(2u); bcb(bank, o0);             word(0x20u);
    mvi(5); dst(3u); bcb(bank, o1);             word(0x30u);
    ins(0x986, 0); areg(4u); breg(2u);
    put(90, 90, 1u); put(75, 73, 5u);
    put(69, 64, 63u); put(91, 91, 1u);          word(0x40u);
    ins(0x94d, 0); put(89, 87, 7u);             word(0x50u);

    ins(0x94d, 0); put(89, 87, 7u);             fword(0x00u);
    ins(0x94d, 0); put(89, 87, 7u);             fword(0x10u);
}

static int bkrun(void)
{
    if (lt_slimg(&S, &IM2, "caller") != LT_OK) return 0;
    if (lt_bfix(&B) != LT_OK) return 0;
    if (!th_emit(&B)) return 0;

    memset(&LN, 0, sizeof LN);
    memset(OUT, 0, sizeof OUT);
    P[0] = (uint64_t)(uintptr_t)OUT;
    LN.arg[0] = (uint64_t)(uintptr_t)P;
    LN.gmem   = (uint64_t)(uintptr_t)B.gdat;
    LN.lsz[0] = 1u;
    LN.gsz[0] = 1u;
    return th_go(&LN);
}

static int bkref(uint16_t code, const char *what)
{
    lt_wclr();
    if (lt_slimg(&S, &IM2, "caller") == LT_OK || lt_wn() == 0u) return 0;
    if (lt_wat(0)->code != code) return 0;
    return what == NULL || (lt_wat(0)->what != NULL
                            && strcmp(lt_wat(0)->what, what) == 0);
}

static void slow160(void)
{
    static const th_rel_t R = { 8u, TC_RABS, 4u, 0x10 };
    uint64_t got;

    TH_NEEDHOST();
    bkcode(4u, 0x08u, 0x0cu);
    CHECK(lower2(build4(&R, 1u, NULL)));
    CHECK(bkrun());

    got = (uint64_t)OUT[0] | ((uint64_t)OUT[1] << 32);
    CHEQ(got, (uint64_t)(uintptr_t)B.gdat + 8u + 0x10u);
    PASS();
}
TH_REG("slow", 160, "a bank slot relocated to a global reads as its address", slow160)

static void slow161(void)
{
    static const th_rel_t R = { 8u, TC_RABS, 4u, 0 };

    TH_NEEDHOST();
    bkcode(4u, 0x00u, 0x04u);
    for (uint32_t k = 0; k < 8u; k++) BANK[k] = (uint8_t)(0x11u * (k + 1u));
    CHECK(lower2(build4(&R, 1u, NULL)));
    CHECK(bkrun());

    CHEQX(OUT[0], 0x44332211u);
    CHEQX(OUT[1], 0x88776655u);
    PASS();
}
TH_REG("slow", 161, "a bank word beside a relocation reads as the bytes it holds", slow161)

static void slow162(void)
{
    static const th_rel_t R = { 8u, TC_RABS, 3u, 0 };

    bkcode(4u, 0x08u, 0x0cu);
    CHECK(lower2(build4(&R, 1u, "iq2xs_grid")));
    CHECK(bkref(LT_W_NOADDR, "iq2xs_grid"));
    PASS();
}
TH_REG("slow", 162, "a bank slot naming a global with no body says which", slow162)

static void slow163(void)
{
    static const th_rel_t R = { 8u, TC_RETLO, 4u, 0 };

    bkcode(4u, 0x08u, 0x0cu);
    CHECK(lower2(build4(&R, 1u, NULL)));
    CHECK(bkref(LT_W_NORELOC, NULL));
    PASS();
}
TH_REG("slow", 163, "a bank slot relocated by something no rule reads refuses", slow163)

static void slow164(void)
{
    static const th_rel_t R = { 8u, TC_RABS, 4u, 0 };

    bkcode(4u, 0x18u, 0x1cu);
    CHECK(lower2(build4(&R, 1u, NULL)));
    CHECK(bkref(LT_W_CBRANGE, NULL));

    bkcode(5u, 0x00u, 0x04u);
    CHECK(lower2(build4(&R, 1u, NULL)));
    CHECK(bkref(LT_W_CBBANK, NULL));
    PASS();
}
TH_REG("slow", 164, "a read past the bank, or of a bank the module has not got, refuses", slow164)

/* ---- A jump through a table the module lays out ---- */

static uint32_t build5(const th_rel_t *brel, uint32_t nbrel)
{
    th_cub2_t d;

    memset(&d, 0, sizeof d);
    d.kn    = "caller";
    d.code  = CODE;
    d.clen  = 0xd0u;
    d.fnm   = "callee";
    d.fcode = FCODE;
    d.flen  = 0x20u;
    d.cb0   = 0x170u;
    d.bank  = BANK;
    d.blen  = (uint32_t)sizeof BANK;
    d.bnum  = 4u;
    d.brel  = brel;
    d.nbrel = nbrel;
    d.glb   = GLB;
    d.glen  = (uint32_t)sizeof GLB;
    d.gval  = 8u;
    return th_cub2(CB2, (uint32_t)sizeof CB2, &d);
}

static void ldcx(uint32_t rd, uint32_t ra, uint32_t bank, uint32_t off)
{
    ins(0xb82, 0); dst(rd); areg(ra); bcb(bank, off); put(75, 73, 4u);
}

static void jtarms(void)
{
    static const uint32_t T[4] = { 0x60u, 0x80u, 0xa0u, 0xffffffffu };

    memcpy(BANK, T, sizeof BANK);
    mvi(4); dst(6u); bimm(11u);                         word(0x60u);
    ins(0x947, 0); put(89, 87, 7u); put(81, 34, 12u);   word(0x70u);
    mvi(4); dst(6u); bimm(22u);                         word(0x80u);
    ins(0x947, 0); put(89, 87, 7u); put(81, 34, 4u);    word(0x90u);
    mvi(4); dst(6u); bimm(33u);                         word(0xa0u);
    ins(0x986, 0); areg(4u); breg(6u);
    put(90, 90, 1u); put(75, 73, 4u);
    put(69, 64, 63u); put(91, 91, 1u);                  word(0xb0u);
    ins(0x94d, 0); put(89, 87, 7u);                     word(0xc0u);
}

static void jtcode(uint32_t off)
{
    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);

    mvi(5); dst(4u); bcb(0u, 0x160u);                   word(0x00u);
    mvi(5); dst(5u); bcb(0u, 0x164u);                   word(0x10u);
    mvi(5); dst(1u); bcb(0u, 0x168u);                   word(0x20u);
    ldcx(2u, 1u, 4u, off);                              word(0x30u);
    mvi(4); dst(3u); bimm(0u);                          word(0x40u);
    ins(0x949, 0); areg(2u); put(89, 87, 7u);           word(0x50u);
    jtarms();

    ins(0x94d, 0); put(89, 87, 7u);                     fword(0x00u);
    ins(0x94d, 0); put(89, 87, 7u);                     fword(0x10u);
}

static int jtrun(uint32_t idx)
{
    memset(&LN, 0, sizeof LN);
    memset(OUT, 0, sizeof OUT);
    P[0] = (uint64_t)(uintptr_t)OUT;
    P[1] = idx;
    LN.arg[0] = (uint64_t)(uintptr_t)P;
    LN.gmem   = (uint64_t)(uintptr_t)B.gdat;
    LN.lsz[0] = 1u;
    LN.gsz[0] = 1u;
    return th_go(&LN);
}

static void slow169(void)
{
    static const uint32_t WANT[3] = { 11u, 22u, 33u };

    TH_NEEDHOST();
    jtcode(0u);
    CHECK(lower2(build5(NULL, 0u)));
    CHEQI(lt_slimg(&S, &IM2, "caller"), LT_OK);
    CHEQI(count(LT_IR_BRC), 3u);
    CHEQI(count(LT_IR_TRAP), 1u);
    CHEQI(lt_bfix(&B), LT_OK);
    CHECK(th_emit(&B));

    for (uint32_t k = 0; k < 3u; k++) {
        CHECK(jtrun(4u * k));
        CHEQI(OUT[0], WANT[k]);
    }
    PASS();
}
TH_REG("slow", 169, "a jump through a table of code offsets reaches the arm its index picks", slow169)

static void slow170(void)
{
    TH_NEEDHOST();
    jtcode(4u);
    CHECK(lower2(build5(NULL, 0u)));
    CHEQI(lt_slimg(&S, &IM2, "caller"), LT_OK);
    CHEQI(count(LT_IR_BRC), 2u);
    CHEQI(lt_bfix(&B), LT_OK);
    CHECK(th_emit(&B));

    CHECK(jtrun(0u));
    CHEQI(OUT[0], 22u);
    CHECK(jtrun(4u));
    CHEQI(OUT[0], 33u);
    PASS();
}
TH_REG("slow", 170, "a table that starts part way into its bank takes its arms from there on", slow170)

static void slow171(void)
{
    static const th_rel_t R = { 8u, TC_RABS, 4u, 0 };

    jtcode(0u);
    mvi(4); dst(2u); bimm(0x60u);                       word(0x30u);
    CHECK(lower2(build5(NULL, 0u)));
    CHECK(bkref(LT_W_NOSOURCE, "brx"));

    jtcode(0u);
    ins(0x947, 0); put(89, 87, 0u); put(81, 34, 4u);    word(0x20u);
    mvi(5); dst(1u); bcb(0u, 0x168u);                   word(0x40u);
    ldcx(2u, 1u, 4u, 0u);                               word(0x30u);
    CHECK(lower2(build5(NULL, 0u)));
    CHECK(bkref(LT_W_NOSOURCE, "brx"));

    jtcode(0u);
    CHECK(lower2(build5(&R, 1u)));
    CHECK(bkref(LT_W_NORELOC, "ldc"));
    PASS();
}
TH_REG("slow", 171, "a brx whose register is not one plain table word refuses", slow171)

static void slow172(void)
{
    TH_NEEDHOST();
    jtcode(4u);
    ldcx(6u, 1u, 4u, 4u);                               word(0x30u);
    ins(0x947, 0); put(89, 87, 7u); put(81, 34, 24u);   word(0x40u);
    ins(0x94d, 0); put(89, 87, 7u);                     word(0x50u);
    CHECK(lower2(build5(NULL, 0u)));
    CHEQI(lt_slimg(&S, &IM2, "caller"), LT_OK);
    CHEQI(lt_bfix(&B), LT_OK);
    CHECK(th_emit(&B));
    CHECK(jtrun(4u));
    CHEQX(OUT[0], 0xa0u);
    CHECK(jtrun(0u));
    CHEQX(OUT[0], 0x80u);

    jtcode(0u);
    ldcx(6u, 255u, 0u, 0x168u);                         word(0x30u);
    ins(0x947, 0); put(89, 87, 7u); put(81, 34, 24u);   word(0x40u);
    ins(0x94d, 0); put(89, 87, 7u);                     word(0x50u);
    CHECK(lower2(build5(NULL, 0u)));
    CHEQI(lt_slimg(&S, &IM2, "caller"), LT_OK);
    CHEQI(lt_bfix(&B), LT_OK);
    CHECK(th_emit(&B));
    CHECK(jtrun(77u));
    CHEQI(OUT[0], 77u);

    jtcode(0u);
    ldcx(6u, 1u, 4u, 0u); put(79, 78, 1u);              word(0x30u);
    CHECK(lower2(build5(NULL, 0u)));
    CHECK(bkref(LT_W_NOMOD, "lmod"));
    PASS();
}
TH_REG("slow", 172, "ldc reads its bank at the register's offset, and the modes nobody measured refuse", slow172)

/* ---- sgxt ---- */

static int sgx(uint32_t x, uint32_t n, uint32_t sgn, int imm)
{
    begin89();
    movi(1u, x);
    movi(3u, n);
    if (imm) { ins(0x01a, 4); dst(2u); areg(1u); bimm(n); }
    else     { ins(0x01a, 1); dst(2u); areg(1u); breg(3u); }
    put(73, 73, sgn);
    if (low(0) != LT_OK) return 0;
    OUT[0] = 0x5a5a5a5au;
    return store2(2u);
}

static void slow173(void)
{
    TH_NEEDHOST();
    CHECK(sgx(0xffffffa5u, 6u, 0u, 1));
    CHEQX(OUT[0], 0x25u);
    CHECK(sgx(0xffffffa5u, 6u, 1u, 0));
    CHEQX(OUT[0], 0xffffffe5u);
    CHECK(sgx(0x00000065u, 6u, 1u, 1));
    CHEQX(OUT[0], 0xffffffe5u);
    CHECK(sgx(0xffffffa5u, 0u, 1u, 0));
    CHEQX(OUT[0], 0u);
    CHECK(sgx(0x800000a5u, 32u, 0u, 0));
    CHEQX(OUT[0], 0x800000a5u);
    CHECK(sgx(0x800000a5u, 40u, 1u, 0));
    CHEQX(OUT[0], 0x800000a5u);

    begin89();
    lt_wclr();
    ins(0x01a, 4); dst(2u); areg(1u); bimm(6u); put(75, 75, 1u);
    CHEQI(low(0), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_NOMOD);
    PASS();
}
TH_REG("slow", 173, "sgxt keeps the low bits its count names, and the wrap regime refuses", slow173)

/* ---- vote with a predicate out ---- */

static int vot(uint32_t vop, uint32_t pn)
{
    begin89();
    ins(0x806, 0); dst(255u); put(73, 72, vop);
    put(83, 81, 0u); put(89, 87, 7u); put(90, 90, pn);
    if (low(0) != LT_OK) return 0;
    movi(6u, 5u);
    ins(0x007, 4); dst(2u); areg(6u); bimm(9u); put(89, 87, 0u);
    if (low(0) != LT_OK) return 0;
    OUT[0] = 0u;
    return store2(2u);
}

static void slow174(void)
{
    TH_NEEDHOST();
    CHECK(vot(0u, 0u));
    CHEQI(OUT[0], 5u);
    CHEQI(count(LT_IR_VALL), 1u);
    CHECK(vot(0u, 1u));
    CHEQI(OUT[0], 9u);
    CHECK(vot(1u, 0u));
    CHEQI(OUT[0], 5u);
    CHEQI(count(LT_IR_VANY), 1u);
    CHECK(vot(1u, 1u));
    CHEQI(OUT[0], 9u);
    CHECK(vot(2u, 1u));
    CHEQI(OUT[0], 5u);

    begin89();
    lt_wclr();
    ins(0x806, 0); dst(255u); put(73, 72, 3u);
    put(83, 81, 0u); put(89, 87, 7u);
    CHEQI(low(0), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_FIELDVAL);

    begin89();
    lt_wclr();
    ins(0x886, 0); put(21, 16, 63u); put(83, 81, 0u); put(89, 87, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_VALL), 1u);
    PASS();
}
TH_REG("slow", 174, "vote hands its predicate all, any or agreement, and voteu hands a uniform one", slow174)

static void slow165(void)
{
    TH_NEEDHOST();
    memset(CODE, 0, sizeof CODE);

    mvi(4); dst(1u); bimm(11u);                      word(0x00u);
    ins(0x947, 0); put(89, 87, 7u); put(81, 34, 4u);
    put(33, 32, 3u); put(31, 24, 0x7fu);                    word(0x10u);
    mvi(4); dst(1u); bimm(99u);                      word(0x20u);
    mvi(5); dst(4u); bcb(0u, 0x160u);                word(0x30u);
    mvi(5); dst(5u); bcb(0u, 0x164u);                word(0x40u);
    ins(0x386, 0); areg(4u); breg(1u);
    put(72, 72, 1u); put(75, 73, 4u);                       word(0x50u);
    ins(0x94d, 0); put(89, 87, 7u);                         word(0x60u);

    lt_bini(&B);
    lt_vini(&VM);
    memset(&KD, 0, sizeof KD);
    KD.cbase = 0x160u;
    KD.psize = 64u;
    lt_slini(&S, &B, &VM, LT_S_SM70, &KD);

    CHEQI(lt_slkrn(&S, CODE, 0x70u), LT_OK);
    CHEQI(count(LT_IR_BR), 1u);
    OUT[0] = 0u;
    CHECK(runs());
    CHEQI(OUT[0], 11u);

    memset(CODE, 0, sizeof CODE);
    ins(0x947, 0); put(89, 87, 7u); put(81, 34, 4u);
    put(33, 32, 3u); put(31, 24, 0x04u); put(15, 12, 8u);   word(0x00u);
    ins(0x94d, 0); put(89, 87, 7u);                         word(0x10u);
    lt_bini(&B);
    lt_vini(&VM);
    lt_slini(&S, &B, &VM, LT_S_SM70, &KD);
    CHECK(lt_slkrn(&S, CODE, 0x20u) != LT_OK);
    PASS();
}
TH_REG("slow", 165, "a branch taken while the wave is whole is taken, and a guarded one refuses", slow165)

static void slow167(void)
{
    TH_NEEDHOST();
    memset(CODE, 0, sizeof CODE);

    mvi(4); dst(1u); bimm(11u);                      word(0x00u);
    ins(0x947, 0); put(89, 87, 7u); put(81, 34, 4u);
    put(33, 32, 2u); put(31, 24, 0x7fu);                    word(0x10u);
    mvi(4); dst(1u); bimm(99u);                      word(0x20u);
    mvi(5); dst(4u); bcb(0u, 0x160u);                word(0x30u);
    mvi(5); dst(5u); bcb(0u, 0x164u);                word(0x40u);
    ins(0x386, 0); areg(4u); breg(1u);
    put(72, 72, 1u); put(75, 73, 4u);                       word(0x50u);
    ins(0x94d, 0); put(89, 87, 7u);                         word(0x60u);

    lt_bini(&B);
    lt_vini(&VM);
    memset(&KD, 0, sizeof KD);
    KD.cbase = 0x160u;
    KD.psize = 64u;
    lt_slini(&S, &B, &VM, LT_S_SM70, &KD);

    CHEQI(lt_slkrn(&S, CODE, 0x70u), LT_OK);
    CHEQI(count(LT_IR_BR), 0u);
    OUT[0] = 0u;
    CHECK(runs());
    CHEQI(OUT[0], 99u);

    memset(CODE, 0, sizeof CODE);
    ins(0x947, 0); put(89, 87, 7u); put(81, 34, 4u);
    put(33, 32, 2u); put(31, 24, 0x06u); put(15, 12, 9u);   word(0x00u);
    ins(0x94d, 0); put(89, 87, 7u);                         word(0x10u);
    lt_bini(&B);
    lt_vini(&VM);
    lt_slini(&S, &B, &VM, LT_S_SM70, &KD);
    CHECK(lt_slkrn(&S, CODE, 0x20u) != LT_OK);
    PASS();
}
TH_REG("slow", 167, "a branch taken only while the wave is split is never taken, and a guarded one refuses", slow167)

/* ---- A ret in the entry function ---- */

static void retcd(uint32_t reg, uint32_t imm)
{
    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);

    mvi(4); dst(1u); bimm(42u);                      word(0x00u);
    mvi(5); dst(4u); bcb(0u, 0x160u);                word(0x10u);
    mvi(5); dst(5u); bcb(0u, 0x164u);                word(0x20u);
    ins(0x386, 0); areg(4u); breg(1u);
    put(72, 72, 1u); put(75, 73, 4u);                       word(0x30u);
    ins(0x150, 4); areg(reg); bimm(imm);                    word(0x40u);
}

static int retlow(void)
{
    uint32_t n = th_cub(CB, (uint32_t)sizeof CB, "rett", CODE, 0x50u, 0x168u,
                        0u, 0u);

    if (n == 0u || lt_load(&IM, CB, n) != LT_OK) return 0;
    if (lt_skd(&KD, &IM, lt_sknm(&IM, 0), 0x160u) != LT_OK) return 0;
    lt_bini(&B);
    lt_vini(&VM);
    lt_slini(&S, &B, &VM, LT_S_SM89, &KD);
    return 1;
}

static void slow149(void)
{
    TH_NEEDHOST();

    retcd(4u, 0xFFFFFFB0u);
    CHECK(retlow());
    CHEQI(lt_slkrn(&S, IM.data + KD.code, KD.size), LT_OK);
    CHEQI(count(LT_IR_RET), 1u);
    CHEQI(count(LT_IR_EXIT), 0u);

    OUT[0] = 0u;
    CHECK(runs());
    CHEQI(OUT[0], 42u);
    PASS();
}
TH_REG("slow", 149, "a ret in the entry function finishes the lane", slow149)

static void slow150(void)
{
    retcd(4u, 0u);
    CHECK(retlow());
    lt_wclr();
    CHNE(lt_slkrn(&S, IM.data + KD.code, KD.size), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_STRAYRET);

    retcd(255u, 0xFFFFFFB0u);
    CHECK(retlow());
    lt_wclr();
    CHNE(lt_slkrn(&S, IM.data + KD.code, KD.size), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_STRAYRET);
    PASS();
}
TH_REG("slow", 150, "an entry ret not aimed at its own function start refuses", slow150)

/* ---- us2r ---- */

static void us2r(uint32_t ur, uint32_t idx)
{
    ins(0x9c3, 0); put(21, 16, ur); put(79, 72, idx);
}

static void slow151(void)
{
    begin89();
    us2r(4u, 0x26u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_SREG), 1u);

    for (uint32_t k = 0; k < B.nins; k++)
        if (B.ins[k].op == LT_IR_SREG) CHEQI(B.ins[k].imm, LT_SR_GID_Y);
    PASS();
}
TH_REG("slow", 151, "us2r puts a block's index into a uniform register", slow151)

static void slow152(void)
{
    begin89();
    lt_wclr();
    us2r(4u, 0x21u);
    CHEQI(low(0), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_FIELDVAL);

    begin89();
    lt_wclr();
    us2r(4u, 0x39u);
    CHEQI(low(0), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_FIELDVAL);
    PASS();
}
TH_REG("slow", 152, "a value that differs between lanes never lands in a uniform register", slow152)

/* ---- The uniform datapath ---- */

static void udst(uint32_t n) { put(21, 16, n); }

static void slow158(void)
{
    begin89();
    ins(0x092, 1); udst(4u); areg(1u); breg(2u); creg(63u);
    put(79, 72, 0xC0u); put(83, 81, 7u); put(89, 87, 7u); put(91, 91, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_BAND), 1u);
    PASS();
}
TH_REG("slow", 158, "ulop3 computes into a uniform register", slow158)

static void slow154(void)
{
    begin89();
    ins(0x08c, 1); areg(1u); breg(2u);
    put(70, 68, 7u); put(78, 76, 1u); put(83, 81, 0u);
    put(86, 84, 7u); put(89, 87, 7u); put(91, 91, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_CMP), 1u);

    ins(0x087, 1); udst(5u); areg(3u); breg(4u);
    put(89, 87, 0u); put(91, 91, 1u);
    CHEQI(low(0x10), LT_OK);
    CHEQI(count(LT_IR_SEL), 1u);
    PASS();
}
TH_REG("slow", 154, "a uniform compare sets a uniform predicate usel then reads", slow154)

static void slow155(void)
{
    begin89();
    ins(0x3c2, 0); udst(6u); areg(7u); put(83, 81, 7u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_READFRST), 1u);
    PASS();
}
TH_REG("slow", 155, "r2ur takes the first active lane into a uniform register", slow155)

static void slow156(void)
{
    begin89();
    ins(0x98f, 0); areg(2u); put(63, 32, 0x40u); put(90, 87, 4u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_NOP), 1u);
    PASS();
}
TH_REG("slow", 156, "cache control leaves nothing behind", slow156)

static void slow157(void)
{
    begin89();
    ins(0x090, 1); udst(4u); areg(1u); breg(2u); creg(63u);
    put(79, 77, 7u); put(80, 80, 1u); put(89, 87, 7u); put(90, 90, 1u);
    put(83, 81, 0u); put(86, 84, 7u); put(91, 91, 1u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_CMP), 1u);
    PASS();
}
TH_REG("slow", 157, "uiadd3 hands its carry out to the vector predicate file", slow157)

static void slow159(void)
{
    begin89();
    ins(0x15c, 4);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_TRAP), 1u);
    CHEQI(count(LT_IR_NOP), 0u);
    CHEQI(B.nterm, 1u);
    PASS();
}
TH_REG("slow", 159, "bpt stops the wave rather than lowering to nothing", slow159)

/* ---- Device printf ---- */

static char     PTX[1024];
static uint32_t PLOST;

static uint32_t build6(void)
{
    static const th_rel_t R[2] = {
        { 0u, TC_RABS, 4u, 0 }, { 8u, TC_RABS, 3u, 0 }
    };
    th_cub2_t d;

    memset(&d, 0, sizeof d);
    d.kn    = "caller";
    d.code  = CODE;
    d.clen  = 0xc0u;
    d.fnm   = "callee";
    d.fcode = FCODE;
    d.flen  = 0x20u;
    d.cb0   = 0x168u;
    d.bank  = BANK;
    d.blen  = (uint32_t)sizeof BANK;
    d.bnum  = 4u;
    d.brel  = R;
    d.nbrel = 2u;
    d.unm   = "vprintf";
    d.glb   = GLB;
    d.glen  = (uint32_t)sizeof GLB;
    d.gval  = 8u;
    return th_cub2(CB2, (uint32_t)sizeof CB2, &d);
}

static void prcode(const char *fmt)
{
    SM = LT_S_SM89;
    memset(CODE, 0, sizeof CODE);
    memset(FCODE, 0, sizeof FCODE);
    memset(BANK, 0, sizeof BANK);
    memset(GLB, 0, sizeof GLB);
    strncpy((char *)GLB + 8, fmt, sizeof GLB - 9u);

    mvi(5); dst(8u); bcb(0u, 0x160u);           word(0x00u);
    mvi(5); dst(9u); bcb(0u, 0x164u);           word(0x10u);
    mvi(5); dst(6u); bcb(0u, 0x160u);           word(0x20u);
    mvi(5); dst(7u); bcb(0u, 0x164u);           word(0x30u);
    mvi(5); dst(4u); bcb(4u, 0u);               word(0x40u);
    mvi(5); dst(5u); bcb(4u, 4u);               word(0x50u);
    mvi(4); dst(0u); bimm(8u);                  word(0x60u);
    ins(0xb82, 0); dst(2u); areg(0u);
    bcb(4u, 0u); put(75, 73, 5u);               word(0x70u);
    mvi(4); dst(0u); bimm(0u);                  word(0x80u);
    ins(0x143, 1); areg(2u); breg(0u);          word(0x90u);
    ins(0x986, 0); areg(8u); breg(4u);
    put(90, 90, 1u); put(75, 73, 4u);
    put(69, 64, 63u); put(91, 91, 1u);          word(0xa0u);
    ins(0x94d, 0); put(89, 87, 7u);             word(0xb0u);

    ins(0x94d, 0); put(89, 87, 7u);             fword(0x00u);
    ins(0x94d, 0); put(89, 87, 7u);             fword(0x10u);
}

static uint32_t prrun(uint32_t a0, uint32_t a1, uint32_t lanes)
{
    lt_prng_t r[1];

    if (!lower2(build6())) return 0u;
    if (lt_slimg(&S, &IM2, "caller") != LT_OK) return 0u;
    if (lt_bfix(&B) != LT_OK || !th_emit(&B)) return 0u;

    memset(&LN, 0, sizeof LN);
    OUT[0] = a0; OUT[1] = a1;
    P[0] = (uint64_t)(uintptr_t)OUT;
    LN.arg[0] = (uint64_t)(uintptr_t)P;
    LN.gmem   = (uint64_t)(uintptr_t)B.gdat;
    LN.lsz[0] = lanes;
    LN.gsz[0] = 1u;
    if (!th_go(&LN)) return 0u;
    r[0].at  = LN.gmem;
    r[0].len = B.gmem;
    r[0].p   = B.gdat;
    return lt_bprn(B.gdat + B.pat, B.psz, r, 1u, PTX, (uint32_t)sizeof PTX,
                   &PLOST);
}

static void slow175(void)
{
    TH_NEEDHOST();
    prcode("n=%d m=%u\n");
    CHEQI(prrun(42u, 7u, 1u), 9u);
    CHSTR(PTX, "n=42 m=7\n");
    CHEQI(OUT[0], 2u);
    CHECK(B.psz != 0u && B.pat + B.psz <= B.gmem);

    prcode("100%% of none\n");
    CHEQI(prrun(42u, 7u, 1u), 13u);
    CHSTR(PTX, "100% of none\n");
    CHEQI(OUT[0], 0u);
    PASS();
}
TH_REG("slow", 175, "a kernel that calls vprintf leaves its line for the host and gets its count back", slow175)

static void slow176(void)
{
    TH_NEEDHOST();
    prcode("x%%y");
    CHEQI(prrun(5u, 0u, 4u), 12u);
    CHSTR(PTX, "x%yx%yx%yx%y");
    CHEQI(OUT[0], 0u);
    PASS();
}
TH_REG("slow", 176, "every lane that prints gets a record of its own", slow176)

static void slow187(void)
{
    TH_NEEDHOST();
    prcode("x%%y");
    CHEQI(prrun(5u, 0u, 300u), 255u * 3u);
    CHEQI(PLOST, 45u);
    CHEQI(prrun(5u, 0u, 2u), 6u);
    CHEQI(PLOST, 0u);
    PASS();
}
TH_REG("slow", 187, "a ring that fills drops the records that do not fit and says how many", slow187)

/* ---- What the card was asked ---- */

static int fmp(uint32_t a, uint32_t b, uint32_t pd, uint32_t ftz)
{
    begin89();
    movi(1u, a);
    movi(2u, b);
    ins(0x020, 1); dst(0u); areg(1u); breg(2u);
    put(86, 84, pd); put(80, 80, ftz);
    if (low(0) != LT_OK) return 0;
    OUT[0] = 0x55u;
    return store2(0u);
}

static void slow177(void)
{
    TH_NEEDHOST();
    CHECK(fmp(0x40400000u, 0x40a00000u, 3u, 0u));
    CHEQX(OUT[0], 0x40f00000u);
    CHECK(fmp(0x40400000u, 0x40a00000u, 1u, 0u));
    CHEQX(OUT[0], 0x3ff00000u);
    CHECK(fmp(0x40400000u, 0x40a00000u, 7u, 0u));
    CHEQX(OUT[0], 0x42f00000u);
    CHECK(fmp(0x7f000000u, 0x40000000u, 3u, 0u));
    CHEQX(OUT[0], 0x7f000000u);
    CHECK(fmp(0x00ffffffu, 0x3fc00001u, 2u, 0u));
    CHEQX(OUT[0], 0x00600000u);
    CHECK(fmp(0x00ffffffu, 0x3fc00001u, 2u, 1u));
    CHEQX(OUT[0], 0u);

    begin89();
    lt_wclr();
    ins(0x020, 1); dst(0u); areg(1u); breg(2u); put(86, 84, 0u);
    CHEQI(low(0), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_FIELDVAL);
    PASS();
}
TH_REG("slow", 177, "fmul scales its product by the power of two its pdiv names before it rounds", slow177)

static int i2s(uint32_t ss, uint32_t sg, uint32_t sub)
{
    begin89();
    movi(1u, 0x84838281u);
    ins(0x106, 1); dst(0u); breg(1u);
    put(76, 75, 2u); put(85, 84, ss); put(74, 74, sg); put(61, 60, sub);
    if (low(0) != LT_OK) return 0;
    OUT[0] = 0x55u;
    return store2(0u);
}

static void slow178(void)
{
    TH_NEEDHOST();
    CHECK(i2s(0u, 0u, 3u));
    CHEQX(OUT[0], 0x43040000u);
    CHECK(i2s(0u, 1u, 0u));
    CHEQX(OUT[0], 0xc2fe0000u);
    CHECK(i2s(0u, 1u, 2u));
    CHEQX(OUT[0], 0xc2fa0000u);
    CHECK(i2s(1u, 0u, 1u));
    CHEQX(OUT[0], 0x47048300u);
    CHECK(i2s(1u, 1u, 0u));
    CHEQX(OUT[0], 0xc6fafe00u);
    CHECK(i2s(2u, 0u, 3u));
    CHEQX(OUT[0], 0x4f048383u);
    lt_wclr();
    CHECK(!i2s(1u, 0u, 2u));
    CHEQI(lt_wat(0)->code, LT_W_FIELDVAL);
    PASS();
}
TH_REG("slow", 178, "i2f reads the byte or the half its sub names, and a half past the second refuses", slow178)

static int fst(uint32_t a, uint32_t b, uint32_t cmp, uint32_t pn)
{
    begin89();
    movi(1u, a);
    movi(2u, b);
    ins(0x00a, 1); dst(0u); areg(1u); breg(2u);
    put(79, 76, cmp); put(89, 87, 7u); put(90, 90, pn);
    if (low(0) != LT_OK) return 0;
    OUT[0] = 0x55u;
    return store2(0u);
}

static void slow179(void)
{
    TH_NEEDHOST();
    CHECK(fst(0x3f800000u, 0x40000000u, 1u, 0u));
    CHEQX(OUT[0], 0x3f800000u);
    CHECK(fst(0x3f800000u, 0x40000000u, 4u, 0u));
    CHEQX(OUT[0], 0u);
    CHECK(fst(0x3f800000u, 0x7fc00000u, 8u, 0u));
    CHEQX(OUT[0], 0x3f800000u);
    CHECK(fst(0x3f800000u, 0x7fc00000u, 9u, 0u));
    CHEQX(OUT[0], 0x3f800000u);
    CHECK(fst(0x3f800000u, 0x40000000u, 1u, 1u));
    CHEQX(OUT[0], 0u);
    PASS();
}
TH_REG("slow", 179, "fset writes one or nought as a float, and its predicate has to hold as well", slow179)

static int lng(uint32_t a, uint32_t b, uint32_t sh)
{
    begin89();
    movi(1u, a);
    movi(2u, b);
    movi(6u, 5u);
    ins(0x011, 1); dst(0u); areg(1u); breg(2u); creg(255u);
    put(72, 72, 1u); put(79, 75, sh); put(83, 81, 0u);
    put(89, 87, 7u); put(90, 90, 1u);
    if (low(0) != LT_OK) return 0;
    ins(0x007, 4); dst(3u); areg(6u); bimm(9u); put(89, 87, 0u);
    if (low(0) != LT_OK) return 0;
    movcb(4u, 0x160u);
    movcb(5u, 0x164u);
    stg(4u, 3u);
    ins(0x010, 4); dst(4u); areg(4u); bimm(4u); creg(255u);
    put(79, 77, 7u); put(80, 80, 1u);
    put(89, 87, 7u); put(90, 90, 1u);
    put(83, 81, 7u); put(86, 84, 7u);
    if (low(0) != LT_OK) return 0;
    stg(4u, 0u);
    sexit();
    OUT[0] = OUT[1] = 0x55u;
    return runs();
}

static void slow180(void)
{
    TH_NEEDHOST();
    CHECK(lng(5u, 100u, 2u));
    CHEQX(OUT[1], 0x50u);
    CHEQI(OUT[0], 5u);
    CHECK(lng(100u, 5u, 2u));
    CHEQX(OUT[1], 0xfffffe75u);
    CHEQI(OUT[0], 9u);
    CHECK(lng(0u, 0u, 0u));
    CHEQX(OUT[1], 0u);
    CHEQI(OUT[0], 5u);
    PASS();
}
TH_REG("slow", 180, "lea with its first source negated subtracts, and the predicate is set where nothing was borrowed", slow180)

static int f2m(uint32_t h1, uint32_t bf)
{
    begin89();
    movi(1u, 0x3f800000u);
    movi(2u, 0x40000000u);
    movi(3u, 0xaaaabbbbu);
    ins(0x03e, 1); dst(0u); areg(1u); breg(2u); creg(3u);
    put(78, 78, 1u); put(72, 72, h1); put(76, 76, bf);
    if (low(0) != LT_OK) return 0;
    OUT[0] = 0x55u;
    return store2(0u);
}

static void slow181(void)
{
    TH_NEEDHOST();
    CHECK(f2m(0u, 0u));
    CHEQX(OUT[0], 0xbbbb4000u);
    CHECK(f2m(1u, 0u));
    CHEQX(OUT[0], 0xaaaa4000u);
    CHECK(f2m(1u, 1u));
    CHEQX(OUT[0], 0xaaaa4000u);
    PASS();
}
TH_REG("slow", 181, "f2fp with merge keeps a half of its third source above the one it converts", slow181)

static int r2p(uint32_t v, uint32_t mask, uint32_t p)
{
    begin89();
    movi(1u, v);
    movi(6u, 5u);
    ins(0x004, 4); areg(1u); bimm(0x7fu);
    if (low(0) != LT_OK) return 0;
    movi(1u, ~v);
    ins(0x004, 4); areg(1u); bimm(mask);
    if (low(0) != LT_OK) return 0;
    ins(0x007, 4); dst(2u); areg(6u); bimm(9u); put(89, 87, p);
    if (low(0) != LT_OK) return 0;
    OUT[0] = 0x55u;
    return store2(2u);
}

static void slow182(void)
{
    TH_NEEDHOST();
    CHECK(r2p(0x5au, 0x7eu, 1u));
    CHEQI(OUT[0], 9u);
    CHECK(r2p(0x5au, 0x7eu, 2u));
    CHEQI(OUT[0], 5u);
    CHECK(r2p(0x5au, 0x1eu, 6u));
    CHEQI(OUT[0], 5u);
    CHECK(r2p(0x5au, 0x1eu, 4u));
    CHEQI(OUT[0], 9u);
    CHECK(r2p(0x5au, 0x00u, 0u));
    CHEQI(OUT[0], 9u);
    PASS();
}
TH_REG("slow", 182, "r2p moves the bits its mask names into the predicates and leaves the rest", slow182)

static int exq(uint32_t bit, uint32_t pn)
{
    begin89();
    movi(1u, bit);
    movi(2u, 7u);
    ins(0x004, 4); areg(1u); bimm(1u);
    if (low(0) != LT_OK) return 0;
    ins(0x94d, 0); put(89, 87, 0u); put(90, 90, pn);
    if (low(0x40u) != LT_OK) return 0;
    OUT[0] = 0x55u;
    return store2(2u);
}

static void slow183(void)
{
    TH_NEEDHOST();
    CHECK(exq(1u, 0u));
    CHEQX(OUT[0], 0x55u);
    CHECK(exq(1u, 1u));
    CHEQI(OUT[0], 7u);
    CHECK(exq(0u, 0u));
    CHEQI(OUT[0], 7u);
    CHECK(exq(0u, 1u));
    CHEQX(OUT[0], 0x55u);
    PASS();
}
TH_REG("slow", 183, "exit with a predicate of its own ends only the lanes where it holds", slow183)

static void slow184(void)
{
    uint32_t want;

    TH_NEEDHOST();
    begin89();
    movi(4u, (uint32_t)(uintptr_t)OUT);
    ins(0x030u, 1); dst(6u); areg(255u); breg(4u);
    put(72, 72, 1u); put(78, 78, 1u); put(61, 60, 3u);
    CHEQI(low(0), LT_OK);
    CHECK(store2(6u));
    want = OUT[0];

    begin89();
    ins(0x030u, 3); dst(6u); areg(255u); bcb(0u, 0x160u);
    put(72, 72, 1u); put(78, 78, 1u); put(61, 60, 3u);
    CHEQI(low(0), LT_OK);
    CHECK(store2(6u));
    CHEQX(OUT[0], want);

    begin89();
    lt_wclr();
    ins(0x030u, 3); dst(6u); areg(4u); bcb(0u, 0x160u);
    CHEQI(low(0), LT_EHOLE);
    PASS();
}
TH_REG("slow", 184, "hadd2 with the f32 bit converts a half out of the constant bank as it does out of a register", slow184)

static void slow185(void)
{
    begin89();
    ins(0x947, 0); put(32, 32, 1u); put(14, 12, 0u);
    put(89, 87, 7u); put(81, 34, 4u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_BRC), 1u);
    CHEQI(count(LT_IR_BR), 1u);

    begin89();
    ins(0x947, 0); put(32, 32, 1u); put(89, 87, 1u); put(81, 34, 4u);
    CHEQI(low(0), LT_OK);
    CHEQI(count(LT_IR_BRC), 1u);
    PASS();
}
TH_REG("slow", 185, "a bra marked uniform with no second predicate is the branch it would be unmarked", slow185)

static int f2z(uint32_t v, uint32_t rnd, uint32_t ftz)
{
    begin89();
    movi(1u, v);
    ins(0x105, 1); dst(0u); breg(1u);
    put(76, 75, 2u); put(85, 84, 2u); put(79, 78, rnd); put(80, 80, ftz);
    put(77, 77, 1u); put(72, 72, 1u);
    if (low(0) != LT_OK) return 0;
    OUT[0] = 0x55u;
    return store2(0u);
}

static int frz(uint32_t v, uint32_t rnd, uint32_t ftz)
{
    begin89();
    movi(1u, v);
    ins(0x107, 1); dst(0u); breg(1u);
    put(76, 75, 2u); put(85, 84, 2u); put(79, 78, rnd); put(80, 80, ftz);
    if (low(0) != LT_OK) return 0;
    OUT[0] = 0x55u;
    return store2(0u);
}

static void slow186(void)
{
    TH_NEEDHOST();
    CHECK(frz(1u, 2u, 0u));
    CHEQX(OUT[0], 0x3f800000u);
    CHECK(frz(1u, 2u, 1u));
    CHEQX(OUT[0], 0u);
    CHECK(frz(0x80000001u, 1u, 0u));
    CHEQX(OUT[0], 0xbf800000u);
    CHECK(frz(0x80000001u, 1u, 1u));
    CHEQX(OUT[0], 0x80000000u);
    CHECK(frz(0x00800000u, 2u, 1u));
    CHEQX(OUT[0], 0x3f800000u);
    CHECK(f2z(1u, 2u, 0u));
    CHEQI(OUT[0], 1u);
    CHECK(f2z(1u, 2u, 1u));
    CHEQI(OUT[0], 0u);
    CHECK(f2z(0x80000001u, 1u, 0u));
    CHEQX(OUT[0], 0xffffffffu);
    CHECK(f2z(0x80000001u, 1u, 1u));
    CHEQI(OUT[0], 0u);
    PASS();
}
TH_REG("slow", 186, "frnd and f2i with flush to zero take a denormal for nought before they round", slow186)
