# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN SCRATCH: vector memory through a private address.

isa     gcn
format  scratch
width   64                       in gfx900..gfx1151
width   96                       in gfx1200
match   31:26 = 0b110111         in gfx900..gfx1151
match   15:14 = 0b01             in gfx900..gfx1030
match   17:16 = 0b01             in gfx1100..gfx1151
match   31:24 = 0b11101101       in gfx1200
source  llvm-mc

field   offset  95:72           in gfx1200
field   vaddr   71:64           in gfx1200
field   vdata   62:55           in gfx1200
field   th      54:52           in gfx1200
field   scope   51:50           in gfx1200
field   sve     49              in gfx1200
field   vdst    39:32           in gfx1200
field   op      20:13           in gfx1200
field   saddr   6:0             in gfx1200
field   vdst    63:56           in gfx900..gfx1151
field   sve     55              in gfx1100..gfx1151
field   saddr   54:48           in gfx900..gfx1151
field   vdata   47:40           in gfx900..gfx1151
field   vaddr   39:32           in gfx900..gfx1151
field   op      24:18           in gfx900..gfx1151
field   scc     25              in gfx90a
field   sc1     25              in gfx942
field   slc     17              in gfx900..gfx1030
field   seg     17:16           in gfx1100..gfx1151
field   glc     16              in gfx900..gfx1030
field   seg     15:14           in gfx900..gfx1030
field   slc     15              in gfx1100..gfx1151
field   glc     14              in gfx1100..gfx1151
field   dlc     13              in gfx1100..gfx1151
field   dlc     12              in gfx1010..gfx1030
field   offset  12:0            in gfx900..gfx942
field   offset  11:0            in gfx1010..gfx1030
field   offset  12:0            in gfx1100..gfx1151
field   sve     13              in gfx942

insn scratch_load_ubyte     op=0x10  in gfx900..gfx942
insn scratch_load_sbyte     op=0x11  in gfx900..gfx942
insn scratch_load_ushort    op=0x12  in gfx900..gfx942
insn scratch_load_sshort    op=0x13  in gfx900..gfx942
insn scratch_load_dword     op=0x14  in gfx900..gfx942
insn scratch_load_dwordx2   op=0x15  in gfx900..gfx942
insn scratch_load_dwordx3   op=0x16  in gfx900..gfx942
insn scratch_load_dwordx4   op=0x17  in gfx900..gfx942
insn scratch_store_byte     op=0x18  in gfx900..gfx1030
insn scratch_store_byte_d16_hi op=0x19  in gfx900..gfx1030
insn scratch_store_short    op=0x1A  in gfx900..gfx1030
insn scratch_store_short_d16_hi op=0x1B  in gfx900..gfx1030
insn scratch_store_dword    op=0x1C  in gfx900..gfx1030
insn scratch_store_dwordx2  op=0x1D  in gfx900..gfx1030
insn scratch_store_dwordx3  op=0x1E  in gfx900..gfx942
insn scratch_store_dwordx4  op=0x1F  in gfx900..gfx942
insn scratch_load_ubyte_d16 op=0x20  in gfx900..gfx1030
insn scratch_load_ubyte_d16_hi op=0x21  in gfx900..gfx1030
insn scratch_load_sbyte_d16 op=0x22  in gfx900..gfx1030
insn scratch_load_sbyte_d16_hi op=0x23  in gfx900..gfx1030
insn scratch_load_short_d16 op=0x24  in gfx900..gfx1030
insn scratch_load_short_d16_hi op=0x25  in gfx900..gfx1030

insn scratch_load_lds_ubyte op=0x26  in gfx942
insn scratch_load_lds_sbyte op=0x27  in gfx942
insn scratch_load_lds_ushort op=0x28  in gfx942
insn scratch_load_lds_sshort op=0x29  in gfx942
insn scratch_load_lds_dword op=0x2A  in gfx942

insn scratch_load_ubyte     op=0x08  in gfx1010..gfx1030
insn scratch_load_sbyte     op=0x09  in gfx1010..gfx1030
insn scratch_load_ushort    op=0x0A  in gfx1010..gfx1030
insn scratch_load_sshort    op=0x0B  in gfx1010..gfx1030
insn scratch_load_dword     op=0x0C  in gfx1010..gfx1030
insn scratch_load_dwordx2   op=0x0D  in gfx1010..gfx1030
insn scratch_load_dwordx4   op=0x0E  in gfx1010..gfx1030
insn scratch_load_dwordx3   op=0x0F  in gfx1010..gfx1030
insn scratch_store_dwordx4  op=0x1E  in gfx1010..gfx1030
insn scratch_store_dwordx3  op=0x1F  in gfx1010..gfx1030

insn scratch_load_u8        op=0x10  in gfx1100..gfx1151
insn scratch_load_i8        op=0x11  in gfx1100..gfx1151
insn scratch_load_u16       op=0x12  in gfx1100..gfx1151
insn scratch_load_i16       op=0x13  in gfx1100..gfx1151
insn scratch_load_b32       op=0x14  in gfx1100..gfx1151
insn scratch_load_b64       op=0x15  in gfx1100..gfx1151
insn scratch_load_b96       op=0x16  in gfx1100..gfx1151
insn scratch_load_b128      op=0x17  in gfx1100..gfx1151
insn scratch_store_b8       op=0x18  in gfx1100..gfx1151
insn scratch_store_b16      op=0x19  in gfx1100..gfx1151
insn scratch_store_b32      op=0x1A  in gfx1100..gfx1151
insn scratch_store_b64      op=0x1B  in gfx1100..gfx1151
insn scratch_store_b96      op=0x1C  in gfx1100..gfx1151
insn scratch_store_b128     op=0x1D  in gfx1100..gfx1151
insn scratch_load_d16_u8    op=0x1E  in gfx1100..gfx1151
insn scratch_load_d16_i8    op=0x1F  in gfx1100..gfx1151
insn scratch_load_d16_b16   op=0x20  in gfx1100..gfx1151
insn scratch_load_d16_hi_u8 op=0x21  in gfx1100..gfx1151
insn scratch_load_d16_hi_i8 op=0x22  in gfx1100..gfx1151
insn scratch_load_d16_hi_b16 op=0x23  in gfx1100..gfx1151
insn scratch_store_d16_hi_b8 op=0x24  in gfx1100..gfx1151
insn scratch_store_d16_hi_b16 op=0x25  in gfx1100..gfx1151

insn scratch_load_u8        op=0x20  in gfx1200
insn scratch_load_i8        op=0x22  in gfx1200
insn scratch_load_u16       op=0x24  in gfx1200
insn scratch_load_i16       op=0x26  in gfx1200
insn scratch_load_b32       op=0x28  in gfx1200
insn scratch_load_b64       op=0x2A  in gfx1200
insn scratch_load_b96       op=0x2C  in gfx1200
insn scratch_load_b128      op=0x2E  in gfx1200
insn scratch_store_b8       op=0x30  in gfx1200
insn scratch_store_b16      op=0x32  in gfx1200
insn scratch_store_b32      op=0x34  in gfx1200
insn scratch_store_b64      op=0x36  in gfx1200
insn scratch_store_b96      op=0x38  in gfx1200
insn scratch_store_b128     op=0x3A  in gfx1200
insn scratch_load_d16_u8    op=0x3C  in gfx1200
insn scratch_load_d16_i8    op=0x3E  in gfx1200
insn scratch_load_d16_b16   op=0x40  in gfx1200
insn scratch_load_d16_hi_u8 op=0x42  in gfx1200
insn scratch_load_d16_hi_i8 op=0x44  in gfx1200
insn scratch_load_d16_hi_b16 op=0x46  in gfx1200
insn scratch_store_d16_hi_b8 op=0x48  in gfx1200
insn scratch_store_d16_hi_b16 op=0x4A  in gfx1200
