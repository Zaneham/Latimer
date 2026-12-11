/*
 * txlt.c — the translation core.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_xdis.h"
#include "lt_xsto.h"
#include "lt_xlat.h"
#include "lt_why.h"
#include <stdint.h>
#include <string.h>

static const char SRC[] =
    ".version 8.0\n"
    ".target sm_89\n"
    ".address_size 64\n"
    ".entry vadd (\n"
    "\t.param .u64 param0,\n"
    "\t.param .u32 param1\n"
    ")\n"
    "{\n"
    "\t.reg .u32  %r<7>;\n"
    "\t.reg .pred %p<2>;\n"
    "$BB0:\n"
    "\tmov.u32 %r2, %ctaid.x;\n"
    "\tsetp.lt.s32 %p1, %r2, %r1;\n"
    "\t@%p1 bra $BB1;\n"
    "$BB1:\n"
    "\texit;\n"
    "}\n";

static lt_pmod_t PM;
static lt_blk_t  B1;
static lt_blk_t  B2;
static uint8_t   REC[LT_X_MAXREC];
static uint8_t   RE2[LT_X_MAXREC];

static uint32_t L(const char *s) { return (uint32_t)strlen(s); }

static int build(lt_blk_t *b)
{
    lt_xreq_t q;

    if (lt_pmod(&PM, SRC, L(SRC)) != LT_OK) return 0;
    memset(&q, 0, sizeof q);
    q.isa = LT_ISA_PTX;
    q.mod = &PM;
    q.fn  = 0u;
    (void)lt_xsini(NULL, 0u);
    return lt_xfrsh(b, &q) == LT_OK;
}

/* ---- Block discovery ---- */

static void xlt01(void)
{
    static lt_xtg_t T;

    lt_xtclr(&T);
    CHECK(!lt_xthas(&T, 16u));
    CHEQI(lt_xtadd(&T, 16u), LT_XT_OK);
    CHECK(lt_xthas(&T, 16u));
    CHEQI(lt_xtadd(&T, 16u), LT_XT_OK);
    CHEQI(lt_xtadd(&T, 32u), LT_XT_OK);
    CHECK(lt_xthas(&T, 32u) && !lt_xthas(&T, 48u));
    lt_xtclr(&T);
    CHECK(!lt_xthas(&T, 16u));
    PASS();
}
TH_REG("xlt", 1, "a target is remembered once and found again", xlt01)

static void xlt02(void)
{
    static lt_xtg_t T;

    lt_xtclr(&T);
    for (uint32_t k = 0; k < LT_MAX_XTGT; k++)
        CHEQI(lt_xtadd(&T, k * 16u), LT_XT_OK);
    CHEQI(lt_xtadd(&T, 0xFFFF0u), LT_XT_FULL);
    CHECK(lt_xthas(&T, 0u) && !lt_xthas(&T, 0xFFFF0u));
    PASS();
}
TH_REG("xlt", 2, "the target set fills rather than overruns", xlt02)

static void xlt03(void)
{
    CHEQI(lt_xtchk(0, 64u, 4u), LT_XT_OK);
    CHEQI(lt_xtchk(60, 64u, 4u), LT_XT_OK);
    CHEQI(lt_xtchk(-4, 64u, 4u), LT_XT_RANGE);
    CHEQI(lt_xtchk(64, 64u, 4u), LT_XT_RANGE);
    CHEQI(lt_xtchk(0x7FFFFFFFLL, 64u, 4u), LT_XT_RANGE);
    CHEQI(lt_xtchk(2, 64u, 4u), LT_XT_ALIGN);
    CHEQI(lt_xtchk(8, 64u, 16u), LT_XT_ALIGN);
    CHEQI(lt_xtchk(16, 64u, 16u), LT_XT_OK);
    PASS();
}
TH_REG("xlt", 3, "a branch out of the kernel or off a boundary is refused", xlt03)

/* ---- The arena ---- */

static void xlt04(void)
{
    uint8_t *a, *b;
    size_t   u;

    lt_xaini(NULL, 0u);
    CHEQI(lt_xause(), 0);
    CHEQI(lt_xacap(), (long)LT_MAX_XARN);

    a = lt_xabmp(100u, 16u);
    CHECK(a != NULL && ((uintptr_t)a & 15u) == 0u);
    u = lt_xause();
    CHECK(u >= 100u);
    b = lt_xabmp(64u, 64u);
    CHECK(b != NULL && ((uintptr_t)b & 63u) == 0u);
    CHECK(b >= a + 100);
    CHECK(lt_xause() > u);
    CHECK(lt_xaown(a) && lt_xaown(b) && !lt_xaown(NULL));
    PASS();
}
TH_REG("xlt", 4, "a bump is aligned, owned and moves used", xlt04)

static void xlt05(void)
{
    uint32_t g;
    uint8_t *a;

    lt_xaini(NULL, 0u);
    g = lt_xagen();
    a = lt_xabmp(4096u, 16u);
    CHECK(a != NULL);
    CHECK(lt_xause() >= 4096u);

    lt_xafls();
    CHEQI(lt_xause(), 0);
    CHECK(lt_xagen() == g + 1u);
    CHECK(lt_xabmp(4096u, 16u) == a);
    PASS();
}
TH_REG("xlt", 5, "a flush empties the whole arena and moves the generation", xlt05)

static void xlt06(void)
{
    lt_xaini(NULL, 0u);
    CHECK(lt_xabmp(0u, 16u) == NULL);
    CHECK(lt_xabmp(16u, 0u) == NULL);
    CHECK(lt_xabmp(16u, 24u) == NULL);
    CHECK(lt_xabmp(16u, 8192u) == NULL);
    CHECK(lt_xabmp(lt_xacap() + 1u, 16u) == NULL);
    CHECK(lt_xabmp(SIZE_MAX, 16u) == NULL);
    CHEQI(lt_xause(), 0);
    CHECK(lt_xabmp(lt_xacap(), 16u) != NULL);
    CHECK(lt_xabmp(1u, 1u) == NULL);
    PASS();
}
TH_REG("xlt", 6, "the arena says no rather than running past its slab", xlt06)

/* ---- Identity ---- */

static void xlt07(void)
{
    static const uint8_t c[8] = { 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u };
    lt_xkey_t a, b;

    lt_xkini(&a, 2u, 7u, 0u, 0x160u, "vadd", c, sizeof c);
    lt_xkini(&b, 2u, 7u, 0u, 0x160u, "vadd", c, sizeof c);
    CHECK(lt_xkeq(&a, &b));
    CHECK(a.h1 == b.h1 && a.h2 == b.h2);
    CHECK(a.h1 != a.h2);
    CHEQI(a.clen, (long)sizeof c);
    CHSTR(a.name, "vadd");
    PASS();
}
TH_REG("xlt", 7, "the same code object makes the same key twice", xlt07)

static void xlt22(void)
{
    static const uint8_t c[8] = { 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u };
    char      na[LT_MAX_NAME + 40u], nb[LT_MAX_NAME + 40u];
    lt_xkey_t a, b;

    memset(na, 'k', sizeof na - 1u);
    na[sizeof na - 1u] = '\0';
    memcpy(nb, na, sizeof nb);
    nb[LT_MAX_NAME + 10u] = 'j';

    lt_xkini(&a, 2u, 7u, 0u, 0x160u, na, c, sizeof c);
    lt_xkini(&b, 2u, 7u, 0u, 0x160u, nb, c, sizeof c);
    CHECK(memcmp(a.name, b.name, sizeof a.name) == 0);
    CHECK(!lt_xkeq(&a, &b));
    CHECK(a.h1 != b.h1 && a.h2 != b.h2);
    PASS();
}
TH_REG("xlt", 22, "two names that part company past the name field make two keys", xlt22)

static void xlt08(void)
{
    static const uint8_t c[8] = { 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u };
    uint8_t   d[8];
    lt_xkey_t a, b;

    lt_xkini(&a, 2u, 7u, 0u, 0x160u, "vadd", c, sizeof c);

    lt_xkini(&b, 3u, 7u, 0u, 0x160u, "vadd", c, sizeof c);
    CHECK(!lt_xkeq(&a, &b));
    lt_xkini(&b, 2u, 8u, 0u, 0x160u, "vadd", c, sizeof c);
    CHECK(!lt_xkeq(&a, &b));
    lt_xkini(&b, 2u, 7u, 0u, 0x161u, "vadd", c, sizeof c);
    CHECK(!lt_xkeq(&a, &b));
    lt_xkini(&b, 2u, 7u, 0u, 0x160u, "vsub", c, sizeof c);
    CHECK(!lt_xkeq(&a, &b));
    lt_xkini(&b, 2u, 7u, 0u, 0x160u, "vadd", c, sizeof c - 1u);
    CHECK(!lt_xkeq(&a, &b));
    lt_xkini(&b, 2u, 7u, 1u, 0x160u, "vadd", c, sizeof c);
    CHECK(!lt_xkeq(&a, &b));
    CHECK(a.h1 != b.h1 && a.h2 != b.h2);

    for (uint32_t k = 0; k < sizeof c; k++) {
        memcpy(d, c, sizeof c);
        d[k] = (uint8_t)(d[k] ^ 0x40u);
        lt_xkini(&b, 2u, 7u, 0u, 0x160u, "vadd", d, sizeof d);
        CHECK(!lt_xkeq(&a, &b));
        CHECK(a.h1 != b.h1 && a.h2 != b.h2);
    }
    PASS();
}
TH_REG("xlt", 8, "any change to what was translated changes the key", xlt08)

/* ---- The record ---- */

static void xlt09(void)
{
    lt_xkey_t k, g;
    uint32_t  n;

    CHECK(build(&B1));
    CHECK(B1.nins > 0u && B1.nlbl > 0u);

    lt_xkini(&k, (uint32_t)LT_ISA_PTX, 0u, 0u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));
    n = lt_xflen(&B1);
    CHEQI(n, (long)(LT_X_HLEN + B1.nins * LT_X_ILEN + B1.nlbl * LT_X_LLEN));
    CHEQI(lt_xwrec(REC, (uint32_t)sizeof REC, &k, &B1), LT_OK);
    CHEQI(lt_xrrec(&B2, &g, REC, n), LT_OK);

    CHECK(lt_xkeq(&k, &g));
    CHECK(lt_xbeq(&B1, &B2));
    CHECK(lt_xdig(&B1) == lt_xdig(&B2));

    CHEQI(lt_xwrec(RE2, (uint32_t)sizeof RE2, &g, &B2), LT_OK);
    CHEQI(memcmp(REC, RE2, n), 0);
    PASS();
}
TH_REG("xlt", 9, "a block written and read back is the same block, byte for byte", xlt09)

static void xlt10(void)
{
    lt_xkey_t k;

    CHECK(build(&B1));
    lt_xkini(&k, (uint32_t)LT_ISA_PTX, 0u, 0u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));
    CHEQI(lt_xwrec(REC, lt_xflen(&B1) - 1u, &k, &B1), LT_EFULL);
    CHEQI(lt_xwrec(REC, 0u, &k, &B1), LT_EFULL);
    PASS();
}
TH_REG("xlt", 10, "a record refuses a buffer it does not fit", xlt10)

/* ---- Hostile records ---- */

static int rejects(uint32_t n)
{
    lt_xkey_t g;

    lt_wclr();
    return lt_xrrec(&B2, &g, REC, n) != LT_OK && lt_wn() != 0u;
}

static void poke(uint32_t off, uint32_t v)
{
    for (uint32_t k = 0; k < 4u; k++)
        REC[off + k] = (uint8_t)((v >> (8u * k)) & 0xFFu);
}

static void xlt11(void)
{
    lt_xkey_t k;
    uint32_t  n;

    CHECK(build(&B1));
    lt_xkini(&k, (uint32_t)LT_ISA_PTX, 0u, 0u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));
    n = lt_xflen(&B1);
    CHEQI(lt_xwrec(REC, (uint32_t)sizeof REC, &k, &B1), LT_OK);

    CHECK(rejects(0u));
    CHECK(rejects(LT_X_HLEN - 1u));
    CHECK(rejects(n - 1u));

    memcpy(RE2, REC, n);
    poke(0u, 0x30585454u);              CHECK(rejects(n));
    memcpy(REC, RE2, n);
    REC[4] = 9u;                        CHECK(rejects(n));
    memcpy(REC, RE2, n);
    REC[6] = 9u;                        CHECK(rejects(n));
    memcpy(REC, RE2, n);
    REC[LT_X_HLEN] = (uint8_t)(REC[LT_X_HLEN] ^ 0xFFu);
    CHECK(rejects(n));
    memcpy(REC, RE2, n);
    poke(20u, LT_MAX_BINS + 1u);        CHECK(rejects(n));
    memcpy(REC, RE2, n);
    poke(24u, LT_MAX_BLBL + 1u);        CHECK(rejects(n));
    memcpy(REC, RE2, n);
    poke(28u, LT_MAX_BVAL + 1u);        CHECK(rejects(n));
    memcpy(REC, RE2, n);
    poke(68u, 17u);                     CHECK(rejects(n));
    memcpy(REC, RE2, n);
    poke(32u, B1.nins + 1u);            CHECK(rejects(n));
    PASS();
}
TH_REG("xlt", 11, "a truncated or tampered record is refused, never adopted", xlt11)

static void xlt12(void)
{
    lt_xkey_t k;
    uint32_t  n, bs;

    CHECK(build(&B1));
    lt_xkini(&k, (uint32_t)LT_ISA_PTX, 0u, 0u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));
    n = lt_xflen(&B1);
    CHEQI(lt_xwrec(REC, (uint32_t)sizeof REC, &k, &B1), LT_OK);
    memcpy(RE2, REC, n);
    bs = 0u;
    for (uint32_t j = 0; j < 4u; j++) bs |= (uint32_t)REC[64 + j] << (8u * j);

    poke(LT_X_HLEN + B1.nins * LT_X_ILEN + LT_MAX_VNAME, B1.nins + 1u);
    poke(64u, bs);
    CHECK(rejects(n));

    memcpy(REC, RE2, n);
    poke(LT_X_HLEN + 4u, (uint32_t)LT_MAX_BVAL);
    poke(64u, bs);
    CHECK(rejects(n));

    memcpy(REC, RE2, n);
    REC[LT_X_HLEN] = 0xFEu;
    poke(64u, bs);
    CHECK(rejects(n));

    memcpy(REC, RE2, n);
    REC[LT_X_HLEN + 3u] = 1u;
    poke(64u, bs);
    CHECK(rejects(n));
    PASS();
}
TH_REG("xlt", 12, "a label or operand pointing outside the block is refused", xlt12)

/* ---- The store ---- */

static void xlt13(void)
{
    lt_xkey_t k;

    CHECK(build(&B1));
    lt_xkini(&k, (uint32_t)LT_ISA_PTX, 0u, 0u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));

    CHEQI(lt_xsini(NULL, 0u), LT_OK);
    CHEQI(lt_xsget(&B2, &k), LT_XS_MISS);
    CHEQI(lt_xsn(), 0u);
    CHEQI(lt_xsput(&k, &B1), LT_OK);
    CHEQI(lt_xsn(), 1u);

    memset(&B2, 0, sizeof B2);
    CHEQI(lt_xsget(&B2, &k), LT_XS_HIT);
    CHECK(lt_xbeq(&B1, &B2));
    CHEQI(lt_xshit(), 1u);
    CHEQI(lt_xsmis(), 1u);
    PASS();
}
TH_REG("xlt", 13, "a miss, a put, then a hit that gives back the same block", xlt13)

static void xlt14(void)
{
    lt_xkey_t k, o;
    char      src[sizeof SRC];

    CHECK(build(&B1));
    lt_xkini(&k, (uint32_t)LT_ISA_PTX, 0u, 0u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));
    CHEQI(lt_xsini(NULL, 0u), LT_OK);
    CHEQI(lt_xsput(&k, &B1), LT_OK);

    memcpy(src, SRC, sizeof SRC);
    src[sizeof SRC / 2u] = (char)(src[sizeof SRC / 2u] ^ 0x01);
    lt_xkini(&o, (uint32_t)LT_ISA_PTX, 0u, 0u, 0u, "vadd",
             (const uint8_t *)src, L(SRC));
    CHEQI(lt_xsget(&B2, &o), LT_XS_MISS);

    lt_xkini(&o, (uint32_t)LT_ISA_PTX, 1u, 0u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));
    CHEQI(lt_xsget(&B2, &o), LT_XS_MISS);

    lt_xkini(&o, (uint32_t)LT_ISA_GCN, 0u, 0u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));
    CHEQI(lt_xsget(&B2, &o), LT_XS_MISS);

    lt_xkini(&o, (uint32_t)LT_ISA_PTX, 0u, 1u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));
    CHEQI(lt_xsget(&B2, &o), LT_XS_MISS);

    CHEQI(lt_xsget(&B2, &k), LT_XS_HIT);
    PASS();
}
TH_REG("xlt", 14, "a key that differs anywhere never reaches another translation", xlt14)

static void xlt15(void)
{
    lt_xkey_t k;
    uint32_t  f;

    CHECK(build(&B1));
    CHEQI(lt_xsini(NULL, 0u), LT_OK);

    for (uint32_t i = 0; i < LT_MAX_XENT + 4u; i++) {
        lt_xkini(&k, (uint32_t)LT_ISA_PTX, i, 0u, 0u, "vadd",
                 (const uint8_t *)SRC, L(SRC));
        CHEQI(lt_xsput(&k, &B1), LT_OK);
        CHECK(lt_xsn() <= LT_MAX_XENT);
    }
    f = lt_xsfls();
    CHECK(f >= 1u);
    CHEQI(lt_xsget(&B2, &k), LT_XS_HIT);
    CHECK(lt_xbeq(&B1, &B2));
    PASS();
}
TH_REG("xlt", 15, "a full index flushes the arena whole and keeps answering", xlt15)

/* ---- On disk ---- */

static const char *tmpdir(void)
{
    FILE *f = fopen("obj/.ltxprobe", "wb");

    if (f == NULL) return NULL;
    (void)fclose(f);
    (void)remove("obj/.ltxprobe");
    return "obj";
}

static void xlt16(void)
{
    const char *d = tmpdir();
    char        path[LT_MAX_XPATH];
    lt_xkey_t   k;
    FILE       *f;

    if (d == NULL) SKIP("no writable obj directory");
    CHECK(build(&B1));
    lt_xkini(&k, (uint32_t)LT_ISA_PTX, 0u, 0u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));
    lt_xkpth(path, sizeof path, d, &k);
    CHECK(path[0] != 0);
    (void)remove(path);

    CHEQI(lt_xsini(d, LT_XF_DISK), LT_OK);
    CHEQI(lt_xsput(&k, &B1), LT_OK);
    f = fopen(path, "rb");
    CHECK(f != NULL);
    (void)fclose(f);

    CHEQI(lt_xsini(d, LT_XF_DISK), LT_OK);
    CHEQI(lt_xsn(), 0u);
    memset(&B2, 0, sizeof B2);
    CHEQI(lt_xsget(&B2, &k), LT_XS_HIT);
    CHECK(lt_xbeq(&B1, &B2));
    CHEQI(lt_xsn(), 1u);
    (void)remove(path);
    PASS();
}
TH_REG("xlt", 16, "a translation written to disk comes back as itself", xlt16)

static void xlt17(void)
{
    const char *d = tmpdir();
    char        path[LT_MAX_XPATH];
    lt_xkey_t   k;
    FILE       *f;

    if (d == NULL) SKIP("no writable obj directory");
    CHECK(build(&B1));
    lt_xkini(&k, (uint32_t)LT_ISA_PTX, 0u, 0u, 0u, "vadd",
             (const uint8_t *)SRC, L(SRC));
    lt_xkpth(path, sizeof path, d, &k);
    CHEQI(lt_xsini(d, LT_XF_DISK), LT_OK);
    CHEQI(lt_xsput(&k, &B1), LT_OK);

    f = fopen(path, "r+b");
    CHECK(f != NULL);
    CHECK(fseek(f, (long)LT_X_HLEN, SEEK_SET) == 0);
    CHECK(fputc(0xFF, f) != EOF);
    CHECK(fclose(f) == 0);

    CHEQI(lt_xsini(d, LT_XF_DISK), LT_OK);
    lt_wclr();
    CHEQI(lt_xsget(&B2, &k), LT_XS_MISS);
    CHECK(lt_wn() != 0u);
    (void)remove(path);
    PASS();
}
TH_REG("xlt", 17, "a tampered store file is a miss, never a wrong answer", xlt17)

/* ---- Whole at load ---- */

static void xlt18(void)
{
    lt_xreq_t q;
    uint64_t  off, cold, warm;

    CHEQI(lt_pmod(&PM, SRC, L(SRC)), LT_OK);
    memset(&q, 0, sizeof q);
    q.isa = LT_ISA_PTX;
    q.mod = &PM;

    CHEQI(lt_xsini(NULL, 0u), LT_OK);
    CHEQI(lt_xlate(&B1, &q), LT_OK);
    off = lt_xdig(&B1);
    CHEQI(lt_xshit(), 0u);

    CHEQI(lt_xsini(NULL, 0u), LT_OK);
    CHEQI(lt_xlate(&B1, &q), LT_OK);
    cold = lt_xdig(&B1);
    memset(&B1, 0, sizeof B1);
    CHEQI(lt_xlate(&B1, &q), LT_OK);
    warm = lt_xdig(&B1);
    CHEQI(lt_xshit(), 1u);

    CHECK(off == cold && cold == warm);
    PASS();
}
TH_REG("xlt", 18, "cold, warm and with no store at all give the same block", xlt18)

static void xlt19(void)
{
    lt_xreq_t q;
    lt_xkey_t k;

    CHEQI(lt_pmod(&PM, SRC, L(SRC)), LT_OK);
    memset(&q, 0, sizeof q);
    q.isa = LT_ISA_UNK;
    q.mod = &PM;
    lt_wclr();
    CHEQI(lt_xfrsh(&B1, &q), LT_EHOLE);
    CHECK(lt_wn() != 0u);
    CHEQI(lt_wat(0u)->code, LT_W_XNOGUEST);

    q.isa = LT_ISA_PTX;
    q.fn  = PM.nfn;
    CHEQI(lt_xkeyq(&k, &q), LT_EBAD);
    q.mod = NULL;
    q.fn  = 0u;
    CHEQI(lt_xkeyq(&k, &q), LT_EBAD);
    q.isa = LT_ISA_SASS;
    q.img = NULL;
    CHEQI(lt_xkeyq(&k, &q), LT_EBAD);
    PASS();
}
TH_REG("xlt", 19, "a guest with no front end refuses by name at load", xlt19)

static void xlt20(void)
{
    static lt_vmap_t vm;
    lt_plex_t        lx;
    lt_pel_t         e;

    CHEQI(lt_pmod(&PM, SRC, L(SRC)), LT_OK);
    CHEQI(lt_pkern(&B1, &vm, &PM, 0u), LT_OK);

    CHEQI(lt_pseek(&PM, 0u, &lx), LT_OK);
    lt_bini(&B2);
    lt_vini(&vm);
    for (uint32_t k = 0; k < 4096u; k++) {
        CHEQI(lt_pel(&lx, &e), LT_OK);
        if (e.kind == LT_PE_END) break;
        CHEQI(lt_pemit(&B2, &vm, &PM.fns[0], &e), LT_OK);
    }
    CHEQI(lt_bfix(&B2), LT_OK);
    CHECK(lt_xbeq(&B1, &B2));

    CHEQI(lt_pkern(&B1, &vm, &PM, PM.nfn), LT_EBAD);
    PASS();
}
TH_REG("xlt", 20, "the PTX walk gives what the hand rolled loop gave", xlt20)

static void xlt21(void)
{
    uint64_t a, b;

    lt_bini(&B1);
    CHNE(lt_bget(&B1, "averylonglabelname", 18u), LT_L_NONE);
    lt_bini(&B1);
    CHNE(lt_bget(&B1, "L1", 2u), LT_L_NONE);
    CHEQI(lt_bmark(&B1, "L1", 2u), LT_OK);
    a = lt_xdig(&B1);

    lt_bini(&B2);
    CHNE(lt_bget(&B2, "L1", 2u), LT_L_NONE);
    CHEQI(lt_bmark(&B2, "L1", 2u), LT_OK);
    b = lt_xdig(&B2);

    CHECK(a == b);
    PASS();
}
TH_REG("xlt", 21, "a label name carries no tail from the block before it", xlt21)

/* ---- Admission ---- */

static int req(lt_xreq_t *q)
{
    if (lt_pmod(&PM, SRC, L(SRC)) != LT_OK) return 0;
    memset(q, 0, sizeof *q);
    q->isa = LT_ISA_PTX;
    q->mod = &PM;
    q->fn  = 0u;
    return lt_xsini(NULL, 0u) == LT_OK;
}

static void xlt23(void)
{
    lt_xreq_t q;

    CHECK(req(&q));
    CHEQI(lt_xlate(&B1, &q), LT_OK);

    lt_wclr();
    CHEQI(lt_xdisp(&B2, &q), LT_EHOLE);
    CHECK(lt_wn() != 0u);
    CHEQI(lt_wat(0u)->code, LT_W_XNOADM);

    CHEQI(lt_xsay(&q, 0u), LT_OK);
    CHEQI(lt_xdisp(&B2, &q), LT_OK);
    CHECK(lt_xbeq(&B1, &B2));
    PASS();
}
TH_REG("xlt", 23, "a translated block reaches dispatch only once a host has taken it",
       xlt23)

static void xlt24(void)
{
    lt_xreq_t q;

    CHECK(req(&q));
    CHEQI(lt_xlate(&B1, &q), LT_OK);
    CHEQI(lt_xsay(&q, LT_W_DBLRND), LT_OK);

    lt_wclr();
    CHEQI(lt_xdisp(&B2, &q), LT_EHOLE);
    CHECK(lt_wn() != 0u);
    CHEQI(lt_wat(0u)->code, LT_W_DBLRND);
    PASS();
}
TH_REG("xlt", 24, "a host refusal found at load is replayed, not found again", xlt24)

static void xlt25(void)
{
    lt_xreq_t q;

    CHECK(req(&q));
    CHEQI(lt_xlate(&B1, &q), LT_OK);
    CHEQI(lt_xsay(&q, 0u), LT_OK);
    CHEQI(lt_xdisp(&B2, &q), LT_OK);
    CHEQI(lt_xadn(), 1u);

    q.host = 1u;
    lt_wclr();
    CHEQI(lt_xdisp(&B2, &q), LT_EHOLE);
    CHEQI(lt_wat(0u)->code, LT_W_XNOADM);
    PASS();
}
TH_REG("xlt", 25, "one host taking a block says nothing about another", xlt25)
