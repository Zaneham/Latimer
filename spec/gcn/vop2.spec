# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN VOP2: vector ALU, two sources, one VGPR destination.

isa     gcn
format  vop2
width   32
match   31:31 = 0b0
source  llvm-mc

field   op      30:25
field   vdst    24:17
field   vsrc1   16:9
field   src0    8:0

insn v_cndmask_b32_e32      op=0x00  in gfx900..gfx942
insn v_add_f32_e32          op=0x01  in gfx900..gfx942
insn v_sub_f32_e32          op=0x02  in gfx900..gfx942
insn v_subrev_f32_e32       op=0x03  in gfx900..gfx942
insn v_mul_legacy_f32_e32   op=0x04  in gfx900
insn v_mul_f32_e32          op=0x05  in gfx900..gfx942
insn v_mul_i32_i24_e32      op=0x06  in gfx900..gfx942
insn v_mul_hi_i32_i24_e32   op=0x07  in gfx900..gfx942
insn v_mul_u32_u24_e32      op=0x08  in gfx900..gfx942
insn v_mul_hi_u32_u24_e32   op=0x09  in gfx900..gfx942
insn v_min_f32_e32          op=0x0A  in gfx900..gfx942
insn v_max_f32_e32          op=0x0B  in gfx900..gfx942
insn v_min_i32_e32          op=0x0C  in gfx900..gfx942
insn v_max_i32_e32          op=0x0D  in gfx900..gfx942
insn v_min_u32_e32          op=0x0E  in gfx900..gfx942
insn v_max_u32_e32          op=0x0F  in gfx900..gfx942
insn v_lshrrev_b32_e32      op=0x10  in gfx900..gfx942
insn v_ashrrev_i32_e32      op=0x11  in gfx900..gfx942
insn v_lshlrev_b32_e32      op=0x12  in gfx900..gfx942
insn v_and_b32_e32          op=0x13  in gfx900..gfx942
insn v_or_b32_e32           op=0x14  in gfx900..gfx942
insn v_xor_b32_e32          op=0x15  in gfx900..gfx942
insn v_mac_f32_e32          op=0x16  in gfx900..gfx90a
insn v_add_co_u32_e32       op=0x19  in gfx900..gfx942
insn v_sub_co_u32_e32       op=0x1A  in gfx900..gfx942
insn v_subrev_co_u32_e32    op=0x1B  in gfx900..gfx942
insn v_addc_co_u32_e32      op=0x1C  in gfx900..gfx942
insn v_subb_co_u32_e32      op=0x1D  in gfx900..gfx942
insn v_subbrev_co_u32_e32   op=0x1E  in gfx900..gfx942
insn v_add_f16_e32          op=0x1F  in gfx900..gfx942
insn v_sub_f16_e32          op=0x20  in gfx900..gfx942
insn v_subrev_f16_e32       op=0x21  in gfx900..gfx942
insn v_mul_f16_e32          op=0x22  in gfx900..gfx942
insn v_mac_f16_e32          op=0x23  in gfx900..gfx942
insn v_add_u16_e32          op=0x26  in gfx900..gfx942
insn v_sub_u16_e32          op=0x27  in gfx900..gfx942
insn v_subrev_u16_e32       op=0x28  in gfx900..gfx942
insn v_mul_lo_u16_e32       op=0x29  in gfx900..gfx942
insn v_lshlrev_b16_e32      op=0x2A  in gfx900..gfx942
insn v_lshrrev_b16_e32      op=0x2B  in gfx900..gfx942
insn v_ashrrev_i16_e32      op=0x2C  in gfx900..gfx942
insn v_max_f16_e32          op=0x2D  in gfx900..gfx942
insn v_min_f16_e32          op=0x2E  in gfx900..gfx942
insn v_max_u16_e32          op=0x2F  in gfx900..gfx942
insn v_max_i16_e32          op=0x30  in gfx900..gfx942
insn v_min_u16_e32          op=0x31  in gfx900..gfx942
insn v_min_i16_e32          op=0x32  in gfx900..gfx942
insn v_ldexp_f16_e32        op=0x33  in gfx900..gfx942
insn v_add_u32_e32          op=0x34  in gfx900..gfx942
insn v_sub_u32_e32          op=0x35  in gfx900..gfx942
insn v_subrev_u32_e32       op=0x36  in gfx900..gfx942

insn v_fmac_f64_e32         op=0x04  in gfx90a..gfx942
insn v_dot2c_f32_f16_e32    op=0x37  in gfx90a..gfx942
insn v_dot2c_i32_i16_e32    op=0x38  in gfx90a..gfx942
insn v_dot4c_i32_i8_e32     op=0x39  in gfx90a..gfx942
insn v_dot8c_i32_i4_e32     op=0x3A  in gfx90a..gfx942
insn v_fmac_f32_e32         op=0x3B  in gfx90a..gfx942
insn v_pk_fmac_f16_e32      op=0x3C  in gfx90a..gfx942
insn v_xnor_b32_e32         op=0x3D  in gfx90a..gfx942

insn v_cndmask_b32_e32      op=0x01  in gfx1010..
insn v_add_f32_e32          op=0x03  in gfx1010..
insn v_sub_f32_e32          op=0x04  in gfx1010..
insn v_subrev_f32_e32       op=0x05  in gfx1010..
insn v_mac_legacy_f32_e32   op=0x06  in gfx1010..gfx1013
insn v_mul_legacy_f32_e32   op=0x07  in gfx1010..gfx1030
insn v_mul_f32_e32          op=0x08  in gfx1010..
insn v_mul_i32_i24_e32      op=0x09  in gfx1010..
insn v_mul_hi_i32_i24_e32   op=0x0A  in gfx1010..
insn v_mul_u32_u24_e32      op=0x0B  in gfx1010..
insn v_mul_hi_u32_u24_e32   op=0x0C  in gfx1010..
insn v_min_f32_e32          op=0x0F  in gfx1010..gfx1151
insn v_max_f32_e32          op=0x10  in gfx1010..gfx1151
insn v_min_i32_e32          op=0x11  in gfx1010..
insn v_max_i32_e32          op=0x12  in gfx1010..
insn v_min_u32_e32          op=0x13  in gfx1010..
insn v_max_u32_e32          op=0x14  in gfx1010..
insn v_lshrrev_b32_e32      op=0x16  in gfx1010..gfx1030
insn v_ashrrev_i32_e32      op=0x18  in gfx1010..gfx1030
insn v_lshlrev_b32_e32      op=0x1A  in gfx1010..gfx1030
insn v_and_b32_e32          op=0x1B  in gfx1010..
insn v_or_b32_e32           op=0x1C  in gfx1010..
insn v_xor_b32_e32          op=0x1D  in gfx1010..
insn v_xnor_b32_e32         op=0x1E  in gfx1010..
insn v_mac_f32_e32          op=0x1F  in gfx1010..gfx1013
insn v_add_nc_u32_e32       op=0x25  in gfx1010..
insn v_sub_nc_u32_e32       op=0x26  in gfx1010..
insn v_subrev_nc_u32_e32    op=0x27  in gfx1010..
insn v_add_co_ci_u32_e32    op=0x28  in gfx1010..gfx1030
insn v_sub_co_ci_u32_e32    op=0x29  in gfx1010..gfx1030
insn v_subrev_co_ci_u32_e32 op=0x2A  in gfx1010..gfx1030
insn v_fmac_f32_e32         op=0x2B  in gfx1010..
insn v_cvt_pkrtz_f16_f32_e32 op=0x2F  in gfx1010..gfx1030
insn v_add_f16_e32          op=0x32  in gfx1010..
insn v_sub_f16_e32          op=0x33  in gfx1010..
insn v_subrev_f16_e32       op=0x34  in gfx1010..
insn v_mul_f16_e32          op=0x35  in gfx1010..
insn v_fmac_f16_e32         op=0x36  in gfx1010..
insn v_max_f16_e32          op=0x39  in gfx1010..gfx1151
insn v_min_f16_e32          op=0x3A  in gfx1010..gfx1151
insn v_ldexp_f16_e32        op=0x3B  in gfx1010..
insn v_pk_fmac_f16          op=0x3C  in gfx1010..

insn v_dot2c_f32_f16        op=0x02  in gfx1011..gfx1012
insn v_dot4c_i32_i8         op=0x0D  in gfx1011..gfx1012

insn v_dot2c_f32_f16        op=0x02  in gfx1030
insn v_fmac_legacy_f32_e32  op=0x06  in gfx1030
insn v_dot4c_i32_i8         op=0x0D  in gfx1030

insn v_dot2acc_f32_f16      op=0x02  in gfx1100..gfx1151
insn v_fmac_dx9_zero_f32_e32 op=0x06  in gfx1100..gfx1151
insn v_mul_dx9_zero_f32_e32 op=0x07  in gfx1100..
insn v_lshlrev_b32_e32      op=0x18  in gfx1100..
insn v_lshrrev_b32_e32      op=0x19  in gfx1100..
insn v_ashrrev_i32_e32      op=0x1A  in gfx1100..
insn v_add_co_ci_u32_e32    op=0x20  in gfx1100..
insn v_sub_co_ci_u32_e32    op=0x21  in gfx1100..
insn v_subrev_co_ci_u32_e32 op=0x22  in gfx1100..
insn v_cvt_pk_rtz_f16_f32_e32 op=0x2F  in gfx1100..

insn v_add_f64_e32          op=0x02  in gfx1200
insn v_mul_f64_e32          op=0x06  in gfx1200
insn v_min_num_f64_e32      op=0x0D  in gfx1200
insn v_max_num_f64_e32      op=0x0E  in gfx1200
insn v_min_num_f32_e32      op=0x15  in gfx1200
insn v_max_num_f32_e32      op=0x16  in gfx1200
insn v_lshlrev_b64_e32      op=0x1F  in gfx1200
insn v_min_num_f16_e32      op=0x30  in gfx1200
insn v_max_num_f16_e32      op=0x31  in gfx1200
