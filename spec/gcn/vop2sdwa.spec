# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN VOP2 under SDWA: two sources, a sub-dword of each.

isa     gcn
format  vop2sdwa
width   64
match   31:31 = 0b0              in gfx900..gfx1030
match   8:0   = 0b011111001      in gfx900..gfx1030
source  llvm-mc

field   op      30:25
field   vdst    24:17
field   vsrc1   16:9
field   s1mod   63:56
field   s0mod   55:48
field   dstmod  47:40
field   vsrc0   39:32

insn v_cndmask_b32_sdwa     op=0x00  in gfx900..gfx942
insn v_add_f32_sdwa         op=0x01  in gfx900..gfx942
insn v_sub_f32_sdwa         op=0x02  in gfx900..gfx942
insn v_subrev_f32_sdwa      op=0x03  in gfx900..gfx942
insn v_mul_legacy_f32_sdwa  op=0x04  in gfx900
insn v_mul_f32_sdwa         op=0x05  in gfx900..gfx942
insn v_mul_i32_i24_sdwa     op=0x06  in gfx900..gfx942
insn v_mul_hi_i32_i24_sdwa  op=0x07  in gfx900..gfx942
insn v_mul_u32_u24_sdwa     op=0x08  in gfx900..gfx942
insn v_mul_hi_u32_u24_sdwa  op=0x09  in gfx900..gfx942
insn v_min_f32_sdwa         op=0x0A  in gfx900..gfx942
insn v_max_f32_sdwa         op=0x0B  in gfx900..gfx942
insn v_min_i32_sdwa         op=0x0C  in gfx900..gfx942
insn v_max_i32_sdwa         op=0x0D  in gfx900..gfx942
insn v_min_u32_sdwa         op=0x0E  in gfx900..gfx942
insn v_max_u32_sdwa         op=0x0F  in gfx900..gfx942
insn v_lshrrev_b32_sdwa     op=0x10  in gfx900..gfx942
insn v_ashrrev_i32_sdwa     op=0x11  in gfx900..gfx942
insn v_lshlrev_b32_sdwa     op=0x12  in gfx900..gfx942
insn v_and_b32_sdwa         op=0x13  in gfx900..gfx942
insn v_or_b32_sdwa          op=0x14  in gfx900..gfx942
insn v_xor_b32_sdwa         op=0x15  in gfx900..gfx942
insn v_add_co_u32_sdwa      op=0x19  in gfx900..gfx942
insn v_sub_co_u32_sdwa      op=0x1A  in gfx900..gfx942
insn v_subrev_co_u32_sdwa   op=0x1B  in gfx900..gfx942
insn v_addc_co_u32_sdwa     op=0x1C  in gfx900..gfx942
insn v_subb_co_u32_sdwa     op=0x1D  in gfx900..gfx942
insn v_subbrev_co_u32_sdwa  op=0x1E  in gfx900..gfx942
insn v_add_f16_sdwa         op=0x1F  in gfx900..gfx942
insn v_sub_f16_sdwa         op=0x20  in gfx900..gfx942
insn v_subrev_f16_sdwa      op=0x21  in gfx900..gfx942
insn v_mul_f16_sdwa         op=0x22  in gfx900..gfx942
insn v_add_u16_sdwa         op=0x26  in gfx900..gfx942
insn v_sub_u16_sdwa         op=0x27  in gfx900..gfx942
insn v_subrev_u16_sdwa      op=0x28  in gfx900..gfx942
insn v_mul_lo_u16_sdwa      op=0x29  in gfx900..gfx942
insn v_lshlrev_b16_sdwa     op=0x2A  in gfx900..gfx942
insn v_lshrrev_b16_sdwa     op=0x2B  in gfx900..gfx942
insn v_ashrrev_i16_sdwa     op=0x2C  in gfx900..gfx942
insn v_max_f16_sdwa         op=0x2D  in gfx900..gfx942
insn v_min_f16_sdwa         op=0x2E  in gfx900..gfx942
insn v_max_u16_sdwa         op=0x2F  in gfx900..gfx942
insn v_max_i16_sdwa         op=0x30  in gfx900..gfx942
insn v_min_u16_sdwa         op=0x31  in gfx900..gfx942
insn v_min_i16_sdwa         op=0x32  in gfx900..gfx942
insn v_ldexp_f16_sdwa       op=0x33  in gfx900..gfx942
insn v_add_u32_sdwa         op=0x34  in gfx900..gfx942
insn v_sub_u32_sdwa         op=0x35  in gfx900..gfx942
insn v_subrev_u32_sdwa      op=0x36  in gfx900..gfx942

insn v_xnor_b32_sdwa        op=0x3D  in gfx90a..gfx942

insn v_cndmask_b32_sdwa     op=0x01  in gfx1010..gfx1030
insn v_sub_f32_sdwa         op=0x04  in gfx1010..gfx1030
insn v_subrev_f32_sdwa      op=0x05  in gfx1010..gfx1030
insn v_mul_legacy_f32_sdwa  op=0x07  in gfx1010..gfx1030
insn v_mul_f32_sdwa         op=0x08  in gfx1010..gfx1030
insn v_mul_i32_i24_sdwa     op=0x09  in gfx1010..gfx1030
insn v_mul_hi_i32_i24_sdwa  op=0x0A  in gfx1010..gfx1030
insn v_mul_u32_u24_sdwa     op=0x0B  in gfx1010..gfx1030
insn v_mul_hi_u32_u24_sdwa  op=0x0C  in gfx1010..gfx1030
insn v_min_f32_sdwa         op=0x0F  in gfx1010..gfx1030
insn v_max_f32_sdwa         op=0x10  in gfx1010..gfx1030
insn v_min_i32_sdwa         op=0x11  in gfx1010..gfx1030
insn v_max_i32_sdwa         op=0x12  in gfx1010..gfx1030
insn v_min_u32_sdwa         op=0x13  in gfx1010..gfx1030
insn v_max_u32_sdwa         op=0x14  in gfx1010..gfx1030
insn v_lshrrev_b32_sdwa     op=0x16  in gfx1010..gfx1030
insn v_ashrrev_i32_sdwa     op=0x18  in gfx1010..gfx1030
insn v_lshlrev_b32_sdwa     op=0x1A  in gfx1010..gfx1030
insn v_and_b32_sdwa         op=0x1B  in gfx1010..gfx1030
insn v_or_b32_sdwa          op=0x1C  in gfx1010..gfx1030
insn v_xor_b32_sdwa         op=0x1D  in gfx1010..gfx1030
insn v_xnor_b32_sdwa        op=0x1E  in gfx1010..gfx1030
insn v_add_nc_u32_sdwa      op=0x25  in gfx1010..gfx1030
insn v_sub_nc_u32_sdwa      op=0x26  in gfx1010..gfx1030
insn v_subrev_nc_u32_sdwa   op=0x27  in gfx1010..gfx1030
insn v_add_co_ci_u32_sdwa   op=0x28  in gfx1010..gfx1030
insn v_sub_co_ci_u32_sdwa   op=0x29  in gfx1010..gfx1030
insn v_subrev_co_ci_u32_sdwa op=0x2A  in gfx1010..gfx1030
insn v_cvt_pkrtz_f16_f32_sdwa op=0x2F  in gfx1010..gfx1030
insn v_add_f16_sdwa         op=0x32  in gfx1010..gfx1030
insn v_sub_f16_sdwa         op=0x33  in gfx1010..gfx1030
insn v_subrev_f16_sdwa      op=0x34  in gfx1010..gfx1030
insn v_mul_f16_sdwa         op=0x35  in gfx1010..gfx1030
insn v_max_f16_sdwa         op=0x39  in gfx1010..gfx1030
insn v_min_f16_sdwa         op=0x3A  in gfx1010..gfx1030
insn v_ldexp_f16_sdwa       op=0x3B  in gfx1010..gfx1030
