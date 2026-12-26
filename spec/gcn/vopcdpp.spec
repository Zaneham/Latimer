# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN VOPC under DPP: compare with the first source permuted.

isa     gcn
format  vopcdpp
width   64
match   31:25 = 0b0111110        in gfx1100..
match   8:0   = 0b011111010      in gfx1100..
source  llvm-mc

field   op      24:17
field   vsrc1   16:9
field   rowmsk  63:60
field   bankmsk 59:56
field   dppmod  55:52
field   bc      51
field   fi      50              in gfx1010..
field   rsv     50:49           in gfx900..gfx942
field   rsv     49              in gfx1010..
field   dppctl  48:40
field   vsrc0   39:32

insn v_cmp_f_f16            op=0x00  in gfx1100..gfx1151
insn v_cmp_lt_f16           op=0x01  in gfx1100..
insn v_cmp_eq_f16           op=0x02  in gfx1100..
insn v_cmp_le_f16           op=0x03  in gfx1100..
insn v_cmp_gt_f16           op=0x04  in gfx1100..
insn v_cmp_lg_f16           op=0x05  in gfx1100..
insn v_cmp_ge_f16           op=0x06  in gfx1100..
insn v_cmp_o_f16            op=0x07  in gfx1100..
insn v_cmp_u_f16            op=0x08  in gfx1100..
insn v_cmp_nge_f16          op=0x09  in gfx1100..
insn v_cmp_nlg_f16          op=0x0A  in gfx1100..
insn v_cmp_ngt_f16          op=0x0B  in gfx1100..
insn v_cmp_nle_f16          op=0x0C  in gfx1100..
insn v_cmp_neq_f16          op=0x0D  in gfx1100..
insn v_cmp_nlt_f16          op=0x0E  in gfx1100..
insn v_cmp_t_f16            op=0x0F  in gfx1100..gfx1151
insn v_cmp_f_f32            op=0x10  in gfx1100..gfx1151
insn v_cmp_lt_f32           op=0x11  in gfx1100..
insn v_cmp_eq_f32           op=0x12  in gfx1100..
insn v_cmp_le_f32           op=0x13  in gfx1100..
insn v_cmp_gt_f32           op=0x14  in gfx1100..
insn v_cmp_lg_f32           op=0x15  in gfx1100..
insn v_cmp_ge_f32           op=0x16  in gfx1100..
insn v_cmp_o_f32            op=0x17  in gfx1100..
insn v_cmp_u_f32            op=0x18  in gfx1100..
insn v_cmp_nge_f32          op=0x19  in gfx1100..
insn v_cmp_nlg_f32          op=0x1A  in gfx1100..
insn v_cmp_ngt_f32          op=0x1B  in gfx1100..
insn v_cmp_nle_f32          op=0x1C  in gfx1100..
insn v_cmp_neq_f32          op=0x1D  in gfx1100..
insn v_cmp_nlt_f32          op=0x1E  in gfx1100..
insn v_cmp_t_f32            op=0x1F  in gfx1100..gfx1151
insn v_cmp_lt_i16           op=0x31  in gfx1100..
insn v_cmp_eq_i16           op=0x32  in gfx1100..
insn v_cmp_le_i16           op=0x33  in gfx1100..
insn v_cmp_gt_i16           op=0x34  in gfx1100..
insn v_cmp_ne_i16           op=0x35  in gfx1100..
insn v_cmp_ge_i16           op=0x36  in gfx1100..
insn v_cmp_lt_u16           op=0x39  in gfx1100..
insn v_cmp_eq_u16           op=0x3A  in gfx1100..
insn v_cmp_le_u16           op=0x3B  in gfx1100..
insn v_cmp_gt_u16           op=0x3C  in gfx1100..
insn v_cmp_ne_u16           op=0x3D  in gfx1100..
insn v_cmp_ge_u16           op=0x3E  in gfx1100..
insn v_cmp_f_i32            op=0x40  in gfx1100..gfx1151
insn v_cmp_lt_i32           op=0x41  in gfx1100..
insn v_cmp_eq_i32           op=0x42  in gfx1100..
insn v_cmp_le_i32           op=0x43  in gfx1100..
insn v_cmp_gt_i32           op=0x44  in gfx1100..
insn v_cmp_ne_i32           op=0x45  in gfx1100..
insn v_cmp_ge_i32           op=0x46  in gfx1100..
insn v_cmp_t_i32            op=0x47  in gfx1100..gfx1151
insn v_cmp_f_u32            op=0x48  in gfx1100..gfx1151
insn v_cmp_lt_u32           op=0x49  in gfx1100..
insn v_cmp_eq_u32           op=0x4A  in gfx1100..
insn v_cmp_le_u32           op=0x4B  in gfx1100..
insn v_cmp_gt_u32           op=0x4C  in gfx1100..
insn v_cmp_ne_u32           op=0x4D  in gfx1100..
insn v_cmp_ge_u32           op=0x4E  in gfx1100..
insn v_cmp_t_u32            op=0x4F  in gfx1100..gfx1151
insn v_cmp_class_f16        op=0x7D  in gfx1100..
insn v_cmp_class_f32        op=0x7E  in gfx1100..
insn v_cmpx_f_f16           op=0x80  in gfx1100..gfx1151
insn v_cmpx_lt_f16          op=0x81  in gfx1100..
insn v_cmpx_eq_f16          op=0x82  in gfx1100..
insn v_cmpx_le_f16          op=0x83  in gfx1100..
insn v_cmpx_gt_f16          op=0x84  in gfx1100..
insn v_cmpx_lg_f16          op=0x85  in gfx1100..
insn v_cmpx_ge_f16          op=0x86  in gfx1100..
insn v_cmpx_o_f16           op=0x87  in gfx1100..
insn v_cmpx_u_f16           op=0x88  in gfx1100..
insn v_cmpx_nge_f16         op=0x89  in gfx1100..
insn v_cmpx_nlg_f16         op=0x8A  in gfx1100..
insn v_cmpx_ngt_f16         op=0x8B  in gfx1100..
insn v_cmpx_nle_f16         op=0x8C  in gfx1100..
insn v_cmpx_neq_f16         op=0x8D  in gfx1100..
insn v_cmpx_nlt_f16         op=0x8E  in gfx1100..
insn v_cmpx_t_f16           op=0x8F  in gfx1100..gfx1151
insn v_cmpx_f_f32           op=0x90  in gfx1100..gfx1151
insn v_cmpx_lt_f32          op=0x91  in gfx1100..
insn v_cmpx_eq_f32          op=0x92  in gfx1100..
insn v_cmpx_le_f32          op=0x93  in gfx1100..
insn v_cmpx_gt_f32          op=0x94  in gfx1100..
insn v_cmpx_lg_f32          op=0x95  in gfx1100..
insn v_cmpx_ge_f32          op=0x96  in gfx1100..
insn v_cmpx_o_f32           op=0x97  in gfx1100..
insn v_cmpx_u_f32           op=0x98  in gfx1100..
insn v_cmpx_nge_f32         op=0x99  in gfx1100..
insn v_cmpx_nlg_f32         op=0x9A  in gfx1100..
insn v_cmpx_ngt_f32         op=0x9B  in gfx1100..
insn v_cmpx_nle_f32         op=0x9C  in gfx1100..
insn v_cmpx_neq_f32         op=0x9D  in gfx1100..
insn v_cmpx_nlt_f32         op=0x9E  in gfx1100..
insn v_cmpx_t_f32           op=0x9F  in gfx1100..gfx1151
insn v_cmpx_lt_i16          op=0xB1  in gfx1100..
insn v_cmpx_eq_i16          op=0xB2  in gfx1100..
insn v_cmpx_le_i16          op=0xB3  in gfx1100..
insn v_cmpx_gt_i16          op=0xB4  in gfx1100..
insn v_cmpx_ne_i16          op=0xB5  in gfx1100..
insn v_cmpx_ge_i16          op=0xB6  in gfx1100..
insn v_cmpx_lt_u16          op=0xB9  in gfx1100..
insn v_cmpx_eq_u16          op=0xBA  in gfx1100..
insn v_cmpx_le_u16          op=0xBB  in gfx1100..
insn v_cmpx_gt_u16          op=0xBC  in gfx1100..
insn v_cmpx_ne_u16          op=0xBD  in gfx1100..
insn v_cmpx_ge_u16          op=0xBE  in gfx1100..
insn v_cmpx_f_i32           op=0xC0  in gfx1100..gfx1151
insn v_cmpx_lt_i32          op=0xC1  in gfx1100..
insn v_cmpx_eq_i32          op=0xC2  in gfx1100..
insn v_cmpx_le_i32          op=0xC3  in gfx1100..
insn v_cmpx_gt_i32          op=0xC4  in gfx1100..
insn v_cmpx_ne_i32          op=0xC5  in gfx1100..
insn v_cmpx_ge_i32          op=0xC6  in gfx1100..
insn v_cmpx_t_i32           op=0xC7  in gfx1100..gfx1151
insn v_cmpx_f_u32           op=0xC8  in gfx1100..gfx1151
insn v_cmpx_lt_u32          op=0xC9  in gfx1100..
insn v_cmpx_eq_u32          op=0xCA  in gfx1100..
insn v_cmpx_le_u32          op=0xCB  in gfx1100..
insn v_cmpx_gt_u32          op=0xCC  in gfx1100..
insn v_cmpx_ne_u32          op=0xCD  in gfx1100..
insn v_cmpx_ge_u32          op=0xCE  in gfx1100..
insn v_cmpx_t_u32           op=0xCF  in gfx1100..gfx1151
insn v_cmpx_class_f16       op=0xFD  in gfx1100..
insn v_cmpx_class_f32       op=0xFE  in gfx1100..
