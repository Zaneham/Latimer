# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN SOPK: scalar with a 16-bit immediate.

isa     gcn
format  sopk
width   32
match   31:28 = 0b1011
source  llvm-mc

field   op      27:23
field   sdst    22:16
field   simm    15:0

insn s_movk_i32             op=0x00  in gfx900..
insn s_cmovk_i32            op=0x01  in gfx900..gfx942
insn s_cmpk_eq_i32          op=0x02  in gfx900..gfx942
insn s_cmpk_lg_i32          op=0x03  in gfx900..gfx942
insn s_cmpk_gt_i32          op=0x04  in gfx900..gfx942
insn s_cmpk_ge_i32          op=0x05  in gfx900..gfx942
insn s_cmpk_lt_i32          op=0x06  in gfx900..gfx942
insn s_cmpk_le_i32          op=0x07  in gfx900..gfx942
insn s_cmpk_eq_u32          op=0x08  in gfx900..gfx942
insn s_cmpk_lg_u32          op=0x09  in gfx900..gfx942
insn s_cmpk_gt_u32          op=0x0A  in gfx900..gfx942
insn s_cmpk_ge_u32          op=0x0B  in gfx900..gfx942
insn s_cmpk_lt_u32          op=0x0C  in gfx900..gfx942
insn s_cmpk_le_u32          op=0x0D  in gfx900..gfx942
insn s_addk_i32             op=0x0E  in gfx900..gfx942
insn s_mulk_i32             op=0x0F  in gfx900..gfx942
insn s_cbranch_i_fork       op=0x10  in gfx900..gfx942       is branch
insn s_getreg_b32           op=0x11  in gfx900..gfx942
insn s_setreg_b32           op=0x12  in gfx900..gfx942
insn s_setreg_imm32_b32     op=0x14  in gfx900..gfx942
insn s_call_b64             op=0x15  in gfx900..gfx942       is branch

insn s_version              op=0x01  in gfx1010..
insn s_cmovk_i32            op=0x02  in gfx1010..
insn s_cmpk_eq_i32          op=0x03  in gfx1010..gfx1151
insn s_cmpk_lg_i32          op=0x04  in gfx1010..gfx1151
insn s_cmpk_gt_i32          op=0x05  in gfx1010..gfx1151
insn s_cmpk_ge_i32          op=0x06  in gfx1010..gfx1151
insn s_cmpk_lt_i32          op=0x07  in gfx1010..gfx1151
insn s_cmpk_le_i32          op=0x08  in gfx1010..gfx1151
insn s_cmpk_eq_u32          op=0x09  in gfx1010..gfx1151
insn s_cmpk_lg_u32          op=0x0A  in gfx1010..gfx1151
insn s_cmpk_gt_u32          op=0x0B  in gfx1010..gfx1151
insn s_cmpk_ge_u32          op=0x0C  in gfx1010..gfx1151
insn s_cmpk_lt_u32          op=0x0D  in gfx1010..gfx1151
insn s_cmpk_le_u32          op=0x0E  in gfx1010..gfx1151
insn s_addk_i32             op=0x0F  in gfx1010..gfx1151
insn s_mulk_i32             op=0x10  in gfx1010..
insn s_getreg_b32           op=0x12  in gfx1010..gfx1030
insn s_setreg_b32           op=0x13  in gfx1010..gfx1030
insn s_setreg_imm32_b32     op=0x15  in gfx1010..gfx1030
insn s_call_b64             op=0x16  in gfx1010..gfx1030     is branch
insn s_waitcnt_vscnt        op=0x17  in gfx1010..gfx1030     is wait
insn s_waitcnt_vmcnt        op=0x18  in gfx1010..gfx1030     is wait
insn s_waitcnt_expcnt       op=0x19  in gfx1010..gfx1030     is wait
insn s_waitcnt_lgkmcnt      op=0x1A  in gfx1010..gfx1030     is wait
insn s_subvector_loop_begin op=0x1B  in gfx1010..gfx1030
insn s_subvector_loop_end   op=0x1C  in gfx1010..gfx1030

insn s_getreg_b32           op=0x11  in gfx1100..
insn s_setreg_b32           op=0x12  in gfx1100..
insn s_setreg_imm32_b32     op=0x13  in gfx1100..
insn s_call_b64             op=0x14  in gfx1100..            is branch
insn s_subvector_loop_begin op=0x16  in gfx1100..gfx1151
insn s_subvector_loop_end   op=0x17  in gfx1100..gfx1151
insn s_waitcnt_vscnt        op=0x18  in gfx1100..gfx1151     is wait
insn s_waitcnt_vmcnt        op=0x19  in gfx1100..gfx1151     is wait
insn s_waitcnt_expcnt       op=0x1A  in gfx1100..gfx1151     is wait
insn s_waitcnt_lgkmcnt      op=0x1B  in gfx1100..gfx1151     is wait

insn s_addk_co_i32          op=0x0F  in gfx1200
