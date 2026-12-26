# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN VOP3P: packed math, two halves of a register at once.

isa     gcn
format  vop3p
width   64
match   31:23 = 0b110100111      in gfx900..gfx942
match   31:23 = 0b110011000      in gfx1010..
source  llvm-mc

field   neglo   63:61
field   opselh  60:59
field   src2    58:50
field   src1    49:41
field   src0    40:32
field   op      22:16
field   clamp   15
field   opselh2 14
field   opsel   13:11
field   neghi   10:8
field   vdst    7:0

insn v_pk_mad_i16           op=0x00  in gfx900..
insn v_pk_mul_lo_u16        op=0x01  in gfx900..
insn v_pk_add_i16           op=0x02  in gfx900..
insn v_pk_sub_i16           op=0x03  in gfx900..
insn v_pk_lshlrev_b16       op=0x04  in gfx900..
insn v_pk_lshrrev_b16       op=0x05  in gfx900..
insn v_pk_ashrrev_i16       op=0x06  in gfx900..
insn v_pk_max_i16           op=0x07  in gfx900..
insn v_pk_min_i16           op=0x08  in gfx900..
insn v_pk_mad_u16           op=0x09  in gfx900..
insn v_pk_add_u16           op=0x0A  in gfx900..
insn v_pk_sub_u16           op=0x0B  in gfx900..
insn v_pk_max_u16           op=0x0C  in gfx900..
insn v_pk_min_u16           op=0x0D  in gfx900..
insn v_pk_fma_f16           op=0x0E  in gfx900..
insn v_pk_add_f16           op=0x0F  in gfx900..
insn v_pk_mul_f16           op=0x10  in gfx900..
insn v_pk_min_f16           op=0x11  in gfx900..gfx1151
insn v_pk_max_f16           op=0x12  in gfx900..gfx1151
insn v_mad_mix_f32          op=0x20  in gfx900
insn v_mad_mixlo_f16        op=0x21  in gfx900
insn v_mad_mixhi_f16        op=0x22  in gfx900

insn v_fma_mix_f32          op=0x20  in gfx90a..
insn v_fma_mixlo_f16        op=0x21  in gfx90a..
insn v_fma_mixhi_f16        op=0x22  in gfx90a..
insn v_dot2_f32_f16         op=0x23  in gfx90a..gfx942
insn v_dot2_i32_i16         op=0x26  in gfx90a..gfx942
insn v_dot2_u32_u16         op=0x27  in gfx90a..gfx942
insn v_dot4_i32_i8          op=0x28  in gfx90a..gfx942
insn v_dot4_u32_u8          op=0x29  in gfx90a..gfx942
insn v_dot8_i32_i4          op=0x2A  in gfx90a..gfx942
insn v_dot8_u32_u4          op=0x2B  in gfx90a..gfx942
insn v_pk_fma_f32           op=0x30  in gfx90a..gfx942
insn v_pk_mul_f32           op=0x31  in gfx90a..gfx942
insn v_pk_add_f32           op=0x32  in gfx90a..gfx942
insn v_pk_mov_b32           op=0x33  in gfx90a..gfx942
insn v_accvgpr_read_b32     op=0x58  in gfx90a..gfx942
insn v_accvgpr_write_b32    op=0x59  in gfx90a..gfx942

insn v_dot2_f32_f16         op=0x13  in gfx1011..gfx1012
insn v_dot2_i32_i16         op=0x14  in gfx1011..gfx1012
insn v_dot2_u32_u16         op=0x15  in gfx1011..gfx1012
insn v_dot4_i32_i8          op=0x16  in gfx1011..gfx1012
insn v_dot4_u32_u8          op=0x17  in gfx1011..gfx1012
insn v_dot8_i32_i4          op=0x18  in gfx1011..gfx1012
insn v_dot8_u32_u4          op=0x19  in gfx1011..gfx1012

insn v_dot2_f32_f16         op=0x13  in gfx1030..
insn v_dot2_i32_i16         op=0x14  in gfx1030
insn v_dot2_u32_u16         op=0x15  in gfx1030
insn v_dot4_i32_i8          op=0x16  in gfx1030
insn v_dot4_u32_u8          op=0x17  in gfx1030..
insn v_dot8_i32_i4          op=0x18  in gfx1030
insn v_dot8_u32_u4          op=0x19  in gfx1030..

insn v_dot4_i32_iu8         op=0x16  in gfx1100..
insn v_dot8_i32_iu4         op=0x18  in gfx1100..
insn v_dot2_f32_bf16        op=0x1A  in gfx1100..
insn v_wmma_f32_16x16x16_f16 op=0x40  in gfx1100..
insn v_wmma_f32_16x16x16_bf16 op=0x41  in gfx1100..
insn v_wmma_f16_16x16x16_f16 op=0x42  in gfx1100..
insn v_wmma_bf16_16x16x16_bf16 op=0x43  in gfx1100..
insn v_wmma_i32_16x16x16_iu8 op=0x44  in gfx1100..
insn v_wmma_i32_16x16x16_iu4 op=0x45  in gfx1100..

insn v_pk_min_num_f16       op=0x1B  in gfx1200
insn v_pk_max_num_f16       op=0x1C  in gfx1200
insn v_pk_minimum_f16       op=0x1D  in gfx1200
insn v_pk_maximum_f16       op=0x1E  in gfx1200
insn v_dot4_f32_fp8_bf8     op=0x24  in gfx1200
insn v_dot4_f32_bf8_fp8     op=0x25  in gfx1200
insn v_dot4_f32_fp8_fp8     op=0x26  in gfx1200
insn v_dot4_f32_bf8_bf8     op=0x27  in gfx1200
insn v_wmma_f32_16x16x16_fp8_fp8 op=0x46  in gfx1200
insn v_wmma_f32_16x16x16_fp8_bf8 op=0x47  in gfx1200
insn v_wmma_f32_16x16x16_bf8_fp8 op=0x48  in gfx1200
insn v_wmma_f32_16x16x16_bf8_bf8 op=0x49  in gfx1200
insn v_wmma_i32_16x16x32_iu4 op=0x4A  in gfx1200
insn v_swmmac_f32_16x16x32_f16 op=0x50  in gfx1200
insn v_swmmac_f32_16x16x32_bf16 op=0x51  in gfx1200
insn v_swmmac_f16_16x16x32_f16 op=0x52  in gfx1200
insn v_swmmac_bf16_16x16x32_bf16 op=0x53  in gfx1200
insn v_swmmac_i32_16x16x32_iu8 op=0x54  in gfx1200
insn v_swmmac_i32_16x16x32_iu4 op=0x55  in gfx1200
insn v_swmmac_i32_16x16x64_iu4 op=0x56  in gfx1200
insn v_swmmac_f32_16x16x32_fp8_fp8 op=0x57  in gfx1200
insn v_swmmac_f32_16x16x32_fp8_bf8 op=0x58  in gfx1200
insn v_swmmac_f32_16x16x32_bf8_fp8 op=0x59  in gfx1200
insn v_swmmac_f32_16x16x32_bf8_bf8 op=0x5A  in gfx1200
