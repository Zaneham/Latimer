/*
 * temu.c — tests for the emulator.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_emu.h"
#include "lt_ivm.h"
#include "lt_gcn.h"
#include "lt_prm.h"
#include "lt_why.h"
#include "lt_sass.h"
#include "lt_nv.h"
#include "lt_dbg.h"
#include "lt_sfpu.h"
#include "lt_xlat.h"

#define EM_SCR  (1u << 20)
#define EM_HEAD (1u << 19)

static lt_blk_t  B;
static lt_ivm_t  VM;
static lt_lnch_t LN;
static lt_emu_t  E;
static lt_img_t  IM;
static lt_kprm_t PR;
static lt_gkd_t  KD;
static uint8_t   IMG[65536];
static uint32_t  NIMG;
static const char *KN = "vector_add";
static uint8_t   SCR[EM_SCR];
static uint8_t   PBLK[1024];
static uint8_t   GSEG[LT_MAX_GDAT];

static uint64_t
fnv(const uint8_t *p, uint32_t n)
{
    uint64_t h = 0xCBF29CE484222325ull;

    for (uint32_t i = 0u; i < n; i++) {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

static int
grab(const char *path)
{
    FILE *f = fopen(path, "rb");

    if (f == NULL) return 0;
    NIMG = (uint32_t)fread(IMG, 1u, sizeof IMG, f);
    (void)fclose(f);
    return NIMG != 0u;
}

static uint32_t
patch(uint32_t from, uint32_t to, uint32_t nth)
{
    for (uint32_t i = 0u; i + 4u <= NIMG; i += 4u) {
        uint32_t w = (uint32_t)IMG[i] | (uint32_t)IMG[i + 1u] << 8
                   | (uint32_t)IMG[i + 2u] << 16 | (uint32_t)IMG[i + 3u] << 24;

        if (w != from) continue;
        if (nth-- != 0u) continue;
        IMG[i]      = (uint8_t)to;
        IMG[i + 1u] = (uint8_t)(to >> 8);
        IMG[i + 2u] = (uint8_t)(to >> 16);
        IMG[i + 3u] = (uint8_t)(to >> 24);
        return i;
    }
    return UINT32_MAX;
}

static int
setup(void)
{
    uint32_t used = 0u, gap;

    if (lt_load(&IM, IMG, NIMG) != LT_OK) return 0;
    if (lt_gkd(&KD, &IM, KN) != LT_OK) return 0;
    if (lt_emlow(&E, &B, &IM, KN, lt_gtgt(IM.eflags)) != LT_OK)
        return 0;
    if (lt_ivini(&VM, &B) != LT_OK) return 0;
    for (uint32_t i = 0u; i < EM_SCR; i++) SCR[i] = (uint8_t)(i * 7u + 3u);
    memset(&LN, 0, sizeof LN);
    memcpy(GSEG, B.gdat, B.gmem);
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    LN.lsz[0] = 64u;
    LN.gsz[0] = 1u;
    if (lt_gprm(&PR, &IM, KN) != LT_OK) return 0;
    gap = lt_kgap(&PR, EM_SCR - EM_HEAD);
    memset(PBLK, 0, sizeof PBLK);
    if (lt_kfill(PBLK, (uint32_t)sizeof PBLK, &used, &PR,
                 (uint64_t)(uintptr_t)(SCR + EM_HEAD), gap) != LT_OK)
        return 0;
    LN.arg[0] = (uint64_t)(uintptr_t)PBLK;
    return 1;
}

static int
found(uint16_t why, uint32_t at, const char *a, const char *b)
{
    for (uint32_t k = 0u; k < E.nfnd; k++) {
        const lt_efnd_t *f = &E.fnd[k];

        if (f->why != why || f->at != at || f->reg == NULL) continue;
        if (strcmp(f->reg, a) == 0 || (b != NULL && strcmp(f->reg, b) == 0))
            return 1;
    }
    return 0;
}

static void
show(void)
{
    for (uint32_t k = 0u; k < E.nfnd; k++)
        printf("  %u at 0x%X on %s, in flight from 0x%X\n", E.fnd[k].why,
               E.fnd[k].at, E.fnd[k].reg != NULL ? E.fnd[k].reg : "-",
               E.fnd[k].src);
}

/* ---- The kernel as written ---- */

static void
emu01(void)
{
    uint64_t want, got;

    CHECK(grab("tests/kernels/tri_vadd.hsaco"));
    CHECK(setup());
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    want = fnv(SCR, EM_SCR);

    CHECK(setup());
    E.seed = 1u;
    CHEQ(lt_emrun(&E, &VM, &LN), LT_OK);
    got = fnv(SCR, EM_SCR);

    CHEQ(got, want);
    CHEQ(E.nfnd, 0u);
    CHECK(E.nstep > 1u);
    printf("  %u steps, %u landed\n", E.nstep, E.nland);
    PASS();
}
TH_REG("emu", 1, "tri_vadd runs clean and writes what a whole run writes", emu01)

static void
emu02(void)
{
    uint64_t want = 0u;

    CHECK(grab("tests/kernels/tri_vadd.hsaco"));
    for (uint64_t sd = 1u; sd <= 16u; sd++) {
        CHECK(setup());
        E.seed = sd;
        CHEQ(lt_emrun(&E, &VM, &LN), LT_OK);
        CHEQ(E.nfnd, 0u);
        if (sd == 1u) want = fnv(SCR, EM_SCR);
        CHEQ(fnv(SCR, EM_SCR), want);
    }
    PASS();
}
TH_REG("emu", 2, "a kernel that waits gives one answer whichever way its loads return", emu02)

/* ---- A wait taken out ---- */

static void
emu03(void)
{
    uint32_t off;

    CHECK(grab("tests/kernels/tri_vadd.hsaco"));
    off = patch(0xBF8903F7u, 0xBF800000u, 0u);
    CHECK(off != UINT32_MAX);
    CHECK(setup());
    E.seed = 1u;
    (void)lt_emrun(&E, &VM, &LN);

    CHECK(E.nfnd > 0u);
    CHECK(found(LT_W_EMREAD, off + 4u - KD.code, "v2", "v3"));
    show();
    PASS();
}
TH_REG("emu", 3, "a vector load read before its s_waitcnt vmcnt is caught", emu03)

static void
emu04(void)
{
    uint32_t off;

    CHECK(grab("tests/kernels/tri_vadd.hsaco"));
    off = patch(0xBF89FC07u, 0xBF800000u, 0u);
    CHECK(off != UINT32_MAX);
    CHECK(setup());
    E.seed = 1u;
    (void)lt_emrun(&E, &VM, &LN);

    CHECK(E.nfnd > 0u);
    CHECK(found(LT_W_EMREAD, off + 4u - KD.code, "s12", NULL));
    show();
    PASS();
}
TH_REG("emu", 4, "a scalar load read before its s_waitcnt lgkmcnt is caught", emu04)

/* ---- Eight waves and a barrier ---- */

#define SG_N  32u
#define SG_T  16u
#define SG_E  (SG_N * SG_N)

static float    SA[SG_E];
static float    SB[SG_E];
static float    SC[SG_E];
static uint64_t SK[4];

static int
sgemm(int emu, uint64_t sd)
{
    for (uint32_t i = 0u; i < SG_E; i++) {
        SA[i] = (float)((i * 7u + 1u) % 13u) * 0.25f;
        SB[i] = (float)((i * 5u + 3u) % 11u) * 0.5f;
        SC[i] = 0.0f;
    }
    if (lt_load(&IM, IMG, NIMG) != LT_OK) return 0;
    if (lt_gkd(&KD, &IM, "tsgemm") != LT_OK) return 0;
    if (lt_emlow(&E, &B, &IM, "tsgemm", lt_gtgt(IM.eflags)) != LT_OK) return 0;
    if (lt_ivini(&VM, &B) != LT_OK) return 0;
    SK[0] = (uint64_t)(uintptr_t)SA;
    SK[1] = (uint64_t)(uintptr_t)SB;
    SK[2] = (uint64_t)(uintptr_t)SC;
    SK[3] = SG_N;
    for (uint32_t y = 0u; y < SG_N / SG_T; y++)
        for (uint32_t x = 0u; x < SG_N / SG_T; x++) {
            memset(&LN, 0, sizeof LN);
            LN.lsz[0] = SG_T * SG_T;
            LN.lsz[1] = 1u;
            LN.lsz[2] = 1u;
            LN.gsz[0] = SG_N / SG_T;
            LN.gsz[1] = SG_N / SG_T;
            LN.gsz[2] = 1u;
            LN.gid[0] = x;
            LN.gid[1] = y;
            LN.arg[0] = (uint64_t)(uintptr_t)SK;
            E.seed = sd + y * 2u + x;
            if (!emu && lt_ivrun(&VM, &LN) != LT_OK) return 0;
            if (emu) (void)lt_emrun(&E, &VM, &LN);
            if (emu && E.nfnd != 0u) return 2;
        }
    return 1;
}

static void
emu05(void)
{
    uint64_t want;

    CHECK(grab("tests/kernels/tile_sgemm_1100.hsaco"));
    CHEQ(sgemm(0, 0u), 1);
    want = fnv((const uint8_t *)SC, (uint32_t)sizeof SC);
    for (uint64_t sd = 1u; sd <= 4u; sd++) {
        CHEQ(sgemm(1, sd * 100u), 1);
        CHEQ(fnv((const uint8_t *)SC, (uint32_t)sizeof SC), want);
    }
    printf("  %u steps, %u landed in the last block\n", E.nstep, E.nland);
    PASS();
}
TH_REG("emu", 5, "eight waves of sgemm share LDS behind their waits and barriers and answer as a whole run does", emu05)

static void
emu06(void)
{
    uint32_t off;
    int      hit = 0;

    CHECK(grab("tests/kernels/tile_sgemm_1100.hsaco"));
    off = patch(0xBF89FC07u, 0xBF800000u, 1u);
    CHECK(off != UINT32_MAX);
    CHEQ(sgemm(1, 1u), 2);
    for (uint32_t k = 0u; k < E.nfnd; k++)
        if (E.fnd[k].why == LT_W_EMSTALE) hit = 1;
    CHECK(hit);
    show();
    PASS();
}
TH_REG("emu", 6, "a barrier with no wait for the LDS stores before it lets another wave read them stale", emu06)

/* ---- SASS and its scoreboards ---- */

static lt_stgt_t SM;

static void
guard(int on)
{
    lt_dbarm(on);
    if (!on) {
        lt_dbfnc(0u, 0u, 0u);
        lt_dbfnc(1u, 0u, 0u);
        return;
    }
    lt_dbbud(INT64_MAX);
    lt_dbfnc(0u, (uint64_t)(uintptr_t)SCR, (uint64_t)(uintptr_t)SCR + EM_SCR);
    lt_dbfnc(1u, (uint64_t)(uintptr_t)PBLK,
             (uint64_t)(uintptr_t)PBLK + sizeof PBLK);
}

static int
ssetup(void)
{
    uint32_t used = 0u, gap;

    if (lt_load(&IM, IMG, NIMG) != LT_OK) return 0;
    if (lt_stgt(&IM, &SM) != LT_OK) return 0;
    if (lt_emsas(&E, &B, &IM, "vector_add", SM, LT_NV_PBASE) != LT_OK)
        return 0;
    if (lt_ivini(&VM, &B) != LT_OK) return 0;
    for (uint32_t i = 0u; i < EM_SCR; i++) SCR[i] = (uint8_t)(i * 7u + 3u);
    memset(&LN, 0, sizeof LN);
    memcpy(GSEG, B.gdat, B.gmem);
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    LN.lsz[0] = 64u;
    LN.gsz[0] = 1u;
    if (lt_sshp(&PR, &IM, "vector_add", LT_NV_PBASE) != LT_OK) return 0;
    gap = lt_kgap(&PR, EM_SCR - EM_HEAD);
    memset(PBLK, 0, sizeof PBLK);
    if (lt_kfill(PBLK, (uint32_t)sizeof PBLK, &used, &PR,
                 (uint64_t)(uintptr_t)(SCR + EM_HEAD), gap) != LT_OK)
        return 0;
    LN.arg[0] = (uint64_t)(uintptr_t)PBLK;
    return 1;
}

static uint32_t
unwait(const char *mn, uint32_t wtm)
{
    uint32_t hit = UINT32_MAX, n = 0u;

    if (lt_load(&IM, IMG, NIMG) != LT_OK || lt_stgt(&IM, &SM) != LT_OK)
        return UINT32_MAX;
    for (uint32_t i = 0u; i + 16u <= NIMG; i += 16u) {
        lt_sinst_t s;
        uint64_t   lo, hi;

        memcpy(&lo, IMG + i, 8u);
        memcpy(&hi, IMG + i + 8u, 8u);
        if (lt_sdec(&s, lo, hi, SM) != LT_OK || s.mnem == NULL) continue;
        if (strcmp(s.mnem, mn) != 0 || !s.on[LT_SN_WTM]) continue;
        if (s.f[LT_SN_WTM] != wtm) continue;
        if (n++ == 0u) hit = i;
    }
    if (n != 1u) return UINT32_MAX;
    {
        uint64_t hi;

        memcpy(&hi, IMG + hit + 8u, 8u);
        hi &= ~(0x3Full << 52);
        memcpy(IMG + hit + 8u, &hi, 8u);
    }
    return hit;
}

static void
emu07(void)
{
    uint64_t want;

    CHECK(grab("tests/kernels/tri_vadd.cubin"));
    CHECK(ssetup());
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    want = fnv(SCR, EM_SCR);

    CHECK(ssetup());
    E.seed = 1u;
    CHEQ(lt_emrun(&E, &VM, &LN), LT_OK);
    CHEQ(fnv(SCR, EM_SCR), want);
    CHEQ(E.nfnd, 0u);
    printf("  %u steps, %u landed\n", E.nstep, E.nland);
    PASS();
}
TH_REG("emu", 7, "tri_vadd.cubin runs clean under its scoreboards and writes what a whole run writes", emu07)

static void
emu08(void)
{
    CHECK(grab("tests/kernels/tri_vadd.cubin"));
    CHECK(unwait("fadd", 0x4u) != UINT32_MAX);
    CHECK(ssetup());
    E.seed = 1u;
    (void)lt_emrun(&E, &VM, &LN);

    CHECK(E.nfnd > 0u);
    CHECK(found(LT_W_EMREAD, E.fnd[0].at, "r2", "r5"));
    show();
    PASS();
}
TH_REG("emu", 8, "an fadd that reads its ldg results without waiting on their scoreboard is caught", emu08)

static void
emu09(void)
{
    CHECK(grab("tests/kernels/tri_vadd.cubin"));
    CHECK(unwait("imad", 0x1u) != UINT32_MAX);
    CHECK(ssetup());
    E.seed = 1u;
    guard(1);
    (void)lt_emrun(&E, &VM, &LN);
    guard(0);

    CHECK(E.nfnd > 0u);
    CHECK(found(LT_W_EMREAD, E.fnd[0].at, "r6", "r3"));
    show();
    PASS();
}
TH_REG("emu", 9, "an imad that reads an s2r result without waiting on its scoreboard is caught", emu09)

/* ---- The Tensix vector unit ---- */

static lt_blk_t  TB;
static lt_umod_t TU;

static int32_t
tk(float f)
{
    union { float f; uint32_t u; } c;
    int32_t a[1];

    c.f  = f;
    a[0] = lt_bval(&TB);
    if (lt_bemit(&TB, LT_IR_CONST, LT_IT_F32, a, 1u, (int64_t)c.u, 0u) != LT_OK)
        return LT_V_NONE;
    return a[0];
}

static int32_t
tb(uint32_t op, int32_t p, int32_t q)
{
    int32_t a[3];

    a[0] = lt_bval(&TB);
    a[1] = p;
    a[2] = q;
    if (lt_bemit(&TB, op, LT_IT_F32, a, 3u, 0, 0u) != LT_OK) return LT_V_NONE;
    return a[0];
}

static int
temit(lt_tarch_t a)
{
    int32_t p, q, r;

    lt_bini(&TB);
    p = tk(1.5f);
    q = tk(2.5f);
    r = tb(LT_IR_FADD, p, q);
    (void)tb(LT_IR_FMUL, r, q);
    lt_uini(&TU, a);
    return lt_uemit(&TU, &TB) == LT_OK && TU.n > 0u;
}

#define T_MAD  0x84001030u
#define T_AND  0x7E000030u
#define T_IADD 0x79000034u
#define T_NOP  0x8F000000u

static uint32_t TC[16];
static uint32_t TN;

static int
tprog(lt_tarch_t a, uint32_t second, int nop)
{
    lt_tinst_t i;

    if (!temit(a)) return 0;
    TN = 0u;
    for (uint32_t k = 0u; k < TU.n && TN < 8u; k++) {
        if (lt_tdec(&i, TU.code[k], a) != LT_OK || i.mnem == NULL) return 0;
        if (strcmp(i.mnem, "SFPLOADI") == 0) TC[TN++] = TU.code[k];
    }
    if (TN == 0u) return 0;
    TC[TN++] = T_MAD;
    if (nop) TC[TN++] = T_NOP;
    TC[TN++] = second;
    return 1;
}

static int
trun(lt_tarch_t a)
{
    if (lt_emttx(&E, &B, TC, TN, a, NULL) != LT_OK) return 0;
    if (lt_ivini(&VM, &B) != LT_OK) return 0;
    memset(&LN, 0, sizeof LN);
    memcpy(GSEG, B.gdat, B.gmem);
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    LN.lsz[0] = 32u;
    LN.gsz[0] = 1u;
    E.seed    = 1u;
    (void)lt_emrun(&E, &VM, &LN);
    return 1;
}

static void
emu10(void)
{
    CHECK(tprog(LT_T_WORMHOLE, T_AND, 0));
    CHECK(trun(LT_T_WORMHOLE));
    CHECK(found(LT_W_EMLATE, TN - 1u, "l3", NULL));
    show();
    CHECK(tprog(LT_T_WORMHOLE, T_AND, 1));
    CHECK(trun(LT_T_WORMHOLE));
    CHEQ(E.nfnd, 0u);
    PASS();
}
TH_REG("emu", 10, "on wormhole a read of an sfpmad result the next cycle is caught, and an sfpnop between clears it", emu10)

static void
emu11(void)
{
    CHECK(tprog(LT_T_BLACKHOLE, T_AND, 0));
    CHECK(trun(LT_T_BLACKHOLE));
    CHEQ(E.nfnd, 0u);
    CHECK(tprog(LT_T_BLACKHOLE, T_IADD, 0));
    CHECK(trun(LT_T_BLACKHOLE));
    CHECK(found(LT_W_EMLATE, TN - 1u, "l3", NULL));
    show();
    PASS();
}
TH_REG("emu", 11, "on blackhole the stall covers an sfpand, and an sfpiadd it cannot see is caught", emu11)

/* ---- PTX and its memory model ---- */

static const char MIRROR[] =
    ".version 7.0\n"
    ".target sm_89\n"
    ".address_size 64\n"
    ".visible .entry mirror(\n"
    "    .param .u64 pin,\n"
    "    .param .u64 pout\n"
    ")\n"
    "{\n"
    "    .reg .b32 %r<8>;\n"
    "    .reg .b64 %rd<8>;\n"
    "    .reg .f32 %f<3>;\n"
    "    .shared .align 4 .b8 sh[256];\n"
    "    ld.param.u64 %rd1, [pin];\n"
    "    ld.param.u64 %rd2, [pout];\n"
    "    mov.u32 %r1, %tid.x;\n"
    "    mul.wide.u32 %rd3, %r1, 4;\n"
    "    add.s64 %rd4, %rd1, %rd3;\n"
    "    ld.global.f32 %f1, [%rd4];\n"
    "    mov.u32 %r2, sh;\n"
    "    shl.b32 %r3, %r1, 2;\n"
    "    add.u32 %r4, %r2, %r3;\n"
    "    st.shared.f32 [%r4], %f1;\n"
    "    bar.sync 0;\n"
    "    mov.u32 %r5, 63;\n"
    "    sub.u32 %r6, %r5, %r1;\n"
    "    shl.b32 %r7, %r6, 2;\n"
    "    add.u32 %r7, %r2, %r7;\n"
    "    ld.shared.f32 %f2, [%r7];\n"
    "    add.s64 %rd5, %rd2, %rd3;\n"
    "    st.global.f32 [%rd5], %f2;\n"
    "    ret;\n"
    "}\n";

static char      PTXT[sizeof MIRROR];
static lt_pmod_t PMOD;
static float     PIN[64];
static float     POUT[64];

static int
prun(int bar)
{
    char *b;

    memcpy(PTXT, MIRROR, sizeof MIRROR);
    if (!bar) {
        b = strstr(PTXT, "bar.sync 0;");
        if (b == NULL) return 0;
        memmove(b, b + 11, strlen(b + 11) + 1u);
    }
    if (lt_pmod(&PMOD, PTXT, (uint32_t)strlen(PTXT)) != LT_OK) return 0;
    if (lt_emptx(&E, &B, &PMOD, 0u) != LT_OK) return 0;
    if (lt_ivini(&VM, &B) != LT_OK) return 0;
    for (uint32_t i = 0u; i < 64u; i++) {
        PIN[i]  = (float)i + 0.5f;
        POUT[i] = 0.0f;
    }
    memset(&LN, 0, sizeof LN);
    memcpy(GSEG, B.gdat, B.gmem);
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    LN.lsz[0] = 64u;
    LN.gsz[0] = 1u;
    LN.arg[0] = (uint64_t)(uintptr_t)PIN;
    LN.arg[1] = (uint64_t)(uintptr_t)POUT;
    E.seed    = 1u;
    (void)lt_emrun(&E, &VM, &LN);
    return 1;
}

static void
emu12(void)
{
    CHECK(prun(1));
    CHEQ(E.nfnd, 0u);
    for (uint32_t i = 0u; i < 64u; i++) CHECK(POUT[i] == PIN[63u - i]);
    printf("  %u steps\n", E.nstep);
    PASS();
}
TH_REG("emu", 12, "threads that swap through shared memory across a bar.sync run clean", emu12)

static void
emu13(void)
{
    int hit = 0;

    CHECK(prun(0));
    for (uint32_t k = 0u; k < E.nfnd; k++)
        if (E.fnd[k].why == LT_W_EMRACE) hit = 1;
    CHECK(hit);
    show();
    PASS();
}
TH_REG("emu", 13, "the same swap with its bar.sync taken out is a race, and it is caught", emu13)

/* ---- What the SFPU back end emits, under the emulator ---- */

static uint32_t
nops(lt_tarch_t a)
{
    lt_tinst_t i;
    uint32_t   n = 0u;

    for (uint32_t k = 0u; k < TU.n; k++)
        if (lt_tdec(&i, TU.code[k], a) == LT_OK && i.mnem != NULL
            && strcmp(i.mnem, "SFPNOP") == 0) n++;
    return n;
}

static void
emu14(void)
{
    CHECK(temit(LT_T_WORMHOLE));
    CHEQ(nops(LT_T_WORMHOLE), 1u);
    memcpy(TC, TU.code, TU.n * sizeof TU.code[0]);
    TN = TU.n;
    CHECK(trun(LT_T_WORMHOLE));
    CHEQ(E.nfnd, 0u);

    CHECK(temit(LT_T_BLACKHOLE));
    CHEQ(nops(LT_T_BLACKHOLE), 0u);
    memcpy(TC, TU.code, TU.n * sizeof TU.code[0]);
    TN = TU.n;
    CHECK(trun(LT_T_BLACKHOLE));
    CHEQ(E.nfnd, 0u);
    PASS();
}
TH_REG("emu", 14, "the sfpu back end waits out a two-cycle result on wormhole and leaves it to the stall on blackhole", emu14)

/* ---- Tensix through the translator ---- */

static const uint32_t TW[] = {
    0x70000000u, 0x71104000u, 0x84001020u, T_NOP, 0x72200000u
};
static uint8_t   D1[LT_T_DSIZE], D2[LT_T_DSIZE];
static lt_tcfg_t TCF;

static void
tzero(lt_tcfg_t *c)
{
    lt_tcini(c, LT_T_WORMHOLE);
    for (uint32_t f = 0u; f < (uint32_t)LT_TS_COUNT; f++)
        (void)lt_tcset(c, f, 0u);
}

static const uint32_t *TQ = TW;
static uint32_t        TQN = 5u;

static void
treq(lt_xreq_t *q, const lt_tcfg_t *c)
{
    memset(q, 0, sizeof *q);
    q->isa  = LT_ISA_TTX;
    q->tgt  = (uint32_t)LT_T_WORMHOLE;
    q->code = (const uint8_t *)TQ;
    q->n    = TQN * 4u;
    q->name = "ttx_main";
    q->tcfg = c;
}

static lt_res_t
tgo(uint8_t *dst, int emu)
{
    if (lt_ivini(&VM, &B) != LT_OK) return LT_EBAD;
    memset(&LN, 0, sizeof LN);
    memcpy(GSEG, B.gdat, B.gmem);
    LN.gmem   = (uint64_t)(uintptr_t)GSEG;
    LN.acc    = (uint64_t)(uintptr_t)dst;
    LN.lsz[0] = 32u;
    LN.gsz[0] = 1u;
    E.seed    = 1u;
    return emu ? lt_emrun(&E, &VM, &LN) : lt_ivrun(&VM, &LN);
}

static void
emu15(void)
{
    lt_xreq_t q;
    lt_xkey_t k1, k2;
    lt_tcfg_t c2;

    for (uint32_t i = 0u; i < LT_T_DSIZE; i++) D1[i] = (uint8_t)(i * 7u + 3u);
    memcpy(D2, D1, sizeof D2);
    tzero(&TCF);
    treq(&q, NULL);
    lt_wclr();
    CHECK(lt_xfrsh(&B, &q) != LT_OK);
    treq(&q, &TCF);
    CHEQI(lt_xfrsh(&B, &q), LT_OK);
    CHEQI(tgo(D1, 0), LT_OK);
    CHEQI(lt_emttx(&E, &B, TW, 5u, LT_T_WORMHOLE, &TCF), LT_OK);
    CHEQI(tgo(D2, 1), LT_OK);
    CHEQ(E.nfnd, 0u);
    CHECK(memcmp(D1, D2, sizeof D1) == 0);
    CHECK(D1[0] != 3u || D1[1] != 10u);

    c2 = TCF;
    (void)lt_tcset(&c2, LT_TS_DSTOFF, 4u);
    CHEQI(lt_xkeyq(&k1, &q), LT_OK);
    treq(&q, &c2);
    CHEQI(lt_xkeyq(&k2, &q), LT_OK);
    CHECK(!lt_xkeq(&k1, &k2));
    PASS();
}
TH_REG("emu", 15, "tensix through the translator leaves the dst the emulator does, and its config is part of the key", emu15)

static const uint32_t TO[] = {
    0x70000000u, 0x84000010u, 0x71103F80u, T_NOP, 0x72100000u
};

static void
emu16(void)
{
    lt_xreq_t q;

    for (uint32_t i = 0u; i < LT_T_DSIZE; i++) D1[i] = (uint8_t)(i * 7u + 3u);
    memcpy(D2, D1, sizeof D2);
    tzero(&TCF);
    TQ  = TO;
    TQN = 5u;
    treq(&q, &TCF);
    CHEQI(lt_xfrsh(&B, &q), LT_OK);
    CHEQI(tgo(D1, 0), LT_OK);
    CHEQI(lt_emttx(&E, &B, TO, 5u, LT_T_WORMHOLE, &TCF), LT_OK);
    CHEQI(tgo(D2, 1), LT_OK);
    TQ  = TW;
    TQN = 5u;
    CHEQ(E.nfnd, 0u);
    CHECK(memcmp(D1, D2, sizeof D1) == 0);
    PASS();
}
TH_REG("emu", 16, "a write on the cycle after a two-cycle result to the same register is the one that stays", emu16)

/* ---- Lanes that arrive late ---- */

static void
emu17(void)
{
    uint64_t want;

    KN = "late";
    CHECK(grab("tests/kernels/late_90a.hsaco"));
    CHECK(setup());
    CHEQ(lt_ivrun(&VM, &LN), LT_OK);
    want = fnv(SCR, EM_SCR);
    for (uint64_t sd = 1u; sd <= 4u; sd++) {
        CHECK(setup());
        E.seed = sd;
        CHEQ(lt_emrun(&E, &VM, &LN), LT_OK);
        CHEQ(E.nfnd, 0u);
        CHEQ(fnv(SCR, EM_SCR), want);
    }
    KN = "vector_add";
    PASS();
}
TH_REG("emu", 17, "a lane that reaches a load after the others keeps what it loaded", emu17)

/* ---- Lanes that never came to the vote ---- */

static const char *const VOTE =
    ".version 7.0\n"
    ".target sm_80\n"
    ".address_size 64\n"
    ".visible .entry vote(.param .u64 pout)\n"
    "{\n"
    "    .reg .pred %p<4>;\n"
    "    .reg .b32 %r<4>;\n"
    "    .reg .b64 %rd<4>;\n"
    "    ld.param.u64 %rd1, [pout];\n"
    "    mov.u32 %r1, %tid.x;\n"
    "    mul.wide.u32 %rd2, %r1, 4;\n"
    "    add.s64 %rd3, %rd1, %rd2;\n"
    "    and.b32 %r2, %r1, 1;\n"
    "    mov.u32 %r3, 5;\n"
    "    setp.eq.u32 %p1, %r2, 1;\n"
    "    vote.sync.any.pred %p2, %p1, -1;\n"
    "    @!%p1 bra $L_out;\n"
    "    vote.sync.all.pred %p3, %p1, -1;\n"
    "    @!%p3 bra $L_out;\n"
    "    mov.u32 %r3, 21;\n"
    "$L_out:\n"
    "    mov.u32 %r2, 0;\n"
    "    st.global.u32 [%rd3], %r3;\n"
    "    ret;\n"
    "}\n";

static uint32_t VOUT[64];

static int
vrun(int emu)
{
    if (lt_pmod(&PMOD, VOTE, (uint32_t)strlen(VOTE)) != LT_OK) return 0;
    if (lt_emptx(&E, &B, &PMOD, 0u) != LT_OK) return 0;
    if (lt_ivini(&VM, &B) != LT_OK) return 0;
    memset(VOUT, 0, sizeof VOUT);
    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = 64u;
    LN.gsz[0] = 1u;
    LN.arg[0] = (uint64_t)(uintptr_t)VOUT;
    E.seed    = 1u;
    return (emu ? lt_emrun(&E, &VM, &LN) : lt_ivrun(&VM, &LN)) == LT_OK;
}

static void
emu18(void)
{
    for (int emu = 0; emu < 2; emu++) {
        CHECK(vrun(emu));
        for (uint32_t i = 0u; i < 64u; i++) CHEQ(VOUT[i], (i & 1u) ? 21u : 5u);
    }
    CHEQ(E.nfnd, 0u);
    PASS();
}
TH_REG("emu", 18, "a vote inside a branch counts only the lanes that took it", emu18)
