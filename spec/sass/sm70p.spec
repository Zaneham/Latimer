# Instructions whose opcodes come from compiling PTX with the driver that
# shipped with the card and reading what came back. The field layout is still
# NAK's, because the slots and the form ladder are the same for every ALU
# shaped instruction whichever one it is.
#
# Eight of these NAK does not name at all: 0x003, 0x008, 0x027, 0x102, 0x143,
# 0x150, 0x944, 0x946. Everything else here it does. b2r, r2b, redux, voteu,
# break and all four shfl forms are reachable from Mesa, and were probed
# rather than read. Asking the card is a fair way to learn an encoding, but it
# is not evidence that Mesa lacks it, and the distinction belongs in the file
# that carries the provenance.
#
# Three of the entries below add fields to instructions this file does not
# own. A `fields` line names an entry sm70.spec defines and hands it bits the
# probe found, and the generator refuses two sources claiming one bit the way
# it refuses two instructions claiming one opcode. So `insn` here means the
# opcode is the probe's and `fields` means only these bits are, which is what
# lt_sprobed now lists and what lt_sfld carries a source per row for.
#
# The four uniform ones below were on that list until this sweep and should
# not have been. sm70_encode.rs reaches 0x0a4 and 0x0a5 through OpIMad and
# OpIMad64's is_uniform arm and 0x0bd and 0x0bf through OpFlo and OpPopC's,
# so what was probed about them is what they compute, not that they exist.
#
# One block at the end names no instruction. lop3 is NAK's, but two of its
# fields are ones NAK pins and never uses, so what they do had to be asked of
# the card the same way, and the asking belongs here rather than beside an
# encoding that came out of Mesa.
#
# imadhi came from mul.hi.s32 and mul.hi.u32. Nothing else in those kernels
# was new, signedness is bit 73 from differencing the two, and forms 1, 4 and
# 5 all turned up.

isa     sass
format  sm70p
source  probed-driver-sm89

# pd is the carry out of the whole 64 bit sum, product plus pair, whichever
# way sgn is set. x=74 carries one in through x1. Both per
# pythia/asm/lt_mhic.sass on the card.
insn imadhi     op=0x027 alu 1,4,5,6 srcs 0,1,2  in sm70..  dst=23:16 sgn=73 pd=83:81 x=74 x1=89:87 xn1=90

# .target alone does not choose what the driver compiles for, so PTX that says
# sm_70 comes back as sm89 code on an sm89 card. cuLinkCreate with
# CU_JIT_TARGET does choose, and the rows from sm80 and sm86 were seen that way.
# b2r, r2b and pcpair never came up there, so they stay at sm89.
#
# The sm75 rows were seen the same way. 823 probes and ggml kernels were asked
# for at sm_75 and 668 compiled, and every opcode that starts at sm75 below came
# back with its bits above 72 matching a word the driver writes for sm_80. bar,
# p2r and meet also turned up and stay where their own notes put them. break
# starts at sm70 because NAK encodes OpBreak without asking which card it is for.

# fsel is sel for float operands. selp.b64 and selp.f64 over the same pair of
# registers compile to programs identical byte for byte apart from bits 3:0
# of the select, 7 for the integer one and 8 for this, so the rest of it is
# sel's. Form 5 came from a select whose other operand was a kernel
# parameter, form 4 from a float literal. min.f64 and max.f64 use it for the
# high word, which is why it shows up in those. Form 6 never appeared.

# Both slots carry a negate and an abs, and the negate is a sign flip that
# leaves a NaN's payload alone. Per pythia/asm/lt_negb.sass.
insn fsel       op=0x008 alu 1,4,5   srcs 0,1 mods in sm75..  dst=23:16 ps=89:87 pn=90

# fdivchk is the test div.rn.f32 runs before it trusts the fast reciprocal.
# It reads the dividend and the divisor and sets the predicate guarding the
# call to the driver's __cuda_sm3x_div_rn_noftz_f32_slowpath, and form 4
# carries a literal divisor. Nothing else produced it, not the f64 divide,
# not the approx or full f32 ones, not sqrt or rcp.
#
# What it computes came off the card. tools/fchk.ptx is four independent
# setp.lt.f32 over eight loaded floats, each feeding a selp and a store, so
# every operand reaches memory and no input register is reused before the
# compare. Each fsetp is patched in place to fdivchk with the same slot a,
# slot b and predicate destination, a write scoreboard is added and the
# consuming sel is made to wait on it, and the sel's predicate negate is
# flipped so the stored word is the predicate rather than its complement.
# Feed the same pair through all four slots and all four agree, which is
# what says the rig is honest. Bit 84 clear throughout.
#
# 83:81 is pinned rather than assumed. The four patched instances name P0,
# P1, P2 and P3 in that field, the four sels read those four predicates, and
# all four answers come back where they should.
#
# The answer is the two exponent fields and nothing else. Sweep slot a over
# all 256 exponents with slot b at 1.0 and the predicate is 1 for exponents
# 0 to 24, 0 for 25 to 253, and 1 for 254 and 255. Sweep slot b with slot a
# at 1.0 and it is 1 for 0 and 1, 0 for 2 to 251, and 1 from 252 up. Sweep
# slot a for a spread of nineteen slot b exponents and every one of them
# gives one contiguous zero band, running from max(25, eb - 124) up to but
# not including min(eb + 127, 255).
#
# So the predicate is clear, meaning the fast reciprocal is trusted, exactly
# when 25 <= ea <= 254 and 2 <= eb <= 251 and -124 <= ea - eb <= 126, and it
# is set otherwise. Three unsigned range checks once the difference is taken
# modulo 2^32.
#
# Neither mantissa reaches it and neither sign does. Held at each of the six
# boundaries with the mantissa at 0, at 1 and at 0x7FFFFF the answer never
# moves, and all four sign combinations of a normal pair and of a flagged
# pair agree. Then the whole 256 by 256 exponent grid was walked with a
# fresh random mantissa and a fresh random sign on both operands at every
# point, 65536 launches, and the rule above predicted every one.
#
# The slot a bound is looser than the slot b bound and that asymmetry is
# what tells the two apart without a second source. The driver's own words
# agree: mymathhomework divides by a literal 1e-4 and the literal lands in
# slot b, so slot b is the divisor.
#
# It sets a write scoreboard where fsetp does not, and the branch that reads
# its predicate waits on that scoreboard, so it is variable latency on the
# card. Nothing downstream of the decoder cares.

insn fdivchk    op=0x102 alu 1,4     srcs 0,1    in sm75..  pd=83:81

# call and ret came out of a kernel with a hand written .func callee. The
# caller puts the two halves of the return address in R20 and R21 through
# relocations that add up to the instruction after the call, the call itself
# carries a relocation naming the callee, and the callee ends in ret with R20
# in slot a. A function that calls another spills R20 and R21 and reloads
# them just before its own ret. Calling through a function pointer gives the
# same opcode in form 1 with the register pair in slot a, and that is what
# settles the ladder.

insn call       op=0x143 alu 1,4     srcs 0,1    in sm75..
insn ret        op=0x150 alu 4       srcs 0,1    in sm75..

# The three relocation numbers, read off the same kernels. 58 sits on the
# call and names the callee, and it carries no addend because it does not
# need one. 56 and 57 sit on the two movs and name the caller, with the same
# addend on both, and that addend is the offset of the instruction after the
# call. 56 goes to R20 and 57 to R21, so 56 is the low half. Nothing else in
# any kernel looked at carried a relocation, which is why anything but these
# three is refused rather than guessed at.
#
# Two things follow that are decisions rather than measurements, and both
# are worth arguing with.
#
# Latimer bases text at zero, so the value that reaches R20 is an offset
# within the function's own section and not a device address. There is no
# load-time address to give it, and the return address is only ever compared
# against the constants Latimer put there, so inside the model the two agree.
# A kernel that stores R20 to global memory would see the difference. None
# does, and if one did it would be storing an address it did not compute.
#
# The call itself becomes a branch to one copy of the callee, and the ret
# becomes a comparison chain on whatever register it names, one arm per call
# site, the last arm unconditional. One copy rather than one per site,
# because Moa calls the divide slowpath 25 times and 25 copies of it is
# 21000 IR instructions against a ceiling of 16384. Nesting still works,
# because the guest spills R20 and R21 across a nested call and reloads them
# before its own ret, which is its own ABI doing the work. Recursion does
# not, and is refused by name after a cycle check on the call graph the
# relocations describe. So is a call through a register, which is the form 1
# above.

# Which brings up who the callee is in the container. A cubin gives a device
# function the same shape a kernel gets, an STT_FUNC symbol in a .text. of
# its own name, so anything reading the symbol table finds the divide
# slowpath and calls it a kernel. Lowering it as one is meaningless: its ret
# reads a return address no launch ever put in R20, and it refused on
# strayret for that reason rather than for a reason of its own.
#
# st_other bit 0x10 is what tells them apart, and it is measured rather than
# read anywhere. Across the 86 corpus cubins and Moa there are 116 STT_FUNC
# symbols in a .text., and 112 carry the bit while 4 do not. The 4 are three
# copies of the divide slowpath and __cuda_sm70_votesync_ballot, which is to
# say the driver's own helpers and nothing a compiler wrote. A second signal
# agrees with the first on all 116: an entry has a .nv.constant0. section of
# its own name for its parameters and a device function has none.
#
# So the entry test takes the bit and kernel enumeration takes the entry
# test, while resolving a callee keeps the old one, since a call names a
# device function by definition and nothing stops it naming an entry.

# 0x944 is a second branch opcode. ptxas reaches for it only when it takes a
# long backward conditional branch apart: once a loop body runs past 255
# instructions it stops writing the plain conditional bra and emits this
# reading the exit predicate, followed by an unconditional bra back to the
# top. Under that length it never appears, and no loop shape tried moved its
# offset off one instruction or its bit 86 off.
#
# It is a branch, and its target is bra's offset field read bra's way.
# Swapping the two opcodes on the card, in both directions and with the rest
# of the word left alone, changed nothing: predicate taken and not taken,
# forwards and backwards, a warp split down the middle, a loop whose lanes
# each leave on a different trip, inside a bssy region, and a thousand
# executions inside a loop. So it gets bra's name, the way f2f and i2f
# already carry two opcodes each. Bit 86, which call and ret set and bra
# leaves clear, made no difference either way in those swaps.

# The range is wider than the probe alone could show. The driver here builds
# for the card whatever target the PTX names, so it cannot be asked about the
# older parts, but the fatbins NVIDIA ships carry an image per architecture
# and fatx will pick any one of them. This opcode is in the sm70, sm75, sm80
# and sm86 images of both cublas64_12.dll and ggml-cuda.dll, 14734 times in
# ggml's sm70 alone, with bits 90, 72 and 91 clear and 80:77 zero throughout,
# which is the shape it carries on sm89.
#
#     fatx -s 70 obj/cub70 cublas64_12.dll

insn bra        op=0x944 fixed  in sm70..  is branch rel off  ps=89:87 pn=90 off=81:34

# The uniform datapath carries its own copy of four more ALU instructions,
# and each one sits 0x080 above the vector opcode the way umov, uiadd3 and
# ulea already do. All four were read out of kernels the driver built, then
# measured on the card by patching them into a kernel with spare slots and
# storing the uniform register afterwards.
#
# uimad and uimad64. 7 times 6 came back 42 in the low word and 0 in the
# high, 0x10000 squared came back 0 and 1, so the wide one really is 64 bits
# and the narrow one really is a multiply and an add. -1 times 2 came back
# 0xFFFFFFFE with 0xFFFFFFFF above it when bit 73 was set and 0x00000001
# when it was clear, which is imad64's signedness bit in imad64's slot.

# The range is NAK's rather than the probe's, because the opcode is. Both sit
# in the is_uniform arm of an encode call NAK gates on nothing but set_ureg's
# sm >= 73, so they start where every other uniform destination in this tree
# starts. sm70_encode.rs:1763 is the first and sm70_encode.rs:1795 the second.
# What the probe settled is still what they compute, not that they exist.
# So the entry stays where the probe reached until something measures lower.

insn uimad      op=0x0a4 alu 1,2,4 srcs 0,1,2  in sm75..  udst=21:16 pd=83:81
# 74 and 90:87 are the carry in, as on imad64, per pythia/asm/lt_ucar.sass.
insn uimad64    op=0x0a5 alu 1,2,4 srcs 0,1,2  in sm75..  udst=21:16 pd=83:81 sgn=73 x=74 x1=89:87 xn1=90

# uflo and upopc. Driven from a uniform register set by hand: 0xF0F0F0F0
# gave 31 and 16, 0x00000100 gave 8 and 1, 0x0000000F gave 3 and 4,
# 0xFFFFFFFF gave 31 and 32, and zero gave 0xFFFFFFFF and 0. So the first is
# the index of the highest set bit and the second is a population count.
# Setting bit 73 turned 0xF0F0F0F0 into 27, which is flo's signed reading,
# and bit 74 turned it into 0, which is flo's raw shift amount. Both bits
# are where sm70.spec already puts them on flo.

# These two carry their range the same way and for the same reason, out of
# OpFlo at sm70_encode.rs:1568 and OpPopC at sm70_encode.rs:2131.

insn uflo       op=0x0bd alu 1,4   srcs 1 mods in sm75..  udst=21:16 sgn=73 rsa=74 pd=83:81
insn upopc      op=0x0bf alu 1,4   srcs 1 mods in sm75..  udst=21:16

# voteu is vote with a uniform destination, and it is what the driver puts
# in front of an aggregated atomic: the mask it produces then feeds uflo for
# the leader lane and upopc for the count. Its field layout is vote's,
# opcode included once the 0x080 is taken off. On one lane both vote and
# voteu answered 1, and neither answer moved when the vote operation in
# 73:72 changed, so that field picks what reaches the predicate and not what
# reaches the register. Setting 73:72 to 3, or the predicate negate at 90,
# makes the card refuse the instruction outright.

insn voteu      op=0x886 fixed  in sm75..  udst=21:16 vop=73:72 pd=83:81 ps=89:87 pn=90

# b2r and r2b move one 32-bit word between the register file and the warp's
# convergence barriers. The names say the direction and nothing more, because
# the probes never got the driver to emit either one, but the file they
# address is named now: it is the sixteen barriers bssy allocates out of and
# bsync frees.
#
# What was measured, with tools/mlrun over tools/mchk.ptx and tools/mdiv.ptx.
# r2b changes no register and no word of the output, so whatever it writes is
# not addressable. b2r writes the register at 23:16. The two round trip, and
# the file is per warp and not per lane: r2b handed a register holding a
# different word in every lane installs one of them, lane zero's, and a
# following b2r gives that same word back to all thirty-two.
#
# The index is sixteen slots wide. Set one bit at a time across the whole r2b
# word and only 27:24 moves where the write lands, 23:16 does nothing at all,
# and bit 28 makes the card refuse the instruction. On b2r the field is 28:24
# with 31:29 ignored, and bit 28 chooses between two files.
#
# The first file is the convergence barriers. On a fresh warp all sixteen
# slots read nought, at one lane and at thirty-two. Patch a bssy naming
# barrier n in front of the b2r and slot n reads the mask of lanes that
# barrier is holding, 0xFFFFFFFF on a full warp and 0x000000FF on eight, and
# after the matching bsync it is nought again. Bit 84 releases the barrier:
# the read carrying it hands back the mask and leaves the slot empty with the
# bsync still to come, and r2b puts the mask back so the next read finds it.
#
# Moa uses them for nothing else. All thirty-one b2r carry bit 84 and every
# one is inside a bssy region naming the slot it reads. Eight release barrier
# 11 immediately in front of a bssy that reopens it. The ten with a live
# destination each sit one to six instructions past a bssy on barrier 0, and
# each is answered by an r2b putting that register back with a bsync straight
# after. The ten r2b sources are those same ten registers and nothing else
# reads one. It is the spill and fill of a hardware resource across a call,
# not a computation.
#
# Bit 28 opens a second file, read only, that r2b cannot reach and that
# refuses bit 84. Four of its sixteen words are not nought and none of the
# four is a constant. Index 0 and index 10 read the mask of lanes still
# running: 1, 3, 0xF, 0xFF and 0xFFFFFFFF at one, two, four, eight and
# thirty-two lanes, and 0x0000FFFF where the top sixteen of a warp have left.
# Index 8 is that word inverted. Index 11 is the mask the warp launched with
# and does not move when lanes go, so on a forty-eight lane block the second
# warp reads 0x0000FFFF at index 11 while the first reads 0xFFFFFFFF there
# whatever has become of it. Nothing told index 0 apart from index 10.
#
# tools/bchk.ptx puts the rest of it past doubt. One b2r patched over an
# imad whose answer reaches one stored word, the destination loaded with a
# marker first so a slot that reads nought can be told from one nothing
# wrote, and tools/mlrun to launch it.
#
# The entry state is nought on every slot of the first file, at one, eight,
# thirty-two, sixty-four, a hundred and twenty-eight and two hundred and
# fifty-six lanes, three launches each and a grid of two, alike on every
# lane. Bits 31:29 of the index change nothing, so the field really is
# 28:24.
#
# The word a slot holds is the mask the bssy captured and not the live one.
# bchk splits a warp with a branch inside a region the driver opened at
# full width, and the read in the sixteen lane arm hands back 0xFFFFFFFF
# where the vote beside it reads 0x0000FFFF. Patch the bssy into the arm
# instead and its slot reads 0x0000FFFF, so what goes in is the lanes
# running the bssy.
#
# It does not stay put afterwards. A break naming the slot takes the lanes
# running it off, 0xFFFF0000 where a nop in the same place leaves
# 0xFFFFFFFF, and a meet empties the slot outright. Five runs each way,
# never the other answer. Bit 84 empties it as well: the read carrying it
# answers the mask, the next read of the same slot answers nought, and the
# bsync no longer gathers the half that left.
#
# So the refusal stands, and now for a reason rather than for the want of
# one. What b2r hands back is known, and it is the participant mask of an
# open convergence barrier, which is the one piece of machine state the IR
# has decided not to carry. bssy, bsync and break lower to nop because a host
# works its convergence out from the labels, and that leaves nothing on the
# host side for b2r to read. Nought is no way out either: nought is what a
# closed slot gives, and every live b2r in Moa reads an open one, the first
# at 0x250 out of the bssy at 0x1f0.

insn b2r        op=0x355 fixed  in sm89..  dst=23:16 bar=28:24 clr=84
insn r2b        op=0x356 fixed  in sm89..  bar=27:24 rb=39:32

# pcpair wrote a pair in pythia/asm/lt_unk11.sass, into the register its
# destination names and the one above. The high half was 0xB at every site and
# the low half moved by exactly the distance between two sites. What the value
# is measured from is not settled.

insn pcpair     op=0x34e fixed  in sm89..  dst=23:16

# p2r reads the predicate file into a register under a mask. With P0 set and
# nothing else, a mask of 0xFF or 0x01 gave 1 and a mask of 0x02, 0xFE or 0
# gave 0. Slot a is the word the unmasked bits come from and was RZ in every
# instance seen.
#
# Which bit of the mask names which predicate was the half left open, and
# Moa's one instance reads 0x10, so it had to be settled rather than read
# across from P0. tools/pchk.ptx is the rig: seven setp against nought,
# seven selp storing the answers, and four and.b32 between them so the
# predicates are all live at an instruction whose result reaches memory. The
# driver hands the seven to P0 through P6 in source order, which the pd
# fields say, and the selp that follow read them back, which is the control.
# The and.b32 is patched to p2r writing a register stored afterwards.
#
# Bit k is Pk and nothing else. Seven launches with one predicate true at a
# time gave 1, 2, 4, 8, 0x10, 0x20 and 0x40, all seven true gave 0x7F, none
# gave 0. Bit 7 is nought in every one of them, so PT does not reach it.
# Thirty-two lanes each carrying their own pattern each got their own
# answer, so the file it reads is the lane's own and not lane zero's.
#
# The mask is eight bits and the rest of the immediate does nothing. With
# slot a holding 0xF0F0F0F0 and all seven predicates set, masks of 0, 0x0F,
# 0xF0, 0xAA, 0xFF and 0xFFFFFFFF answered 0xF0F0F0F0, 0xF0F0F0FF,
# 0xF0F0F070, 0xF0F0F07A, 0xF0F0F07F and 0xF0F0F07F, and masks of 0x100 and
# 0xFFFFFF00 answered slot a untouched. So it is the predicate word anded
# with the mask, ored with slot a anded with its complement, over the low
# byte only, and bits 31:8 come from slot a whatever the immediate says.
#
# One sel and one bor for every live bit of the mask runs longer than a rule
# holds, so it lowers in src/fe/sass/lt_slow.c.

# The range carries back to sm86 on the same cross-target sweep meet names
# above, and no further for the same reason.
# dsel is the byte the predicates go to, and the other three come from slot a,
# per pythia/asm/lt_p2rb.sass.
insn p2r        op=0x003 alu 4     srcs 0,1    in sm86..  dst=23:16 dsel=77:76
insn r2p        op=0x004 alu 4     srcs 0,1    in sm89..

# break is the fifth member of the barrier family, sitting between bsync at
# 0x941 and call at 0x943, and the name is what it does to a convergence
# barrier rather than anything a probe pinned.
#
# Only Moa has one. Eight of them, and every single one is immediately
# followed by a conditional bra carrying the same predicate, so the pair is
# one guarded jump. The barrier in 19:16 is always one a bssy opened and a
# bsync further on closes, and the branch always jumps past that bsync. At
# 0xa380 two of them run back to back, naming barriers 2 and 1, in front of
# a branch that leaves both regions at once. That is a thread taking itself
# off a barrier it is about to stop waiting on, which is what break means.
# No PTX written here produced one: not a break out of a loop, not a break
# out of a loop with a call in it, not a return from inside two regions, not
# a switch.
#
# On the card it is nothing. Patched over a store in a chain of five stores
# whose results all reach memory, with the offset field carrying 4, 8 and
# 12, the remaining stores all still run and all still hold the right words,
# which is what a bra in the same slot does not do. Same with the barrier
# index at 15, the destination field at 9, and the predicate on and off. It
# writes no register, it touches no memory, and it is not a branch.

insn break      op=0x942 fixed  in sm70..  bar=19:16 ps=89:87 pn=90

# meet takes no operand at all. Every field outside the predicate is zero in
# both of Moa's two and in the one the driver built here, and it is not a
# branch: the same patch over a store, with 4, 8 and 12 in bra's offset
# field, leaves every later store running, and it writes no register and no
# memory either.
#
# Where it turns up is all that is known. Moa has one in front of a pair of
# compares and a long conditional branch, and one between an s2r of the lane
# id and the voteu that starts an aggregated atomic. An atomic with a return
# value inside a loop is the only thing written here that made the driver
# emit one, and there it sits directly in front of the vote that reads the
# active mask. The same atomic outside a loop gets no meet, and a vote, a
# shfl or a bar.warp.sync inside a loop gets warpsync at 0x148 instead. So
# the name is for where the driver puts it and claims nothing else.
#
# What it does came off the card afterwards. tools/mtchk.ptx splits a warp
# down the middle with a branch and ends the taken arm inside the bssy
# region the driver closes with a bsync. The patch site is an iadd3 near the
# end of that arm whose answer reaches one stored word and nothing else, so
# overwriting it moves that word and no control flow. The two instructions
# after it are replaced by a voteu and an imad, which puts an active mask
# read between the patch and the bsync as well as after it.
#
# Patch the site to nop and the vote past the bsync reads all thirty-two
# lanes. Patch it to meet and it reads the sixteen the arm was running.
# Five runs each way, never the other answer, and the same at a four lane
# split and at alternate lanes, where meet gives back 0x0000000F and
# 0x55555555 where nop gives 0xFFFFFFFF. The mask read between the patch and
# the bsync is the arm's own either way, so meet does not touch the active
# mask. It takes the lane off the barrier the bsync is waiting on.
#
# Which is break's job. break naming that same barrier answers as meet does,
# break naming a barrier already closed answers as nop does, and bssy in the
# slot answers as nop does. On a warp with nothing to converge meet and nop
# agree. So meet is break without a barrier index, and spec/sass/lower.spec
# lowers it the way break is lowered.
#
# The two come apart in one place, which b2r can see and nothing else can.
# Read the slot afterwards and a break has left the lanes that did not run
# it, 0xFFFF0000 out of a full warp with sixteen breaking, where a meet in
# the same place leaves nought. Both lower to nop either way, since neither
# the active mask nor any register nor any word of memory tells them
# apart.

# The range reaches as far back as an assay took it and no further. Five PTX
# kernels covering branches, reconvergence, float and double arithmetic,
# shared memory, atomics and the warp operations went through the driver's
# JIT at sm_86 and at sm_89, each target asked for with CU_JIT_TARGET rather
# than by the .target line the JIT ignores, and all 512 instructions came
# back carrying the same opcode in the same order at both. So what was
# measured on an sm_89 card above holds at sm_86 as well. cuBLAS ships 0x946
# in its sm_75 and sm_80 cubins too and the same sweep does not agree at
# either, so nothing here settles those two and the entry stops at sm86.
insn meet       op=0x946 fixed  in sm86..  ps=89:87 pn=90

# redux is a warp-wide reduction into a uniform register, and this one the
# driver will build on request. redux.sync.<op>.<type> compiles to it and
# nothing else does. The destination is uniform: the instruction is followed
# by a mov out of URn or an imad reading URn, so 21:16 is the uniform slot
# umov, uiadd3 and voteu already use. The value being reduced sits in slot
# a, not slot b, which is where a one source instruction like mufu keeps it.
#
# The operation is three bits at 80:78, read straight off nine kernels that
# differ in nothing else: and 0, or 1, xor 2, add 3, min 4, max 5. Bit 73 is
# the signedness, set by add.s32, min.s32 and max.s32 and clear by their
# unsigned forms, which is where flo and imad already keep signed.
#
# Moa's two are both add with 73 clear. There is no reduction in the IR and
# no way to build one out of what is there, so it decodes and then refuses.

insn redux      op=0x3c4 fixed  in sm80..  udst=21:16 ra=31:24 rop=80:78 sgn=73

# rcp64h and rsq64h are NAK's, at 6 and 7 of mufu's operation field, and
# Mesa never emits either, so what they hand back had to be read off the
# driver. div.rn.f64, sqrt.rn.f64 and rcp.rn.f64 from spec/sass/corpus.spec
# are obj/nvx/fdiv_f64, sqrt_f64 and rcp_f64, and the sequences below are
# those kernels word for word.
#
# Each takes the high word of a double in slot b and writes the high word
# of an approximation, and the driver makes up the low word by hand: 1 for
# the divide, x_hi + 0x300402 for the reciprocal, x_hi - 0x03500000 for the
# root. Then dfma throughout. Divide is two Newton steps on the reciprocal,
# e = 1 - b r, r += r (e + e e), e = 1 - b r, r += r e, then q = a r,
# rem = a - b q, q += rem r. Square root is one step on the reciprocal
# root, e = 1 - x y y, y += y e (0.5 + 0.375 e), then g = x y, h = y / 2 by
# taking 0x00100000 off the high word, r = x - g g, g += r h. Reciprocal
# is the divide's refinement without the quotient.
#
# The driver guards each with a range test and calls a slowpath function
# outside it. The divide tests fsetp |a_hi| geu 0x03600000 as an f32, an
# exponent of at least 54, and ffma RZ, b_hi, r_hi then fsetp |.| gt
# 0x00100000, which is the reciprocal's high word when b's is finite and a
# NaN when it is not. The root wants x_hi - 0x03500000 under 0x7CA00000
# unsigned, so positive with an exponent of at least 53. The reciprocal
# adds 0x300402 to x_hi and wants the f32 magnitude at or above 0x00400402.
# The host copies none of the guards: it scales every operand into [1,2),
# runs the sequence there, and puts the exponent back with integer
# arithmetic, so the slowpath is never wanted and a subnormal answer is
# rounded from the truncated quotient and the exact residual instead.
#
# Reading which arm the slowpath sits on took two more NAK facts: bra's
# 87:89 is a predicate operand anded with the guard, and bit 15 negates the
# guard. The divide branches on P0 and P1 together.
#
# The f32 approximants have prologues of their own, probes ex2, sin, cos,
# lg2 and sqrt_f32. sin.approx and cos.approx are fmul.rz by 0x3E22F983 and
# then mufu, so mufu.sin and mufu.cos take turns, not radians. ex2.approx
# halves an argument below -126 and squares the answer. lg2.approx scales
# an input below 2^-126 by 2^24 and takes 24 off the answer, and the host
# does both of those. sqrt.rn.f32 is mufu.rsq, g = x y, h = y / 2,
# r = x - g g, g + r h, guarded on x_bits less 0x0D000000 under
# 0x72800000 unsigned. The host still emits mufu.sqrt, mufu.sin and
# mufu.cos bare, because spec/sass/lower.spec lifts each bare mufu as the
# IR word and a host that scaled or refined would stop round tripping the
# guest that did not.

# shfl has moved to spec/sass/sm70.spec, with every field named. Probing it
# here settled the destination and the predicate and left the operand ladder
# open, and the note that stood in this place said reading the rest off the
# card would be a claim the probe did not support. That was right about the
# probe and wrong about what was left to ask: OpShfl::encode names all of it,
# including the mode, so the fields belong in the file Mesa's provenance
# covers. What the probe saw of the immediate form, a lane register in slot b
# and a narrower clamp above it, is what Mesa writes.
#
# Moa's one is the immediate form, in the tail of an aggregated atomic where
# the leader lane's answer goes out to the warp. It still refuses to lower,
# and now for one reason rather than three: the IR's shuffle hands back
# nought for a lane out of range where the card hands back the reader's own
# word, and no permitted source closes that.

# lop3's predicate destination is NAK's field but not NAK's answer. The
# encoder pins 83:81 to 7 and bit 80 to false, so nothing in Mesa says what
# either does, and no other permitted source says it either. What follows
# came off the card.
#
# The three in the corpus are one shape. RZ for a destination, 0x7fffffff as
# the literal in slot b, RZ in slot c, lut 0xC0 or 0xC8, and a live
# predicate. The register answer is thrown away, so the predicate is the
# whole point, and an answer that is a float's magnitude says what for. All
# three sit in the divide slowpath.
#
# tools/lchk.ptx is the rig. Twelve loaded words, four setp.ne.u32 each
# feeding a selp and a store, four and.b32 each stored, and four more words
# stored last so that every register at a patch site holds something known
# and reaches memory. Each setp is replaced in place by a lop3 built from
# scratch, keeping nothing of the original but a control word with the stall
# at 15 and all six scoreboards waited on, because the spare registers are
# still in flight on one the setp never waited for. The lop3 writes its
# answer to a register stored at the end and its predicate to the one the
# selp downstream already reads, so a single launch hands back both halves.
# Four sites, four predicates, and all four agree.
#
# The register answer is a control on the rig rather than news. All 256 lut
# values over a = 0xF0F0F0F0, b = 0xCCCCCCCC, c = 0xAAAAAAAA come back as the
# lut repeated in every byte, which is what says slot a is the high bit of
# the index and slot c the low one.
#
# The predicate is a zero test on that answer. Every lut against six operand
# triples drawn from zero, one, all ones, the sign bit alone and random
# words, 1536 launches carrying 173 zero answers and 174 all-ones, and it
# was set exactly when the answer was not zero. Not a sign test and not a
# narrow one, since each of the 32 one-bit answers sets it and 0x80000000 and
# 0x7FFFFFFF both do. RZ reads as zero in all three slots.
#
# Nothing but the answer reaches it. At lut 0xF0, 0x0F, 0xCC, 0x33, 0xAA and
# 0x55, each of which reads one operand and drops the other two, the
# predicate followed the operand read and ignored the pair dropped, over 588
# launches sweeping that pair across zero, one, all ones, the sign bit and
# the two alternating words.
#
# 83:81 is which predicate and 7 is none. With the other three sites made to
# write nothing, 0, 1, 2 and 3 each landed on their own and left the other
# three where they were, and 4, 5, 6 and 7 left all four alone.
#
# Bit 80 is the one NAK holds false, and it says how the zero test joins the
# predicate the instruction reads at 89:87 under the negate at 90. Clear is
# or, set is and. The whole grid of that source in P0, P1, P2 and PT, the
# negate on and off, bit 80 on and off, the source true and false, and the
# answer zero and not, fits that and nothing else. What a driver writes is PT
# with the negate on, which is a false, and a false ored with the zero test
# leaves it alone, so pinning bit 80 costs NAK nothing. Then 1500 random
# launches over the lut, the three operands, the source, the negate and bit
# 80, 115 of them with a zero answer, and the rule called every one.
#
# 84 to 86 and 92 to 104 do nothing. Set one at a time, neither the register
# nor the predicate moved. Bit 91 is the constant bank index flag and the
# card refuses the instruction outright when it is set in form 1.
#
# So the lowering is a compare against zero and then one bnot and one bor or
# band, and the IR needed no new word for any of it.

# What follows came out of a sweep of the PTX instruction set, one kernel per
# instruction at every type and modifier the driver would take, written down
# in spec/sass/corpus.spec. Everything here is an opcode that sweep provoked
# which neither sm70.spec nor sm70_encode.rs names, and every field below
# moved under differencing rather than being read across from a neighbour.

# sad is the three source sum of absolute differences, |a - b| + c, and one
# PTX sad becomes exactly one of these. Bit 73 is the signedness, from sad.s32
# against sad.u32 with nothing else changed, which is where imad, flo and
# imnmx already keep signed. The ladder came from moving the literal about:
# form 1 both registers, form 4 a literal second operand, form 2 a literal
# addend, form 5 and form 3 the same two out of the constant bank. Forms 6
# and 7 want a uniform register and nothing written here produced one, so
# they are left off rather than assumed.

insn sad        op=0x014 alu 1,2,3,4,5 srcs 0,1,2  in sm75..  dst=23:16 sgn=73

# vabsd4 is vabsdiff4, four byte lanes of |a - b| merged with c. Only the all
# unsigned form reaches it; every signedness mix the ISA allows comes back as
# a chain of prmt instead, so nothing here says where the sign bits live. Bit
# 75 is the .add secondary operation, from vabsdiff4.u32.u32.u32 against the
# same with .add. min and max are not legal secondaries for this one.

insn vabsd4     op=0x015 alu 1     srcs 0,1,2  in sm75..  dst=23:16 acc=75

# i2i is the saturating narrowing integer convert and i2ip is the same thing
# packing two of them into one register. cvt.sat.s8.s32 and its u8, s16 and
# u16 forms all land on i2i, and cvt.pack.sat with those four destinations
# lands on i2ip. Bit 76 is the destination signedness and bit 77 picks 16 bit
# over 8 bit, both from differencing the four against each other, and the two
# instructions agree on both bits. Nothing settles the source half: every
# source but s32 comes back as something else entirely.
#
# The source sits in slot b. cvt.sat.s8.s32 off a register the loads had not
# touched put that register in 39:32 and left 31:24 alone.
#
# i2ip's slot c is the third operand cvt.pack takes for a byte destination,
# and reads RZ for a halfword one.

insn i2i        op=0x038 alu 1     srcs 1      in sm75..  dst=23:16 sgn=76 dsz=77
insn i2ip       op=0x039 alu 1     srcs 0,1,2  in sm75..  dst=23:16 sgn=76 dsz=77

# f2ip is the float to packed integer convert. cvt.rzi.u8.f32 and cvt.rni.u8
# .f32 are the only two things that produced it, and they differ in 79:78,
# which is where every other float instruction here keeps its rounding mode.
# The s8 form, the u16 form and the f64 source all expand instead, so the
# size and the sign of either end stay unsettled.

insn f2ip       op=0x043 alu 1     srcs 1      in sm86..  dst=23:16 rnd=79:78

# pmevent's operand is a mask and not an index. pmevent 1, 3 and 7 set bits
# 33, 35 and 39, pmevent.mask 5 sets bits 32 and 34, and pmevent.mask 0x8000
# sets bit 47 on its own, so the field is sixteen bits at 47:32 with one bit
# per event. It is a profiler trigger and there is nothing behind it.

insn pmevent    op=0x001 alu 4                 in sm75..  msk=47:32

# bpt is what brkpt and trap both compile to, byte for byte the same word, so
# the name covers the pair and nothing here tells them apart. 39:32 read 4 in
# every instance and bits 84 and 85 were set in every instance; none of them
# moved, so none of them is named.

insn bpt        op=0x15c alu 4                 in sm75..

# barred is bar.red, and the barrier it follows is bar at 0x11d, which the
# driver writes in four forms depending on where the index and the count come
# from. Form 5 out of the constant bank is the plain bar.sync 0 sm70.spec
# already carries, form 1 is the register index NAK's commented out half
# names, form 2 is a literal count beside a register index, and form 4 is the
# count on its own.
#
# bar.red.popc writes a register and reads 7 at 83:81; bar.red.and.pred and
# bar.red.or.pred write RZ there and read 0, which is P0, and P0 is what
# their selp goes on to read. So 83:81 is a predicate destination in the
# usual slot. and and or came back byte identical, so what separates those
# two is outside this instruction.
#
# Neither new form is marked a wait. 0xb1d is bar.sync 0 with the index out
# of the constant bank, which is the whole block and is what the IR's barrier
# means; these two carry a thread count and a barrier index the driver worked
# out, which is a subset of the block waiting on a named barrier.
#
# That subset is what a wave of sixty-four rendezvous on, so 0x51d's fields
# were asked for rather than left blank. The barrier index is a register in
# the usual src slot, the thread count is a twelve bit immediate at 53:42 and
# bit 80 separates a sync from an arrive, which sets bit 77 instead. The
# immediate index form keeps 0xb1d and puts the index at 57:54 with the same
# count field, and bar.red picks its reduction at 75:74 with bit 78 set;
# neither is named here, the first because 0xb1d is sm70.spec's and the
# second because nothing lowers to it. 0x91d decodes and stops.

insn bar        op=0x51d fixed  in sm80..  rb=39:32 cnt=53:42 bsy=80
insn bar        op=0x91d fixed  in sm80..
insn barred     op=0x11c alu 1  srcs 0,1  in sm75..  dst=23:16 pd=83:81

# ---- What bit 80 of 0xb1d is ----
#
# Every bar in obj/corpus sets it and no entry names it, which is four of the
# round trip's last nineteen. NAK writes nothing there; its commented out
# half for 0x31d names 76:74 and 79:77 and stops.
#
# barrier.sync 0 and barrier.sync.aligned 0 are the same PTX but for the
# word, and the two cubins differ in bit 80 and in nothing else. bar.sync 0
# is the aligned one by definition and sets it; barrier.cta.sync.aligned 0
# comes back byte identical to bar.sync 0.
#
# So 80 is the promise that the whole CTA reaches the instruction. The
# lowering ignores it, because Latimer runs a block one lane at a time and
# has no convergence to promise or to break.
#
# The rest of the word moved too and is not named here. 79:77 is the mode,
# 0 for sync, 1 for arrive and 2 for reduce, and 76:74 is the reduction, 0
# popc, 1 and, 2 or; both ladders are exactly the ones NAK's dead code
# names for 0x31d. 57:54 is the barrier index, from bar.sync 8 and
# bar.sync 15. The thread count reached bits 47, 48, 49, 51 and 52 for 32,
# 64, 96, 512 and 1024, which reads either as a count at 52:42 or as a
# count times sixteen in the constant bank offset this form otherwise puts
# at 53:38, and every legal count is a multiple of thirty-two so nothing
# separates the two. Naming the mode would also change what bar lowers to,
# since a bar.arrive is not the block wide barrier the IR means and it
# currently decodes as one; that is a lowering question rather than an
# encoding one and it is left where the comment above leaves its siblings.
#
# Arrive is the odd one. bar.arrive is aligned by definition and does not
# set bit 80, and barrier.arrive with and without .aligned come back byte
# identical, as do the two reductions, which always set it. So the driver
# writes this bit for sync and for reduce and never for arrive, and the
# reading above is what the one experiment that varies nothing else says.

fields bar op=0xb1d al=80 bmod=78:77 brop=75:74 idx=57:54 cnt=53:42 ps=89:87 pn=90

# brx is the jump table branch, from brx.idx over a .branchtargets list. The
# driver builds the table in the constant bank at 0x8000, indexes it with an
# imad, reads one entry with ldc, sign extends it with shf into the pair above
# and hands the pair to this. 31:24 is that pair's low register: it is the one
# the ldc just wrote and nothing else is live for it to read.
#
# The offset field bra keeps at 81:34 reads -48 here, and it read -48 in all
# three kernels tried, including one with a longer first arm and one with an
# eight entry table, so nothing separates a constant from a displacement and
# it is not named. It is not marked a branch either, because its target is a
# register and a rule saying otherwise would send Latimer to a fixed address.

insn brx        op=0x949 fixed  in sm75..  ra=31:24 ps=89:87 pn=90

# isspc answers isspacep. It writes no register and sets a predicate, and
# 75:73 says which window: 0 global, 1 local, 2 shared, read off three
# kernels differing in nothing else. isspacep.const the driver refuses. Bit
# 72 was set in every instance and never moved. The generic atomic lowering
# builds one of these too, and there it carries a wide field above bit 39
# that no probe here moved.

insn isspc      op=0x3aa fixed  in sm80..  ra=31:24 spc=75:73 pd=83:81

# The generic address space has its own load, store and atomic, sitting one
# and two below the global ones rather than sharing them: 0x980 against ldg's
# 0x981, 0x985 against stg's 0x986, 0x98a against atomg's 0x9a8. ld.u32 with
# no space named produces the first, st.u32 the second and atom.add.u32 the
# third, and each carries the field layout its global neighbour carries.
#
# What was differenced rather than copied across: the offset is 63:40 on all
# three, from +4 moving bit 42 and +256 moving bit 48; the destination is
# 23:16 and the address register 31:24 on the load, from loading through a
# second pointer; the stored register is 39:32 on the store, from storing a
# value the loads had just produced instead of the parameter; and 75:73 is
# the width, from u8, u32 and u64 against each other. The rest of the word is
# bit for bit what the ldg or stg beside it in the same kernel carries.

# The two ranges above were read off the shipped images the way bra's note
# describes. Both opcodes are there from sm80 in the shape recorded here,
# bits 90 and 91 set and the uniform register live in every instance, 10169
# loads and 5026 stores in cuBLAS's sm80 and 4196 and 15 in ggml's. Below
# sm80 the load carries the older shape instead, no uniform register and the
# address flag at 72, which is where ldg and stg are split as well, so Volta
# and Turing want rows of their own and do not get one here. The store turned
# up five times in an sm75 image in the wide shape with 80:77 reading 10,
# which the sm75 split reads as a scope and an order rather than an order
# alone, so it is left outside the range too. atom was measured with
# CU_JIT_TARGET instead and goes back to sm80 as well.

insn ld         op=0x980 fixed  in sm80..  dst=23:16 ra=31:24 e=90 ur=37:32 ue=72 off=63:40 ty=75:73 ord=80:77 ev=86:84 ub=91
insn st         op=0x985 fixed  in sm80..  ra=31:24 e=90 ur=69:64 ue=72 rb=39:32 off=63:40 ty=75:73 ord=80:77 ev=86:84 ub=91
insn atom       op=0x98a fixed  in sm80..  dst=23:16 aop=90:87 ra=31:24 e=70 ur=69:64 ue=72 off=63:40 rb=39:32 pd=83:81 ub=91 aty=75:73 ord=80:77 ev=86:84

# Three of sm70.spec's entries are ranged sm70..sm70 because that is where
# NAK writes them, and the driver writes them on sm89 as well. They are the
# encodings carrying no uniform register, and ptxas reaches for one when the
# uniform form cannot say what it needs.
#
# ld.mmio.relaxed.sys.global gives 0x381 and st.mmio gives the matching
# 0x386, both with bit 72 set on a sixty-four bit address where the sm75
# encoding would set bit 90, so the address flag really is in the sm70 slot.
# 80:77 reads 12, one past every ordering NAK names and the mmio its sm70
# comment calls 3 in the narrower field. Offsets moved 63:40 the ordinary way.
#
# atom.shared in any operation gives 0x38c and mbarrier gives its form 7 at
# 0xf8c. Both were read the ordinary way: an offset of 16 moved bit 44, an
# address in a register moved 31:24, and atom.shared.exch put 8 in 90:87
# where NAK's own atomic operation table puts Exch.

insn ldg        op=0x381 fixed  in sm80..  dst=23:16 ra=31:24 e=72 off=63:40 pd=83:81 ty=75:73 ord=80:77 ev=86:84 ub=91
insn stg        op=0x386 fixed  in sm80..  ra=31:24 e=72 rb=39:32 off=63:40 ty=75:73 ord=80:77 ev=86:84 ub=91
insn satom      op=0x38c fixed  in sm80..  dst=23:16 ra=31:24 rb=39:32 off=63:40 aty=75:73 str=79:78 aop=90:87
insn satom      op=0xf8c fixed  in sm80..  dst=23:16 ra=31:24 rb=39:32 off=63:40 ur=69:64 aty=75:73 str=79:78 aop=90:87 ub=91

# Seven more the sweep turned up, and none of them is named, because none of
# them settled.
#
# 0x9ab follows every membar above CTA scope and never a CTA one. fence.sc
# .gpu, fence.sc.sys, fence.acq_rel.gpu, fence.acq_rel.sys, membar.gl,
# membar.sys and a release store or atomic at gpu or sys scope each put one
# directly after the membar. Every field of it is zero in every instance, so
# there is nothing to sweep. It decodes as membar2 and lowers to a bare fence,
# which the memmap default makes sequentially consistent at system scope: the
# widest reach, never weaker than the membar it trails, and safe on its own.
#
# The range is measured rather than assumed. The same membar.gl kernel put
# through the driver's JIT at sm_75, sm_80, sm_86 and sm_89, each asked for
# with CU_JIT_TARGET rather than by the .target line the JIT ignores, comes
# back with 0x9ab in the same place after the membar every time, so the
# entry starts where a uniform-free fixed opcode can first be asked for.
insn membar2    op=0x9ab fixed  in sm75..
#
# cp.async is three instructions. 0xfae is the copy: 74:73 is the size, with
# 4, 8 and 16 bytes reading 0, 1 and 2, bit 81 separates .ca from .cg, 31:24
# is the global address register and 23:16 the shared one. It carries two
# offset fields, one based at bit 32 for the global side and one based at bit
# 44 for the shared side, and neither width was bounded: a global offset of
# 2048 reached bit 43 and one of 1048576 went into the register instead, and
# a shared offset of 16384 reached bit 58. More than one width fits and the
# probes do not choose. 0x9af is cp.async.commit_group and every field of it
# is zero. 0x91a is cp.async.wait_group, with the count based at bit 38 and
# bit 47 set throughout, and that count's width was not bounded either.
#
# 0x23d is the single bit tensor core operation, from mma with .b1 sources in
# both the m8n8k128 and the m16n8k256 shapes, and 0x27a is the fp8 one, from
# mma with .e4m3 and .e5m2 sources, which differ in 79:78. Both put four
# register numbers exactly where hmma and imma put theirs, but the register
# allocator gave every fragment the same number in each kernel written here,
# so no field of either was differenced and neither is named.

# ---- A carry in on imad, imad64 and lea ----
#
# NAK gives none of the three anything at 87 to 90, and the driver writes 7
# at 89:87 with bit 90 set on nearly every one of them, which is iadd3's
# idiom for a carry refused: PT with the negate on reads !PT, which is false.
# pythia/asm/lt_imadx.sass put that to the card, one instruction at a time with
# nothing changed but those four bits and two predicates set to known values
# first.
#
# On their own the four do nothing. 3*5+7 comes back 22 for all six patterns
# of predicate and negate, on imad and on imad64 alike, and the same six at
# 0*3 + 0xFFFFFFFF leave both the answer and pd at 83:81 alone, so nothing of
# them reaches the carry out either.
#
# Bit 74 is the enable, and it is the bit NAK already calls x on lea. With it
# set the pattern reads as a predicate and its negate and the carry added is
# the predicate exclusive-ored with the negate:
#
#   imad     74=1  90:87=0xf  22   !PT, no carry, what the driver writes
#   imad     74=1  90:87=0x7  23    PT
#   imad64   74=1  90:87=0xf  22
#   imad64   74=1  90:87=0x7  23
#   lea    x=1     90:87=0x0   8    P0, which was set false
#   lea    x=1     90:87=0x1   9    P1, which was set true
#
# Bit 75 is slot c's negate and sm70.spec names it, but what it means depends
# on this enable exactly the way iadd3's sources do. Clear, it is a two's
# complement negate: 3*5 + -7 is 8. Set, it is a bitwise not: 3*5 + ~7 is 7,
# and 8 with the carry asked for. Both readings were taken on imad and on
# imad64. On imad64 the negate covers the whole addend pair rather than its
# low half, taken with an addend of 7 in a pair whose high word was a known
# nought and both halves of the answer stored.
#
# So it is iadd3 with one carry instead of two, and the lowering rules say so.

fields imad     x=74 x1=89:87 xn1=90
fields imad64   x=74 x1=89:87 xn1=90
fields lea      x1=89:87 xn1=90 sx=73
fields ulea     x1=89:87 xn1=90 sx=73

# sx goes with hi and faults without it. It fills the bits hi shifts in from
# source nought's own sign, and source two is not read at all. The driver
# sets it for nearly every 32 bit index it scales into a 64 bit address, so
# leaving it out is right until the index is negative. ulea has the same bit
# and the same carry in, both asked on the card. Per pythia/asm/lt_leasx.sass
# and pythia/asm/lt_ucar.sass.

# ---- The eight bit floats ----
#
# f2fp with 74:73 and 90:87 set is not the pack. 74:73=3 with 90:87=4 opens
# bytes nought and one of source one from e4m3 into two halves, all 256 of
# them as the format says and a NaN as 0x7FFF. 77=1 with 90:87=9 rounds one
# binary32 to an e4m3 byte, to nearest even, and anything too big, infinity
# with it, stops at 448. bf16 clear in the second makes it e5m2, which the
# card answers and nothing here lowers. Per pythia/asm/lt_fp8.sass.

fields f2fp     s8=74:73 d8=77 k8=90:87

# ---- A bit at 76 on the global load and store ----
#
# The driver sets bit 76 on every one of the 146 ldg and 173 stg in
# obj/corpus and clears it on every lds, sts and ldl, so the corpus alone
# cannot separate it from the opcode. Fifty kernels through the driver's JIT
# do not separate it either: ld.global and st.global at every cache operator,
# every scope, acquire, relaxed, release, volatile and mmio all set it
# whenever the opcode is 0x981 or 0x986, and the order and scope ladder at
# 80:77 moves through 0 weak, 4 constant, 5 cta, 7 gpu and 10 sys underneath
# it without bit 76 moving at all. NAK writes nothing there: set_mem_access
# puts the type at 73:76, the order at 77:81 and the eviction priority at
# 84:87, and 76 belongs to none of the three.
#
# pythia/asm/lt_ld76.sass and pythia/asm/lt_mp76.sass write both values on the
# card, through the rig's raw escape rather than through this table. Nothing
# observable moves.
#
#   address    a store with the bit clear reaches a pointer whose high half
#              is 0xB, so it is not an address size
#   width      a b32 load with it clear leaves the neighbouring register
#              alone and a b32 store with it clear leaves the next three
#              words alone, so it is not a width
#   data       a load and a store with it clear carry the right value at
#              ord 0, at ord 7 and at ord 10 alike
#   visibility 2048 message passing pairs across two CTAs, with the bit as
#              two of three arm bits. Weak reloads went stale 178 of 256
#              with it clear and 187 with it set, and 185 against 185 with
#              the writer's store carrying it the other way. The strong
#              reload arm held all 256 in every case, so the rig sees a real
#              ordering fix and does not see this bit
#   mirror     set on lds and on sts, where the driver never sets it, the
#              128-bit shared store and load still move four distinct words
#
# So it is named for where it is and not for what it does, because after
# that nothing here knows. It is scoped to the two opcodes and the target
# range the probe ran on; the same bit is free in the sm75 entries and in
# 0x381 and 0x386, and nothing was asked of it there.

fields ldg op=0x981 in sm80.. b76=76
fields stg op=0x986 in sm80.. b76=76

# ulea takes none of this. Its carry would be a uniform predicate and NAK's
# own uiadd3 reads one with set_upred_src while writing its overflow to the
# vector file, so a name here would be guessing which file the driver meant,
# which is the argument spec/sass/lower.spec already makes for uiadd3.
# imadhi was not asked: it is 0x027, its own entry above, and its addend is
# a pair whose high half is the one that reaches the answer, so the boundary
# a carry moves is not the one this file measured.

# ---- The async copy ----
#
# cp.async's three instructions. Compiled through the driver's JIT, one PTX
# question a bit: cp.async.cg.shared.global is 0xfae, cp.async.commit_group
# is 0x9af and cp.async.wait_group is 0x91a. The names are the ones the
# sass-king tag observed on sm120, where the whole word for the middle one
# is written down and matches this card's byte for byte.
#
# Every bit below was differenced on the card. 4, 8 and 16 byte transfers
# move ty the way ldg's does. The global offset is twelve bits at 32 and the
# shared offset twenty at 44, both signed, established at plus and minus 16
# and 32 and bounded above where the driver stopped folding and put the
# addend in a register. ur reads 63 with no descriptor and 4 with one, which
# is where stg already puts it. .ca sets bit 81 and .cg clears it, alone.
#
# ldgsts lowers as a synchronous global load into shared, the global address
# read as 64 bits because every instance seen carries one. Bits 70 and 76 both
# track that width but the pair the difference needed moved the descriptor as
# well, so which of the two is the width is not settled and a base built on the
# wrong one is wrong quietly.
#
# The other two lower to nothing. They order asynchronous copies against
# each other and this IR has no asynchronous copy to order.

insn ldgsts     op=0xfae fixed  in sm80..  rb=23:16 ra=31:24 goff=43:32 soff=63:44 ur=69:64 ty=75:73 ca=81 ub=91
insn ldgdepbar  op=0x9af fixed  in sm80..
insn depbar     op=0x91a fixed  in sm80..

# ---- NTZ on f2i ----
#
# NAK names bit 77 of f2i NTZ and always writes it false, and nothing in Mesa
# says what it does, so it was asked of the driver and then of the card.
#
# The driver first. cvt.rzi, cvt.rni, cvt.rpi and cvt.rmi from f32 and f64
# into s32, u32, s64 and u64 all compile, the thirty-two dz, dn, dp and dm
# probes in pythia/spec/probe.spec. An f32 into a 32-bit integer is 0x105
# with bit 77 set, and the other twenty-four are 0x111 with it clear, in
# every rounding. The plain cvt.s32.f32 and the rz, rn, rp and rm spellings
# do not compile.
#
# Then the card. Each of the thirty-two ran under tools/hwrun once per input
# in its own process, as the driver wrote it and again with bit 77 flipped,
# so both values ran on both opcodes. The inputs were a NaN of each sign,
# both infinities, -0, 0.5, -0.5, 1.5, 2.5, -2.5, -3.7, -1, 2^31, 2^32,
# 2^63, 2^64, -2^64 and -2^31-2^10.
#
# The bit moves the answer for a NaN and for nothing else. Set, a NaN gives
# 0. Clear, it gives the top bit of the destination alone, 0x80000000 or
# 0x8000000000000000, signed or unsigned and whatever the NaN's sign. Every
# other input gives the same answer either way: rounded in the word's mode
# with ties to even, then clamped to the destination's range, so an infinity
# or a value past either end gives that end, a negative into an unsigned
# integer gives 0, and -0 gives 0. obj/nvx/ntz.jrnl has all 1152 runs.

# ---- What a field's values are called ----
#
# The three fields sm70.spec never sees. rop is redux's reduction, the same
# ladder RDX names for the lowering. spc is the window isspacep asks about
# and the comment above isspc has the three kernels that settled it. msk is
# pmevent's sixteen-bit literal, which is a number rather than a mode.

vals dsel   numeric
vals s8     numeric
vals k8     numeric
vals goff   numeric
vals soff   numeric
vals msk    numeric
vals rop    0=and 1=or 2=xor 3=add 4=min 5=max
vals spc    0=global 1=local 2=shared

vals i2f.ssz    0=b8 1=b16 2=b32 3=b64
vals i2f.dsz    1=f16 2=f32 3=f64
vals i2fc.ssz   2=b32
vals i2fc.dsz   2=f32
vals f2i.ssz    2=f32 3=f64
vals f2i.dsz    0=b8 1=b16 2=b32 3=b64
vals frnd.ssz   2=f32 3=f64
vals frnd.dsz   2=f32 3=f64
