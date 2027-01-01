/*
 * tgcn.c — AMDGCN decode.
 *
 * (c) 2026 Zane Hambly.
 */

#include <math.h>
#include "tharns.h"
#include "lt_gas.h"
#include "lt_gcn.h"
#include "lt_why.h"
#include "lt_x86.h"

#define SOPP(op, imm) (0xBF800000u | ((uint32_t)(op) << 16) | ((uint32_t)(imm) & 0xFFFFu))

static lt_inst_t I;

static lt_res_t dec(uint32_t w, lt_gtgt_t t)
{
    return lt_gdec(&I, &w, 1u, t);
}

static void gcn01(void)
{
    CHEQ(lt_gtgt(0x41u),   LT_G_GFX1100);
    CHEQ(lt_gtgt(0x054Cu), LT_G_GFX942);
    CHEQ(lt_gtgt(0x33u),   LT_G_GFX1010);
    CHEQ(lt_gtgt(0x34u),   LT_G_GFX1011);
    CHEQ(lt_gtgt(0x35u),   LT_G_GFX1012);
    CHEQ(lt_gtgt(0x42u),   LT_G_GFX1013);
    CHEQ(lt_gtgt(0x36u),   LT_G_GFX1030);
    CHEQ(lt_gtgt(0x00u),   LT_G_UNK);
    PASS();
}
TH_REG("gcn", 1, "machine id out of e_flags", gcn01)

static void gcn02(void)
{
    CHEQI(dec(SOPP(0x01, 0), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_endpgm");
    CHEQX(I.flags & (LT_F_BRANCH | LT_F_EXIT), LT_F_BRANCH | LT_F_EXIT);
    PASS();
}
TH_REG("gcn", 2, "s_endpgm is 0x01 before gfx11", gcn02)

static void gcn03(void)
{
    CHEQI(dec(SOPP(0x30, 0), LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_endpgm");
    CHEQI(dec(SOPP(0x01, 0), LT_G_GFX1030), LT_OK);
    CHSTR(I.mnem, "s_endpgm");
    PASS();
}
TH_REG("gcn", 3, "s_endpgm is 0x30 from gfx11, 0x01 on gfx1030", gcn03)

static void gcn04(void)
{
    CHEQI(dec(SOPP(0x01, 0), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_endpgm");
    CHEQI(dec(SOPP(0x01, 0), LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_setkill");
    CHEQI(dec(SOPP(0x30, 0), LT_G_GFX942), LT_EHOLE);
    PASS();
}
TH_REG("gcn", 4, "SOPP 0x01 is s_endpgm, then s_setkill", gcn04)

static void gcn05(void)
{
    CHEQI(dec(SOPP(0x02, 0xFFFC), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_branch");
    CHEQI(I.simm, -4);
    CHEQI(dec(SOPP(0x02, 0x0010), LT_G_GFX942), LT_OK);
    CHEQI(I.simm, 16);
    PASS();
}
TH_REG("gcn", 5, "branch immediates sign-extend", gcn05)

static void gcn06(void)
{
    CHEQI(dec(SOPP(0x0C, 0x0F70), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_waitcnt");
    CHEQX(I.flags & LT_F_WAIT, LT_F_WAIT);
    CHEQI(I.simm, 0);
    PASS();
}
TH_REG("gcn", 6, "s_waitcnt is not a branch", gcn06)

static void gcn07(void)
{
    CHEQI(dec(SOPP(0x08, 0), LT_G_GFX942), LT_OK);
    CHEQX(I.flags & LT_F_DIVERGE, LT_F_DIVERGE);
    CHEQI(dec(SOPP(0x25, 0), LT_G_GFX1100), LT_OK);
    CHEQX(I.flags & LT_F_DIVERGE, LT_F_DIVERGE);
    PASS();
}
TH_REG("gcn", 7, "execz branches are marked divergent in both eras", gcn07)

static void gcn08(void)
{
    CHEQI(dec(0xF4000000u, LT_G_GFX942), LT_EBAD);
    CHEQI(dec(SOPP(0x7F, 0), LT_G_GFX942), LT_EHOLE);
    CHEQI(dec(SOPP(0x01, 0), LT_G_UNK), LT_EISA);
    PASS();
}
TH_REG("gcn", 8, "malformed, hole and unknown target differ", gcn08)

/* ---- SOP1 ---- */

#define SOP1(op, sdst, src)     (0xBE800000u | ((uint32_t)(sdst) << 16) | ((uint32_t)(op) << 8) | (uint32_t)(src))

static void gcn09(void)
{
    CHEQI(dec(SOP1(0x00, 0, 1), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_mov_b32");
    CHEQI(dec(SOP1(0x03, 0, 1), LT_G_GFX1030), LT_OK);
    CHSTR(I.mnem, "s_mov_b32");
    CHEQI(dec(SOP1(0x00, 0, 1), LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_mov_b32");
    PASS();
}
TH_REG("gcn", 9, "s_mov_b32 across all three numberings", gcn09)

static void gcn10(void)
{
    CHEQI(dec(SOP1(0x04, 0, 1), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_not_b32");
    CHEQI(dec(SOP1(0x04, 0, 1), LT_G_GFX1030), LT_OK);
    CHSTR(I.mnem, "s_mov_b64");
    CHEQI(dec(SOP1(0x04, 0, 1), LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_brev_b32");
    PASS();
}
TH_REG("gcn", 10, "op 0x04 is three different instructions", gcn10)

static void gcn11(void)
{
    CHEQI(dec(SOPP(0x01, 0), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_endpgm");
    CHEQI(dec(SOP1(0x01, 0, 2), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_mov_b64");
    PASS();
}
TH_REG("gcn", 11, "SOPP and SOP1 signatures do not overlap", gcn11)

static void gcn12(void)
{
    CHEQI(dec(SOP1(0x1D, 0, 0), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_setpc_b64");
    CHEQX(I.flags & (LT_F_BRANCH | LT_F_UNCOND), LT_F_BRANCH | LT_F_UNCOND);
    CHEQI(I.simm, 0);
    PASS();
}
TH_REG("gcn", 12, "s_setpc_b64 is an indirect branch, not relative", gcn12)

static void gcn13(void)
{
    CHEQI(dec(SOPP(0x7F, 0), LT_G_GFX942), LT_EHOLE);
    CHEQI(dec(SOPP(0x7F, 0), LT_G_GFX1100), LT_EHOLE);
    CHEQI(dec(SOPP(0x6E, 0), LT_G_GFX1200), LT_EHOLE);
    PASS();
}
TH_REG("gcn", 13, "opcodes unmapped on every target are holes", gcn13)

static void gcn14(void)
{
    CHEQI(dec(0x80000000u | (0x00u << 23), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_add_u32");
    CHEQI(dec(0x80000000u | (0x00u << 23), LT_G_GFX1200), LT_OK);
    CHSTR(I.mnem, "s_add_co_u32");
    PASS();
}
TH_REG("gcn", 14, "RDNA4 renamed the carry ops at the same opcode", gcn14)

static void gcn15(void)
{
    CHEQI(dec(0xB0000000u | (0x02u << 23), LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "s_cmpk_eq_i32");
    CHEQI(dec(0xB0000000u | (0x03u << 23), LT_G_GFX1151), LT_OK);
    CHSTR(I.mnem, "s_cmpk_eq_i32");
    CHEQI(dec(0xB0000000u | (0x03u << 23), LT_G_GFX1200), LT_EHOLE);
    PASS();
}
TH_REG("gcn", 15, "SOPK shifts at gfx1030 and is dropped at gfx1200", gcn15)

static void gcn16(void)
{
    CHNE(lt_gcn_fmtn, 0u);
    for (uint32_t i = 0; i < lt_gcn_fmtn; i++) {
        CHNE(lt_gcn_fmt[i].name, NULL);
        CHNE(lt_gcn_fmt[i].src, NULL);
        CHNE(lt_gcn_fmt[i].src[0], '\0');
    }
    PASS();
}
TH_REG("gcn", 16, "every format records where it came from", gcn16)

/* ---- Vector and memory formats ---- */

static lt_res_t dec2(uint32_t a, uint32_t b, lt_gtgt_t t)
{
    uint32_t w[2];

    w[0] = a; w[1] = b;
    return lt_gdec(&I, w, 2u, t);
}

static lt_res_t dec3(uint32_t a, uint32_t b, uint32_t c, lt_gtgt_t t)
{
    uint32_t w[3];

    w[0] = a; w[1] = b; w[2] = c;
    return lt_gdec(&I, w, 3u, t);
}

static void gcn17(void)
{
    CHEQI(dec(0x020A0E03u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_add_f32_e32");
    CHSTR(I.fmt, "vop2");
    CHEQX(I.f[LT_GF_VDST], 5u);
    CHEQX(I.f[LT_GF_SRC0], 3u);
    CHEQX(I.f[LT_GF_VSRC1], 7u);
    CHEQI(I.len, 1);
    CHECK(lt_ghas(&I, LT_GF_VSRC1));
    CHECK(!lt_ghas(&I, LT_GF_SRC1));
    CHEQI(dec(0x060A0E03u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_add_f32_e32");
    CHEQI(dec(0x020A0E03u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_cndmask_b32_e32");
    PASS();
}
TH_REG("gcn", 17, "VOP2 fields and an opcode that moved at gfx10", gcn17)

static void gcn18(void)
{
    CHEQI(dec(0x7E0A0203u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_mov_b32_e32");
    CHEQX(I.f[LT_GF_VDST], 5u);
    CHEQX(I.f[LT_GF_SRC0], 3u);
    CHEQI(dec(0x7E0A0203u, LT_G_GFX1200), LT_OK);
    CHSTR(I.mnem, "v_mov_b32_e32");
    CHEQI(dec2(0x7E0202FFu, 0x1234u, LT_G_GFX1100), LT_OK);
    CHEQI(I.len, 2);
    CHEQX(I.lit, 0x1234u);
    CHEQI(dec(0x7E0202FFu, LT_G_GFX1100), LT_ETRUNC);
    PASS();
}
TH_REG("gcn", 18, "VOP1 fields, a literal takes a second dword", gcn18)

static void gcn19(void)
{
    CHEQI(dec(0x7D940E03u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_cmp_eq_u32_e32");
    CHSTR(I.fmt, "vopc");
    CHEQX(I.f[LT_GF_SRC0], 3u);
    CHEQX(I.f[LT_GF_VSRC1], 7u);
    CHEQI(dec(0x7C940E03u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_cmp_eq_u32_e32");
    CHEQI(dec(0x7D940E03u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_cmpx_eq_u32_e32");
    PASS();
}
TH_REG("gcn", 19, "VOPC: the same word compares on gfx9 and cmpx on gfx11", gcn19)

static void gcn20(void)
{
    CHEQI(dec2(0xD2850005u, 0x00020F03u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_mul_lo_u32");
    CHSTR(I.fmt, "vop3");
    CHEQI(I.len, 2);
    CHEQX(I.f[LT_GF_VDST], 5u);
    CHEQX(I.f[LT_GF_SRC0], 0x103u);
    CHEQX(I.f[LT_GF_SRC1], 0x107u);
    CHEQX(I.f[LT_GF_ABS], 0u);
    CHEQI(dec2(0xD5690005u, 0x00020F03u, LT_G_GFX1030), LT_OK);
    CHSTR(I.mnem, "v_mul_lo_u32");
    CHEQI(dec2(0xD72C0005u, 0x00020F03u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_mul_lo_u32");
    CHEQI(dec2(0xD2850005u, 0x00020F03u, LT_G_GFX1100), LT_EBAD);
    PASS();
}
TH_REG("gcn", 20, "VOP3 signature and opcode both differ by era", gcn20)

static void gcn21(void)
{
    CHEQI(dec2(0xD6130405u, 0x14260F03u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_fma_f32");
    CHEQX(I.f[LT_GF_ABS], 4u);
    CHEQX(I.f[LT_GF_OMOD], 2u);
    CHEQX(I.f[LT_GF_NEG], 0u);
    CHEQX(I.f[LT_GF_SRC2], 0x109u);
    CHEQI(dec2(0xD1010005u, 0x58020F03u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_add_f32_e64");
    CHEQX(I.f[LT_GF_NEG], 2u);
    CHEQX(I.f[LT_GF_OMOD], 3u);
    CHEQX(I.f[LT_GF_CLAMP], 0u);
    PASS();
}
TH_REG("gcn", 21, "VOP3 modifiers come out of the second dword", gcn21)

static void gcn22(void)
{
    CHEQI(dec2(0xD1190205u, 0x00020F03u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_add_co_u32_e64");
    CHSTR(I.fmt, "vop3b");
    CHEQX(I.f[LT_GF_SDST], 2u);
    CHECK(!lt_ghas(&I, LT_GF_ABS));
    CHEQI(dec2(0xD56D6A00u, 0x040E0501u, LT_G_GFX1030), LT_OK);
    CHSTR(I.mnem, "v_div_scale_f32");
    CHEQX(I.f[LT_GF_SDST], 106u);
    CHEQI(dec2(0xD6FC6A00u, 0x040E0501u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_div_scale_f32");
    CHEQX(I.f[LT_GF_SRC2], 0x103u);
    PASS();
}
TH_REG("gcn", 22, "VOP3B carries a scalar destination where VOP3A has abs", gcn22)

static void gcn23(void)
{
    CHEQI(dec2(0xC0060101u, 0x00000040u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "s_load_dwordx2");
    CHSTR(I.fmt, "smem");
    CHEQX(I.f[LT_GF_SBASE], 1u);
    CHEQX(I.f[LT_GF_SDATA], 4u);
    CHEQX(I.f[LT_GF_IMM], 1u);
    CHEQX(I.f[LT_GF_OFFSET], 0x40u);
    CHEQI(dec2(0xC0020141u, 0x001FFFF0u, LT_G_GFX900), LT_OK);
    CHEQX(I.f[LT_GF_OFFSET], 0x1FFFF0u);
    CHEQI(I.fw[LT_GF_OFFSET], 21);
    CHEQI(dec2(0xF4000141u, 0x0E000010u, LT_G_GFX1030), LT_OK);
    CHSTR(I.mnem, "s_load_dword");
    CHEQX(I.f[LT_GF_SDATA], 5u);
    CHEQX(I.f[LT_GF_OFFSET], 0x10u);
    CHEQX(I.f[LT_GF_SOFFSET], 7u);
    CHEQI(dec2(0xF4040101u, 0xF8000040u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_load_b64");
    CHEQX(I.f[LT_GF_SOFFSET], 0x7Cu);
    CHEQI(dec2(0xF4002101u, 0xF8000040u, LT_G_GFX1200), LT_OK);
    CHSTR(I.mnem, "s_load_b64");
    CHEQI(I.fw[LT_GF_OFFSET], 24);
    CHEQI(dec2(0xF4040101u, 0xF8000040u, LT_G_GFX900), LT_EBAD);
    PASS();
}
TH_REG("gcn", 23, "SMEM: four eras, four layouts, one table", gcn23)

static void gcn24(void)
{
    CHEQI(dec2(0xDC508010u, 0x05060003u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "global_load_dword");
    CHSTR(I.fmt, "global");
    CHEQX(I.f[LT_GF_VDST], 5u);
    CHEQX(I.f[LT_GF_VADDR], 3u);
    CHEQX(I.f[LT_GF_SADDR], 6u);
    CHEQX(I.f[LT_GF_OFFSET], 16u);
    CHEQX(I.f[LT_GF_SEG], 2u);
    CHEQI(dec2(0xDC500008u, 0x05000002u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "flat_load_dword");
    CHSTR(I.fmt, "flat");
    CHEQI(dec2(0xDC521FF0u, 0x057C0002u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "global_load_b32");
    CHEQX(I.f[LT_GF_SADDR], 0x7Cu);
    CHEQX(I.f[LT_GF_OFFSET], 0x1FF0u);
    CHEQI(I.fw[LT_GF_OFFSET], 13);
    CHEQI(dec2(0xDC510004u, 0x05870003u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "scratch_load_b32");
    CHEQX(I.f[LT_GF_SADDR], 7u);
    CHEQX(I.f[LT_GF_SVE], 1u);
    PASS();
}
TH_REG("gcn", 24, "FLAT splits by segment bits that moved at gfx11", gcn24)

static void gcn25(void)
{
    CHEQI(dec3(0xEE050006u, 0x00000005u, 0x00001003u, LT_G_GFX1200), LT_OK);
    CHSTR(I.mnem, "global_load_b32");
    CHEQI(I.len, 3);
    CHEQX(I.f[LT_GF_VDST], 5u);
    CHEQX(I.f[LT_GF_VADDR], 3u);
    CHEQX(I.f[LT_GF_SADDR], 6u);
    CHEQX(I.f[LT_GF_OFFSET], 16u);
    CHEQI(I.fw[LT_GF_OFFSET], 24);
    CHEQI(dec3(0xEE068006u, 0x03800000u, 0x00000003u, LT_G_GFX1200), LT_OK);
    CHSTR(I.mnem, "global_store_b32");
    CHEQX(I.f[LT_GF_VDATA], 7u);
    CHEQI(dec2(0xEE050006u, 0x00000005u, LT_G_GFX1200), LT_ETRUNC);
    CHEQI(dec3(0xC4050007u, 0x40801005u, 0x00000C03u, LT_G_GFX1200), LT_OK);
    CHSTR(I.mnem, "buffer_load_b32");
    CHEQX(I.f[LT_GF_SOFFSET], 7u);
    CHEQX(I.f[LT_GF_SRSRC], 8u);
    CHEQX(I.f[LT_GF_OFFEN], 1u);
    CHEQX(I.f[LT_GF_OFFSET], 12u);
    PASS();
}
TH_REG("gcn", 25, "RDNA4 memory formats are three dwords wide", gcn25)

static void gcn26(void)
{
    CHEQI(dec2(0xD81C0201u, 0x00070503u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "ds_write2_b32");
    CHEQX(I.f[LT_GF_ADDR], 3u);
    CHEQX(I.f[LT_GF_DATA0], 5u);
    CHEQX(I.f[LT_GF_DATA1], 7u);
    CHEQX(I.f[LT_GF_OFFSET0], 1u);
    CHEQX(I.f[LT_GF_OFFSET1], 2u);
    CHEQI(dec2(0xD8D80008u, 0x05000003u, LT_G_GFX1030), LT_OK);
    CHSTR(I.mnem, "ds_read_b32");
    CHEQX(I.f[LT_GF_VDST], 5u);
    CHEQX(I.f[LT_GF_GDS], 0u);
    CHEQI(dec2(0xD8DA0000u, 0x05000003u, LT_G_GFX1030), LT_OK);
    CHEQX(I.f[LT_GF_GDS], 1u);
    CHEQI(dec2(0xD8D80008u, 0x05000003u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "ds_load_b32");
    PASS();
}
TH_REG("gcn", 26, "DS op field shifts one bit at gfx10", gcn26)

static void gcn27(void)
{
    CHEQI(dec2(0xE050100Cu, 0x07020503u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "buffer_load_dword");
    CHSTR(I.fmt, "mubuf");
    CHEQX(I.f[LT_GF_OFFSET], 12u);
    CHEQX(I.f[LT_GF_OFFEN], 1u);
    CHEQX(I.f[LT_GF_IDXEN], 0u);
    CHEQX(I.f[LT_GF_VADDR], 3u);
    CHEQX(I.f[LT_GF_VDATA], 5u);
    CHEQX(I.f[LT_GF_SRSRC], 2u);
    CHEQX(I.f[LT_GF_SOFFSET], 7u);
    CHEQI(dec2(0xE0500000u, 0x07820503u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "buffer_load_b32");
    CHEQX(I.f[LT_GF_IDXEN], 1u);
    CHEQX(I.f[LT_GF_OFFEN], 0u);
    PASS();
}
TH_REG("gcn", 27, "MUBUF moved offen and idxen to the top at gfx11", gcn27)

static void gcn28(void)
{
    CHEQI(dec2(0xBE8000FFu, 0x1234u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "s_mov_b32");
    CHEQI(I.len, 2);
    CHEQX(I.lit, 0x1234u);
    CHEQI(dec2(0xBE8000FFu, 0x1234u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_mov_b32");
    CHEQI(I.len, 2);
    CHSTR(lt_gcn_fnm[LT_GF_VDST], "vdst");
    CHSTR(lt_gcn_fnm[LT_GF_SOFFSET], "soffset");
    CHECK(LT_GF_COUNT <= LT_GF_WORDS * 64u);
    PASS();
}
TH_REG("gcn", 28, "scalar literals and the field name table", gcn28)

/* ---- Lowering ---- */

static lt_blk_t  B;
static lt_vmap_t VM;
static lt_glow_t G;

static lt_gkd_t KD = { 0u, 0u, 0x0008u, 0u, 0x84u, 40u, 0u, 0u };

static uint32_t count(uint32_t op)
{
    uint32_t n = 0;

    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)op) n++;
    return n;
}

static lt_res_t lower(const uint32_t *w, uint32_t ndw, lt_gtgt_t t)
{
    static uint8_t code[256];

    if (ndw * 4u > sizeof code) return LT_EFULL;
    memcpy(code, w, ndw * 4u);
    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&G, &B, &VM, t);
    return lt_gkern(&G, code, ndw * 4u, &KD);
}

static uint32_t AW[LT_MAX_GWORD * 16u];

static uint32_t asmp(const char *const *ln, uint32_t n, lt_gtgt_t t)
{
    uint32_t nd = 0u;

    for (uint32_t k = 0; k < n; k++) {
        uint32_t m = 0u;

        if (nd + LT_MAX_GWORD > (uint32_t)(sizeof AW / 4u)) return 0u;
        if (lt_gasm(AW + nd, &m, ln[k], t) != LT_OK) {
            printf("  asm refused %s\n", ln[k]);
            return 0u;
        }
        nd += m;
    }
    return nd;
}

static lt_res_t lowa(const char *const *ln, uint32_t n, lt_gtgt_t t)
{
    uint32_t nd = asmp(ln, n, t);

    if (nd == 0u) return LT_EISA;
    return lower(AW, nd, t);
}

static void gcn29(void)
{
    lt_lrule_t r;

    CHEQI(dec(0x87FE007Eu, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "s_or_b64");
    CHEQI(lt_glow(&I, LT_G_GFX900, &r), LT_OK);
    CHSTR(r.mod, "exec");
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_POPEXEC);
    CHEQI(dec(0x87820400u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "s_or_b64");
    CHEQI(lt_glow(&I, LT_G_GFX900, &r), LT_OK);
    CHECK(r.mod == NULL);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BOR);
    CHEQI(dec(0x4A080300u, LT_G_GFX1100), LT_OK);
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.ity, LT_IT_U32);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_IADD);
    CHEQI(lt_gcn_lstep[r.step].a[0], LT_LA_FLD + LT_GF_VDST);
    PASS();
}
TH_REG("gcn", 29, "a rule is picked by mnemonic and by writing exec", gcn29)

static void gcn30(void)
{
    static const char *const w[5] = {
        "s_and_saveexec_b64 sdst=0x0 ssrc0=vcc_lo",
        "s_cbranch_execz simm=0x1",
        "v_mov_b32_e32 vdst=0x0 src0=0",
        "s_or_b64 sdst=0x7e ssrc1=s0 ssrc0=exec_lo",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w, 5u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_PUSHEXEC), 1u);
    CHEQI(count(LT_IR_ANDEXEC), 1u);
    CHEQI(count(LT_IR_POPEXEC), 1u);
    CHEQI(count(LT_IR_BRX), 1u);
    CHEQI(count(LT_IR_EXIT), 1u);
    CHEQI(B.nlbl, 1u);
    CHEQI(G.nmask, 0u);
    CHSTR(B.lbl[0].name, "Lc");
    PASS();
}
TH_REG("gcn", 30, "saveexec, execz and the or back lower to the exec class", gcn30)

static void gcn31(void)
{
    static const char *const cvt[2] = {
        "v_movrels_b32_e32 vdst=0x0 src0=v1",
        "s_endpgm simm=0x0"
    };
    static const char *const neg[2] = {
        "v_add_f32_e64 neg=0x2 omod=0x3 src2=s0 src1=v7 src0=v3 clamp=0x0 opsel=0x0 "
            "abs=0x0 vdst=0x5",
        "s_endpgm simm=0x0"
    };
    static const char *const off[2] = {
        "s_cbranch_execz simm=0x10",
        "s_endpgm simm=0x0"
    };
    static const char *const pop[2] = {
        "s_or_b64 sdst=0x7e ssrc1=s0 ssrc0=exec_lo",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(cvt, 2u, LT_G_GFX1100), LT_EHOLE);
    CHEQI(lowa(neg, 2u, LT_G_GFX1100), LT_EHOLE);
    CHEQI(lowa(off, 2u, LT_G_GFX1100), LT_EBAD);
    CHEQI(lowa(pop, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_POPEXEC), 0u);
    PASS();
}
TH_REG("gcn", 31, "uncovered, modified and out of range refuse, and unbalanced is no pop", gcn31)

static void gcn32(void)
{
    static const char *const w[3] = {
        "s_cbranch_execz simm=0x1",
        "s_endpgm simm=0x0",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w, 3u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_BRX), 1u);
    CHEQI(B.nlbl, 1u);
    CHEQI(B.lbl[0].at, (int32_t)B.nins - 1);
    PASS();
}
TH_REG("gcn", 32, "a forward branch lands on the instruction after it", gcn32)

/* ---- A kernel end to end ---- */

static uint8_t  IMG[8192];
static lt_img_t M;

static uint32_t slurp(const char *path)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) return 0u;
    n = fread(IMG, 1u, sizeof IMG, f);
    (void)fclose(f);
    return (uint32_t)n;
}

static void gcn33(void)
{
    lt_gkd_t kd;
    uint32_t n = slurp("tests/kernels/tri_vadd.hsaco");

    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQ(lt_gtgt(M.eflags), LT_G_GFX1100);
    CHEQI(lt_gkd(&kd, &M, "vector_add"), LT_OK);
    CHEQX(kd.code, 0x500u);
    CHEQX(kd.size, 176u);
    CHEQX(kd.kprop, 0x0008u);
    CHEQX(kd.rsrc2, 0x84u);
    CHEQX(kd.kargsz, 40u);
    CHEQI(lt_gkd(&kd, &M, "nothing"), LT_EBAD);
    PASS();
}
TH_REG("gcn", 33, "the kernel descriptor says where the code is", gcn33)

static void vadd(const char *path, lt_gtgt_t want)
{
    static float    a[16], b[16], c[16];
    static uint64_t karg[5];
    static lt_lnch_t LN;

    TH_NEEDHOST();
    lt_gkd_t kd;
    uint32_t n = slurp(path);

    CHNE(n, 0u);
    CHEQI(lt_load(&M, IMG, n), LT_OK);
    CHEQ(lt_gtgt(M.eflags), want);
    CHEQI(lt_gkd(&kd, &M, "vector_add"), LT_OK);

    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&G, &B, &VM, want);
    CHEQI(lt_gkern(&G, IMG + kd.code, kd.size, &kd), LT_OK);
    CHEQI(count(LT_IR_EXIT), 1u);
    CHEQI(count(LT_IR_BAR), 0u);

    CHECK(th_emit(&B));

    for (int k = 0; k < 16; k++) { a[k] = (float)k; b[k] = 0.25f * (float)k; c[k] = -1.0f; }
    karg[0] = (uint64_t)(uintptr_t)a;
    karg[1] = (uint64_t)(uintptr_t)b;
    karg[2] = (uint64_t)(uintptr_t)c;
    karg[3] = 16u;
    karg[4] = 8u;

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)karg;
    LN.lsz[0] = 8u;
    LN.gsz[0] = 2u;

    for (uint32_t g = 0; g < 2u; g++) {
        LN.gid[0] = g;
        CHECK(th_go(&LN));
    }
    for (int k = 0; k < 16; k++) CHEQ(c[k], a[k] + b[k]);
    PASS();
}

static void gcn34(void)
{
    vadd("tests/kernels/tri_vadd.hsaco", LT_G_GFX1100);
}
TH_REG("gcn", 34, "tri_vadd.hsaco for gfx1100 runs on x86 and adds", gcn34)

static void gcn35(void)
{
    vadd("tests/kernels/tri_vadd_942.hsaco", LT_G_GFX942);
}
TH_REG("gcn", 35, "the same kernel for gfx942 runs on x86 and adds", gcn35)

/* ---- The lowering families ---- */

static const lt_bin_t *find(uint32_t op, uint32_t nth)
{
    uint32_t n = 0;

    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)op && n++ == nth) return &B.ins[i];
    return NULL;
}

static void gcn36(void)
{
    static const char *const w32[2] = {
        "s_load_b32 soffset=0x7c offset=0x10 glc=0x0 dlc=0x0 sdata=0x3 sbase=0x0",
        "s_endpgm simm=0x0"
    };
    static const char *const w128[2] = {
        "s_load_b128 soffset=0x7c offset=0x0 glc=0x0 dlc=0x0 sdata=0x4 sbase=0x0",
        "s_endpgm simm=0x0"
    };
    lt_lrule_t r;

    CHEQI(dec2(0xF40000C0u, 0xF8000010u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_load_b32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.ity, LT_IT_B32);
    CHEQI(r.nstep, 1u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_LOAD);

    CHEQI(dec2(0xF4080100u, 0xF8000000u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_load_b128");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.ity, LT_IT_B64);
    CHEQI(r.nstep, 4u);
    CHEQI(lt_gcn_lstep[r.step].a[1], LT_LA_BASE);
    CHEQI(lt_gcn_lstep[r.step + 1u].a[0], LT_LA_FLD + LT_GF_SDATA);
    CHEQI(lt_gcn_lstep[r.step + 3u].a[0], LT_LA_HFLD + LT_GF_SDATA);

    CHEQI(lowa(w32, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_LOAD), 1u);
    CHEQI(lowa(w128, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_LOAD), 2u);
    PASS();
}
TH_REG("gcn", 36, "s_load_b32 is one load, s_load_b128 is two at eight apart", gcn36)

static void gcn37(void)
{
    lt_lrule_t r;

    CHEQI(dec(0x30000282u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_lshlrev_b32_e32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BSHL);
    CHEQI(lt_gcn_lstep[r.step].a[1], LT_LA_FLD + LT_GF_VSRC1);
    CHEQI(lt_gcn_lstep[r.step].a[2], LT_LA_FLD + LT_GF_SRC0);

    CHEQI(dec(0x3402009Fu, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_ashrrev_i32_e32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BSAR);
    CHEQI(lt_gcn_lstep[r.step].a[2], LT_LA_FLD + LT_GF_SRC0);

    CHEQI(dec(0xD73C0000u, LT_G_GFX1100), LT_ETRUNC);
    PASS();
}
TH_REG("gcn", 37, "a rev shift takes its count from src0 and its value from src1", gcn37)

static void gcn38(void)
{
    static const char *const w[4] = {
        "v_cmp_gt_i32_e32 vsrc1=0x0 src0=s3",
        "v_cndmask_b32_e32 vdst=0x2 vsrc1=0x4 src0=v3",
        "s_endpgm simm=0x0",
        "s_endpgm simm=0x0"
    };
    const lt_bin_t *c, *s;

    CHEQI(lowa(w, 4u, LT_G_GFX1100), LT_OK);
    c = find(LT_IR_CMP, 0u);
    s = find(LT_IR_SEL, 0u);
    CHECK(c != NULL && s != NULL);
    CHEQI(c->imm, LT_CM_GT);
    CHEQI(c->ty, LT_IT_I32);
    CHEQI(s->a[3], c->a[0]);
    PASS();
}
TH_REG("gcn", 38, "an e32 compare writes vcc and cndmask reads that same slot", gcn38)

static void gcn39(void)
{
    static const char *const w[5] = {
        "s_and_saveexec_b32 sdst=0x8 ssrc0=vcc_lo",
        "s_cbranch_execz simm=0x1",
        "v_mov_b32_e32 vdst=0x0 src0=0",
        "s_mov_b32 sdst=0x0 ssrc0=exec_lo",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w, 5u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_PUSHEXEC), 1u);
    CHEQI(count(LT_IR_ANDEXEC), 1u);
    CHEQI(count(LT_IR_BRX), 1u);
    CHEQI(count(LT_IR_POPEXEC), 1u);
    CHEQI(G.nmask, 0u);
    PASS();
}
TH_REG("gcn", 39, "the wave32 saveexec narrows exec and exec_lo reads as the mask", gcn39)

static void gcn40(void)
{
    lt_lrule_t r;

    CHEQI(dec(0xD7006A02u, LT_G_GFX1100), LT_ETRUNC);
    CHEQI(dec2(0xD7006A02u, 0x00020004u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_add_co_u32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 3u);
    CHEQI(lt_gcn_lstep[r.step + 1u].op, LT_IR_CMP);
    CHEQI(lt_gcn_lstep[r.step + 1u].mode, LT_CM_LT);
    CHEQI(lt_gcn_lstep[r.step + 1u].a[0], LT_LA_FLD + LT_GF_SDST);

    CHEQI(dec2(0xD5207C03u, 0x01AA0205u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_add_co_ci_u32_e64");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHSTR(r.mod, "nocout");

    CHEQI(dec2(0xD5206A03u, 0x01AA0205u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_add_co_ci_u32_e64");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHECK(r.mod == NULL);
    CHEQI(r.nstep, 6u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_SEL);
    CHEQI(lt_gcn_lstep[r.step].a[3], LT_LA_FLD + LT_GF_SRC2);
    CHEQI(lt_gcn_lstep[r.step + 2u].op, LT_IR_CMP);
    CHEQI(lt_gcn_lstep[r.step + 2u].a[0], LT_LA_FLD + LT_GF_SDST);
    CHEQI(lt_gcn_lstep[r.step + 3u].a[0], LT_LA_FLD + LT_GF_VDST);
    CHEQI(lt_gcn_lstep[r.step + 5u].op, LT_IR_BOR);
    PASS();
}
TH_REG("gcn", 40, "the carry out lowers, and the carry in costs six steps unless it is thrown away", gcn40)

static void gcn41(void)
{
    static const char *const w[4] = {
        "s_delay_alu simm=0x1",
        "s_waitcnt simm=0x0",
        "s_endpgm simm=0x0",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w, 4u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_NOP), 1u);
    CHEQI(count(LT_IR_FENCE), 1u);
    PASS();
}
TH_REG("gcn", 41, "s_delay_alu is a hint and s_waitcnt orders memory", gcn41)

static void gcn42(void)
{
    lt_lrule_t r;

    CHEQI(dec2(0xD4C4007Eu, 0x00020003u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_cmpx_gt_i32_e64");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 3u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_CMP);
    CHEQI(lt_gcn_lstep[r.step + 1u].op, LT_IR_PUSHEXEC);
    CHEQI(lt_gcn_lstep[r.step + 2u].op, LT_IR_ANDEXEC);
    CHEQI(dec2(0xD0D40000u, 0x00020303u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_cmpx_gt_i32_e64");
    CHEQI(lt_glow(&I, LT_G_GFX900, &r), LT_OK);
    CHEQI(r.nstep, 3u);
    CHEQI(lt_gcn_lstep[r.step].a[0], LT_LA_SFLD + LT_GF_VDST);
    CHEQI(lt_gcn_lstep[r.step + 2u].a[0], LT_LA_SFLD + LT_GF_VDST);
    {
        static const char *const w[2] = {
            "v_cmpx_gt_i32_e64 neg=0x0 omod=0x0 src2=s0 src1=v1 src0=v3 clamp=0x0 "
                "opsel=0x0 abs=0x0 vdst=0x7e",
            "s_endpgm simm=0x0"
        };

        CHEQI(lowa(w, 2u, LT_G_GFX900), LT_EHOLE);
    }
    PASS();
}
TH_REG("gcn", 42, "v_cmpx narrows exec, and before gfx1010 it names the sgpr too", gcn42)

static void gcn43(void)
{
    static const uint32_t w[29] = {
        0xF40000C0u, 0xF8000010u, 0xF4080100u, 0xF8000000u,
        0xD6460000u, 0x04010602u, 0xBF89FC07u, 0x7C880003u,
        0xBE88206Au, 0xBFA50011u, 0x3402009Fu, 0xD73C0000u,
        0x00020082u, 0xD7006A02u, 0x00020004u, 0xD5207C03u,
        0x01AA0205u, 0xDC520000u, 0x027C0002u, 0xD7006A00u,
        0x00020006u, 0xD5207C01u, 0x01AA0207u, 0xBF8903F7u,
        0x30040481u, 0xDC6A0000u, 0x007C0200u, 0xBEFE0008u,
        0xBFB00000u
    };
    static uint32_t in[16], out[16];
    static uint64_t karg[3];
    static lt_lnch_t LN;

    TH_NEEDHOST();
    CHEQI(lower(w, 29u, LT_G_GFX1100), LT_OK);
    CHECK(th_emit(&B));

    for (uint32_t k = 0; k < 16u; k++) { in[k] = k + 1u; out[k] = 0xDEADu; }
    karg[0] = (uint64_t)(uintptr_t)in;
    karg[1] = (uint64_t)(uintptr_t)out;
    karg[2] = 12u;

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)karg;
    LN.lsz[0] = 8u;
    LN.gsz[0] = 2u;
    for (uint32_t g = 0; g < 2u; g++) {
        LN.gid[0] = g;
        CHECK(th_go(&LN));
    }
    for (uint32_t k = 0; k < 12u; k++) CHEQ(out[k], 2u * (k + 1u));
    for (uint32_t k = 12u; k < 16u; k++) CHEQ(out[k], 0xDEADu);
    PASS();
}
TH_REG("gcn", 43, "a guarded gfx1100 kernel doubles twelve of sixteen words on x86", gcn43)

static void gcn44(void)
{
    lt_lrule_t r;

    CHEQI(dec2(0xD2080004u, 0x04090700u, LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "v_lshl_add_u64");
    CHEQI(lt_glow(&I, LT_G_GFX942, &r), LT_OK);
    CHSTR(r.mod, "cnt4");
    CHEQI(r.nstep, 2u);
    CHEQI(r.ity, LT_IT_U64);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BSHL);
    CHEQI(lt_gcn_lstep[r.step].a[2], LT_LA_NFLD + LT_GF_SRC1);
    CHEQI(lt_gcn_lstep[r.step + 1u].op, LT_IR_IADD);

    CHEQI(dec2(0xD2080004u, 0x040A0D00u, LT_G_GFX942), LT_OK);
    CHEQI(lt_glow(&I, LT_G_GFX942, &r), LT_OK);
    CHECK(r.mod == NULL);
    CHEQI(r.nstep, 5u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BAND);
    CHEQI(lt_gcn_lstep[r.step].a[2], LT_LA_LIT - 7);
    CHEQI(lt_gcn_lstep[r.step + 1u].op, LT_IR_CMP);
    CHEQI(lt_gcn_lstep[r.step + 1u].a[2], LT_LA_LIT - 5);
    CHEQI(lt_gcn_lstep[r.step + 2u].op, LT_IR_SEL);
    CHEQI(lt_gcn_lstep[r.step + 3u].op, LT_IR_BSHL);
    CHEQI(lt_gcn_lstep[r.step + 4u].op, LT_IR_IADD);
    PASS();
}
TH_REG("gcn", 44, "v_lshl_add_u64 folds a count of four or less and clamps a register", gcn44)

static void gcn45(void)
{
    static const char *const w9[2] = {
        "v_ffbh_u32_e32 vdst=0x1 src0=v0",
        "s_endpgm simm=0x0"
    };
    static const char *const w11[2] = {
        "v_clz_i32_u32_e32 vdst=0x1 src0=v0",
        "s_endpgm simm=0x0"
    };
    lt_lrule_t r;

    CHEQI(dec(0x7E025B00u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_ffbh_u32_e32");
    CHEQI(lt_glow(&I, LT_G_GFX900, &r), LT_OK);
    CHEQI(r.nstep, 4u);
    CHEQI(r.ity, LT_IT_U32);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BCLZ);
    CHEQI(lt_gcn_lstep[r.step + 1u].op, LT_IR_BSHR);
    CHEQI(lt_gcn_lstep[r.step + 1u].a[2], LT_LA_LIT - 5);
    CHEQI(lt_gcn_lstep[r.step + 2u].op, LT_IR_INEG);
    CHEQI(lt_gcn_lstep[r.step + 3u].op, LT_IR_BOR);

    CHEQI(lowa(w9, 2u, LT_G_GFX900), LT_OK);
    CHEQI(count(LT_IR_BCLZ), 1u);
    CHEQI(count(LT_IR_INEG), 1u);
    CHEQI(count(LT_IR_BOR), 1u);

    CHEQI(dec(0x7E027300u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_clz_i32_u32_e32");
    CHEQI(lowa(w11, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_BCLZ), 1u);
    CHEQI(count(LT_IR_BOR), 1u);

    CHEQI(dec(0x7E025D00u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_ffbl_b32_e32");
    CHEQI(lt_glow(&I, LT_G_GFX900, &r), LT_OK);
    CHEQI(r.nstep, 5u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BBREV);
    CHEQI(lt_gcn_lstep[r.step + 1u].op, LT_IR_BCLZ);
    CHEQI(lt_gcn_lstep[r.step + 4u].op, LT_IR_BOR);
    PASS();
}
TH_REG("gcn", 45, "clz answers -1 on zero, and the trailing form reverses into it", gcn45)

static void chain(const uint32_t *w, int sub)
{
    static uint32_t a[32], b[32], c[32];
    static uint64_t karg[3];
    static lt_lnch_t LN;
    static const uint32_t v[8][3] = {
        { 0xFFFFFFFFu, 0xFFFFFFFFu, 0x00000000u },
        { 0x00000001u, 0x00000000u, 0x00000000u },
        { 0x00000005u, 0x00000000u, 0x00000000u },
        { 0x00000007u, 0x00000000u, 0x00000000u },
        { 0xFFFFFFFFu, 0x00000000u, 0x00000004u },
        { 0x00000001u, 0xFFFFFFFFu, 0x00000000u },
        { 0x80000000u, 0x00000000u, 0x00000001u },
        { 0x80000000u, 0xFFFFFFFFu, 0x00000002u }
    };

    TH_NEEDHOST();
    CHEQI(lower(w, 25u, LT_G_GFX900), LT_OK);
    CHECK(th_emit(&B));

    for (uint32_t k = 0; k < 8u; k++)
        for (uint32_t j = 0; j < 3u; j++) {
            a[4u * k + j] = v[k][j];
            b[4u * k + j] = v[(k + 4u) & 7u][j];
            c[4u * k + j] = 0xDEADu;
        }
    karg[0] = (uint64_t)(uintptr_t)a;
    karg[1] = (uint64_t)(uintptr_t)b;
    karg[2] = (uint64_t)(uintptr_t)c;

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)karg;
    LN.lsz[0] = 8u;
    LN.gsz[0] = 1u;
    CHECK(th_go(&LN));

    for (uint32_t k = 0; k < 8u; k++) {
        uint64_t cy = 0;

        for (uint32_t j = 0; j < 3u; j++) {
            uint64_t x = a[4u * k + j], y = b[4u * k + j];
            uint64_t t = sub ? x - y - cy : x + y + cy;

            cy = sub ? (y + cy > x) : (x + y + cy >= 0x100000000ull);
            CHEQ(c[4u * k + j], (uint32_t)t);
        }
    }
    PASS();
}

static void gcn46(void)
{
    static const uint32_t w[25] = {
        0xC0060100u, 0x00000000u, 0xC0060180u, 0x00000008u,
        0xC0060200u, 0x00000010u, 0x24020084u, 0xBF8CC07Fu,
        0xDC548000u, 0x02040001u, 0xDC508008u, 0x0A040001u,
        0xDC548000u, 0x04060001u, 0xDC508008u, 0x0B060001u,
        0xBF8C0F70u, 0x320C0902u, 0x380E0B03u, 0x3810170Au,
        0xDC748000u, 0x00080601u, 0xDC708008u, 0x00080801u,
        0xBF810000u
    };

    chain(w, 0);
}
TH_REG("gcn", 46, "a gfx900 96-bit add carries through two v_addc_co_u32_e32 on x86", gcn46)

static void gcn47(void)
{
    static const uint32_t w[25] = {
        0xC0060100u, 0x00000000u, 0xC0060180u, 0x00000008u,
        0xC0060200u, 0x00000010u, 0x24020084u, 0xBF8CC07Fu,
        0xDC548000u, 0x02040001u, 0xDC508008u, 0x0A040001u,
        0xDC548000u, 0x04060001u, 0xDC508008u, 0x0B060001u,
        0xBF8C0F70u, 0x340C0902u, 0x3A0E0B03u, 0x3A10170Au,
        0xDC748000u, 0x00080601u, 0xDC708008u, 0x00080801u,
        0xBF810000u
    };

    chain(w, 1);
}
TH_REG("gcn", 47, "the same chain borrows through two v_subb_co_u32_e32", gcn47)

static void gcn48(void)
{
    lt_lrule_t r;

    CHEQI(dec2(0xD4490000u, 0x00020501u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_cmp_lt_u32_e64");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.ity, LT_IT_U32);
    CHEQI(r.nstep, 1u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_CMP);
    CHEQI(lt_gcn_lstep[r.step].mode, LT_CM_LT);
    CHEQI(lt_gcn_lstep[r.step].a[0], LT_LA_SFLD + LT_GF_VDST);

    {
        static const char *const w[3] = {
            "v_cmp_lt_u32_e64 neg=0x0 omod=0x0 src2=s0 src1=v2 src0=v1 clamp=0x0 "
                "opsel=0x0 abs=0x0 vdst=0x0",
            "v_cndmask_b32_e64 neg=0x0 omod=0x0 src2=s0 src1=v5 src0=v4 clamp=0x0 "
                "opsel=0x0 abs=0x0 vdst=0x3",
            "s_endpgm simm=0x0"
        };
        const lt_bin_t *p, *q;

        CHEQI(lowa(w, 3u, LT_G_GFX1100), LT_OK);
        CHEQI(count(LT_IR_CMP), 1u);
        CHEQI(count(LT_IR_SEL), 1u);
        p = find(LT_IR_CMP, 0u);
        q = find(LT_IR_SEL, 0u);
        CHECK(p != NULL && q != NULL);
        CHEQI(p->a[0], q->a[3]);
    }

    CHEQI(dec2(0xD449007Eu, 0x00020501u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_cmp_lt_u32_e64");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    {
        static const char *const w[2] = {
            "v_cmp_lt_u32_e64 neg=0x0 omod=0x0 src2=s0 src1=v2 src0=v1 clamp=0x0 "
                "opsel=0x0 abs=0x0 vdst=0x7e",
            "s_endpgm simm=0x0"
        };

        CHEQI(lowa(w, 2u, LT_G_GFX1100), LT_EHOLE);
    }
    PASS();
}
TH_REG("gcn", 48, "a VOP3 compare answers into the sgpr its vdst field names, exec excepted", gcn48)

static void gcn49(void)
{
    static const uint32_t w[16] = {
        0xF4040100u, 0xF8000000u, 0xF4040180u, 0xF8000008u,
        0x30020082u, 0xBF89FC07u, 0xDC520000u, 0x02040001u,
        0xBF8903F7u, 0x7E061102u, 0x7E080903u, 0x7E0C1F04u,
        0x7E0E0F06u, 0xDC6A0000u, 0x00060701u, 0xBFB00000u
    };
    static const float src[8] = {
        2.7f, 7.9f, 0.25f, 100.5f, 1.0f, 63.999f, 0.0f, 4096.5f
    };
    static const uint32_t want[8] = { 2u, 7u, 0u, 100u, 1u, 63u, 0u, 4096u };
    static uint32_t in[8], out[8];
    static uint64_t karg[2];
    static lt_lnch_t LN;
    lt_lrule_t r;

    CHEQI(dec(0x7E061102u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_cvt_i32_f32_e32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.ity, LT_IT_I32);
    CHEQI(r.nstep, 2u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_MOV);
    CHEQI(lt_gcn_lstep[r.step].ty, LT_IT_F32);
    CHEQI(lt_gcn_lstep[r.step + 1u].op, LT_IR_CVT);
    CHEQI(lt_gcn_lstep[r.step + 1u].ty, LT_IT_NONE);

    TH_NEEDHOST();
    CHEQI(lower(w, 16u, LT_G_GFX1100), LT_OK);
    {
        const lt_bin_t *p = find(LT_IR_CVT, 0u);

        CHECK(p != NULL);
        CHEQI(p->ty, LT_IT_I32);
    }
    CHECK(th_emit(&B));

    memcpy(in, src, sizeof in);
    for (uint32_t k = 0; k < 8u; k++) out[k] = 0xDEADu;
    karg[0] = (uint64_t)(uintptr_t)in;
    karg[1] = (uint64_t)(uintptr_t)out;

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)karg;
    LN.lsz[0] = 8u;
    LN.gsz[0] = 1u;
    CHECK(th_go(&LN));
    for (uint32_t k = 0; k < 8u; k++) CHEQ(out[k], want[k]);
    PASS();
}
TH_REG("gcn", 49, "a convert carries a type per step, and f32 to i32 truncates on x86", gcn49)

static void gcn50(void)
{
    lt_lrule_t r;

    CHEQI(dec(0x81030201u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_add_i32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.ity, LT_IT_I32);
    CHEQI(r.nstep, 5u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_IADD);
    CHEQI(lt_gcn_lstep[r.step].a[0], LT_LA_TEMP);
    CHEQI(lt_gcn_lstep[r.step + 1u].op, LT_IR_CMP);
    CHEQI(lt_gcn_lstep[r.step + 1u].a[0], LT_LA_SCC);
    CHEQI(lt_gcn_lstep[r.step + 4u].a[0], LT_LA_FLD + LT_GF_SDST);

    CHEQI(dec(0x84840806u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_lshl_b64");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.ity, LT_IT_B64);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BSHL);
    CHEQI(lt_gcn_lstep[r.step].a[2], LT_LA_NFLD + LT_GF_SSRC1);

    CHEQI(dec(0xB003FFFEu, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_movk_i32");
    {
        static const char *const w[2] = {
            "s_movk_i32 sdst=0x3 simm=0xfffe",
            "s_endpgm simm=0x0"
        };
        int seen = 0;

        CHEQI(lowa(w, 2u, LT_G_GFX1100), LT_OK);
        for (uint32_t k = 0; k < B.nins; k++)
            if (B.ins[k].op == (uint8_t)LT_IR_CONST && B.ins[k].imm == 0xFFFFFFFEll) seen = 1;
        CHECK(seen);
    }

    CHEQI(dec(0x83030201u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_absdiff_i32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 4u);
    CHEQI(lt_gcn_lstep[r.step + 2u].op, LT_IR_IMAX);
    CHEQI(lt_gcn_lstep[r.step + 3u].a[0], LT_LA_SCC);

    CHEQI(dec(0xBFA20001u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_cbranch_scc1");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 1u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BRC);
    CHEQI(lt_gcn_lstep[r.step].a[0], LT_LA_SCC);
    PASS();
}
TH_REG("gcn", 50, "scalar arithmetic lowers and every SCC writer says so", gcn50)

static void gcn51(void)
{
    static const uint32_t w[24] = {
        0xC0060100u, 0x00000000u, 0xC0060180u, 0x00000008u,
        0xC0060200u, 0x00000010u, 0x24020084u, 0xBF8CC07Fu,
        0xDC508000u, 0x02040001u, 0xDC508004u, 0x03040001u,
        0xDC548000u, 0x04060001u, 0xBF8C0F70u, 0x7E100281u,
        0xD1E86A06u, 0x04120702u, 0x00121080u, 0xDC748000u,
        0x00080601u, 0xDC708008u, 0x00080901u, 0xBF810000u
    };
    static const uint32_t xy[4][2] = {
        { 0xFFFFFFFFu, 0xFFFFFFFFu }, { 0x00000003u, 0x00000005u },
        { 0x80000000u, 0x00000002u }, { 0x00010000u, 0x00010000u }
    };
    static const uint64_t z[4] = {
        1ull, 7ull, 0xFFFFFFFFFFFFFFFFull, 0x8000000000000000ull
    };
    static uint32_t a[16], out[16];
    static uint64_t b[8], karg[3];
    static lt_lnch_t LN;
    lt_lrule_t r;

    CHEQI(dec2(0xD1E86A06u, 0x04120702u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_mad_u64_u32");
    CHEQI(lt_glow(&I, LT_G_GFX900, &r), LT_OK);
    CHEQI(r.ity, LT_IT_U64);
    CHEQI(r.nstep, 4u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_IMUL);
    CHEQI(lt_gcn_lstep[r.step].a[1], LT_LA_NFLD + LT_GF_SRC0);
    CHEQI(lt_gcn_lstep[r.step].a[2], LT_LA_NFLD + LT_GF_SRC1);
    CHEQI(lt_gcn_lstep[r.step + 2u].op, LT_IR_CMP);
    CHEQI(lt_gcn_lstep[r.step + 2u].a[0], LT_LA_FLD + LT_GF_SDST);

    TH_NEEDHOST();
    CHEQI(lower(w, 24u, LT_G_GFX900), LT_OK);
    CHECK(th_emit(&B));

    for (uint32_t k = 0; k < 4u; k++) {
        a[4u * k]      = xy[k][0];
        a[4u * k + 1u] = xy[k][1];
        b[2u * k]      = z[k];
    }
    for (uint32_t k = 0; k < 16u; k++) out[k] = 0xDEADu;
    karg[0] = (uint64_t)(uintptr_t)a;
    karg[1] = (uint64_t)(uintptr_t)b;
    karg[2] = (uint64_t)(uintptr_t)out;

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)karg;
    LN.lsz[0] = 4u;
    LN.gsz[0] = 1u;
    CHECK(th_go(&LN));

    for (uint32_t k = 0; k < 4u; k++) {
        uint64_t p = (uint64_t)xy[k][0] * (uint64_t)xy[k][1];
        uint64_t s = p + z[k];

        CHEQ(out[4u * k],      (uint32_t)s);
        CHEQ(out[4u * k + 1u], (uint32_t)(s >> 32));
        CHEQ(out[4u * k + 2u], s < z[k] ? 1u : 0u);
    }
    PASS();
}
TH_REG("gcn", 51, "v_mad_u64_u32 is one 64-bit multiply, an add and the carry it drops out", gcn51)

/* ---- VOPD, the K forms, source modifiers and SCC ---- */

static void run32(const uint32_t *w, uint32_t n, const float *in, float *out)
{
    static uint64_t  karg[2];
    static lt_lnch_t LN;

    CHEQI(lower(w, n, LT_G_GFX1100), LT_OK);
    CHECK(th_emit(&B));

    karg[0] = (uint64_t)(uintptr_t)in;
    karg[1] = (uint64_t)(uintptr_t)out;

    memset(&LN, 0, sizeof LN);
    LN.arg[0] = (uint64_t)(uintptr_t)karg;
    LN.lsz[0] = 16u;
    LN.gsz[0] = 1u;
    CHECK(th_go(&LN));
}

static void gcn52(void)
{
    static const uint32_t w[2] = { 0xCA520702u, 0x04040503u };
    lt_lrule_t r;

    CHEQI(dec2(w[0], w[1], LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_dual_cndmask_b32__v_dual_cndmask_b32");
    CHSTR(I.fmt, "vopd");
    CHEQ(I.len, 2u);
    CHEQ(I.f[LT_GF_VDST], 4u);
    CHEQ(I.f[LT_GF_VDSTY], 2u);
    CHEQ(I.f[LT_GF_SRC0], 0x102u);
    CHEQ(I.f[LT_GF_VSRC1], 3u);
    CHEQ(I.f[LT_GF_SRC1], 0x103u);
    CHEQ(I.f[LT_GF_VSRC1Y], 2u);

    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 4u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_SEL);
    CHEQI(lt_gcn_lstep[r.step + 3u].a[0], LT_LA_FLD + LT_GF_VDSTY);

    CHEQI(dec2(0xCA100080u, 0x00000000u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_dual_mov_b32__v_dual_mov_b32");
    CHEQI(dec2(0xC8040000u, 0x00000000u, LT_G_GFX1030), LT_EBAD);

    CHEQI(dec3(0xCA1000FFu, 0x02000101u, 0x12345678u, LT_G_GFX1100), LT_OK);
    CHEQ(I.len, 3u);
    CHEQX(I.lit, 0x12345678u);
    CHEQI(dec3(0xCA100100u, 0x020000FFu, 0x12345678u, LT_G_GFX1100), LT_OK);
    CHEQ(I.len, 3u);
    CHEQX(I.lit, 0x12345678u);
    PASS();
}
TH_REG("gcn", 52, "a VOPD word names a pair of halves in one nine-bit opcode", gcn52)

static void gcn53(void)
{
    static const uint32_t w[17] = {
        0xF4080100u, 0xF8000000u, 0x30020082u, 0xBF89FC07u,
        0xDC520000u, 0x02040001u, 0xDC520040u, 0x03040001u,
        0xBF8903F7u, 0x7C820702u, 0xCA520702u, 0x04040503u,
        0xDC6A0000u, 0x00060401u, 0xDC6A0040u, 0x00060501u,
        0xBFB00000u
    };
    static int32_t in[32], out[32];

    TH_NEEDHOST();
    for (uint32_t k = 0; k < 16u; k++) {
        in[k]        = (int32_t)k;
        in[k + 16u]  = 15 - (int32_t)k;
        out[k]       = 0x5A;
        out[k + 16u] = 0x5A;
    }
    run32(w, 17u, (const float *)(void *)in, (float *)(void *)out);
    for (int32_t k = 0; k < 16; k++) {
        int32_t a = k, b = 15 - k;

        printf("k=%d in %d %d out %d %d want %d %d\n", k, in[k], in[k+16], out[k], out[k+16], a<b?b:a, a<b?a:b);
        CHEQ(out[k],       a < b ? b : a);
        CHEQ(out[k + 16],  a < b ? a : b);
    }
    PASS();
}
TH_REG("gcn", 53, "both halves of a dual cndmask run on x86 and land in banked registers", gcn53)

static void gcn95(void)
{
    static const uint32_t w[21] = {
        0xF4080100u, 0xF8000000u, 0x30020082u, 0xBF89FC07u,
        0xDC520000u, 0x02040001u, 0xDC520040u, 0x03040001u,
        0xBF8903F7u, 0xBE880080u, 0xDC690004u, 0x00080200u,
        0x7E040303u, 0xDC510004u, 0x04080000u, 0x7E0A0302u,
        0xDC6A0000u, 0x00060401u, 0xDC6A0040u, 0x00060501u,
        0xBFB00000u
    };
    static int32_t in[32], out[32];

    TH_NEEDHOST();
    for (uint32_t k = 0; k < 16u; k++) {
        in[k]        = 100 + (int32_t)k;
        in[k + 16u]  = 7 - (int32_t)k;
        out[k]       = 0x5A;
        out[k + 16u] = 0x5A;
    }
    KD.privsz = 16u;
    run32(w, 21u, (const float *)(void *)in, (float *)(void *)out);
    KD.privsz = 0u;
    CHEQI(count(LT_IR_LSTORE), 1u);
    CHEQI(count(LT_IR_LLOAD), 1u);
    for (int32_t k = 0; k < 16; k++) {
        CHEQ(out[k],      100 + k);
        CHEQ(out[k + 16], 7 - k);
    }
    PASS();
}
TH_REG("gcn", 95, "a word put in scratch comes back to the lane that put it there", gcn95)

static void gcn96(void)
{
    static const uint32_t s9[2]  = { 0xDC704000u, 0x00040000u };
    static const uint32_t l9[2]  = { 0xDC504000u, 0x03040000u };
    static const uint32_t l10[2] = { 0xDC304000u, 0x03040000u };
    static const uint32_t v10[2] = { 0xDC304000u, 0x037D0002u };
    static const uint32_t l11[2] = { 0xDC510000u, 0x03040000u };
    static const uint32_t s12[3] = { 0xED068004u, 0x00020000u, 0x00000000u };
    static const uint32_t l12[3] = { 0xED050004u, 0x00020003u, 0x00000000u };
    static const uint32_t n94[2] = { 0xDC704000u, 0x007F0200u };
    static const uint32_t v94[2] = { 0xDC706000u, 0x007F0201u };

    CHEQI(lower(n94, 2u, LT_G_GFX942), LT_OK);
    CHEQI(count(LT_IR_LSTORE), 1u);
    CHEQI(count(LT_IR_IADD), 0u);
    CHEQI(lower(n94, 2u, LT_G_GFX1030), LT_OK);
    CHEQI(count(LT_IR_LSTORE), 1u);
    CHEQI(count(LT_IR_IADD), 0u);
    CHEQI(lower(v94, 2u, LT_G_GFX942), LT_OK);
    CHEQI(count(LT_IR_LSTORE), 1u);
    CHEQI(count(LT_IR_IADD), 1u);
    CHEQI(lower(s9, 2u, LT_G_GFX90A), LT_OK);
    CHEQI(count(LT_IR_LSTORE), 1u);
    CHEQI(lower(l9, 2u, LT_G_GFX942), LT_OK);
    CHEQI(count(LT_IR_LLOAD), 1u);
    CHEQI(count(LT_IR_IADD), 0u);
    CHEQI(lower(l10, 2u, LT_G_GFX1030), LT_OK);
    CHEQI(count(LT_IR_LLOAD), 1u);
    CHEQI(count(LT_IR_IADD), 0u);
    CHEQI(lower(v10, 2u, LT_G_GFX1030), LT_OK);
    CHEQI(count(LT_IR_LLOAD), 1u);
    CHEQI(count(LT_IR_IADD), 1u);
    CHEQI(lower(l11, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_LLOAD), 1u);
    CHEQI(count(LT_IR_IADD), 0u);
    CHEQI(lower(s12, 3u, LT_G_GFX1200), LT_OK);
    CHEQI(count(LT_IR_LSTORE), 1u);
    CHEQI(count(LT_IR_IADD), 1u);
    CHEQI(lower(l12, 3u, LT_G_GFX1200), LT_OK);
    CHEQI(count(LT_IR_LLOAD), 1u);
    CHEQI(count(LT_IR_IADD), 1u);
    PASS();
}
TH_REG("gcn", 96, "scratch takes its offset from the scalar, the vector, or both when the word says so", gcn96)

static void gcn54(void)
{
    static const uint32_t w[20] = {
        0xF4080100u, 0xF8000000u, 0x30020082u, 0xBF89FC07u,
        0xDC520000u, 0x02040001u, 0xDC520040u, 0x03040001u,
        0xBF8903F7u, 0x7E080303u, 0x58080902u, 0x40400000u,
        0x7E0A0303u, 0x5A0A0B02u, 0x40000000u, 0xDC6A0000u,
        0x00060401u, 0xDC6A0040u, 0x00060501u, 0xBFB00000u
    };
    static float in[32], out[32];

    CHEQI(dec2(0x58080902u, 0x40400000u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_fmamk_f32");
    CHSTR(I.fmt, "vop2k");
    CHEQ(I.len, 2u);
    CHEQX(I.f[LT_GF_LIT], 0x40400000u);
    CHEQI(dec2(0x2E098208u, 0x00000000u, LT_G_GFX900), LT_OK);
    CHSTR(I.mnem, "v_madmk_f32");
    CHEQ(I.len, 2u);

    TH_NEEDHOST();
    for (uint32_t k = 0; k < 16u; k++) {
        in[k]       = (float)k;
        in[k + 16u] = 0.5f * (float)k;
    }
    run32(w, 20u, in, out);
    for (uint32_t k = 0; k < 16u; k++) {
        CHEQ(out[k],       in[k] * 3.0f + in[k + 16u]);
        CHEQ(out[k + 16u], in[k] * in[k + 16u] + 2.0f);
    }
    PASS();
}
TH_REG("gcn", 54, "the K forms are two words and the literal reaches the multiply", gcn54)

static void gcn55(void)
{
    static const uint32_t w[18] = {
        0xF4080100u, 0xF8000000u, 0x30020082u, 0xBF89FC07u,
        0xDC520000u, 0x02040001u, 0xDC520040u, 0x03040001u,
        0xBF8903F7u, 0xD5030004u, 0x40020702u, 0xD5030105u,
        0x00020702u, 0xDC6A0000u, 0x00060401u, 0xDC6A0040u,
        0x00060501u, 0xBFB00000u
    };
    static float in[32], out[32];

    CHEQI(dec2(0xD5030004u, 0x40020702u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_add_f32_e64");
    CHEQ(I.f[LT_GF_NEG], 2u);
    CHEQI(dec2(0xD51B0004u, 0x40020702u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_and_b32_e64");
    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&G, &B, &VM, LT_G_GFX1100);
    CHEQI(lt_gemit(&G, &I, 0u), LT_EHOLE);

    TH_NEEDHOST();
    for (uint32_t k = 0; k < 16u; k++) {
        in[k]       = (float)k - 8.0f;
        in[k + 16u] = 0.5f * (float)k;
    }
    run32(w, 18u, in, out);
    for (uint32_t k = 0; k < 16u; k++) {
        float a = in[k], b = in[k + 16u];

        CHEQ(out[k],       a - b);
        CHEQ(out[k + 16u], (a < 0.0f ? -a : a) + b);
    }
    PASS();
}
TH_REG("gcn", 55, "neg and abs reach a float source, and an integer one still refuses", gcn55)

static void gcn56(void)
{
    static const uint32_t w[17] = {
        0xF4080100u, 0xF8000000u, 0x30020082u, 0xBF89FC07u,
        0xBE8800C1u, 0x80098208u, 0x980A968Bu, 0xBE880081u,
        0x80098208u, 0x980BACA1u, 0x7E04020Au, 0x7E06020Bu,
        0xDC6A0000u, 0x00060201u, 0xDC6A0040u, 0x00060301u,
        0xBFB00000u
    };
    static int32_t out[32];
    lt_lrule_t r;

    CHEQI(dec(0x980A968Bu, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_cselect_b32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_SEL);
    CHEQI(lt_gcn_lstep[r.step].a[3], LT_LA_SCC);

    CHEQI(dec(0x8009C108u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_add_u32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 3u);
    CHEQI(lt_gcn_lstep[r.step + 1u].a[0], LT_LA_SCC);

    CHEQI(dec(0x96098208u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_mul_i32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 1u);

    CHEQI(dec(0xBE880908u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_ctz_i32_b64");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.ity, LT_IT_U64);
    CHEQI(r.nstep, 6u);
    CHEQI(lt_gcn_lstep[r.step + 5u].ty, LT_IT_U32);

    TH_NEEDHOST();
    for (uint32_t k = 0; k < 32u; k++) out[k] = 0x5A;
    run32(w, 17u, (const float *)(void *)out, (float *)(void *)out);
    for (uint32_t k = 0; k < 16u; k++) {
        CHEQ(out[k],       11);
        CHEQ(out[k + 16u], 44);
    }
    PASS();
}
TH_REG("gcn", 56, "a scalar add sets SCC and s_cselect reads it back on x86", gcn56)

static void gcn57(void)
{
    static const uint32_t w[14] = {
        0xF4080100u, 0xF8000000u, 0x30020082u, 0x7E040281u,
        0x7E060280u, 0xBF89FC07u, 0xDCD64000u, 0x04040203u,
        0xDCF60000u, 0x00060201u, 0xBF8903F7u, 0xDC6A0040u,
        0x00060401u, 0xBFB00000u
    };
    static int32_t in[32], out[32];
    lt_lrule_t r;

    CHEQI(dec2(0xDCD64000u, 0x04040203u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "global_atomic_add_u32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHSTR(r.mod, "aret");
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_ATOMADD);
    CHEQI(lt_gcn_lstep[r.step].a[0], LT_LA_FLD + LT_GF_VDST);

    CHEQI(dec2(0xDCF60000u, 0x00060201u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "global_atomic_or_b32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHECK(r.mod == NULL || r.mod[0] == '\0');
    CHEQI(lt_gcn_lstep[r.step].a[0], LT_LA_TEMP);

    TH_NEEDHOST();
    for (uint32_t k = 0; k < 32u; k++) { in[k] = 0; out[k] = 8; }
    run32(w, 14u, (const float *)(void *)in, (float *)(void *)out);
    CHEQ(in[0], 16);
    for (uint32_t k = 0; k < 16u; k++) {
        CHEQ(out[k],       9);
        CHEQ(out[k + 16u], (int32_t)k);
    }
    PASS();
}
TH_REG("gcn", 57, "an atomic returns the value it found, and drops it when the encoding says not to", gcn57)

static void gcn58(void)
{
    static const struct { uint32_t tgt; uint32_t kprop; uint32_t want; } C[8] = {
        { LT_G_GFX900,  0x0009u, 64u }, { LT_G_GFX942,  0x0008u, 64u },
        { LT_G_GFX900,  0x0409u, 64u }, { LT_G_GFX1030, 0x0409u, 32u },
        { LT_G_GFX1100, 0x0408u, 32u }, { LT_G_GFX1100, 0x0008u, 64u },
        { LT_G_GFX1010, 0x0409u, 32u }, { LT_G_GFX1013, 0x0009u, 64u }
    };
    lt_gkd_t kd;

    for (uint32_t k = 0; k < 8u; k++) {
        memset(&kd, 0, sizeof kd);
        kd.kprop = C[k].kprop;
        kd.rsrc2 = 8u << 1;
        lt_bini(&B);
        lt_vini(&VM);
        lt_glini(&G, &B, &VM, (lt_gtgt_t)C[k].tgt);
        CHEQI(lt_gpre(&G, &kd), LT_OK);
        CHEQ(B.wave, C[k].want);
    }
    PASS();
}
TH_REG("gcn", 58, "the wave is 64 before gfx1010 and the descriptor's bit 10 after", gcn58)

static void gcn59(void)
{
    static const char *const w32[4] = {
        "s_and_saveexec_b32 sdst=0x0 ssrc0=vcc_lo",
        "s_and_not1_saveexec_b32 sdst=0x0 ssrc0=s0",
        "s_or_b32 sdst=0x7e ssrc1=s0 ssrc0=exec_lo",
        "s_endpgm simm=0x0"
    };
    static const char *const w64[4] = {
        "s_and_saveexec_b64 sdst=0x0 ssrc0=vcc_lo",
        "s_andn2_saveexec_b64 sdst=0x0 ssrc0=s0",
        "s_or_b64 sdst=0x7e ssrc1=s0 ssrc0=exec_lo",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w32, 4u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_PUSHEXEC), 1u);
    CHEQI(count(LT_IR_ANDEXEC), 1u);
    CHEQI(count(LT_IR_ELSEEXEC), 1u);
    CHEQI(count(LT_IR_POPEXEC), 1u);
    CHEQI(count(LT_IR_BNOT), 1u);
    CHEQI(G.nmask, 0u);

    CHEQI(lowa(w64, 4u, LT_G_GFX900), LT_OK);
    CHEQI(count(LT_IR_ELSEEXEC), 1u);
    CHEQI(count(LT_IR_BNOT), 1u);
    CHEQI(G.nmask, 0u);

    for (uint32_t i = 0; i + 1u < B.nins; i++) {
        if (B.ins[i].op != (uint8_t)LT_IR_ELSEEXEC) continue;
        CHEQI(B.ins[i + 1u].op, LT_IR_BNOT);
        for (uint32_t j = i + 2u; j < B.nins; j++) {
            if (B.ins[j].op != (uint8_t)LT_IR_CMP) continue;
            CHEQI(B.ins[j].a[1], B.ins[i + 1u].a[0]);
            break;
        }
    }
    PASS();
}
TH_REG("gcn", 59, "the else half of saveexec is one exec operation and reads no register", gcn59)

static void gcn60(void)
{
    static const char *const w[2] = {
        "s_and_not1_saveexec_b32 sdst=0x0 ssrc0=s1",
        "s_endpgm simm=0x0"
    };

    lt_wclr();
    CHEQI(lowa(w, 2u, LT_G_GFX1100), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQI(count(LT_IR_ELSEEXEC), 0u);
    CHEQI(count(LT_IR_PUSHEXEC), 0u);
    PASS();
}
TH_REG("gcn", 60, "an else with nothing pushed is worked out from the masks", gcn60)

static int64_t konv(int32_t v)
{
    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)LT_IR_CONST && B.ins[i].a[0] == v)
            return B.ins[i].imm;
    return -1;
}

static void gcn61(void)
{
    static const char *const w[5] = {
        "v_mbcnt_lo_u32_b32 neg=0x0 omod=0x0 src2=s0 src1=0 src0=exec_lo clamp=0x0 "
            "opsel=0x0 abs=0x0 vdst=0x0",
        "v_mbcnt_hi_u32_b32 neg=0x0 omod=0x0 src2=s0 src1=v0 src0=exec_hi clamp=0x0 "
            "opsel=0x0 abs=0x0 vdst=0x0",
        "v_readlane_b32 neg=0x0 omod=0x0 src2=s0 src1=s1 src0=v0 clamp=0x0 opsel=0x0 "
            "abs=0x0 vdst=0x0",
        "s_endpgm simm=0x0",
        "s_endpgm simm=0x0"
    };
    uint32_t n = 0u;
    const lt_bin_t *k;

    CHEQI(lowa(w, 5u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_READEXEC), 2u);
    CHEQI(count(LT_IR_BPOPC), 2u);
    CHEQI(count(LT_IR_READLANE), 1u);
    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)LT_IR_SREG
            && B.ins[i].imm == (int64_t)LT_SR_LANE) n++;
    CHEQ(n, 2u);

    k = find(LT_IR_ISUB, 0u);
    CHECK(k != NULL);
    CHEQI(konv(k->a[2]), 1);
    CHEQI(k->ty, LT_IT_U64);

    k = find(LT_IR_BPOPC, 0u);
    CHECK(k != NULL);
    CHEQI(k->ty, LT_IT_U32);
    CHEQI(k[-1].op, LT_IR_BAND);
    k = find(LT_IR_BPOPC, 1u);
    CHECK(k != NULL);
    CHEQI(k->ty, LT_IT_U32);
    CHEQI(k[-1].op, LT_IR_BSHR);
    CHEQI(konv(k[-1].a[2]), 32);
    CHEQI(k[-1].ty, LT_IT_U64);
    PASS();
}
TH_REG("gcn", 61, "mbcnt counts the lanes below this one out of the real mask", gcn61)

static void gcn62(void)
{
    lt_lrule_t r;

    CHEQI(dec2(0xD71F0000u, 0x0001007Eu, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_mbcnt_lo_u32_b32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHSTR(r.mod, "xsrc");
    CHEQI(r.nstep, 6u);

    CHEQI(dec2(0xD7200000u, 0x0002007Fu, LT_G_GFX1100), LT_OK);
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 7u);

    CHEQI(dec2(0xD71F0000u, 0x00010001u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "v_mbcnt_lo_u32_b32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 0u);
    CHSTR(lt_wname((uint16_t)r.why), "maskgap");
    PASS();
}
TH_REG("gcn", 62, "mbcnt takes the mask off exec and refuses a scalar register", gcn62)

static void gcn63(void)
{
    static const char *const dea[2] = {
        "s_sendmsg simm=0x3",
        "s_endpgm simm=0x0"
    };
    static const char *const irq[2] = {
        "s_sendmsg simm=0x1",
        "s_endpgm simm=0x0"
    };
    lt_lrule_t r;

    CHNE(asmp(dea, 2u, LT_G_GFX1100), 0u);
    CHEQI(dec(AW[0], LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_sendmsg");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 1u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_NOP);
    CHEQI(lowa(dea, 2u, LT_G_GFX1100), LT_OK);

    CHNE(asmp(irq, 2u, LT_G_GFX1100), 0u);
    CHEQI(dec(AW[0], LT_G_GFX1100), LT_OK);
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 0u);
    CHSTR(lt_wname(r.why), "fieldval");
    lt_wclr();
    CHEQI(lowa(irq, 2u, LT_G_GFX1100), LT_EHOLE);
    CHSTR(lt_wname(lt_wat(0)->code), "fieldval");

    CHNE(asmp(dea, 2u, LT_G_GFX1030), 0u);
    CHEQI(dec(AW[0], LT_G_GFX1030), LT_OK);
    CHSTR(I.mnem, "s_sendmsg");
    CHEQI(lt_glow(&I, LT_G_GFX1030, &r), LT_OK);
    CHEQI(r.nstep, 0u);
    CHSTR(lt_wname(r.why), "fieldval");
    PASS();
}
TH_REG("gcn", 63, "a rule reads the message out of SIMM16, and 3 is not the same message before gfx1100", gcn63)

static void gcn64(void)
{
    static const char *const w[3] = {
        "s_barrier_signal sdst=0x0 ssrc0=-1",
        "s_barrier_wait simm=0xffff",
        "s_endpgm simm=0x0"
    };
    lt_lrule_t r;

    CHNE(asmp(w, 3u, LT_G_GFX1200), 0u);
    CHEQI(dec(AW[0], LT_G_GFX1200), LT_OK);
    CHSTR(I.mnem, "s_barrier_signal");
    CHEQI(lt_glow(&I, LT_G_GFX1200, &r), LT_OK);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_NOP);

    CHEQI(dec(AW[1], LT_G_GFX1200), LT_OK);
    CHSTR(I.mnem, "s_barrier_wait");
    CHEQI(lt_glow(&I, LT_G_GFX1200, &r), LT_OK);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BAR);

    CHEQI(lowa(w, 3u, LT_G_GFX1200), LT_OK);
    CHEQI(count(LT_IR_BAR), 1u);

    CHEQI(dec(0xBE804E7Du, LT_G_GFX1200), LT_OK);
    CHEQI(lt_glow(&I, LT_G_GFX1200, &r), LT_OK);
    CHEQI(r.nstep, 0u);
    CHSTR(lt_wname(r.why), "fieldval");
    CHEQI(dec(0xBF940001u, LT_G_GFX1200), LT_OK);
    CHEQI(lt_glow(&I, LT_G_GFX1200, &r), LT_OK);
    CHEQI(r.nstep, 0u);
    CHSTR(lt_wname(r.why), "fieldval");
    PASS();
}
TH_REG("gcn", 64, "the split barrier is one bar at the wait and a named barrier is not", gcn64)

static void gcn65(void)
{
    static const char *const w[2] = {
        "s_load_b96 soffset=0x7c offset=0x10 th=0x0 scope=0x0 sdata=0x4 sbase=0x0",
        "s_endpgm simm=0x0"
    };
    uint32_t nld = 0u, nmv = 0u;
    int32_t  s6;

    CHNE(asmp(w, 2u, LT_G_GFX1200), 0u);
    CHEQI(dec2(AW[0], AW[1], LT_G_GFX1200), LT_OK);
    CHSTR(I.mnem, "s_load_b96");
    CHEQI(lowa(w, 2u, LT_G_GFX1200), LT_OK);
    s6 = lt_vget(&VM, &B, "s6", 2u);
    for (uint32_t i = 0; i < B.nins; i++) {
        if (B.ins[i].op == (uint8_t)LT_IR_LOAD) nld++;
        if (B.ins[i].op != (uint8_t)LT_IR_LOAD || B.ins[i].ty != LT_IT_B32)
            continue;
        CHEQI(B.ins[i].a[0], s6);
    }
    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)LT_IR_MOV
            && (B.ins[i].a[0] == lt_vget(&VM, &B, "s4", 2u)
                || B.ins[i].a[0] == lt_vget(&VM, &B, "s5", 2u))) nmv++;
    CHEQI(nld, 2u);
    CHEQI(nmv, 2u);
    PASS();
}
TH_REG("gcn", 65, "a 96-bit scalar load is a pair and a single, and the single is two registers up", gcn65)

static void gcn66(void)
{
    static const char *const w[4] = {
        "s_and_saveexec_b32 sdst=0x0 ssrc0=vcc_lo",
        "s_xor_b32 sdst=0x7e ssrc1=s0 ssrc0=exec_lo",
        "s_or_b32 sdst=0x7e ssrc1=s0 ssrc0=exec_lo",
        "s_endpgm simm=0x0"
    };
    lt_lrule_t r;

    CHNE(asmp(w, 4u, LT_G_GFX1100), 0u);
    CHEQI(dec(AW[1], LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_xor_b32");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHSTR(r.mod, "exec");
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_ELSEEXEC);

    CHEQI(lowa(w, 4u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_ELSEEXEC), 1u);
    CHEQI(count(LT_IR_POPEXEC), 1u);
    CHEQI(G.nmask, 0u);
    PASS();
}
TH_REG("gcn", 66, "an xor into exec is the else half, the way andn2_saveexec is", gcn66)

static void gcn67(void)
{
    static const char *const w[2] = {
        "s_load_b128 soffset=0x7c offset=0x0 th=0x0 scope=0x0 sdata=0x0 sbase=0x0",
        "s_endpgm simm=0x0"
    };
    int32_t  base = LT_V_NONE;
    uint32_t nld = 0u, first = 0u;

    CHNE(asmp(w, 2u, LT_G_GFX1200), 0u);
    CHEQI(dec2(AW[0], AW[1], LT_G_GFX1200), LT_OK);
    CHSTR(I.mnem, "s_load_b128");
    CHEQI(lowa(w, 2u, LT_G_GFX1200), LT_OK);
    for (uint32_t i = 0; i < B.nins; i++) {
        if (B.ins[i].op != (uint8_t)LT_IR_LOAD) continue;
        if (nld++ == 0u) { base = B.ins[i].a[1]; first = i; }
        else CHEQI(B.ins[i].a[1], base);
    }
    CHEQI(nld, 2u);
    CHECK(base != LT_V_NONE);
    for (uint32_t i = first; i < B.nins; i++)
        if (B.ins[i].na > 0u
            && (lt_ir_ops[B.ins[i].op].flags & LT_IF_SINK) == 0u)
            CHECK(B.ins[i].a[0] != base);
    PASS();
}
TH_REG("gcn", 67, "a wide scalar load takes its address before it overwrites it", gcn67)

static void gcn68(void)
{
    static const char *const w11[2] = {
        "global_load_b128 vdst=0x4 sve=0x0 saddr=0x7c vdata=0x0 vaddr=0x0 seg=0x2 slc=0x0 "
            "glc=0x0 dlc=0x0 offset=0x0",
        "s_endpgm simm=0x0"
    };
    static const char *const w9[2] = {
        "global_load_dwordx4 vdst=0x4 saddr=0x7f vdata=0x0 vaddr=0x0 slc=0x0 glc=0x0 "
            "seg=0x2 offset=0x0",
        "s_endpgm simm=0x0"
    };
    lt_lrule_t r;

    CHEQI(dec2(0xDC5E0000u, 0x047C0000u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "global_load_b128");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.ity, LT_IT_B64);
    CHEQI(r.nstep, 3u);
    CHEQI(lt_gcn_lstep[r.step].a[0], LT_LA_FLD + LT_GF_VDST);
    CHEQI(lt_gcn_lstep[r.step + 2u].a[0], LT_LA_HFLD + LT_GF_VDST);

    CHEQI(dec2(0xDC760000u, 0x007C0400u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "global_store_b128");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 3u);
    CHEQI(lt_gcn_lstep[r.step + 2u].a[2], LT_LA_HFLD + LT_GF_VDATA);

    CHEQI(lowa(w11, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_LOAD), 2u);
    CHEQI(lowa(w9, 2u, LT_G_GFX900), LT_OK);
    CHEQI(count(LT_IR_LOAD), 2u);
    PASS();
}
TH_REG("gcn", 68, "a 128-bit global access is two 64-bit ones eight apart", gcn68)
static void gcn69(void)
{
    lt_lrule_t r;

    CHEQI(dec(0xBEFE01C1u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_mov_b64");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHSTR(r.mod, "xall");
    CHEQI(r.nstep, 1u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_ALLEXEC);
    CHEQI(dec(0xBEFE0104u, LT_G_GFX1100), LT_OK);
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHSTR(r.mod, "exec");
    CHEQI(r.nstep, 0u);
    CHSTR(lt_wname((uint16_t)r.why), "maskgap");
    PASS();
}
TH_REG("gcn", 69, "exec from all ones is allexec, from a register the rule alone cannot say", gcn69)

static void gcn70(void)
{
    lt_lrule_t r;

    CHEQI(dec(0xBFA30004u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_cbranch_vccz");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(r.nstep, 3u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_VANY);
    CHEQI(lt_gcn_lstep[r.step + 2u].op, LT_IR_BRCU);
    CHEQI(dec(0xBFA20004u, LT_G_GFX1100), LT_OK);
    CHSTR(I.mnem, "s_cbranch_scc1");
    CHEQI(lt_glow(&I, LT_G_GFX1100, &r), LT_OK);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_BRC);
    PASS();
}
TH_REG("gcn", 70, "vccz is a fold of the wave so its branch is uniform, scc is not", gcn70)

static void gcn71(void)
{
    static const char *const w[4] = {
        "s_mov_b64 sdst=0x4 ssrc0=exec_lo",
        "s_mov_b64 sdst=0x7e ssrc0=-1",
        "s_mov_b64 sdst=0x7e ssrc0=s4",
        "s_endpgm simm=0x0"
    };

    lt_wclr();
    CHEQI(lowa(w, 4u, LT_G_GFX1100), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQI(count(LT_IR_ALLEXEC), 2u);
    CHEQI(count(LT_IR_ANDEXEC), 1u);
    CHEQI(count(LT_IR_POPEXEC), 0u);
    CHEQI(G.ndep, 0u);
    PASS();
}
TH_REG("gcn", 71, "a mask saved with the wave whole restores without the stack", gcn71)

static void gcn72(void)
{
    static const char *const w[4] = {
        "s_and_b64 sdst=0x7e ssrc1=vcc_lo ssrc0=exec_lo",
        "s_mov_b64 sdst=0x4 ssrc0=exec_lo",
        "s_mov_b64 sdst=0x7e ssrc0=s4",
        "s_endpgm simm=0x0"
    };

    lt_wclr();
    CHEQI(lowa(w, 4u, LT_G_GFX1100), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQI(count(LT_IR_POPEXEC), 0u);
    PASS();
}
TH_REG("gcn", 72, "a mask saved inside a narrowed region restores by its value", gcn72)

static void gcn73(void)
{
    static const char *const w[3] = {
        "s_and_saveexec_b64 sdst=0x4 ssrc0=s8",
        "s_mov_b64 sdst=0x7e ssrc0=s4",
        "s_endpgm simm=0x0"
    };

    lt_wclr();
    CHEQI(lowa(w, 3u, LT_G_GFX1100), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQI(count(LT_IR_PUSHEXEC), 1u);
    CHEQI(count(LT_IR_POPEXEC), 1u);
    CHEQI(count(LT_IR_ALLEXEC), 0u);
    CHEQI(G.ndep, 0u);
    CHEQI(G.nmask, 0u);
    PASS();
}
TH_REG("gcn", 73, "a restore that matches a live push is the pop and stays balanced", gcn73)

static void gcn74(void)
{
    static const char *const w[4] = {
        "s_and_b64 sdst=0x7e ssrc1=vcc_lo ssrc0=exec_lo",
        "s_mov_b64 sdst=0x7e ssrc0=-1",
        "s_and_b64 sdst=0x7e ssrc1=vcc_lo ssrc0=exec_lo",
        "s_endpgm simm=0x0"
    };

    lt_wclr();
    CHEQI(lowa(w, 4u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_ANDEXEC), 2u);
    CHEQI(count(LT_IR_ALLEXEC), 1u);
    CHEQI(count(LT_IR_BAND), 0u);
    CHEQI(G.nmask, 1u);
    PASS();
}
TH_REG("gcn", 74, "allexec ends the narrowing chain so the next one folds nothing in", gcn74)

static void gcn75(void)
{
    static const char *const w[3] = {
        "s_and_b64 sdst=0x7e ssrc1=vcc_lo ssrc0=exec_lo",
        "s_or_b64 sdst=0x7e ssrc1=s4 ssrc0=exec_lo",
        "s_endpgm simm=0x0"
    };

    lt_wclr();
    CHEQI(lowa(w, 3u, LT_G_GFX1100), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQI(count(LT_IR_POPEXEC), 0u);
    PASS();
}
TH_REG("gcn", 75, "a narrowing that pushed nothing is no pop and widens by value", gcn75)

static void gcn76(void)
{
    static const char *const w[2] = {
        "v_readfirstlane_b32 vdst=0x4 src0=v1",
        "s_endpgm simm=0x0"
    };

    lt_wclr();
    CHEQI(lowa(w, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_READFRST), 1u);
    CHEQI(count(LT_IR_READLANE), 0u);
    CHEQ(lt_wn(), 0u);
    PASS();
}
TH_REG("gcn", 76, "readfirstlane is the lowest lane that is on, not readlane zero", gcn76)

static void gcn77(void)
{
    static const char *const w[2] = {
        "s_trap simm=0x2",
        "s_endpgm simm=0x0"
    };

    lt_wclr();
    CHEQI(lowa(w, 2u, LT_G_GFX1100), LT_EHOLE);
    CHSTR(lt_wname(lt_wat(0)->code), "notrap");
    PASS();
}
TH_REG("gcn", 77, "s_trap needs a handler and an enable bit the image does not carry", gcn77)

static int64_t fimm(void)
{
    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)LT_IR_FENCE) return B.ins[i].imm;
    return -1;
}

static void gcn78(void)
{
    static const uint32_t a[2] = { 0xE0A4C000u, 0u };   /* per llvm-mc gfx942 */
    static const uint32_t b[2] = { 0xE0A48000u, 0u };   /* per llvm-mc gfx942 */
    static const uint32_t c[2] = { 0xE0A44000u, 0u };   /* per llvm-mc gfx942 */
    static const uint32_t d[2] = { 0xE0A0C000u, 0u };   /* per llvm-mc gfx942 */

    CHEQI(lower(a, 2u, LT_G_GFX942), LT_OK);
    CHEQI(count(LT_IR_FENCE), 1u);
    CHEQI(fimm(), LT_MPACK(LT_MO_ACQUIRE, LT_MS_SYSTEM));
    CHEQI(lower(b, 2u, LT_G_GFX942), LT_OK);
    CHEQI(fimm(), LT_MPACK(LT_MO_ACQUIRE, LT_MS_AGENT));
    CHEQI(lower(c, 2u, LT_G_GFX942), LT_OK);
    CHEQI(fimm(), LT_MPACK(LT_MO_ACQUIRE, LT_MS_GROUP));
    CHEQI(lower(d, 2u, LT_G_GFX942), LT_OK);
    CHEQI(count(LT_IR_FENCE), 1u);
    CHEQI(fimm(), LT_MPACK(LT_MO_RELEASE, LT_MS_SYSTEM));
    PASS();
}
TH_REG("gcn", 78, "the cache bits on a gfx942 fence are its scope", gcn78)

static void gcn79(void)
{
    static const uint32_t a[1] = { 0xBF8C0070u };       /* per llvm-mc gfx900 */
    static const uint32_t b[1] = { 0xBF890007u };       /* per llvm-mc gfx1100 */
    static const uint32_t c[2] = { 0xE0B00000u, 0u };   /* per llvm-mc gfx1100 */
    static const uint32_t d[2] = { 0xE0AC0000u, 0u };   /* per llvm-mc gfx1100 */
    static const uint32_t e[1] = { 0xBC7C0000u };       /* per llvm-mc gfx1100 */

    CHEQI(lower(a, 1u, LT_G_GFX900), LT_OK);
    CHEQI(fimm(), LT_MPACK(LT_MO_ACQREL, LT_MS_SYSTEM));
    CHEQI(lower(a, 1u, LT_G_GFX942), LT_OK);
    CHEQI(fimm(), LT_MPACK(LT_MO_ACQREL, LT_MS_GROUP));
    CHEQI(lower(b, 1u, LT_G_GFX1100), LT_OK);
    CHEQI(fimm(), LT_MPACK(LT_MO_ACQREL, LT_MS_GROUP));
    CHEQI(lower(c, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_FENCE), 1u);
    CHEQI(fimm(), LT_MPACK(LT_MO_ACQUIRE, LT_MS_SYSTEM));
    CHEQI(lower(d, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(fimm(), LT_MPACK(LT_MO_ACQUIRE, LT_MS_GROUP));
    CHEQI(lower(e, 1u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_FENCE), 1u);
    CHEQI(fimm(), LT_MPACK(LT_MO_RELEASE, LT_MS_SYSTEM));
    PASS();
}
TH_REG("gcn", 79, "a wait reaches as far as the target needs no cache op", gcn79)
static void gcn80(void)
{
    static const char *const w[2] = {
        "v_add_f16_e32 vdst=0x1 vsrc1=0x3 src0=v2",
        "s_endpgm simm=0x0"
    };
    static const char *const n[2] = {
        "v_add_f32_e32 vdst=0x1 vsrc1=0x3 src0=v2",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_FADD), 1u);
    CHEQI(count(LT_IR_BAND), 2u);
    CHEQI(count(LT_IR_BOR), 1u);
    CHEQI(lowa(n, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_FADD), 1u);
    CHEQI(count(LT_IR_BAND), 0u);
    PASS();
}
TH_REG("gcn", 80, "a sixteen-bit result is merged into the register the other half stays in", gcn80)

static void gcn81(void)
{
    static const char *const w[2] = {
        "v_max_f32_e32 vdst=0x1 vsrc1=0x3 src0=v2",
        "s_endpgm simm=0x0"
    };

    KD.rsrc1 = 0x00800000u;
    CHEQI(lowa(w, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_FMAXNUM), 1u);
    KD.rsrc1 = 0u;
    lt_wclr();
    CHEQI(lowa(w, 2u, LT_G_GFX1100), LT_EHOLE);
    CHSTR(lt_wname(lt_wat(0)->code), "numsnan");
    PASS();
}
TH_REG("gcn", 81, "the wave's IEEE bit decides which maximum v_max_f32 means", gcn81)

static void gcn82(void)
{
    static const char *const w[2] = {
        "v_pk_add_f16 vdst=0x1 src0=v2 src1=v3 src2=0 opselh=0x3 opselh2=0x1 "
            "opsel=0 neglo=0 neghi=0 clamp=0",
        "s_endpgm simm=0x0"
    };
    static const char *const n[2] = {
        "v_pk_add_f16 vdst=0x1 src0=v2 src1=v3 src2=0 opselh=0x1 opselh2=0x1 "
            "opsel=0 neglo=0 neghi=0 clamp=0",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_FADD), 2u);
    lt_wclr();
    CHEQI(lowa(n, 2u, LT_G_GFX1100), LT_EHOLE);
    CHSTR(lt_wname(lt_wat(0)->code), "packhalf");
    PASS();
}
TH_REG("gcn", 82, "a packed add works both halves, and a source half no rule reads refuses", gcn82)

static void gcn83(void)
{
    static const char *const w[2] = {
        "v_cmp_class_f32_e32 vsrc1=0x3 src0=v2",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w, 2u, LT_G_GFX1100), LT_OK);
    CHEQI(count(LT_IR_FCLASS), 1u);
    CHEQI(count(LT_IR_CMP), 0u);
    PASS();
}
TH_REG("gcn", 83, "a class test is a lookup in a mask, not a comparison", gcn83)

static int64_t aimm(uint32_t op)
{
    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)op) return B.ins[i].imm;
    return -1;
}

static void gcn84(void)
{
    static const uint32_t ld[2]  = { 0xDC508000u, 0x007F0000u }; /* per llvm-mc gfx942 */
    static const uint32_t l0[2]  = { 0xDC518000u, 0x007F0000u }; /* per llvm-mc gfx942 */
    static const uint32_t l1[2]  = { 0xDE508000u, 0x007F0000u }; /* per llvm-mc gfx942 */
    static const uint32_t l01[2] = { 0xDE518000u, 0x007F0000u }; /* per llvm-mc gfx942 */

    CHEQI(lower(ld, 2u, LT_G_GFX942), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_WAVE));
    CHEQI(lower(l0, 2u, LT_G_GFX942), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    CHEQI(lower(l1, 2u, LT_G_GFX942), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    CHEQI(lower(l01, 2u, LT_G_GFX942), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_SYSTEM));
    PASS();
}
TH_REG("gcn", 84, "sc0 and sc1 on a gfx942 load are the scope it reaches", gcn84)

static void gcn85(void)
{
    static const uint32_t at[2] = { 0xDD088000u, 0x007F0200u }; /* per llvm-mc gfx942 */
    static const uint32_t a1[2] = { 0xDF088000u, 0x007F0200u }; /* per llvm-mc gfx942 */
    static const uint32_t st[2] = { 0xDC708000u, 0x007F0200u }; /* per llvm-mc gfx942 */

    CHEQI(lower(at, 2u, LT_G_GFX942), LT_OK);
    CHEQI(aimm(LT_IR_ATOMADD), LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    CHEQI(lower(a1, 2u, LT_G_GFX942), LT_OK);
    CHEQI(aimm(LT_IR_ATOMADD), LT_MPACK(LT_MO_RELAXED, LT_MS_SYSTEM));
    CHEQI(lower(st, 2u, LT_G_GFX942), LT_OK);
    CHEQI(aimm(LT_IR_STORE), LT_MPACK(LT_MO_RELAXED, LT_MS_WAVE));
    CHEQI(lower(at, 2u, LT_G_GFX900), LT_OK);
    CHEQI(aimm(LT_IR_ATOMADD), LT_MPACK(LT_MO_RELAXED, LT_MS_SYSTEM));
    PASS();
}
TH_REG("gcn", 85, "a bare gfx942 atomic is agent where a gfx900 one is system", gcn85)

static void gcn86(void)
{
    static const uint32_t ld[2] = { 0xDC508000u, 0x007F0000u }; /* per llvm-mc gfx900 */
    static const uint32_t lg[2] = { 0xDC518000u, 0x007F0000u }; /* per llvm-mc gfx900 */
    static const uint32_t ds[2] = { 0xD86C0000u, 0x00000001u }; /* per llvm-mc gfx900 */
    static const uint32_t g1[2] = { 0xDC318000u, 0x007D0000u }; /* per llvm-mc gfx1030 */
    static const uint32_t g2[2] = { 0xDC319000u, 0x007D0000u }; /* per llvm-mc gfx1030 */

    CHEQI(lower(ld, 2u, LT_G_GFX900), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    CHEQI(lower(lg, 2u, LT_G_GFX900), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_SYSTEM));
    CHEQI(lower(ds, 2u, LT_G_GFX900), LT_OK);
    CHEQI(aimm(LT_IR_SLOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    CHEQI(lower(g1, 2u, LT_G_GFX1030), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    CHEQI(lower(g2, 2u, LT_G_GFX1030), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_SYSTEM));
    PASS();
}
TH_REG("gcn", 86, "glc alone leaves gfx1030 in the group and takes gfx900 to the system", gcn86)

static void gcn87(void)
{
    static const uint32_t cu[3] = { 0xEE05007Cu, 0x00000000u, 0u }; /* per llvm-mc gfx1200 */
    static const uint32_t se[3] = { 0xEE05007Cu, 0x00040000u, 0u }; /* per llvm-mc gfx1200 */
    static const uint32_t dv[3] = { 0xEE05007Cu, 0x00080000u, 0u }; /* per llvm-mc gfx1200 */
    static const uint32_t sy[3] = { 0xEE05007Cu, 0x000C0000u, 0u }; /* per llvm-mc gfx1200 */

    CHEQI(lower(cu, 3u, LT_G_GFX1200), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    CHEQI(lower(se, 3u, LT_G_GFX1200), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP));
    CHEQI(lower(dv, 3u, LT_G_GFX1200), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_AGENT));
    CHEQI(lower(sy, 3u, LT_G_GFX1200), LT_OK);
    CHEQI(aimm(LT_IR_LOAD), LT_MPACK(LT_MO_RELAXED, LT_MS_SYSTEM));
    PASS();
}
TH_REG("gcn", 87, "the gfx1200 scope field says the answer outright", gcn87)

static uint32_t shpof(void)
{
    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)LT_IR_MATMUL)
            return LT_MSHP(B.ins[i].imm);
    return 0xFFFFFFFFu;
}

static uint32_t runok(uint32_t k, uint32_t r)
{
    uint32_t at = B.nins, n = 0u;
    int32_t  f = -1;

    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)LT_IR_MATMUL && at == B.nins) {
            at = i;
            f  = B.ins[i].a[k];
        }
    if (at == B.nins || f < 0) return 0u;
    for (uint32_t i = 0; i < at; i++)
        if (B.ins[i].na != 0u && B.ins[i].a[0] >= f
            && B.ins[i].a[0] < f + (int32_t)r) n++;
    return n;
}

static void gcn88(void)
{
    static const uint32_t hh[2] = { 0xCC424010u, 0x1C421100u }; /* per llvm-mc gfx1100 */
    static const uint32_t i4[2] = { 0xCC454010u, 0x1C421100u }; /* per llvm-mc gfx1100 */
    uint32_t kp = KD.kprop;

    lt_wclr();
    CHEQI(lower(hh, 2u, LT_G_GFX1100), LT_EHOLE);
    CHSTR(lt_wname(lt_wat(0)->code), "matacc");
    lt_wclr();
    CHEQI(lower(i4, 2u, LT_G_GFX1100), LT_EHOLE);
    CHSTR(lt_wname(lt_wat(0)->code), "mattype");
    lt_wclr();
    KD.kprop = kp;
    PASS();
}
TH_REG("gcn", 88, "a gfx1100 WMMA refuses under its own name, not as packed math", gcn88)

static void gcn89(void)
{
    static const uint32_t hf[2] = { 0xCC404010u, 0x1C421100u }; /* per llvm-mc gfx1100 */
    uint32_t kp = KD.kprop;

    lt_wclr();
    CHEQI(lower(hf, 2u, LT_G_GFX1100), LT_OK);
    CHEQ(count(LT_IR_MATMUL), 4u);
    CHEQ(shpof(), (uint32_t)LT_MX_M16N16K16F16R64);
    CHEQ(runok(1u, 4u), 4u);
    CHEQ(runok(2u, 4u), 4u);
    /* per gfx10-retarget kernel_code_properties */
    KD.kprop = kp | 0x0400u;
    CHEQI(lower(hf, 2u, LT_G_GFX1100), LT_OK);
    CHEQ(count(LT_IR_MATMUL), 8u);
    CHEQ(shpof(), (uint32_t)LT_MX_M16N16K16F16R32);
    CHEQ(runok(1u, 4u), 4u);
    KD.kprop = kp;
    lt_wclr();
    PASS();
}
TH_REG("gcn", 89, "a WMMA lowers to the shape its wave declares, and A and B become runs", gcn89)

static void gcn90(void)
{
    static const char *const w8[2] = {
        "s_load_dwordx8 soffset=0x7c offset=0x0 imm=0x1 glc=0x0 soe=0x0 sdata=0x4 sbase=0x0",
        "s_endpgm simm=0x0"
    };
    static const char *const w16[2] = {
        "s_load_dwordx16 soffset=0x7c offset=0x0 imm=0x1 glc=0x0 soe=0x0 sdata=0x10 sbase=0x0",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w8, 2u, LT_G_GFX942), LT_OK);
    CHEQI(count(LT_IR_LOAD), 4u);
    CHEQI(lowa(w16, 2u, LT_G_GFX942), LT_OK);
    CHEQI(count(LT_IR_LOAD), 8u);
    PASS();
}
TH_REG("gcn", 90, "s_load_dwordx8 is four 64-bit loads and s_load_dwordx16 is eight", gcn90)

static void gcn91(void)
{
    static const char *const bit[2] = {
        "v_alignbit_b32 neg=0x0 omod=0x0 src2=0x2 src1=0x1 src0=0x0 clamp=0x0 opsel=0x0 abs=0x0 vdst=0x3",
        "s_endpgm simm=0x0"
    };
    static const char *const byte[2] = {
        "v_alignbyte_b32 neg=0x0 omod=0x0 src2=0x2 src1=0x1 src0=0x0 clamp=0x0 opsel=0x0 abs=0x0 vdst=0x3",
        "s_endpgm simm=0x0"
    };

    uint32_t shr, shl, bor;

    CHEQI(lowa(bit, 2u, LT_G_GFX942), LT_OK);
    shr = count(LT_IR_BSHR);
    shl = count(LT_IR_BSHL);
    bor = count(LT_IR_BOR);
    CHECK(shr >= 1u && shl >= 2u && bor >= 1u);
    CHEQI(lowa(byte, 2u, LT_G_GFX942), LT_OK);
    CHEQI(count(LT_IR_BSHR), shr);
    CHEQI(count(LT_IR_BSHL), shl + 1u);
    CHEQI(count(LT_IR_BOR), bor);
    PASS();
}
TH_REG("gcn", 91, "v_alignbit and v_alignbyte keep the low dword of a shifted pair", gcn91)

static void gcn92(void)
{
    static const char *const w[3] = {
        "s_and_saveexec_b64 sdst=0x4 ssrc0=vcc_lo",
        "s_andn2_b64 sdst=0x7e ssrc1=s10 ssrc0=exec_lo",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w, 3u, LT_G_GFX942), LT_OK);
    CHEQI(count(LT_IR_ANDEXEC), 2u);
    PASS();
}
TH_REG("gcn", 92, "s_andn2_b64 into EXEC narrows by the lanes whose operand is nought", gcn92)

static void gcn93(void)
{
    lt_lrule_t r;

    CHEQI(dec2(0xDC488000u, 0x027F0002u, LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "global_load_ushort");
    CHEQI(lt_glow(&I, LT_G_GFX942, &r), LT_OK);
    CHEQI(r.ity, LT_IT_U16);
    CHEQI(r.nstep, 1u);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_LOAD);

    CHEQI(dec2(0xDC688000u, 0x007F0600u, LT_G_GFX942), LT_OK);
    CHSTR(I.mnem, "global_store_short");
    CHEQI(lt_glow(&I, LT_G_GFX942, &r), LT_OK);
    CHEQI(r.ity, LT_IT_U16);
    CHEQI(lt_gcn_lstep[r.step].op, LT_IR_STORE);
    PASS();
}
TH_REG("gcn", 93, "a global short load and store lower at sixteen bits", gcn93)

static void gcn94(void)
{
    static const char *const w[3] = {
        "s_and_saveexec_b64 sdst=0x2 ssrc0=vcc_lo",
        "s_endpgm simm=0x0",
        "s_endpgm simm=0x0"
    };

    CHEQI(lowa(w, 3u, LT_G_GFX942), LT_OK);
    CHEQI(count(LT_IR_PUSHEXEC), 1u);
    CHEQI(count(LT_IR_POPEXEC), 1u);
    CHEQI(th_emit(&B), LT_OK);
    PASS();
}
TH_REG("gcn", 94, "a save the kernel never restores is closed at the end of the block", gcn94)

static void gcn97(void)
{
    static const uint32_t w[1] = { 0x917E6A7Eu };

    lt_wclr();
    CHEQI(lower(w, 1u, LT_G_GFX1100), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHEQI(count(LT_IR_ANDEXEC), 1u);
    CHEQI(count(LT_IR_BNOT), 0u);
    CHEQI(lower(w, 1u, LT_G_GFX1200), LT_OK);
    CHEQI(count(LT_IR_ANDEXEC), 1u);
    PASS();
}
TH_REG("gcn", 97, "s_and_not1_b32 into exec narrows the wave the way s_andn2_b32 did", gcn97)

static void gcn98(void)
{
    static const uint32_t w[22] = {
        0xF4080100u, 0xF8000000u, 0x30020082u, 0xBF89FC07u,
        0xDC520000u, 0x02040001u, 0xDC520040u, 0x03040001u,
        0xBF8903F7u, 0xDACC0000u, 0x04000203u, 0xBF89FC07u,
        0xDC6A0000u, 0x00060401u, 0x7C960088u, 0x917E6A7Eu,
        0xDACC0010u, 0x05000203u, 0xBF89FC07u, 0xDC6A0040u,
        0x00060501u, 0xBFB00000u
    };
    static int32_t in[32], out[32];

    TH_NEEDHOST();
    for (int32_t k = 0; k < 16; k++) {
        in[k]       = 100 + k;
        in[k + 16]  = ((k + 1) % 16) * 4 + 0x80;
        out[k]      = 0x5A;
        out[k + 16] = 0x5A;
    }
    in[31] = 20 * 4;
    run32(w, 22u, (const float *)(void *)in, (float *)(void *)out);
    CHEQI(count(LT_IR_SHUFFLE), 2u);
    CHEQI(count(LT_IR_READEXEC), 1u);
    for (int32_t k = 0; k < 15; k++) CHEQ(out[k], 101 + k);
    CHEQ(out[15], 0);
    for (int32_t k = 0; k < 3; k++)  CHEQ(out[16 + k], 105 + k);
    for (int32_t k = 3; k < 8; k++)  CHEQ(out[16 + k], 0);
    for (int32_t k = 8; k < 16; k++) CHEQ(out[16 + k], 0x5A);
    PASS();
}
TH_REG("gcn", 98, "a backward permute wraps its index and reads nought from a lane that is off", gcn98)

static void gcn99(void)
{
    static const uint32_t w[27] = {
        0xF4080100u, 0xF8000000u, 0x30020082u, 0x36040083u,
        0x7E080280u, 0x7C98008Cu, 0xBF89FC07u, 0xBE89206Au,
        0xBFA50010u, 0xBE880080u, 0x7E060208u, 0x7C860503u,
        0xBE8A206Au, 0xBFA50008u, 0x300A0682u, 0xDC520000u,
        0x06040005u, 0x81088108u, 0xBF8903F7u, 0x4A080D04u,
        0x8C7E0A7Eu, 0xBFA0FFF4u, 0x8C7E0A7Eu, 0xDC6A0000u,
        0x00060401u, 0x8C7E097Eu, 0xBFB00000u
    };
    static const int32_t sum[4] = { 10, 30, 60, 100 };
    static int32_t in[16], out[16];

    TH_NEEDHOST();
    for (int32_t k = 0; k < 16; k++) {
        in[k]  = (k + 1) * 10;
        out[k] = 0x5A;
    }
    run32(w, 27u, (const float *)(void *)in, (float *)(void *)out);
    CHEQI(count(LT_IR_BRX), 2u);
    CHEQI(count(LT_IR_PUSHEXEC), count(LT_IR_POPEXEC));
    for (int32_t k = 0; k < 12; k++)  CHEQ(out[k], sum[k & 3]);
    for (int32_t k = 12; k < 16; k++) CHEQ(out[k], 0x5A);
    PASS();
}
TH_REG("gcn", 99, "a loop tested at the top lets each lane out when its own EXEC bit clears", gcn99)

static uint32_t kseen(int64_t v)
{
    uint32_t n = 0;

    for (uint32_t i = 0; i < B.nins; i++)
        if (B.ins[i].op == (uint8_t)LT_IR_CONST && B.ins[i].imm == v) n++;
    return n;
}

static void gcn100(void)
{
    static const uint32_t r1[2] = { 0xDACC0000u, 0x01000302u }; /* per llvm-mc gfx1010 */
    static const uint32_t g9[2] = { 0xD87E0000u, 0x01000302u }; /* per llvm-mc gfx900 */

    CHEQI(lower(r1, 2u, LT_G_GFX1010), LT_OK);
    CHEQ(count(LT_IR_SHUFFLE), 1u);
    CHEQ(kseen(31), 1u);
    CHEQ(kseen(63), 0u);
    CHEQI(lower(r1, 2u, LT_G_GFX1013), LT_OK);
    CHEQ(kseen(31), 1u);
    CHEQI(lower(g9, 2u, LT_G_GFX900), LT_OK);
    CHEQ(kseen(63), 1u);
    PASS();
}
TH_REG("gcn", 100, "a backward permute on RDNA 1 keeps five bits of its index, the way RDNA 2 does", gcn100)

static void gcn101(void)
{
    static const uint32_t w[35] = {               /* per llvm-mc gfx1100 */
        0xF4080100u, 0xF8000000u, 0x360000FFu, 0x000003FFu,
        0x30000082u, 0xBF890000u, 0xDC520000u, 0x01040000u,
        0xBF890000u, 0x7E0402FFu, 0x40400000u, 0xD6FC0803u,
        0x04060502u, 0xD6FC6A04u, 0x04060501u, 0x7E0A5503u,
        0xD6130006u, 0x23CA0B03u, 0xD6130005u, 0x04160B06u,
        0xD5080007u, 0x02020B04u, 0xD6130008u, 0x24120F03u,
        0xD6130007u, 0x041E0B08u, 0xD6130008u, 0x24120F03u,
        0xD6370007u, 0x041E0B08u, 0xD6270007u, 0x04060507u,
        0xDC6A0000u, 0x00060700u, 0xBFB00000u
    };
    static float in[16] = {
        1.0f, -1.0f, 2.0f, 0.0f, -0.0f, 1e-45f, 1.5e-39f, 3.0f,
        3.4e38f, -3.4e38f, 1e-30f, 1e30f, 7.0f, 0.1f, INFINITY, -INFINITY
    };
    static float out[16];

    TH_NEEDHOST();
    run32(w, 35u, in, out);
    for (int32_t k = 0; k < 16; k++) {
        float    q = in[k] / 3.0f;
        uint32_t g, e;

        memcpy(&g, &out[k], sizeof g);
        memcpy(&e, &q, sizeof e);
        CHEQX(g, e);
    }
    PASS();
}
TH_REG("gcn", 101, "the divide helpers round a quotient once, whatever its scale", gcn101)

static void gcn102(void)
{
    static const uint32_t w[22] = {               /* per llvm-mc gfx1100 */
        0xF4080100u, 0xF8000000u, 0x360000FFu, 0x000003FFu,
        0x30000082u, 0xBF890000u, 0xDC420000u, 0x01040000u,
        0xDC460001u, 0x02040000u, 0xDC4A0002u, 0x03040000u,
        0xDC4E0002u, 0x04040000u, 0xBF890000u, 0x4A020501u,
        0x4A060903u, 0xDC620000u, 0x00060100u, 0xDC660002u,
        0x00060300u, 0xBFB00000u
    };
    static int32_t in[16], out[16];

    TH_NEEDHOST();
    for (int32_t k = 0; k < 16; k++) {
        in[k]  = (int32_t)(0xFE80F1C8u + (uint32_t)k * 0x01010101u);
        out[k] = 0x5A5A5A5A;
    }
    run32(w, 22u, (const float *)(void *)in, (float *)(void *)out);
    for (int32_t k = 0; k < 16; k++) {
        uint32_t v = (uint32_t)in[k];
        int32_t  b = (int32_t)(v & 0xFFu) + (int32_t)(int8_t)(uint8_t)(v >> 8);
        int32_t  h = (int32_t)(v >> 16) + (int32_t)(int16_t)(uint16_t)(v >> 16);

        CHEQX((uint32_t)out[k], ((uint32_t)h << 16) | 0x5A00u | ((uint32_t)b & 0xFFu));
    }
    PASS();
}
TH_REG("gcn", 102, "a byte or a short in global memory loads and stores at its own width on gfx11", gcn102)
