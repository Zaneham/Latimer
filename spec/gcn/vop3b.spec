# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN VOP3B: vector ALU with a scalar destination as well.

isa     gcn
format  vop3b
width   64
match   31:26 = 0b110100         in gfx900..gfx942
match   31:26 = 0b110101         in gfx1010..
source  llvm-mc

field   neg     63:61
field   omod    60:59
field   src2    58:50
field   src1    49:41
field   src0    40:32
field   op      25:16
field   clamp   15
field   sdst    14:8
field   vdst    7:0

insn v_add_co_u32_e64       op=0x119  in gfx900..gfx942
insn v_sub_co_u32_e64       op=0x11A  in gfx900..gfx942
insn v_subrev_co_u32_e64    op=0x11B  in gfx900..gfx942
insn v_addc_co_u32_e64      op=0x11C  in gfx900..gfx942
insn v_subb_co_u32_e64      op=0x11D  in gfx900..gfx942
insn v_subbrev_co_u32_e64   op=0x11E  in gfx900..gfx942
insn v_div_scale_f32        op=0x1E0  in gfx900..gfx942
insn v_div_scale_f64        op=0x1E1  in gfx900..gfx942
insn v_mad_u64_u32          op=0x1E8  in gfx900..gfx942
insn v_mad_i64_i32          op=0x1E9  in gfx900..gfx942

insn v_add_co_ci_u32_e64    op=0x128  in gfx1010..gfx1030
insn v_sub_co_ci_u32_e64    op=0x129  in gfx1010..gfx1030
insn v_subrev_co_ci_u32_e64 op=0x12A  in gfx1010..gfx1030
insn v_div_scale_f32        op=0x16D  in gfx1010..gfx1030
insn v_div_scale_f64        op=0x16E  in gfx1010..gfx1030
insn v_mad_u64_u32          op=0x176  in gfx1010..gfx1030
insn v_mad_i64_i32          op=0x177  in gfx1010..gfx1030
insn v_add_co_u32           op=0x30F  in gfx1010..gfx1030
insn v_sub_co_u32           op=0x310  in gfx1010..gfx1030
insn v_subrev_co_u32        op=0x319  in gfx1010..gfx1030

insn v_add_co_ci_u32_e64    op=0x120  in gfx1100..
insn v_sub_co_ci_u32_e64    op=0x121  in gfx1100..
insn v_subrev_co_ci_u32_e64 op=0x122  in gfx1100..
insn v_div_scale_f32        op=0x2FC  in gfx1100..
insn v_div_scale_f64        op=0x2FD  in gfx1100..
insn v_mad_u64_u32          op=0x2FE  in gfx1100..gfx1151
insn v_mad_i64_i32          op=0x2FF  in gfx1100..gfx1151
insn v_add_co_u32           op=0x300  in gfx1100..
insn v_sub_co_u32           op=0x301  in gfx1100..
insn v_subrev_co_u32        op=0x302  in gfx1100..

insn v_mad_co_u64_u32       op=0x2FE  in gfx1200
insn v_mad_co_i64_i32       op=0x2FF  in gfx1200
