/*
 * tsass.c — SASS decode.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_sass.h"

static lt_sinst_t I;
static uint64_t   W[2];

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

static uint64_t get(uint32_t hb, uint32_t lb)
{
    uint64_t v = 0;
    for (uint32_t b = hb + 1u; b-- > lb;)
        v = (v << 1) | ((W[b >> 6] >> (b & 63u)) & 1ull);
    return v;
}

static lt_res_t dec(lt_stgt_t sm)
{
    return lt_sdec(&I, W[0], W[1], sm);
}

static void sass01(void)
{
    CHNE(lt_sprov, NULL);
    CHECK(strncmp(lt_sprov, "nak-mesa-", 9) == 0);
    CHECK(strlen(lt_sprov) > 9);
    CHNE(lt_sinsn, 0u);
    CHNE(lt_smatn, 0u);
    CHNE(lt_sfldn, 0u);

    CHNE(lt_sprov2, NULL);
    CHECK(strncmp(lt_sprov2, "probed-driver-", 14) == 0);
    CHNE(lt_sprobedn, 0u);
    CHECK(lt_sprobedn < lt_sinsn);

    for (uint32_t k = 0; k < lt_sprobedn; k++) {
        uint32_t j = 0;

        while (j < lt_sinsn && strcmp(lt_sins[j].mnem, lt_sprobed[k]) != 0) j++;
        CHECK(j < lt_sinsn);
    }
    PASS();
}
TH_REG("sass", 1, "the table names the Mesa commit it came from", sass01)

static void sass02(void)
{
    clr();
    put(11, 0, 0x919);
    put(23, 16, 5);
    put(79, 72, 0x21);
    put(14, 12, 3);
    put(15, 15, 1);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "s2r");
    CHEQI(I.f[LT_SN_DST], 5);
    CHEQI(I.f[LT_SN_IDX], 0x21);
    CHEQI(I.f[LT_SN_PRED], 3);
    CHEQI(I.f[LT_SN_PNOT], 1);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHSTR(I.mnem, "s2r");
    CHEQI(I.f[LT_SN_PRED], 3);
    put(15, 12, 7);
    CHEQI(dec(LT_S_SM80), LT_OK);
    CHEQI(I.f[LT_SN_PRED], 7);
    CHEQI(I.f[LT_SN_PNOT], 0);
    PASS();
}
TH_REG("sass", 2, "s2r and the predicate guard", sass02)

static void sass03(void)
{
    for (uint32_t t = LT_S_SM70; t < LT_S_COUNT; t++) {
        clr();
        CHEQI(dec((lt_stgt_t)t), LT_EHOLE);
        CHEQ(I.mnem, NULL);
        W[0] = ~0ull;
        W[1] = ~0ull;
        CHEQI(dec((lt_stgt_t)t), LT_EHOLE);
        CHEQ(I.mnem, NULL);
    }
    clr();
    put(11, 0, 0x919);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHEQI(dec(LT_S_UNK), LT_EISA);
    PASS();
}
TH_REG("sass", 3, "all-zero, all-ones and an unknown SM are refused", sass03)

static void sass04(void)
{
    clr();
    put(8, 0, 0x010);
    put(11, 9, 1);
    put(31, 24, 1);
    put(39, 32, 2);
    put(71, 64, 3);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "iadd3");
    CHEQI(I.form, 1);
    CHEQ(I.src[0].kind, LT_SK_REG);
    CHEQI(I.src[0].reg, 1);
    CHEQ(I.src[1].kind, LT_SK_REG);
    CHEQI(I.src[1].reg, 2);
    CHEQ(I.src[2].kind, LT_SK_REG);
    CHEQI(I.src[2].reg, 3);

    put(11, 9, 2);
    put(63, 32, 0xDEADBEEFu);
    put(71, 64, 9);
    CHEQI(dec(LT_S_SM75), LT_OK);
    CHEQ(I.src[2].kind, LT_SK_IMM);
    CHECK(I.src[2].imm == 0xDEADBEEFu);
    CHEQ(I.src[1].kind, LT_SK_REG);
    CHEQI(I.src[1].reg, 9);

    put(11, 9, 4);
    CHEQI(dec(LT_S_SM80), LT_OK);
    CHEQ(I.src[1].kind, LT_SK_IMM);
    CHECK(I.src[1].imm == 0xDEADBEEFu);
    CHEQ(I.src[2].kind, LT_SK_REG);
    CHEQI(I.src[2].reg, 9);

    put(63, 32, 0);
    put(11, 9, 5);
    put(53, 38, 0x1234);
    put(58, 54, 3);
    CHEQI(dec(LT_S_SM86), LT_OK);
    CHEQ(I.src[1].kind, LT_SK_CB);
    CHEQI(I.src[1].cbo, 0x1234);
    CHEQI(I.src[1].cbi, 3);
    CHEQI(I.src[1].cx, 0);
    CHEQ(I.src[2].kind, LT_SK_REG);

    put(11, 9, 3);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHEQ(I.src[2].kind, LT_SK_CB);
    CHEQI(I.src[2].cbo, 0x1234);
    CHEQ(I.src[1].kind, LT_SK_REG);

    put(63, 32, 0);
    put(11, 9, 6);
    put(37, 32, 0x2A);
    put(91, 91, 1);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHEQ(I.src[1].kind, LT_SK_UREG);
    CHEQI(I.src[1].reg, 0x2A);
    CHEQI(I.src[1].cx, 1);

    put(11, 9, 7);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHEQ(I.src[2].kind, LT_SK_UREG);
    CHEQI(I.src[2].reg, 0x2A);
    CHEQ(I.src[1].kind, LT_SK_REG);

    put(11, 9, 0);
    CHEQI(dec(LT_S_SM70), LT_EHOLE);
    PASS();
}
TH_REG("sass", 4, "the seven ALU forms place iadd3 operands", sass04)

static void sass05(void)
{
    clr();
    put(8, 0, 0x021);
    put(11, 9, 2);
    put(31, 24, 4);
    put(72, 72, 1);
    put(63, 32, 0xC0000000u);
    put(71, 64, 255);
    put(75, 75, 1);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "fadd");
    CHEQ(I.src[2].kind, LT_SK_IMM);
    CHECK(I.src[2].imm == 0xC0000000u);
    CHEQI(I.src[2].neg, 0);
    CHEQI(I.src[2].abs, 0);
    CHEQ(I.src[1].kind, LT_SK_REG);
    CHEQI(I.src[1].reg, 255);
    CHEQI(I.src[1].neg, 1);
    CHEQI(I.src[1].abs, 0);
    CHEQI(I.src[0].neg, 1);
    CHEQI(I.src[0].abs, 0);
    put(11, 9, 4);
    CHEQI(dec(LT_S_SM70), LT_EHOLE);
    PASS();
}
TH_REG("sass", 5, "an immediate owns its slot's modifier bits", sass05)

static void sass06(void)
{
    clr();
    put(8, 0, 0x010);
    put(11, 9, 5);
    put(53, 38, 0x40);
    put(58, 54, 0);
    put(37, 32, 0x11);
    put(91, 91, 1);
    CHEQI(dec(LT_S_SM75), LT_OK);
    CHEQ(I.src[1].kind, LT_SK_CB);
    CHEQI(I.src[1].cx, 1);
    CHEQI(I.src[1].reg, 0x11);
    CHEQI(I.src[1].cbo, 0x40);
    PASS();
}
TH_REG("sass", 6, "a bindless constant names its uniform register", sass06)

static void sass07(void)
{
    clr();
    put(11, 0, 0x381);
    put(72, 72, 1);
    put(80, 77, 0xA);
    put(63, 40, 0x123456);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "ldg");
    CHEQI(I.f[LT_SN_E], 1);
    CHEQI(I.f[LT_SN_OFF], 0x123456);
    CHEQI(I.on[LT_SN_UR], 0);
    CHEQI(I.f[LT_SN_SCO], 2);
    CHEQI(I.f[LT_SN_ORD], 2);
    CHEQI(dec(LT_S_SM75), LT_OK);
    CHSTR(I.mnem, "ldg");
    CHEQI(I.f[LT_SN_E], 1);
    CHEQI(I.on[LT_SN_UR], 0);
    CHEQI(I.f[LT_SN_SCO], 2);
    CHEQI(I.f[LT_SN_ORD], 2);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHSTR(I.mnem, "ldg");
    CHEQI(I.f[LT_SN_E], 1);
    CHEQI(I.on[LT_SN_SCO], 0);
    CHEQI(I.f[LT_SN_ORD], 0xA);
    CHEQI(I.f[LT_SN_OFF], 0x123456);

    clr();
    put(11, 0, 0x981);
    put(90, 90, 1);
    put(80, 77, 0xA);
    put(37, 32, 0x21);
    put(66, 64, 5);
    put(67, 67, 1);
    CHEQI(dec(LT_S_SM70), LT_EHOLE);
    CHEQI(dec(LT_S_SM75), LT_OK);
    CHSTR(I.mnem, "ldg");
    CHEQI(I.f[LT_SN_E], 1);
    CHEQI(I.f[LT_SN_UR], 0x21);
    CHEQI(I.f[LT_SN_RP], 5);
    CHEQI(I.f[LT_SN_RPN], 1);
    CHEQI(I.on[LT_SN_SCO], 1);
    CHEQI(I.f[LT_SN_SCO], 2);
    CHEQI(I.f[LT_SN_ORD], 2);
    CHEQI(dec(LT_S_SM80), LT_OK);
    CHEQI(I.on[LT_SN_SCO], 0);
    CHEQI(I.f[LT_SN_ORD], 0xA);
    CHEQI(dec(LT_S_SM86), LT_OK);
    CHEQI(I.f[LT_SN_ORD], 0xA);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHEQI(I.f[LT_SN_ORD], 0xA);
    PASS();
}
TH_REG("sass", 7, "ldg gains an opcode at sm75 and changes its order field at sm80", sass07)

static void sass08(void)
{
    uint64_t m = (1ull << 48) - 1ull;

    clr();
    put(11, 0, 0x947);
    put(81, 34, (uint64_t)(-16) & m);
    put(89, 87, 7);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "bra");
    CHEQX(I.flags & (LT_SF_BRANCH | LT_SF_REL), LT_SF_BRANCH | LT_SF_REL);
    CHECK(I.rel == -16);
    CHECK(I.f[LT_SN_OFF] == ((uint64_t)(-16) & m));
    CHEQI(I.f[LT_SN_PS], 7);
    put(81, 34, 0x1000);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHECK(I.rel == 0x1000);
    put(81, 34, 0x800000000000ull);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHECK(I.rel == -(int64_t)0x800000000000ll);

    clr();
    put(11, 0, 0x547);
    put(26, 24, 4);
    put(27, 27, 1);
    put(32, 32, 1);
    put(91, 91, 1);
    put(81, 34, 0x20);
    CHEQI(dec(LT_S_SM75), LT_EHOLE);
    CHEQI(dec(LT_S_SM80), LT_OK);
    CHSTR(I.mnem, "bra.u");
    CHEQI(I.f[LT_SN_UP], 4);
    CHEQI(I.f[LT_SN_UN], 1);
    CHEQI(I.f[LT_SN_BU], 1);
    CHEQI(I.f[LT_SN_UB], 1);
    CHECK(I.rel == 0x20);
    PASS();
}
TH_REG("sass", 8, "branch offsets straddle the halves and sign-extend", sass08)

static void sass09(void)
{
    clr();
    put(11, 0, 0x918);
    put(108, 105, 0xB);
    put(109, 109, 1);
    put(112, 110, 5);
    put(115, 113, 6);
    put(121, 116, 0x2D);
    put(125, 122, 9);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "nop");
    CHEQI(I.f[LT_SN_DELAY], 0xB);
    CHEQI(I.f[LT_SN_YLD], 1);
    CHEQI(I.f[LT_SN_WRB], 5);
    CHEQI(I.f[LT_SN_RDB], 6);
    CHEQI(I.f[LT_SN_WTM], 0x2D);
    CHEQI(I.f[LT_SN_REUSE], 9);
    CHEQI(I.on[LT_SN_DST], 0);
    CHEQI(I.flags, 0);
    PASS();
}
TH_REG("sass", 9, "scheduling controls ride in the top half", sass09)

static void sass10(void)
{
    clr();
    put(11, 0, 0x94d);
    put(89, 87, 7);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "exit");
    CHEQX(I.flags & LT_SF_EXIT, LT_SF_EXIT);
    CHEQI(I.f[LT_SN_PS], 7);
    clr();
    put(11, 0, 0xb1d);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHSTR(I.mnem, "bar");
    CHEQX(I.flags & LT_SF_WAIT, LT_SF_WAIT);
    PASS();
}
TH_REG("sass", 10, "exit and bar carry their flags", sass10)

/* ---- Round trip ---- */

static lt_ssrc_t X[3];
static uint8_t   ON[LT_SN_COUNT];

static void xmod(uint32_t k, uint32_t j, uint32_t mods, uint32_t pat)
{
    const lt_sslot_t *sl = &lt_sslot[mods == 2u ? 1u : 0u][j];

    if (mods == 3u) {
        if (j != 1u) return;
        put(sl->neg, sl->neg, 1);
        X[k].neg = 1;
        return;
    }

    put(sl->neg, sl->neg, 1);
    put(sl->abs, sl->abs, pat & 1u);
    X[k].neg = 1;
    X[k].abs = (uint8_t)(pat & 1u);
    if ((sl->has & LT_SS_SWZ) == 0u) return;
    put(sl->swz.hi, sl->swz.lo, pat ? 3u : 2u);
    X[k].swz = (uint8_t)(pat ? 3u : 2u);
}

static void xreg(uint32_t k, uint32_t j, uint32_t hb, uint32_t lb, uint32_t r,
                 uint32_t mods, uint32_t pat)
{
    put(hb, lb, r);
    X[k].kind = LT_SK_REG;
    X[k].reg  = r;
    if (mods) xmod(k, j, mods, pat);
}

static void xb(uint32_t k, lt_skind_t kind, uint32_t mods, uint32_t pat)
{
    switch (kind) {
    case LT_SK_REG:
        xreg(k, 1u, 39, 32, 0x22, mods, pat);
        break;
    case LT_SK_IMM:
        put(63, 32, pat ? 0xFFFFFFFFu : 0x0C0FFEE1u);
        X[k].kind = LT_SK_IMM;
        X[k].imm  = pat ? 0xFFFFFFFFu : 0x0C0FFEE1u;
        break;
    case LT_SK_CB:
        put(53, 38, 0xBEEF);
        put(58, 54, 0x15);
        X[k].kind = LT_SK_CB;
        X[k].cbo  = 0xBEEF;
        X[k].cbi  = 0x15;
        if (mods) xmod(k, 1u, mods, pat);
        break;
    case LT_SK_UREG:
        put(37, 32, 0x2A);
        put(91, 91, 1);
        X[k].kind = LT_SK_UREG;
        X[k].reg  = 0x2A;
        X[k].cx   = 1;
        if (mods) xmod(k, 1u, mods, pat);
        break;
    case LT_SK_NONE:
    case LT_SK_COUNT:
        break;
    }
}

static int rtsrc(const lt_si_t *e, uint32_t k)
{
    const lt_ssrc_t *a = &I.src[k], *b = &X[k];

    if (a->kind == b->kind && a->reg == b->reg && a->imm == b->imm &&
        a->cbi == b->cbi && a->cbo == b->cbo && a->neg == b->neg &&
        a->abs == b->abs && a->swz == b->swz && a->cx == b->cx)
        return 0;
    printf("  %s form %u src%u: kind %d/%d reg %u/%u imm %08X/%08X "
           "cb %u:%u/%u:%u mods %u%u%u/%u%u%u\n",
           e->mnem, I.form, k, (int)a->kind, (int)b->kind, a->reg, b->reg,
           a->imm, b->imm, a->cbi, a->cbo, b->cbi, b->cbo,
           a->neg, a->abs, a->cx, b->neg, b->abs, b->cx);
    return 1;
}

static int rtfld(const lt_si_t *e)
{
    int bad = 0;

    for (uint32_t k = 0; k < e->fcnt; k++) {
        lt_sfld_t f = lt_sfld[e->fbase + k];
        uint64_t  v = get(f.hi, f.lo);
        if (I.f[f.id] != v || I.on[f.id] != 1u) {
            printf("  %s form %u field %s: %llX != %llX\n", e->mnem, I.form,
                   lt_sfnm[f.id], (unsigned long long)I.f[f.id], (unsigned long long)v);
            bad++;
        }
    }
    for (uint32_t id = 0; id < LT_SN_COUNT; id++)
        if (I.on[id] != ON[id]) {
            printf("  %s form %u reports %s it was not given\n", e->mnem, I.form, lt_sfnm[id]);
            bad++;
        }
    return bad;
}

static int rtone(const lt_si_t *e, lt_stgt_t sm, uint32_t form, uint32_t pat)
{
    int bad = 0;

    clr();
    memset(X, 0, sizeof X);
    memset(ON, 0, sizeof ON);

    for (uint32_t k = 0; k < e->fcnt; k++) {
        lt_sfld_t f = lt_sfld[e->fbase + k];
        uint32_t  w = (uint32_t)f.hi - f.lo + 1u;
        uint64_t  m = (w >= 64u) ? ~0ull : ((1ull << w) - 1ull);
        uint64_t  v = pat ? m : (((uint64_t)k * 0x9E3779B1ull + 3ull) & m);
        put(f.hi, f.lo, v);
        ON[f.id] = 1;
    }
    put(11, 0, e->fixed ? e->op : (e->op | (form << 9)));

    if (!e->fixed) {
        lt_sform_t fm = lt_sform[form];
        if (e->srcs & 1u) xreg(0, 0u, 31, 24, 0x11, e->mods, pat);
        if ((e->srcs >> fm.bsrc) & 1u) xb(fm.bsrc, fm.bkind, e->mods, pat);
        if ((e->srcs >> fm.csrc) & 1u) xreg(fm.csrc, 2u, 71, 64, 0x33, e->mods, pat);
    }

    if (dec(sm) != LT_OK || I.mnem != e->mnem) {
        printf("  %s form %u on target %d did not decode\n", e->mnem, form, (int)sm);
        return 1;
    }
    if (I.op != get(11, 0) || I.form != get(11, 9)) {
        printf("  %s op/form mismatch\n", e->mnem);
        bad++;
    }
    for (uint32_t k = 0; k < 3u; k++) bad += rtsrc(e, k);
    return bad + rtfld(e);
}

static int rtall(uint32_t pat, uint32_t *n)
{
    int bad = 0;

    *n = 0;
    for (uint32_t i = 0; i < lt_sinsn; i++) {
        const lt_si_t *e = &lt_sins[i];
        for (uint32_t t = e->lo; t <= e->hi; t++) {
            if (e->fixed) { bad += rtone(e, (lt_stgt_t)t, 0, pat); (*n)++; continue; }
            for (uint32_t f = 1; f < 8u; f++)
                if ((e->forms >> f) & 1u) { bad += rtone(e, (lt_stgt_t)t, f, pat); (*n)++; }
        }
    }
    return bad;
}

static void sass11(void)
{
    uint32_t n;
    int bad = rtall(0, &n);
    CHEQI(bad, 0);
    CHECK(n > 100u);
    PASS();
}
TH_REG("sass", 11, "decode(encode(x)) round-trips every field, varied", sass11)

static void sass12(void)
{
    uint32_t n;
    int bad = rtall(1, &n);
    CHEQI(bad, 0);
    CHECK(n > 100u);
    PASS();
}
TH_REG("sass", 12, "decode(encode(x)) round-trips every field, all ones", sass12)

static void sass13(void)
{
    clr();
    put(8, 0, 0x020);
    put(11, 9, 2);
    CHEQI(dec(LT_S_SM70), LT_EHOLE);
    put(11, 9, 4);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "fmul");
    clr();
    put(8, 0, 0x002);
    put(11, 9, 7);
    CHEQI(dec(LT_S_SM89), LT_EHOLE);
    put(11, 9, 1);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHSTR(I.mnem, "mov");
    CHEQ(I.src[0].kind, LT_SK_NONE);
    CHEQ(I.src[1].kind, LT_SK_REG);
    CHEQ(I.src[2].kind, LT_SK_NONE);
    clr();
    put(11, 0, 0x200);
    CHEQI(dec(LT_S_SM70), LT_EHOLE);
    PASS();
}
TH_REG("sass", 13, "a form NAK never emits is a hole, not a guess", sass13)

static void sass14(void)
{
    clr();
    put(11, 0, 0x3a8);
    put(72, 72, 1);
    put(90, 87, 0xF);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "atomg");
    CHEQI(I.f[LT_SN_E], 1);
    CHEQI(I.f[LT_SN_AOP], 0xF);
    CHEQI(I.on[LT_SN_UR], 0);
    CHEQI(dec(LT_S_SM75), LT_EHOLE);

    clr();
    put(11, 0, 0x9a8);
    put(70, 70, 1);
    put(69, 64, 0x3F);
    CHEQI(dec(LT_S_SM70), LT_EHOLE);
    CHEQI(dec(LT_S_SM75), LT_OK);
    CHSTR(I.mnem, "atomg");
    CHEQI(I.f[LT_SN_E], 1);
    CHEQI(I.f[LT_SN_UR], 0x3F);

    clr();
    put(11, 0, 0x98e);
    put(89, 87, 7);
    put(72, 72, 1);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "red");
    CHEQI(I.f[LT_SN_AOP], 7);
    CHEQI(I.f[LT_SN_E], 1);
    CHEQI(I.on[LT_SN_UB], 0);
    CHEQI(dec(LT_S_SM75), LT_OK);
    CHEQI(I.f[LT_SN_E], 0);
    CHEQI(I.f[LT_SN_UE], 1);
    CHEQI(I.on[LT_SN_UB], 1);
    PASS();
}
TH_REG("sass", 14, "atomics move their address size bit per SM", sass14)

static void sass15(void)
{
    for (uint32_t i = 0; i < lt_smatn; i++)
        CHECK(lt_smat[i].idx < lt_sinsn);
    for (uint32_t i = 0; i < lt_sinsn; i++) {
        const lt_si_t *e = &lt_sins[i];
        CHECK((uint32_t)e->fbase + e->fcnt <= lt_sfldn);
        CHECK(e->lo >= LT_S_SM70 && e->hi < LT_S_COUNT && e->lo <= e->hi);
        CHECK(e->rel < 0 || (uint32_t)e->rel < lt_sfldn);
        for (uint32_t a = 0; a < e->fcnt; a++) {
            lt_sfld_t f = lt_sfld[e->fbase + a];
            CHECK(f.id < LT_SN_COUNT);
            CHECK(f.hi < 128u && f.lo <= f.hi);
            for (uint32_t b = a + 1u; b < e->fcnt; b++) {
                lt_sfld_t g = lt_sfld[e->fbase + b];
                CHECK(f.lo > g.hi || g.lo > f.hi);
            }
        }
    }
    for (uint32_t id = 0; id < LT_SN_COUNT; id++) CHNE(lt_sfnm[id], NULL);
    CHEQ(lt_sform[0].bkind, LT_SK_NONE);
    for (uint32_t f = 1; f < 8u; f++) {
        CHNE(lt_sform[f].bkind, LT_SK_NONE);
        CHECK(lt_sform[f].bsrc < 3u && lt_sform[f].csrc < 3u);
    }
    PASS();
}
TH_REG("sass", 15, "every table index is in bounds and fields are disjoint", sass15)

static void sass16(void)
{
    static const char *const need[] = {
        "s2r", "mov", "iadd3", "imad", "imad64", "lea", "shf", "lop3", "isetp",
        "sel", "fadd", "fmul", "ffma", "fsetp", "fmnmx", "mufu", "f2i", "i2f",
        "ldg", "stg", "lds", "sts", "ldl", "stl", "bra", "exit", "bar", "atomg",
        "red", "nop",
    };
    for (uint32_t t = LT_S_SM70; t < LT_S_COUNT; t++)
        for (uint32_t k = 0; k < sizeof need / sizeof need[0]; k++) {
            int seen = 0;
            for (uint32_t i = 0; i < lt_sinsn; i++)
                if (strcmp(lt_sins[i].mnem, need[k]) == 0 &&
                    t >= lt_sins[i].lo && t <= lt_sins[i].hi)
                    seen = 1;
            if (!seen) printf("  %s missing on target %u\n", need[k], t);
            CHECK(seen);
        }
    PASS();
}
TH_REG("sass", 16, "the subset covers every SM without a gap", sass16)

static void sass17(void)
{
    clr();
    put(8, 0, 0x0a5);
    put(11, 9, 1);
    put(21, 16, 6);
    put(31, 24, 4);
    put(39, 32, 5);
    put(71, 64, 63);
    put(73, 73, 1);
    put(83, 81, 7);
    CHEQI(dec(LT_S_SM70), LT_EHOLE);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHSTR(I.mnem, "uimad64");
    CHEQI(I.f[LT_SN_UDST], 6);
    CHEQI(I.f[LT_SN_SGN], 1);
    CHEQ(I.src[0].kind, LT_SK_REG);
    CHEQI(I.src[0].reg, 4);
    CHEQI(I.src[1].reg, 5);
    CHEQI(I.src[2].reg, 63);

    clr();
    put(8, 0, 0x0bd);
    put(11, 9, 1);
    put(21, 16, 5);
    put(39, 32, 4);
    put(74, 74, 1);
    put(83, 81, 7);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHSTR(I.mnem, "uflo");
    CHEQI(I.f[LT_SN_UDST], 5);
    CHEQI(I.f[LT_SN_RSA], 1);
    CHEQI(I.src[1].reg, 4);
    PASS();
}
TH_REG("sass", 17, "the uniform multiply and find-leading-one decode", sass17)

static void sass18(void)
{
    clr();
    put(11, 0, 0x886);
    put(21, 16, 4);
    put(73, 72, 1);
    put(83, 81, 7);
    put(89, 87, 7);
    CHEQI(dec(LT_S_SM70), LT_EHOLE);
    CHEQI(dec(LT_S_SM75), LT_OK);
    CHEQI(dec(LT_S_SM80), LT_OK);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHSTR(I.mnem, "voteu");
    CHEQI(I.f[LT_SN_UDST], 4);
    CHEQI(I.f[LT_SN_VOP], 1);
    CHEQI(I.f[LT_SN_PS], 7);

    clr();
    put(11, 0, 0x355);
    put(23, 16, 0x45);
    put(31, 24, 11);
    put(84, 84, 1);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHSTR(I.mnem, "b2r");
    CHEQI(I.f[LT_SN_DST], 0x45);
    CHEQI(I.f[LT_SN_BAR], 11);
    CHEQI(I.f[LT_SN_CLR], 1);

    clr();
    put(11, 0, 0x356);
    put(27, 24, 11);
    put(39, 32, 0x47);
    CHEQI(dec(LT_S_SM89), LT_OK);
    CHSTR(I.mnem, "r2b");
    CHEQI(I.f[LT_SN_BAR], 11);
    CHEQI(I.f[LT_SN_RB], 0x47);
    PASS();
}
TH_REG("sass", 18, "voteu and the pair that moves a word out of sight", sass18)

static void sass19(void)
{
    uint32_t g = 0u, d = 0u, y = 0u;

    for (uint32_t i = 0; i < lt_sass_mscpn; i++) {
        if (strcmp(lt_sass_mscp[i].name, "cta") == 0) {
            CHEQ(lt_sass_mscp[i].val, (uint8_t)LT_MS_GROUP); g = 1u;
        }
        if (strcmp(lt_sass_mscp[i].name, "gpu") == 0) {
            CHEQ(lt_sass_mscp[i].val, (uint8_t)LT_MS_AGENT); d = 1u;
        }
        if (strcmp(lt_sass_mscp[i].name, "sys") == 0) {
            CHEQ(lt_sass_mscp[i].val, (uint8_t)LT_MS_SYSTEM); y = 1u;
        }
        CHNE(strcmp(lt_sass_mscp[i].name, "sm"), 0);
    }
    CHEQ(g, 1u);
    CHEQ(d, 1u);
    CHEQ(y, 1u);
    PASS();
}
TH_REG("sass", 19, "a membar keeps the scope it named, and the rung NAK never emits is not one", sass19)

static int listed(const char *mn)
{
    for (uint32_t k = 0; k < lt_sprobedn; k++)
        if (strcmp(lt_sprobed[k], mn) == 0) return 1;
    return 0;
}

static void sass20(void)
{
    CHNE(lt_sfsrcn, 0u);
    CHSTR(lt_sfsrc[0], lt_sprov);
    for (uint32_t k = 0; k < lt_sfldn; k++) CHECK(lt_sfld[k].src < lt_sfsrcn);

    CHSTR(lt_sfsc("imad", LT_SN_DST), lt_sprov);
    CHSTR(lt_sfsc("imad", LT_SN_CNEG), lt_sprov);
    CHSTR(lt_sfsc("imad", LT_SN_X), lt_sprov2);
    CHSTR(lt_sfsc("imad", LT_SN_X1), lt_sprov2);
    CHSTR(lt_sfsc("imad64", LT_SN_XN1), lt_sprov2);
    CHSTR(lt_sfsc("lea", LT_SN_X), lt_sprov);
    CHSTR(lt_sfsc("lea", LT_SN_X1), lt_sprov2);
    CHSTR(lt_sfsc("iadd3", LT_SN_X1), lt_sprov);
    CHSTR(lt_sfsc("imadhi", LT_SN_SGN), lt_sprov2);
    CHEQ(lt_sfsc("imad", LT_SN_POV), NULL);

    CHEQ(listed("imad"), 0);
    CHEQ(listed("imad64"), 0);
    CHEQ(listed("lea"), 0);
    CHEQ(listed("imadhi"), 1);

    for (uint32_t k = 0; k < lt_sinsn; k++) {
        const lt_si_t *e = &lt_sins[k];
        uint32_t       p = 0u, n = 0u;

        for (uint32_t j = lt_scomn; j < e->fcnt; j++) {
            n++;
            if (strcmp(lt_sfsrc[lt_sfld[e->fbase + j].src], lt_sprov2) == 0)
                p++;
        }
        if (n != 0u && p == n) CHEQ(listed(e->mnem), 1);
    }
    PASS();
}
TH_REG("sass", 20, "a field says who named it, which is not always who named the instruction", sass20)

static void sass21(void)
{
    static const struct { uint32_t op; const char *mnem; } T[] = {
        { 0x208, "fsel" },  { 0x214, "sad" },     { 0x215, "vabsd4" },
        { 0x238, "i2i" },   { 0x239, "i2ip" },    { 0x2a4, "uimad" },
        { 0x2a5, "uimad64" }, { 0x2bd, "uflo" },  { 0x2bf, "upopc" },
        { 0x302, "fdivchk" }, { 0x31c, "barred" }, { 0x801, "pmevent" },
        { 0x886, "voteu" }, { 0x943, "call" },    { 0x949, "brx" },
        { 0x950, "ret" },   { 0x95c, "bpt" },
    };

    for (uint32_t k = 0; k < sizeof T / sizeof T[0]; k++) {
        clr();
        put(11, 0, T[k].op);
        CHEQI(dec(LT_S_SM70), LT_EHOLE);
        CHEQI(dec(LT_S_SM75), LT_OK);
        CHSTR(I.mnem, T[k].mnem);
        CHEQI(dec(LT_S_SM80), LT_OK);
        CHSTR(I.mnem, T[k].mnem);
    }

    clr();
    put(11, 0, 0x942);
    put(19, 16, 3);
    CHEQI(dec(LT_S_SM70), LT_OK);
    CHSTR(I.mnem, "break");
    CHEQI(I.f[LT_SN_BAR], 3);
    PASS();
}
TH_REG("sass", 21, "turing divides, calls and breaks with the same words ampere does", sass21)
