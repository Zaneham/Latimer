# What a DPP control code and an SDWA select mean. Named in IR terms only.
#
# DPP and SDWA are not instructions. They are a second dword on an
# ordinary VALU instruction saying where its source operands come from,
# so what they need is not a rule apiece but the two mappings this file
# holds: a control code to the lane permutation spec/ir/lperm.spec
# declares, and a select code to the bits of a register it names.
#
# A dpp row is a range of control codes rather than one, because a family
# carries its count in its own low bits. The parameter handed to the
# permutation is the code less sub, so row_shr:5 at 0x115 hands 5 to
# rowshr, quad_perm hands its whole eight bits to quad, and a family with
# one member hands nothing and has its shift written into the permutation
# instead. Adding a control code is one row here when the permutation
# already exists and one row in each file when it does not.
#
# The ranges are what llvm-mc accepts, asked of all eight targets one code
# at a time. gfx900 through gfx942 have the wavefront shifts and the two
# broadcasts and have neither row_share nor row_xmask; gfx1010 and later
# have it the other way about. cdna3-isa 13.3.9 lists row_share at 150-15F
# for MI300 as well, and llvm-mc refuses it there, so the range follows
# llvm-mc.
#
# A sel row is one of the seven sub-dword fields an SDWA operand can
# name, as an offset and a width. Reading one is a shift and a mask, and
# writing one is a mask and an or, so nothing here needs a word the IR
# does not have; what it needs is the offset, and a lowering rule has no
# way to say a number it read out of a field. per llvm-mc gfx900, whose
# byte selects the MI300 document calls reserved.
#
# A dstu row is what happens to the bits of the destination the select
# does not name. pad clears them, sext fills the ones above the field
# with its sign and clears the ones below, preserve leaves them.

isa     gcn
format  opmod
source  llvm-mc

#     field    lo     hi     perm      sub
dpp   dppctl 0x000  0x0FF    quad     0x000
dpp   dppctl 0x101  0x10F    rowshl   0x100
dpp   dppctl 0x111  0x11F    rowshr   0x110
dpp   dppctl 0x121  0x12F    rowror   0x120
dpp   dppctl 0x130  0x130    wvshl    0x130   in gfx900..gfx942
dpp   dppctl 0x134  0x134    wvrol    0x134   in gfx900..gfx942
dpp   dppctl 0x138  0x138    wvshr    0x138   in gfx900..gfx942
dpp   dppctl 0x13C  0x13C    wvror    0x13C   in gfx900..gfx942
dpp   dppctl 0x140  0x140    rowmir   0x140
dpp   dppctl 0x141  0x141    hlfmir   0x141
dpp   dppctl 0x142  0x142    bcast15  0x142   in gfx900..gfx942
dpp   dppctl 0x143  0x143    bcast31  0x143   in gfx900..gfx942
dpp   dppctl 0x150  0x15F    rowshar  0x150   in gfx1010..
dpp   dppctl 0x160  0x16F    rowxmsk  0x160   in gfx1010..
dpp   dppsel 0x000000 0xFFFFFF sel8   0x000000

#     name     code  off  width
sel   byte0     0      0    8
sel   byte1     1      8    8
sel   byte2     2     16    8
sel   byte3     3     24    8
sel   word0     4      0   16
sel   word1     5     16   16
sel   dword     6      0   32

#     name     code
dstu  pad       0
dstu  sext      1
dstu  presrv    2
