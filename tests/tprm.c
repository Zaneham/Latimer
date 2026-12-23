/*
 * tprm.c — the launch shape, read out of the guest image.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_gcn.h"
#include "lt_sass.h"
#include "lt_prm.h"
#include "lt_why.h"

#define PRM_SCR  (64u * 1024u)

static uint8_t   HS[262144];
static lt_img_t  M;
static lt_kprm_t PR;
static uint8_t   BLK[LT_MAX_KBLK];
static uint8_t   BLK2[LT_MAX_KBLK];

static uint32_t slurp(const char *path, uint8_t *buf, uint32_t max)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) return 0u;
    n = fread(buf, 1u, max, f);
    fclose(f);
    return (uint32_t)n;
}

static int at(const uint8_t *b, uint32_t n, const char *s, uint32_t k)
{
    uint32_t m = (uint32_t)strlen(s);

    for (uint32_t i = 0; i + m <= n; i++)
        if (memcmp(b + i, s, m) == 0) return (int)(i + k);
    return -1;
}

static uint64_t rd64(const uint8_t *b)
{
    uint64_t v = 0u;

    for (uint32_t i = 0; i < 8u; i++) v |= (uint64_t)b[i] << (i * 8u);
    return v;
}

static uint32_t rd32(const uint8_t *b)
{
    uint32_t v = 0u;

    for (uint32_t i = 0; i < 4u; i++) v |= (uint32_t)b[i] << (i * 8u);
    return v;
}

static void prm01(void)
{
    uint32_t n = slurp("tests/kernels/tri_vadd.hsaco", HS, (uint32_t)sizeof HS);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(M.isa, LT_ISA_GCN);
    CHEQI(lt_gprm(&PR, &M, "vector_add"), LT_OK);
    CHEQI(PR.n, 5u);
    CHEQI(PR.size, 40u);
    CHEQI(PR.a[0].off, 0u);  CHEQI(PR.a[0].siz, 8u);
    CHEQI(PR.a[1].off, 8u);  CHEQI(PR.a[1].siz, 8u);
    CHEQI(PR.a[2].off, 16u); CHEQI(PR.a[2].siz, 8u);
    CHEQI(PR.a[3].off, 24u); CHEQI(PR.a[3].siz, 4u);
    CHEQI(PR.a[4].off, 32u); CHEQI(PR.a[4].siz, 4u);
    CHEQI(PR.a[0].kind, LT_KK_PTR);
    CHEQI(PR.a[2].kind, LT_KK_PTR);
    CHEQI(PR.a[3].kind, LT_KK_VAL);
    CHEQI(PR.a[4].kind, LT_KK_VAL);
    CHEQI(lt_kbufs(&PR), 3u);
    CHSTR(lt_kknm(PR.a[0].kind), "buffer");
    CHSTR(lt_kknm(PR.a[3].kind), "value");
    CHSTR(lt_kknm(LT_KK_HID), "runtime");
    PASS();
}
TH_REG("prm", 1, "an hsaco says where every argument sits", prm01)

static void prm02(void)
{
    uint32_t n = slurp("tests/kernels/tri_vadd.cubin", HS, (uint32_t)sizeof HS);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(M.isa, LT_ISA_SASS);
    CHEQI(lt_sshp(&PR, &M, "vector_add", 0x160u), LT_OK);
    CHEQI(PR.n, 5u);
    CHEQI(PR.size, 32u);
    CHEQI(PR.base, 0x160u);
    CHEQI(PR.a[3].off, 24u); CHEQI(PR.a[3].siz, 4u);
    CHEQI(PR.a[4].off, 28u); CHEQI(PR.a[4].siz, 4u);
    CHEQI(PR.a[0].kind, LT_KK_WORD);
    CHEQI(PR.a[4].kind, LT_KK_VAL);
    CHEQI(lt_kbufs(&PR), 3u);
    PASS();
}
TH_REG("prm", 2, "the same kernel packs differently in a cubin", prm02)

static void prm03(void)
{
    uint32_t n = slurp("tests/kernels/tri_vadd_942.hsaco", HS, (uint32_t)sizeof HS);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, HS, n), LT_OK);
    lt_wclr();
    CHNE(lt_gprm(&PR, &M, "vector_add"), LT_OK);
    CHEQI(PR.n, 0u);
    CHNE(lt_wn(), 0u);
    CHEQI(lt_wat(0)->code, LT_W_NOPRM);
    PASS();
}
TH_REG("prm", 3, "an image with no metadata refuses, it does not guess", prm03)

static void prm04(void)
{
    uint32_t n = slurp("tests/kernels/tri_vadd.hsaco", HS, (uint32_t)sizeof HS);
    uint32_t used = 0u, gap;

    CHNE(n, 0u);
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(lt_gprm(&PR, &M, "vector_add"), LT_OK);

    gap = lt_kgap(&PR, PRM_SCR);
    CHNE(gap, 0u);
    CHEQI(lt_kfill(BLK, (uint32_t)sizeof BLK, &used, &PR, 0x100000u, gap),
          LT_OK);
    CHEQI(used, 40u);
    CHEQI(rd64(BLK + 0u), 0x100000u);
    CHEQI(rd64(BLK + 8u), 0x100000u + gap);
    CHEQI(rd64(BLK + 16u), 0x100000u + 2u * gap);
    CHEQI(rd32(BLK + 24u), LT_K_VALUE);
    CHEQI(rd32(BLK + 32u), LT_K_VALUE);
    CHEQI(rd32(BLK + 28u), 0u);
    PASS();
}
TH_REG("prm", 4, "a pointer gets a buffer, an int gets a small number", prm04)

static void prm05(void)
{
    uint32_t n = slurp("tests/kernels/tri_vadd.hsaco", HS, (uint32_t)sizeof HS);
    uint32_t u1 = 0u, u2 = 0u;

    CHNE(n, 0u);
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(lt_gprm(&PR, &M, "vector_add"), LT_OK);

    memset(BLK, 0xEE, sizeof BLK);
    memset(BLK2, 0x11, sizeof BLK2);
    CHEQI(lt_kfill(BLK, (uint32_t)sizeof BLK, &u1, &PR, 0x200000u,
                   lt_kgap(&PR, PRM_SCR)), LT_OK);
    CHEQI(lt_kfill(BLK2, (uint32_t)sizeof BLK2, &u2, &PR, 0x200000u,
                   lt_kgap(&PR, PRM_SCR)), LT_OK);
    CHEQI(u1, u2);
    CHEQI(memcmp(BLK, BLK2, u1), 0);
    PASS();
}
TH_REG("prm", 5, "both sides of a comparison fill the same bytes", prm05)

static void prm06(void)
{
    uint32_t used = 0u;

    memset(&PR, 0, sizeof PR);
    PR.n = 2u;
    PR.size = 16u;
    PR.a[0].off = 0u;  PR.a[0].siz = 8u; PR.a[0].kind = LT_KK_PTR;
    PR.a[1].off = 4u;  PR.a[1].siz = 8u; PR.a[1].kind = LT_KK_PTR;
    lt_wclr();
    CHNE(lt_kchk(&PR, "olap"), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_PRMOVER);

    PR.a[1].off = 8u;
    PR.size     = 12u;
    lt_wclr();
    CHNE(lt_kchk(&PR, "over"), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_PRMOVER);

    PR.size = 16u;
    CHEQI(lt_kchk(&PR, "fine"), LT_OK);
    CHEQI(lt_kfill(BLK, 8u, &used, &PR, 0x1000u, 64u), LT_EFULL);
    CHEQI(used, 0u);
    PASS();
}
TH_REG("prm", 6, "a parameter outside the block stops the fill", prm06)

static void prm07(void)
{
    uint32_t used = 0u;

    memset(&PR, 0, sizeof PR);
    PR.n = 2u;
    PR.size = 12u;
    PR.a[0].off = 0u; PR.a[0].siz = 8u; PR.a[0].kind = LT_KK_PTR;
    PR.a[1].off = 8u; PR.a[1].siz = 4u; PR.a[1].kind = LT_KK_HID;
    lt_wclr();
    CHEQI(lt_kfill(BLK, (uint32_t)sizeof BLK, &used, &PR, 0x1000u, 64u),
          LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_PRMHIDE);

    PR.a[1].kind = LT_KK_NONE;
    lt_wclr();
    CHNE(lt_kfill(BLK, (uint32_t)sizeof BLK, &used, &PR, 0x1000u, 64u), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_PRMKIND);
    PASS();
}
TH_REG("prm", 7, "what the runtime supplies is refused, not invented", prm07)

static void prm08(void)
{
    uint32_t n = slurp("tests/kernels/tri_vadd.hsaco", HS, (uint32_t)sizeof HS);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, HS, n), LT_OK);
    lt_wclr();
    CHEQI(lt_sshp(&PR, &M, "vector_add", 0x160u), LT_EISA);
    CHEQI(lt_wat(0)->code, LT_W_BADISA);

    n = slurp("tests/kernels/tri_vadd.cubin", HS, (uint32_t)sizeof HS);
    CHNE(n, 0u);
    CHEQI(lt_load(&M, HS, n), LT_OK);
    lt_wclr();
    CHEQI(lt_gprm(&PR, &M, "vector_add"), LT_EISA);
    CHEQI(lt_wat(0)->code, LT_W_BADISA);
    PASS();
}
TH_REG("prm", 8, "each front end answers for its own container only", prm08)

static void prm09(void)
{
    uint32_t n = slurp("tests/kernels/tri_vadd.hsaco", HS, (uint32_t)sizeof HS);
    int      k = at(HS, n, ".args", 0);

    CHNE(n, 0u);
    CHNE(k, -1);
    HS[k + 1] = 'x';
    CHEQI(lt_load(&M, HS, n), LT_OK);
    lt_wclr();
    CHNE(lt_gprm(&PR, &M, "vector_add"), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_NOPRM);

    k = at(HS, n, "AMDGPU", 8);
    CHNE(k, -1);
    HS[k] = 0xC1u;
    CHEQI(lt_load(&M, HS, n), LT_OK);
    lt_wclr();
    CHNE(lt_gprm(&PR, &M, "vector_add"), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_BADPRM);
    PASS();
}
TH_REG("prm", 9, "a note that does not parse is refused, not half read", prm09)

static void prm10(void)
{
    uint32_t n = slurp("tests/kernels/tri_vadd.hsaco", HS, (uint32_t)sizeof HS);
    int      k = at(HS, n, "global_buffer", 0);

    CHNE(n, 0u);
    CHNE(k, -1);
    HS[k] = 'G';
    CHEQI(lt_load(&M, HS, n), LT_OK);
    lt_wclr();
    CHEQI(lt_gprm(&PR, &M, "vector_add"), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_PRMKIND);
    PASS();
}
TH_REG("prm", 10, "a value kind no spec entry names is refused", prm10)

static void prm11(void)
{
    memset(&PR, 0, sizeof PR);
    PR.n = 3u;
    PR.size = 24u;
    for (uint32_t i = 0; i < 3u; i++) {
        PR.a[i].off  = i * 8u;
        PR.a[i].siz  = 8u;
        PR.a[i].kind = LT_KK_PTR;
    }
    CHEQI(lt_kbufs(&PR), 3u);
    CHEQI(lt_kgap(&PR, 3000u), 768u);
    CHEQI(lt_kgap(&PR, 100u), 0u);

    PR.n = 1u;
    CHEQI(lt_kgap(&PR, 3000u), 3000u);
    PASS();
}
TH_REG("prm", 11, "every buffer gets a slice and the last one fits", prm11)

static uint8_t   SCRAT[3u * 4096u];
static lt_blk_t  BK;
static lt_vmap_t VM;
static lt_glow_t GW;
static lt_lnch_t LN;

static int lowgcn(const char *path, const char *nm)
{
    lt_gkd_t kd;
    uint32_t n = slurp(path, HS, (uint32_t)sizeof HS);

    if (n == 0u || lt_load(&M, HS, n) != LT_OK) return 0;
    if (lt_gkd(&kd, &M, nm) != LT_OK) return 0;
    lt_bini(&BK);
    lt_vini(&VM);
    lt_glini(&GW, &BK, &VM, lt_gtgt(M.eflags));
    return lt_gkern(&GW, HS + kd.code, kd.size, &kd) == LT_OK;
}

static void prm12(void)
{
    uint32_t gap, used = 0u, bad = 0u;
    float   *a, *b, *c;

    TH_NEEDHOST();
    CHNE(lowgcn("tests/kernels/tri_vadd.hsaco", "vector_add"), 0);
    CHEQI(lt_gprm(&PR, &M, "vector_add"), LT_OK);

    gap = lt_kgap(&PR, (uint32_t)sizeof SCRAT);
    CHEQI(gap, 4096u);
    CHEQI(lt_kfill(BLK, (uint32_t)sizeof BLK, &used, &PR,
                   (uint64_t)(uintptr_t)SCRAT, gap), LT_OK);

    a = (float *)(void *)(SCRAT);
    b = (float *)(void *)(SCRAT + gap);
    c = (float *)(void *)(SCRAT + 2u * gap);
    for (uint32_t k = 0; k < LT_K_VALUE; k++) {
        a[k] = (float)k;
        b[k] = (float)(2u * k) + 0.5f;
        c[k] = 0.0f;
    }

    memset(&LN, 0, sizeof LN);
    LN.lsz[0] = LT_K_VALUE;
    LN.lsz[1] = 1u;
    LN.lsz[2] = 1u;
    LN.gsz[0] = 1u;
    LN.gsz[1] = 1u;
    LN.gsz[2] = 1u;
    LN.arg[0] = (uint64_t)(uintptr_t)BLK;

    CHNE(th_emit(&BK), 0);
    CHNE(th_go(&LN), 0);

    for (uint32_t k = 0; k < LT_K_VALUE; k++)
        if (c[k] != a[k] + b[k]) bad++;
    CHEQI(bad, 0u);
    PASS();
}
TH_REG("prm", 12, "an hsaco runs on x86 with the block its note describes", prm12)

static void prm13(void)
{
    uint32_t used = 0u, w = 0u;
    uint16_t h = 0u;

    memset(&PR, 0, sizeof PR);
    PR.n = 3u;
    PR.size = 16u;
    PR.a[0].off = 0u;  PR.a[0].siz = 8u; PR.a[0].kind = LT_KK_PTR;
    PR.a[1].off = 8u;  PR.a[1].siz = 4u; PR.a[1].kind = LT_KK_HID;
    PR.a[1].hid = LT_KH_BCY;
    PR.a[2].off = 12u; PR.a[2].siz = 2u; PR.a[2].kind = LT_KK_HID;
    PR.a[2].hid = LT_KH_GSX;
    PR.grid[0] = 5u; PR.grid[1] = 7u;   PR.grid[2] = 1u;
    PR.grp[0]  = 48u; PR.grp[1] = 1u;   PR.grp[2]  = 1u;
    memset(BLK, 0xEE, sizeof BLK);
    lt_wclr();
    CHEQI(lt_kfill(BLK, (uint32_t)sizeof BLK, &used, &PR, 0x1000u, 64u), LT_OK);
    memcpy(&w, BLK + 8u, 4u);
    memcpy(&h, BLK + 12u, 2u);
    CHEQ(w, 7u);
    CHEQ(h, 48u);
    CHEQ(BLK[14], 0u);

    PR.a[2].hid = LT_KH_COUNT;
    CHEQI(lt_kfill(BLK, (uint32_t)sizeof BLK, &used, &PR, 0x1000u, 64u), LT_EBAD);
    lt_wclr();
    PASS();
}
TH_REG("prm", 13, "a hidden count or size is the launch's own, once the launch says what it is", prm13)
