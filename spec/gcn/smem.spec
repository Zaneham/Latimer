# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN SMEM: scalar memory load.

isa     gcn
format  smem
width   64
match   31:26 = 0b110000         in gfx900..gfx942
match   31:26 = 0b111101         in gfx1010..
source  llvm-mc

field   soffset 63:57
field   offset  52:32           in gfx900..gfx1151
field   offset  55:32           in gfx1200
field   op      25:18           in gfx900..gfx1151
field   th      24:23           in gfx1200
field   scope   22:21           in gfx1200
field   op      18:13           in gfx1200
field   imm     17              in gfx900..gfx942
field   glc     16              in gfx900..gfx1030
field   soe     14              in gfx900..gfx942
field   dlc     14              in gfx1010..gfx1030
field   glc     14              in gfx1100..gfx1151
field   dlc     13              in gfx1100..gfx1151
field   sdata   12:6
field   sbase   5:0

insn s_load_dword           op=0x00  in gfx900..gfx1030
insn s_load_dwordx2         op=0x01  in gfx900..gfx1030
insn s_load_dwordx4         op=0x02  in gfx900..gfx1030
insn s_load_dwordx8         op=0x03  in gfx900..gfx1030
insn s_load_dwordx16        op=0x04  in gfx900..gfx1030
insn s_scratch_load_dword   op=0x05  in gfx900..gfx1013
insn s_scratch_load_dwordx2 op=0x06  in gfx900..gfx1013
insn s_scratch_load_dwordx4 op=0x07  in gfx900..gfx1013
insn s_buffer_load_dword    op=0x08  in gfx900..gfx1030
insn s_buffer_load_dwordx2  op=0x09  in gfx900..gfx1030
insn s_buffer_load_dwordx4  op=0x0A  in gfx900..gfx1030
insn s_buffer_load_dwordx8  op=0x0B  in gfx900..gfx1030
insn s_buffer_load_dwordx16 op=0x0C  in gfx900..gfx1030
insn s_store_dword          op=0x10  in gfx900..gfx1013
insn s_store_dwordx2        op=0x11  in gfx900..gfx1013
insn s_store_dwordx4        op=0x12  in gfx900..gfx1013
insn s_scratch_store_dword  op=0x15  in gfx900..gfx1013
insn s_scratch_store_dwordx2 op=0x16  in gfx900..gfx1013
insn s_scratch_store_dwordx4 op=0x17  in gfx900..gfx1013
insn s_buffer_store_dword   op=0x18  in gfx900..gfx1013
insn s_buffer_store_dwordx2 op=0x19  in gfx900..gfx1013
insn s_buffer_store_dwordx4 op=0x1A  in gfx900..gfx1013
insn s_dcache_inv           op=0x20  in gfx900..gfx1030
insn s_dcache_wb            op=0x21  in gfx900..gfx1013
insn s_dcache_inv_vol       op=0x22  in gfx900..gfx942
insn s_dcache_wb_vol        op=0x23  in gfx900..gfx942
insn s_memtime              op=0x24  in gfx900..gfx1030
insn s_memrealtime          op=0x25  in gfx900..gfx1030
insn s_atc_probe            op=0x26  in gfx900..gfx1030
insn s_atc_probe_buffer     op=0x27  in gfx900..gfx1030
insn s_dcache_discard       op=0x28  in gfx900..gfx1013
insn s_dcache_discard_x2    op=0x29  in gfx900..gfx1013
insn s_buffer_atomic_swap   op=0x40  in gfx900..gfx1013
insn s_buffer_atomic_cmpswap op=0x41  in gfx900..gfx1013
insn s_buffer_atomic_add    op=0x42  in gfx900..gfx1013
insn s_buffer_atomic_sub    op=0x43  in gfx900..gfx1013
insn s_buffer_atomic_smin   op=0x44  in gfx900..gfx1013
insn s_buffer_atomic_umin   op=0x45  in gfx900..gfx1013
insn s_buffer_atomic_smax   op=0x46  in gfx900..gfx1013
insn s_buffer_atomic_umax   op=0x47  in gfx900..gfx1013
insn s_buffer_atomic_and    op=0x48  in gfx900..gfx1013
insn s_buffer_atomic_or     op=0x49  in gfx900..gfx1013
insn s_buffer_atomic_xor    op=0x4A  in gfx900..gfx1013
insn s_buffer_atomic_inc    op=0x4B  in gfx900..gfx1013
insn s_buffer_atomic_dec    op=0x4C  in gfx900..gfx1013
insn s_buffer_atomic_swap_x2 op=0x60  in gfx900..gfx1013
insn s_buffer_atomic_cmpswap_x2 op=0x61  in gfx900..gfx1013
insn s_buffer_atomic_add_x2 op=0x62  in gfx900..gfx1013
insn s_buffer_atomic_sub_x2 op=0x63  in gfx900..gfx1013
insn s_buffer_atomic_smin_x2 op=0x64  in gfx900..gfx1013
insn s_buffer_atomic_umin_x2 op=0x65  in gfx900..gfx1013
insn s_buffer_atomic_smax_x2 op=0x66  in gfx900..gfx1013
insn s_buffer_atomic_umax_x2 op=0x67  in gfx900..gfx1013
insn s_buffer_atomic_and_x2 op=0x68  in gfx900..gfx1013
insn s_buffer_atomic_or_x2  op=0x69  in gfx900..gfx1013
insn s_buffer_atomic_xor_x2 op=0x6A  in gfx900..gfx1013
insn s_buffer_atomic_inc_x2 op=0x6B  in gfx900..gfx1013
insn s_buffer_atomic_dec_x2 op=0x6C  in gfx900..gfx1013
insn s_atomic_swap          op=0x80  in gfx900..gfx1013
insn s_atomic_cmpswap       op=0x81  in gfx900..gfx1013
insn s_atomic_add           op=0x82  in gfx900..gfx1013
insn s_atomic_sub           op=0x83  in gfx900..gfx1013
insn s_atomic_smin          op=0x84  in gfx900..gfx1013
insn s_atomic_umin          op=0x85  in gfx900..gfx1013
insn s_atomic_smax          op=0x86  in gfx900..gfx1013
insn s_atomic_umax          op=0x87  in gfx900..gfx1013
insn s_atomic_and           op=0x88  in gfx900..gfx1013
insn s_atomic_or            op=0x89  in gfx900..gfx1013
insn s_atomic_xor           op=0x8A  in gfx900..gfx1013
insn s_atomic_inc           op=0x8B  in gfx900..gfx1013
insn s_atomic_dec           op=0x8C  in gfx900..gfx1013
insn s_atomic_swap_x2       op=0xA0  in gfx900..gfx1013
insn s_atomic_cmpswap_x2    op=0xA1  in gfx900..gfx1013
insn s_atomic_add_x2        op=0xA2  in gfx900..gfx1013
insn s_atomic_sub_x2        op=0xA3  in gfx900..gfx1013
insn s_atomic_smin_x2       op=0xA4  in gfx900..gfx1013
insn s_atomic_umin_x2       op=0xA5  in gfx900..gfx1013
insn s_atomic_smax_x2       op=0xA6  in gfx900..gfx1013
insn s_atomic_umax_x2       op=0xA7  in gfx900..gfx1013
insn s_atomic_and_x2        op=0xA8  in gfx900..gfx1013
insn s_atomic_or_x2         op=0xA9  in gfx900..gfx1013
insn s_atomic_xor_x2        op=0xAA  in gfx900..gfx1013
insn s_atomic_inc_x2        op=0xAB  in gfx900..gfx1013
insn s_atomic_dec_x2        op=0xAC  in gfx900..gfx1013

insn s_gl1_inv              op=0x1F  in gfx1010..gfx1030
insn s_get_waveid_in_workgroup op=0x2A  in gfx1010..gfx1013

insn s_load_b32             op=0x00  in gfx1100..
insn s_load_b64             op=0x01  in gfx1100..
insn s_load_b128            op=0x02  in gfx1100..
insn s_load_b256            op=0x03  in gfx1100..
insn s_load_b512            op=0x04  in gfx1100..
insn s_buffer_load_b32      op=0x08  in gfx1100..gfx1151
insn s_buffer_load_b64      op=0x09  in gfx1100..gfx1151
insn s_buffer_load_b128     op=0x0A  in gfx1100..gfx1151
insn s_buffer_load_b256     op=0x0B  in gfx1100..gfx1151
insn s_buffer_load_b512     op=0x0C  in gfx1100..gfx1151
insn s_gl1_inv              op=0x20  in gfx1100..gfx1151
insn s_dcache_inv           op=0x21  in gfx1100..
insn s_atc_probe            op=0x22  in gfx1100..
insn s_atc_probe_buffer     op=0x23  in gfx1100..

insn s_load_b96             op=0x05  in gfx1200
insn s_load_i8              op=0x08  in gfx1200
insn s_load_u8              op=0x09  in gfx1200
insn s_load_i16             op=0x0A  in gfx1200
insn s_load_u16             op=0x0B  in gfx1200
insn s_buffer_load_b32      op=0x10  in gfx1200
insn s_buffer_load_b64      op=0x11  in gfx1200
insn s_buffer_load_b128     op=0x12  in gfx1200
insn s_buffer_load_b256     op=0x13  in gfx1200
insn s_buffer_load_b512     op=0x14  in gfx1200
insn s_buffer_load_b96      op=0x15  in gfx1200
insn s_buffer_load_i8       op=0x18  in gfx1200
insn s_buffer_load_u8       op=0x19  in gfx1200
insn s_buffer_load_i16      op=0x1A  in gfx1200
insn s_buffer_load_u16      op=0x1B  in gfx1200
insn s_prefetch_inst        op=0x24  in gfx1200
insn s_prefetch_inst_pc_rel op=0x25  in gfx1200
insn s_prefetch_data        op=0x26  in gfx1200
insn s_buffer_prefetch_data op=0x27  in gfx1200
insn s_prefetch_data_pc_rel op=0x28  in gfx1200
