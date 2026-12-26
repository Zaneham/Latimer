# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN SOP2: two scalar sources, one scalar destination.

isa     gcn
format  sop2
width   32
match   31:30 = 0b10
source  llvm-mc

field   op      29:23
field   sdst    22:16
field   ssrc1   15:8
field   ssrc0   7:0

insn s_add_u32              op=0x00  in gfx900..gfx1151
insn s_sub_u32              op=0x01  in gfx900..gfx1151
insn s_add_i32              op=0x02  in gfx900..gfx1151
insn s_sub_i32              op=0x03  in gfx900..gfx1151
insn s_addc_u32             op=0x04  in gfx900..gfx1151
insn s_subb_u32             op=0x05  in gfx900..gfx1151
insn s_min_i32              op=0x06  in gfx900..gfx1030
insn s_min_u32              op=0x07  in gfx900..gfx1030
insn s_max_i32              op=0x08  in gfx900..gfx1030
insn s_max_u32              op=0x09  in gfx900..gfx1030
insn s_cselect_b32          op=0x0A  in gfx900..gfx1030
insn s_cselect_b64          op=0x0B  in gfx900..gfx1030
insn s_and_b32              op=0x0C  in gfx900..gfx942
insn s_and_b64              op=0x0D  in gfx900..gfx942
insn s_or_b32               op=0x0E  in gfx900..gfx942
insn s_or_b64               op=0x0F  in gfx900..gfx942
insn s_xor_b32              op=0x10  in gfx900..gfx942
insn s_xor_b64              op=0x11  in gfx900..gfx942
insn s_andn2_b32            op=0x12  in gfx900..gfx942
insn s_andn2_b64            op=0x13  in gfx900..gfx942
insn s_orn2_b32             op=0x14  in gfx900..gfx942
insn s_orn2_b64             op=0x15  in gfx900..gfx942
insn s_nand_b32             op=0x16  in gfx900..gfx942
insn s_nand_b64             op=0x17  in gfx900..gfx942
insn s_nor_b32              op=0x18  in gfx900..gfx942
insn s_nor_b64              op=0x19  in gfx900..gfx942
insn s_xnor_b32             op=0x1A  in gfx900..gfx942
insn s_xnor_b64             op=0x1B  in gfx900..gfx942
insn s_lshl_b32             op=0x1C  in gfx900..gfx942
insn s_lshl_b64             op=0x1D  in gfx900..gfx942
insn s_lshr_b32             op=0x1E  in gfx900..gfx942
insn s_lshr_b64             op=0x1F  in gfx900..gfx942
insn s_ashr_i32             op=0x20  in gfx900..gfx942
insn s_ashr_i64             op=0x21  in gfx900..gfx942
insn s_bfm_b32              op=0x22  in gfx900..gfx942
insn s_bfm_b64              op=0x23  in gfx900..gfx942
insn s_mul_i32              op=0x24  in gfx900..gfx942
insn s_bfe_u32              op=0x25  in gfx900..gfx942
insn s_bfe_i32              op=0x26  in gfx900..gfx942
insn s_bfe_u64              op=0x27  in gfx900..gfx942
insn s_bfe_i64              op=0x28  in gfx900..gfx942
insn s_cbranch_g_fork       op=0x29  in gfx900..gfx942       is branch
insn s_absdiff_i32          op=0x2A  in gfx900..gfx942
insn s_rfe_restore_b64      op=0x2B  in gfx900..gfx942
insn s_mul_hi_u32           op=0x2C  in gfx900..gfx942
insn s_mul_hi_i32           op=0x2D  in gfx900..gfx942
insn s_lshl1_add_u32        op=0x2E  in gfx900..gfx1030
insn s_lshl2_add_u32        op=0x2F  in gfx900..gfx1030
insn s_lshl3_add_u32        op=0x30  in gfx900..gfx1030
insn s_lshl4_add_u32        op=0x31  in gfx900..gfx1030
insn s_pack_ll_b32_b16      op=0x32  in gfx900..
insn s_pack_lh_b32_b16      op=0x33  in gfx900..
insn s_pack_hh_b32_b16      op=0x34  in gfx900..

insn s_and_b32              op=0x0E  in gfx1010..gfx1030
insn s_and_b64              op=0x0F  in gfx1010..gfx1030
insn s_or_b32               op=0x10  in gfx1010..gfx1030
insn s_or_b64               op=0x11  in gfx1010..gfx1030
insn s_xor_b32              op=0x12  in gfx1010..gfx1030
insn s_xor_b64              op=0x13  in gfx1010..gfx1030
insn s_andn2_b32            op=0x14  in gfx1010..gfx1030
insn s_andn2_b64            op=0x15  in gfx1010..gfx1030
insn s_orn2_b32             op=0x16  in gfx1010..gfx1030
insn s_orn2_b64             op=0x17  in gfx1010..gfx1030
insn s_nand_b32             op=0x18  in gfx1010..gfx1030
insn s_nand_b64             op=0x19  in gfx1010..gfx1030
insn s_nor_b32              op=0x1A  in gfx1010..gfx1030
insn s_nor_b64              op=0x1B  in gfx1010..gfx1030
insn s_xnor_b32             op=0x1C  in gfx1010..gfx1030
insn s_xnor_b64             op=0x1D  in gfx1010..gfx1030
insn s_lshl_b32             op=0x1E  in gfx1010..gfx1030
insn s_lshl_b64             op=0x1F  in gfx1010..gfx1030
insn s_lshr_b32             op=0x20  in gfx1010..gfx1030
insn s_lshr_b64             op=0x21  in gfx1010..gfx1030
insn s_ashr_i32             op=0x22  in gfx1010..gfx1030
insn s_ashr_i64             op=0x23  in gfx1010..gfx1030
insn s_bfm_b32              op=0x24  in gfx1010..gfx1030
insn s_bfm_b64              op=0x25  in gfx1010..gfx1030
insn s_mul_i32              op=0x26  in gfx1010..gfx1030
insn s_bfe_u32              op=0x27  in gfx1010..gfx1030
insn s_bfe_i32              op=0x28  in gfx1010..gfx1030
insn s_bfe_u64              op=0x29  in gfx1010..gfx1030
insn s_bfe_i64              op=0x2A  in gfx1010..gfx1030
insn s_absdiff_i32          op=0x2C  in gfx1010..gfx1030
insn s_mul_hi_u32           op=0x35  in gfx1010..gfx1030
insn s_mul_hi_i32           op=0x36  in gfx1010..gfx1030

insn s_absdiff_i32          op=0x06  in gfx1100..
insn s_lshl_b32             op=0x08  in gfx1100..
insn s_lshl_b64             op=0x09  in gfx1100..
insn s_lshr_b32             op=0x0A  in gfx1100..
insn s_lshr_b64             op=0x0B  in gfx1100..
insn s_ashr_i32             op=0x0C  in gfx1100..
insn s_ashr_i64             op=0x0D  in gfx1100..
insn s_lshl1_add_u32        op=0x0E  in gfx1100..
insn s_lshl2_add_u32        op=0x0F  in gfx1100..
insn s_lshl3_add_u32        op=0x10  in gfx1100..
insn s_lshl4_add_u32        op=0x11  in gfx1100..
insn s_min_i32              op=0x12  in gfx1100..
insn s_min_u32              op=0x13  in gfx1100..
insn s_max_i32              op=0x14  in gfx1100..
insn s_max_u32              op=0x15  in gfx1100..
insn s_and_b32              op=0x16  in gfx1100..
insn s_and_b64              op=0x17  in gfx1100..
insn s_or_b32               op=0x18  in gfx1100..
insn s_or_b64               op=0x19  in gfx1100..
insn s_xor_b32              op=0x1A  in gfx1100..
insn s_xor_b64              op=0x1B  in gfx1100..
insn s_nand_b32             op=0x1C  in gfx1100..
insn s_nand_b64             op=0x1D  in gfx1100..
insn s_nor_b32              op=0x1E  in gfx1100..
insn s_nor_b64              op=0x1F  in gfx1100..
insn s_xnor_b32             op=0x20  in gfx1100..
insn s_xnor_b64             op=0x21  in gfx1100..
insn s_and_not1_b32         op=0x22  in gfx1100..
insn s_and_not1_b64         op=0x23  in gfx1100..
insn s_or_not1_b32          op=0x24  in gfx1100..
insn s_or_not1_b64          op=0x25  in gfx1100..
insn s_bfe_u32              op=0x26  in gfx1100..
insn s_bfe_i32              op=0x27  in gfx1100..
insn s_bfe_u64              op=0x28  in gfx1100..
insn s_bfe_i64              op=0x29  in gfx1100..
insn s_bfm_b32              op=0x2A  in gfx1100..
insn s_bfm_b64              op=0x2B  in gfx1100..
insn s_mul_i32              op=0x2C  in gfx1100..
insn s_mul_hi_u32           op=0x2D  in gfx1100..
insn s_mul_hi_i32           op=0x2E  in gfx1100..
insn s_cselect_b32          op=0x30  in gfx1100..
insn s_cselect_b64          op=0x31  in gfx1100..
insn s_pack_hl_b32_b16      op=0x35  in gfx1100..

insn s_add_f32              op=0x40  in gfx1150..
insn s_sub_f32              op=0x41  in gfx1150..
insn s_min_f32              op=0x42  in gfx1150..gfx1151
insn s_max_f32              op=0x43  in gfx1150..gfx1151
insn s_mul_f32              op=0x44  in gfx1150..
insn s_fmaak_f32            op=0x45  in gfx1150..
insn s_fmamk_f32            op=0x46  in gfx1150..
insn s_fmac_f32             op=0x47  in gfx1150..
insn s_cvt_pk_rtz_f16_f32   op=0x48  in gfx1150..
insn s_add_f16              op=0x49  in gfx1150..
insn s_sub_f16              op=0x4A  in gfx1150..
insn s_min_f16              op=0x4B  in gfx1150..gfx1151
insn s_max_f16              op=0x4C  in gfx1150..gfx1151
insn s_mul_f16              op=0x4D  in gfx1150..
insn s_fmac_f16             op=0x4E  in gfx1150..

insn s_add_co_u32           op=0x00  in gfx1200
insn s_sub_co_u32           op=0x01  in gfx1200
insn s_add_co_i32           op=0x02  in gfx1200
insn s_sub_co_i32           op=0x03  in gfx1200
insn s_add_co_ci_u32        op=0x04  in gfx1200
insn s_sub_co_ci_u32        op=0x05  in gfx1200
insn s_min_num_f32          op=0x42  in gfx1200
insn s_max_num_f32          op=0x43  in gfx1200
insn s_min_num_f16          op=0x4B  in gfx1200
insn s_max_num_f16          op=0x4C  in gfx1200
insn s_minimum_f32          op=0x4F  in gfx1200
insn s_maximum_f32          op=0x50  in gfx1200
insn s_minimum_f16          op=0x51  in gfx1200
insn s_maximum_f16          op=0x52  in gfx1200
insn s_add_nc_u64           op=0x53  in gfx1200
insn s_sub_nc_u64           op=0x54  in gfx1200
insn s_mul_u64              op=0x55  in gfx1200
