/*
 * tcub.c — the cubin container.
 *
 * The images are built here rather than shipped, because there is no
 * cubin in the tree yet. What the loader may not do is guess; every field
 * it fills has to come out of the file it was handed.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_sass.h"
#include "lt_why.h"

static uint8_t   IMG[8192];
static uint8_t   HS[262144];
static lt_img_t  M;
static lt_skd_t  KD;

static char    LNM[301];
static uint8_t CODE[64];
static uint8_t FC[32];
static uint32_t LMEM;

static uint32_t build(const char *kn, uint32_t clen, uint32_t cb0,
                      uint32_t smem)
{
    for (uint32_t k = 0; k < sizeof CODE; k++) CODE[k] = (uint8_t)k;
    return th_cub(IMG, (uint32_t)sizeof IMG, kn, CODE, clen, cb0, smem, LMEM);
}

static uint32_t slurp(const char *path, uint8_t *buf, uint32_t max)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) return 0u;
    n = fread(buf, 1u, max, f);
    fclose(f);
    return (uint32_t)n;
}

static void cub01(void)
{
    uint32_t n = build("addv", 32u, 0x168u, 0u);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(M.isa, LT_ISA_SASS);
    CHEQI(M.machine, 190u);
    CHNE(lt_sect(&M, ".text.addv"), NULL);
    CHNE(lt_sect(&M, ".nv.constant0.addv"), NULL);
    PASS();
}
TH_REG("cub", 1, "a cubin loads as SASS through the same container", cub01)

static void cub02(void)
{
    uint32_t n = build("addv", 32u, 0x168u, 0u);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_snkr(&M), 1u);
    CHNE(lt_sknm(&M, 0), NULL);
    CHSTR(lt_sknm(&M, 0), "addv");
    CHEQ(lt_sknm(&M, 1), NULL);
    PASS();
}
TH_REG("cub", 2, "the kernels are the func symbols in a text section", cub02)

static void cub03(void)
{
    uint32_t n = build("addv", 32u, 0x168u, 256u);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_skd(&KD, &M, "addv", 0x160u), LT_OK);
    CHEQX(KD.code, 64u);
    CHEQI(KD.size, 32u);
    CHEQI(KD.cbank, 0u);
    CHEQX(KD.cbase, 0x160u);
    CHEQI(KD.psize, 8u);
    CHEQI(KD.smem, 256u);
    CHEQI(M.data[KD.code], 0u);
    CHEQI(M.data[KD.code + 31u], 31u);
    PASS();
}
TH_REG("cub", 3, "the descriptor comes out of the sections", cub03)

static void cub04(void)
{
    uint32_t n = build("addv", 32u, 0x100u, 0u);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_skd(&KD, &M, "addv", 0x160u), LT_EBAD);
    CHEQI(lt_skd(&KD, &M, "addv", 0x100u), LT_OK);
    CHEQI(KD.psize, 0u);
    PASS();
}
TH_REG("cub", 4, "a base past the end of the bank refuses", cub04)

static void cub05(void)
{
    uint32_t n = build("addv", 24u, 0x168u, 0u);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_skd(&KD, &M, "addv", 0x160u), LT_EBAD);

    n = build("addv", 0u, 0x168u, 0u);
    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_skd(&KD, &M, "addv", 0x160u), LT_EBAD);
    PASS();
}
TH_REG("cub", 5, "a body that is not whole instructions refuses", cub05)

static void cub06(void)
{
    uint32_t n = build("addv", 32u, 0x168u, 0u);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_skd(&KD, &M, "subv", 0x160u), LT_EBAD);
    CHEQI(lt_skd(&KD, &M, "", 0x160u), LT_EBAD);
    PASS();
}
TH_REG("cub", 6, "a kernel that is not there refuses", cub06)

static void cub07(void)
{
    uint32_t n = slurp("tests/kernels/tri_vadd.hsaco", HS, (uint32_t)sizeof HS);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(M.isa, LT_ISA_GCN);
    CHEQI(lt_snkr(&M), 0u);
    CHEQI(lt_skd(&KD, &M, "vector_add", 0x160u), LT_EISA);
    PASS();
}
TH_REG("cub", 7, "an hsaco is refused by the cubin reader, not misread", cub07)

static void cub08(void)
{
    uint32_t n = build("addv", 32u, 0x160u, 0u);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_skd(&KD, &M, "addv", 0x160u), LT_OK);
    CHEQI(KD.psize, 0u);
    CHEQI(KD.smem, 0u);
    PASS();
}
TH_REG("cub", 8, "a kernel with no parameters has an empty block", cub08)

static void cub09(void)
{
    uint32_t n = slurp("tests/kernels/tri_vadd.cubin", HS, (uint32_t)sizeof HS);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(M.isa, LT_ISA_SASS);
    CHEQI(M.machine, 190u);
    CHEQI(lt_snkr(&M), 1u);
    CHSTR(lt_sknm(&M, 0), "vector_add");
    CHEQI(lt_skd(&KD, &M, "vector_add", 0x160u), LT_OK);
    CHEQI(KD.size, 512u);
    CHEQI(KD.psize, 32u);
    CHEQI(KD.smem, 0u);
    CHNE(lt_sect(&M, ".nv.info.vector_add"), NULL);
    PASS();
}
TH_REG("cub", 9, "a cubin the driver made loads and measures as it should", cub09)

static void cub10(void)
{
    uint32_t n;

    LMEM = 20000u;
    n = build("addv", 32u, 0x168u, 0u);
    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_skd(&KD, &M, "addv", 0x160u), LT_OK);
    CHEQI(KD.lmem, 20000u);

    LMEM = 0u;
    n = build("addv", 32u, 0x168u, 0u);
    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_skd(&KD, &M, "addv", 0x160u), LT_OK);
    CHEQI(KD.lmem, 0u);
    PASS();
}
TH_REG("cub", 10, "the frame size comes out of the info section, not the code", cub10)

static void cub11(void)
{
    uint32_t n = build("addv", 32u, 0x168u, 0u);
    uint32_t at = 0u;

    CHNE(n, 0u);
    for (uint32_t k = 0; k + 4u <= n; k++)
        if (IMG[k] == 4u && IMG[k + 1u] == 0x12u && IMG[k + 2u] == 8u)
            at = k;
    CHNE(at, 0u);
    IMG[at + 1u] = 0x2Fu;
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_skd(&KD, &M, "addv", 0x160u), LT_EBAD);
    PASS();
}
TH_REG("cub", 11, "a cubin with no frame record at all is malformed", cub11)

static void cub12(void)
{
    th_cub2_t d;
    uint32_t  n;

    memset(&d, 0, sizeof d);
    d.kn    = "addv";
    d.code  = CODE;
    d.clen  = 32u;
    d.fnm   = "help";
    d.fcode = FC;
    d.flen  = (uint32_t)sizeof FC;
    d.cb0   = 0x168u;

    n = th_cub2(IMG, (uint32_t)sizeof IMG, &d);
    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHNE(lt_sect(&M, ".text.help"), NULL);
    CHEQI(lt_snkr(&M), 1u);
    CHNE(lt_sknm(&M, 0), NULL);
    CHEQI(strcmp(lt_sknm(&M, 0), "addv"), 0);
    CHEQI(lt_skd(&KD, &M, "help", 0x160u), LT_EBAD);
    PASS();
}
TH_REG("cub", 12, "a device function shares a kernel's shape and is not enumerated as one", cub12)

static void cub13(void)
{
    uint32_t  n = slurp("tests/kernels/tri_vadd.cubin", HS, (uint32_t)sizeof HS);
    lt_stgt_t t = LT_S_UNK;

    if (n == 0u) SKIP("no tri_vadd.cubin here");
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI((M.eflags >> 8) & 0xFFu, 89u);
    CHEQI(lt_stgt(&M, &t), LT_OK);
    CHEQI(t, LT_S_SM89);

    HS[49] = 0x32u;
    lt_wclr();
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(lt_stgt(&M, &t), LT_EISA);
    CHEQI(t, LT_S_UNK);
    CHNE(lt_wn(), 0u);
    CHEQI(lt_wat(0u)->code, LT_W_BADTGT);
    CHEQI(lt_wat(0u)->a, 0x32u);
    PASS();
}
TH_REG("cub", 13, "the SM is read out of e_flags, and an unmeasured one refuses by name", cub13)


static void cub14(void)
{
    uint32_t  n = slurp("tests/kernels/tri_vadd.cubin", HS, (uint32_t)sizeof HS);
    lt_stgt_t t = LT_S_UNK;

    if (n == 0u) SKIP("no tri_vadd.cubin here");
    HS[8]  = 7u;
    HS[48] = 0x59u;
    HS[49] = 0x05u;
    HS[50] = 0x59u;
    HS[51] = 0x00u;
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(M.abi, 7u);
    CHEQI(lt_stgt(&M, &t), LT_OK);
    CHEQI(t, LT_S_SM89);

    HS[48] = 0x32u;
    lt_wclr();
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(lt_stgt(&M, &t), LT_EISA);
    CHEQI(t, LT_S_UNK);
    CHEQI(lt_wat(0u)->a, 0x32u);
    PASS();
}
TH_REG("cub", 14, "EI_ABIVERSION 7 puts the SM in the low byte instead",
       cub14)

static void cub15(void)
{
    char     sn[320];
    uint32_t n;

    memset(LNM, 'k', sizeof LNM - 1u);
    LNM[sizeof LNM - 1u] = '\0';
    n = build(LNM, 32u, 0x168u, 256u);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQI(lt_snkr(&M), 1u);
    CHSTR(lt_sknm(&M, 0), LNM);
    CHNE(lt_symb(&M, LNM, ""), NULL);

    memcpy(sn, ".text.", 6u);
    memcpy(sn + 6, LNM, sizeof LNM);
    CHNE(lt_sect(&M, sn), NULL);
    CHEQI(lt_skd(&KD, &M, LNM, 0x160u), LT_OK);
    CHEQI(KD.size, 32u);
    PASS();
}
TH_REG("cub", 15, "a name longer than a name buffer is still matched whole",
       cub15)

static void cub16(void)
{
    uint32_t  n = slurp("tests/kernels/tri_vadd.cubin", HS, (uint32_t)sizeof HS);
    lt_skat_t ka;

    if (n == 0u) SKIP("no tri_vadd.cubin here");
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(lt_skat(&ka, &M, "vector_add"), LT_OK);
    CHEQI(ka.have, LT_KA_LMEM | LT_KA_REGS | LT_KA_PTX);
    CHEQI(ka.regs, 12u);
    CHEQI(ka.ptx, 89u);
    CHEQI(ka.bin, 89u);
    CHEQI(ka.smem, 0u);
    CHEQI(ka.cmem, 0u);
    CHEQI(ka.lmem, 0u);

    HS[0x485] = 0x4Bu;
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(lt_skat(&ka, &M, "vector_add"), LT_OK);
    CHEQI(ka.ptx, 75u);
    CHEQI(ka.bin, 89u);

    HS[8] = 7u; HS[48] = 0x59u; HS[49] = 0x05u; HS[50] = 0x50u; HS[51] = 0u;
    CHEQI(lt_load(&M, HS, n), LT_OK);
    CHEQI(lt_skat(&ka, &M, "vector_add"), LT_OK);
    CHEQI(ka.ptx, 80u);
    CHEQI(ka.bin, 89u);

    lt_wclr();
    CHEQI(lt_skat(&ka, &M, "no_such"), LT_EBAD);
    CHEQI(lt_wat(0u)->code, LT_W_NOKERN);
    PASS();
}
TH_REG("cub", 16, "a kernel's registers and both its versions are read where the driver reads them", cub16)
