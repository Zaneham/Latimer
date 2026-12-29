/*
 * lt_amd.c — Lingua to AMDGCN.
 *
 * Every value owns a VGPR and EXEC is the wave's own. A lane that
 * branches is parked in a scalar mask until the wave reaches the label
 * it went to, so the whole block runs straight through.
 *
 * A reduction is a readlane ladder rather than a DPP tree, because every
 * instruction in the ladder already round trips through llvm-mc and DPP
 * is in no spec file here to assay. The s_nop between each readlane and
 * its fold is the wait states CDNA3 4.5 Table 10 asks for between a VALU
 * write of an SGPR and a VALU read of it. A 64-bit type reads two words a
 * lane and folds the pair.
 *
 * MODE.FP_ROUND carries the IR's rounding mode, [1:0] for a single
 * result and [3:2] for a double or half one, values 0 nearest-even,
 * 1 +inf, 2 -inf, 3 zero. Half goes through f32 here, so it wants both
 * halves of the field set, and writing the whole nibble every time costs
 * nothing and saves a case. The gfx942 path is S_SETREG and was measured
 * on an MI300X, all four modes at every width against the host FPU. The
 * gfx10 and later path is S_ROUND_MODE, which RDNA2 Table 24 and RDNA4
 * 7.2.4 describe and llvm-mc assembles, but which has not been run.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_amd.h"
#include "lt_cfg.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Registers ---- */

#define O_VCC  106u
#define O_EXEC 126u
#define O_NULL 0x7Cu
#define O_PRIV 0xEDu
#define O_SHBASE 0xEBu   /* per llvm-mc gfx1100 */
#define O_LIT  255u
#define O_VG   256u
#define O_ZERO 128u
#define O_ONE  129u
#define A_RND 0x1801u

#define O_NEG1 193u
#define O_HALF 240u
#define O_ONEF 242u
#define O_NHLF 241u
#define O_NFOR 247u
#define O_NONE 243u

/* ---- Scratch ---- */

static uint32_t avr(lt_amod_t *a, uint32_t k)
{
    uint32_t w = (k < V_A) ? 1u : 2u;

    assert(a != NULL);
    assert(k >= V_T && k + w <= a->vtop);

    if (k + w > a->smax) a->smax = k + w;
    return a->vbas + k;
}

/* ---- Instructions ---- */

typedef enum {
    F_SOP1, F_SOP2, F_SOPC, F_SOPP, F_SOPK, F_SMEM,
    F_VOP1, F_VOP2, F_VOPC, F_VOP3, F_FLAT, F_DS, F_MAI, F_WMMA, F_RAW
} fmt_t;

typedef enum {
    I_SMOV32, I_SMOV64, I_SAND32, I_SAND64, I_SOR32, I_SOR64,
    I_SANDN32, I_SANDN64, I_SLSHR, I_SSUB32, I_SCMP32, I_SCMP64,
    I_WAIT, I_SCC1, I_EXECZ, I_BRANCH, I_END, I_BAR, I_NOP, I_DEPCTR,
    I_VSCNT, I_LOAD1, I_LOAD2,
    I_MOV, I_NOT, I_BREV, I_SQRT, I_RCP, I_LOG, I_EXP,
    I_FLOOR, I_CEIL, I_RNDNE, I_TRUNC,
    I_SQRTD, I_RCPD, I_RSQD, I_FLOORD, I_CEILD, I_RNDNED, I_TRUNCD,
    I_CVTFI, I_CVTFU, I_CVTIF, I_CVTUF, I_CVTDF, I_CVTFD, I_CVTDI,
    I_CVTDU, I_CVTID, I_CVTUD, I_CVTFH, I_CVTHF, I_RDFL, I_RCPIF, I_CLZ,
    I_ADD, I_SUB, I_MINI, I_MAXI, I_MINU, I_MAXU, I_AND, I_OR, I_XOR,
    I_SHL, I_SHR, I_SAR, I_FADD, I_FSUB, I_FMUL, I_FMIN, I_FMAX, I_CND,
    I_ADDC, I_SUBC, I_ADDCO9, I_SUBCO9,
    I_MULLO, I_MULHU, I_MULHI, I_SHL64, I_SHR64, I_SAR64, I_BCNT,
    I_BFEI, I_BFEU, I_FMA, I_FMAH, I_FADDD, I_FMULD, I_FMIND, I_FMAXD,
    I_FMAD,
    I_CND3, I_MBLO, I_MBHI, I_RDLANE, I_ADDCO, I_SUBCO,
    I_DSCALE, I_DFMAS, I_DFIXUP, I_DSCALED, I_DFMASD, I_DFIXUPD,
    I_GLB1, I_GLB2, I_GLU8, I_GLI8, I_GLU16, I_GLI16,
    I_GSB1, I_GSB2, I_GSB8, I_GSB16,
    I_ASWAP, I_ACAS, I_AADD, I_ASMIN, I_AUMIN, I_ASMAX, I_AUMAX,
    I_AAND, I_AOR, I_AXOR,
    I_ASWAP2, I_ACAS2, I_AADD2, I_ASMIN2, I_AUMIN2, I_ASMAX2, I_AUMAX2,
    I_AAND2, I_AOR2, I_AXOR2,
    I_LDEXP, I_LDEXPD, I_TPREOP, I_FRMAN, I_FRMAND, I_FREXP, I_FREXPD, I_FADD3,
    I_DR32, I_DR64, I_DRU8, I_DRI8, I_DRU16, I_DRI16,
    I_DW32, I_DW64, I_DW8, I_DW16, I_DSBPM, I_PERM,
    I_WBL2, I_INV, I_GL1, I_GL0, I_SETRND, I_RNDMODE,
    I_MM16F, I_MM32F, I_MM16H, I_MM32H, I_MM16B, I_MM32B, I_MM16I,
    I_MM32I, I_WM16H, I_WM16B, I_WM16I, I_VNOP,
    I_COUNT
} ins_t;

typedef struct {
    const char *mn;
    uint8_t     fmt;
    uint16_t    op[2];
} ai_t;

static const ai_t ins[I_COUNT] = {
    [I_SMOV32]  = { "s_mov_b32",            F_SOP1, { 0x00,  0x00  } },
    [I_SMOV64]  = { "s_mov_b64",            F_SOP1, { 0x01,  0x01  } },
    [I_SAND32]  = { "s_and_b32",            F_SOP2, { 0x0C,  0x16  } },
    [I_SAND64]  = { "s_and_b64",            F_SOP2, { 0x0D,  0x17  } },
    [I_SOR32]   = { "s_or_b32",             F_SOP2, { 0x0E,  0x18  } },
    [I_SOR64]   = { "s_or_b64",             F_SOP2, { 0x0F,  0x19  } },
    [I_SANDN32] = { "s_andn2_b32",          F_SOP2, { 0x12,  0x22  } },
    [I_SANDN64] = { "s_andn2_b64",          F_SOP2, { 0x13,  0x23  } },
    [I_SLSHR]   = { "s_lshr_b32",           F_SOP2, { 0x1E,  0x0A  } },
    [I_SSUB32]  = { "s_sub_u32",            F_SOP2, { 0x01,  0x01  } },  /* per cdna3-isa 12.1 */ /* per rdna4-isa 16.1 */
    [I_SCMP32]  = { "s_cmp_lg_u32",         F_SOPC, { 0x07,  0x07  } },
    [I_SCMP64]  = { "s_cmp_lg_u64",         F_SOPC, { 0x13,  0x11  } },
    [I_WAIT]    = { "s_waitcnt",            F_SOPP, { 0x0C,  0x09  } },
    [I_SCC1]    = { "s_cbranch_scc1",       F_SOPP, { 0x05,  0x22  } },
    [I_EXECZ]   = { "s_cbranch_execz",      F_SOPP, { 0x08,  0x25  } },
    [I_BRANCH]  = { "s_branch",             F_SOPP, { 0x02,  0x20  } },
    [I_END]     = { "s_endpgm",             F_SOPP, { 0x01,  0x30  } },
    [I_BAR]     = { "s_barrier",            F_SOPP, { 0x0A,  0x3D  } },
    [I_NOP]     = { "s_nop",                F_SOPP, { 0x00,  0x00  } },
    [I_SETRND]  = { "s_setreg_imm32_b32",   F_SOPK, { 0x14,  0x13  } },
    [I_RNDMODE] = { "s_round_mode",         F_SOPP, { 0xFFFF, 0x11 } },
    [I_DEPCTR]  = { "s_waitcnt_depctr",     F_SOPP, { 0x00,  0x08  } },
    [I_VSCNT]   = { "s_waitcnt_vscnt",      F_SOPK, { 0x00,  0x18  } },
    [I_LOAD1]   = { "s_load_dword",         F_SMEM, { 0x00,  0x00  } },
    [I_LOAD2]   = { "s_load_dwordx2",       F_SMEM, { 0x01,  0x01  } },
    [I_MOV]     = { "v_mov_b32",            F_VOP1, { 0x01,  0x01  } },
    [I_NOT]     = { "v_not_b32",            F_VOP1, { 0x2B,  0x37  } },
    [I_BREV]    = { "v_bfrev_b32",          F_VOP1, { 0x2C,  0x38  } },
    [I_SQRT]    = { "v_sqrt_f32",           F_VOP1, { 0x27,  0x33  } },
    [I_RCP]     = { "v_rcp_f32",            F_VOP1, { 0x22,  0x2A  } },
    [I_LOG]     = { "v_log_f32",            F_VOP1, { 0x21,  0x27  } },
    [I_EXP]     = { "v_exp_f32",            F_VOP1, { 0x20,  0x25  } },
    [I_FLOOR]   = { "v_floor_f32",          F_VOP1, { 0x1F,  0x24  } },
    [I_CEIL]    = { "v_ceil_f32",           F_VOP1, { 0x1D,  0x22  } },
    [I_RNDNE]   = { "v_rndne_f32",          F_VOP1, { 0x1E,  0x23  } },
    [I_TRUNC]   = { "v_trunc_f32",          F_VOP1, { 0x1C,  0x21  } },
    [I_SQRTD]   = { "v_sqrt_f64",           F_VOP1, { 0x28,  0x34  } },
    [I_RSQD]    = { "v_rsq_f64",            F_VOP1, { 0x26,  0x31  } },  /* per llvm-mc v_rsq_f64 */
    [I_RCPD]    = { "v_rcp_f64",            F_VOP1, { 0x25,  0x2F  } },
    [I_FLOORD]  = { "v_floor_f64",          F_VOP1, { 0x1A,  0x1A  } },
    [I_CEILD]   = { "v_ceil_f64",           F_VOP1, { 0x18,  0x18  } },
    [I_RNDNED]  = { "v_rndne_f64",          F_VOP1, { 0x19,  0x19  } },
    [I_TRUNCD]  = { "v_trunc_f64",          F_VOP1, { 0x17,  0x17  } },
    [I_CVTFI]   = { "v_cvt_f32_i32",        F_VOP1, { 0x05,  0x05  } },
    [I_CVTFU]   = { "v_cvt_f32_u32",        F_VOP1, { 0x06,  0x06  } },
    [I_CVTIF]   = { "v_cvt_i32_f32",        F_VOP1, { 0x08,  0x08  } },
    [I_CVTUF]   = { "v_cvt_u32_f32",        F_VOP1, { 0x07,  0x07  } },
    [I_CVTDF]   = { "v_cvt_f64_f32",        F_VOP1, { 0x10,  0x10  } },
    [I_CVTFD]   = { "v_cvt_f32_f64",        F_VOP1, { 0x0F,  0x0F  } },
    [I_CVTDI]   = { "v_cvt_f64_i32",        F_VOP1, { 0x04,  0x04  } },
    [I_CVTDU]   = { "v_cvt_f64_u32",        F_VOP1, { 0x16,  0x16  } },
    [I_CVTID]   = { "v_cvt_i32_f64",        F_VOP1, { 0x03,  0x03  } },
    [I_CVTUD]   = { "v_cvt_u32_f64",        F_VOP1, { 0x15,  0x15  } },
    [I_RDFL]    = { "v_readfirstlane_b32",  F_VOP1, { 0x02,  0x02  } },
    [I_RCPIF]   = { "v_rcp_iflag_f32",      F_VOP1, { 0x23,  0x2B  } },
    [I_CLZ]     = { "v_ffbh_u32",           F_VOP1, { 0x2D,  0x39  } },
    [I_ADD]     = { "v_add_u32",            F_VOP2, { 0x34,  0x25  } },
    [I_SUB]     = { "v_sub_u32",            F_VOP2, { 0x35,  0x26  } },
    [I_MINI]    = { "v_min_i32",            F_VOP2, { 0x0C,  0x11  } },
    [I_MAXI]    = { "v_max_i32",            F_VOP2, { 0x0D,  0x12  } },
    [I_MINU]    = { "v_min_u32",            F_VOP2, { 0x0E,  0x13  } },
    [I_MAXU]    = { "v_max_u32",            F_VOP2, { 0x0F,  0x14  } },
    [I_AND]     = { "v_and_b32",            F_VOP2, { 0x13,  0x1B  } },
    [I_OR]      = { "v_or_b32",             F_VOP2, { 0x14,  0x1C  } },
    [I_XOR]     = { "v_xor_b32",            F_VOP2, { 0x15,  0x1D  } },
    [I_SHL]     = { "v_lshlrev_b32",        F_VOP2, { 0x12,  0x18  } },
    [I_SHR]     = { "v_lshrrev_b32",        F_VOP2, { 0x10,  0x19  } },
    [I_SAR]     = { "v_ashrrev_i32",        F_VOP2, { 0x11,  0x1A  } },
    [I_FADD]    = { "v_add_f32",            F_VOP2, { 0x01,  0x03  } },
    [I_FSUB]    = { "v_sub_f32",            F_VOP2, { 0x02,  0x04  } },
    [I_FMUL]    = { "v_mul_f32",            F_VOP2, { 0x05,  0x08  } },
    [I_FMIN]    = { "v_min_f32",            F_VOP2, { 0x0A,  0x0F  } },
    [I_FMAX]    = { "v_max_f32",            F_VOP2, { 0x0B,  0x10  } },
    [I_CND]     = { "v_cndmask_b32",        F_VOP2, { 0x00,  0x01  } },
    [I_ADDC]    = { "v_addc_co_u32",        F_VOP2, { 0x1C,  0x20  } },  /* per cdna3-isa 12.7 */ /* per rdna4-isa 16.7 */
    [I_SUBC]    = { "v_subb_co_u32",        F_VOP2, { 0x1D,  0x21  } },
    [I_ADDCO9]  = { "v_add_co_u32",         F_VOP2, { 0x19,  0x00  } },
    [I_SUBCO9]  = { "v_sub_co_u32",         F_VOP2, { 0x1A,  0x00  } },
    [I_MULLO]   = { "v_mul_lo_u32",         F_VOP3, { 0x285, 0x32C } },
    [I_MULHU]   = { "v_mul_hi_u32",         F_VOP3, { 0x286, 0x32D } },  /* per cdna3-isa 12.11 */ /* per llvm-mc gfx1100 */
    [I_MULHI]   = { "v_mul_hi_i32",         F_VOP3, { 0x287, 0x32E } },
    [I_SHL64]   = { "v_lshlrev_b64",        F_VOP3, { 0x28F, 0x33C } },
    [I_SHR64]   = { "v_lshrrev_b64",        F_VOP3, { 0x290, 0x33D } },
    [I_SAR64]   = { "v_ashrrev_i64",        F_VOP3, { 0x291, 0x33E } },
    [I_BCNT]    = { "v_bcnt_u32_b32",       F_VOP3, { 0x28B, 0x31E } },
    [I_BFEI]    = { "v_bfe_i32",            F_VOP3, { 0x1C9, 0x211 } },
    [I_BFEU]    = { "v_bfe_u32",            F_VOP3, { 0x1C8, 0x210 } },
    [I_FMA]     = { "v_fma_f32",            F_VOP3, { 0x1CB, 0x213 } },
    [I_FMAH]    = { "v_fma_f16",            F_VOP3, { 0x206, 0x248 } },
    [I_CVTFH]   = { "v_cvt_f32_f16",        F_VOP3, { 0x14B, 0x18B } },
    [I_CVTHF]   = { "v_cvt_f16_f32",        F_VOP3, { 0x14A, 0x18A } },
    [I_FADDD]   = { "v_add_f64",            F_VOP3, { 0x280, 0x327 } },
    [I_FMULD]   = { "v_mul_f64",            F_VOP3, { 0x281, 0x328 } },
    [I_FMIND]   = { "v_min_f64",            F_VOP3, { 0x282, 0x329 } },
    [I_FMAXD]   = { "v_max_f64",            F_VOP3, { 0x283, 0x32A } },
    [I_FMAD]    = { "v_fma_f64",            F_VOP3, { 0x1CC, 0x214 } },
    [I_CND3]    = { "v_cndmask_b32",        F_VOP3, { 0x100, 0x101 } },
    [I_MBLO]    = { "v_mbcnt_lo_u32_b32",   F_VOP3, { 0x28C, 0x31F } },
    [I_MBHI]    = { "v_mbcnt_hi_u32_b32",   F_VOP3, { 0x28D, 0x320 } },
    [I_RDLANE]  = { "v_readlane_b32",       F_VOP3, { 0x289, 0x360 } },
    [I_ADDCO]   = { "v_add_co_u32",         F_VOP3, { 0x000, 0x300 } },
    [I_SUBCO]   = { "v_sub_co_u32",         F_VOP3, { 0x000, 0x301 } },
    [I_DSCALE]  = { "v_div_scale_f32",      F_VOP3, { 0x1E0, 0x2FC } },
    [I_DFMAS]   = { "v_div_fmas_f32",       F_VOP3, { 0x1E2, 0x237 } },
    [I_DFIXUP]  = { "v_div_fixup_f32",      F_VOP3, { 0x1DE, 0x227 } },
    [I_DSCALED] = { "v_div_scale_f64",      F_VOP3, { 0x1E1, 0x2FD } },  /* per cdna3-isa 12.11 */ /* per rdna4-isa 16.12 */
    [I_DFMASD]  = { "v_div_fmas_f64",       F_VOP3, { 0x1E3, 0x238 } },  /* per cdna3-isa 12.11 */ /* per rdna4-isa 16.12 */
    [I_DFIXUPD] = { "v_div_fixup_f64",      F_VOP3, { 0x1DF, 0x228 } },  /* per cdna3-isa 12.11 */ /* per rdna4-isa 16.12 */
    [I_GLB1]    = { "global_load_dword",    F_FLAT, { 0x14,  0x14  } },
    [I_GLB2]    = { "global_load_dwordx2",  F_FLAT, { 0x15,  0x15  } },
    [I_GLU8]    = { "global_load_ubyte",    F_FLAT, { 0x10,  0x10  } },
    [I_GLI8]    = { "global_load_sbyte",    F_FLAT, { 0x11,  0x11  } },
    [I_GLU16]   = { "global_load_ushort",   F_FLAT, { 0x12,  0x12  } },
    [I_GLI16]   = { "global_load_sshort",   F_FLAT, { 0x13,  0x13  } },
    [I_GSB1]    = { "global_store_dword",   F_FLAT, { 0x1C,  0x1A  } },
    [I_GSB2]    = { "global_store_dwordx2", F_FLAT, { 0x1D,  0x1B  } },
    [I_GSB8]    = { "global_store_byte",    F_FLAT, { 0x18,  0x18  } },
    [I_GSB16]   = { "global_store_short",   F_FLAT, { 0x1A,  0x19  } },
    [I_ASWAP]   = { "global_atomic_swap",   F_FLAT, { 0x40,  0x33  } },
    [I_ACAS]    = { "global_atomic_cmpswap", F_FLAT, { 0x41, 0x34  } },
    [I_AADD]    = { "global_atomic_add",    F_FLAT, { 0x42,  0x35  } },
    [I_ASMIN]   = { "global_atomic_smin",   F_FLAT, { 0x44,  0x38  } },
    [I_AUMIN]   = { "global_atomic_umin",   F_FLAT, { 0x45,  0x39  } },
    [I_ASMAX]   = { "global_atomic_smax",   F_FLAT, { 0x46,  0x3A  } },
    [I_AUMAX]   = { "global_atomic_umax",   F_FLAT, { 0x47,  0x3B  } },
    [I_AAND]    = { "global_atomic_and",    F_FLAT, { 0x48,  0x3C  } },
    [I_AOR]     = { "global_atomic_or",     F_FLAT, { 0x49,  0x3D  } },
    [I_AXOR]    = { "global_atomic_xor",    F_FLAT, { 0x4A,  0x3E  } },
    [I_ASWAP2]  = { "global_atomic_swap_x2", F_FLAT, { 0x60, 0x41  } },
    [I_ACAS2]   = { "global_atomic_cmpswap_x2", F_FLAT, { 0x61, 0x42 } },
    [I_AADD2]   = { "global_atomic_add_x2", F_FLAT, { 0x62,  0x43  } },
    [I_ASMIN2]  = { "global_atomic_smin_x2", F_FLAT, { 0x64, 0x45  } },
    [I_AUMIN2]  = { "global_atomic_umin_x2", F_FLAT, { 0x65, 0x46  } },
    [I_ASMAX2]  = { "global_atomic_smax_x2", F_FLAT, { 0x66, 0x47  } },
    [I_AUMAX2]  = { "global_atomic_umax_x2", F_FLAT, { 0x67, 0x48  } },
    [I_AAND2]   = { "global_atomic_and_x2", F_FLAT, { 0x68,  0x49  } },
    [I_AOR2]    = { "global_atomic_or_x2",  F_FLAT, { 0x69,  0x4A  } },
    [I_AXOR2]   = { "global_atomic_xor_x2", F_FLAT, { 0x6A,  0x4B  } },
    [I_DR32]    = { "ds_read_b32",          F_DS,   { 0x36,  0x36  } },
    [I_DR64]    = { "ds_read_b64",          F_DS,   { 0x76,  0x76  } },
    [I_DRU8]    = { "ds_read_u8",           F_DS,   { 0x3A,  0x3A  } },
    [I_DRI8]    = { "ds_read_i8",           F_DS,   { 0x39,  0x39  } },
    [I_DRU16]   = { "ds_read_u16",          F_DS,   { 0x3C,  0x3C  } },
    [I_DRI16]   = { "ds_read_i16",          F_DS,   { 0x3B,  0x3B  } },
    [I_DW32]    = { "ds_write_b32",         F_DS,   { 0x0D,  0x0D  } },
    [I_DW64]    = { "ds_write_b64",         F_DS,   { 0x4D,  0x4D  } },
    [I_DW8]     = { "ds_write_b8",          F_DS,   { 0x1E,  0x1E  } },
    [I_DW16]    = { "ds_write_b16",         F_DS,   { 0x1F,  0x1F  } },
    [I_DSBPM]   = { "ds_bpermute_b32",      F_DS,   { 0x3F,  0xB3  } },
    [I_PERM]    = { "v_perm_b32",           F_VOP3, { 0x1ED, 0x244 } },
    [I_FADD3]   = { "v_add_f32_e64",        F_VOP3, { 0x101, 0x103 } },
    [I_LDEXP]   = { "v_ldexp_f32",          F_VOP3, { 0x288, 0x31C } },
    [I_LDEXPD]  = { "v_ldexp_f64",          F_VOP3, { 0x284, 0x32B } },
    [I_TPREOP]  = { "v_trig_preop_f64",     F_VOP3, { 0x292, 0x32F } },  /* per llvm-mc v_trig_preop_f64 */
    [I_FRMAN]   = { "v_frexp_mant_f32",     F_VOP1, { 0x34,  0x40  } },
    [I_FRMAND]  = { "v_frexp_mant_f64",     F_VOP1, { 0x31,  0x3D  } },
    [I_FREXP]   = { "v_frexp_exp_i32_f32",  F_VOP1, { 0x33,  0x3F  } },
    [I_FREXPD]  = { "v_frexp_exp_i32_f64",  F_VOP1, { 0x30,  0x3C  } },
    [I_WBL2]    = { "buffer_wbl2",          F_RAW,  { 0,     0     } },
    [I_INV]     = { "buffer_inv",           F_RAW,  { 1,     1     } },
    [I_GL1]     = { "buffer_gl1_inv",       F_RAW,  { 2,     2     } },
    [I_GL0]     = { "buffer_gl0_inv",       F_RAW,  { 3,     3     } },
    [I_MM16F]   = { "v_mfma_f32_16x16x4_f32",   F_MAI, { 0x45, 0xFFFF } },
    [I_MM32F]   = { "v_mfma_f32_32x32x2_f32",   F_MAI, { 0x44, 0xFFFF } },
    [I_MM16H]   = { "v_mfma_f32_16x16x16_f16",  F_MAI, { 0x4D, 0xFFFF } },
    [I_MM32H]   = { "v_mfma_f32_32x32x8_f16",   F_MAI, { 0x4C, 0xFFFF } },
    [I_MM16B]   = { "v_mfma_f32_16x16x16_bf16", F_MAI, { 0x61, 0xFFFF } },
    [I_MM32B]   = { "v_mfma_f32_32x32x8_bf16",  F_MAI, { 0x60, 0xFFFF } },
    [I_MM16I]   = { "v_mfma_i32_16x16x32_i8",   F_MAI, { 0x57, 0xFFFF } },
    [I_MM32I]   = { "v_mfma_i32_32x32x16_i8",   F_MAI, { 0x56, 0xFFFF } },
    [I_WM16H]   = { "v_wmma_f32_16x16x16_f16",  F_WMMA, { 0xFFFF, 0x40 } },
    [I_WM16B]   = { "v_wmma_f32_16x16x16_bf16", F_WMMA, { 0xFFFF, 0x41 } },
    [I_WM16I]   = { "v_wmma_i32_16x16x16_iu8",  F_WMMA, { 0xFFFF, 0x44 } },
    [I_VNOP]    = { "v_nop",                    F_VOP1, { 0x00, 0x00 } },
};

static const uint32_t rawdw[4] = {
    0xE0A08000u, 0xE0A48000u, 0xE0B00000u, 0xE0AC0000u
};

/* ---- Words ---- */

static void fail(lt_amod_t *a, lt_res_t r)
{
    if (a->nerr == 0u) a->res = r;
    a->nerr++;
}

static void nope(lt_amod_t *a, uint16_t c, lt_res_t r, const char *w,
                 uint32_t at)
{
    lt_wput(c, r, w, at, 0u, 0u);
    fail(a, r);
}

static void dw(lt_amod_t *a, uint32_t v)
{
    if (a->clen + 4u > LT_MAX_ACODE) {
        nope(a, LT_W_CODEFULL, LT_EFULL, NULL, 0u);
        return;
    }
    a->code[a->clen]      = (uint8_t)v;
    a->code[a->clen + 1u] = (uint8_t)(v >> 8);
    a->code[a->clen + 2u] = (uint8_t)(v >> 16);
    a->code[a->clen + 3u] = (uint8_t)(v >> 24);
    a->clen += 4u;
}

static uint32_t opc(const lt_amod_t *a, ins_t k)
{
    return ins[k].op[a->t11];
}

static uint32_t imm(lt_amod_t *a, int64_t v)
{
    if (v >= 0 && v <= 64)   return O_ZERO + (uint32_t)v;
    if (v >= -16 && v <= -1) return 192u + (uint32_t)(-v);
    a->lit = (uint32_t)(uint64_t)v;
    return O_LIT;
}

/* ---- Wait states ---- */

/* hc counts them, one an instruction and n + 1 for s_nop n. hs and hv say
   when the vector unit last finished writing a register. A jump brings
   enough scalar work of its own to clear every row here. */

static void hgap(lt_amod_t *a, uint32_t at)
{
    uint32_t n = at - a->hc;

    assert(a != NULL);
    assert(a->hc >= at || n <= 5u);

    if (a->t11 != 0u || a->hc >= at) return;
    dw(a, 0xBF800000u | (n - 1u));
    a->hc = at;
}

static void hsrd(lt_amod_t *a, uint32_t s, uint32_t n)
{
    assert(a != NULL);
    assert(n <= 5u);

    if (s < 128u) hgap(a, a->hs[s] + n);
}

static void hswr(lt_amod_t *a, uint32_t s, uint32_t n)
{
    assert(a != NULL);
    assert(s + n <= 128u);

    a->hc++;
    for (uint32_t k = 0; k < n; k++) a->hs[s + k] = a->hc;
}

static void hvwr(lt_amod_t *a, uint32_t v)
{
    assert(a != NULL);
    assert(v < LT_MAX_AVGPR);

    a->hc++;
    a->hv[v]      = a->hc;
    a->hv[v + 1u] = a->hc;
}

static void hlane(lt_amod_t *a, uint32_t s0)
{
    assert(a != NULL);
    assert(s0 < O_VG + LT_MAX_AVGPR);

    /* per cdna3-isa 4.5 table 10 */
    if (s0 >= O_VG) hgap(a, a->hv[s0 - O_VG] + 1u);
}

static void sop1(lt_amod_t *a, ins_t k, uint32_t sd, uint32_t s0)
{
    dw(a, 0xBE800000u | (sd << 16) | (opc(a, k) << 8) | s0);
    if (s0 == O_LIT) dw(a, a->lit);
    a->hc++;
}

static void sop2(lt_amod_t *a, ins_t k, uint32_t sd, uint32_t s0, uint32_t s1)
{
    dw(a, 0x80000000u | (opc(a, k) << 23) | (sd << 16) | (s1 << 8) | s0);
    if (s0 == O_LIT || s1 == O_LIT) dw(a, a->lit);
    a->hc++;
}

static void sopc(lt_amod_t *a, ins_t k, uint32_t s0, uint32_t s1)
{
    dw(a, 0xBF000000u | (opc(a, k) << 16) | (s1 << 8) | s0);
    a->hc++;
}

static void sopp(lt_amod_t *a, ins_t k, uint32_t simm)
{
    dw(a, 0xBF800000u | (opc(a, k) << 16) | (simm & 0xFFFFu));
    a->hc += (k == I_NOP) ? (simm & 15u) + 1u : 1u;
}

static void sopk(lt_amod_t *a, ins_t k, uint32_t sd, uint32_t simm)
{
    dw(a, 0xB0000000u | (opc(a, k) << 23) | (sd << 16) | (simm & 0xFFFFu));
    a->hc++;
}

static void smem(lt_amod_t *a, ins_t k, uint32_t sd, uint32_t sb, uint32_t off)
{
    if (!a->t11) {
        dw(a, 0xC0000000u | (opc(a, k) << 18) | (1u << 17) | (sd << 6) | sb);
        dw(a, off & 0x1FFFFFu);
    } else {
        dw(a, 0xF4000000u | (opc(a, k) << 18) | (sd << 6) | sb);
        dw(a, (O_NULL << 25) | (off & 0x1FFFFFu));
    }
    a->hc++;
}

static void vop1(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t s0)
{
    if (k == I_RDFL) hlane(a, s0);
    else             hsrd(a, s0, 2u);
    dw(a, 0x7E000000u | (vd << 17) | (opc(a, k) << 9) | s0);
    if (s0 == O_LIT) dw(a, a->lit);
    if (k == I_RDFL) hswr(a, vd, 1u);
    else             hvwr(a, vd);
}

static void vop2(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t s0, uint32_t v1)
{
    int co = (k == I_ADDCO9 || k == I_SUBCO9 || k == I_ADDC || k == I_SUBC);

    hsrd(a, s0, 2u);
    /* per llvm-amdgpu hasVDecCoExecHazard */
    if (k == I_CND || k == I_ADDC || k == I_SUBC) hsrd(a, O_VCC, 2u);
    dw(a, (opc(a, k) << 25) | (vd << 17) | (v1 << 9) | s0);
    if (s0 == O_LIT) dw(a, a->lit);
    hvwr(a, vd);
    if (co) { a->hs[O_VCC] = a->hc; a->hs[O_VCC + 1u] = a->hc; }
}

static void vopc(lt_amod_t *a, uint32_t op, uint32_t s0, uint32_t v1)
{
    hsrd(a, s0, 2u);
    dw(a, 0x7C000000u | (op << 17) | (v1 << 9) | s0);
    if (s0 == O_LIT) dw(a, a->lit);
    hswr(a, O_VCC, 2u);
}

static void vop3(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t s0, uint32_t s1,
                 uint32_t s2, uint32_t neg)
{
    if (k == I_RDLANE) { hlane(a, s0); hsrd(a, s1, 4u); }
    if (k == I_DFMAS || k == I_DFMASD) hsrd(a, O_VCC, 4u);
    if (k == I_CND3) hsrd(a, s2 + 1u, 2u);
    hsrd(a, s0, 2u);
    hsrd(a, s1, 2u);
    hsrd(a, s2, 2u);
    dw(a, (a->t11 ? 0xD4000000u : 0xD0000000u) | (opc(a, k) << 16) | vd);
    dw(a, (neg << 29) | (s2 << 18) | (s1 << 9) | s0);
    if (k == I_RDLANE) hswr(a, vd, 1u);
    else               hvwr(a, vd);
}

static void vop3c(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t s0, uint32_t s1)
{
    hsrd(a, s0, 2u);
    hsrd(a, s1, 2u);
    dw(a, (a->t11 ? 0xD4008000u : 0xD0008000u) | (opc(a, k) << 16) | vd);
    dw(a, (s1 << 9) | s0);
    hvwr(a, vd);
}

static void vop3b(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t s0, uint32_t s1)
{
    dw(a, 0xD4000000u | (opc(a, k) << 16) | (O_VCC << 8) | vd);
    dw(a, (s1 << 9) | s0);
    hswr(a, O_VCC, 2u);
}

static void dscale(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t s0,
                   uint32_t s1, uint32_t s2)
{
    assert(a != NULL);
    assert(vd < 256u);

    dw(a, (a->t11 ? 0xD4000000u : 0xD0000000u) | (opc(a, k) << 16)
          | (O_VCC << 8) | vd);
    dw(a, (s2 << 18) | (s1 << 9) | s0);
    hvwr(a, vd);
    a->hs[O_VCC]      = a->hc;
    a->hs[O_VCC + 1u] = a->hc;
}

static void flat(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t va, uint32_t vdata,
                 uint32_t glc)
{
    uint32_t seg = a->flat ? 0u : 2u;
    uint32_t sa  = a->t11 ? O_NULL : (a->flat ? 0u : 0x7Fu);

    if (!a->t11) dw(a, 0xDC000000u | (opc(a, k) << 18) | (glc << 16) | (seg << 14));
    else         dw(a, 0xDC000000u | (opc(a, k) << 18) | (seg << 16) | (glc << 14));
    dw(a, (vd << 24) | (sa << 16) | (vdata << 8) | va);
    a->hc++;
}

static void ds(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t va, uint32_t vdata)
{
    dw(a, 0xD8000000u | (opc(a, k) << (a->t11 ? 18 : 17)));
    dw(a, (vd << 24) | (vdata << 8) | va);
    a->hc++;
}

static void mai(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t s0, uint32_t s1,
                uint32_t s2)
{
    assert(a != NULL);
    assert(vd < 256u && s2 >= O_VG);

    /* per cdna3-isa 13.3.6.1 */
    dw(a, 0xD3800000u | (opc(a, k) << 16) | vd);
    dw(a, (s2 << 18) | (s1 << 9) | s0);
    a->hc++;
}

static void wmma(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t s0, uint32_t s1,
                 uint32_t s2, uint32_t ng)
{
    assert(a != NULL);
    assert(vd < 256u && s2 >= O_VG);

    /* per llvm-mc gfx1100 */
    dw(a, 0xCC004000u | (opc(a, k) << 16) | vd);
    dw(a, 0x18000000u | ng | (s2 << 18) | (s1 << 9) | s0);
}

static void raw(lt_amod_t *a, ins_t k)
{
    dw(a, rawdw[opc(a, k) & 3u]);
    dw(a, 0u);
    a->hc++;
}

/* ---- Operands ---- */

static uint32_t vr(lt_amod_t *a, int32_t v)
{
    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL || a->vreg[v] < 0) {
        nope(a, LT_W_NOSLOT, LT_EBAD, NULL, 0u);
        return avr(a, V_T);
    }
    return (uint32_t)a->vreg[v];
}

static void co(lt_amod_t *a, uint32_t d, uint32_t s0, uint32_t v1, int sub)
{
    if (!a->t11) vop2(a, sub ? I_SUBCO9 : I_ADDCO9, d, s0, v1);
    else         vop3b(a, sub ? I_SUBCO : I_ADDCO, d, s0, O_VG + v1);
}

static void ci(lt_amod_t *a, uint32_t d, uint32_t s0, uint32_t v1, int sub)
{
    vop2(a, sub ? I_SUBC : I_ADDC, d, s0, v1);
}

static uint32_t vo(lt_amod_t *a, int32_t v)
{
    return O_VG + vr(a, v);
}

static int is64(const lt_amod_t *a, int32_t v)
{
    return v >= 0 && (uint32_t)v < LT_MAX_BVAL && lt_itbits(a->vt[v]) == 64u;
}

static uint32_t vhi(lt_amod_t *a, int32_t v)
{
    if (is64(a, v)) return vr(a, v) + 1u;
    vop1(a, I_MOV, avr(a, V_T), O_ZERO);
    return avr(a, V_T);
}

static void smov(lt_amod_t *a, uint32_t sd, uint32_t s0)
{
    sop1(a, a->w64 ? I_SMOV64 : I_SMOV32, sd, s0);
}

static void sor(lt_amod_t *a, uint32_t sd, uint32_t s0, uint32_t s1)
{
    sop2(a, a->w64 ? I_SOR64 : I_SOR32, sd, s0, s1);
}

static void sandn(lt_amod_t *a, uint32_t sd, uint32_t s0, uint32_t s1)
{
    sop2(a, a->w64 ? I_SANDN64 : I_SANDN32, sd, s0, s1);
}

static void wait(lt_amod_t *a)
{
    sopp(a, I_WAIT, a->t11 ? 0x0007u : 0x0070u);
}

static void trans(lt_amod_t *a, ins_t k, uint32_t vd, uint32_t s0)
{
    vop1(a, k, vd, s0);
    if (a->t11) sopp(a, I_DEPCTR, 0x0FFFu);
    else        sopp(a, I_NOP, 0u);
}

static uint32_t cbase(const lt_amod_t *a, uint32_t ty)
{
    static const uint16_t b9[6]  = { 0x40, 0x60, 0xC0, 0xC8, 0xE0, 0xE8 };
    static const uint16_t b11[6] = { 0x10, 0x20, 0x40, 0x48, 0x50, 0x58 };
    lt_itcls_t c = lt_itcls(ty);
    uint32_t   w = (lt_itbits(ty) == 64u) ? 1u : 0u;
    uint32_t   i;

    if (c == LT_TC_FLOAT)     i = w;
    else if (c == LT_TC_SINT) i = 2u + 2u * w;
    else                      i = 3u + 2u * w;
    return a->t11 ? b11[i] : b9[i];
}

static void vne0(lt_amod_t *a, int32_t p)
{
    vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 5u, O_ZERO, vr(a, p));
}

static void narrow(lt_amod_t *a, uint32_t vd, uint32_t ty)
{
    uint32_t w = lt_itbits(ty);

    if (w == 0u || w >= 32u) return;
    if (w == 1u) { vop2(a, I_AND, vd, O_ONE, vd); return; }
    if (lt_itcls(ty) == LT_TC_SINT) {
        vop3(a, I_BFEI, vd, O_VG + vd, O_ZERO, imm(a, (int64_t)w), 0u);
        return;
    }
    vop2(a, I_AND, vd, imm(a, (w == 8u) ? 0xFF : 0xFFFF), vd);
}

static int half(uint32_t ty)
{
    if (lt_itcls(ty) != LT_TC_FLOAT || lt_itbits(ty) != 16u) return 0;
    return (ty == (uint32_t)LT_IT_BF16) ? 2 : 1;
}

static void qnan(lt_amod_t *a, uint32_t d, int w)
{
    vopc(a, cbase(a, (uint32_t)(w ? LT_IT_F64 : LT_IT_F32)) + 8u,
         O_VG + d, d);
    if (!w) {
        vop1(a, I_MOV, avr(a, V_T), imm(a, 0x7FC00000));
        vop2(a, I_CND, d, O_VG + d, avr(a, V_T));
        return;
    }
    vop1(a, I_MOV, avr(a, V_T), O_ZERO);
    vop2(a, I_CND, d, O_VG + d, avr(a, V_T));
    vop1(a, I_MOV, avr(a, V_T), imm(a, 0x7FF80000));
    vop2(a, I_CND, d + 1u, O_VG + d + 1u, avr(a, V_T));
}

/* ---- Half precision ---- */

static void hwide(lt_amod_t *a, uint32_t d, int32_t v, int k)
{
    assert(k == 1 || k == 2);

    if (k == 2) vop2(a, I_SHL, d, imm(a, 16), vr(a, v));
    else        vop3(a, I_CVTFH, d, vo(a, v), 0u, 0u, 0u);
}

static void hnarr(lt_amod_t *a, uint32_t d, uint32_t s, int k)
{
    assert(k == 1 || k == 2);
    assert(s < 256u);

    if (k != 2) { vop3(a, I_CVTHF, d, O_VG + s, 0u, 0u, 0u); return; }
    vop2(a, I_SHR, avr(a, V_T), imm(a, 16), s);
    vop2(a, I_AND, avr(a, V_T), O_ONE, avr(a, V_T));
    vop2(a, I_ADD, d, imm(a, 0x7FFF), s);
    vop2(a, I_ADD, d, O_VG + avr(a, V_T), d);
    vop2(a, I_SHR, d, imm(a, 16), d);
}

static void hqnan(lt_amod_t *a, uint32_t d, int k)
{
    assert(k == 1 || k == 2);
    assert(d < 256u);

    vop2(a, I_AND, avr(a, V_T), imm(a, 0x7FFF), d);
    vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 1u,
         imm(a, (k == 2) ? 0x7F80 : 0x7C00), avr(a, V_T));
    vop1(a, I_MOV, avr(a, V_T), imm(a, (k == 2) ? 0x7FC0 : 0x7E00));
    vop2(a, I_CND, d, O_VG + d, avr(a, V_T));
}

static void hbit(lt_amod_t *a, const lt_bin_t *n, int k)
{
    uint32_t d = vr(a, n->a[0]);
    uint32_t x = vr(a, n->a[1]);

    assert(a != NULL && n != NULL);
    assert(k == 1 || k == 2);

    if (n->op == (uint8_t)LT_IR_FNEG) {
        vop2(a, I_XOR, d, imm(a, 0x8000), x);
    } else if (n->op == (uint8_t)LT_IR_FABS) {
        vop2(a, I_AND, d, imm(a, 0x7FFF), x);
    } else {
        vop2(a, I_AND, avr(a, V_A), imm(a, 0x7FFF), x);
        vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 3u,
             imm(a, (k == 2) ? 0x0080 : 0x0400), avr(a, V_A));
        vop2(a, I_AND, avr(a, V_B), imm(a, 0x8000), x);
        vop2(a, I_CND, d, O_VG + avr(a, V_B), x);
    }
    narrow(a, d, n->ty);
}

static void mov2(lt_amod_t *a, uint32_t vd, uint32_t vs)
{
    vop1(a, I_MOV, vd, O_VG + vs);
    vop1(a, I_MOV, vd + 1u, O_VG + vs + 1u);
}

/* ---- Integer ---- */

static void add64(lt_amod_t *a, uint32_t d, int32_t x, int32_t y, int sub)
{
    uint32_t xl = vo(a, x), yl = vr(a, y);
    uint32_t xh = O_VG + vhi(a, x), yh = vhi(a, y);

    co(a, d, xl, yl, sub);
    ci(a, d + 1u, xh, yh, sub);
}

static void mulh64(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d  = vr(a, n->a[0]);
    uint32_t xl = vo(a, n->a[1]), yl = vo(a, n->a[2]);
    uint32_t xh = O_VG + vhi(a, n->a[1]), yh = O_VG + vhi(a, n->a[2]);
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);

    vop3(a, I_MULHU, avr(a, V_A), xl, yl, 0u, 0u);
    vop3(a, I_MULLO, avr(a, V_B), xl, yh, 0u, 0u);
    co(a, avr(a, V_A), O_VG + avr(a, V_B), avr(a, V_A), 0);
    vop3(a, I_MULHU, avr(a, V_C), xl, yh, 0u, 0u);
    ci(a, avr(a, V_C), O_ZERO, avr(a, V_C), 0);
    vop3(a, I_MULLO, avr(a, V_B), xh, yl, 0u, 0u);
    co(a, avr(a, V_A), O_VG + avr(a, V_B), avr(a, V_A), 0);
    vop3(a, I_MULHU, avr(a, V_B), xh, yl, 0u, 0u);
    ci(a, avr(a, V_C), O_VG + avr(a, V_B), avr(a, V_C), 0);
    vop3(a, I_CND3, avr(a, V_A), O_ZERO, O_ONE, O_VCC, 0u);
    vop3(a, I_MULLO, avr(a, V_B), xh, yh, 0u, 0u);
    co(a, avr(a, V_C), O_VG + avr(a, V_B), avr(a, V_C), 0);
    vop3(a, I_MULHU, avr(a, V_C) + 1u, xh, yh, 0u, 0u);
    ci(a, avr(a, V_C) + 1u, O_VG + avr(a, V_A), avr(a, V_C) + 1u, 0);
    for (uint32_t k = 0; sg && k < 2u; k++) {
        int32_t  s = n->a[1 + k], o = n->a[2 - k];
        uint32_t ol = vr(a, o);

        if (!is64(a, s)) continue;
        vop2(a, I_SAR, avr(a, V_A), imm(a, 31), vr(a, s) + 1u);
        vop2(a, I_AND, avr(a, V_B), O_VG + avr(a, V_A), ol);
        co(a, avr(a, V_C), O_VG + avr(a, V_C), avr(a, V_B), 1);
        if (is64(a, o)) vop2(a, I_AND, avr(a, V_B), O_VG + avr(a, V_A), ol + 1u);
        else            vop1(a, I_MOV, avr(a, V_B), O_ZERO);
        ci(a, avr(a, V_C) + 1u, O_VG + avr(a, V_C) + 1u, avr(a, V_B), 1);
    }
    mov2(a, d, avr(a, V_C));
}

static void mul64(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t xl = vo(a, n->a[1]), yl = vr(a, n->a[2]);

    vop3(a, I_MULLO, avr(a, V_A), xl, O_VG + yl, 0u, 0u);
    vop3(a, I_MULHU, avr(a, V_A) + 1u, xl, O_VG + yl, 0u, 0u);
    vop3(a, I_MULLO, avr(a, V_T), xl, O_VG + vhi(a, n->a[2]), 0u, 0u);
    vop2(a, I_ADD, avr(a, V_A) + 1u, O_VG + avr(a, V_T), avr(a, V_A) + 1u);
    vop3(a, I_MULLO, avr(a, V_T), O_VG + vhi(a, n->a[1]), O_VG + yl, 0u, 0u);
    vop2(a, I_ADD, avr(a, V_A) + 1u, O_VG + avr(a, V_T), avr(a, V_A) + 1u);
    mov2(a, vr(a, n->a[0]), avr(a, V_A));
}

static void alu64(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);
    int32_t  x = n->a[1], y = n->a[2];
    ins_t    k;

    switch (n->op) {
    case LT_IR_IADD: case LT_IR_ISUB:
        add64(a, avr(a, V_A), x, y, n->op == (uint8_t)LT_IR_ISUB);
        mov2(a, d, avr(a, V_A));
        return;
    case LT_IR_IMUL:  mul64(a, n);  return;
    case LT_IR_IMULH: mulh64(a, n); return;
    case LT_IR_BAND: k = I_AND; break;
    case LT_IR_BOR:  k = I_OR;  break;
    case LT_IR_BXOR: k = I_XOR; break;
    case LT_IR_BSHL: vop3(a, I_SHL64, d, vo(a, y), vo(a, x), 0u, 0u); return;
    case LT_IR_BSHR: vop3(a, I_SHR64, d, vo(a, y), vo(a, x), 0u, 0u); return;
    case LT_IR_BSAR: vop3(a, I_SAR64, d, vo(a, y), vo(a, x), 0u, 0u); return;
    case LT_IR_IMIN: case LT_IR_IMAX:
        vopc(a, cbase(a, n->ty)
                + ((n->op == (uint8_t)LT_IR_IMIN) ? 1u : 4u), vo(a, x), vr(a, y));
        vop2(a, I_CND, d, vo(a, y), vr(a, x));
        vop2(a, I_CND, d + 1u, O_VG + vhi(a, y), vhi(a, x));
        return;
    case LT_IR_FADD: vop3(a, I_FADDD, d, vo(a, x), vo(a, y), 0u, 0u); return;
    case LT_IR_FSUB: vop3(a, I_FADDD, d, vo(a, x), vo(a, y), 0u, 2u); return;
    case LT_IR_FMUL: vop3(a, I_FMULD, d, vo(a, x), vo(a, y), 0u, 0u); return;
    case LT_IR_FMIN: vop3(a, I_FMIND, d, vo(a, x), vo(a, y), 0u, 0u); return;
    case LT_IR_FMAX: vop3(a, I_FMAXD, d, vo(a, x), vo(a, y), 0u, 0u); return;
    default:
        nope(a, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    vop2(a, k, d, vo(a, x), vr(a, y));
    vop2(a, k, d + 1u, O_VG + vhi(a, x), vhi(a, y));
}

static void shift(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);
    uint32_t w = lt_itbits(n->ty);
    ins_t    k = (n->op == (uint8_t)LT_IR_BSHL) ? I_SHL
               : (n->op == (uint8_t)LT_IR_BSHR) ? I_SHR : I_SAR;

    if (w >= 32u) {
        vop2(a, k, d, vo(a, n->a[2]), vr(a, n->a[1]));
        narrow(a, d, n->ty);
        return;
    }
    vop2(a, I_AND, avr(a, V_T), imm(a, (int64_t)w - 1), vr(a, n->a[2]));
    if (n->op == (uint8_t)LT_IR_BSHR)
        vop3(a, I_BFEU, avr(a, V_C), vo(a, n->a[1]), O_ZERO, imm(a, (int64_t)w), 0u);
    else if (n->op == (uint8_t)LT_IR_BSAR)
        vop3(a, I_BFEI, avr(a, V_C), vo(a, n->a[1]), O_ZERO, imm(a, (int64_t)w), 0u);
    else
        vop1(a, I_MOV, avr(a, V_C), vo(a, n->a[1]));
    vop2(a, k, d, O_VG + avr(a, V_T), avr(a, V_C));
    narrow(a, d, n->ty);
}

static void alu(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);
    int      s = (lt_itcls(n->ty) == LT_TC_SINT);
    ins_t    k;

    switch (n->op) {
    case LT_IR_IADD: k = I_ADD; break;
    case LT_IR_ISUB: k = I_SUB; break;
    case LT_IR_BAND: k = I_AND; break;
    case LT_IR_BOR:  k = I_OR;  break;
    case LT_IR_BXOR: k = I_XOR; break;
    case LT_IR_IMIN: k = s ? I_MINI : I_MINU; break;
    case LT_IR_IMAX: k = s ? I_MAXI : I_MAXU; break;
    case LT_IR_FADD: k = I_FADD; break;
    case LT_IR_FSUB: k = I_FSUB; break;
    case LT_IR_FMUL: k = I_FMUL; break;
    case LT_IR_FMIN: k = I_FMIN; break;
    case LT_IR_FMAX: k = I_FMAX; break;
    case LT_IR_IMUL:
        vop3(a, I_MULLO, d, vo(a, n->a[1]), vo(a, n->a[2]), 0u, 0u);
        narrow(a, d, n->ty);
        return;
    case LT_IR_IMULH:
        vop3(a, s ? I_MULHI : I_MULHU, d, vo(a, n->a[1]), vo(a, n->a[2]), 0u, 0u);
        return;
    default:
        nope(a, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    vop2(a, k, d, vo(a, n->a[1]), vr(a, n->a[2]));
    narrow(a, d, n->ty);
}

static void udivc(lt_amod_t *a, uint32_t x, uint32_t y)
{
    vop1(a, I_CVTFU, avr(a, V_T), O_VG + y);
    trans(a, I_RCPIF, avr(a, V_T), O_VG + avr(a, V_T));
    vop2(a, I_FMUL, avr(a, V_T), imm(a, 0x4F7FFFFE), avr(a, V_T));
    vop1(a, I_CVTUF, avr(a, V_A), O_VG + avr(a, V_T));
    vop2(a, I_SUB, avr(a, V_B), O_ZERO, y);
    vop3(a, I_MULLO, avr(a, V_B), O_VG + avr(a, V_B), O_VG + avr(a, V_A), 0u, 0u);
    vop3(a, I_MULHU, avr(a, V_B), O_VG + avr(a, V_A), O_VG + avr(a, V_B), 0u, 0u);
    vop2(a, I_ADD, avr(a, V_A), O_VG + avr(a, V_A), avr(a, V_B));
    vop3(a, I_MULHU, avr(a, V_A), O_VG + x, O_VG + avr(a, V_A), 0u, 0u);
    vop3(a, I_MULLO, avr(a, V_B), O_VG + avr(a, V_A), O_VG + y, 0u, 0u);
    vop2(a, I_SUB, avr(a, V_A) + 1u, O_VG + x, avr(a, V_B));
    for (uint32_t k = 0; k < 2u; k++) {
        vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 6u, O_VG + avr(a, V_A) + 1u, y);
        vop2(a, I_ADD, avr(a, V_B), O_ONE, avr(a, V_A));
        vop2(a, I_CND, avr(a, V_A), O_VG + avr(a, V_A), avr(a, V_B));
        vop2(a, I_SUB, avr(a, V_B), O_VG + avr(a, V_A) + 1u, y);
        vop2(a, I_CND, avr(a, V_A) + 1u, O_VG + avr(a, V_A) + 1u, avr(a, V_B));
    }
}

static void udv64(lt_amod_t *a, uint32_t dl)
{
    uint32_t top;

    assert(a != NULL);
    assert(dl < 256u);

    vop1(a, I_MOV, avr(a, V_B), O_ZERO);
    vop1(a, I_MOV, avr(a, V_B) + 1u, O_ZERO);
    sop1(a, I_SMOV32, S_A, imm(a, 64));
    top = a->clen;
    vop3(a, I_SHL64, avr(a, V_B), O_ONE, O_VG + avr(a, V_B), 0u, 0u);
    vop2(a, I_SHR, avr(a, V_C), imm(a, 31), avr(a, V_A) + 1u);
    vop2(a, I_OR, avr(a, V_B), O_VG + avr(a, V_C), avr(a, V_B));
    vop3(a, I_SHL64, avr(a, V_A), O_ONE, O_VG + avr(a, V_A), 0u, 0u);
    co(a, avr(a, V_C), O_VG + avr(a, V_B), dl, 1);
    ci(a, avr(a, V_C) + 1u, O_VG + avr(a, V_B) + 1u, dl + 1u, 1);
    vop2(a, I_CND, avr(a, V_B), O_VG + avr(a, V_C), avr(a, V_B));
    vop2(a, I_CND, avr(a, V_B) + 1u, O_VG + avr(a, V_C) + 1u, avr(a, V_B) + 1u);
    vop3(a, I_CND3, avr(a, V_C), O_ONE, O_ZERO, O_VCC, 0u);
    vop2(a, I_OR, avr(a, V_A), O_VG + avr(a, V_C), avr(a, V_A));
    sop2(a, I_SSUB32, S_A, S_A, O_ONE);
    sopc(a, I_SCMP32, S_A, O_ZERO);
    sopp(a, I_SCC1, (uint32_t)(((int32_t)top - (int32_t)(a->clen + 4u)) / 4));
}

static void neg64(lt_amod_t *a, uint32_t d, uint32_t m)
{
    vop2(a, I_XOR, d, O_VG + m, d);
    vop2(a, I_XOR, d + 1u, O_VG + m, d + 1u);
    co(a, d, O_VG + d, m, 1);
    ci(a, d + 1u, O_VG + d + 1u, m, 1);
}

static void dvm64(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);
    int32_t  x = n->a[1], y = n->a[2];
    int      rem = (n->op == (uint8_t)LT_IR_IREM);
    int      sg  = (lt_itcls(n->ty) == LT_TC_SINT);
    uint32_t r   = rem ? avr(a, V_B) : avr(a, V_A);

    vop1(a, I_MOV, d, vo(a, y));
    vop1(a, I_MOV, d + 1u, O_VG + vhi(a, y));
    vop1(a, I_MOV, avr(a, V_A), vo(a, x));
    vop1(a, I_MOV, avr(a, V_A) + 1u, O_VG + vhi(a, x));
    if (sg) {
        vop2(a, I_SAR, avr(a, V_C), imm(a, 31), d + 1u);
        vop2(a, I_SAR, avr(a, V_C) + 1u, imm(a, 31), avr(a, V_A) + 1u);
        neg64(a, d, avr(a, V_C));
        neg64(a, avr(a, V_A), avr(a, V_C) + 1u);
        if (rem) vop1(a, I_MOV, avr(a, V_T), O_VG + avr(a, V_C) + 1u);
        else     vop2(a, I_XOR, avr(a, V_T), O_VG + avr(a, V_C), avr(a, V_C) + 1u);
    }
    udv64(a, d);
    if (sg) neg64(a, r, avr(a, V_T));
    vop1(a, I_MOV, avr(a, V_C), O_ZERO);
    vopc(a, cbase(a, (uint32_t)LT_IT_U64) + 2u, O_ZERO, d);
    vop2(a, I_CND, d, O_VG + r, avr(a, V_C));
    vop2(a, I_CND, d + 1u, O_VG + r + 1u, avr(a, V_C));
}

static void divmod(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]), x = vr(a, n->a[1]), y = vr(a, n->a[2]);
    int      rem = (n->op == (uint8_t)LT_IR_IREM);
    uint32_t r;

    if (lt_itbits(n->ty) == 64u) { dvm64(a, n); return; }

    if (lt_itcls(n->ty) == LT_TC_SINT) {
        vop2(a, I_SAR, avr(a, V_T), imm(a, 31), y);
        vop2(a, I_ADD, avr(a, V_C), O_VG + y, avr(a, V_T));
        vop2(a, I_XOR, avr(a, V_C), O_VG + avr(a, V_C), avr(a, V_T));
        vop2(a, I_SAR, avr(a, V_C) + 1u, imm(a, 31), x);
        vop2(a, I_ADD, avr(a, V_B) + 1u, O_VG + x, avr(a, V_C) + 1u);
        vop2(a, I_XOR, avr(a, V_B) + 1u, O_VG + avr(a, V_B) + 1u, avr(a, V_C) + 1u);
        if (!rem) vop2(a, I_XOR, avr(a, V_C) + 1u, O_VG + avr(a, V_C) + 1u, avr(a, V_T));
        udivc(a, avr(a, V_B) + 1u, avr(a, V_C));
        r = rem ? avr(a, V_A) + 1u : avr(a, V_A);
        vop2(a, I_XOR, r, O_VG + r, avr(a, V_C) + 1u);
        vop2(a, I_SUB, r, O_VG + r, avr(a, V_C) + 1u);
    } else {
        udivc(a, x, y);
        r = rem ? avr(a, V_A) + 1u : avr(a, V_A);
    }
    vop1(a, I_MOV, avr(a, V_T), O_ZERO);
    vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 2u, O_ZERO, y);
    vop2(a, I_CND, d, O_VG + r, avr(a, V_T));
    narrow(a, d, n->ty);
}

static void wbits(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);
    int32_t  x = n->a[1];
    uint32_t h = vhi(a, x);

    switch (n->op) {
    case LT_IR_BPOPC:
        vop3(a, I_BCNT, avr(a, V_B), vo(a, x), O_ZERO, 0u, 0u);
        vop3(a, I_BCNT, d, O_VG + h, O_VG + avr(a, V_B), 0u, 0u);
        break;
    case LT_IR_BBREV:
        vop1(a, I_BREV, avr(a, V_B), O_VG + h);
        vop1(a, I_BREV, d + 1u, vo(a, x));
        vop1(a, I_MOV, d, O_VG + avr(a, V_B));
        return;
    default:
        vop1(a, I_CLZ, avr(a, V_B), O_VG + h);
        vop2(a, I_MINU, avr(a, V_B), imm(a, 32), avr(a, V_B));
        vop1(a, I_CLZ, avr(a, V_C), vo(a, x));
        vop2(a, I_MINU, avr(a, V_C), imm(a, 32), avr(a, V_C));
        vop2(a, I_ADD, avr(a, V_C), imm(a, 32), avr(a, V_C));
        vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 5u, O_ZERO, h);
        vop2(a, I_CND, d, O_VG + avr(a, V_C), avr(a, V_B));
        break;
    }
    vop1(a, I_MOV, d + 1u, O_ZERO);
}

static void nbits(lt_amod_t *a, const lt_bin_t *n, uint32_t w)
{
    uint32_t d = vr(a, n->a[0]);
    uint32_t x = vo(a, n->a[1]);

    if (w == 0u) w = 32u;
    if (w < 32u) {
        vop3(a, I_BFEU, avr(a, V_T), x, O_ZERO, imm(a, (int64_t)w), 0u);
        x = O_VG + avr(a, V_T);
    }
    if (n->op == (uint8_t)LT_IR_BPOPC) {
        vop3(a, I_BCNT, d, x, O_ZERO, 0u, 0u);
        return;
    }
    if (n->op == (uint8_t)LT_IR_BCLZ) {
        vop1(a, I_CLZ, d, x);
        vop2(a, I_MINU, d, imm(a, 32), d);
        if (w < 32u) vop2(a, I_ADD, d, imm(a, -(int64_t)(32u - w)), d);
        return;
    }
    vop1(a, I_BREV, d, x);
    if (w < 32u) vop2(a, I_SHR, d, imm(a, (int64_t)(32u - w)), d);
}

static void unop(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);
    int32_t  x = n->a[1];
    int      w = (lt_itbits(n->ty) == 64u);

    switch (n->op) {
    case LT_IR_INEG:
        if (!w) { vop2(a, I_SUB, d, O_ZERO, vr(a, x)); break; }
        if (!a->t11) vop2(a, I_SUBCO9, avr(a, V_A), O_ZERO, vr(a, x));
        else         vop3b(a, I_SUBCO, avr(a, V_A), O_ZERO, vo(a, x));
        vop2(a, I_SUBC, avr(a, V_A) + 1u, O_ZERO, vhi(a, x));
        mov2(a, d, avr(a, V_A));
        return;
    case LT_IR_BNOT:
        vop1(a, I_NOT, d, vo(a, x));
        if (w) vop1(a, I_NOT, d + 1u, O_VG + vhi(a, x));
        break;
    case LT_IR_MOV:
        vop1(a, I_MOV, d, vo(a, x));
        if (w) vop1(a, I_MOV, d + 1u, O_VG + vhi(a, x));
        break;
    case LT_IR_BPOPC: case LT_IR_BCLZ: case LT_IR_BBREV:
        if (w) wbits(a, n);
        else   nbits(a, n, lt_itbits(n->ty));
        return;
    default:
        nope(a, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    narrow(a, d, n->ty);
}

/* ---- Float ---- */

static void ftz(lt_amod_t *a, uint32_t d, int32_t x, int w)
{
    uint32_t hi = w ? vr(a, x) + 1u : vr(a, x);
    uint32_t le = cbase(a, (uint32_t)LT_IT_U32) + 3u;

    assert(a != NULL);
    assert(d < 256u);

    vop2(a, I_AND, avr(a, V_A), imm(a, 0x7FFFFFFF), hi);
    vopc(a, le, imm(a, w ? 0x00100000 : 0x00800000), avr(a, V_A));
    vop2(a, I_AND, avr(a, V_B), imm(a, 0x80000000), hi);
    vop2(a, I_CND, w ? d + 1u : d, O_VG + avr(a, V_B), hi);
    if (w) vop2(a, I_CND, d, O_ZERO, vr(a, x));
}

static void quod(lt_amod_t *a, uint32_t d, uint32_t x, uint32_t y)
{
    uint32_t s = O_VG + avr(a, V_A), m = O_VG + avr(a, V_C);
    uint32_t r = O_VG + avr(a, V_B), e = O_VG + avr(a, V_D);

    assert(a != NULL);
    assert(d < 256u);

    dscale(a, I_DSCALED, s - O_VG, y, y, x);
    dscale(a, I_DSCALED, m - O_VG, x, y, x);
    trans(a, I_RCPD, r - O_VG, s);
    for (uint32_t k = 0; k < 2u; k++) {
        vop3(a, I_FMAD, e - O_VG, s, r, O_ONEF, 1u);
        vop3(a, I_FMAD, r - O_VG, r, e, r, 0u);
    }
    vop3(a, I_FMULD, e - O_VG, m, r, 0u, 0u);
    vop3(a, I_FMAD, s - O_VG, s, e, m, 1u);
    vop3(a, I_DFMASD, m - O_VG, s, r, e, 0u);
    vop3(a, I_DFIXUPD, d, m, y, x, 0u);
}

static void quo(lt_amod_t *a, uint32_t d, uint32_t x, uint32_t y)
{
    uint32_t ds = avr(a, V_A), ns = ds + 1u;
    uint32_t r  = avr(a, V_B), q  = r + 1u;
    uint32_t e  = avr(a, V_C);

    assert(a != NULL);
    assert(d < 256u);

    dscale(a, I_DSCALE, ds, y, y, x);
    dscale(a, I_DSCALE, ns, x, y, x);

    trans(a, I_RCP, r, O_VG + ds);
    vop3(a, I_FMA, e, O_VG + r, O_VG + ds, O_ONEF, 2u);
    vop3(a, I_FMA, r, O_VG + e, O_VG + r, O_VG + r, 0u);

    vop2(a, I_FMUL, q, O_VG + ns, r);
    vop3(a, I_FMA, e, O_VG + q, O_VG + ds, O_VG + ns, 2u);
    vop3(a, I_FMA, q, O_VG + e, O_VG + r, O_VG + q, 0u);
    vop3(a, I_FMA, e, O_VG + q, O_VG + ds, O_VG + ns, 2u);

    vop3(a, I_DFMAS, q, O_VG + e, O_VG + r, O_VG + q, 0u);
    vop3(a, I_DFIXUP, d, O_VG + q, y, x, 0u);
}

/* v_sqrt_f32, v_log_f32 and v_rcp_f32 take a denormal as zero and v_exp_f32
   gives zero for one, whatever the mode says, so the argument goes in scaled
   and the answer comes out scaled back. */

static void fup(lt_amod_t *a, uint32_t d, uint32_t x, int64_t lim, uint32_t k)
{
    uint32_t t = avr(a, V_T);

    assert(a != NULL);
    assert(d < 256u && x < 256u);

    vopc(a, cbase(a, (uint32_t)LT_IT_F32) + 4u, imm(a, lim), x);
    vop3(a, I_CND3, t, O_ZERO, imm(a, (int64_t)k), O_VCC, 0u);
    vop3(a, I_LDEXP, d, O_VG + x, O_VG + t, 0u, 0u);
}

static void flg(lt_amod_t *a, uint32_t d, uint32_t x)
{
    uint32_t y = avr(a, V_A), t = avr(a, V_T);

    assert(a != NULL);
    assert(d < 256u && x < 256u);

    fup(a, y, x, 0x00800000, 32u);
    trans(a, I_LOG, y, O_VG + y);
    vop1(a, I_CVTFI, t, O_VG + t);
    vop2(a, I_FSUB, d, O_VG + y, t);
}

static void fex(lt_amod_t *a, uint32_t d, uint32_t x)
{
    uint32_t y = avr(a, V_A), t = avr(a, V_T);

    assert(a != NULL);
    assert(d < 256u && x < 256u);

    vopc(a, cbase(a, (uint32_t)LT_IT_F32) + 4u, imm(a, 0xC2FC0000), x);
    vop3(a, I_CND3, t, O_ZERO, imm(a, 64), O_VCC, 0u);
    vop1(a, I_CVTFI, y, O_VG + t);
    vop2(a, I_FADD, y, O_VG + y, x);
    trans(a, I_EXP, y, O_VG + y);
    vop2(a, I_SUB, t, O_ZERO, t);
    vop3(a, I_LDEXP, d, O_VG + y, O_VG + t, 0u, 0u);
}

/* v_sqrt_f32 is good to one ulp. The residuals of its two neighbours say
   which of the three is nearest. per llvm-amdgpu lowerFSQRTF32 */
static void fsq(lt_amod_t *a, uint32_t d, uint32_t x)
{
    uint32_t y = avr(a, V_A), s = y + 1u, t = avr(a, V_T);
    uint32_t dn = avr(a, V_B), up = dn + 1u;
    uint32_t p = avr(a, V_C), q = p + 1u;

    assert(a != NULL);
    assert(d < 256u && x < 256u);

    fup(a, y, x, 0x0F800000, 32u);
    vop3(a, I_CND3, t, O_ZERO, imm(a, -16), O_VCC, 0u);
    trans(a, I_SQRT, s, O_VG + y);
    vop2(a, I_ADD, dn, O_NEG1, s);
    vop2(a, I_ADD, up, O_ONE, s);
    vop3(a, I_FMA, p, O_VG + dn, O_VG + s, O_VG + y, 1u);
    vop3(a, I_FMA, q, O_VG + up, O_VG + s, O_VG + y, 1u);
    vopc(a, cbase(a, (uint32_t)LT_IT_F32) + 6u, O_ZERO, p);
    vop2(a, I_CND, s, O_VG + s, dn);
    vopc(a, cbase(a, (uint32_t)LT_IT_F32) + 1u, O_ZERO, q);
    vop2(a, I_CND, s, O_VG + s, up);
    vop3(a, I_LDEXP, d, O_VG + s, O_VG + t, 0u, 0u);
}

/* per llvm-amdgpu lowerFSQRTF64 */
static void fsqd(lt_amod_t *a, uint32_t d, uint32_t x)
{
    /* per llvm-mc v_cmp_class_f64 */
    static const uint16_t cls[2] = { 0x12, 0x7F };
    uint32_t y = avr(a, V_A), g = avr(a, V_B), h = avr(a, V_C);
    uint32_t e = avr(a, V_D), t = avr(a, V_T);

    assert(a != NULL);
    assert(d < 256u && x < 256u);

    vop1(a, I_MOV, e, O_ZERO);
    vop1(a, I_MOV, e + 1u, imm(a, 0x10000000));
    vopc(a, cbase(a, (uint32_t)LT_IT_F64) + 1u, O_VG + x, e);
    vop3(a, I_CND3, t, O_ZERO, O_ONE, O_VCC, 0u);
    vop2(a, I_SHL, e, imm(a, 8), t);
    vop3(a, I_LDEXPD, y, O_VG + x, O_VG + e, 0u, 0u);
    trans(a, I_RSQD, h, O_VG + y);
    vop3(a, I_FMULD, g, O_VG + y, O_VG + h, 0u, 0u);
    vop3(a, I_FMULD, h, O_VG + h, O_HALF, 0u, 0u);
    vop3(a, I_FMAD, e, O_VG + h, O_VG + g, O_HALF, 1u);
    vop3(a, I_FMAD, g, O_VG + g, O_VG + e, O_VG + g, 0u);
    vop3(a, I_FMAD, h, O_VG + h, O_VG + e, O_VG + h, 0u);
    for (uint32_t k = 0; k < 2u; k++) {
        vop3(a, I_FMAD, e, O_VG + g, O_VG + g, O_VG + y, 1u);
        vop3(a, I_FMAD, g, O_VG + e, O_VG + h, O_VG + g, 0u);
    }
    vop2(a, I_SHL, t, imm(a, 7), t);
    vop2(a, I_SUB, t, O_ZERO, t);
    vop3(a, I_LDEXPD, g, O_VG + g, O_VG + t, 0u, 0u);
    vop1(a, I_MOV, t, imm(a, 0x260));
    vopc(a, cls[a->t11 ? 1u : 0u], O_VG + y, t);
    vop2(a, I_CND, d, O_VG + g, y);
    vop2(a, I_CND, d + 1u, O_VG + g + 1u, y + 1u);
}

/* x times 2 over pi, less every whole turn. v_trig_preop_f64 hands out 2
   over pi 53 bits at a time with the bits that only make turns already gone,
   so two helpings do for any single. Leaves the quarter in V_T and what is
   left of it, in radians, in V_A. per cdna3-isa 12.11 */
static void fturn(lt_amod_t *a, uint32_t x)
{
    uint32_t v = O_VG + avr(a, V_A), p = O_VG + avr(a, V_B);
    uint32_t q = O_VG + avr(a, V_C), h = O_VG + avr(a, V_D);

    assert(a != NULL);
    assert(x < 256u);

    vop1(a, I_CVTDF, v - O_VG, O_VG + x);
    vop3(a, I_TPREOP, p - O_VG, v, O_ZERO, 0u, 0u);
    vop3(a, I_FMULD, h - O_VG, v, p, 0u, 0u);
    vop3(a, I_FMAD, p - O_VG, v, p, h, 4u);
    vop3(a, I_TPREOP, q - O_VG, v, O_ONE, 0u, 0u);
    vop3(a, I_FMAD, p - O_VG, v, q, p, 0u);

    vop3(a, I_LDEXPD, q - O_VG, h, imm(a, -2), 0u, 0u);
    vop1(a, I_RNDNED, q - O_VG, q);
    vop3(a, I_FMAD, h - O_VG, q, O_NFOR, h, 0u);
    vop3(a, I_FADDD, h - O_VG, h, p, 0u, 0u);
    vop1(a, I_RNDNED, q - O_VG, h);
    vop1(a, I_CVTID, avr(a, V_T), q);
    vop3(a, I_FMAD, h - O_VG, q, O_NONE, h, 0u);

    vop1(a, I_MOV, q - O_VG, imm(a, 0x54442D18));
    vop1(a, I_MOV, q - O_VG + 1u, imm(a, 0x3FF921FB));
    vop3(a, I_FMULD, h - O_VG, h, q, 0u, 0u);
    vop1(a, I_CVTFD, avr(a, V_A), h);
}

/* v_sin_f32 takes turns, and a turn held in a single has lost the angle long
   before its limit of 256. These are the two short series over an eighth of a
   turn either side, with the coefficients of Moshier's Cephes sinf.c. */
static void ftrig(lt_amod_t *a, int co, uint32_t d, uint32_t x)
{
    uint32_t r = avr(a, V_A), z = r + 1u, t = avr(a, V_T);
    uint32_t s = avr(a, V_B), c = s + 1u, k = avr(a, V_C);

    assert(a != NULL);
    assert(co == 0 || co == 1);

    fturn(a, x);
    vop2(a, I_FMUL, z, O_VG + r, r);
    vop1(a, I_MOV, s, imm(a, 0xB94CA1F9));
    vop1(a, I_MOV, k, imm(a, 0x3C08839E));
    vop3(a, I_FMA, s, O_VG + z, O_VG + s, O_VG + k, 0u);
    vop1(a, I_MOV, k, imm(a, 0xBE2AAAA3));
    vop3(a, I_FMA, s, O_VG + z, O_VG + s, O_VG + k, 0u);
    vop2(a, I_FMUL, s, O_VG + s, z);
    vop3(a, I_FMA, s, O_VG + s, O_VG + r, O_VG + r, 0u);
    vop2(a, I_AND, k, imm(a, 0x80000000), r);
    vop2(a, I_OR, s, O_VG + s, k);

    vop1(a, I_MOV, c, imm(a, 0x37CCF5CE));
    vop1(a, I_MOV, k, imm(a, 0xBAB6061A));
    vop3(a, I_FMA, c, O_VG + z, O_VG + c, O_VG + k, 0u);
    vop1(a, I_MOV, k, imm(a, 0x3D2AAAA5));
    vop3(a, I_FMA, c, O_VG + z, O_VG + c, O_VG + k, 0u);
    vop3(a, I_FMA, c, O_VG + z, O_VG + c, O_NHLF, 0u);
    vop3(a, I_FMA, c, O_VG + c, O_VG + z, O_ONEF, 0u);

    if (co) vop2(a, I_ADD, t, O_ONE, t);
    vop2(a, I_AND, k, O_ONE, t);
    vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 5u, O_ZERO, k);
    vop2(a, I_CND, s, O_VG + s, c);
    vop2(a, I_AND, t, imm(a, 2), t);
    vop2(a, I_SHL, t, imm(a, 30), t);
    vop2(a, I_XOR, d, O_VG + s, t);
}

static void fun(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);
    int32_t  x = n->a[1];
    int      w = (lt_itbits(n->ty) == 64u);

    if (lt_itbits(n->ty) < 32u) {
        lt_wput(LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line,
                lt_itbits(n->ty), 32u);
        fail(a, LT_EHOLE);
        return;
    }

    switch (n->op) {
    case LT_IR_FNEG:
        if (w) vop1(a, I_MOV, d, vo(a, x));
        vop2(a, I_XOR, w ? d + 1u : d, imm(a, 0x80000000), w ? vr(a, x) + 1u : vr(a, x));
        return;
    case LT_IR_FABS:
        if (w) vop1(a, I_MOV, d, vo(a, x));
        vop2(a, I_AND, w ? d + 1u : d, imm(a, 0x7FFFFFFF), w ? vr(a, x) + 1u : vr(a, x));
        return;
    case LT_IR_FSQRT:  if (w) fsqd(a, d, vr(a, x)); else fsq(a, d, vr(a, x)); return;
    case LT_IR_FRCP:   if (w) quod(a, d, O_ONEF, vo(a, x)); else quo(a, d, O_ONEF, vo(a, x)); return;
    case LT_IR_FFLOOR: vop1(a, w ? I_FLOORD : I_FLOOR, d, vo(a, x)); return;
    case LT_IR_FCEIL:  vop1(a, w ? I_CEILD : I_CEIL, d, vo(a, x));   return;
    case LT_IR_FROUND: vop1(a, w ? I_RNDNED : I_RNDNE, d, vo(a, x)); return;
    case LT_IR_FTRUNC: vop1(a, w ? I_TRUNCD : I_TRUNC, d, vo(a, x)); return;
    case LT_IR_FFTZ:   ftz(a, d, x, w); return;
    case LT_IR_FLOG2: case LT_IR_FEXP2: case LT_IR_FSIN: case LT_IR_FCOS:
        break;
    default:
        nope(a, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (w) {
        lt_wput(LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line,
                lt_itbits(n->ty), 32u);
        fail(a, LT_EHOLE);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FLOG2) { flg(a, d, vr(a, x)); return; }
    if (n->op == (uint8_t)LT_IR_FEXP2) { fex(a, d, vr(a, x)); return; }
    ftrig(a, n->op == (uint8_t)LT_IR_FCOS, d, vr(a, x));
}

static void fma3(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);

    if (w == 32u)
        vop3(a, I_FMA, vr(a, n->a[0]), vo(a, n->a[1]), vo(a, n->a[2]), vo(a, n->a[3]), 0u);
    else if (w == 64u)
        vop3(a, I_FMAD, vr(a, n->a[0]), vo(a, n->a[1]), vo(a, n->a[2]), vo(a, n->a[3]), 0u);
    else {
        lt_wput(LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line, w, 0u);
        fail(a, LT_EHOLE);
    }
}

static void fdiv(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);

    assert(a != NULL && n != NULL);
    assert(n->na >= 3u);

    if (w == 64u)      quod(a, vr(a, n->a[0]), vo(a, n->a[1]), vo(a, n->a[2]));
    else if (w == 32u) quo(a, vr(a, n->a[0]), vo(a, n->a[1]), vo(a, n->a[2]));
    else               nope(a, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
}

static int coff(int64_t mode, int isf)
{
    static const int8_t fm[LT_CM_COUNT] = { 2, 5, 1, 3, 4, 6, 10, 13, 9, 11, 12, 14, 7, 8 };
    static const int8_t im[6] = { 2, 5, 1, 3, 4, 6 };

    if (mode < 0) return -1;
    if (isf) return (mode < (int64_t)LT_CM_COUNT) ? fm[mode] : -1;
    return (mode < 6) ? im[mode] : -1;
}

static void fcls(lt_amod_t *a, const lt_bin_t *n)
{
    /* per llvm-mc v_cmp_class_f32 */
    static const uint16_t o32[2] = { 0x10, 0x7E };
    /* per llvm-mc v_cmp_class_f64 */
    static const uint16_t o64[2] = { 0x12, 0x7F };
    int w = (lt_itbits(n->ty) == 64u);

    assert(a != NULL && n != NULL);
    assert(n->na == 3u);

    if (lt_itcls(n->ty) != LT_TC_FLOAT || lt_itbits(n->ty) < 32u) {
        nope(a, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    vopc(a, (w ? o64 : o32)[a->t11 ? 1u : 0u], vo(a, n->a[1]),
         vr(a, n->a[2]));
    vop3(a, I_CND3, vr(a, n->a[0]), O_ZERO, O_ONE, O_VCC, 0u);
}

static void cmp(lt_amod_t *a, const lt_bin_t *n)
{
    int      isf = (lt_itcls(n->ty) == LT_TC_FLOAT);
    int      k   = half(n->ty);
    int      off = coff(n->imm, isf);
    uint32_t x, y, t;

    if (off < 0) {
        lt_wput(LT_W_NOCMP, LT_EHOLE, lt_cmnm((uint32_t)n->imm), n->line, 0u, 0u);
        fail(a, LT_EHOLE);
        return;
    }
    if (k != 0 && a->hb == 0u) {
        nope(a, LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (k != 0) {
        hwide(a, a->hb, n->a[1], k);
        hwide(a, a->hb + 1u, n->a[2], k);
        x = O_VG + a->hb;
        y = a->hb + 1u;
        t = (uint32_t)LT_IT_F32;
    } else {
        x = vo(a, n->a[1]);
        y = vr(a, n->a[2]);
        t = n->ty;
    }
    vopc(a, cbase(a, t) + (uint32_t)off, x, y);
    vop3(a, I_CND3, vr(a, n->a[0]), O_ZERO, O_ONE, O_VCC, 0u);
}

static void ccmp(lt_amod_t *a, const lt_bin_t *n)
{
    assert(a != NULL && n != NULL);
    assert(n->na >= 3u);

    if (n->op == (uint8_t)LT_IR_FCLASS) fcls(a, n);
    else                                cmp(a, n);
}

static void pick(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);

    vne0(a, n->a[3]);
    vop2(a, I_CND, d, vo(a, n->a[2]), vr(a, n->a[1]));
    if (lt_itbits(n->ty) == 64u)
        vop2(a, I_CND, d + 1u, O_VG + vhi(a, n->a[2]), vhi(a, n->a[1]));
}

/* ---- Conversion ---- */

static void clamp(lt_amod_t *a, uint32_t d, uint32_t ty)
{
    uint32_t w  = lt_itbits(ty);
    uint64_t sb = 1ull << (w - 1u);

    assert(a != NULL);
    assert(w > 0u && w <= 64u);

    if (w >= 32u) return;
    if (lt_itcls(ty) == LT_TC_SINT) {
        vop2(a, I_MINI, d, imm(a, (int64_t)(sb - 1ull)), d);
        vop2(a, I_MAXI, d, imm(a, (int64_t)~(sb - 1ull)), d);
        return;
    }
    vop2(a, I_MINU, d, imm(a, (int64_t)((1ull << w) - 1ull)), d);
}

static void fmag(lt_amod_t *a, uint32_t m, uint32_t s, int w, int sg)
{
    uint32_t h = w ? 1u : 0u;

    assert(a != NULL);
    assert(m < 256u && s < 256u);

    if (w)  vop1(a, I_MOV, m, O_VG + s);
    if (sg) vop2(a, I_AND, m + h, imm(a, 0x7FFFFFFF), s + h);
    else    vop1(a, I_MOV, m + h, O_VG + s + h);
}

static void f2u64(lt_amod_t *a, uint32_t d, uint32_t s, int w)
{
    uint32_t t = avr(a, V_B), e = avr(a, V_C);

    assert(a != NULL);
    assert(d < 256u && s < 256u);

    vop1(a, I_MOV, e, imm(a, -32));
    if (w) {
        vop3(a, I_LDEXPD, t, O_VG + s, O_VG + e, 0u, 0u);
        vop1(a, I_CVTUD, d + 1u, O_VG + t);
        vop1(a, I_CVTDU, t, O_VG + d + 1u);
        vop3(a, I_LDEXPD, t, O_VG + t, imm(a, 32), 0u, 0u);
        vop3(a, I_FADDD, t, O_VG + s, O_VG + t, 0u, 2u);
        vop1(a, I_CVTUD, d, O_VG + t);
        return;
    }
    vop3(a, I_LDEXP, t, O_VG + s, O_VG + e, 0u, 0u);
    vop1(a, I_CVTUF, d + 1u, O_VG + t);
    vop1(a, I_CVTFU, t, O_VG + d + 1u);
    vop3(a, I_LDEXP, t, O_VG + t, imm(a, 32), 0u, 0u);
    vop2(a, I_FSUB, t, O_VG + s, t);
    vop1(a, I_CVTUF, d, O_VG + t);
}

static void fbnd(lt_amod_t *a, uint32_t m, int w, int sg)
{
    uint32_t t = avr(a, V_B);

    assert(a != NULL);
    assert(m < 256u);

    if (!w) {
        vopc(a, cbase(a, (uint32_t)LT_IT_F32) + 3u,
             imm(a, sg ? 0x5F000000 : 0x5F800000), m);
        return;
    }
    vop1(a, I_MOV, t, O_ZERO);
    vop1(a, I_MOV, t + 1u, imm(a, sg ? 0x43E00000 : 0x43F00000));
    vopc(a, cbase(a, (uint32_t)LT_IT_F64) + 3u, O_VG + t, m);
}

static void f2i64(lt_amod_t *a, uint32_t d, uint32_t s, int w, int sg)
{
    uint32_t m = avr(a, V_A), t = avr(a, V_B), g = avr(a, V_T);

    assert(a != NULL);
    assert(d < 256u && s < 256u);

    if (sg) vop2(a, I_SAR, g, imm(a, 31), s + (w ? 1u : 0u));
    fmag(a, m, s, w, sg);
    f2u64(a, d, m, w);
    if (sg) {
        vop2(a, I_XOR, d, O_VG + g, d);
        vop2(a, I_XOR, d + 1u, O_VG + g, d + 1u);
        co(a, d, O_VG + d, g, 1);
        ci(a, d + 1u, O_VG + d + 1u, g, 1);
    }
    fbnd(a, m, w, sg);
    if (!sg) {
        vop3(a, I_CND3, d, O_VG + d, O_NEG1, O_VCC, 0u);
        vop3(a, I_CND3, d + 1u, O_VG + d + 1u, O_NEG1, O_VCC, 0u);
        return;
    }
    vop1(a, I_NOT, t, O_VG + g);
    vop3(a, I_CND3, d, O_VG + d, O_VG + t, O_VCC, 0u);
    vop2(a, I_XOR, t, imm(a, 0x7FFFFFFF), g);
    vop3(a, I_CND3, d + 1u, O_VG + d + 1u, O_VG + t, O_VCC, 0u);
}

static void hcvt(lt_amod_t *a, const lt_bin_t *n, uint32_t st, int sk, int dk)
{
    uint32_t d  = vr(a, n->a[0]);
    uint32_t sw = lt_itbits(st), dw = lt_itbits(n->ty);
    int      sf = (lt_itcls(st) == LT_TC_FLOAT);
    int      si = (lt_itcls(st) == LT_TC_SINT);
    uint32_t h  = a->hb;

    assert(a != NULL && n != NULL);
    assert(sk != 0 || dk != 0);

    if (h == 0u || (dk != 0 && ((sf && sw == 64u) || (!sf && sw > 32u)
                                || (!sf && dk == 2 && sw > 16u)))) {
        if (h != 0u && sw >= 32u && (sf || dk == 2))
            nope(a, LT_W_DBLRND, LT_EBAD, lt_itnm(st), n->line);
        else
            nope(a, LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (dk != 0) {
        if (sk != 0)  hwide(a, h, n->a[1], sk);
        else if (sf)  vop1(a, I_MOV, h, vo(a, n->a[1]));
        else          vop1(a, si ? I_CVTFI : I_CVTFU, h, vo(a, n->a[1]));
        hnarr(a, d, h, dk);
        hqnan(a, d, dk);
        narrow(a, d, n->ty);
        return;
    }
    hwide(a, h, n->a[1], sk);
    if (lt_itcls(n->ty) == LT_TC_FLOAT) {
        if (dw == 32u)      vop1(a, I_MOV, d, O_VG + h);
        else if (dw == 64u) { vop1(a, I_CVTDF, d, O_VG + h); qnan(a, d, 1); }
        else                nope(a, LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (dw == 64u) {
        f2i64(a, d, h, 0, lt_itcls(n->ty) == LT_TC_SINT);
        return;
    }
    if (dw == 0u) {
        nope(a, LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    vop1(a, (lt_itcls(n->ty) == LT_TC_SINT) ? I_CVTIF : I_CVTUF, d, O_VG + h);
    clamp(a, d, n->ty);
}

static void widen(lt_amod_t *a, uint32_t d, uint32_t st)
{
    if (lt_itcls(st) == LT_TC_SINT) vop2(a, I_SAR, d + 1u, imm(a, 31), d);
    else                            vop1(a, I_MOV, d + 1u, O_ZERO);
}

static void u64f32(lt_amod_t *a, uint32_t d, uint32_t s)
{
    uint32_t t = avr(a, V_A), c = avr(a, V_T);

    assert(a != NULL);
    assert(d < 256u && s < 256u);

    vop1(a, I_CLZ, c, O_VG + s + 1u);
    vop2(a, I_MINU, c, imm(a, 32), c);
    vop3(a, I_SHL64, t, O_VG + c, O_VG + s, 0u, 0u);
    vop2(a, I_MINU, t, O_ONE, t);
    vop2(a, I_OR, t + 1u, O_VG + t, t + 1u);
    vop2(a, I_SUB, c, imm(a, 32), c);
    vop1(a, I_CVTFU, d, O_VG + t + 1u);
    vop3(a, I_LDEXP, d, O_VG + d, O_VG + c, 0u, 0u);
}

static void s64abs(lt_amod_t *a, uint32_t d, int32_t x, uint32_t sg)
{
    assert(a != NULL);
    assert(d < 256u && sg < 256u);

    vop2(a, I_SAR, sg, imm(a, 31), vhi(a, x));
    vop2(a, I_XOR, d, O_VG + sg, vr(a, x));
    vop2(a, I_XOR, d + 1u, O_VG + sg, vhi(a, x));
    co(a, d, O_VG + d, sg, 1);
    ci(a, d + 1u, O_VG + d + 1u, sg, 1);
}

static void cvt64f(lt_amod_t *a, const lt_bin_t *n, uint32_t d, int32_t x)
{
    int      sg = (lt_itcls(LT_CSTY(n->imm)) == LT_TC_SINT);
    uint32_t t  = avr(a, V_A), s, g;

    assert(a != NULL && n != NULL);
    assert(d < 256u);

    if (lt_itbits(n->ty) == 64u) {
        vop1(a, I_CVTDU, t, vo(a, x));
        vop1(a, sg ? I_CVTDI : I_CVTDU, d, O_VG + vhi(a, x));
        vop3(a, I_LDEXPD, d, O_VG + d, imm(a, 32), 0u, 0u);
        vop3(a, I_FADDD, d, O_VG + d, O_VG + t, 0u, 0u);
        return;
    }
    if (!sg) { u64f32(a, d, vr(a, x)); return; }
    s = avr(a, V_C);
    g = avr(a, V_B);
    s64abs(a, s, x, g);
    u64f32(a, d, s);
    vop2(a, I_AND, g, imm(a, (int64_t)0x80000000), g);
    vop2(a, I_XOR, d, O_VG + g, d);
}

static void cvt(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d  = vr(a, n->a[0]);
    int32_t  x  = n->a[1];
    uint32_t st = LT_CSTY(n->imm);
    int      sf = (lt_itcls(st) == LT_TC_FLOAT), df = (lt_itcls(n->ty) == LT_TC_FLOAT);
    int      ds_ = (lt_itcls(n->ty) == LT_TC_SINT);
    uint32_t sw = lt_itbits(st), dwd = lt_itbits(n->ty);

    if (st == (uint32_t)LT_IT_NONE) {
        nope(a, LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (half(st) != 0 || half(n->ty) != 0) {
        hcvt(a, n, st, half(st), half(n->ty));
        return;
    }

    if (!sf && !df) {
        vop1(a, I_MOV, d, vo(a, x));
        if (st != n->ty)    narrow(a, d, st);
        if (dwd != 64u)     narrow(a, d, n->ty);
        else if (sw == 64u) vop1(a, I_MOV, d + 1u, vo(a, x) + 1u);
        else                widen(a, d, st);
        return;
    }
    if (sf && df) {
        if (sw == dwd) { if (sw == 64u) mov2(a, d, vr(a, x)); else vop1(a, I_MOV, d, vo(a, x)); }
        else if (sw == 32u && dwd == 64u) { vop1(a, I_CVTDF, d, vo(a, x)); qnan(a, d, 1); }
        else if (sw == 64u && dwd == 32u) { vop1(a, I_CVTFD, d, vo(a, x)); qnan(a, d, 0); }
        else { lt_wput(LT_W_NOTYPE, LT_EHOLE, lt_itnm(st), n->line, dwd, 1u); fail(a, LT_EHOLE); }
        return;
    }
    if (df) {
        if (dwd < 32u) {
            lt_wput(LT_W_NOTYPE, LT_EHOLE, lt_itnm(st), n->line, dwd, 1u);
            fail(a, LT_EHOLE);
            return;
        }
        if (sw == 64u) { cvt64f(a, n, d, x); return; }
        if (dwd == 64u) vop1(a, (lt_itcls(st) == LT_TC_SINT) ? I_CVTDI : I_CVTDU, d, vo(a, x));
        else            vop1(a, (lt_itcls(st) == LT_TC_SINT) ? I_CVTFI : I_CVTFU, d, vo(a, x));
        return;
    }
    if (dwd == 64u && sw >= 32u) {
        f2i64(a, d, vr(a, x), sw == 64u, ds_);
        return;
    }
    if (sw < 32u || dwd == 64u || dwd == 0u) {
        lt_wput(LT_W_NOTYPE, LT_EHOLE, lt_itnm(st), n->line, dwd, 0u);
        fail(a, LT_EHOLE);
        return;
    }
    if (sw == 64u) vop1(a, ds_ ? I_CVTID : I_CVTUD, d, vo(a, x));
    else           vop1(a, ds_ ? I_CVTIF : I_CVTUF, d, vo(a, x));
    clamp(a, d, n->ty);
}

/* ---- Memory ---- */

static void addr(lt_amod_t *a, int32_t base, int32_t off)
{
    add64(a, avr(a, V_A), base, off, 0);
}

static ins_t lk(uint32_t ty, int store)
{
    uint32_t w = lt_itbits(ty);
    int      s = (lt_itcls(ty) == LT_TC_SINT);

    if (store) {
        if (w <= 8u)  return I_GSB8;
        if (w <= 16u) return I_GSB16;
        return (w <= 32u) ? I_GSB1 : I_GSB2;
    }
    if (w <= 8u)  return s ? I_GLI8 : I_GLU8;
    if (w <= 16u) return s ? I_GLI16 : I_GLU16;
    return (w <= 32u) ? I_GLB1 : I_GLB2;
}

static ins_t dk(uint32_t ty, int store)
{
    uint32_t w = lt_itbits(ty);
    int      s = (lt_itcls(ty) == LT_TC_SINT);

    if (store) {
        if (w <= 8u)  return I_DW8;
        if (w <= 16u) return I_DW16;
        return (w <= 32u) ? I_DW32 : I_DW64;
    }
    if (w <= 8u)  return s ? I_DRI8 : I_DRU8;
    if (w <= 16u) return s ? I_DRI16 : I_DRU16;
    return (w <= 32u) ? I_DR32 : I_DR64;
}

static uint32_t acoh(const lt_bin_t *n)
{
    uint32_t p = LT_MSCP(n->imm);

    assert(n != NULL);
    assert(p < (uint32_t)LT_MS_COUNT);

    /* per llvm-amdgpu-usage GFX90A */
    return (p == (uint32_t)LT_MS_LANE || p == (uint32_t)LT_MS_WAVE
            || p == (uint32_t)LT_MS_GROUP) ? 0u : 1u;
}

static void mem(lt_amod_t *a, const lt_bin_t *n)
{
    int ld;

    if (n->op == (uint8_t)LT_IR_LOAD) {
        addr(a, n->a[1], n->a[2]);
        flat(a, lk(n->ty, 0), vr(a, n->a[0]), avr(a, V_A), 0u, acoh(n));
        wait(a);
        return;
    }
    if (n->op == (uint8_t)LT_IR_STORE) {
        addr(a, n->a[0], n->a[1]);
        flat(a, lk(n->ty, 1), 0u, avr(a, V_A), vr(a, n->a[2]), 0u);
        return;
    }
    if (n->op == (uint8_t)LT_IR_SLOAD) {
        vop2(a, I_ADD, avr(a, V_T), vo(a, n->a[1]), vr(a, n->a[2]));
        ds(a, dk(n->ty, 0), vr(a, n->a[0]), avr(a, V_T), 0u);
        wait(a);
        return;
    }
    if (n->op == (uint8_t)LT_IR_SSTORE) {
        vop2(a, I_ADD, avr(a, V_T), vo(a, n->a[0]), vr(a, n->a[1]));
        ds(a, dk(n->ty, 1), 0u, avr(a, V_T), vr(a, n->a[2]));
        return;
    }
    if (n->op == (uint8_t)LT_IR_GLOAD || n->op == (uint8_t)LT_IR_GSTORE) {
        uint32_t sv = a->flat;
        int      st = (n->op == (uint8_t)LT_IR_GSTORE);

        a->flat = 1u;
        addr(a, st ? n->a[0] : n->a[1], st ? n->a[1] : n->a[2]);
        if (st) flat(a, lk(n->ty, 1), 0u, avr(a, V_A), vr(a, n->a[2]), 0u);
        else  { flat(a, lk(n->ty, 0), vr(a, n->a[0]), avr(a, V_A), 0u, acoh(n));
                wait(a); }
        a->flat = sv;
        return;
    }

    ld = (n->op == (uint8_t)LT_IR_LLOAD);
    sop1(a, I_SMOV64, S_A, O_PRIV);
    addr(a, ld ? n->a[1] : n->a[0], ld ? n->a[2] : n->a[1]);
    if (!a->t11) {
        vop2(a, I_ADDCO9, avr(a, V_A), S_A, avr(a, V_A));
        vop1(a, I_MOV, avr(a, V_T), S_A + 1u);
        vop2(a, I_ADDC, avr(a, V_A) + 1u, O_VG + avr(a, V_T), avr(a, V_A) + 1u);
    } else {
        vop3b(a, I_ADDCO, avr(a, V_A), S_A, O_VG + avr(a, V_A));
        vop2(a, I_ADDC, avr(a, V_A) + 1u, S_A + 1u, avr(a, V_A) + 1u);
    }
    if (!ld) {
        flat(a, lk(n->ty, 1), 0u, avr(a, V_A), vr(a, n->a[2]), 0u);
        return;
    }
    flat(a, lk(n->ty, 0), vr(a, n->a[0]), avr(a, V_A), 0u, acoh(n));
    wait(a);
}

static ins_t ak(uint32_t op, uint32_t ty)
{
    int s = (lt_itcls(ty) == LT_TC_SINT);
    int w = (lt_itbits(ty) == 64u);

    switch (op) {
    case LT_IR_ATOMADD: return w ? I_AADD2 : I_AADD;
    case LT_IR_ATOMAND: return w ? I_AAND2 : I_AAND;
    case LT_IR_ATOMOR:  return w ? I_AOR2  : I_AOR;
    case LT_IR_ATOMXOR: return w ? I_AXOR2 : I_AXOR;
    case LT_IR_ATOMMIN: return w ? (s ? I_ASMIN2 : I_AUMIN2) : (s ? I_ASMIN : I_AUMIN);
    case LT_IR_ATOMMAX: return w ? (s ? I_ASMAX2 : I_AUMAX2) : (s ? I_ASMAX : I_AUMAX);
    case LT_IR_ATOMXCH: return w ? I_ASWAP2 : I_ASWAP;
    default:            return w ? I_ACAS2  : I_ACAS;
    }
}

static void atom(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);
    uint32_t data;

    if (lt_itcls(n->ty) == LT_TC_FLOAT || w < 32u) {
        nope(a, LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }

    addr(a, n->a[1], n->a[2]);
    if (n->op == (uint8_t)LT_IR_ATOMCAS) {
        if (w == 64u) { mov2(a, avr(a, V_B), vr(a, n->a[4])); mov2(a, avr(a, V_C), vr(a, n->a[3])); }
        else {
            vop1(a, I_MOV, avr(a, V_B), vo(a, n->a[4]));
            vop1(a, I_MOV, avr(a, V_B) + 1u, vo(a, n->a[3]));
        }
        data = avr(a, V_B);
    } else {
        data = vr(a, n->a[3]);
    }
    flat(a, ak(n->op, n->ty), vr(a, n->a[0]), avr(a, V_A), data, 1u);
    wait(a);
}

/* ---- Launch state ---- */

static void hidden(lt_amod_t *a, int64_t r, uint32_t d)
{
    uint32_t hk = (a->narg + a->gbl + a->trp) * 8u;
    uint32_t off;

    switch (r) {
    case LT_SR_GSZ_X: off = hk;       break;
    case LT_SR_GSZ_Y: off = hk + 4u;  break;
    case LT_SR_GSZ_Z: off = hk + 8u;  break;
    case LT_SR_LSZ_X: off = hk + 12u; break;
    case LT_SR_LSZ_Y: off = hk + 12u; break;
    default:          off = hk + 16u; break;
    }
    smem(a, I_LOAD1, S_A, S_KARG, off);
    wait(a);
    if (r == (int64_t)LT_SR_LSZ_X || r == (int64_t)LT_SR_LSZ_Z)
        sop2(a, I_SAND32, S_A, S_A, imm(a, 0xFFFF));
    if (r == (int64_t)LT_SR_LSZ_Y)
        sop2(a, I_SLSHR, S_A, S_A, imm(a, 16));
    vop1(a, I_MOV, d, S_A);
}

static int wok(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t h = a->w64 ? 64u : 32u;

    assert(a != NULL && n != NULL);
    assert(h == 32u || h == 64u);

    if (a->wave == 0u) {
        nope(a, LT_W_NOWIDTH, LT_EBAD, lt_irnm(n->op), n->line);
        return 0;
    }
    if (a->wave > h || (a->wave & (a->wave - 1u)) != 0u) {
        lt_wput(LT_W_BADWIDTH, LT_EHOLE, lt_irnm(n->op), n->line,
                a->wave, h);
        fail(a, LT_EHOLE);
        return 0;
    }
    return 1;
}

static void sreg(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);
    int      w = is64(a, n->a[0]);

    switch (n->imm) {
    case LT_SR_LID_X:
        if (a->maxdim > 0u) vop2(a, I_AND, d, imm(a, 0x3FF), V_TID);
        else                vop1(a, I_MOV, d, O_VG + V_TID);
        break;
    case LT_SR_LID_Y: vop3(a, I_BFEU, d, O_VG + V_TID, imm(a, 10), imm(a, 10), 0u); break;
    case LT_SR_LID_Z: vop3(a, I_BFEU, d, O_VG + V_TID, imm(a, 20), imm(a, 10), 0u); break;
    case LT_SR_GID_X: vop1(a, I_MOV, d, S_TGID);      break;
    case LT_SR_GID_Y: vop1(a, I_MOV, d, S_TGID + 1u); break;
    case LT_SR_GID_Z: vop1(a, I_MOV, d, S_TGID + 2u); break;
    case LT_SR_LSZ_X: case LT_SR_LSZ_Y: case LT_SR_LSZ_Z:
    case LT_SR_GSZ_X: case LT_SR_GSZ_Y: case LT_SR_GSZ_Z:
        hidden(a, n->imm, d);
        break;
    case LT_SR_LANE:
        if (!wok(a, n)) return;
        vop3(a, I_MBLO, d, O_NEG1, O_ZERO, 0u, 0u);
        if (a->w64) vop3(a, I_MBHI, d, O_NEG1, O_VG + d, 0u, 0u);
        if (a->wave < (a->w64 ? 64u : 32u)) vop2(a, I_AND, d, imm(a, (int64_t)a->wave - 1), d);
        break;
    case LT_SR_LMEM:
        sop1(a, I_SMOV64, S_A, O_PRIV);
        vop1(a, I_MOV, d, S_A);
        if (w) vop1(a, I_MOV, d + 1u, S_A + 1u);
        return;
    case LT_SR_SMEM:
        sop1(a, I_SMOV64, S_A, O_SHBASE);
        vop1(a, I_MOV, d, S_A);
        if (w) vop1(a, I_MOV, d + 1u, S_A + 1u);
        return;
    case LT_SR_GMEM:
        smem(a, I_LOAD2, S_A, S_KARG, a->narg * 8u);
        wait(a);
        vop1(a, I_MOV, d, S_A);
        if (w) vop1(a, I_MOV, d + 1u, S_A + 1u);
        return;
    case LT_SR_STACK:
        vop1(a, I_MOV, d, imm(a, (int64_t)a->stk));
        break;
    default:
        nope(a, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (w) vop1(a, I_MOV, d + 1u, O_ZERO);
}

static int64_t kidx(const lt_blk_t *b, int32_t v)
{
    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)LT_IR_CONST && b->ins[i].a[0] == v)
            return b->ins[i].imm;
    return -1;
}

static void karg(lt_amod_t *a, const lt_blk_t *b, const lt_bin_t *n)
{
    int64_t  i = kidx(b, n->a[1]);
    uint32_t d = vr(a, n->a[0]);
    int      w = is64(a, n->a[0]);

    if (i < 0 || i >= (int64_t)LT_MAX_AARG) {
        lt_wput((i < 0) ? LT_W_NOSLOT : LT_W_NOARGS, LT_EBAD, "arg",
                n->line, 0u, 0u);
        fail(a, LT_EBAD);
        return;
    }
    smem(a, w ? I_LOAD2 : I_LOAD1, S_A, S_KARG, (uint32_t)i * 8u);
    wait(a);
    vop1(a, I_MOV, d, S_A);
    if (w) vop1(a, I_MOV, d + 1u, S_A + 1u);
}

static void konst(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);

    vop1(a, I_MOV, d, imm(a, (int64_t)(int32_t)(uint32_t)(uint64_t)n->imm));
    if (is64(a, n->a[0]))
        vop1(a, I_MOV, d + 1u, imm(a, n->imm >> 32));
}

/* ---- Reduction ---- */

static int64_t rid(uint32_t op, uint32_t ty, int w)
{
    int sg = (lt_itcls(ty) == LT_TC_SINT);

    switch (op) {
    case LT_IR_REDAND: return -1;
    case LT_IR_REDMIN:
        if (!sg) return -1;
        return w ? INT64_MAX : (int64_t)INT32_MAX;
    case LT_IR_REDMAX:
        if (!sg) return 0;
        return w ? INT64_MIN : (int64_t)INT32_MIN;
    default:           return 0;
    }
}

static ins_t rop(uint32_t op, int sg)
{
    switch (op) {
    case LT_IR_REDADD: return I_ADD;
    case LT_IR_REDAND: return I_AND;
    case LT_IR_REDOR:  return I_OR;
    case LT_IR_REDXOR: return I_XOR;
    case LT_IR_REDMIN: return sg ? I_MINI : I_MINU;
    default:           return sg ? I_MAXI : I_MAXU;
    }
}

static void fold64(lt_amod_t *a, uint32_t op, uint32_t ty)
{
    int      sg = (lt_itcls(ty) == LT_TC_SINT);
    uint32_t c  = cbase(a, ty);

    switch (op) {
    case LT_IR_REDADD:
        co(a, avr(a, V_B), O_VG + avr(a, V_C), avr(a, V_B), 0);
        ci(a, avr(a, V_B) + 1u, O_VG + avr(a, V_C) + 1u, avr(a, V_B) + 1u, 0);
        return;
    case LT_IR_REDMIN: case LT_IR_REDMAX:
        vopc(a, c + ((op == (uint32_t)LT_IR_REDMIN) ? 1u : 4u), O_VG + avr(a, V_C), avr(a, V_B));
        vop2(a, I_CND, avr(a, V_B), O_VG + avr(a, V_B), avr(a, V_C));
        vop2(a, I_CND, avr(a, V_B) + 1u, O_VG + avr(a, V_B) + 1u, avr(a, V_C) + 1u);
        return;
    default:
        vop2(a, rop(op, sg), avr(a, V_B), O_VG + avr(a, V_C), avr(a, V_B));
        vop2(a, rop(op, sg), avr(a, V_B) + 1u, O_VG + avr(a, V_C) + 1u, avr(a, V_B) + 1u);
        return;
    }
}

static void secb(lt_amod_t *a, uint32_t v)
{
    assert(a != NULL);
    assert(a->wave != 0u && a->wave <= 64u);

    vop3(a, I_MBLO, v, O_NEG1, O_ZERO, 0u, 0u);
    if (a->w64) vop3(a, I_MBHI, v, O_NEG1, O_VG + v, 0u, 0u);
    vop2(a, I_AND, v, imm(a, ~((int64_t)a->wave - 1)), v);
}

static void smask(lt_amod_t *a, uint32_t s)
{
    uint64_t m;

    assert(a != NULL);
    assert(a->wave < 64u && s * a->wave < 64u);

    m = (((uint64_t)1 << a->wave) - 1u) << (s * a->wave);
    sop1(a, I_SMOV32, S_A, imm(a, (int64_t)(int32_t)(uint32_t)m));
    if (a->w64) sop1(a, I_SMOV32, S_A + 1u, imm(a, (int64_t)(int32_t)(uint32_t)(m >> 32)));
    sop2(a, a->w64 ? I_SAND64 : I_SAND32, O_EXEC, S_RED, S_A);
}

static void sput(lt_amod_t *a, const lt_bin_t *n, uint32_t d, uint32_t j,
                 int64_t id)
{
    uint32_t y = avr(a, V_B);
    int      w = (lt_itbits(n->ty) == 64u);

    assert(a != NULL && n != NULL);
    assert(a->wave != 0u);

    if (a->wave == (a->w64 ? 64u : 32u) || ((j + 1u) & (a->wave - 1u)) != 0u) return;
    smask(a, j / a->wave);
    vop1(a, I_MOV, d, O_VG + y);
    if (w && is64(a, n->a[0])) vop1(a, I_MOV, d + 1u, O_VG + y + 1u);
    smov(a, O_EXEC, O_NEG1);
    vop1(a, I_MOV, y, imm(a, w ? (int64_t)(int32_t)(uint32_t)(uint64_t)id : id));
    if (w) vop1(a, I_MOV, y + 1u, imm(a, id >> 32));
}

static void redux64(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t nl = a->w64 ? 64u : 32u;
    int64_t  id = rid(n->op, n->ty, 1);
    uint32_t d  = vr(a, n->a[0]);
    uint32_t xh = is64(a, n->a[1]) ? vo(a, n->a[1]) + 1u : O_ZERO;

    assert(a != NULL && n != NULL);
    assert(nl == 32u || nl == 64u);

    smov(a, S_RED, O_EXEC);
    smov(a, O_EXEC, O_NEG1);
    vop1(a, I_MOV, avr(a, V_T), imm(a, (int64_t)(int32_t)(uint32_t)(uint64_t)id));
    vop3(a, I_CND3, avr(a, V_A), O_VG + avr(a, V_T), vo(a, n->a[1]), S_RED, 0u);
    vop1(a, I_MOV, avr(a, V_B), O_VG + avr(a, V_T));
    vop1(a, I_MOV, avr(a, V_T), imm(a, id >> 32));
    vop3(a, I_CND3, avr(a, V_A) + 1u, O_VG + avr(a, V_T), xh, S_RED, 0u);
    vop1(a, I_MOV, avr(a, V_B) + 1u, O_VG + avr(a, V_T));
    sopp(a, I_NOP, 3u);
    for (uint32_t j = 0; j < nl; j++) {
        vop3(a, I_RDLANE, S_A, O_VG + avr(a, V_A), imm(a, (int64_t)j), 0u, 0u);
        vop3(a, I_RDLANE, S_A + 1u, O_VG + avr(a, V_A) + 1u, imm(a, (int64_t)j), 0u, 0u);
        sopp(a, I_NOP, 3u);
        vop1(a, I_MOV, avr(a, V_C), S_A);
        vop1(a, I_MOV, avr(a, V_C) + 1u, S_A + 1u);
        fold64(a, n->op, n->ty);
        sput(a, n, d, j, id);
    }
    smov(a, O_EXEC, S_RED);
    if (a->wave != nl) return;
    vop1(a, I_MOV, d, O_VG + avr(a, V_B));
    if (is64(a, n->a[0])) vop1(a, I_MOV, d + 1u, O_VG + avr(a, V_B) + 1u);
}

static void redux(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t nl = a->w64 ? 64u : 32u;
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    ins_t    k  = rop(n->op, sg);
    int64_t  id = rid(n->op, n->ty, 0);
    uint32_t d;

    assert(a != NULL && n != NULL);
    assert(nl == 32u || nl == 64u);

    if (lt_itbits(n->ty) == 64u) { redux64(a, n); return; }
    d = vr(a, n->a[0]);
    smov(a, S_RED, O_EXEC);
    smov(a, O_EXEC, O_NEG1);
    vop1(a, I_MOV, avr(a, V_T), imm(a, id));
    vop3(a, I_CND3, avr(a, V_A), O_VG + avr(a, V_T), vo(a, n->a[1]), S_RED, 0u);
    vop1(a, I_MOV, avr(a, V_B), imm(a, id));
    sopp(a, I_NOP, 3u);
    for (uint32_t j = 0; j < nl; j++) {
        vop3(a, I_RDLANE, S_A, O_VG + avr(a, V_A), imm(a, (int64_t)j), 0u, 0u);
        sopp(a, I_NOP, 3u);
        vop2(a, k, avr(a, V_B), S_A, avr(a, V_B));
        sput(a, n, d, j, id);
    }
    smov(a, O_EXEC, S_RED);
    if (a->wave == nl) vop1(a, I_MOV, d, O_VG + avr(a, V_B));
    narrow(a, d, n->ty);
}

/* ---- A matrix product across the wave ---- */

#define M_WIN 64u

static ins_t mopc(uint32_t sh)
{
    switch (sh) {
    case (uint32_t)LT_MX_M16N16K4F32:   return I_MM16F;
    case (uint32_t)LT_MX_M32N32K2F32:   return I_MM32F;
    case (uint32_t)LT_MX_M16N16K16F16:  return I_MM16H;
    case (uint32_t)LT_MX_M32N32K8F16:   return I_MM32H;
    case (uint32_t)LT_MX_M16N16K16BF16: return I_MM16B;
    case (uint32_t)LT_MX_M32N32K8BF16:  return I_MM32B;
    case (uint32_t)LT_MX_M16N16K32I8:   return I_MM16I;
    case (uint32_t)LT_MX_M32N32K16I8:   return I_MM32I;
    case (uint32_t)LT_MX_M16N16K16F16R32:
    case (uint32_t)LT_MX_M16N16K16F16R64:  return I_WM16H;
    case (uint32_t)LT_MX_M16N16K16BF16R32:
    case (uint32_t)LT_MX_M16N16K16BF16R64: return I_WM16B;
    case (uint32_t)LT_MX_M16N16K16I8R32:
    case (uint32_t)LT_MX_M16N16K16I8R64:   return I_WM16I;
    default:                               return I_COUNT;
    }
}

static uint32_t mvals(const lt_mtx_t *y, uint32_t k)
{
    assert(y != NULL);
    assert(k == 1u || k == 2u);

    return (k == 1u) ? lt_mrun(y->na, y->ta) : lt_mrun(y->nb, y->tb);
}

static const lt_mtx_t *mshp(const lt_bin_t *n)
{
    uint32_t sh = LT_MSHP(n->imm);

    assert(n != NULL);
    assert(n->op == (uint8_t)LT_IR_MATMUL);

    return (sh < lt_ir_mtxn) ? &lt_ir_mtx[sh] : NULL;
}

static int mcut(const lt_blk_t *b, uint32_t i)
{
    uint32_t c = lt_ir_ops[b->ins[i].op].cls;

    assert(b != NULL);
    assert(i < b->nins);

    if (c == (uint32_t)LT_IC_CTRL || c == (uint32_t)LT_IC_EXEC) return 1;
    for (uint32_t k = 0; k < b->nlbl; k++)
        if (b->lbl[k].at == (int32_t)i) return 1;
    return 0;
}

static int mhit(int32_t base, uint32_t r, int32_t d)
{
    assert(r != 0u && r <= LT_MAX_MRUN);
    assert(d >= LT_V_NONE);

    return d >= base && d < base + (int32_t)r;
}

static int mcin(const lt_blk_t *b, const uint32_t *at, uint32_t r, int32_t d,
                const uint32_t *rn)
{
    const lt_bin_t *h = &b->ins[at[0]];

    assert(b != NULL && at != NULL && rn != NULL);
    assert(r != 0u && r <= 16u);

    for (uint32_t e = 0; e < r; e++)
        if (b->ins[at[e]].a[3] == d) return 1;
    return mhit(h->a[1], rn[1], d) || mhit(h->a[2], rn[2], d);
}

static int mdep(const lt_blk_t *b, const uint32_t *at, uint32_t r,
                const uint32_t *rn)
{
    assert(b != NULL && at != NULL && rn != NULL);
    assert(r != 0u && r <= 16u);

    for (uint32_t e = 0; e < r; e++)
        for (uint32_t f = 0; f < r; f++) {
            const lt_bin_t *m = &b->ins[at[f]];
            int32_t         d = b->ins[at[e]].a[0];

            if (mhit(m->a[1], rn[1], d) || mhit(m->a[2], rn[2], d)) return 1;
            if (f != e && m->a[3] == d) return 1;
        }
    for (uint32_t e = 1u; e < r; e++)
        for (uint32_t j = at[e - 1u] + 1u; j < at[e]; j++) {
            const lt_bin_t *m = &b->ins[j];

            if (m->na == 0u || (lt_ir_ops[m->op].flags & LT_IF_SINK) != 0u)
                continue;
            if (mcin(b, at, r, m->a[0], rn)) return 1;
        }
    return 0;
}

static uint32_t mrun(const lt_amod_t *a, const lt_blk_t *b, uint32_t i,
                     const uint32_t *rn, uint32_t *at)
{
    const lt_bin_t *h = &b->ins[i];
    uint32_t        f = 1u;

    assert(a != NULL && b != NULL && rn != NULL);
    assert(i < b->nins && rn[0] != 0u && rn[0] <= 16u);

    at[0] = i;
    if (a->nspl != 0u) return 1u;
    for (uint32_t j = i + 1u; j < b->nins && j < i + M_WIN; j++) {
        const lt_bin_t *m = &b->ins[j];

        if (f >= rn[0]) break;
        if (mcut(b, j)) return 1u;
        if (m->op != h->op) continue;
        if (m->ty != h->ty || LT_MSHP(m->imm) != LT_MSHP(h->imm)) return 1u;
        if (LT_MIDX(m->imm) != f) return 1u;
        if (m->a[1] != h->a[1] || m->a[2] != h->a[2]) return 1u;
        at[f] = j;
        f++;
    }
    if (f != rn[0] || mdep(b, at, f, rn)) return 1u;
    return f;
}

static uint32_t mrsrc(lt_amod_t *a, int32_t v, uint32_t rn, uint32_t base)
{
    assert(a != NULL);
    assert(rn != 0u && rn <= LT_MAX_MRUN);

    if (rn == 1u) return vo(a, v);
    for (uint32_t k = 0; k < rn; k++) {
        uint32_t g = vr(a, v + (int32_t)k);

        vop1(a, I_MOV, base + 2u * k, O_VG + g);
        vop1(a, I_MOV, base + 2u * k + 1u, O_VG + g + 1u);
    }
    return O_VG + base;
}

static uint32_t mneg(const lt_mtx_t *y)
{
    assert(y != NULL);
    assert(y->ta < LT_IT_COUNT && y->tb < LT_IT_COUNT);

    /* per rdna3-isa 7.9 */
    return ((lt_itcls(y->ta) == LT_TC_SINT) ? 0x20000000u : 0u)
         | ((lt_itcls(y->tb) == LT_TC_SINT) ? 0x40000000u : 0u);
}

static void mfma(lt_amod_t *a, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_mtx_t *y, const uint32_t *at, uint32_t r)
{
    uint32_t e0 = LT_MIDX(b->ins[at[0]].imm);
    uint32_t s0, s1;

    assert(a != NULL && b != NULL && n != NULL);
    assert(r != 0u && r <= y->nd && y->nd <= a->mn);

    for (uint32_t e = 0; e < y->nd; e++) {
        if (e >= e0 && e - e0 < r)
            vop1(a, I_MOV, a->mb + e, vo(a, b->ins[at[e - e0]].a[3]));
        else
            vop1(a, I_MOV, a->mb + e, O_ZERO);
    }
    s0 = mrsrc(a, n->a[1], mvals(y, 1u), a->mab);
    s1 = mrsrc(a, n->a[2], mvals(y, 2u), a->mab + a->mar);
    if (a->t11 != 0u) {
        wmma(a, mopc(LT_MSHP(n->imm)), a->mb, s0, s1, O_VG + a->mb, mneg(y));
        vop1(a, I_VNOP, 0u, 0u);                     /* per rdna3-isa 7.9 */
        return;
    }
    sopp(a, I_NOP, 1u);                              /* per cdna3-isa 7.5 */
    mai(a, mopc(LT_MSHP(n->imm)), a->mb, s0, s1, O_VG + a->mb);
    sopp(a, I_NOP, 15u);                             /* per cdna3-isa 7.5 */
    sopp(a, I_NOP, 2u);                              /* per cdna3-isa 7.5 */
}

static int mok(lt_amod_t *a, const lt_bin_t *n, const lt_mtx_t *y)
{
    ins_t k = mopc(LT_MSHP(n->imm));

    assert(a != NULL && n != NULL);
    assert(n->op == (uint8_t)LT_IR_MATMUL);

    if (y == NULL || LT_MIDX(n->imm) >= y->nd || y->nd > a->mn
        || y->nd > 16u || k == I_COUNT) {
        nope(a, LT_W_NOMATRIX, LT_EHOLE, lt_irnm(n->op), n->line);
        return 0;
    }
    if (opc(a, k) == 0xFFFFu) {
        nope(a, LT_W_MATLAY, LT_EHOLE, lt_irnm(n->op), n->line);
        return 0;
    }
    if (a->wave != (uint32_t)y->w) {
        lt_wput(LT_W_MATWAVE, LT_EHOLE, y->name, n->line, a->wave, y->w);
        fail(a, LT_EHOLE);
        return 0;
    }
    return 1;
}

static void mmul(lt_amod_t *a, const lt_blk_t *b, uint32_t i,
                 const lt_bin_t *n)
{
    const lt_mtx_t *y = mshp(n);
    uint32_t        at[16];
    uint32_t        e, r;

    assert(a != NULL && b != NULL);
    assert(n != NULL && i < b->nins);

    if (!mok(a, n, y)) return;
    e = LT_MIDX(n->imm);
    if (a->mlive == 0u || a->mfr != 0u || a->msh != LT_MSHP(n->imm)
        || a->mnx != e) {
        uint32_t rn[3];

        rn[0] = y->nd;
        rn[1] = mvals(y, 1u);
        rn[2] = mvals(y, 2u);
        r = (e == 0u) ? mrun(a, b, i, rn, at) : 1u;
        if (r == 1u) at[0] = i;
        mfma(a, b, n, y, at, r);
        a->mlive = (r > 1u) ? 1u : 0u;
        a->mfr   = 0u;
        a->msh   = LT_MSHP(n->imm);
        a->mnx   = e;
    }
    a->mnx++;
    if (a->mnx >= (uint32_t)y->nd) a->mlive = 0u;
    vop1(a, I_MOV, vr(a, n->a[0]), O_VG + a->mb + e);
}

/* ---- A fragment the wave does not hold the way it was written ---- */

/* Both maps are bit scatter, so the permutation is a compile time fact.
   Telling the card costs about a thousand instructions, and a warp is half
   a wave here, so it gets told twice. */

#define F_CAND 4u
#define F_LANE 0u
#define F_ADR  1u
#define F_SEL  2u
#define F_ACC  3u
#define F_GW   4u
#define F_CD   5u
#define F_NTMP (F_CD + F_CAND)

typedef struct {
    const lt_fmap_t *m;
    uint32_t         tw;
    uint32_t         nv;
    uint32_t         wv;
    uint32_t         base;
    uint32_t         sub;
} fsd_t;

typedef struct {
    uint32_t ad[64];
    uint32_t rg[64];
    uint32_t have;
} fca_t;

typedef struct { uint8_t m, n, k, ta, tc; ins_t o; } fmi_t;

static const fmi_t fmi[] = {
    { 16u, 16u, 16u, LT_IT_F16,  LT_IT_F32, I_MM16H },
    { 32u, 32u,  8u, LT_IT_F16,  LT_IT_F32, I_MM32H },
    { 16u, 16u, 16u, LT_IT_BF16, LT_IT_F32, I_MM16B },
    { 32u, 32u,  8u, LT_IT_BF16, LT_IT_F32, I_MM32B },
    { 16u, 16u,  4u, LT_IT_F32,  LT_IT_F32, I_MM16F },
    { 32u, 32u,  2u, LT_IT_F32,  LT_IT_F32, I_MM32F },
    { 16u, 16u, 32u, LT_IT_I8,   LT_IT_I32, I_MM16I },
    { 32u, 32u, 16u, LT_IT_I8,   LT_IT_I32, I_MM32I },
};

static const lt_frag_t *fshp(const lt_bin_t *n)
{
    uint32_t s = LT_MSHP(n->imm);

    assert(n != NULL);
    assert(n->op == (uint8_t)LT_IR_FRAG);

    return (s < lt_ir_fragn) ? &lt_ir_frag[s] : NULL;
}

static uint32_t fregs(uint32_t nv, uint32_t tw)
{
    assert(nv != 0u && nv <= 64u);
    assert(tw != 0u && tw <= 64u);

    return (nv * tw + 31u) / 32u;
}

static uint32_t fvals(const lt_frag_t *x, uint32_t k)
{
    assert(x != NULL);
    assert(k == 1u || k == 2u);

    return (k == 1u) ? fregs(x->na, lt_itbits(x->ta))
                     : fregs(x->nb, lt_itbits(x->tb));
}

static ins_t fopc(const lt_frag_t *t)
{
    assert(t != NULL);
    assert(t->m != 0u && t->n != 0u);

    for (uint32_t i = 0; i < sizeof fmi / sizeof fmi[0]; i++)
        if (fmi[i].m == t->m && fmi[i].n == t->n && fmi[i].k == t->k
            && fmi[i].ta == t->ta && fmi[i].ta == t->tb
            && fmi[i].tc == t->tc)
            return fmi[i].o;
    return I_COUNT;
}

static const lt_frag_t *ftgt(lt_amod_t *a, const lt_frag_t *x)
{
    uint32_t h = a->w64 ? 64u : 32u;

    assert(a != NULL && x != NULL);
    assert(lt_ir_fragn != 0u);

    for (uint32_t i = 0; i < lt_ir_fragn; i++) {
        const lt_frag_t *t = &lt_ir_frag[i];
        ins_t            k;

        if (t->w != h || t->ta != x->ta || t->tb != x->tb || t->tc != x->tc)
            continue;
        if (t->m < x->m || t->n < x->n || t->k < x->k) continue;
        k = fopc(t);
        if (k == I_COUNT || opc(a, k) == 0xFFFFu) continue;
        return t;
    }
    return NULL;
}

static uint32_t fsub(const lt_frag_t *x, const lt_frag_t *t, uint32_t k)
{
    uint32_t cr = 2u * ((fregs(t->nd, lt_itbits(t->tc)) + 1u) / 2u);
    uint32_t ar = 2u * ((fregs(t->na, lt_itbits(t->ta)) + 1u) / 2u);
    uint32_t br = 2u * ((fregs(t->nb, lt_itbits(t->tb)) + 1u) / 2u);
    uint32_t sr = fregs(x->nd, lt_itbits(x->tc));
    uint32_t xa = fvals(x, 1u), xb = fvals(x, 2u);

    assert(x != NULL && t != NULL);
    assert(k <= 7u);

    switch (k) {
    case 0u:  return 0u;
    case 1u:  return cr;
    case 2u:  return cr + ar;
    case 3u:  return cr + ar + br;
    case 4u:  return cr + ar + br + sr;
    case 5u:  return cr + ar + br + sr + xa;
    case 6u:  return cr + ar + br + sr + xa + xb;
    default:  return cr + ar + br + sr + xa + xb + F_NTMP;
    }
}

/* ---- Walking a map, forward and back ---- */

static uint32_t fwd(const lt_fmap_t *m, uint32_t l, uint32_t e, uint32_t i)
{
    uint32_t r = 0u;

    assert(m != NULL);
    assert(i < 2u);

    for (uint32_t c = 0; c < m->nt; c++) {
        const lt_fterm_t *t = &m->t[c];
        uint32_t          s = (t->src == (uint8_t)LT_FG_LANE) ? l : e;

        if (t->idx != (uint8_t)i) continue;
        r |= ((s >> t->sh) & ((1u << t->w) - 1u)) << t->at;
    }
    return r;
}

static uint32_t fcov(const lt_fmap_t *m, uint32_t i)
{
    uint32_t r = 0u;

    assert(m != NULL);
    assert(i < 2u);

    for (uint32_t c = 0; c < m->nt; c++)
        if (m->t[c].idx == (uint8_t)i)
            r |= ((1u << m->t[c].w) - 1u) << m->t[c].at;
    return r;
}

static uint32_t finv(const lt_fmap_t *m, uint32_t i0, uint32_t i1, uint32_t sr)
{
    uint32_t r = 0u;

    assert(m != NULL);
    assert(sr == (uint32_t)LT_FG_LANE || sr == (uint32_t)LT_FG_ITEM);

    for (uint32_t c = 0; c < m->nt; c++) {
        const lt_fterm_t *t = &m->t[c];
        uint32_t          v = (t->idx == 0u) ? i0 : i1;

        if (t->src != (uint8_t)sr) continue;
        r |= ((v >> t->at) & ((1u << t->w) - 1u)) << t->sh;
    }
    return r;
}

static void ftab(const fsd_t *d, const fsd_t *s, uint32_t j, uint32_t nl,
                 uint32_t *ad, uint32_t *rg, uint32_t *sh, uint32_t *zf)
{
    uint32_t c0 = fcov(s->m, 0u), c1 = fcov(s->m, 1u);

    assert(d != NULL && s != NULL);
    assert(nl != 0u && nl <= 64u);

    for (uint32_t h = 0; h < nl; h++) {
        uint32_t i0 = fwd(d->m, h & (d->wv - 1u), j, 0u);
        uint32_t i1 = fwd(d->m, h & (d->wv - 1u), j, 1u);
        uint32_t sl = finv(s->m, i0, i1, (uint32_t)LT_FG_LANE);
        uint32_t si = finv(s->m, i0, i1, (uint32_t)LT_FG_ITEM);
        uint32_t bd = (((i0 & ~c0) | (i1 & ~c1)) != 0u || sl >= s->wv
                       || si >= s->nv) ? 1u : 0u;

        /* A lane after an element that is not there keeps its address
           anyway. Zero it and fbld stops seeing a permutation. The select
           below bins the value either way. */
        zf[h] = bd;
        ad[h] = 4u * (s->sub + (sl & (s->wv - 1u)));
        rg[h] = (si * s->tw) / 32u;
        sh[h] = (si * s->tw) % 32u;
    }
}

/* ---- A per lane constant, built from the lane it is a permutation of ---- */

static uint32_t fbit(const uint32_t *v, uint32_t nl, uint32_t p)
{
    uint32_t b0 = (v[0] >> p) & 1u;
    uint32_t sm = 1u;

    assert(v != NULL);
    assert(nl != 0u && nl <= 64u && p < 32u);

    for (uint32_t h = 1; h < nl; h++)
        if (((v[h] >> p) & 1u) != b0) { sm = 0u; break; }
    if (sm != 0u) return 6u + b0;
    for (uint32_t q = 0; q < 6u; q++) {
        uint32_t ok = 1u;

        for (uint32_t h = 0; h < nl; h++)
            if (((v[h] >> p) & 1u) != ((h >> q) & 1u)) { ok = 0u; break; }
        if (ok != 0u) return q;
    }
    return 8u;
}

static int fbld(lt_amod_t *a, const uint32_t *v, uint32_t nl, uint32_t d,
                uint32_t ln)
{
    uint32_t cst = 0u, var = 0u, t = avr(a, V_T);
    uint8_t  fr[32];

    assert(a != NULL && v != NULL);
    assert(nl != 0u && nl <= 64u);

    memset(fr, 0, sizeof fr);
    for (uint32_t p = 0; p < 32u; p++) {
        uint32_t q = fbit(v, nl, p);

        if (q == 8u) return 0;
        if (q >= 6u) { cst |= (q - 6u) << p; continue; }
        var |= 1u << p;
        fr[p] = (uint8_t)q;
    }
    vop1(a, I_MOV, d, imm(a, (int64_t)cst));
    for (int32_t dl = -31; dl <= 31; dl++) {
        uint32_t msk = 0u;

        for (uint32_t p = 0; p < 32u; p++)
            if (((var >> p) & 1u) != 0u
                && (int32_t)p - (int32_t)fr[p] == dl) msk |= 1u << fr[p];
        if (msk == 0u) continue;
        vop2(a, I_AND, t, imm(a, (int64_t)msk), ln);
        if (dl > 0)      vop2(a, I_SHL, t, imm(a, dl), t);
        else if (dl < 0) vop2(a, I_SHR, t, imm(a, -dl), t);
        vop2(a, I_OR, d, O_VG + t, d);
    }
    return 1;
}

/* ---- Moving a fragment from one layout into the other ---- */

static int fgat(lt_amod_t *a, const fsd_t *s, const uint32_t *ad,
                const uint32_t *rg, uint32_t nl, uint32_t tb)
{
    uint32_t cd[F_CAND], nc = 0u, nr = fregs(s->nv, s->tw);

    assert(a != NULL && s != NULL);
    assert(nl != 0u && nl <= 64u);

    for (uint32_t h = 0; h < nl; h++) {
        uint32_t f = 0u;

        for (uint32_t c = 0; c < nc; c++) if (cd[c] == rg[h]) f = 1u;
        if (f != 0u) continue;
        if (nc >= F_CAND) return 0;
        cd[nc] = rg[h];
        nc++;
    }
    if (!fbld(a, ad, nl, tb + F_ADR, tb + F_LANE)) return 0;
    for (uint32_t c = 0; c < nc; c++)
        ds(a, I_DSBPM, tb + F_CD + c, tb + F_ADR,
           s->base + ((cd[c] < nr) ? cd[c] : 0u));
    wait(a);
    vop1(a, I_MOV, tb + F_GW, O_VG + tb + F_CD);
    if (nc == 1u) return 1;
    if (!fbld(a, rg, nl, tb + F_SEL, tb + F_LANE)) return 0;
    for (uint32_t c = 1u; c < nc; c++) {
        vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 2u, imm(a, (int64_t)cd[c]),
             tb + F_SEL);
        vop3(a, I_CND3, tb + F_GW, O_VG + tb + F_GW, O_VG + tb + F_CD + c,
             O_VCC, 0u);
    }
    return 1;
}

static int fext(lt_amod_t *a, const fsd_t *d, uint32_t j, const uint32_t *sh,
                const uint32_t *zf, uint32_t nl, uint32_t tb)
{
    uint32_t ac = tb + F_ACC, o = j * d->tw, cs = 1u, z = 0u;

    assert(a != NULL && d != NULL);
    assert(nl != 0u && nl <= 64u);

    for (uint32_t h = 1; h < nl; h++) if (sh[h] != sh[0]) cs = 0u;
    for (uint32_t h = 0; h < nl; h++) if (zf[h] != 0u) z = 1u;
    if (cs != 0u && sh[0] == 0u) vop1(a, I_MOV, ac, O_VG + tb + F_GW);
    else if (cs != 0u)
        vop2(a, I_SHR, ac, imm(a, (int64_t)sh[0]), tb + F_GW);
    else {
        if (!fbld(a, sh, nl, tb + F_SEL, tb + F_LANE)) return 0;
        vop2(a, I_SHR, ac, O_VG + tb + F_SEL, tb + F_GW);
    }
    if (d->tw < 32u)
        vop2(a, I_AND, ac, imm(a, ((int64_t)1 << d->tw) - 1), ac);
    if (z != 0u) {
        if (!fbld(a, zf, nl, tb + F_SEL, tb + F_LANE)) return 0;
        vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 2u, O_ZERO, tb + F_SEL);
        vop3(a, I_CND3, ac, O_ZERO, O_VG + ac, O_VCC, 0u);
    }
    if (o % 32u == 0u) {
        vop1(a, I_MOV, d->base + o / 32u, O_VG + ac);
        return 1;
    }
    vop2(a, I_SHL, ac, imm(a, (int64_t)(o % 32u)), ac);
    vop2(a, I_OR, d->base + o / 32u, O_VG + ac, d->base + o / 32u);
    return 1;
}

static int fmov(lt_amod_t *a, const fsd_t *d, const fsd_t *s, uint32_t nl,
                uint32_t tb)
{
    fca_t    c;
    uint32_t ad[64], rg[64], sh[64], zf[64];

    assert(a != NULL && d != NULL && s != NULL);
    assert(d->nv != 0u && s->nv != 0u);

    c.have = 0u;
    for (uint32_t j = 0; j < d->nv; j++) {
        ftab(d, s, j, nl, ad, rg, sh, zf);
        if (c.have == 0u || memcmp(c.ad, ad, nl * sizeof ad[0]) != 0
            || memcmp(c.rg, rg, nl * sizeof rg[0]) != 0) {
            if (!fgat(a, s, ad, rg, nl, tb)) return 0;
            memcpy(c.ad, ad, sizeof ad);
            memcpy(c.rg, rg, sizeof rg);
            c.have = 1u;
        }
        if (!fext(a, d, j, sh, zf, nl, tb)) return 0;
    }
    return 1;
}

static fsd_t fsd(const lt_fmap_t *m, uint32_t tw, uint32_t nv, uint32_t wv,
                 uint32_t base, uint32_t sub)
{
    fsd_t o;

    assert(m != NULL);
    assert(wv != 0u && (wv & (wv - 1u)) == 0u);

    o.m    = m;
    o.tw   = tw;
    o.nv   = nv;
    o.wv   = wv;
    o.base = base;
    o.sub  = sub;
    return o;
}

/* A run names its first value and nothing says the rest are next door.
   matmul learnt that first. */
static void fhold(lt_amod_t *a, const lt_bin_t *n, const lt_frag_t *x,
                  uint32_t ba, uint32_t bb)
{
    assert(a != NULL && n != NULL);
    assert(x != NULL);

    for (uint32_t k = 0; k < fvals(x, 1u); k++)
        vop1(a, I_MOV, ba + k, vo(a, n->a[1] + (int32_t)k));
    for (uint32_t k = 0; k < fvals(x, 2u); k++)
        vop1(a, I_MOV, bb + k, vo(a, n->a[2] + (int32_t)k));
}

static int fin(lt_amod_t *a, const lt_bin_t *n, const lt_frag_t *x,
               const lt_frag_t *t, uint32_t s)
{
    uint32_t nl = a->w64 ? 64u : 32u, sb = s * a->wave;
    uint32_t bc = a->frg + fsub(x, t, 0u), ba = a->frg + fsub(x, t, 1u);
    uint32_t bb = a->frg + fsub(x, t, 2u), xa = a->frg + fsub(x, t, 4u);
    uint32_t xb = a->frg + fsub(x, t, 5u), tb = a->frg + fsub(x, t, 6u);
    fsd_t    d, o;

    assert(a != NULL && n != NULL);
    assert(x != NULL && t != NULL);

    fhold(a, n, x, xa, xb);
    d = fsd(&t->a, lt_itbits(t->ta), t->na, t->w, ba, 0u);
    o = fsd(&x->a, lt_itbits(x->ta), x->na, x->w, xa, sb);
    if (!fmov(a, &d, &o, nl, tb)) return 0;
    d = fsd(&t->b, lt_itbits(t->tb), t->nb, t->w, bb, 0u);
    o = fsd(&x->b, lt_itbits(x->tb), x->nb, x->w, xb, sb);
    if (!fmov(a, &d, &o, nl, tb)) return 0;
    d = fsd(&t->d, lt_itbits(t->tc), t->nd, t->w, bc, 0u);
    o = fsd(&x->d, lt_itbits(x->tc), x->nd, x->w, a->mb, sb);
    return fmov(a, &d, &o, nl, tb);
}

static int fwave(lt_amod_t *a, const lt_bin_t *n, const lt_frag_t *x,
                 const lt_frag_t *t, uint32_t s)
{
    uint32_t nl = a->w64 ? 64u : 32u, ns = nl / a->wave;
    uint32_t bc = a->frg + fsub(x, t, 0u), ba = a->frg + fsub(x, t, 1u);
    uint32_t bb = a->frg + fsub(x, t, 2u), bs = a->frg + fsub(x, t, 3u);
    uint32_t tb = a->frg + fsub(x, t, 6u);
    fsd_t    d, o;

    assert(a != NULL && n != NULL);
    assert(x != NULL && t != NULL && s * a->wave < nl);

    if (!fin(a, n, x, t, s)) return 0;
    sopp(a, I_NOP, 1u);                              /* per cdna3-isa 7.5 */
    mai(a, fopc(t), bc, O_VG + ba, O_VG + bb, O_VG + bc);
    sopp(a, I_NOP, 15u);                             /* per cdna3-isa 7.5 */
    sopp(a, I_NOP, 2u);                              /* per cdna3-isa 7.5 */
    d = fsd(&x->d, lt_itbits(x->tc), x->nd, x->w, bs, 0u);
    o = fsd(&t->d, lt_itbits(t->tc), t->nd, t->w, bc, 0u);
    if (!fmov(a, &d, &o, nl, tb)) return 0;
    if (ns > 1u) smask(a, s);
    for (uint32_t e = 0; e < x->nd; e++)
        vop1(a, I_MOV, a->mb + e, O_VG + bs + e);
    if (ns > 1u) smov(a, O_EXEC, O_NEG1);
    return 1;
}

static void ffma(lt_amod_t *a, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_frag_t *x, const uint32_t *at, uint32_t r)
{
    const lt_frag_t *t  = ftgt(a, x);
    uint32_t         e0 = LT_MIDX(b->ins[at[0]].imm);
    uint32_t         ns = (a->w64 ? 64u : 32u) / a->wave;
    uint32_t         tb;

    assert(a != NULL && b != NULL && n != NULL);
    assert(t != NULL && r != 0u && r <= x->nd);

    tb = a->frg + fsub(x, t, 6u);
    for (uint32_t e = 0; e < x->nd; e++) {
        if (e >= e0 && e - e0 < r)
            vop1(a, I_MOV, a->mb + e, vo(a, b->ins[at[e - e0]].a[3]));
        else
            vop1(a, I_MOV, a->mb + e, O_ZERO);
    }
    smov(a, S_RED, O_EXEC);
    smov(a, O_EXEC, O_NEG1);
    vop3(a, I_MBLO, tb + F_LANE, O_NEG1, O_ZERO, 0u, 0u);
    if (a->w64)
        vop3(a, I_MBHI, tb + F_LANE, O_NEG1, O_VG + tb + F_LANE, 0u, 0u);
    for (uint32_t s = 0; s < ns; s++)
        if (!fwave(a, n, x, t, s)) {
            nope(a, LT_W_MATLAY, LT_EHOLE, lt_irnm(n->op), n->line);
            break;
        }
    smov(a, O_EXEC, S_RED);
}

static int fok(lt_amod_t *a, const lt_bin_t *n, const lt_frag_t *x,
               const lt_frag_t *t)
{
    assert(a != NULL && n != NULL);
    assert(n->op == (uint8_t)LT_IR_FRAG);

    if (x == NULL || t == NULL || LT_MIDX(n->imm) >= x->nd
        || x->nd > a->mn || x->nd > 16u
        || a->frg + fsub(x, t, 7u) > a->nvgpr) {
        nope(a, LT_W_MATLAY, LT_EHOLE, lt_irnm(n->op), n->line);
        return 0;
    }
    if (a->wave != (uint32_t)x->w) {
        lt_wput(LT_W_MATWAVE, LT_EHOLE, x->name, n->line, a->wave, x->w);
        fail(a, LT_EHOLE);
        return 0;
    }
    return 1;
}

static void frg(lt_amod_t *a, const lt_blk_t *b, uint32_t i,
                const lt_bin_t *n)
{
    const lt_frag_t *x = fshp(n);
    const lt_frag_t *t = (x != NULL) ? ftgt(a, x) : NULL;
    uint32_t         at[16];
    uint32_t         e, r;

    assert(a != NULL && b != NULL);
    assert(n != NULL && i < b->nins);

    if (!fok(a, n, x, t)) return;
    e = LT_MIDX(n->imm);
    if (a->mlive == 0u || a->mfr == 0u || a->msh != LT_MSHP(n->imm)
        || a->mnx != e) {
        uint32_t rn[3];

        rn[0] = x->nd;
        rn[1] = fvals(x, 1u);
        rn[2] = fvals(x, 2u);
        r = (e == 0u) ? mrun(a, b, i, rn, at) : 1u;
        if (r == 1u) at[0] = i;
        ffma(a, b, n, x, at, r);
        a->mlive = (r > 1u) ? 1u : 0u;
        a->mfr   = 1u;
        a->msh   = LT_MSHP(n->imm);
        a->mnx   = e;
    }
    a->mnx++;
    if (a->mnx >= (uint32_t)x->nd) a->mlive = 0u;
    vop1(a, I_MOV, vr(a, n->a[0]), O_VG + a->mb + e);
}

/* ---- Lanes ---- */

static void frst(lt_amod_t *a, const lt_bin_t *n, uint32_t d)
{
    assert(a != NULL && n != NULL);
    assert(n->na == 2u);

    /* per rdna4-isa 16.8 */
    vop1(a, I_RDFL, S_A, vo(a, n->a[1]));
    sopp(a, I_NOP, 3u);
    vop1(a, I_MOV, d, S_A);
    if (!is64(a, n->a[0])) return;
    vop1(a, I_RDFL, S_A, O_VG + vhi(a, n->a[1]));
    sopp(a, I_NOP, 3u);
    vop1(a, I_MOV, d + 1u, S_A);
}

static const lt_lprm_t *lprow(lt_amod_t *a, const lt_bin_t *n, uint32_t *p)
{
    uint32_t id = LT_LPRM((uint64_t)n->imm);

    assert(a != NULL && n != NULL && p != NULL);
    assert(n->na == 3u);

    if (id >= lt_ir_lprmn || lt_ir_lprm[id].g == 0u) {
        nope(a, LT_W_NOPERM, LT_EBAD, lt_irnm(n->op), n->line);
        return NULL;
    }
    *p = LT_LPAR((uint64_t)n->imm);
    return &lt_ir_lprm[id];
}

static uint32_t geff(const lt_amod_t *a, const lt_lprm_t *x)
{
    assert(a != NULL && x != NULL);
    assert(x->g != 0u);

    return ((uint32_t)x->g < a->wave) ? (uint32_t)x->g : a->wave;
}

static void lpq(lt_amod_t *a, const lt_lprm_t *x, uint32_t p)
{
    int32_t c;

    assert(a != NULL && x != NULL);
    assert(x->g != 0u && x->w <= 3u);

    if (x->w != 0u) {
        vop3(a, I_MULLO, avr(a, V_T), imm(a, (int64_t)x->w), O_VG + avr(a, V_T), 0u, 0u);
        vop1(a, I_MOV, avr(a, V_B), imm(a, (int64_t)p));
        vop2(a, I_SHR, avr(a, V_T), O_VG + avr(a, V_T), avr(a, V_B));
        vop2(a, I_AND, avr(a, V_T), imm(a, (1 << x->w) - 1), avr(a, V_T));
        return;
    }
    c = (int32_t)x->k + (int32_t)x->kp * (int32_t)p;
    if (x->s > 0) {
        if (c != 0) vop2(a, I_ADD, avr(a, V_T), imm(a, c), avr(a, V_T));
    } else if (x->s < 0) {
        vop2(a, I_SUB, avr(a, V_T), imm(a, c), avr(a, V_T));
    } else {
        vop1(a, I_MOV, avr(a, V_T), imm(a, c));
    }
    if (x->xp != 0u) vop2(a, I_XOR, avr(a, V_T), imm(a, (int64_t)p), avr(a, V_T));
    if (x->bnd == LT_LB_WRAP)
        vop2(a, I_AND, avr(a, V_T), imm(a, (int64_t)geff(a, x) - 1), avr(a, V_T));
}

static void lpok(lt_amod_t *a, const lt_lprm_t *x)
{
    uint32_t u = cbase(a, (uint32_t)LT_IT_U32);

    assert(a != NULL && x != NULL);
    assert(a->wave == 32u || a->wave == 64u);

    smov(a, S_RED, O_NEG1);
    if (x->bnd == LT_LB_GRP) {
        vopc(a, u + 4u, imm(a, (int64_t)geff(a, x)), avr(a, V_T));
        sop2(a, a->w64 ? I_SAND64 : I_SAND32, S_RED, S_RED, O_VCC);
    }
    if (a->wave == (a->w64 ? 64u : 32u)) {
        vopc(a, u + 4u, imm(a, (int64_t)a->wave), avr(a, V_A));
    } else {
        vop2(a, I_XOR, avr(a, V_B), O_VG + avr(a, V_A), avr(a, V_C));
        vop2(a, I_AND, avr(a, V_B), imm(a, ~((int64_t)a->wave - 1)), avr(a, V_B));
        vopc(a, u + 2u, O_ZERO, avr(a, V_B));
    }
    sop2(a, a->w64 ? I_SAND64 : I_SAND32, S_RED, S_RED, O_VCC);

    /* per rdna4-isa 12.5.2 */
    vop1(a, I_MOV, avr(a, V_B), O_EXEC);
    if (a->w64) {
        vop1(a, I_MOV, avr(a, V_B) + 1u, O_EXEC + 1u);
        vop3(a, I_SHR64, avr(a, V_B), O_VG + avr(a, V_A), O_VG + avr(a, V_B), 0u, 0u);
    } else {
        vop2(a, I_SHR, avr(a, V_B), O_VG + avr(a, V_A), avr(a, V_B));
    }
    vop2(a, I_AND, avr(a, V_B), imm(a, 1), avr(a, V_B));
    vopc(a, u + 5u, O_ZERO, avr(a, V_B));
    sop2(a, a->w64 ? I_SAND64 : I_SAND32, S_RED, S_RED, O_VCC);
}

static void lprm(lt_amod_t *a, const lt_bin_t *n)
{
    const lt_lprm_t *x;
    uint32_t         p = 0u, d, w;

    assert(a != NULL && n != NULL);
    assert(n->na == 3u);

    if (!wok(a, n)) return;
    x = lprow(a, n, &p);
    if (x == NULL) return;
    if (lt_itbits(n->ty) > 32u) {
        nope(a, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    d = vr(a, n->a[0]);
    w = geff(a, x) - 1u;

    vop3(a, I_MBLO, avr(a, V_A), O_NEG1, O_ZERO, 0u, 0u);
    if (a->w64) vop3(a, I_MBHI, avr(a, V_A), O_NEG1, O_VG + avr(a, V_A), 0u, 0u);
    vop2(a, I_AND, avr(a, V_C), imm(a, ~(int64_t)w), avr(a, V_A));
    vop2(a, I_AND, avr(a, V_T), imm(a, (int64_t)w), avr(a, V_A));
    lpq(a, x, p);
    vop2(a, I_ADD, avr(a, V_A), O_VG + avr(a, V_C), avr(a, V_T));
    lpok(a, x);

    /* per rdna4-isa 12.5.2 */
    vop2(a, I_SHL, avr(a, V_T), imm(a, 2), avr(a, V_A));
    ds(a, I_DSBPM, d, avr(a, V_T), vr(a, n->a[1]));
    wait(a);
    vop3(a, I_CND3, d, vo(a, n->a[2]), O_VG + d, S_RED, 0u);
}

static void shflown(lt_amod_t *a, const lt_blk_t *b, const lt_bin_t *n,
                    uint32_t d)
{
    uint32_t l = vr(a, n->a[2]);

    assert(a != NULL && b != NULL && n != NULL);

    vop2(a, I_SHL, avr(a, V_T), imm(a, 2), l);
    ds(a, I_DSBPM, d, avr(a, V_T), vr(a, n->a[1]));
    wait(a);
    vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 4u, imm(a, (int64_t)b->wave), l);
    vop3(a, I_CND3, d, vo(a, n->a[1]), O_VG + d, O_VCC, 0u);
}

static void sbits(lt_amod_t *a, const lt_bin_t *n, uint32_t d)
{
    uint32_t x = avr(a, V_A), y = avr(a, V_B), w = O_VCC;

    assert(a != NULL && n != NULL);
    assert(a->wave < 64u);

    if (n->op == (uint8_t)LT_IR_READEXEC) w = O_EXEC;
    else vne0(a, n->a[1]);
    if (n->op == (uint8_t)LT_IR_VALL) { sandn(a, S_A, O_EXEC, O_VCC); w = S_A; }
    secb(a, x);
    vop1(a, I_MOV, y, w);
    if (a->w64) {
        vop1(a, I_MOV, y + 1u, w + 1u);
        vop3(a, I_SHR64, y, O_VG + x, O_VG + y, 0u, 0u);
    } else {
        vop2(a, I_SHR, y, O_VG + x, y);
    }
    if (a->wave < 32u) vop2(a, I_AND, y, imm(a, ((int64_t)1 << a->wave) - 1), y);
    if (n->op == (uint8_t)LT_IR_READEXEC || n->op == (uint8_t)LT_IR_BALLOT) {
        vop1(a, I_MOV, d, O_VG + y);
        if (is64(a, n->a[0])) vop1(a, I_MOV, d + 1u, O_ZERO);
        return;
    }
    vopc(a, cbase(a, (uint32_t)LT_IT_U32) + ((n->op == (uint8_t)LT_IR_VANY) ? 5u : 2u),
         O_ZERO, y);
    vop3(a, I_CND3, d, O_ZERO, O_ONE, O_VCC, 0u);
}

static void sshuf(lt_amod_t *a, const lt_bin_t *n, uint32_t d)
{
    uint32_t l = vr(a, n->a[2]);
    uint32_t x = avr(a, V_A), y = avr(a, V_B), t = avr(a, V_T);

    assert(a != NULL && n != NULL);
    assert(n->na == 3u);

    vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 4u, imm(a, (int64_t)a->wave), l);
    smov(a, S_RED, O_VCC);
    secb(a, x);
    vop2(a, I_AND, t, imm(a, (int64_t)a->wave - 1), l);
    vop2(a, I_ADD, x, O_VG + t, x);
    /* per rdna4-isa 12.5.2 */
    vop2(a, I_SHL, t, imm(a, 2), x);
    ds(a, I_DSBPM, y, t, vr(a, n->a[1]));
    wait(a);
    vop3(a, I_CND3, d, (n->op == (uint8_t)LT_IR_SHFLOWN) ? vo(a, n->a[1]) : O_ZERO,
         O_VG + y, S_RED, 0u);
}

static void sfrst(lt_amod_t *a, const lt_bin_t *n, uint32_t d)
{
    uint32_t ns = (a->w64 ? 64u : 32u) / a->wave;

    assert(a != NULL && n != NULL);
    assert(n->na == 2u && ns <= 64u);

    smov(a, S_RED, O_EXEC);
    for (uint32_t s = 0; s < ns; s++) {
        smask(a, s);
        /* per rdna4-isa 16.8 */
        vop1(a, I_RDFL, S_A, vo(a, n->a[1]));
        sopp(a, I_NOP, 3u);
        vop1(a, I_MOV, d, S_A);
        if (!is64(a, n->a[0])) continue;
        vop1(a, I_RDFL, S_A, O_VG + vhi(a, n->a[1]));
        sopp(a, I_NOP, 3u);
        vop1(a, I_MOV, d + 1u, S_A);
    }
    smov(a, O_EXEC, S_RED);
}

static int part(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d;

    assert(a != NULL && n != NULL);
    assert(a->wave != 0u);

    if (a->wave == (a->w64 ? 64u : 32u)) return 0;
    d = vr(a, n->a[0]);
    switch (n->op) {
    case LT_IR_READEXEC: case LT_IR_BALLOT: case LT_IR_VANY: case LT_IR_VALL:
        sbits(a, n, d);
        return 1;
    case LT_IR_SHUFFLE: case LT_IR_SHFLOWN: case LT_IR_READLANE:
        sshuf(a, n, d);
        return 1;
    case LT_IR_READFRST:
        sfrst(a, n, d);
        return 1;
    default:
        return 0;
    }
}

static void lane(lt_amod_t *a, const lt_blk_t *b, uint32_t i,
                 const lt_bin_t *n)
{
    if (!wok(a, n) || part(a, n)) return;

    uint32_t d = vr(a, n->a[0]);

    switch (n->op) {
    case LT_IR_READEXEC:
        vop1(a, I_MOV, d, O_EXEC);
        if (is64(a, n->a[0]))
            vop1(a, I_MOV, d + 1u, a->w64 ? O_EXEC + 1u : O_ZERO);
        return;
    case LT_IR_BALLOT:
        vne0(a, n->a[1]);
        vop1(a, I_MOV, d, O_VCC);
        if (is64(a, n->a[0])) vop1(a, I_MOV, d + 1u, a->w64 ? O_VCC + 1u : O_ZERO);
        return;
    case LT_IR_VANY:
        vne0(a, n->a[1]);
        vop1(a, I_MOV, avr(a, V_T), O_VCC);
        if (a->w64) vop2(a, I_OR, avr(a, V_T), O_VCC + 1u, avr(a, V_T));
        vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 5u, O_ZERO, avr(a, V_T));
        break;
    case LT_IR_VALL:
        vne0(a, n->a[1]);
        sandn(a, S_A, O_EXEC, O_VCC);
        vop1(a, I_MOV, avr(a, V_T), S_A);
        if (a->w64) vop2(a, I_OR, avr(a, V_T), S_A + 1u, avr(a, V_T));
        vopc(a, cbase(a, (uint32_t)LT_IT_U32) + 2u, O_ZERO, avr(a, V_T));
        break;
    case LT_IR_SHUFFLE:
        vop2(a, I_SHL, avr(a, V_T), imm(a, 2), vr(a, n->a[2]));
        ds(a, I_DSBPM, d, avr(a, V_T), vr(a, n->a[1]));
        wait(a);
        return;
    case LT_IR_SHFLOWN: shflown(a, b, n, d); return;
    case LT_IR_READFRST: frst(a, n, d); return;
    case LT_IR_READLANE:
        vop1(a, I_RDFL, S_A, vo(a, n->a[2]));
        sopp(a, I_NOP, 3u);
        vop3(a, I_RDLANE, S_A + 1u, vo(a, n->a[1]), S_A, 0u, 0u);
        vop1(a, I_MOV, d, S_A + 1u);
        return;
    case LT_IR_REDADD: case LT_IR_REDAND: case LT_IR_REDOR:
    case LT_IR_REDXOR: case LT_IR_REDMIN: case LT_IR_REDMAX:
        redux(a, n);
        return;
    case LT_IR_MATMUL:
        mmul(a, b, i, n);
        return;
    case LT_IR_FRAG:
        frg(a, b, i, n); return;
    case LT_IR_LPERM:
        lprm(a, n);
        return;
    default:
        nope(a, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    vop3(a, I_CND3, d, O_ZERO, O_ONE, O_VCC, 0u);
}

/* ---- Control ---- */

static void jmp(lt_amod_t *a, ins_t k, uint32_t lbl)
{
    if (a->nfix >= LT_MAX_AFIX) {
        nope(a, LT_W_FIXFULL, LT_EFULL, NULL, 0u);
        return;
    }
    a->fix[a->nfix].at  = a->clen;
    a->fix[a->nfix].lbl = lbl;
    a->nfix++;
    sopp(a, k, 0u);
}

static int bback(const lt_blk_t *b, uint32_t j)
{
    const lt_bin_t *n = &b->ins[j];
    int32_t         l;

    assert(b != NULL);
    assert(j < b->nins);

    if (n->op != (uint8_t)LT_IR_BR && n->op != (uint8_t)LT_IR_BRC
        && n->op != (uint8_t)LT_IR_BRCU) return 0;
    l = (n->op == (uint8_t)LT_IR_BR) ? n->a[0] : n->a[1];
    return l >= 0 && (uint32_t)l < b->nlbl && b->lbl[l].at <= (int32_t)j;
}

static int xnear(const lt_blk_t *b, uint32_t i)
{
    int32_t at = (int32_t)b->nins;

    assert(b != NULL);
    assert(i < b->nins);

    for (uint32_t l = 0; l < b->nlbl; l++)
        if (b->lbl[l].at > (int32_t)i && b->lbl[l].at < at) at = b->lbl[l].at;
    for (uint32_t j = i + 1u; (int32_t)j < at; j++)
        if (lt_ir_ops[b->ins[j].op].cls == LT_IC_EXEC) return 1;
    return 0;
}

static void skip(lt_amod_t *a, const lt_blk_t *b, uint32_t i, ins_t k)
{
    uint32_t best = b->nlbl;
    int32_t  at   = (int32_t)b->nins + 1;

    for (uint32_t l = 0; l < b->nlbl; l++)
        if (b->lbl[l].at > (int32_t)i && b->lbl[l].at < at) { at = b->lbl[l].at; best = l; }
    if (best == b->nlbl) return;
    if (k == I_EXECZ && xnear(b, i) != 0) return;
    for (uint32_t j = i + 1u; j < (uint32_t)at && j < b->nins; j++)
        if (b->ins[j].op == (uint8_t)LT_IR_BAR || bback(b, j)) return;
    jmp(a, k, best);
}

static uint32_t mrly(uint32_t y)
{
    assert(y < 2u);
    assert(LT_MAX_AMSK >= 2u);

    return S_MSK + 2u * (LT_MAX_AMSK - 2u + y);
}

static uint32_t mslot(const lt_amod_t *a, uint32_t k)
{
    assert(a != NULL);
    assert(k >= a->nmreg && k < a->nmask);

    return a->mvb + ((a->w64 != 0u) ? 2u : 1u) * (k - a->nmreg);
}

static uint32_t mget(lt_amod_t *a, uint32_t k, uint32_t y)
{
    uint32_t s = mrly(y);

    assert(a != NULL);
    assert(k < a->nmask);

    if (k < a->nmreg) return S_MSK + 2u * k;
    smov(a, S_RED, O_EXEC);
    smov(a, O_EXEC, O_NEG1);
    vop1(a, I_RDFL, s, O_VG + mslot(a, k));
    if (a->w64) vop1(a, I_RDFL, s + 1u, O_VG + mslot(a, k) + 1u);
    sopp(a, I_NOP, 3u);
    smov(a, O_EXEC, S_RED);
    return s;
}

static void mput(lt_amod_t *a, uint32_t k, uint32_t s)
{
    assert(a != NULL);
    assert(s < S_NUM);

    if (k < a->nmreg || k >= a->nmask) return;
    smov(a, S_RED, O_EXEC);
    smov(a, O_EXEC, O_NEG1);
    vop1(a, I_MOV, mslot(a, k), s);
    if (a->w64) vop1(a, I_MOV, mslot(a, k) + 1u, s + 1u);
    smov(a, O_EXEC, S_RED);
}

static void ctrl(lt_amod_t *a, const lt_blk_t *b, uint32_t i, const lt_bin_t *n)
{
    int      brc  = (n->op != (uint8_t)LT_IR_BR);
    int32_t  lbl  = brc ? n->a[1] : n->a[0];
    uint32_t m, c = 0u, ck = 0u;

    if (lbl < 0 || (uint32_t)lbl >= b->nlbl) {
        nope(a, LT_W_BADBR, LT_EBAD, lt_irnm(n->op), n->line);
        return;
    }
    m = mget(a, a->lreg[lbl], 0u);

    if (brc) {
        vne0(a, n->a[0]);
        sor(a, m, m, O_VCC);
        if (a->park) sor(a, S_PARK, S_PARK, O_VCC);
        sandn(a, O_EXEC, O_EXEC, O_VCC);
    } else {
        sor(a, m, m, O_EXEC);
        if (a->park) sor(a, S_PARK, S_PARK, O_EXEC);
        smov(a, O_EXEC, O_ZERO);
    }
    mput(a, a->lreg[lbl], m);
    if (b->lbl[lbl].at > (int32_t)i) { skip(a, b, i, brc ? I_EXECZ : I_BRANCH); return; }

    if (brc) {
        ck = a->creg[i];
        c  = mget(a, ck, 1u);
        sor(a, c, c, O_EXEC);
        if (a->park) sor(a, S_PARK, S_PARK, O_EXEC);
        smov(a, O_EXEC, O_ZERO);
        mput(a, ck, c);
    }
    sopc(a, a->w64 ? I_SCMP64 : I_SCMP32, m, O_ZERO);
    jmp(a, I_SCC1, (uint32_t)lbl);
    if (brc) {
        sor(a, O_EXEC, O_EXEC, c);
        if (a->park) sandn(a, S_PARK, S_PARK, c);
        smov(a, c, O_ZERO);
        mput(a, ck, c);
    }
}

static void xaway(lt_amod_t *a, uint32_t i)
{
    uint32_t s = S_STK + 2u * (a->depth - 1u);
    uint32_t m = mget(a, a->creg[i], 0u);

    assert(a != NULL);
    assert(a->depth != 0u && a->park != 0u);

    sandn(a, S_A, s, O_EXEC);
    sandn(a, S_A, S_A, S_PARK);
    sor(a, m, m, S_A);
    sor(a, S_PARK, S_PARK, S_A);
    sandn(a, s, s, S_A);
    mput(a, a->creg[i], m);
}

static void xback(lt_amod_t *a, const lt_blk_t *b, uint32_t i)
{
    assert(a != NULL && b != NULL);
    assert(i <= b->nins);

    if (a->xpk == 0u || a->depth == 0u) return;
    for (uint32_t j = 0; j < i; j++) {
        const lt_bin_t *n = &b->ins[j];
        uint32_t        m;

        if (n->op != (uint8_t)LT_IR_BRX || n->a[0] < 0
            || (uint32_t)n->a[0] >= b->nlbl
            || b->lbl[n->a[0]].at != (int32_t)i) continue;
        m = mget(a, a->creg[j], 0u);
        sor(a, S_STK + 2u * (a->depth - 1u), S_STK + 2u * (a->depth - 1u), m);
        sandn(a, S_PARK, S_PARK, m);
        smov(a, m, O_ZERO);
        mput(a, a->creg[j], m);
    }
}

static void xbr(lt_amod_t *a, const lt_blk_t *b, uint32_t i, const lt_bin_t *n)
{
    uint32_t lo, hi;

    assert(a != NULL && b != NULL && n != NULL);
    assert(n->op == (uint8_t)LT_IR_BRX);

    if (n->a[0] < 0 || (uint32_t)n->a[0] >= b->nlbl) {
        nope(a, LT_W_BADBR, LT_EBAD, lt_irnm(n->op), n->line);
        return;
    }
    if (lt_axok(b, i, &lo, &hi) == LT_AX_NO) {
        nope(a, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (a->xpk != 0u && a->depth != 0u) xaway(a, i);
    skip(a, b, i, I_EXECZ);
}

static void done(lt_amod_t *a, const lt_blk_t *b, uint32_t i)
{
    assert(a != NULL && b != NULL);
    assert(i < b->nins);

    if (a->park) sor(a, S_PARK, S_PARK, O_EXEC);
    smov(a, O_EXEC, O_ZERO);
    skip(a, b, i, I_BRANCH);
}

static void fen(lt_amod_t *a)
{
    assert(a != NULL);
    assert(a->t11 == 0u || a->t11 == 1u);

    if (!a->t11) { raw(a, I_WBL2); wait(a); raw(a, I_INV); return; }
    wait(a);
    sopk(a, I_VSCNT, O_NULL, 0u);
    raw(a, I_GL1);
    raw(a, I_GL0);
}

static void stop(lt_amod_t *a, const lt_blk_t *b, uint32_t i, const lt_bin_t *n)
{
    uint32_t p = avr(a, V_A);
    uint32_t d = avr(a, V_B);

    assert(a != NULL && b != NULL && n != NULL);
    assert(a->trp == 1u);

    smem(a, I_LOAD2, S_A, S_KARG, (a->narg + a->gbl) * 8u);
    wait(a);
    vop1(a, I_MOV, p, S_A);
    vop1(a, I_MOV, p + 1u, S_A + 1u);
    vop1(a, I_MOV, d, imm(a, (int64_t)(n->line != 0u ? n->line : 1u)));
    flat(a, I_GSB1, 0u, p, d, 1u);
    wait(a);
    fen(a);
    done(a, b, i);
}

static void sync(lt_amod_t *a, const lt_bin_t *n)
{
    if (n->op == (uint8_t)LT_IR_BAR) {
        wait(a);
        if (a->t11) sopk(a, I_VSCNT, O_NULL, 0u);
        sopp(a, I_BAR, 0u);
        if (a->t11) raw(a, I_GL0);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FENCE) {
        if (LT_MORD(n->imm) == (uint32_t)LT_MO_WEAK
            || LT_MORD(n->imm) == (uint32_t)LT_MO_RELAXED) return;
        fen(a);
        return;
    }
    wait(a);
}

static void facc(lt_amod_t *a, const lt_bin_t *n, int pre)
{
    uint32_t o = LT_MORD(n->imm);

    assert(a != NULL && n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT);

    if (o == (uint32_t)LT_MO_WEAK || o == (uint32_t)LT_MO_RELAXED) return;
    if (pre != 0 && o == (uint32_t)LT_MO_ACQUIRE) return;
    if (pre == 0 && o == (uint32_t)LT_MO_RELEASE) return;
    fen(a);
}

static void memo(lt_amod_t *a, const lt_bin_t *n, int at)
{
    assert(a != NULL && n != NULL);
    assert(at == 0 || at == 1);

    facc(a, n, 1);
    if (at != 0) atom(a, n); else mem(a, n);
    facc(a, n, 0);
}

static void emask(lt_amod_t *a, const lt_bin_t *n)
{
    if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
        if (a->depth >= LT_MAX_ADEP) {
            nope(a, LT_W_BADEXEC, LT_EBAD, "push", n->line);
            return;
        }
        smov(a, S_STK + 2u * a->depth, O_EXEC);
        a->depth++;
        return;
    }
    if (n->op == (uint8_t)LT_IR_POPEXEC) {
        if (a->depth == 0u) {
            nope(a, LT_W_BADEXEC, LT_EBAD, "pop", n->line);
            return;
        }
        a->depth--;
        smov(a, O_EXEC, S_STK + 2u * a->depth);
        if (a->xpk != 0u) smov(a, S_STK + 2u * a->depth, O_ZERO);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ELSEEXEC) {
        if (a->depth == 0u) {
            nope(a, LT_W_BADEXEC, LT_EBAD, lt_irnm(n->op), n->line);
            return;
        }
        sandn(a, O_EXEC, S_STK + 2u * (a->depth - 1u), O_EXEC);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ALLEXEC) {
        sandn(a, O_EXEC, O_NEG1, S_PARK);
        return;
    }
    vne0(a, n->a[0]);
    sop2(a, a->w64 ? I_SAND64 : I_SAND32, O_EXEC, O_EXEC, O_VCC);
}

/* ---- Body ---- */

static void fmm(lt_amod_t *a, const lt_bin_t *n, int w)
{
    uint32_t d  = vr(a, n->a[0]);
    int      mn = (n->op == (uint8_t)LT_IR_FMIN);

    vopc(a, cbase(a, n->ty) + 8u, vo(a, n->a[1]), vr(a, n->a[2]));
    if (w) vop3(a, mn ? I_FMIND : I_FMAXD, avr(a, V_A), vo(a, n->a[1]),
                vo(a, n->a[2]), 0u, 0u);
    else   vop2(a, mn ? I_FMIN : I_FMAX, avr(a, V_A), vo(a, n->a[1]),
                vr(a, n->a[2]));
    if (!w) {
        vop1(a, I_MOV, avr(a, V_T), imm(a, 0x7FC00000));
        vop2(a, I_CND, d, O_VG + avr(a, V_A), avr(a, V_T));
        return;
    }
    vop1(a, I_MOV, avr(a, V_T), O_ZERO);
    vop2(a, I_CND, d, O_VG + avr(a, V_A), avr(a, V_T));
    vop1(a, I_MOV, avr(a, V_T), imm(a, 0x7FF80000));
    vop2(a, I_CND, d + 1u, O_VG + avr(a, V_A) + 1u, avr(a, V_T));
}

static void fnmm(lt_amod_t *a, const lt_bin_t *n, int w)
{
    uint32_t d  = vr(a, n->a[0]);
    int      mn = (n->op == (uint8_t)LT_IR_FMINNUM);

    assert(a != NULL && n != NULL);
    assert(n->na == 3u);

    /* per cdna3-isa V_MIN_F32 */
    if (w) vop3(a, mn ? I_FMIND : I_FMAXD, d, vo(a, n->a[1]),
                vo(a, n->a[2]), 0u, 0u);
    else   vop2(a, mn ? I_FMIN : I_FMAX, d, vo(a, n->a[1]),
                vr(a, n->a[2]));
}

static void farith(lt_amod_t *a, const lt_bin_t *n)
{
    int w  = (lt_itbits(n->ty) == 64u);
    int cn = 0;

    if (lt_itcls(n->ty) == LT_TC_FLOAT && lt_itbits(n->ty) < 32u) {
        lt_wput(LT_W_NOTYPE, LT_EHOLE, lt_irnm(n->op), n->line,
                lt_itbits(n->ty), 32u);
        fail(a, LT_EHOLE);
        return;
    }
    switch (n->op) {
    case LT_IR_INEG: unop(a, n); break;
    case LT_IR_IDIV: case LT_IR_IREM: divmod(a, n); break;
    case LT_IR_FMA:  fma3(a, n); cn = 1; break;
    case LT_IR_FDIV: fdiv(a, n); cn = 1; break;
    case LT_IR_FNEG: case LT_IR_FABS: case LT_IR_FFTZ:
        fun(a, n); break;
    case LT_IR_FSQRT: case LT_IR_FRCP:
    case LT_IR_FLOG2: case LT_IR_FEXP2: case LT_IR_FSIN: case LT_IR_FCOS:
    case LT_IR_FTANH:
    case LT_IR_FFLOOR: case LT_IR_FCEIL: case LT_IR_FROUND:
    case LT_IR_FTRUNC:
        fun(a, n); cn = 1; break;
    case LT_IR_FMIN: case LT_IR_FMAX: fmm(a, n, w); break;
    case LT_IR_FMINNUM: case LT_IR_FMAXNUM: fnmm(a, n, w); break;
    case LT_IR_FADD: case LT_IR_FSUB: case LT_IR_FMUL:
        if (w) alu64(a, n); else alu(a, n);
        cn = 1;
        break;
    default:
        if (w) alu64(a, n); else alu(a, n);
        break;
    }
    if (cn && a->nerr == 0u) qnan(a, vr(a, n->a[0]), w);
}

static void hfma(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t d = vr(a, n->a[0]);

    assert(a != NULL && n != NULL);
    assert(d < 256u);

    vop3(a, I_FMAH, d, vo(a, n->a[1]), vo(a, n->a[2]), vo(a, n->a[3]), 0u);
    hqnan(a, d, 1);
    narrow(a, d, n->ty);
}

static void harith(lt_amod_t *a, const lt_bin_t *n, int k)
{
    lt_bin_t m  = *n;
    uint32_t na = lt_ir_ops[n->op].arity - 1u;
    int32_t  ov[3];
    uint8_t  ot[3];
    uint32_t s, d;

    assert(a != NULL && n != NULL);
    assert(na >= 1u && na <= 2u);

    for (uint32_t j = 0; j <= na; j++)
        if (n->a[j] < 0 || (uint32_t)n->a[j] >= LT_MAX_BVAL || a->hb == 0u) {
            nope(a, LT_W_NOSLOT, LT_EBAD, lt_irnm(n->op), n->line);
            return;
        }
    for (uint32_t j = 0; j < na; j++) hwide(a, a->hb + j, n->a[j + 1u], k);
    for (uint32_t j = 0; j <= na; j++) {
        ov[j] = a->vreg[n->a[j]];
        ot[j] = a->vt[n->a[j]];
    }
    for (uint32_t j = 0; j < na; j++) {
        a->vreg[n->a[j + 1u]] = (int32_t)(a->hb + j);
        a->vt[n->a[j + 1u]]   = (uint8_t)LT_IT_F32;
    }
    if (a->vreg[n->a[0]] == ov[0]) a->vreg[n->a[0]] = (int32_t)(a->hb + 2u);
    a->vt[n->a[0]] = (uint8_t)LT_IT_F32;
    m.ty = (uint8_t)LT_IT_F32;
    farith(a, &m);
    s = vr(a, n->a[0]);
    for (uint32_t j = 0; j <= na; j++) {
        a->vreg[n->a[j]] = ov[j];
        a->vt[n->a[j]]   = ot[j];
    }
    d = vr(a, n->a[0]);
    hnarr(a, d, s, k);
    hqnan(a, d, k);
    narrow(a, d, n->ty);
}

static uint32_t rnib(uint32_t ty, int64_t rm)
{
    static const uint32_t RC[LT_RM_COUNT] = { 0u, 2u, 1u, 3u };
    uint32_t v;

    assert(rm >= 0 && rm < (int64_t)LT_RM_COUNT);

    if (lt_itcls(ty) != LT_TC_FLOAT) return 0u;
    v = RC[rm];
    if (lt_itbits(ty) == 32u) return v;
    if (lt_itbits(ty) == 64u) return v << 2;
    if (ty == (uint32_t)LT_IT_F16) return v | (v << 2);
    return 0u;
}

static int rndop(uint32_t op)
{
    return op == (uint32_t)LT_IR_FADD || op == (uint32_t)LT_IR_FSUB
        || op == (uint32_t)LT_IR_FMUL || op == (uint32_t)LT_IR_FMA
        || op == (uint32_t)LT_IR_CVT;
}

static int rndok(lt_amod_t *a, const lt_bin_t *n)
{
    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return 1;
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) return 1;
    if (rndop(n->op) && rnib(n->ty, (int64_t)LT_CRND(n->imm)) != 0u) return 1;
    nope(a, LT_W_NORND, LT_EHOLE, lt_rmnm(LT_CRND(n->imm)), n->line);
    return 0;
}

static void srnd(lt_amod_t *a, uint32_t v)
{
    assert(a != NULL);
    assert(v < 16u);

    if (a->t11 != 0u) { sopp(a, I_RNDMODE, v); return; }
    sopk(a, I_SETRND, 0u, A_RND);
    dw(a, v);
}

static uint32_t rndon(lt_amod_t *a, const lt_bin_t *n)
{
    uint32_t v;

    assert(a != NULL && n != NULL);

    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return 0u;
    if (LT_CRND(n->imm) == 0u
        || LT_CRND(n->imm) >= (uint32_t)LT_RM_COUNT) return 0u;
    v = rnib(n->ty, (int64_t)LT_CRND(n->imm));
    if (v != 0u) srnd(a, v);
    return v;
}

static void fmth(lt_amod_t *a, const lt_bin_t *n)
{
    int      k = half(n->ty);
    int      w = (lt_itbits(n->ty) == 64u);
    uint32_t d = vr(a, n->a[0]);
    uint32_t s, t;

    assert(a != NULL && n != NULL);
    assert(n->na >= 2u);

    if (lt_itcls(n->ty) != LT_TC_FLOAT || (k != 0 && a->hb == 0u)) {
        nope(a, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    if (k != 0) { hwide(a, a->hb, n->a[1], k); s = O_VG + a->hb; }
    else        s = vo(a, n->a[1]);
    t = (k != 0) ? a->hb + 2u : d;

    if (n->op == (uint8_t)LT_IR_FFREXPE) {
        vop1(a, w ? I_FREXPD : I_FREXP, d, s);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FLDEXP)
        vop3(a, w ? I_LDEXPD : I_LDEXP, t, s, vo(a, n->a[2]), 0u, 0u);
    else
        vop1(a, w ? I_FRMAND : I_FRMAN, t, s);
    if (k == 0) return;
    hnarr(a, d, t, k);
    narrow(a, d, n->ty);
}

static void bperm(lt_amod_t *a, const lt_bin_t *n)
{
    assert(a != NULL && n != NULL);
    assert(n->na == 4u);

    if (lt_itbits(n->ty) != 32u) {
        nope(a, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    vop3(a, I_PERM, vr(a, n->a[0]), vo(a, n->a[2]), vo(a, n->a[1]),
         vo(a, n->a[3]), 0u);
}

static void fsat(lt_amod_t *a, const lt_bin_t *n)
{
    int w = (lt_itbits(n->ty) == 64u);

    assert(a != NULL && n != NULL);
    assert(n->na == 2u);

    if (lt_itcls(n->ty) != LT_TC_FLOAT || lt_itbits(n->ty) < 32u) {
        nope(a, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    vop3c(a, w ? I_FADDD : I_FADD3, vr(a, n->a[0]), O_ZERO,
          vo(a, n->a[1]));
}

static int isfmt(uint32_t op)
{
    return op == (uint32_t)LT_IR_FLDEXP || op == (uint32_t)LT_IR_FFREXPM
        || op == (uint32_t)LT_IR_FFREXPE;
}

static void arith(lt_amod_t *a, const lt_bin_t *n)
{
    int k = half(n->ty);

    if (isfmt(n->op)) { fmth(a, n); return; }
    if (n->op == (uint8_t)LT_IR_FSAT) { fsat(a, n); return; }
    if (k == 0) { farith(a, n); return; }
    if (n->op == (uint8_t)LT_IR_FMINNUM || n->op == (uint8_t)LT_IR_FMAXNUM) {
        nope(a, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FNEG || n->op == (uint8_t)LT_IR_FABS
        || n->op == (uint8_t)LT_IR_FFTZ) {
        hbit(a, n, k);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FMA) {
        if (k == 2) nope(a, LT_W_DBLRND, LT_EBAD, lt_itnm(n->ty), n->line);
        else        hfma(a, n);
        return;
    }
    harith(a, n, k);
}

static void step(lt_amod_t *a, const lt_blk_t *b, uint32_t i)
{
    const lt_bin_t *n = &b->ins[i];
    int             w = (lt_itbits(n->ty) == 64u);
    uint32_t        f;

    if (n->op >= lt_ir_opn) {
        lt_wput(LT_W_NOOP, LT_EBAD, NULL, n->line, n->op, 0u);
        fail(a, LT_EBAD);
        return;
    }
    if (!rndok(a, n)) return;
    f = rndon(a, n);
    switch (lt_ir_ops[n->op].cls) {
    case LT_IC_MISC:
        if (n->op == (uint8_t)LT_IR_CONST)     konst(a, n);
        else if (n->op == (uint8_t)LT_IR_SREG) sreg(a, n);
        else if (n->op == (uint8_t)LT_IR_ARG)  karg(a, b, n);
        break;
    case LT_IC_ARITH: arith(a, n); break;
    case LT_IC_BIT:
        if (n->op == (uint8_t)LT_IR_BPERM) bperm(a, n);
        else if (n->op == (uint8_t)LT_IR_BNOT || n->op == (uint8_t)LT_IR_BPOPC
            || n->op == (uint8_t)LT_IR_BCLZ || n->op == (uint8_t)LT_IR_BBREV)
            unop(a, n);
        else if (w) alu64(a, n);
        else if (n->op == (uint8_t)LT_IR_BSHL
                 || n->op == (uint8_t)LT_IR_BSHR
                 || n->op == (uint8_t)LT_IR_BSAR) shift(a, n);
        else        alu(a, n);
        break;
    case LT_IC_MOVE: unop(a, n); break;
    case LT_IC_CVT:  cvt(a, n);  break;
    case LT_IC_CMP:  ccmp(a, n); break;
    case LT_IC_SEL:  pick(a, n); break;
    case LT_IC_MEM:  memo(a, n, 0); break;
    case LT_IC_ATOM: memo(a, n, 1); break;
    case LT_IC_CTRL:
        if (n->op == (uint8_t)LT_IR_BR || n->op == (uint8_t)LT_IR_BRC
            || n->op == (uint8_t)LT_IR_BRCU) ctrl(a, b, i, n);
        else if (n->op == (uint8_t)LT_IR_BRX) xbr(a, b, i, n);
        else if (n->op == (uint8_t)LT_IR_CALL)
            nope(a, LT_W_NOCALL, LT_EHOLE, lt_irnm(n->op), n->line);
        else if (n->op == (uint8_t)LT_IR_TRAP) stop(a, b, i, n);
        else done(a, b, i);
        break;
    case LT_IC_SYNC: sync(a, n); break;
    case LT_IC_LANE: lane(a, b, i, n); break;
    case LT_IC_EXEC: emask(a, n); break;
    case LT_IC_COUNT:
    default:
        lt_wput(LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, n->op, n->ty);
        fail(a, LT_EHOLE);
        break;
    }
    if (f != 0u) {
        if (a->t11 == 0u) sopp(a, I_NOP, 1u);
        srnd(a, 0u);
    }
}

static void marks(lt_amod_t *a, const lt_blk_t *b, uint32_t i)
{
    uint32_t hit = 0u;

    for (uint32_t k = 0; k < b->nlbl; k++) {
        uint32_t m;

        if (b->lbl[k].at != (int32_t)i) continue;
        a->lat[k] = a->clen;
        m = mget(a, a->lreg[k], 0u);
        sor(a, O_EXEC, O_EXEC, m);
        if (a->park) sandn(a, S_PARK, S_PARK, m);
        smov(a, m, O_ZERO);
        mput(a, a->lreg[k], m);
        hit = 1u;
    }
    if (hit != 0u) xback(a, b, i);
}

static void patch(lt_amod_t *a, const lt_blk_t *b)
{
    for (uint32_t i = 0; i < a->nfix; i++) {
        uint32_t at  = a->fix[i].at;
        uint32_t lbl = a->fix[i].lbl;
        int32_t  rel;

        if (lbl >= b->nlbl) {
            nope(a, LT_W_BADBR, LT_EBAD, NULL, at);
            continue;
        }
        if (at + 4u > a->clen) {
            nope(a, LT_W_CODEFULL, LT_EFULL, NULL, at);
            continue;
        }
        rel = ((int32_t)a->lat[lbl] - (int32_t)(at + 4u)) / 4;
        if (rel < -32768 || rel > 32767) {
            nope(a, LT_W_NOOP, LT_EHOLE, "branch", at);
            continue;
        }
        a->code[at]      = (uint8_t)rel;
        a->code[at + 1u] = (uint8_t)((uint32_t)rel >> 8);
    }
}

/* ---- Plan ---- */

static void scan(lt_amod_t *a, const lt_blk_t *b, const lt_bin_t *n)
{
    int64_t k;

    if (lt_itbits(n->ty) == 64u
        && (n->op == (uint8_t)LT_IR_FDIV || n->op == (uint8_t)LT_IR_FRCP
            || n->op == (uint8_t)LT_IR_FSQRT)) a->vtop = V_D + 2u;
    if (n->op == (uint8_t)LT_IR_FSIN || n->op == (uint8_t)LT_IR_FCOS)
        a->vtop = V_D + 2u;
    if (n->op == (uint8_t)LT_IR_SREG) {
        if (n->imm == (int64_t)LT_SR_LID_Y || n->imm == (int64_t)LT_SR_GID_Y)
            if (a->maxdim < 1u) a->maxdim = 1u;
        if (n->imm == (int64_t)LT_SR_LID_Z || n->imm == (int64_t)LT_SR_GID_Z)
            a->maxdim = 2u;
        if (n->imm >= (int64_t)LT_SR_LSZ_X && n->imm <= (int64_t)LT_SR_GSZ_Z)
            a->usesz = 1u;
    }
    if (n->op == (uint8_t)LT_IR_ARG) {
        k = kidx(b, n->a[1]);
        if (k >= 0 && k < (int64_t)LT_MAX_AARG) {
            a->argw[k] = (uint8_t)(lt_itbits(n->ty) / 8u);
            if ((uint32_t)k + 1u > a->narg) a->narg = (uint32_t)k + 1u;
        }
    }
    if (n->op == (uint8_t)LT_IR_MATMUL) {
        const lt_mtx_t *y = mshp(n);

        if (y != NULL && y->nd <= 16u && (y->nd & (y->nd - 1u)) == 0u
            && (uint32_t)y->nd > a->mn) a->mn = y->nd;
        if (y != NULL && mvals(y, 1u) > 1u && 2u * mvals(y, 1u) > a->mar)
            a->mar = 2u * mvals(y, 1u);
        if (y != NULL && mvals(y, 2u) > 1u && 2u * mvals(y, 2u) > a->mbr)
            a->mbr = 2u * mvals(y, 2u);
    }
    if (n->op == (uint8_t)LT_IR_FRAG) {
        const lt_frag_t *x = fshp(n);
        const lt_frag_t *t = (x != NULL) ? ftgt(a, x) : NULL;

        if (x != NULL && t != NULL) {
            if (x->nd <= 16u && (x->nd & (x->nd - 1u)) == 0u
                && (uint32_t)x->nd > a->mn) a->mn = x->nd;
            if (fsub(x, t, 7u) > a->nfrg) a->nfrg = fsub(x, t, 7u);
        }
    }
    if (n->op == (uint8_t)LT_IR_ALLEXEC) a->park = 1u;
    if (n->op == (uint8_t)LT_IR_TRAP) a->trp = 1u;
}

static int hused(const lt_bin_t *n)
{
    assert(n != NULL);
    assert(n->op < LT_IR_COUNT);

    if (half(n->ty) != 0) return 1;
    return n->op == (uint8_t)LT_IR_CVT && half(LT_CSTY(n->imm)) != 0;
}

static int fused(const lt_bin_t *n)
{
    assert(n != NULL);
    assert(n->op < LT_IR_COUNT);

    return n->op == (uint8_t)LT_IR_LLOAD || n->op == (uint8_t)LT_IR_LSTORE
        || (n->op == (uint8_t)LT_IR_SREG && n->imm == (int64_t)LT_SR_SMEM);
}

static lt_res_t plan(lt_amod_t *a, const lt_blk_t *b)
{
    lt_res_t r;

    a->nmask = 0u;
    a->mlive = 0u;
    a->mfr   = 0u;
    a->mn    = 0u;
    a->mb    = 0u;
    a->mab   = 0u;
    a->mar   = 0u;
    a->mbr   = 0u;
    a->nfrg  = 0u;
    a->wave  = b->wave;
    a->smem  = b->smem;
    a->lmem  = a->stk = b->lmem;
    a->gbl   = (b->gmem != 0u) ? 1u : 0u;
    a->gsz   = b->gmem;
    a->trp   = 0u;
    if (b->gmem != 0u) memcpy(a->gdat, b->gdat, b->gmem);
    a->flat  = (b->lmem != 0u) ? 1u : 0u;
    a->pack  = ((lt_copt() & LT_OF_REGPACK) != 0u) ? 1u : 0u;
    a->smax  = 0u;
    a->vtop  = V_BASE;
    a->vbas  = 0u;

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];

        scan(a, b, n);
        if (hused(n) != 0 && a->hb == 0u) a->hb = 1u;
        if (fused(n) != 0) a->flat = 1u;
        if (n->na == 0u || (lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u) continue;
        if (n->a[0] < 0 || (uint32_t)n->a[0] >= LT_MAX_BVAL) return LT_EBAD;
    }
    r = lt_amsk(a, b);
    if (r != LT_OK) return r;
    r = lt_aral(a, b);
    if (r != LT_OK) return r;
    a->mvb    = a->nvgpr;
    a->nvgpr += ((a->w64 != 0u) ? 2u : 1u) * (a->nmask - a->nmreg);
    if (a->hb != 0u) { a->hb = a->nvgpr; a->nvgpr += 3u; }
    if (a->mn != 0u) {
        a->mb    = (a->nvgpr + a->mn - 1u) & ~(a->mn - 1u);
        a->mab   = a->mb + a->mn;
        a->nvgpr = a->mab + a->mar + a->mbr;
    }
    if (a->nfrg != 0u) { a->frg = (a->nvgpr + 3u) & ~3u;
                         a->nvgpr = a->frg + a->nfrg; }
    if (a->pack != 0u) { a->vbas = (a->nvgpr + 1u) & ~1u;
                         a->nvgpr = a->vbas + a->vtop; }
    if (a->nvgpr > LT_MAX_AVGPR)
        return LT_WHY(LT_W_NOHREG, LT_EFULL, "vgpr", 0u, a->nvgpr,
                      LT_MAX_AVGPR);

    a->nsgpr = S_NUM;
    a->nbk   = b->nlbl;
    return LT_OK;
}

/* ---- Spill ---- */

static void spadr(lt_amod_t *a, uint32_t off)
{
    assert(a != NULL);
    assert(a->nspl != 0u);

    sop1(a, I_SMOV64, S_A, O_PRIV);
    vop1(a, I_MOV, avr(a, V_A), imm(a, (int64_t)off));
    vop1(a, I_MOV, avr(a, V_A) + 1u, O_ZERO);
    if (!a->t11) {
        vop2(a, I_ADDCO9, avr(a, V_A), S_A, avr(a, V_A));
        vop1(a, I_MOV, avr(a, V_T), S_A + 1u);
        vop2(a, I_ADDC, avr(a, V_A) + 1u, O_VG + avr(a, V_T), avr(a, V_A) + 1u);
    } else {
        vop3b(a, I_ADDCO, avr(a, V_A), S_A, O_VG + avr(a, V_A));
        vop2(a, I_ADDC, avr(a, V_A) + 1u, S_A + 1u, avr(a, V_A) + 1u);
    }
}

static void spld(lt_amod_t *a, int32_t v, uint32_t r)
{
    uint32_t w = is64(a, v) ? 2u : 1u;

    assert(a != NULL);
    assert(r + w <= LT_MAX_AVGPR);

    if (a->vsk[v] == 1u) {
        vop1(a, I_MOV, r, (uint32_t)a->vhm[v]);
        if (w == 2u) vop1(a, I_MOV, r + 1u, (uint32_t)a->vhm[v] + 1u);
        return;
    }
    spadr(a, (uint32_t)a->vhm[v]);
    flat(a, (w == 2u) ? I_GLB2 : I_GLB1, r, avr(a, V_A), 0u, 0u);
    wait(a);
}

static void spst(lt_amod_t *a, int32_t v, uint32_t r)
{
    uint32_t w = is64(a, v) ? 2u : 1u;

    assert(a != NULL);
    assert(r + w <= LT_MAX_AVGPR);

    if (a->vsk[v] == 1u) {
        vop1(a, I_RDFL, (uint32_t)a->vhm[v], O_VG + r);
        if (w == 2u) vop1(a, I_RDFL, (uint32_t)a->vhm[v] + 1u, O_VG + r + 1u);
        sopp(a, I_NOP, 3u);
        return;
    }
    spadr(a, (uint32_t)a->vhm[v]);
    flat(a, (w == 2u) ? I_GSB2 : I_GSB1, 0u, avr(a, V_A), r, 0u);
    wait(a);
}

static int32_t dfv(const lt_bin_t *n)
{
    if (n->na == 0u || (lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u)
        return LT_V_NONE;
    if (n->a[0] < 0 || (uint32_t)n->a[0] >= LT_MAX_BVAL) return LT_V_NONE;
    return n->a[0];
}

static void rload(lt_amod_t *a, const lt_blk_t *b, uint32_t i)
{
    const lt_bin_t *n  = &b->ins[i];
    uint32_t        fl = lt_ir_ops[n->op].flags;
    uint32_t        k0 = ((fl & LT_IF_SINK) != 0u) ? 0u : 1u;
    uint32_t        k1 = ((fl & LT_IF_LABEL) != 0u) ? 1u : 0u;
    uint32_t        p  = 0u;
    int32_t         d  = dfv(n);

    assert(a != NULL && b != NULL);
    assert(i < b->nins);

    if (a->nspl == 0u) return;
    if (d != LT_V_NONE && a->vsk[d] != 0u) {
        a->vreg[d] = (int32_t)(a->rly + 2u * p);
        p++;
    }
    for (uint32_t k = k0; k + k1 < (uint32_t)n->na && k < LT_MAX_LARG; k++) {
        int32_t v = n->a[k];

        if (v < 0 || (uint32_t)v >= LT_MAX_BVAL || a->vsk[v] == 0u) continue;
        if (p * 2u >= LT_MAX_ARLY) {
            nope(a, LT_W_NOHREG, LT_EFULL, "relay", n->line);
            return;
        }
        spld(a, v, a->rly + 2u * p);
        a->vreg[v] = (int32_t)(a->rly + 2u * p);
        p++;
    }
}

static void rstor(lt_amod_t *a, const lt_blk_t *b, uint32_t i)
{
    const lt_bin_t *n = &b->ins[i];
    int32_t         d = dfv(n);

    assert(a != NULL && b != NULL);
    assert(i < b->nins);

    if (a->nspl == 0u || d == LT_V_NONE || a->vsk[d] == 0u) return;
    if (a->vreg[d] < 0) return;
    spst(a, d, (uint32_t)a->vreg[d]);
}

/* ---- Entry ---- */

void
lt_aini(lt_amod_t *a, lt_gtgt_t t)
{
    assert(a != NULL);
    assert(t < LT_G_COUNT);

    memset(a, 0, sizeof(*a));
    a->tgt = t;
    a->t11 = (t == LT_G_GFX1100) ? 1u : 0u;
    a->w64 = a->t11 ? 0u : 1u;
    a->hc  = 8u;
}

lt_res_t
lt_aemit(lt_amod_t *a, const lt_blk_t *b)
{
    lt_res_t r;

    assert(a != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    if (a->tgt != LT_G_GFX942 && a->tgt != LT_G_GFX1100) return LT_EISA;
    if (b->nval > LT_MAX_BVAL || b->nlbl > LT_MAX_BLBL)  return LT_EFULL;
    if (lt_bfix(b) != LT_OK)                            return LT_EHOLE;
    if (lt_bdef(b) != LT_OK)                            return LT_EHOLE;
    b = lt_aord(b);
    if (b == NULL)                                      return LT_EFULL;

    r = plan(a, b);
    if (r != LT_OK) return r;

    for (uint32_t k = 0; k < a->nmask; k++) {
        uint32_t m = (k < a->nmreg) ? S_MSK + 2u * k : mrly(0u);

        smov(a, m, O_ZERO);
        mput(a, k, m);
    }
    if (a->park) smov(a, S_PARK, O_ZERO);

    for (uint32_t i = 0; i < b->nins; i++) {
        marks(a, b, i);
        rload(a, b, i);
        step(a, b, i);
        rstor(a, b, i);
    }
    marks(a, b, b->nins);
    sopp(a, I_END, 0u);
    patch(a, b);

    if (a->pack != 0u) a->nvgpr = a->vbas + a->smax;
    if (a->depth != 0u) return LT_EBAD;
    return (a->nerr == 0u) ? LT_OK : a->res;
}
/* You've made it to the bottom of this file, congratulations!*/
