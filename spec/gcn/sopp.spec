# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN SOPP: scalar with a 16-bit immediate and no register operands.

isa     gcn
format  sopp
width   32
match   31:23 = 0b101111111
source  llvm-mc

field   op      22:16
field   simm    15:0

insn s_nop                  op=0x00  in gfx900..
insn s_endpgm               op=0x01  in gfx900..gfx1030      is branch exit
insn s_branch               op=0x02  in gfx900..gfx1030      is branch uncond  rel simm
insn s_wakeup               op=0x03  in gfx900..gfx1030
insn s_cbranch_scc0         op=0x04  in gfx900..gfx1030      is branch  rel simm
insn s_cbranch_scc1         op=0x05  in gfx900..gfx1030      is branch  rel simm
insn s_cbranch_vccz         op=0x06  in gfx900..gfx1030      is branch  rel simm
insn s_cbranch_vccnz        op=0x07  in gfx900..gfx1030      is branch  rel simm
insn s_cbranch_execz        op=0x08  in gfx900..gfx1030      is branch diverge  rel simm
insn s_cbranch_execnz       op=0x09  in gfx900..gfx1030      is branch diverge  rel simm
insn s_barrier              op=0x0A  in gfx900..gfx1030
insn s_setkill              op=0x0B  in gfx900..gfx1030
insn s_waitcnt              op=0x0C  in gfx900..gfx1030      is wait
insn s_sethalt              op=0x0D  in gfx900..gfx1030
insn s_sleep                op=0x0E  in gfx900..gfx1030
insn s_setprio              op=0x0F  in gfx900..gfx1030
insn s_sendmsg              op=0x10  in gfx900..gfx1030
insn s_sendmsghalt          op=0x11  in gfx900..gfx1030
insn s_trap                 op=0x12  in gfx900..gfx1030
insn s_icache_inv           op=0x13  in gfx900..gfx1030
insn s_incperflevel         op=0x14  in gfx900..gfx1030
insn s_decperflevel         op=0x15  in gfx900..gfx1030
insn s_ttracedata           op=0x16  in gfx900..gfx1030
insn s_cbranch_cdbgsys      op=0x17  in gfx900..gfx1030
insn s_cbranch_cdbguser     op=0x18  in gfx900..gfx1030
insn s_cbranch_cdbgsys_or_user op=0x19  in gfx900..gfx1030
insn s_cbranch_cdbgsys_and_user op=0x1A  in gfx900..gfx1030
insn s_endpgm_saved         op=0x1B  in gfx900..gfx1030      is branch exit
insn s_set_gpr_idx_off      op=0x1C  in gfx900..gfx942
insn s_set_gpr_idx_mode     op=0x1D  in gfx900..gfx942
insn s_endpgm_ordered_ps_done op=0x1E  in gfx900..gfx1030

insn s_code_end             op=0x1F  in gfx1010..
insn s_inst_prefetch        op=0x20  in gfx1010..gfx1030
insn s_clause               op=0x21  in gfx1010..gfx1030
insn s_wait_idle            op=0x22  in gfx1010..gfx1030     is wait
insn s_waitcnt_depctr       op=0x23  in gfx1010..gfx1030
insn s_round_mode           op=0x24  in gfx1010..gfx1030
insn s_denorm_mode          op=0x25  in gfx1010..gfx1030
insn s_ttracedata_imm       op=0x28  in gfx1010..gfx1030

insn s_setkill              op=0x01  in gfx1100..
insn s_sethalt              op=0x02  in gfx1100..
insn s_sleep                op=0x03  in gfx1100..
insn s_set_inst_prefetch_distance op=0x04  in gfx1100..gfx1151
insn s_clause               op=0x05  in gfx1100..
insn s_delay_alu            op=0x07  in gfx1100..
insn s_waitcnt_depctr       op=0x08  in gfx1100..gfx1151
insn s_waitcnt              op=0x09  in gfx1100..            is wait
insn s_wait_idle            op=0x0A  in gfx1100..            is wait
insn s_wait_event           op=0x0B  in gfx1100..
insn s_trap                 op=0x10  in gfx1100..
insn s_round_mode           op=0x11  in gfx1100..
insn s_denorm_mode          op=0x12  in gfx1100..
insn s_branch               op=0x20  in gfx1100..            is branch uncond  rel simm
insn s_cbranch_scc0         op=0x21  in gfx1100..            is branch  rel simm
insn s_cbranch_scc1         op=0x22  in gfx1100..            is branch  rel simm
insn s_cbranch_vccz         op=0x23  in gfx1100..            is branch  rel simm
insn s_cbranch_vccnz        op=0x24  in gfx1100..            is branch  rel simm
insn s_cbranch_execz        op=0x25  in gfx1100..            is branch diverge  rel simm
insn s_cbranch_execnz       op=0x26  in gfx1100..            is branch diverge  rel simm
insn s_cbranch_cdbgsys      op=0x27  in gfx1100..gfx1151
insn s_cbranch_cdbguser     op=0x28  in gfx1100..gfx1151
insn s_cbranch_cdbgsys_or_user op=0x29  in gfx1100..gfx1151
insn s_cbranch_cdbgsys_and_user op=0x2A  in gfx1100..gfx1151
insn s_endpgm               op=0x30  in gfx1100..            is branch exit
insn s_endpgm_saved         op=0x31  in gfx1100..            is branch exit
insn s_wakeup               op=0x34  in gfx1100..
insn s_setprio              op=0x35  in gfx1100..
insn s_sendmsg              op=0x36  in gfx1100..
insn s_sendmsghalt          op=0x37  in gfx1100..
insn s_incperflevel         op=0x38  in gfx1100..
insn s_decperflevel         op=0x39  in gfx1100..
insn s_ttracedata           op=0x3A  in gfx1100..
insn s_ttracedata_imm       op=0x3B  in gfx1100..
insn s_icache_inv           op=0x3C  in gfx1100..
insn s_barrier              op=0x3D  in gfx1100..

insn s_singleuse_vdst       op=0x13  in gfx1150..

insn s_wait_alu             op=0x08  in gfx1200
insn s_barrier_wait         op=0x14  in gfx1200
insn s_barrier_leave        op=0x15  in gfx1200
insn s_wait_loadcnt         op=0x40  in gfx1200
insn s_wait_storecnt        op=0x41  in gfx1200
insn s_wait_samplecnt       op=0x42  in gfx1200
insn s_wait_bvhcnt          op=0x43  in gfx1200
insn s_wait_expcnt          op=0x44  in gfx1200
insn s_wait_dscnt           op=0x46  in gfx1200
insn s_wait_kmcnt           op=0x47  in gfx1200
insn s_wait_loadcnt_dscnt   op=0x48  in gfx1200
insn s_wait_storecnt_dscnt  op=0x49  in gfx1200
