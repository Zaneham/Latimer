/*
 * tamd.c — the AMDGCN back end.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_why.h"
#include "lt_amd.h"
#include "lt_gcn.h"
#include "lt_x86.h"
#include "lt_lnch.h"
#include <string.h>
#include <assert.h>

static lt_blk_t  B;
static lt_amod_t A;
static lt_img_t  IMG;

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

static uint32_t dwat(const lt_amod_t *a, uint32_t off)
{
    if (off + 4u > a->clen) return 0xFFFFFFFFu;
    return (uint32_t)a->code[off] | ((uint32_t)a->code[off + 1u] << 8)
         | ((uint32_t)a->code[off + 2u] << 16) | ((uint32_t)a->code[off + 3u] << 24);
}

static lt_res_t decat(lt_inst_t *out, const lt_amod_t *a, uint32_t off,
                      lt_gtgt_t tgt)
{
    uint32_t w[2];

    assert(out != NULL && a != NULL);

    w[0] = dwat(a, off);
    w[1] = dwat(a, off + 4u);
    return lt_gdec(out, w, 2u, tgt);
}

static int has(const lt_amod_t *a, uint32_t mask, uint32_t val)
{
    for (uint32_t off = 0; off + 4u <= a->clen; off += 4u)
        if ((dwat(a, off) & mask) == val) return 1;
    return 0;
}

static void vadd(lt_blk_t *b)
{
    int32_t st[3];

    lt_bini(b);
    int32_t pa = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t pb = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 1, LT_IT_U32), 0);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 2, LT_IT_U32), 0);
    int32_t i  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));
    int32_t x = bin(b, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t y = bin(b, LT_IR_LOAD, LT_IT_I32, pb, off);
    int32_t z = bin(b, LT_IR_IADD, LT_IT_I32, x, y);

    st[0] = po; st[1] = off; st[2] = z;
    (void)lt_bemit(b, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
}

static void branchy(lt_blk_t *b)
{
    int32_t st[3], br[2];

    lt_bini(b);
    int32_t pa = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 1, LT_IT_U32), 0);
    int32_t i  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));
    int32_t x  = bin(b, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t c  = bin(b, LT_IR_CMP, LT_IT_I32, x, kon(b, 3, LT_IT_I32));
    int32_t hi = lt_bget(b, "$hi", 3u);
    int32_t en = lt_bget(b, "$en", 3u);

    b->ins[b->nins - 1u].imm = (int64_t)LT_CM_LT;
    br[0] = c; br[1] = hi;
    (void)lt_bemit(b, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    st[0] = po; st[1] = off; st[2] = kon(b, 70, LT_IT_I32);
    (void)lt_bemit(b, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(b, LT_IR_BR, LT_IT_NONE, &en, 1u, 0, 0u);
    (void)lt_bmark(b, "$hi", 3u);
    st[2] = kon(b, 7, LT_IT_I32);
    (void)lt_bemit(b, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bmark(b, "$en", 3u);
}

static void shared(lt_blk_t *b)
{
    int32_t st[3];

    lt_bini(b);
    int32_t pa = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 1, LT_IT_U32), 0);
    int32_t i  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));
    int32_t v = bin(b, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t z = kon(b, 0, LT_IT_U64);

    st[0] = z; st[1] = off; st[2] = v;
    (void)lt_bemit(b, LT_IR_SSTORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(b, LT_IR_BAR, LT_IT_NONE, NULL, 0u, 0, 0u);
    int32_t j  = bin(b, LT_IR_IADD, LT_IT_U64, i, kon(b, 1, LT_IT_U64));
    int32_t m  = bin(b, LT_IR_BAND, LT_IT_U64, j, kon(b, 3, LT_IT_U64));
    int32_t o2 = bin(b, LT_IR_IMUL, LT_IT_U64, m, kon(b, 4, LT_IT_U64));
    int32_t w  = bin(b, LT_IR_SLOAD, LT_IT_I32, z, o2);

    st[0] = po; st[1] = off; st[2] = w;
    (void)lt_bemit(b, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    b->smem = 16u;
}

static void amd01(void)
{
    vadd(&B);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHNE(A.clen, 0u);
    CHEQX(dwat(&A, A.clen - 4u), 0xBF810000u);
    CHECK(has(&A, 0xFFFFFFFFu, 0x3204250Au));
    CHECK(has(&A, 0xFFFFFFFFu, 0xDC508000u));

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQX(dwat(&A, A.clen - 4u), 0xBFB00000u);
    CHECK(has(&A, 0xFFFFFFFFu, 0xD7006A02u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xDC520000u));
    PASS();
}
TH_REG("amd", 1, "a vector add emits for CDNA3 and RDNA3", amd01)

static void amd02(void)
{
    lt_bini(&B);
    int32_t x = kon(&B, 7, LT_IT_I32);
    int32_t y = kon(&B, 3, LT_IT_I32);
    (void)bin(&B, LT_IR_IADD, LT_IT_I32, x, y);
    int32_t f = kon(&B, 0x40400000, LT_IT_F32);
    (void)bin(&B, LT_IR_FMUL, LT_IT_F32, f, f);

    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQI(A.clen, 48u);
    CHEQX(dwat(&A, 0u),  0x7E100287u);
    CHEQX(dwat(&A, 4u),  0x7E120283u);
    CHEQX(dwat(&A, 8u),  0x68141308u);
    CHEQX(dwat(&A, 12u), 0x7E1002FFu);
    CHEQX(dwat(&A, 16u), 0x40400000u);
    CHEQX(dwat(&A, 20u), 0x0A121108u);
    CHEQX(dwat(&A, 24u), 0x7C901309u);
    CHEQX(dwat(&A, 28u), 0x7E0202FFu);
    CHEQX(dwat(&A, 32u), 0x7FC00000u);
    CHEQX(dwat(&A, 36u), 0xBF800000u);
    CHEQX(dwat(&A, 40u), 0x00120309u);
    CHEQX(dwat(&A, 44u), 0xBF810000u);

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQX(dwat(&A, 8u),  0x4A141308u);
    CHEQX(dwat(&A, 20u), 0x10121108u);
    CHEQX(dwat(&A, 24u), 0x7C301309u);
    CHEQX(dwat(&A, 36u), 0x02120309u);
    CHEQX(dwat(&A, 40u), 0xBFB00000u);
    PASS();
}
TH_REG("amd", 2, "moves, an add and a multiply are the assayed bytes", amd02)

static void amd03(void)
{
    branchy(&B);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFF0000u, 0xBF880000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0x87B06A30u));
    CHECK(has(&A, 0xFFFFFFFFu, 0x89FE6A7Eu));
    CHECK(has(&A, 0xFFFFFFFFu, 0x87FE307Eu));

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFF0000u, 0xBFA50000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0x8C306A30u));
    CHECK(has(&A, 0xFFFFFFFFu, 0x917E6A7Eu));
    CHECK(has(&A, 0xFFFFFFFFu, 0x8C7E307Eu));
    PASS();
}
TH_REG("amd", 3, "a branch parks lanes in a mask and skips on execz", amd03)

static void amd04(void)
{
    shared(&B);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFFFFFFu, 0xBF8A0000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xD81A0000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xD86C0000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xBEFE0180u));
    CHEQI(lt_ahsa(&A, "smem"), LT_OK);
    CHEQ(A.kd[0], 16u);

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFFFFFFu, 0xBFBD0000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xBC7C0000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xD8340000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xD8D80000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xBEFE0080u));
    PASS();
}
TH_REG("amd", 4, "shared memory is LDS and a barrier is s_barrier", amd04)

static void amd05(void)
{
    vadd(&B);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQ(A.nvgpr, 20u);
    CHEQI(lt_ahsa(&A, "vadd"), LT_OK);
    CHEQ(A.kd[0], 0u);
    CHEQ(A.kd[1], 0u);
    CHEQ(A.kd[2], 24u);
    CHNE(A.kd[4], 0u);
    CHEQ(A.kd[5], 0u);
    CHEQ(A.kd[11], 4u);
    CHEQ(A.kd[12] & 0x3Fu, 2u);
    CHEQ((A.kd[12] >> 6) & 0xFu, 12u);
    CHEQX(A.kd[12] & 0xFFFF0000u, 0x00AF0000u);
    CHEQX(A.kd[13], 0x84u);
    CHEQX(A.kd[14], 0x8u);
    CHECK(A.kd[4] > 64u);
    CHEQ((A.kdoff + A.kd[4] - 0x1000u) % 256u, 0u);

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQI(lt_ahsa(&A, "vadd"), LT_OK);
    CHEQ(A.kd[11], 0u);
    CHEQ((A.kd[12] >> 6) & 0xFu, 11u);
    CHEQX(A.kd[12] & 0xFFFF0000u, 0x60AF0000u);
    CHEQX(A.kd[14], 0x408u);
    PASS();
}
TH_REG("amd", 5, "the descriptor asks for what the kernel uses", amd05)

static void amd06(void)
{
    static const lt_gtgt_t tg[2] = { LT_G_GFX942, LT_G_GFX1100 };

    for (int k = 0; k < 2; k++) {
        int kd = 0, fn = 0;

        vadd(&B);
        lt_aini(&A, tg[k]);
        CHEQI(lt_aemit(&A, &B), LT_OK);
        CHEQI(lt_ahsa(&A, "vadd"), LT_OK);
        CHEQI(lt_load(&IMG, A.obj, A.olen), LT_OK);
        CHEQ(IMG.isa, LT_ISA_GCN);
        CHEQ(lt_gtgt(IMG.eflags), tg[k]);
        CHNE(lt_sect(&IMG, ".text"), NULL);
        CHEQ(lt_sect(&IMG, ".text")->size, (uint64_t)A.clen);
        CHNE(lt_sect(&IMG, ".rodata"), NULL);
        CHEQ(lt_sect(&IMG, ".rodata")->off, (uint64_t)A.kdoff);
        CHNE(lt_sect(&IMG, ".note"), NULL);
        for (uint32_t i = 0; i < IMG.nsym; i++) {
            if (strcmp(lt_ynam(&IMG, &IMG.syms[i]), "vadd.kd") == 0) kd = 1;
            if (strcmp(lt_ynam(&IMG, &IMG.syms[i]), "vadd") == 0)    fn = 1;
        }
        CHEQ(kd, 1);
        CHEQ(fn, 1);
        CHEQ(memcmp(A.obj + A.kdoff, A.kd, 64u), 0);
        CHEQ(memcmp(A.obj + lt_sect(&IMG, ".text")->off, A.code, A.clen), 0);
    }
    PASS();
}
TH_REG("amd", 6, "the hsaco loads back through lt_elf", amd06)

static void press(lt_blk_t *b, uint32_t n, lt_itype_t t)
{
    static int32_t v[1024];

    lt_bini(b);
    for (uint32_t k = 0; k < n && k < 1024u; k++) v[k] = kon(b, (int64_t)k, t);
    for (uint32_t k = n; k > 0u && k <= 1024u; k--)
        (void)un(b, LT_IR_MOV, t, v[k - 1u], 0);
}

static void amd07(void)
{
    press(&B, 300u, LT_IT_U32);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQ(A.nvgpr, 256u);
    CHNE(A.nspl, 0u);
    CHNE(A.nspu, 0u);
    CHNE(A.lmem, 0u);
    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHNE(A.nspl, 0u);

    press(&B, 250u, LT_IT_U32);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQ(A.nspl, A.nspu);
    CHEQ(A.lmem, 0u);

    press(&B, 1000u, LT_IT_U32);
    lt_aini(&A, LT_G_GFX942);
    lt_wclr();
    CHEQI(lt_aemit(&A, &B), LT_EFULL);
    CHNE(lt_wn(), 0u);

    lt_bini(&B);
    for (int k = 0; k < 120; k++) (void)kon(&B, k, LT_IT_U64);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQ(A.nvgpr, 10u);
    PASS();
}
TH_REG("amd", 7, "past the register file a value spills, uniform to the scalar side", amd07)

static void exblk(lt_blk_t *b)
{
    lt_bini(b);
    int32_t p = kon(b, 1, LT_IT_PRED);
    (void)lt_bemit(b, LT_IR_PUSHEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    (void)lt_bemit(b, LT_IR_ANDEXEC, LT_IT_PRED, &p, 1u, 0, 0u);
    (void)lt_bemit(b, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void amd08(void)
{
    lt_inst_t in;

    exblk(&B);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQI(A.clen, 24u);
    CHEQI(decat(&in, &A, 4u, LT_G_GFX942), LT_OK);
    CHSTR(in.mnem, "s_mov_b64");
    CHEQI(decat(&in, &A, 12u, LT_G_GFX942), LT_OK);
    CHSTR(in.mnem, "s_and_b64");
    CHEQI(decat(&in, &A, 16u, LT_G_GFX942), LT_OK);
    CHSTR(in.mnem, "s_mov_b64");
    CHEQI(decat(&in, &A, 20u, LT_G_GFX942), LT_OK);
    CHSTR(in.mnem, "s_endpgm");

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQI(decat(&in, &A, 4u, LT_G_GFX1100), LT_OK);
    CHSTR(in.mnem, "s_mov_b32");
    CHEQI(decat(&in, &A, 12u, LT_G_GFX1100), LT_OK);
    CHSTR(in.mnem, "s_and_b32");
    CHEQI(decat(&in, &A, 16u, LT_G_GFX1100), LT_OK);
    CHSTR(in.mnem, "s_mov_b32");
    CHEQI(decat(&in, &A, 20u, LT_G_GFX1100), LT_OK);
    CHSTR(in.mnem, "s_endpgm");
    PASS();
}
TH_REG("amd", 8, "the scalar side decodes through the spec tables", amd08)

static void amd09(void)
{
    exblk(&B);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQX(dwat(&A, 0u),  0x7E100281u);
    CHEQX(dwat(&A, 4u),  0xBE90017Eu);
    CHEQX(dwat(&A, 8u),  0x7D9A1080u);
    CHEQX(dwat(&A, 12u), 0x86FE6A7Eu);
    CHEQX(dwat(&A, 16u), 0xBEFE0110u);

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQX(dwat(&A, 4u),  0xBE90007Eu);
    CHEQX(dwat(&A, 8u),  0x7C9A1080u);
    CHEQX(dwat(&A, 12u), 0x8B7E6A7Eu);
    CHEQX(dwat(&A, 16u), 0xBEFE0010u);
    PASS();
}
TH_REG("amd", 9, "EXEC is saved, narrowed and restored in scalar registers", amd09)

static void amd10(void)
{
    int32_t lb;

    lt_bini(&B);
    lb = lt_bget(&B, "$f", 2u);
    (void)lt_bemit(&B, LT_IR_CALL, LT_IT_NONE, &lb, 1u, 0, 0u);
    (void)lt_bmark(&B, "$f", 2u);
    lt_wclr();
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_NOCALL);

    lt_bini(&B);
    (void)lt_bemit(&B, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_EBAD);

    lt_bini(&B);
    lt_aini(&A, LT_G_GFX1030);
    CHEQI(lt_aemit(&A, &B), LT_EISA);
    PASS();
}
TH_REG("amd", 10, "a call, a stray pop and an unknown target are refused", amd10)

static void amd11(void)
{
    char nm[8];

    lt_bini(&B);
    for (int k = 0; k < 200; k++) {
        (void)snprintf(nm, sizeof nm, "$L%d", k);
        (void)lt_bget(&B, nm, (uint32_t)strlen(nm));
        (void)lt_bmark(&B, nm, (uint32_t)strlen(nm));
    }
    CHEQ(B.nlbl, 200u);
    lt_wclr();
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_EFULL);
    CHEQI(lt_wat(0)->code, LT_W_NOHREG);
    PASS();
}
TH_REG("amd", 11, "more live labels than registers and slots is refused", amd11)

static void amd12(void)
{
    int32_t st[3];
    int     seen = 0;

    lt_bini(&B);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t n  = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LSZ_X);
    st[0] = po; st[1] = kon(&B, 0, LT_IT_U64); st[2] = n;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);

    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFFFFFFu, 0xC0020180u));
    CHECK(has(&A, 0xFFFFFFFFu, 0x8606FF06u));
    CHEQI(lt_ahsa(&A, "k"), LT_OK);
    CHEQ(A.kd[2], 32u);
    for (uint32_t i = 0; i + 19u <= A.olen; i++)
        if (memcmp(A.obj + i, "hidden_group_size_x", 19u) == 0) seen = 1;
    CHEQ(seen, 1);
    PASS();
}
TH_REG("amd", 12, "block sizes come from the hidden kernargs", amd12)

static void amd13(void)
{
    int32_t st[3], a4[4];

    lt_bini(&B);
    int32_t p = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t o = kon(&B, 0, LT_IT_U64);
    a4[0] = lt_bval(&B); a4[1] = p; a4[2] = o; a4[3] = kon(&B, 3, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_ATOMADD, LT_IT_I32, a4, 4u, 0, 0u);
    int32_t l = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LMEM);
    st[0] = l; st[1] = o; st[2] = a4[0];
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    B.lmem = 64u;

    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFFFFFFu, 0xDD090000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xDC700000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xBE8601EDu));
    CHEQI(lt_ahsa(&A, "k"), LT_OK);
    CHEQ(A.kd[1], 64u);
    CHEQ(A.kd[13] & 1u, 1u);

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFFFFFFu, 0xDCD44000u));
    CHECK(has(&A, 0xFFFFFFFFu, 0xDC680000u));
    PASS();
}
TH_REG("amd", 13, "private memory turns every access flat", amd13)

static void amd14(void)
{
    int32_t st[3], a4[4];
    int32_t h, e, r;

    lt_bini(&B);
    int32_t p = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t o = kon(&B, 0, LT_IT_U64);
    h = kon(&B, 0x3C00, LT_IT_F16);
    a4[0] = lt_bval(&B); a4[1] = h; a4[2] = h; a4[3] = h;
    (void)lt_bemit(&B, LT_IR_FMA, LT_IT_F16, a4, 4u, 0, 0u);
    r = bin(&B, LT_IR_FADD, LT_IT_F16, a4[0], h);
    st[0] = p; st[1] = o; st[2] = r;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_B16, st, 3u, 0, 0u);

    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFF0000u, 0xD2060000u));
    CHECK(has(&A, 0xFFFF0000u, 0xD14B0000u));
    CHECK(has(&A, 0xFFFF0000u, 0xD14A0000u));
    CHEQ(A.hb, A.nvgpr - 3u);

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFF0000u, 0xD6480000u));
    CHECK(has(&A, 0xFFFF0000u, 0xD58B0000u));
    CHECK(has(&A, 0xFFFF0000u, 0xD58A0000u));

    lt_bini(&B);
    p = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    o = kon(&B, 0, LT_IT_U64);
    e = kon(&B, 0x3F80, LT_IT_BF16);
    a4[0] = lt_bval(&B); a4[1] = e; a4[2] = e; a4[3] = e;
    (void)lt_bemit(&B, LT_IR_FMA, LT_IT_BF16, a4, 4u, 0, 0u);
    st[0] = p; st[1] = o; st[2] = a4[0];
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_B16, st, 3u, 0, 0u);

    lt_aini(&A, LT_G_GFX942);
    CHNE(lt_aemit(&A, &B), LT_OK);
    PASS();
}
TH_REG("amd", 14, "f16 widens to f32, fma stays native, and bf16 fma refuses", amd14)

static void amd15(void)
{
    int32_t st[3];
    int32_t e, m;

    lt_bini(&B);
    int32_t p = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t o = kon(&B, 0, LT_IT_U64);
    e = kon(&B, 0x3F80, LT_IT_BF16);
    m = bin(&B, LT_IR_FMUL, LT_IT_BF16, e, e);
    st[0] = p; st[1] = o; st[2] = m;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_B16, st, 3u, 0, 0u);

    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFF0000u, 0xD14A0000u) == 0);
    CHECK(has(&A, 0xFE0001FFu, 0x24000090u));
    PASS();
}
TH_REG("amd", 15, "bf16 rounds through integer, never through a convert", amd15)

static uint32_t rmat(const lt_amod_t *a)
{
    for (uint32_t off = 0; off + 4u <= a->clen; off += 4u)
        if ((dwat(a, off) & 0xFFFF0000u) == 0xBF910000u)
            return dwat(a, off) & 0xFFFFu;
    return 0xFFFFFFFFu;
}

static uint32_t srat(const lt_amod_t *a)
{
    for (uint32_t off = 0; off + 8u <= a->clen; off += 4u)
        if (dwat(a, off) == 0xBA001801u) return dwat(a, off + 4u);
    return 0xFFFFFFFFu;
}

static uint32_t nib(const lt_amod_t *a, lt_gtgt_t g)
{
    return (g == LT_G_GFX942) ? srat(a) : rmat(a);
}

static int amdrnd(uint32_t op, lt_itype_t t, int64_t rm, lt_gtgt_t g)
{
    int32_t a[4];
    uint32_t na = (op == (uint32_t)LT_IR_FMA) ? 4u : 3u;

    if (op == (uint32_t)LT_IR_FSQRT) na = 2u;
    lt_bini(&B);
    a[1] = kon(&B, 0x3F800000, t);
    a[2] = kon(&B, 0x40400000, t);
    a[3] = kon(&B, 0x40000000, t);
    a[0] = lt_bval(&B);
    if (lt_bemit(&B, op, t, a, na, rm, 0u) != LT_OK) return 0;
    lt_wclr();
    lt_aini(&A, g);
    return lt_aemit(&A, &B) == LT_OK;
}

static void amd17(void)
{
    static const uint32_t RC[LT_RM_COUNT] = { 0u, 2u, 1u, 3u };
    static const lt_gtgt_t G[2] = { LT_G_GFX942, LT_G_GFX1100 };

    for (uint32_t t = 0; t < 2u; t++)
        for (uint32_t r = 1u; r < (uint32_t)LT_RM_COUNT; r++) {
            CHECK(amdrnd(LT_IR_FMUL, LT_IT_F32, (int64_t)r, G[t]));
            CHEQX(nib(&A, G[t]), RC[r]);

            CHECK(amdrnd(LT_IR_FADD, LT_IT_F64, (int64_t)r, G[t]));
            CHEQX(nib(&A, G[t]), RC[r] << 2);

            CHECK(amdrnd(LT_IR_FADD, LT_IT_F16, (int64_t)r, G[t]));
            CHEQX(nib(&A, G[t]), RC[r] | (RC[r] << 2));
        }
    PASS();
}
TH_REG("amd", 17, "the whole FP_ROUND nibble, single low, double and half high", amd17)

static void amd18(void)
{
    CHECK(amdrnd(LT_IR_FMUL, LT_IT_F32, LT_RM_RNE, LT_G_GFX942));
    CHEQI(srat(&A), 0xFFFFFFFFu);
    CHECK(amdrnd(LT_IR_FMUL, LT_IT_F32, LT_RM_RNE, LT_G_GFX1100));
    CHEQI(rmat(&A), 0xFFFFFFFFu);
    PASS();
}
TH_REG("amd", 18, "nearest-even leaves MODE the descriptor seated alone", amd18)

static void amd19(void)
{
    static const lt_gtgt_t G[2] = { LT_G_GFX942, LT_G_GFX1100 };

    for (uint32_t t = 0; t < 2u; t++) {
        CHECK(!amdrnd(LT_IR_FDIV, LT_IT_F32, LT_RM_RTZ, G[t]));
        CHNE(lt_wat(0), NULL);
        CHEQI(lt_wat(0)->code, LT_W_NORND);

        CHECK(!amdrnd(LT_IR_FSQRT, LT_IT_F32, LT_RM_RTP, G[t]));
        CHNE(lt_wat(0), NULL);
        CHEQI(lt_wat(0)->code, LT_W_NORND);

        CHECK(!amdrnd(LT_IR_FMUL, LT_IT_BF16, LT_RM_RTP, G[t]));
        CHNE(lt_wat(0), NULL);
        CHEQI(lt_wat(0)->code, LT_W_NORND);
    }
    PASS();
}
TH_REG("amd", 19, "the Newton divide, the approximate root and bf16 refuse", amd19)

static void amd20(void)
{
    int32_t a[2];

    lt_bini(&B);
    a[1] = kon(&B, 0x3FD5555555555555ll, LT_IT_F64);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_CVT, LT_IT_F32, a, 2u,
                   LT_CPACK(LT_RM_RTN, LT_IT_F64), 0u), LT_OK);

    lt_wclr();
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQX(srat(&A), 2u);
    PASS();
}
TH_REG("amd", 20, "a convert rounds by the format it lands in, not the one it left", amd20)

static void amd21(void)
{
    uint32_t w32, lo = 0u, hi = 0u;
    int32_t  v;

    lt_bini(&B);
    B.wave = 32u;
    v = kon(&B, 7, LT_IT_U32);
    (void)un(&B, LT_IR_REDADD, LT_IT_U32, v, 0);

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);

    w32 = A.clen;

    lt_bini(&B);
    B.wave = 32u;
    v = kon(&B, 7, LT_IT_U64);
    (void)un(&B, LT_IR_REDADD, LT_IT_U64, v, 0);

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(A.clen > w32 + 32u * 12u);
    for (uint32_t off = 0; off + 4u <= A.clen; off += 4u) {
        if ((dwat(&A, off) & 0xFFFF01FFu) == 0xD7600006u) lo++;
        if ((dwat(&A, off) & 0xFFFF01FFu) == 0xD7600007u) hi++;
    }
    CHEQ(lo, 32u);
    CHEQ(hi, 32u);
    PASS();
}
TH_REG("amd", 21, "a pair folds through two readlanes a lane", amd21)

static void amd22(void)
{
    static const uint32_t OP[6] = {
        LT_IR_REDADD, LT_IR_REDAND, LT_IR_REDOR,
        LT_IR_REDXOR, LT_IR_REDMIN, LT_IR_REDMAX
    };

    for (uint32_t k = 0; k < 6u; k++) {
        uint32_t w32, w64;
        int32_t  v;

        lt_bini(&B);
        B.wave = 64u;
        v = kon(&B, 7, LT_IT_I32);
        (void)un(&B, OP[k], LT_IT_I32, v, 0);
        lt_aini(&A, LT_G_GFX942);
        CHEQI(lt_aemit(&A, &B), LT_OK);
        w64 = A.clen;

        B.wave = 32u;
        lt_aini(&A, LT_G_GFX1100);
        CHEQI(lt_aemit(&A, &B), LT_OK);
        w32 = A.clen;

        CHECK(w64 > w32);
    }
    PASS();
}
TH_REG("amd", 22, "a wave64 fold is twice the ladder a wave32 fold is", amd22)

static void amd23(void)
{
    static const uint16_t W[2] = { LT_W_BADWIDTH, LT_W_NOWIDTH };
    int32_t v;

    for (uint32_t k = 0; k < 2u; k++) {
        lt_bini(&B);
        B.wave = (k == 0u) ? 64u : 0u;
        v = kon(&B, 7, LT_IT_U32);
        (void)un(&B, LT_IR_REDADD, LT_IT_U32, v, 0);

        lt_wclr();
        lt_aini(&A, (k == 0u) ? LT_G_GFX1100 : LT_G_GFX942);
        CHNE(lt_aemit(&A, &B), LT_OK);
        CHNE(lt_wn(), 0u);
        CHNE(lt_wat(0), NULL);
        CHEQI(lt_wat(0)->code, W[k]);
    }
    PASS();
}
TH_REG("amd", 23, "a wave wider than the silicon refuses, and so does silence", amd23)

static void elblk(lt_blk_t *b, uint32_t wv)
{
    lt_bini(b);
    b->wave = wv;
    int32_t p = kon(b, 1, LT_IT_PRED);
    (void)lt_bemit(b, LT_IR_PUSHEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    (void)lt_bemit(b, LT_IR_ANDEXEC, LT_IT_PRED, &p, 1u, 0, 0u);
    (void)lt_bemit(b, LT_IR_ELSEEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    (void)lt_bemit(b, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void amd24(void)
{
    elblk(&B, 64u);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQX(dwat(&A, 16u), 0x89FE7E10u);
    CHEQX(dwat(&A, 20u), 0xBEFE0110u);

    elblk(&B, 32u);
    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQX(dwat(&A, 16u), 0x917E7E10u);
    CHEQX(dwat(&A, 20u), 0xBEFE0010u);

    lt_bini(&B);
    (void)lt_bemit(&B, LT_IR_ELSEEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    lt_wclr();
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_EBAD);
    CHEQI(lt_wat(0)->code, LT_W_BADEXEC);
    PASS();
}
TH_REG("amd", 24, "the else arm is the saved mask and not this one", amd24)

static void amd25(void)
{
    lt_inst_t in;
    int32_t   a[1];

    lt_bini(&B);
    B.wave = 64u;
    a[0] = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_READEXEC, LT_IT_B64, a, 1u, 0, 0u);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQI(decat(&in, &A, 0u, LT_G_GFX942), LT_OK);
    CHSTR(in.mnem, "v_mov_b32_e32");
    CHEQI(in.f[LT_GF_SRC0], 126u);
    CHEQI(decat(&in, &A, 4u, LT_G_GFX942), LT_OK);
    CHSTR(in.mnem, "v_mov_b32_e32");
    CHEQI(in.f[LT_GF_SRC0], 127u);

    lt_bini(&B);
    a[0] = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_READEXEC, LT_IT_B32, a, 1u, 0, 0u);
    lt_wclr();
    lt_aini(&A, LT_G_GFX942);
    CHNE(lt_aemit(&A, &B), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_NOWIDTH);
    PASS();
}
TH_REG("amd", 25, "readexec is the exec register itself, and it needs a width", amd25)

/* ---- Back through the front end ---- */

static lt_img_t   RI;
static lt_gkd_t   RK;

#if defined(__x86_64__) || defined(_M_X64)
static lt_blk_t   RB;
static lt_xmod_t  RX;
static lt_lnch_t  RL;
static lt_vmap_t  RV;
static lt_glow_t  RG;
static uint32_t   RO[64];
static uint32_t   RN[64];
static uint64_t   RA[1];
#endif

static void sumk(lt_blk_t *b, uint32_t n)
{
    int32_t st[3];
    int32_t v[64];
    int32_t acc;

    assert(b != NULL);
    assert(n >= 1u && n <= 64u);

    lt_bini(b);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t iw = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t il = un(b, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    int32_t of = bin(b, LT_IR_IMUL, LT_IT_U64, iw, kon(b, 4, LT_IT_U64));

    for (uint32_t k = 0; k < n; k++)
        v[k] = bin(b, LT_IR_IMUL, LT_IT_U32, kon(b, (int64_t)k + 1, LT_IT_U32),
                   il);
    acc = v[n - 1u];
    for (uint32_t k = n - 1u; k > 0u; k--)
        acc = bin(b, LT_IR_IADD, LT_IT_U32, acc, v[k - 1u]);
    st[0] = po; st[1] = of; st[2] = acc;
    (void)lt_bemit(b, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);
}

#if defined(__x86_64__) || defined(_M_X64)
static int fire(const lt_blk_t *b, uint32_t *out, int ind)
{
    assert(b != NULL && out != NULL);
    assert(LT_MAX_KARG > 0u);

    memset(out, 0, 64u * sizeof out[0]);
    RA[0] = (uint64_t)(uintptr_t)out;
    memset(&RL, 0, sizeof RL);
    RL.lsz[0] = 64u; RL.lsz[1] = 1u; RL.lsz[2] = 1u;
    RL.gsz[0] = 1u;  RL.gsz[1] = 1u; RL.gsz[2] = 1u;
    RL.arg[0] = ind ? (uint64_t)(uintptr_t)RA : (uint64_t)(uintptr_t)out;
    lt_xini(&RX);
    if (lt_xemit(&RX, b) != LT_OK) return 0;
    return lt_xrun(&RX, &RL) == LT_OK;
}
#endif

static void amd26(void)
{
#if !defined(__x86_64__) && !defined(_M_X64)
    SKIP("not an x86-64 host");
#else
    sumk(&B, 40u);
    CHECK(fire(&B, RO, 0));
    CHNE(RO[7], 0u);

    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQ(A.nspl, 0u);
    CHECK(A.nvgpr < B.nval);
    CHEQI(lt_ahsa(&A, "sumk"), LT_OK);

    CHEQI(lt_load(&RI, A.obj, A.olen), LT_OK);
    CHEQI(lt_gkd(&RK, &RI, "sumk"), LT_OK);
    lt_bini(&RB);
    lt_vini(&RV);
    lt_glini(&RG, &RB, &RV, LT_G_GFX942);
    CHEQI(lt_gkern(&RG, A.obj + RK.code, RK.size, &RK), LT_OK);
    printf("  %u values in %u vgprs, back as %u operations\n", B.nval,
           A.nvgpr, RB.nins);

    CHECK(fire(&RB, RN, 1));
    CHEQ(memcmp(RO, RN, sizeof RO), 0);
    PASS();
#endif
}
TH_REG("amd", 26, "the AMD host's own hsaco lowers back and answers the same", amd26)

static char LNM[LT_MAX_ANAME + 1u];

static void amd27(void)
{
    sumk(&B, 40u);
    memset(LNM, 'k', 300u);
    LNM[300] = 0;

    lt_aini(&A, LT_G_GFX1100);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQI(lt_ahsa(&A, LNM), LT_OK);
    CHEQI(lt_load(&RI, A.obj, A.olen), LT_OK);
    CHEQI(lt_gkd(&RK, &RI, LNM), LT_OK);
    CHEQ(RK.size, A.clen);

    memset(LNM, 'k', LT_MAX_ANAME);
    LNM[LT_MAX_ANAME] = 0;
    lt_wclr();
    CHEQI(lt_ahsa(&A, LNM), LT_EFULL);
    CHEQ(lt_wat(0)->code, LT_W_CODEFULL);
    PASS();
}
TH_REG("amd", 27, "a kernel name longer than a msgpack str8 still names the code object", amd27)

static int32_t lnum(lt_blk_t *b, const char *p, uint32_t k)
{
    char nm[12];

    (void)snprintf(nm, sizeof nm, "%s%u", p, k);
    return lt_bget(b, nm, (uint32_t)strlen(nm));
}

static void lmark(lt_blk_t *b, const char *p, uint32_t k)
{
    char nm[12];

    (void)snprintf(nm, sizeof nm, "%s%u", p, k);
    (void)lt_bmark(b, nm, (uint32_t)strlen(nm));
}

static void ladder(lt_blk_t *b, uint32_t n)
{
    int32_t st[3], br[2];

    lt_bini(b);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t iw = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t il = un(b, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    int32_t of = bin(b, LT_IR_IMUL, LT_IT_U64, iw, kon(b, 4, LT_IT_U64));

    for (uint32_t k = 0; k < n; k++) {
        int32_t c = bin(b, LT_IR_CMP, LT_IT_U32, il, kon(b, (int64_t)k * 2, LT_IT_U32));

        b->ins[b->nins - 1u].imm = (int64_t)LT_CM_LT;
        br[0] = c; br[1] = lnum(b, "$s", k);
        (void)lt_bemit(b, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
        st[0] = po; st[1] = of;
        st[2] = bin(b, LT_IR_IMUL, LT_IT_U32, il, kon(b, (int64_t)k + 3, LT_IT_U32));
        (void)lt_bemit(b, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);
        lmark(b, "$s", k);
    }
}

static void amd28(void)
{
    ladder(&B, 40u);
    CHEQ(B.nlbl, 40u);

    for (uint32_t k = 0; k < 2u; k++) {
        lt_aini(&A, k == 0u ? LT_G_GFX942 : LT_G_GFX1100);
        CHEQI(lt_aemit(&A, &B), LT_OK);
        CHEQ(A.nmask, 1u);
        for (uint32_t l = 0; l < B.nlbl; l++) CHEQ(A.lreg[l], 0u);
        CHEQI(lt_ahsa(&A, "ladr"), LT_OK);
    }
    PASS();
}
TH_REG("amd", 28, "forty labels share one mask register when no two are live at once", amd28)

static void nest(lt_blk_t *b, uint32_t n)
{
    int32_t st[3], br[2];

    lt_bini(b);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t iw = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t il = un(b, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    int32_t of = bin(b, LT_IR_IMUL, LT_IT_U64, iw, kon(b, 4, LT_IT_U64));

    for (uint32_t k = 0; k < n; k++) {
        int32_t c = bin(b, LT_IR_CMP, LT_IT_U32, il, kon(b, (int64_t)k, LT_IT_U32));

        b->ins[b->nins - 1u].imm = (int64_t)LT_CM_LT;
        br[0] = c; br[1] = lnum(b, "$n", k);
        (void)lt_bemit(b, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    }
    for (uint32_t k = n; k > 0u; k--) {
        st[0] = po; st[1] = of; st[2] = kon(b, (int64_t)k, LT_IT_U32);
        (void)lt_bemit(b, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);
        lmark(b, "$n", k - 1u);
    }
}

static void amd29(void)
{
    nest(&B, 40u);
    CHEQ(B.nlbl, 40u);

    for (uint32_t k = 0; k < 2u; k++) {
        lt_aini(&A, k == 0u ? LT_G_GFX942 : LT_G_GFX1100);
        CHEQI(lt_aemit(&A, &B), LT_OK);
        CHEQ(A.nmask, 40u);
        CHEQ(A.nmreg, LT_MAX_AMSK - 2u);
        CHEQI(lt_ahsa(&A, "nest"), LT_OK);
    }
    PASS();
}
TH_REG("amd", 29, "forty masks live at once spill past the SGPRs", amd29)

static void glob(lt_blk_t *b)
{
    int32_t st[3];

    lt_bini(b);
    int32_t po = un(b, LT_IR_ARG, LT_IT_U64, kon(b, 0, LT_IT_U32), 0);
    int32_t g  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_GMEM);
    int32_t i  = un(b, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t ad = bin(b, LT_IR_IADD, LT_IT_U64, g, i);
    int32_t v  = bin(b, LT_IR_LOAD, LT_IT_U8, ad, kon(b, 0, LT_IT_U64));
    int32_t of = bin(b, LT_IR_IMUL, LT_IT_U64, i, kon(b, 4, LT_IT_U64));

    st[0] = po; st[1] = of; st[2] = v;
    (void)lt_bemit(b, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    b->gmem = 8u;
    for (uint32_t k = 0; k < 8u; k++) b->gdat[k] = (uint8_t)(k + 1u);
}

static void amd30(void)
{
    glob(&B);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQ(A.gbl, 1u);
    CHEQ(A.gsz, 8u);
    CHEQI(lt_ahsa(&A, "glob"), LT_OK);
    CHEQ(A.kd[2], 16u);
    PASS();
}
TH_REG("amd", 30, "a global segment is a host-filled buffer the kernel reads by base", amd30)

static void amd31(void)
{
    for (uint32_t w = 1u; w <= 32u; w <<= 1) {
        int32_t v, l;

        lt_bini(&B);
        B.wave = w;
        v = kon(&B, 7, LT_IT_U32);
        l = kon(&B, 3, LT_IT_U32);
        (void)un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LANE);
        (void)bin(&B, LT_IR_SHUFFLE, LT_IT_U32, v, l);
        (void)bin(&B, LT_IR_SHFLOWN, LT_IT_U32, v, l);
        (void)un(&B, LT_IR_VANY, LT_IT_U32, v, 0);
        (void)un(&B, LT_IR_READEXEC, LT_IT_U32, LT_V_NONE, 0);
        (void)un(&B, LT_IR_READFRST, LT_IT_U32, v, 0);
        (void)un(&B, LT_IR_REDADD, LT_IT_U32, v, 0);
        (void)un(&B, LT_IR_REDMIN, LT_IT_I64, v, 0);

        lt_wclr();
        lt_aini(&A, LT_G_GFX942);
        CHEQI(lt_aemit(&A, &B), LT_OK);
        CHEQ(lt_wn(), 0u);
        if (w == 32u) CHECK(has(&A, 0xFFFFFFFFu, 0xFFFFFFE0u));
    }
    PASS();
}
TH_REG("amd", 31, "a wave narrower than the silicon runs in sections of its own width", amd31)

static void amd32(void)
{
    static const lt_gtgt_t G[2] = { LT_G_GFX942, LT_G_GFX1100 };
    static const lt_itype_t S[2] = { LT_IT_U64, LT_IT_I64 };
    static const lt_itype_t D[2] = { LT_IT_F32, LT_IT_F64 };

    for (uint32_t t = 0; t < 2u; t++) {
        for (uint32_t s = 0; s < 2u; s++) {
            for (uint32_t d = 0; d < 2u; d++) {
                int32_t v;

                lt_bini(&B);
                v = kon(&B, -3, S[s]);
                (void)un(&B, LT_IR_CVT, D[d], v,
                         LT_CPACK(LT_RM_RNE, S[s]));

                lt_wclr();
                lt_aini(&A, G[t]);
                CHEQI(lt_aemit(&A, &B), LT_OK);
                CHEQ(lt_wn(), 0u);
            }
        }
    }
    PASS();
}
TH_REG("amd", 32, "a 64-bit integer reaches a float, sticky shifted and scaled", amd32)

static void amd33(void)
{
    static const lt_gtgt_t G[2] = { LT_G_GFX942, LT_G_GFX1100 };
    static const lt_itype_t S[3] = { LT_IT_F32, LT_IT_F64, LT_IT_F16 };
    static const lt_itype_t D[2] = { LT_IT_U64, LT_IT_I64 };

    for (uint32_t t = 0; t < 2u; t++) {
        for (uint32_t s = 0; s < 3u; s++) {
            for (uint32_t d = 0; d < 2u; d++) {
                int32_t v;

                lt_bini(&B);
                v = kon(&B, 0x4049, S[s]);
                (void)un(&B, LT_IR_CVT, D[d], v,
                         LT_CPACK(LT_RM_RNE, S[s]));

                lt_wclr();
                lt_aini(&A, G[t]);
                CHEQI(lt_aemit(&A, &B), LT_OK);
                CHEQ(lt_wn(), 0u);
            }
        }
    }
    PASS();
}
TH_REG("amd", 33, "a float reaches a 64-bit integer, split at the word and clamped", amd33)

static void bput(uint32_t op, lt_itype_t t, int32_t d, int32_t p, int32_t q,
                 int64_t im)
{
    int32_t a[3];

    a[0] = d; a[1] = p; a[2] = q;
    (void)lt_bemit(&B, op, t, a, 3u, im, 0u);
}

static void sput(uint32_t op, int32_t v)
{
    (void)lt_bemit(&B, op, LT_IT_NONE, &v, (v == LT_V_NONE) ? 0u : 1u, 0, 0u);
}

static void offk(void)
{
    int32_t st[3], ac, n, p, c, il, one, lp, ou, en;

    lt_bini(&B);
    B.wave = 32u;
    st[0] = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    il  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    st[1] = bin(&B, LT_IR_IMUL, LT_IT_U64, il, kon(&B, 4, LT_IT_U64));
    il  = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    ac  = kon(&B, 100, LT_IT_U32);
    n   = kon(&B, 0, LT_IT_U32);
    one = kon(&B, 1, LT_IT_U32);
    p   = lt_bval(&B);
    c   = lt_bval(&B);
    lp  = lt_bget(&B, "$lp", 3u);
    ou  = lt_bget(&B, "$ou", 3u);
    en  = lt_bget(&B, "$en", 3u);
    bput(LT_IR_BAND, LT_IT_U32, p, il, kon(&B, 3, LT_IT_U32), 0);
    bput(LT_IR_CMP, LT_IT_U32, c, p, n, (int64_t)LT_CM_NE);
    sput(LT_IR_PUSHEXEC, LT_V_NONE);
    sput(LT_IR_ANDEXEC, c);
    sput(LT_IR_BRX, en);
    sput(LT_IR_PUSHEXEC, LT_V_NONE);
    (void)lt_bmark(&B, "$lp", 3u);
    bput(LT_IR_CMP, LT_IT_U32, c, n, il, (int64_t)LT_CM_LT);
    sput(LT_IR_ANDEXEC, c);
    sput(LT_IR_BRX, ou);
    bput(LT_IR_IADD, LT_IT_U32, ac, ac, n, 0);
    bput(LT_IR_IADD, LT_IT_U32, n, n, one, 0);
    sput(LT_IR_BR, lp);
    (void)lt_bmark(&B, "$ou", 3u);
    sput(LT_IR_POPEXEC, LT_V_NONE);
    bput(LT_IR_IADD, LT_IT_U32, ac, ac, kon(&B, 1000, LT_IT_U32), 0);
    (void)lt_bmark(&B, "$en", 3u);
    sput(LT_IR_POPEXEC, LT_V_NONE);
    st[2] = ac;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);
    sput(LT_IR_EXIT, LT_V_NONE);
}

static uint32_t nxz(uint32_t t)
{
    uint32_t w = (t == 0u) ? 0xBF880000u : 0xBFA50000u, n = 0u;

    for (uint32_t off = 0; off + 4u <= A.clen; off += 4u)
        if ((dwat(&A, off) & 0xFFFF0000u) == w) n++;
    return n;
}

static void amd34(void)
{
    for (uint32_t t = 0; t < 2u; t++) {
        offk();
        lt_wclr();
        lt_aini(&A, t == 0u ? LT_G_GFX942 : LT_G_GFX1100);
        CHEQI(lt_aemit(&A, &B), LT_OK);
        CHEQ(lt_wn(), 0u);
        CHEQ(nxz(t), 0u);
        CHEQI(lt_ahsa(&A, "offk"), LT_OK);
    }
    PASS();
}
TH_REG("amd", 34, "a wave with every lane off still runs an exec save on the way", amd34)

static void offn(uint32_t mid, int back)
{
    int32_t p, l;

    lt_bini(&B);
    p = kon(&B, 1, LT_IT_PRED);
    l = lt_bget(&B, "$l", 2u);
    sput(LT_IR_PUSHEXEC, LT_V_NONE);
    if (back) (void)lt_bmark(&B, "$l", 2u);
    sput(LT_IR_ANDEXEC, p);
    sput(LT_IR_BRX, l);
    (void)kon(&B, 2, LT_IT_U32);
    if (mid != (uint32_t)LT_IR_NOP) sput(mid, LT_V_NONE);
    if (!back) (void)lt_bmark(&B, "$l", 2u);
    if (mid != (uint32_t)LT_IR_POPEXEC) sput(LT_IR_POPEXEC, LT_V_NONE);
    sput(LT_IR_EXIT, LT_V_NONE);
    lt_wclr();
    lt_aini(&A, LT_G_GFX942);
}

static void amd35(void)
{
    static const uint32_t BAD[3] = {
        LT_IR_POPEXEC, LT_IR_ALLEXEC, LT_IR_EXIT
    };

    offn(LT_IR_NOP, 0);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQ(nxz(0u), 1u);
    CHEQ(A.xpk, 0u);
    offn(LT_IR_ELSEEXEC, 0);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQ(nxz(0u), 0u);
    CHEQ(A.xpk, 1u);
    for (uint32_t k = 0; k < 3u; k++) {
        offn(BAD[k], 0);
        CHEQI(lt_aemit(&A, &B), LT_EHOLE);
        CHEQI(lt_wat(0)->code, LT_W_NOOP);
    }
    offn(LT_IR_NOP, 1);
    CHEQI(lt_aemit(&A, &B), LT_EHOLE);
    CHEQI(lt_wat(0)->code, LT_W_NOOP);
    PASS();
}
TH_REG("amd", 35, "a lane that is off may not be woken before the wave reaches it", amd35)

static void amd36(void)
{
    for (uint32_t k = 0; k < 2u; k++) {
        int32_t br[2];

        lt_bini(&B);
        br[0] = kon(&B, 1, LT_IT_PRED);
        br[1] = lt_bget(&B, "$e", 2u);
        (void)lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
        if (k != 0u) sput(LT_IR_PUSHEXEC, LT_V_NONE);
        (void)lt_bget(&B, "$m", 2u);
        (void)lt_bmark(&B, "$m", 2u);
        (void)kon(&B, 2, LT_IT_U32);
        if (k != 0u) sput(LT_IR_POPEXEC, LT_V_NONE);
        (void)lt_bmark(&B, "$e", 2u);
        sput(LT_IR_EXIT, LT_V_NONE);

        lt_aini(&A, LT_G_GFX942);
        CHEQI(lt_aemit(&A, &B), LT_OK);
        CHEQ(nxz(0u), 1u - k);
    }
    PASS();
}
TH_REG("amd", 36, "a skip on execz never jumps into a region past its save", amd36)

static void popl(int brk)
{
    int32_t p, l, o, br[2];

    lt_bini(&B);
    p = kon(&B, 1, LT_IT_PRED);
    l = lt_bget(&B, "$l", 2u);
    o = lt_bget(&B, "$o", 2u);
    (void)lt_bmark(&B, "$l", 2u);
    sput(LT_IR_PUSHEXEC, LT_V_NONE);
    sput(LT_IR_ANDEXEC, p);
    sput(LT_IR_BRX, o);
    br[0] = p; br[1] = o;
    if (brk) (void)lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    sput(LT_IR_POPEXEC, LT_V_NONE);
    sput(LT_IR_BR, l);
    sput(LT_IR_PUSHEXEC, LT_V_NONE);
    (void)lt_bmark(&B, "$o", 2u);
    sput(LT_IR_POPEXEC, LT_V_NONE);
    sput(LT_IR_EXIT, LT_V_NONE);
}

static void amd37(void)
{
    static const lt_gtgt_t T[2] = { LT_G_GFX942, LT_G_GFX1100 };

    for (uint32_t k = 0; k < 2u; k++) {
        popl(0);
        lt_wclr();
        lt_aini(&A, T[k]);
        CHEQI(lt_aemit(&A, &B), LT_OK);
        CHEQ(A.xpk, 1u);

        popl(1);
        lt_wclr();
        lt_aini(&A, T[k]);
        CHEQI(lt_aemit(&A, &B), LT_EHOLE);
        CHEQI(lt_wat(0)->code, LT_W_NOOP);
    }
    PASS();
}
TH_REG("amd", 37, "an off lane waits at its label while the loop restores the rest", amd37)

/* Two ways out of a loop meet at $r, and the front end wrote the block that
   leads there from the break after it. */
static void brko(void)
{
    int32_t x, p, q, st[3], br[2], lp, bk, rd;

    lt_bini(&B);
    x  = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    p  = lt_bval(&B);
    q  = lt_bval(&B);
    st[0] = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    st[1] = kon(&B, 0, LT_IT_U64);
    st[2] = x;
    lp = lt_bget(&B, "$l", 2u);
    bk = lt_bget(&B, "$b", 2u);
    rd = lt_bget(&B, "$r", 2u);
    (void)lt_bmark(&B, "$l", 2u);
    bput(LT_IR_CMP, LT_IT_U32, p, x, kon(&B, 9, LT_IT_U32), (int64_t)LT_CM_GT);
    br[0] = p; br[1] = bk;
    (void)lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    bput(LT_IR_IADD, LT_IT_U32, x, x, kon(&B, 1, LT_IT_U32), 0);
    bput(LT_IR_CMP, LT_IT_U32, q, x, kon(&B, 5, LT_IT_U32), (int64_t)LT_CM_LT);
    br[0] = q; br[1] = lp;
    (void)lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    (void)lt_bmark(&B, "$r", 2u);
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);
    sput(LT_IR_EXIT, LT_V_NONE);
    (void)lt_bmark(&B, "$b", 2u);
    sput(LT_IR_BR, rd);
}

static void amd38(void)
{
    const lt_blk_t *o;

    brko();
    CHECK(B.lbl[1].at > B.lbl[2].at);
    o = lt_aord(&B);
    CHECK(o != NULL && o != &B);
    CHECK(o->lbl[0].at < o->lbl[1].at);
    CHECK(o->lbl[1].at < o->lbl[2].at);

    branchy(&B);
    CHECK(lt_aord(&B) == &B);
    PASS();
}
TH_REG("amd", 38, "a block sits below everything that leads to it", amd38)

static void amd39(void)
{
    int32_t x, p, v, br[2], el, en;

    lt_bini(&B);
    B.wave = 32u;
    x  = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    p  = bin(&B, LT_IR_CMP, LT_IT_U32, x, kon(&B, 3, LT_IT_U32));
    v  = lt_bval(&B);
    el = lt_bget(&B, "$e", 2u);
    en = lt_bget(&B, "$n", 2u);
    br[0] = p; br[1] = el;
    (void)lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    sput(LT_IR_BR, en);
    (void)lt_bmark(&B, "$e", 2u);
    br[0] = v; br[1] = kon(&B, 7, LT_IT_U32);
    (void)lt_bemit(&B, LT_IR_MOV, LT_IT_U32, br, 2u, 0, 0u);
    (void)lt_bmark(&B, "$n", 2u);
    (void)un(&B, LT_IR_MOV, LT_IT_U32, v, 0);
    sput(LT_IR_EXIT, LT_V_NONE);

    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHNE(A.vdv[v], 0u);
    PASS();
}
TH_REG("amd", 39, "what the far arm of a branch writes is not the same in every lane", amd39)

static void amd40(void)
{
    int32_t x, y;

    lt_bini(&B);
    x = kon(&B, 0x3FF0000000000000, LT_IT_F64);
    y = kon(&B, (int64_t)0xC008000000000000u, LT_IT_F64);
    bput(LT_IR_FDIV, LT_IT_F64, x, x, y, 0);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQ(A.vtop, 10u);
    /* The first residual goes to scratch, not over the dividend. */
    CHECK(has(&A, 0xFFFFFFFFu, 0xD1CC0008u));

    lt_bini(&B);
    x = kon(&B, 0x3F800000, LT_IT_F32);
    (void)bin(&B, LT_IR_FDIV, LT_IT_F32, x, x);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHEQ(A.vtop, 8u);
    PASS();
}
TH_REG("amd", 40, "a double divide keeps its dividend when the answer goes back over it", amd40)

static void amd41(void)
{
    int32_t st[3], p, h;

    lt_bini(&B);
    p = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    h = bin(&B, LT_IR_LOAD, LT_IT_B16, p, kon(&B, 0, LT_IT_U64));
    st[0] = p;
    st[1] = kon(&B, 4, LT_IT_U64);
    st[2] = un(&B, LT_IR_CVT, LT_IT_F32, h, LT_CPACK(LT_RM_RNE, LT_IT_F16));
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_F32, st, 3u, 0, 0u);
    sput(LT_IR_EXIT, LT_V_NONE);

    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHNE(A.hb, 0u);
    PASS();
}
TH_REG("amd", 41, "a half that only ever widens still gets its scratch", amd41)

static void amd42(void)
{
    lt_bini(&B);
    (void)un(&B, LT_IR_FSIN, LT_IT_F32, kon(&B, 0x501502F9, LT_IT_F32), 0);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHECK(has(&A, 0xFFFF0000u, 0xD2920000u));
    CHECK(!has(&A, 0xFE01FE00u, 0x7E005200u));
    PASS();
}
TH_REG("amd", 42, "a sine is reduced against the bits of two over pi, not by v_sin", amd42)

static void amd43(void)
{
    static int32_t v[300];
    int32_t        d;

    lt_bini(&B);
    B.lmem = 0x1000u;
    for (uint32_t k = 0; k < 300u; k++) v[k] = kon(&B, (int64_t)k, LT_IT_U32);
    d = lt_bval(&B);
    (void)lt_bemit(&B, LT_IR_SREG, LT_IT_U32, &d, 1u, (int64_t)LT_SR_STACK, 0u);
    (void)un(&B, LT_IR_MOV, LT_IT_U32, d, 0);
    for (uint32_t k = 300u; k > 0u; k--)
        (void)un(&B, LT_IR_MOV, LT_IT_U32, v[k - 1u], 0);
    lt_aini(&A, LT_G_GFX942);
    CHEQI(lt_aemit(&A, &B), LT_OK);
    CHNE(A.nspl, 0u);
    CHECK(A.lmem > 0x1000u);
    CHECK(has(&A, 0xFFFFFFFFu, 0x1000u));
    CHECK(!has(&A, 0xFFFFFFFFu, A.lmem));
    PASS();
}
TH_REG("amd", 43, "the stack top a kernel asks for leaves out the slots its own spills took", amd43)
