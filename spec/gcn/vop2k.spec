# AMDGCN VOP2 with a mandatory literal: the K forms of mad and fma.

isa     gcn
format  vop2k
width   64
match   31:31 = 0b0
source  llvm-mc

field   lit     63:32
field   op      30:25
field   vdst    24:17
field   vsrc1   16:9
field   src0    8:0

insn v_madmk_f32            op=0x17  in gfx900..gfx90a
insn v_madak_f32            op=0x18  in gfx900..gfx90a
insn v_fmamk_f32            op=0x17  in gfx942
insn v_fmaak_f32            op=0x18  in gfx942
insn v_madmk_f16            op=0x24  in gfx900..gfx942
insn v_madak_f16            op=0x25  in gfx900..gfx942
insn v_madmk_f32            op=0x20  in gfx1010..gfx1013
insn v_madak_f32            op=0x21  in gfx1010..gfx1013
insn v_fmamk_f32            op=0x2C  in gfx1010..
insn v_fmaak_f32            op=0x2D  in gfx1010..
insn v_fmamk_f16            op=0x37  in gfx1010..
insn v_fmaak_f16            op=0x38  in gfx1010..
