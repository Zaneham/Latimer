# NVIDIA SASS, the 128-bit word from Volta on, as Mesa's NAK encodes it.

isa     sass
format  sm70
width   128
source  nak-mesa-90320e129e94e2dd68868db068c7625f4054e547

field   op      8:0
field   form    11:9
field   pred    14:12
field   pnot    15
field   delay   108:105
field   yld     109
field   wrb     112:110
field   rdb     115:113
field   wtm     121:116
field   reuse   125:122

slot a  reg=31:24  neg=72 abs=73
slot b  reg=39:32  imm=63:32  cbo=53:38 cbi=58:54  ur=37:32  neg=63 abs=62  cx=91
slot c  reg=71:64  neg=75 abs=74

# The same three slots as an fp16 ALU instruction reads them. set_alu_reg is
# called with different bits when the source type is F16 or F16v2: slot c's
# abs and neg move from 74 and 75 to 83 and 84, and every slot grows a two
# bit swizzle where nothing sat before. mods16 on an insn picks these.

slot ha reg=31:24  neg=72 abs=73  swz=75:74
slot hb reg=39:32  imm=63:32  cbo=53:38 cbi=58:54  ur=37:32  neg=63 abs=62  swz=61:60  cx=91
slot hc reg=71:64  neg=84 abs=83  swz=82:81

form 1  b=src1:reg   c=src2
form 2  b=src2:imm   c=src1
form 3  b=src2:cb    c=src1
form 4  b=src1:imm   c=src2
form 5  b=src1:cb    c=src2
form 6  b=src1:ureg  c=src2
form 7  b=src2:ureg  c=src1

insn s2r        op=0x919 fixed              in sm70..            dst=23:16 idx=79:72
insn cs2r       op=0x805 fixed              in sm70..  dst=23:16 idx=79:72 w64=80
insn nop        op=0x918 fixed              in sm70..
insn exit       op=0x94d fixed              in sm70..  is exit   kr=84 na=85 ps=89:87 pn=90
insn bar        op=0xb1d fixed              in sm70..  is wait
insn bra        op=0x947 fixed              in sm70..  is branch rel off  bu=32 bs=33 ps=89:87 pn=90 off=81:34
insn bra.u      op=0x547 fixed              in sm80..  is branch rel off  up=26:24 un=27 bu=32 ps=89:87 ub=91 off=81:34
insn bssy       op=0x945 fixed              in sm70..  bar=19:16 off=63:34 ps=89:87 pn=90
insn bsync      op=0x941 fixed              in sm70..  bar=19:16 ps=89:87 pn=90
insn vote       op=0x806 fixed              in sm70..  dst=23:16 vop=73:72 pd=83:81 ps=89:87 pn=90

# shfl is one instruction in four twelve-bit words, and the four are forms of
# 0x189 rather than four opcodes. Only the register form follows the ALU
# ladder, so all four are written out. OpShfl::encode names every field:
# the value in slot a, the mode at 59:58 as idx, up, down and bfly, the
# in-range answer at 83:81, and the lane and the clamp each as a register or
# as an immediate of its own width. Those two immediates are narrower than
# the ladder's and sit where the ladder puts nothing, which is what a probe
# of the driver saw and could not bound.

insn shfl       op=0x389 fixed              in sm70..  dst=23:16 ra=31:24 rb=39:32 rc=71:64 smod=59:58 pd=83:81
insn shfl       op=0x589 fixed              in sm70..  dst=23:16 ra=31:24 rb=39:32 ic=52:40 smod=59:58 pd=83:81
insn shfl       op=0x989 fixed              in sm70..  dst=23:16 ra=31:24 il=57:53 rc=71:64 smod=59:58 pd=83:81
insn shfl       op=0xf89 fixed              in sm70..  dst=23:16 ra=31:24 ic=52:40 il=57:53 smod=59:58 pd=83:81

# encode_alu_base picks the form from where the operands sit and never from
# the opcode: src1 as a register, an immediate, a constant bank read or a
# uniform register gives 1, 4, 5 or 6, and src2 the same gives 1, 2, 3 or 7.
# encode_ualu_base is the same with 3, 5, 6 and 7 gone, since a uniform op
# takes neither a constant bank nor a uniform register.
#
# What the ladder does not say is which slots an instruction can vary. NAK
# pins Src::ZERO into the slot it does not use and legalize forces some of
# the rest to a register, so fmul reaches only 1, 4, 5 and 6 with a live
# src1 and a pinned src2, and fadd only 1, 2, 3 and 7 the other way round.
# Counting slots rather than reading the call site widens both by four
# opcodes that no encoder emits. prmt is the case that goes the other way:
# its selector is src1 and its second word is src2 and both are real, so it
# reaches all seven and 0x416 is in the corpus twelve thousand times.

insn warpsync   op=0x148 alu 1,4     srcs 1          in sm70..  ps=89:87 pn=90
insn nanosleep  op=0x15d alu 1,4,5,6 srcs 1          in sm70..  clr=83 wrp=85 rng=86 ps=89:87 pn=90

insn mov        op=0x002 alu 1,4,5,6 srcs 1          in sm70..  dst=23:16 quad=75:72
# encode_alu_base sets bit 91 on every uniform ALU instruction, and says so:
# "All uniform ALU requires bit 91 set". umov is the one entry below that
# does not carry it, because its form 6 puts a uniform register in slot b
# where the slot table already claims 91, and one bit cannot have two
# owners in this file.

insn umov       op=0x082 alu 4,6     srcs 1          in sm75..  udst=21:16
insn iadd3      op=0x010 alu 1..7    srcs 0,1,2 mods in sm70..  dst=23:16 x0=79:77 xn0=80 x1=89:87 xn1=90 pov0=83:81 pov1=86:84
insn uiadd3     op=0x090 alu 1,2,4   srcs 0,1,2 mods in sm75..  udst=21:16 x0=79:77 xn0=80 x1=89:87 xn1=90 pov0=83:81 pov1=86:84 ub=91

# imad and imad64 name slot c's negate rather than taking mods, because
# mods would take slot a's abs at 73 with it and 73 is signedness here.
# encode_alu writes the negate at 75 for every ALU instruction, imad
# included. Slot b's negate at 63 is there as well, and negb takes that one
# bit and no other. pythia/asm/lt_negb.sass asked the card: with the addend in
# slot b, which is forms 3 and 7, bit 63 negates it and bit 75 does nothing,
# and with the addend in slot c it is the other way about. On lea bit 63
# negates source one, and once the carry in is enabled it is a bitwise not.

insn imad       op=0x024 alu 1..7    srcs 0,1,2 negb in sm70..  dst=23:16 pd=83:81 sgn=73 cneg=75
insn imad64     op=0x025 alu 1..7    srcs 0,1,2      in sm70..  dst=23:16 pd=83:81 sgn=73 cneg=75
insn idp4       op=0x026 alu 1..7    srcs 0,1,2      in sm70..  dst=23:16 sgna=73 sgnb=74
insn lea        op=0x011 alu 1..7    srcs 0,1,2 negb in sm70..  dst=23:16 ineg=72 x=74 sh=79:75 hi=80 pov=83:81
insn ulea       op=0x091 alu 1,2,4   srcs 0,1,2 negb in sm75..  udst=21:16 ineg=72 x=74 sh=79:75 hi=80 pov=83:81 ub=91
insn shf        op=0x019 alu 1..7    srcs 0,1,2      in sm70..  dst=23:16 ty=74:73 wrap=75 right=76 hi=80
insn lop3       op=0x012 alu 1..7    srcs 0,1,2      in sm70..  dst=23:16 lut=79:72 pand=80 pd=83:81 ps=89:87 pn=90
insn isetp      op=0x00c alu 1,4,5,6 srcs 0,1        in sm70..  lcmp=70:68 ln=71 ex=72 sgn=73 setop=75:74 cmp=78:76 pd=83:81 pd1=86:84 acc=89:87 an=90
insn uisetp     op=0x08c alu 1,2,4   srcs 0,1        in sm75..  lcmp=70:68 ln=71 ex=72 sgn=73 setop=75:74 cmp=78:76 upd=83:81 upd1=86:84 uacc=89:87 uan=90 ub=91
insn usel       op=0x087 alu 1,2,4   srcs 0,1        in sm75..  udst=21:16 ups=89:87 upn=90 ub=91
insn ulop3      op=0x092 alu 1,2,4   srcs 0,1,2      in sm75..  udst=21:16 lut=79:72 pand=80 upd=83:81 ups=89:87 upn=90 ub=91
insn uprmt      op=0x096 alu 1,2,4   srcs 0,1,2      in sm75..  udst=21:16 pmod=74:72 ub=91
insn ushf       op=0x099 alu 1,2,4   srcs 0,1,2      in sm75..  udst=21:16 ty=74:73 wrap=75 right=76 hi=80 ub=91
insn usgxt      op=0x09a alu 1,2,4   srcs 0,1        in sm75..  udst=21:16 sgn=73 wrap=75 ub=91
insn ubmsk      op=0x09b alu 1,2,4   srcs 0,1        in sm75..  udst=21:16 wrap=75 ub=91
insn ubrev      op=0x0be alu 1,2,4   srcs 1          in sm75..  udst=21:16 ub=91
insn sel        op=0x007 alu 1,4,5,6 srcs 0,1        in sm70..  dst=23:16 ps=89:87 pn=90
insn imnmx      op=0x017 alu 1,4,5,6 srcs 0,1        in sm70..  dst=23:16 sgn=73 ps=89:87 pn=90
insn iabs       op=0x013 alu 1,4,5,6 srcs 1          in sm70..  dst=23:16
insn brev       op=0x101 alu 1,4,5,6 srcs 1          in sm70..  dst=23:16
insn flo        op=0x100 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16 sgn=73 rsa=74 pd=83:81
insn popc       op=0x109 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16
insn prmt       op=0x016 alu 1..7    srcs 0,1,2      in sm70..  dst=23:16 pmod=74:72
insn sgxt       op=0x01a alu 1,4,5,6 srcs 0,1        in sm70..  dst=23:16 sgn=73 wrap=75
insn bmsk       op=0x01b alu 1,4,5,6 srcs 0,1        in sm70..  dst=23:16 wrap=75
insn plop3      op=0x81c fixed              in sm70..  pd=83:81 pd1=86:84 ps=89:87 pn=90 ps1=79:77 pn1=80 ps2=70:68 pn2=71 pu=67 lutl=66:64 luth=76:72 lut1=23:16

insn fadd       op=0x021 alu 1,2,3,7 srcs 0,1,2 mods in sm70..  dst=23:16 sat=77 rnd=79:78 ftz=80
insn fmul       op=0x020 alu 1,4,5,6 srcs 0,1,2 mods in sm70..  dst=23:16 dnz=76 sat=77 rnd=79:78 ftz=80 pdiv=86:84
insn ffma       op=0x023 alu 1..7    srcs 0,1,2 mods in sm70..  dst=23:16 dnz=76 sat=77 rnd=79:78 ftz=80
insn dadd       op=0x029 alu 1,2,3,7 srcs 0,2   mods in sm70..  dst=23:16 rnd=79:78
insn dmul       op=0x028 alu 1,4,5,6 srcs 0,1   mods in sm70..  dst=23:16 rnd=79:78
insn dfma       op=0x02b alu 1..7    srcs 0,1,2 mods in sm70..  dst=23:16 rnd=79:78
insn dsetp      op=0x02a alu 1       srcs 0,1   mods in sm70..  setop=75:74 cmp=79:76 pd=83:81 pd1=86:84 acc=89:87 an=90
insn dsetp      op=0x02a alu 2,3,7   srcs 0,2   mods in sm70..  setop=75:74 cmp=79:76 pd=83:81 pd1=86:84 acc=89:87 an=90
insn fsetp      op=0x00b alu 1,4,5,6 srcs 0,1   mods in sm70..  setop=75:74 cmp=79:76 ftz=80 pd=83:81 pd1=86:84 acc=89:87 an=90
insn fset       op=0x00a alu 1,4,5,6 srcs 0,1   mods in sm70..  dst=23:16 cmp=79:76 ftz=80 ps=89:87 pn=90
insn fmnmx      op=0x009 alu 1,4,5,6 srcs 0,1   mods in sm70..  dst=23:16 isa=65 ftz=80 ps=89:87 pn=90
insn mufu       op=0x108 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16 f16=73 mop=79:74
insn frnd       op=0x107 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16 dsz=76:75 rnd=79:78 ftz=80 ssz=85:84
insn frnd       op=0x113 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16 dsz=76:75 rnd=79:78 ftz=80 ssz=85:84
insn f2f        op=0x104 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16 dsz=76:75 rnd=79:78 ftz=80 ssz=85:84
insn f2f        op=0x110 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16 dsz=76:75 rnd=79:78 ftz=80 ssz=85:84
insn f2i        op=0x105 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16 sgn=72 dsz=76:75 ntz=77 rnd=79:78 ftz=80 ssz=85:84
insn f2i        op=0x111 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16 sgn=72 dsz=76:75 ntz=77 rnd=79:78 ftz=80 ssz=85:84
insn i2f        op=0x106 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16 sub=61:60 sgn=74 dsz=76:75 rnd=79:78 ssz=85:84
insn i2f        op=0x112 alu 1,4,5,6 srcs 1     mods in sm70..  dst=23:16 sub=61:60 sgn=74 dsz=76:75 rnd=79:78 ssz=85:84

# The half precision set, all six of it, none of which was here.
#
# Three of them carry mods16 and three do not. For an fp16 source NAK moves
# slot c's abs and neg to 83 and 84 and puts a two bit swizzle where slot a's
# modifier pair would be read, so a slot model with one neg and one abs per
# slot reads 75:74 as a modifier when it is a swizzle. That is what the ha,
# hb and hc slots above are, and hadd2, hfma2 and hmul2 name them.
#
# hset2, hsetp2 and hmnmx2 do not, and it is the encoding rather than an
# omission. Their predicate destinations and their nan and xsgn bits sit on
# 81 through 86, which is where the fp16 slot c puts its swizzle, abs and
# neg, and NAK writes the predicates after the slot so the two readings of
# those bits cannot both be right. So those three still read no swizzle and
# still refuse.
#
# What the driver reaches for, on the probes in spec/sass/corpus.spec: add,
# sub, neg and abs in f16 and f16x2 all land on 0x030, mul on 0x032, fma on
# 0x031 in f16, f16x2, bf16 and bf16x2, min and max on 0x040, set on 0x033
# and setp on 0x034. Scalar bf16 add and multiply are refused at sm_89 and
# want sm_90, so nothing here saw them.

insn hadd2      op=0x030 alu 1..7    srcs 0,1,2 mods16 in sm70..  dst=23:16 sat=77 f32=78 ftz=80 bf16=85
insn hfma2      op=0x031 alu 1..7    srcs 0,1,2 mods16 in sm70..  dst=23:16 dnz=76 sat=77 f32=78 relu=79 ftz=80 bf16=85
insn hmul2      op=0x032 alu 1..7    srcs 0,1   mods16 in sm70..  dst=23:16 dnz=76 sat=77 relu=79 ftz=80 bf16=85
insn hset2      op=0x033 alu 1..7    srcs 0,1        in sm70..  dst=23:16 bf16=65 setop=70:69 hbf=71 cmp=79:76 ftz=80 ps=89:87 pn=90
insn hsetp2     op=0x034 alu 1..7    srcs 0,1        in sm70..  bf16=65 setop=70:69 hand=71 cmp=79:76 ftz=80 pd=83:81 pd1=86:84 acc=89:87 an=90
insn hmnmx2     op=0x040 alu 1,4,5,6 srcs 0,1        in sm80..  dst=23:16 f32=78 ftz=80 nan=81 xsgn=82 bf16=85 ps=89:87 pn=90

# f2fp packs two floats into the halves of one register, source zero the upper
# and source one the lower. It cannot carry a negate: NAK pins bit 72 false
# there, and 72 is slot a's negate everywhere else. Slot a's abs at 73 it does
# keep. bit 76 is not in NAK; the driver sets it for cvt.rn.bf16.f32 and leaves
# it clear for cvt.rn.f16.f32 and the x2 forms, so it names the output type.
# The sm_89 fp8 conversions turn up as merge, which no rule consumes, so they
# refuse rather than pack an fp8 the IR has no type for.

insn f2fp       op=0x03e alu 1,4,5,6 srcs 0,1,2      in sm80..  dst=23:16 h1=72 bf16=76 merge=78 rnd=80:79
# i2fc is not in NAK. Its fields were read out of ptxas output, where it is
# what cvt.rn.f32.s32 becomes, and its semantics were measured on the card with
# tools/hwrun: 5 gives 40A00000, -3 gives C0400000, and INT_MAX gives 4F000000,
# which is the round to nearest of a value f32 cannot hold exactly. Unsigned
# would have answered 4F800000 for -3, so the signed reading is settled. The
# target range below is what was measured rather than what exists, and the
# separate opcode is because this one is fixed latency on the FMA pipe where
# NAK's i2f is decoupled.

insn i2fc       op=0x045 alu 1,5,6   srcs 1     mods in sm86..  dst=23:16 sgn=74 dsz=76:75 rnd=79:78 ssz=85:84

insn ldg        op=0x381 fixed  in sm70..sm75  dst=23:16 ra=31:24 e=72 off=63:40 pd=83:81 ty=75:73 sco=78:77 ord=80:79 ev=86:84 ub=91
insn ldg        op=0x981 fixed  in sm75..sm75  dst=23:16 ra=31:24 e=90 ur=37:32 ue=72 rp=66:64 rpn=67 off=63:40 pd=83:81 ty=75:73 sco=78:77 ord=80:79 ev=86:84 ub=91
insn ldg        op=0x981 fixed  in sm80..      dst=23:16 ra=31:24 e=90 ur=37:32 ue=72 rp=66:64 rpn=67 off=63:40 pd=83:81 ty=75:73 ord=80:77 ev=86:84 ub=91
insn stg        op=0x386 fixed  in sm70..sm75  ra=31:24 e=72 rb=39:32 off=63:40 ty=75:73 sco=78:77 ord=80:79 ev=86:84 ub=91
insn stg        op=0x986 fixed  in sm75..sm75  ra=31:24 e=90 ur=69:64 ue=72 rb=39:32 off=63:40 ty=75:73 sco=78:77 ord=80:79 ev=86:84 ub=91
insn stg        op=0x986 fixed  in sm80..      ra=31:24 e=90 ur=69:64 ue=72 rb=39:32 off=63:40 ty=75:73 ord=80:77 ev=86:84 ub=91
insn ldl        op=0x983 fixed  in sm70..sm70  dst=23:16 ra=31:24 ev=86:84 ty=75:73 off=63:40 ub=91
insn ldl        op=0x983 fixed  in sm75..      dst=23:16 ra=31:24 ur=37:32 ev=86:84 ty=75:73 off=63:40 ub=91
insn lds        op=0x984 fixed  in sm70..sm70  dst=23:16 ra=31:24 ty=75:73 str=79:78 zd=87 off=63:40 ub=91
insn lds        op=0x984 fixed  in sm75..      dst=23:16 ra=31:24 ur=37:32 ty=75:73 str=79:78 zd=87 off=63:40 ub=91
insn stl        op=0x387 fixed  in sm70..       ra=31:24 rb=39:32 ev=86:84 ty=75:73 off=63:40 ub=91
insn stl        op=0x987 fixed  in sm75..      ra=31:24 ur=69:64 rb=39:32 ev=86:84 ty=75:73 off=63:40 ub=91
insn sts        op=0x388 fixed  in sm70..       ra=31:24 rb=39:32 ty=75:73 str=79:78 off=63:40 ub=91
insn sts        op=0x988 fixed  in sm75..      ra=31:24 ur=69:64 rb=39:32 ty=75:73 str=79:78 off=63:40 ub=91
insn uldc       op=0xab9 fixed  in sm75..      udst=21:16 cbo=53:38 cbi=58:54 ty=75:73 ub=91
insn atomg      op=0x3a8 fixed  in sm70..sm70  dst=23:16 aop=90:87 ra=31:24 e=72 off=63:40 rb=39:32 pd=83:81 ub=91 aty=75:73 sco=78:77 ord=80:79 ev=86:84
insn atomg      op=0x9a8 fixed  in sm75..sm75  dst=23:16 aop=90:87 ra=31:24 e=70 ur=69:64 ue=72 off=63:40 rb=39:32 pd=83:81 ub=91 aty=75:73 sco=78:77 ord=80:79 ev=86:84
insn atomg      op=0x9a8 fixed  in sm80..      dst=23:16 aop=90:87 ra=31:24 e=70 ur=69:64 ue=72 off=63:40 rb=39:32 pd=83:81 ub=91 aty=75:73 ord=80:77 ev=86:84
insn red        op=0x98e fixed  in sm70..sm70  dst=23:16 aop=89:87 rb=39:32 off=63:40 ra=31:24 e=72 aty=75:73 sco=78:77 ord=80:79 ev=86:84
insn red        op=0x98e fixed  in sm75..sm75  dst=23:16 aop=89:87 rb=39:32 off=63:40 ra=31:24 e=90 ur=69:64 ue=72 ub=91 aty=75:73 sco=78:77 ord=80:79 ev=86:84
insn red        op=0x98e fixed  in sm80..      dst=23:16 aop=89:87 rb=39:32 off=63:40 ra=31:24 e=90 ur=69:64 ue=72 ub=91 aty=75:73 ord=80:77 ev=86:84

# sm70_encode.rs names 92 twelve-bit opcodes, ninety-one of them live and
# 0x31d in a comment. Fifty-seven of the 92 were absent here; forty-seven of
# those are below and ten stay out.
#
# That count was taken by a method that reads the first argument of an
# encode call, and it misses three shapes: the fp16 group, which goes through
# encode_fp16v2_alu, the four instructions that pick their opcode into a
# variable before the call, and the uniform arm of every ALU instruction that
# has one. Counting those as well the file names 166 opcodes, twenty of which
# were still absent when this file was last touched. Those twenty are here
# now, less the ones NAK asserts sm >= 120 for, which are the whole Blackwell
# uniform float and integer set, and less OpOut at 0x124, which is a geometry
# shader emitting a vertex and nothing a compute kernel reaches. 0x9a3 and 0x9a6 are the float atomics
# behind sm >= 90, and 0x2ca, 0x7ac, 0x9ac, 0xbac, 0xd61, 0xd64, 0xd67 and
# 0xd6d sit behind sm >= 100. Writing those ten here would claim a range
# spec/sass/targets.spec does not have.
#
# A uniform destination is what dates an instruction. set_ureg asserts
# sm >= 73, so every entry naming udst or a uniform source starts at sm75,
# which is where umov and uldc already start. uplop3 touches only the
# uniform predicate file, which set_pred_reg gates nowhere, so it keeps
# NAK's own range.
#
# woff is an offset wider than the twenty-four bits lt_slow.c sign extends
# off at. Naming the two apart keeps a lowering rule from reading a
# thirty-two bit displacement as a signed twenty-four bit one.
#
# The mem_order split at sm80 is why every suld, sust and surface atomic
# entry appears twice, the same split ldg, stg and atomg carry.

insn membar     op=0x992 fixed  in sm70..  mmio=72 scp=78:76 sc=80
insn cctl       op=0x98f fixed  in sm70..  ra=31:24 woff=63:32 cop=90:87
insn match      op=0x3a1 fixed  in sm70..  dst=23:16 ra=31:24 w64=73 any=79 pd=83:81
insn r2ur       op=0x3c2 fixed  in sm75..  udst=21:16 ra=31:24 pd=83:81
insn us2r       op=0x9c3 fixed  in sm75..  udst=21:16 idx=79:72
insn uplop3     op=0x89c fixed  in sm70..  upd=83:81 upd1=86:84 ups=89:87 upn=90 ups1=79:77 upn1=80 ups2=70:68 upn2=71 lutl=66:64 luth=76:72 lut1=23:16
insn ldcg       op=0x8b8 fixed  in sm75..  udst=21:16 ur=29:24 woff=69:38 ty=75:73 ups=89:87 upn=90 ub=91

# The global compare and swap is one opcode across the whole range, because
# NAK's CmpExch path takes no uniform address and so never splits on the
# uniform register file the way the rest of OpAtom does. Slot b holds the
# comparand and slot c the value to install: nir_intrinsic_global_atomic_swap
# hands src1 to cmpr and src2 to data, and the encoder puts cmpr at 32 and
# data at 64.

insn atomgc     op=0x3a9 fixed  in sm70..sm75  dst=23:16 ra=31:24 e=72 rb=39:32 off=63:40 rc=71:64 aty=75:73 sco=78:77 ord=80:79 pd=83:81 ev=86:84
insn atomgc     op=0x3a9 fixed  in sm80..      dst=23:16 ra=31:24 e=72 rb=39:32 off=63:40 rc=71:64 aty=75:73 ord=80:77 pd=83:81 ev=86:84
insn satom      op=0x38c fixed  in sm70..sm75  dst=23:16 ra=31:24 rb=39:32 off=63:40 aty=75:73 str=79:78 aop=90:87
insn satom      op=0x98c fixed  in sm75..      dst=23:16 ra=31:24 rb=39:32 off=63:40 ur=69:64 aty=75:73 str=79:78 aop=90:87 ub=91
insn satomc     op=0x38d fixed  in sm70..      dst=23:16 ra=31:24 rb=39:32 off=63:40 rc=71:64 aty=75:73 str=79:78

# The tensor core set. hmma and imma keep their matrix shape in two pieces,
# a low bit beside the sources and the rest up by the eviction field, so
# each names two fields where NAK's set_field2 writes one value.

insn hmma       op=0x23c fixed  in sm75..  dst=23:16 ra=31:24 rb=39:32 rc=71:64 mszl=75 dty=76 mszh=78 sty=83:82
insn imma       op=0x237 fixed  in sm75..  dst=23:16 ra=31:24 rb=39:32 rc=71:64 col=74 mszl=75 sgna=76 sgnb=78 sat=82 a4=83 b4=84 mszh=86:85
insn movm       op=0x23a fixed  in sm75..  dst=23:16 ra=31:24 mt=79:78
insn ldsm       op=0x83b fixed  in sm75..  dst=23:16 ra=31:24 ur=37:32 off=63:40 mcnt=73:72 mt=79:78 ub=91

# 0x31d is the one entry here NAK does not encode. The whole second half of
# OpBar is commented out, so what is below is the field list that comment
# names and nothing more: which register holds the count, which two fields
# pick the reduction and the mode, and which predicate is read. It does not
# say where the barrier index sits. That is why it is named apart from bar
# at 0xb1d rather than sharing its rule, and why it lowers to nothing.

insn barr       op=0x31d fixed  in sm70..  rb=39:32 brop=75:74 bmod=78:77 ps=89:87 pn=90

# The raster set. Nothing here lowers, since none of it is an operation a
# compute translator reaches, but a hole that decodes is worth more than a
# hole that does not.

insn kill       op=0x95b fixed  in sm70..  ps=89:87 pn=90
insn fswzadd    op=0x822 fixed  in sm70..  dst=23:16 ra=31:24 rc=71:64 swz=39:32 ndv=77 rnd=79:78 ftz=80
insn ast        op=0x322 fixed  in sm70..  ra=31:24 rb=39:32 rc=71:64 attr=49:40 comp=75:74 patch=76 phys=77
insn ipa        op=0x326 fixed  in sm70..  dst=23:16 rb=39:32 attr=71:64 loc=77:76 freq=79:78 pd=83:81
insn ldtram     op=0x3ad fixed  in sm75..  dst=23:16 ur=29:24 attr=71:64 usec=72 ub=91

insn tex        op=0xb60 fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 rb=39:32 tcbo=53:40 tcbi=58:54 scal=60 tdim=63:61 chm=75:72 aoi=76 ndv=77 zcmp=78 pd=83:81 ev=86:84 lod=89:87 ndep=90
insn tex        op=0x361 fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 rb=39:32 bl=59 scal=60 tdim=63:61 chm=75:72 aoi=76 ndv=77 zcmp=78 pd=83:81 ev=86:84 lod=89:87 ndep=90
insn tld        op=0xb66 fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 rb=39:32 tcbo=53:40 tcbi=58:54 scal=60 tdim=63:61 chm=75:72 aoi=76 ms=78 pd=83:81 ev=86:84 lod=89:87 ndep=90
insn tld        op=0x367 fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 rb=39:32 bl=59 scal=60 tdim=63:61 chm=75:72 aoi=76 ms=78 pd=83:81 ev=86:84 lod=89:87 ndep=90
insn tld4       op=0xb63 fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 rb=39:32 tcbo=53:40 tcbi=58:54 scal=60 tdim=63:61 chm=75:72 aoi=77:76 zcmp=78 pd=83:81 ev=86:84 gcmp=88:87 ndep=90
insn tld4       op=0x364 fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 rb=39:32 bl=59 scal=60 tdim=63:61 chm=75:72 aoi=77:76 zcmp=78 pd=83:81 ev=86:84 gcmp=88:87 ndep=90
insn tmml       op=0xb69 fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 rb=39:32 tcbo=53:40 tcbi=58:54 tdim=63:61 chm=75:72 ndv=77 ndep=90
insn tmml       op=0x36a fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 rb=39:32 bl=59 tdim=63:61 chm=75:72 ndv=77 ndep=90
insn txd        op=0xb6c fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 rb=39:32 tcbo=53:40 tcbi=58:54 tdim=63:61 chm=75:72 aoi=76 pd=83:81 ev=86:84 ndep=90
insn txd        op=0x36d fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 rb=39:32 bl=59 tdim=63:61 chm=75:72 aoi=76 pd=83:81 ev=86:84 ndep=90
insn txq        op=0xb6f fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 tcbo=53:40 tcbi=58:54 tqry=63:62 chm=75:72 ndep=90
insn txq        op=0x370 fixed  in sm70..  dst=23:16 dst1=71:64 ra=31:24 bl=59 tqry=63:62 chm=75:72 ndep=90

insn suld       op=0x99a fixed  in sm70..sm75  dst=23:16 ra=31:24 rc=71:64 idim=63:61 ty=75:73 sco=78:77 ord=80:79 pd=83:81 ev=86:84
insn suld       op=0x99a fixed  in sm80..      dst=23:16 ra=31:24 rc=71:64 idim=63:61 ty=75:73 ord=80:77 pd=83:81 ev=86:84
insn suld       op=0x998 fixed  in sm70..sm75  dst=23:16 ra=31:24 rc=71:64 idim=63:61 chm=75:72 sco=78:77 ord=80:79 pd=83:81 ev=86:84
insn suld       op=0x998 fixed  in sm80..      dst=23:16 ra=31:24 rc=71:64 idim=63:61 chm=75:72 ord=80:77 pd=83:81 ev=86:84
insn sust       op=0x99e fixed  in sm70..sm75  ra=31:24 rb=39:32 rc=71:64 idim=63:61 ty=75:73 sco=78:77 ord=80:79 ev=86:84
insn sust       op=0x99e fixed  in sm80..      ra=31:24 rb=39:32 rc=71:64 idim=63:61 ty=75:73 ord=80:77 ev=86:84
insn sust       op=0x99c fixed  in sm70..sm75  ra=31:24 rb=39:32 rc=71:64 idim=63:61 chm=75:72 sco=78:77 ord=80:79 ev=86:84
insn sust       op=0x99c fixed  in sm80..      ra=31:24 rb=39:32 rc=71:64 idim=63:61 chm=75:72 ord=80:77 ev=86:84
insn suatom     op=0x394 fixed  in sm70..sm75  dst=23:16 ra=31:24 rb=39:32 rc=71:64 idim=63:61 ba=72 aty=75:73 sco=78:77 ord=80:79 pd=83:81 ev=86:84 aop=90:87
insn suatom     op=0x394 fixed  in sm80..      dst=23:16 ra=31:24 rb=39:32 rc=71:64 idim=63:61 ba=72 aty=75:73 ord=80:77 pd=83:81 ev=86:84 aop=90:87
insn sucas      op=0x396 fixed  in sm70..sm75  dst=23:16 ra=31:24 rb=39:32 rc=71:64 idim=63:61 ba=72 aty=75:73 sco=78:77 ord=80:79 pd=83:81 ev=86:84
insn sucas      op=0x396 fixed  in sm80..      dst=23:16 ra=31:24 rb=39:32 rc=71:64 idim=63:61 ba=72 aty=75:73 ord=80:77 pd=83:81 ev=86:84
insn sured      op=0x3a0 fixed  in sm70..sm75  dst=23:16 ra=31:24 rb=39:32 rc=71:64 idim=63:61 ba=72 aty=75:73 sco=78:77 ord=80:79 pd=83:81 ev=86:84 aop=89:87
insn sured      op=0x3a0 fixed  in sm80..      dst=23:16 ra=31:24 rb=39:32 rc=71:64 idim=63:61 ba=72 aty=75:73 ord=80:77 pd=83:81 ev=86:84 aop=89:87

# ldc is the constant bank read with an index in a register, which uldc is
# the uniform half of. It decodes and stops there: spec/sass/cbank.spec maps
# a fixed offset to a launch value and there is nothing behind an offset the
# kernel computes.

insn ldc        op=0xb82 fixed  in sm70..  dst=23:16 ra=31:24 cbo=53:38 cbi=58:54 ty=75:73 lmod=79:78 ub=91
insn ldc        op=0x582 fixed  in sm75..  dst=23:16 ur=29:24 rc=71:64 cbo=53:38 ty=75:73 ub=91

insn ald        op=0x321 fixed  in sm70..  dst=23:16 ra=31:24 rb=39:32 attr=49:40 comp=75:74 patch=76 phys=77 out=79
insn al2p       op=0x920 fixed  in sm70..  dst=23:16 ra=31:24 attr=49:40 comp=75:74 out=79
insn isberd     op=0x923 fixed  in sm70..  dst=23:16 ra=31:24 ioff=55:40 ity=75:74 iacc=77:76 skew=78 out=79
insn isbewr     op=0x927 fixed  in sm75..  ra=31:24 rb=39:32 ioff=55:40 ity=75:74 iacc=77:76 skew=78 out=79
insn pixld      op=0x925 fixed  in sm70..  dst=23:16 pval=80:78 pd=83:81

# ---- What a field's values are called ----
#
# A field carries bits and, until here, no words. The names existed only
# where a lowering rule happened to need one, so scp read cta, gpu and sys
# out of src/fe/sass/lt_slow.c's MSC table and spec/sass/lower.spec matched
# on the strings, and every instruction with no rule stayed nameless. The
# assembler needs the same words the decoder does, so they live here and
# both read one place.
#
# Every field wider than one bit carries a vals line and the generator
# fails without one. A one-bit field is its own name. Five kinds:
#
#   reg      a general register, 255 is RZ
#   ureg     a uniform register, 63 is URZ
#   pred     a predicate, 7 is PT
#   upred    a uniform predicate, 7 is UPT
#   numeric  a number, an offset, a mask or a truth table, not a mode
#   unnamed  a mode whose values nothing on disk names
#
# unnamed is the interesting one and there are twenty-eight of them. Each is
# a field NAK writes and never names, or one a probe found and could not
# bound, and each prints and parses as a bare number. Guessing a word for
# one would be a fact about somebody else's hardware with nothing behind it.
#
# ord is the one that could be named and is not. NAK writes it two ways, two
# bits of scope beside two bits of strength below sm80 and one four bit ladder
# from sm80 on, and this file already splits the field for that, sco=78:77
# with ord=80:79 on the early parts and ord=80:77 on the later ones. A vals
# line is per field and per instruction, not per target, so naming ord here
# would name it wrongly for one half of the range. sco is the half that does
# not move and it is named.
#
# The named ones all come off disk. cta, gpu and sys are MSC; the memory
# widths are the TY table do_uldc indexes; the atomic operations are AOP;
# the transcendentals are MUFU; the reductions are RDX; the rounding modes
# are FRND; the predicate combiner is SETOP; and the comparisons are FCMP
# less the s., u. and f. prefixes the lowering key composes on top. The
# shuffle mode is the comment above shfl in this file. f2f is the only
# instruction whose dsz and ssz mean anything settled, so it overrides them
# rather than the whole format claiming a meaning three others do not have,
# and isetp's cmp is three bits where the float one is four, so it names
# only the values it can reach.

# The four register files' sentinels, the number each one spells as a name
# rather than as an index. set_reg writes 255 for RZ, set_ureg 63 for URZ and
# set_pred_reg 7 for PT, and the uniform predicate file uses 7 the same way.

sentinel reg    255 RZ
sentinel ureg   63  URZ
sentinel pred   7   PT
sentinel upred  7   UPT

vals dst    reg
vals dst1   reg
vals ra     reg
vals rb     reg
vals rc     reg

vals udst   ureg
vals ur     ureg

vals pred   pred
vals acc    pred
vals pd     pred
vals pd1    pred
vals pov    pred
vals pov0   pred
vals pov1   pred
vals ps     pred
vals ps1    pred
vals ps2    pred
vals rp     pred
vals x0     pred
vals x1     pred

vals uacc   upred
vals up     upred
vals upd    upred
vals upd1   upred
vals ups    upred
vals ups1   upred
vals ups2   upred

vals attr   numeric
vals bar    numeric
vals cbi    numeric
vals cbo    numeric
vals chm    numeric
vals cnt    numeric
vals comp   numeric
vals delay  numeric
vals ic     numeric
vals idx    numeric
vals il     numeric
vals ioff   numeric
vals lut    numeric
vals lut1   numeric
vals luth   numeric
vals lutl   numeric
vals mcnt   numeric
vals mszh   numeric
vals off    numeric
vals quad   numeric
vals rdb    numeric
vals reuse  numeric
vals sh     numeric
vals swz    numeric
vals tcbi   numeric
vals tcbo   numeric
vals woff   numeric
vals wrb    numeric
vals wtm    numeric

vals aoi    unnamed
vals aty    unnamed
vals bmod   unnamed
vals brop   unnamed
vals cop    unnamed
vals dsz    unnamed
vals ev     unnamed
vals freq   unnamed
vals gcmp   unnamed
vals iacc   unnamed
vals idim   unnamed
vals ity    unnamed
vals lcmp   unnamed
vals lmod   unnamed
vals loc    unnamed
vals lod    unnamed
vals mt     unnamed
vals ord    unnamed
vals pdiv   unnamed
vals pmod   unnamed
vals pval   unnamed
vals sco    0=cta 2=gpu 3=sys
vals ssz    unnamed
vals str    unnamed
vals sty    unnamed
vals sub    unnamed
vals tdim   unnamed
vals tqry   unnamed
vals vop    unnamed

vals aop    0=add 1=min 2=max 5=and 6=or 7=xor 8=exch
vals cmp    1=lt 2=eq 3=le 4=gt 5=ne 6=ge 7=num 8=nan 9=ltu 10=equ 11=leu 12=gtu 13=neu 14=geu
vals mop    0=cos 1=sin 2=exp2 3=log2 4=rcp 5=rsq 8=sqrt 9=tanh
vals rnd    0=rn 1=rm 2=rp 3=rz
vals scp    0=cta 2=gpu 3=sys
vals setop  0=and 1=or 2=xor
vals smod   0=idx 1=up 2=down 3=bfly
# ty runs the length of NAK's MemType, which ends at B128. 6 was missing
# here rather than absent there, and it is what the four 128-bit shared
# loads in matmul_tile carry. 7 is not a MemType and stays unnamed.

vals ty     0=u8 1=s8 2=u16 3=s16 4=b32 5=b64 6=b128

vals f2f.dsz    2=f32 3=f64
vals f2f.ssz    2=f32 3=f64
vals isetp.cmp  1=lt 2=eq 3=le 4=gt 5=ne 6=ge
vals uisetp.cmp 1=lt 2=eq 3=le 4=gt 5=ne 6=ge
