# AMDGCN to Lingua. Names IR operations only, never a host.
#
# Seven things a rule can say that it could not say before, each because
# a real instruction needed it.
#
# %vcc is the carry and condition register that a VOP2 or VOPC e32 form
# writes and reads without naming it anywhere in the encoding. SASS never
# needed this because its predicate destination is an encoded field, so
# spec/sass/lower.spec has nothing to copy. A rule cannot name a
# destination the encoding does not carry, so the register gets a name of
# its own here and resolves to the same slot that operand code 106 does.
#
# %f.lo reads a field's low thirty-two bits whatever the rule's type is. A
# rule has one type and its operands do not all want it. A 64-bit shift
# takes a 32-bit count, and a mask register holds one bit per lane, so
# reading either as a register pair would compose a value out of a
# neighbouring register the instruction never mentions. That register has
# no defined contents, and the answer would be right only because the
# shift count is taken modulo the width.
#
# %f.hi names the register pair two above the one the field names, so a
# 128-bit access is two 64-bit ones. It is meaningful only at a 64-bit
# type.
#
# %f.s reads a field as a scalar register whatever else that field
# usually means. It exists for the VOP3-encoded compares, which keep
# their scalar destination in vdst, so a rule naming %vdst there would
# name a vector register and write the wrong file. Same question %f.lo
# and %f.hi ask, which register does this field mean, asked about the
# other half of the machine.
#
# :ty on a step overrides the rule's type for that one step. A rule
# carries one type and a convert needs two, because cvt takes its source
# type off whatever last defined the source value and every register slot
# here was last written as a u32. So a convert is a mov at the source
# type into a scratch value and then the cvt at the rule's own type, with
# both types written down rather than guessed. That makes three sigils, %
# for something read out of the instruction, @ for a mode and : for a
# type.
#
# refuse records a named reason where no rule can be right, in place of
# the norule that silence would give. The reason reaches the refusal
# record rather than sitting in a comment.
#
# in gfx1030.. bounds a rule to a range of targets, spelled the way the
# encoding specs already spell theirs. One mnemonic does not always mean
# one thing across eight targets.
#
# when simm = 3 is a predicate over a literal field, the fourth thing a
# rule matches on beside mnemonic, type and target range. mod asks a
# named question about registers and there was no way to ask one about an
# immediate, so a mnemonic whose meaning is in its SIMM16 had no rule it
# could honestly carry. The field is named the way the encoding spec
# names it, the value is the raw encoded bits with no sign extension, and
# the six comparisons are = != < <= > >=. It is the field vocabulary that
# decides which guests can use it: a spec with no fields cannot name one.
#
# Strict on the whole field rather than on the byte the message lives in,
# because a rule that covers more than what was checked is the failure
# this is here to avoid. Anything the tests below do not name falls to
# the refuse under them and comes back as fieldval.
#
# s_sendmsg is the instruction that wanted it. DEALLOC_VGPRS releases the
# wave's VGPRs early and nothing here allocates them, so it is a nop;
# INTERRUPT, HS_TESSFACTOR and GS_ALLOC_REQ are not. The message is 3
# from gfx1100 and 3 is GS_DONE at gfx1030 and below, which llvm-mc will
# print either way, so the rule is ranged and the range is the whole of
# what keeps it honest.
#
# s_barrier_signal and s_barrier_wait split s_barrier in two at gfx1200.
# The signal is the arrive and the wait blocks until every wave in the
# work-group has signalled. bar is both halves at once, so the pair
# collapses onto the wait: every wave's wait follows its own signal, so
# all waves reaching their wait implies all waves having signalled, and a
# wave this releases would have been released by hardware too. Never
# earlier, which is the direction that would give a wrong answer. What it
# gives up is the overlap hardware allows between a wave's signal and its
# wait, and a wave that signals and then leaves without waiting, which
# the RDNA4 document says waves should not do.
#
# Bar# -1 is the work-group barrier and is the only one that reading
# holds for. It arrives as the inline constant 193 in ssrc0 for the
# signal and as 0xFFFF in simm16 for the wait, and a named barrier is a
# rendezvous among some of the waves rather than all of them, which bar
# cannot say. s_barrier_signal_isfirst hands back which wave signalled
# first, and that is a race the IR has no name for.
#
# The rev in v_lshlrev, v_lshrrev and v_ashrrev is the shift count in
# src0 and the value in src1, the opposite way round from the plain
# forms. llvm-mc assembles v_lshlrev_b32_e32 v0, 2, v1 with the inline
# constant 2 in src0, and v_lshlrev_b64 v[0:1], 2, v[4:5] the same way.
# v_lshl_add_u32 and v_lshl_or_b32 are not reversed: their shift is
# (src0 << src1), and v_and_or_b32 is (src0 & src1) | src2.
#
# EXEC is machine state and not a register, so reading exec_lo as a
# source hands back the current mask rather than a scalar register, at
# any width. That is one gap wearing two refusal codes: without it
# s_mov_b32 s0, exec_lo resolved to nothing and refused with noslot while
# the b32 exec idiom around it refused with norule.
#
# The null register is code 125 up to gfx1030 and code 124 from gfx1100,
# where m0 and null swap places. Reading it gives zero and writing it
# goes nowhere, which is what makes the carry-out of a 64-bit address add
# free to throw away.
#
# v_cmpx narrows EXEC. AMD's RDNA4 document says a V_CMPX writes its
# comparison to the EXEC mask and that inactive lanes write zero, so the
# new mask is the old one and the comparison, which is andexec and not an
# assignment. It pushes rather than only narrowing because the guest
# restores EXEC from the scalar register it saved beforehand, and that
# restore is already a popexec. Before gfx1010 the same mnemonic writes a
# scalar destination as well as EXEC. llvm-mc takes a vcc operand on
# gfx900 and gfx942 and refuses one from gfx1010, so the e32 rules split
# at that line, and the e64 rules split there too now that %vdst.s can
# name the scalar half a VOP3-encoded compare keeps in its vdst field.
#
# A carry out is one compare against a source, so v_add_co_u32 and the
# subtract beside it fit in three steps. A carry in costs a sel to turn
# the mask into a nought or a one, and a sum plus a carry out on top of
# that takes six.
#
#   sel  %u, 1, 0, %vcc
#   iadd %t, %src0, %vsrc1
#   cmp  %vcc, %t, %src0 @lt
#   iadd %vdst, %t, %u
#   cmp  %u, %vdst, %u @lt
#   bor  %vcc, %vcc, %u
#
# The carry out is the first add wrapping or the second one wrapping, and
# they cannot both happen, since a first sum of all ones sits above every
# source. The second test is the sum below the carry in, which is only
# true where the sum wrapped to nought against a carry of one. Reading
# vcc into %u before anything else frees vcc to hold the half answer,
# which is what keeps the rule down to two scratch values. Order matters
# as much as the count. Every source is read before %vdst is written,
# because a VOP2 destination is allowed to be one of its own sources and
# the corpus does that constantly.
#
# So the ceiling went from four to six. Four was a budget rather than a
# limit. Nothing rides on it but an assert in each front end and, from
# now on, a check in the generator, so a spec that goes over fails at
# generation instead of at run time. But spec/sass/lower.spec leans on
# the old number twice, at seven steps for sgxt and at five for the
# iadd3 carry out. Seven is still over. Five is not, so that refusal now
# rests on a number that moved and someone should look at it again.
# Against that, four was costing 294 kernels here, a quarter of the
# corpus, and holding gfx900 and gfx90a at nothing whatever, since the
# 64-bit address add on those two is v_add_co_u32_e32 followed by
# v_addc_co_u32_e32 and VOP2 always writes VCC. Computing the write beats
# proving it dead. It needs no lookahead and no liveness, and it is right
# whether anything reads the carry or not. The e64 forms keep their
# nocout rule ahead of the general one, so throwing the carry into null
# still costs three steps rather than six.
#
# MI300 prints V_SUBBREV_CO_U32 with V_SUBB_CO_U32's carry out beside it,
# S1 plus the carry above S0, which disagrees with its own difference of
# S1 - S0 - carry. RDNA4 writes the reversed form the other way round and
# agrees with the subtraction. The rules follow RDNA4, because a borrow
# that contradicts the difference it belongs to is a slip of the pen and
# not two architectures parting company.
#
# A rule that reads %base twice must take a copy of it first, because the
# first access can write the register the second one reads its address
# out of. gfx1200 is where that shows: LLVM writes s_load_b128 s[0:3],
# s[0:1], 0x0, whose destination covers its own base. So mov %t, %base
# leads every rule with two accesses, which is both wide scalar loads,
# s_load_b96, the 128-bit DS reads and the eight two-address DS reads. The
# stride-64 pair reuses %u for both counts rather than asking for a
# third temporary. Stores need none of this, since nothing they write
# can be the address.
#
# s_load_b96 is a 64-bit load and a 32-bit one eight apart, which needs
# %f.hi to mean the same register whichever width the step reads it at.
# It always did in the prose, the register the next access of this rule's
# type would use, and the code was biasing by the step's type instead. At
# a 64-bit rule that is two registers up, and the third dword is then a
# :b32 step onto it. Nothing that existed moves, because no rule put a
# type override on a step naming %f.hi.
#
# s_load_dwordx4 is two 64-bit loads eight apart. s_load_dwordx8 is four
# and s_load_dwordx16 is eight, each eight past the last, into the pairs
# %sdata, %sdata.hi, %sdata.h2 and up. %f.hN is the register N accesses of
# the rule's type past %f, so .hi is .h1. The MI300 document writes
# s_load_dwordx8 out as eight separate dword reads, SDATA[31:0] through
# SDATA[255:224], so the shape is confirmed rather than assumed, and x16 is
# twice that again. The offset add reuses %u, so x8 is eight steps and x16
# is sixteen, which is where the ceiling now sits.
#
# Every 128-bit access here is two 64-bit ones eight apart, s_load_dwordx4
# and the global and flat forms alike. The MI300 document writes each of
# them out as four separate dword reads, VDATA[31:0] from MEM[ADDR] up to
# VDATA[127:96] from MEM[ADDR+12], so the decomposition is what the machine
# does rather than something invented here. %f.hi is the pair two above,
# which is the second half of a little-endian quad.
#
# ds_read_b128 and buffer_load_dwordx4 are absent from here for a different
# reason. Neither family has a rule at any width, so their 128-bit forms
# refuse for want of the whole family and not for want of a wide access.
#
# A hint and a wait are not the same thing. s_delay_alu, s_clause and
# s_waitcnt_depctr tell the scheduler about register hazards and order no
# memory, so they are nop. s_wait_alu is s_waitcnt_depctr renamed at
# gfx1200, sharing its opcode, so it is nop too. Everything counting a
# memory queue is fence.
#
# s_andn2_saveexec and s_and_not1_saveexec are the else half of a branch
# rather than a narrowing, which is why they refused for as long as
# andexec was the only way to change the mask. AMD's RDNA4 document and
# the MI300 one give the same three lines, saveexec = EXEC.u64, EXEC.u64 =
# (S0.u64 & ~EXEC.u64), D0.u64 = saveexec.u64, with SCC set from the new
# mask. That is elseexec, and the operand goes unread.
#
# Unread because it is already the answer. LLVM writes the if as
# s_and_saveexec into a pair and then s_xor of that pair against EXEC, so
# S0 holds the saved mask and not the current one, and S0 & ~EXEC is the
# saved mask and not EXEC whichever of the two you start from. Every
# s_andn2_saveexec in the corpus is the second half of that pair. The rule
# reads the stack instead, which is where the saved mask already is, and a
# guest that never pushed refuses with badexec rather than lowering to
# something that looks like an else and is not one.
#
# The pair still balances. s_and_saveexec pushes, s_or restoring EXEC
# pops, and the elseexec between them changes the mask without touching
# the depth.
#
# The complement %m carries afterwards is emitted after the elseexec and
# not before it, and that ordering is the whole of why it works. bnot is
# gated, so the lanes that get it right are exactly the lanes the else
# just turned on, which are exactly the lanes whose answer is read.
#
# s_mov_b64 exec, -1 is allexec, and mod xall is the question of whether
# the source is the inline constant -1 asked the way mod exec asks where
# the destination points. It used to lower to popexec, which was right
# only when a push had happened and the mask pushed was full. The copy
# kernel ROCm's loader dispatches has neither: it narrows inside its loop
# with s_and_b64 exec, exec, vcc, which pushes nothing, and sets all ones
# outside it.
#
# The other form, exec from a scalar register, is a restore, and it is
# three questions rather than one. mod xpop asks whether a push is live,
# and where one is the stack holds the mask exactly, so popexec is the
# answer and it keeps the depth balanced. LLVM's own guarded kernels save
# with s_and_saveexec and restore with this, which is that case.
#
# mod xsave asks the other one. allexec and then andexec on the register
# says the assignment without the stack, and is right whenever the value
# in that register is a mask this lowering wrote with the wave whole,
# because a mov is gated and a mov that ran whole reached every lane. So
# the front end carries one bit per scalar register, set by a mov into it
# from %m or from exec while nothing had narrowed, cleared by any other
# write to it, and cleared outright at a label, since a branch can reach
# the restore without passing the save.
#
# What is left is a register the front end cannot vouch for, written
# inside a region something else already narrowed, or written before a
# label, or never written here at all. The mov that saved it wrote
# nothing in the lanes that were off, so the register says nothing about
# them and nothing else does either. That refuses with maskgap rather
# than badexec, and the difference is the whole point. Nothing was
# mispaired here. The mask is simply not all there.
#
# s_cbranch_vccz and s_cbranch_vccnz lower to brcu rather than brc. The
# condition is vany over VCC, which is a fold of the whole wave, so every
# lane answers it the same way. The execz and scc branches keep brc,
# because %m and %scc are this lane's own bit here, which is the reading
# those four already take.
#
# v_mbcnt counts the bits of src0 below this lane, per cdna3-isa 12.11. mod
# xsrc is EXEC, which readexec hands back whole. mod xvcc is VCC, which is
# one bit per lane here and ballot gathers it. mod xbit is a constant or a
# vector register, whose bits are bits already. That leaves the scalar
# registers, where nothing says whether one holds a mask or a word, so those
# refuse with maskgap.
#
# ThreadMask is (1 << laneId) - 1 in both documents, and the lo form ANDs
# against its low half and the hi form against its high. Built at u64 and
# counted at u32 that is six steps for the lo form and, with the shift
# down, seven for the hi one, which is one more than a rule could hold.
# So the ceiling went from six to seven, and later to sixteen for the wide
# scalar loads.
#
# v_readlane_b32 is here because without it mbcnt lands in no kernel at
# all: the sixteen it would have freed are the sixteen this one holds, and
# the pair of them is the whole atomic optimiser prologue. Its destination
# is a scalar register in the vdst field, which is what %vdst.s is for.
# Hardware ignores EXEC on it and the IR does not, and the difference is
# only visible in a lane that is off, whose registers nothing reads.
#
# SCC is modelled, and the audit that needed is done. %scc is a name of
# its own beside %vcc, resolving to a slot no guest register can reach,
# and every rule whose instruction writes SCC now writes it.
#
# Which ones do came off the documents rather than off memory. RDNA4 and
# MI300 give the same pseudocode line for line. The bit operations and
# the shifts set it iff the result is nonzero, min and max set it iff the
# first source was the one selected, the unsigned adds and subtracts set
# the carry out and the signed ones set signed overflow. s_mul_i32,
# s_mul_hi_u32, s_mul_hi_i32, s_add_nc_u64, s_sub_nc_u64, s_mul_u64,
# s_mov_b32, s_mov_b64, s_movk_i32, s_mulk_i32, s_ff1_i32_b32 and
# s_ctz_i32_b32 never touch it. Those last are the ones worth naming,
# because a writer missed is a stale flag and a reader downstream that
# believes it.
#
# Signed overflow does not need the sign bits picked apart. For a sum it
# is (sum < S0) against (S1 < 0), both signed; for a difference it is
# (S0 < diff) against the same. The equal case settles which way round to
# read it, since an S1 of nought gives a sum equal to S0 and both
# compares false, which is the answer. Five steps rather than the seven
# the bitwise reading takes.
#
# s_lshl1_add_u32 and its three siblings are the ones that had to fight
# for room. The carry comes off a 33 to 36 bit intermediate, so the bits
# the shift throws out count as well as the carry the add makes, and that
# is six steps exactly.
#
# The one to argue with is s_and_saveexec, whose SCC is whether EXEC
# survived the narrowing. EXEC here is one predicate per lane, so the
# answer that comes back is this lane's own bit rather than the wave-wide
# or. That is already the reading s_cbranch_execz and s_cbranch_execnz
# take, and it holds for the same reason: a lane that is off writes
# nothing whichever way it branches, and a lane that is on has its bit
# set and so agrees with the wave. If it is wrong here it was wrong there
# first. s_or_b64 restoring EXEC is the same question with the same
# answer.
#
# v_lshl_add_u64 is on gfx942 alone and the MI300 document settles it,
# with neither of the two readings anyone had. The count is three bits,
# D0.u64 = (S0.u64 << S1.u32[2 : 0].u32) + S2.u64, and on top of that the
# shift count must be between 0 and 4, higher shift counts are
# unsupported, and the design treats unsupported shift counts as a shift
# of zero. So five, six and seven shift by nothing. For contrast
# v_lshlrev_b64 masks to S0[5:0] and v_lshl_add_u32 to S1.u32[4:0], both
# with no restriction, so the general shifts mask to the width of what
# they shift and this one does not.
#
# Written out in full that is band, compare, select, shift, add, five
# steps, which used to be one over. mod cnt4 still comes first, because
# it holds when the count arrived as an inline constant of four or less,
# which is the whole range the document defines, and the rule is then a
# shift and an add. Every one of the 407 uses in the corpus is a literal
# nought, two or three. Anything else, a register or an inline five, six
# or seven, now takes the long rule and clamps the way the document says
# the design clamps, rather than refusing.
#
# cnt4 is a mod because that is what mods already are here. exec asks
# where the scalar destination points and nocout asks the same, so a
# named question about an operand answered in C with the rule itself
# still in the spec is the shape that was there.
#
# v_min_f32 and v_max_f32 lower now, and the mode bit that used to stop
# them is read rather than guessed at. The MI300 pseudocode has a NaN in
# one operand returning the other, +0.0 against -0.0 answering +0.0 in
# both orders, and two branches that turn on WAVE_MODE.IEEE. fmin and
# fmax are x < y ? x : y and disagree on both the zero and the NaN, so
# they were never the operation; fminnum and fmaxnum are, and the IR has
# them now.
#
# What the mode bit decides is one case and one only. With it set a
# signalling NaN comes back quieted, which is 754-2008's minNum. With it
# clear the signalling case falls through to the plain NaN branch and the
# other operand comes back, which is 754-2019's minimumNumber, and that
# is what gfx12 spells v_min_num_f32. The last two branches read as a
# second difference and are not one: they part only where the operands
# compare equal, and equal operands that are not a signed zero have the
# same bits, while the zeros were settled two branches earlier.
#
# So the rule asks. COMPUTE_PGM_RSRC1 bit 23 is ENABLE_IEEE_MODE, which
# is what .amdhsa_ieee_mode moves and nothing else in the descriptor
# does, and mod ieee is that bit. 1995 of the 2138 kernels in the corpus
# have it set and so does every descriptor the AMD host writes. A kernel
# with it clear refuses with numsnan rather than being handed the wrong
# answer for an input it will probably never see, and so do the _num
# forms at gfx12, which are the same instruction under the later rule.
#
# v_minimum_f32 and its family are a third reading again, IEEE minimum()
# with the NaN propagating and minus nought below plus nought, and they
# stay refused.
#
# The f64 roundings and approximations wanted nothing new at all. ffloor,
# fceil, ftrunc, fround, fsqrt and frcp are already typed and the f32
# rules were simply the only ones anybody had written.
#
# v_clz_i32_u32 and v_ffbh_u32 no longer refuse. All three documents give
# the same pseudocode, D0.i32 = -1 before a search from the MSB, with
# RDNA2 and RDNA4 both printing the example V_FFBH_U32(0x00000000) =>
# 0xffffffff, so -1 on a zero input holds across the whole target range.
# bclz answers the width, and the width is 32, which is the only value
# with bit five set. So shift that bit down, negate it to get all ones or
# nothing, and or it back in. Four steps, no compare.
#
# v_ffbl_b32 and v_ctz_i32_b32 count from the other end and the IR has no
# operation for that. A bbrev in front of the bclz gets there, and with
# the same -1 fixup on top it is five steps, which fits now.
# s_ff1_i32_b32 and s_ctz_i32_b32 are the same five. s_ff1_i32_b64 was
# said not to fit, because its source is a pair and its answer is one
# register and the fixup would have to change type halfway through the
# rule. Changing type halfway is what :ty is for, so it does fit: the
# whole search runs at u64 and the last step is a mov at u32, which
# truncates the all-ones the fixup makes into the -1 the document asks
# for. Six steps, the last one the width change.
#
# v_cmp_class asks which of ten a float is, against a ten-bit mask in the
# second operand, and it is fclass. Nothing already here reaches it: two
# of the ten are the num and nan compare modes and the other eight are
# not comparisons at all, since no compare tells a subnormal from a
# normal or one nought from the other, and the mask being an operand
# makes the test a lookup rather than a branch. The bit order in
# spec/ir/ops.spec is this document's, which is also the order 754 lists
# the classes in. The f16 forms need no sigil either way: the source is
# read at f16 and the destination is a mask register.
#
# v_cvt_* and v_mad_u64_u32 were never questions a document could answer,
# and only one of them wanted the language to grow. The converts did.
# D0.f64 = i32_to_f64(S0.i32) and the rest of the MI300 entries are two
# types where a rule had one, and :ty is the answer.
#
# The f16 forms said the destination was half a register and nothing said
# what happened to the other half. Something does. RDNA2, RDNA4 and CDNA3
# each write it out for the sixteen-bit VOP3 opcodes that carry OPSEL,
# in the same sentence three times: OPSEL[3] clear puts the result in the
# 16 LSBs of the destination VGPR and the high 16 bits are preserved. The
# e32 forms are that sentence with OPSEL nought, which is the only value
# they can encode.
#
# So preserved it is, and %vdst.lo16 is the rule saying so. It is the
# same question %f.lo and %f.hi ask about a source, asked about a
# destination, and it costs the rule nothing: the merge is three
# operations the front end emits after the step, an and against the low
# sixteen bits of the result, an and against the top half of the old
# register, and an or. Reading sixteen bits of a wider register needs no
# sigil, since a step at a sixteen-bit type already means the low
# sixteen.
#
# What that opens is the whole sixteen-bit vocabulary at once, since the
# IR has had f16 and i16 and u16 and the arithmetic over them since the
# day the type list was written, and the only thing missing was a rule
# that could name half a register. Add, subtract, multiply, the fused
# multiply accumulate, the four roundings, square root, reciprocal, log,
# exponent, the mantissa and exponent of a frexp, the four converts each
# way, the shifts, the bitwise four, minimum, maximum, med3 and the
# multiply-adds. The sines and the fract stay out for the reasons their
# f32 forms do.
#
# %f.hi16 is the same question on the reading side, and it is the whole of
# what VOP3P wanted. A packed operation writes all thirty-two bits, so
# there is nothing to preserve and no sigil needed on the destination:
# the rule works both halves into the two temporaries and shifts them
# together, six steps. A source's high half is one shift, which the front
# end emits where it resolves the operand.
#
# Both halves are read before either is written, which the temporaries
# give for nothing, and it matters here because a packed instruction may
# name its own destination as a source.
#
# The three-source packed forms stay refused, and the reason is the rule
# language rather than the operation. { OPSEL_HI[i], OPSEL[i] } says
# which half each source contributes, OPSEL_HI is split across two fields
# with the third source's bit sitting on its own, and a rule tests one
# field. Matching the pair while leaving the third source unchecked would
# cover more than what was checked, which is the thing this file exists to
# avoid. So v_pk_fma_f16, v_pk_mad_i16, v_pk_mad_u16 and v_pk_fma_f32
# fall to the packhalf under them.
#
# What the documents never say is how f32_to_i32 rounds. They give
# V_CVT_RPI and V_CVT_FLR as round to nearest and round down and note
# that both ignore the default rounding mode, which reads as though the
# plain form follows it, and the kernel descriptor asks for nearest even.
# That cannot be what the hardware does. cl_f2i_f32 in the corpus is
# int t = (int)a[i], which C says truncates, and ROCm's clang built it
# into a bare v_cvt_i32_f32_e32 with no trunc in front and nothing
# touching the mode around it. So the plain converts truncate. That is
# the compiler's testimony rather than a line anyone can quote, and it is
# the weakest thing in this file. Out of range saturating and a NaN
# giving zero all three documents do say, and the IR already promises
# both.
#
# v_mad_u64_u32 needed nothing new after all.
# { D1.u1, D0.u64 } = 65'B(65'U(S0.u32) * 65'U(S1.u32) + 65'U(S2.u64))
# looks like three widths in one rule, but %f.lo already reads a 32-bit
# field at a 64-bit type, the product of two u32 cannot overflow a u64,
# and the only carry the 65th bit can hold is the one the add makes. So
# it is a multiply, an add, the sum below the addend, and a move, four
# steps at u64. Nobody had tried it.
#
# s_xor into EXEC is the else half of a branch, the same claim
# s_andn2_saveexec makes and reached by the other spelling. LLVM writes
# the if as s_and_saveexec into a scalar and the else as s_xor of EXEC
# against that scalar, and EXEC is inside the saved mask by then, so the
# xor is the saved mask without the current one. That is elseexec, the
# operand goes unread, and the mask comes off the stack, so a guest that
# never pushed refuses with badexec. Wave32 spells it b32 and wave64
# spells it b64.
#
# The scalar float ALU arrives at gfx1150 and the pseudocode is the same
# as the vector one line for line, so add, subtract, multiply, the fused
# multiply accumulate onto the destination, the four roundings and the
# fourteen compares are one step, and the four 32-bit converts are the
# two :ty steps the vector converts already take. Both
# minimum families stay out for the reason v_minimum_f32 does, and the
# f16 forms for the reason the f16 converts do, that nothing says what
# the other half of the register holds. s_fmaak_f32 and s_fmamk_f32 carry a
# literal the opcode asks for rather than a source, which is the same
# word v_madmk_f32 refuses over.
#
# s_cbranch_execz lowered at type none, which left its bnot unnarrowed,
# so the complement of a set mask came out as every bit and the branch
# was always taken. It is pred.

# VOPD puts two VALU operations in one instruction, so one word carries
# two mnemonics and the table has to name the pair. opx and opy sit next
# to each other at 25:17, which makes the pair a single nine-bit opcode
# and costs the decoder nothing at all. The halves are written X__Y.
#
# The field names are not symmetric and the reason is length. A VOPD
# source can be the 255 that means a literal in a further word, and the
# only thing counting that word is a field called src0, src1 or src2. So
# the Y half's first source is src1 rather than a name of its own, and a
# literal in either half is still one word for both. vsrc1y and vdsty are
# VGPR-only and cannot be a literal, so they get names that read.
#
# vdsty holds bits 7:1 and its low bit is the complement of vdst's, which
# llvm-mc confirms in both directions: v2 :: v5 and v3 :: v4 encode the
# same vdsty field of 2. The two destinations are therefore never the
# same register.
#
# The halves issue together, so both read before either writes. Each rule
# puts its answer in a scratch value and writes the pair afterwards, four
# steps rather than two, which is right whether or not the Y half names
# the X half's destination.
#
# v_dual_fmaak_f32 and v_dual_fmamk_f32 carry a literal the opcode asks
# for rather than a source, which is a third word the format's one width
# cannot describe. Every pair holding either of them is left out of the
# table, so they stop at the decode rather than lower at the wrong
# length. The pairs holding v_dual_max_f32, v_dual_min_f32,
# v_dual_mul_dx9_zero_f32 or v_dual_dot2acc_f32_f16 decode and then find
# no rule, for the same reason the single forms find none.
#
# The K forms of fma carry a literal the opcode asks for rather than a
# source, so they are 64 bits whatever their operands say and extra() has
# nothing to count. They get a format of their own, sitting in front of
# VOP2 with the same match, so the opcodes it does not claim fall through
# to the plain form. Before this they decoded one word short and the
# literal was walked as though it were the next instruction, which is how
# 0xcf800000 came to be the second most refused word in the corpus.
#
# The mad forms beside them keep refusing, and now they do it by name. A
# multiply and then an add is a multiply-add that rounds twice and the IR
# has had it all along, so the hole is not a missing operation: it is that
# nothing on this desk says whether gfx9's V_MAD_F32 rounds once or twice.
# Both documents write fmamk and fmaak as fma() and say so in the prose,
# and V_MAD_F32 is gone by CDNA3 and by RDNA2, which is the reason there
# is no pseudocode left to read. Guessing costs an ulp in whichever
# direction is wrong, so madround.
#
# The same shape of refusal now covers three more families that were
# falling to a bare norule. numprop is v_minimum_f32 and its relatives,
# IEEE minimum() with the NaN propagating and minus nought below plus
# nought, which is neither fmin nor fminnum. turnarg is v_sin_f32, whose
# operand is a turn where fsin takes radians; the argument needs
# multiplying by 2 pi and a rule cannot write a float constant, and the
# reduction has to happen before the multiply or the error at the far end
# of the documented range is four orders worse than the hardware's.
# divhelp is v_div_fixup_f16 and v_trig_preop, which read an exponent as
# an integer or walk a ladder of special cases. v_div_scale, v_div_fmas
# and v_div_fixup at the other two widths have no rule either, as they
# are built by hand in src/fe/gcn/lt_glow.c.
#
# ABS and NEG reach the operand now. RDNA4 spells the order out, abs
# applied before neg, and says both are float inputs only and undefined
# for anything else; RDNA2 and MI300 say the same in fewer words. So a
# rule applies them wherever the step's own type is a float and nowhere
# else, and a bit set on a source no step reads at a float type is still
# nomod. That last check is the whole point, since dropping a modifier
# quietly is the failure worth guarding against rather than refusing one.
# OMOD, CLAMP and OPSEL keep refusing outright.
#
# A global atomic returns the value it found only when the encoding asks
# for it. Up to gfx1151 that is GLC, and from gfx1200 it is TH[0], which
# RDNA4 splits out for read-modify-write ops as a returning bit beside
# the non-temporal and cascade bits. llvm-mc agrees: TH_ATOMIC_RETURN
# sets bit 52 and nothing else. So aret is a mod like exec and nocout,
# and the rule without it throws the old value into a scratch value
# rather than into whatever register vdst holds, which when nothing
# returns is nought.
#
# There is no atomic subtract in the vocabulary and there need not be.
# Negating the operand and adding gives the same word at every width, and
# the same value out of memory. global_atomic_inc and dec are not an
# increment and a decrement, though. They wrap against the source
# operand, so they keep refusing.
#
# s_trap refuses by name rather than lowering to trap, and the reason is
# not that the IR is short of a word. S_TRAP jumps to the address in TBA
# with a four-bit identifier the ISA hands to whoever installed the
# handler, and with STATUS.TRAP_EN clear the hardware makes it a NOP. Stop,
# stop for a debugger, and carry on are all the same encoding, and the
# image being translated says which one of them nowhere.
#
# The IR's own trap does lower, and not to s_trap for the reason above. It
# is given a word of its own in the kernarg segment, after the global data
# pointer and before the hidden block, and a wave that reaches a trap puts
# the line it stopped on there, makes the write visible, and ends. The host
# reads the word once the launch has drained and says astop with that line.
# A stop is a thing the caller is told about, which is what s_trap on its
# own could not promise.
#
# v_readfirstlane_b32 lowers now that there is a word for the lowest lane
# that is on. It is the other half of the uniform spill this host emits,
# the half readlane could not stand in for, so a kernel this back end wrote
# with a uniform value spilled can be read back in and checked against the
# original. Its destination is a scalar register in the vdst field, which
# is what %vdst.s is for, the same as readlane.
#
# DPP and SDWA are operand modifiers, so the rules are the plain ones.
#
# Neither is an instruction. A DPP or SDWA dword rides on an ordinary VALU
# opcode and says where its sources come from, so v_add_f32_dpp is
# v_add_f32_e32 with src0 read out of another lane, and the rule below is
# the e32 rule with %vsrc0 in place of %src0. The permutation and the
# sub-dword select are applied where abs and neg already are, in the front
# end, because both are fields and a rule has no way to name a number it
# read out of one. Writing them as rules would need one rule per control
# code, which is two hundred and fifty-six for quad_perm alone and sixteen
# million for DPP8.
#
# The lane comes from lperm, over the permutations spec/ir/lperm.spec
# declares and the code ranges spec/gcn/opmod.spec maps onto them. The
# sub-dword read is a shift and a mask, which the IR has had from the
# start, so SDWA asks for no word: what it asked for was the offset, and
# that arrives as data rather than as a rule.
#
# What refuses, and why each one is not a lowering that would be wrong.
#
# dppbnd. Bound control off means a lane whose source is out of range does
# not write its destination at all, rather than reading zero. On a move
# that is the same as taking the old destination as the source, which is
# what the third operand of lperm is for, so v_mov_b32_dpp lowers with
# bound control either way. On anything else the old destination is not
# the answer, it is the answer's starting point, and there is no way to
# say a definition that some lanes skip.
#
# dppmask. The row and bank masks disable the destination write for whole
# groups of lanes, which is a narrowing of EXEC around one instruction and
# not a property of the source. llvm-mc writes 0xf and 0xf on everything
# in the corpus here.
#
# dppfetch. Fetch-inactive reads a lane the exec mask has turned off,
# which holds nothing this launch wrote. rdna4-isa 7.9.1 tabulates it
# against bound control and it is a fourth behaviour rather than a
# variation on the other three.
#
# noreg and nomod. SDWA can name an SGPR in either source and can carry
# clamp, omod, negate and absolute value in the same bytes as the select.
# The register file is the wrong one and the modifiers are ones no rule
# consumes, so both refuse the way they already do elsewhere.
#
# The 64-bit forms have no rules here. cdna3-isa 13.3.9 says the only
# legal DPP on 64-bit data is the row family and rdna4-isa 7.9 says no
# 64-bit opcode takes DPP at all, and a permutation of a register pair is
# not one permutation. So they fall to the refusals below rather than
# lowering to something that permutes half a value.

# refuse @format names an encoding rather than a mnemonic, and says that
# nothing in it lowers. Four families arrived at once where the reason is a
# property of the encoding and not of the instruction: every MFMA is a
# matrix product, every DPP reads a lane the rule language cannot name,
# every SDWA reads part of a register. Written per mnemonic that is three
# hundred lines saying the same thing, and a format-scoped refusal is one
# line that stays right when the next target adds forty more opcodes. A
# lower earlier in the file still wins, so the packed adds below are reached
# and the rest of VOP3P falls through to the refusal under them.
#
# MFMA no longer falls to it whole. D = A*B + C where all four are held
# across the wave, so lane n's result reads registers belonging to every
# other lane, and A, B, C and D are between one and thirty-two
# consecutive registers each. That was argued here as three missing
# things and it is one. matmul is in the lane class beside ballot and the
# reductions, which is the class of operations that already read the
# whole wave, and its shape rides in the immediate, so the register count
# is a function of the shape and no operand ever has to name a range.
# spec/ir/matrix.spec says where each element sits.
#
# The register the rule names is the first of the run. A is a lane's
# whole slice at 32 or 64 bits and so is B, and the accumulator is one
# matmul a register, sixteen of them at 32x32. The front end reads the
# count out of the shape rather than the rule, which is what makes a new
# shape a spec row instead of a lowering.
#
# Sixteen mnemonics of the seventy-three lower and the other fifty-seven
# fall to the nomatrix under them, for reasons worth keeping apart even
# though the code is one. The multi-block forms, which is every 4x4 and
# everything llvm spells _2b_, _4b_ or _16b_, put several independent
# products in one instruction and give a lane elements of more than one
# of them. SMFMAC reads a sparsity index out of a fourth operand and
# there is no shape for half a matrix. The f64 forms accumulate two
# registers an element. The xf32 ones multiply at a precision narrower
# than f32, so computing them as f32 would be more accurate than the
# silicon and quietly disagree with it. fp8 and bf8 want two 8-bit float
# formats the IR has no type for.
#
# What does get its own name is refused per instruction. CBSZ, ABID and
# BLGP broadcast or swizzle a block into the others, which is matmod.
# ACC_CD and the two ACC bits put an operand in the accumulation register
# file, and this front end has no name for one, so those are noreg the
# same way v_accvgpr_read_b32 already is. A shape wanting a wave the
# block does not have is matwave.
#
# Three of the six WMMA opcodes gfx1100 carries lower now, one rule a wave
# width, because the fragment layout differs between the two and a shape
# declares its wave. A lane's slice of A is v[0:3] or v[0:7] there, which is
# a run of two or four values and no longer too wide for a value; the rule
# names the first and the length comes out of the shape. A block whose wave
# the kernel descriptor does not say refuses at matwave rather than picking
# one. The other three keep their own refusals: the two that accumulate at
# sixteen bits are matacc, the four-bit one is mattype, and what gfx1200
# adds on top of the six is untouched and still falls to the refusal under
# them.
#
# And matexec. cdna3-isa 7.1.2 says a matrix instruction ignores the exec
# mask and forces it to one for every thread, which is the opposite of
# every other VALU instruction in the document and the one thing the exec
# stack cannot express. A matmul reached with a narrowing live on the stack
# therefore refuses, and the front end lowers such a kernel again with EXEC
# as a value, which it can put aside for the one instruction.

isa     gcn
format  lower
source  llvm-mc

lower s_nop                 none -> nop
lower s_endpgm              none -> exit
lower s_waitcnt             none -> fence
lower s_barrier             none -> bar
refuse s_trap                    notrap
lower s_branch              none -> br %simm

lower  s_sendmsg            none when simm = 3      in gfx1100.. -> nop
refuse s_sendmsg            fieldval

lower  s_barrier_signal     none when ssrc0 = 193   in gfx1200.. -> nop
lower  s_barrier_wait       none when simm = 0xFFFF in gfx1200.. -> bar
refuse s_barrier_signal     fieldval
refuse s_barrier_wait       fieldval
refuse s_barrier_signal_isfirst noname

lower s_mov_b32             b32  -> mov  %sdst, %ssrc0
lower s_mul_i32             u32  -> imul %sdst, %ssrc0, %ssrc1
lower s_load_dwordx2        b64  -> load %sdata, %base, %off
lower s_load_b64            b64  -> load %sdata, %base, %off

# A save that nothing restores is valid guest code. LLVM keeps the save
# and then ends the kernel, so the push these rules make is left open.
# The front end closes every push still open with a popexec after the last
# instruction, which keeps them paired inside the block and changes no
# answer, since a lane that reaches the end is finishing.

lower s_and_saveexec_b64    b64  -> mov %sdst, %m ; pushexec ; andexec %ssrc0.lo ; cmp %scc, %m, 0 @ne
lower s_andn2_saveexec_b64  b64  -> mov %sdst, %m ; elseexec ; cmp %scc, %m, 0 @ne
lower s_and_not1_saveexec_b64 b64 -> mov %sdst, %m ; elseexec ; cmp %scc, %m, 0 @ne
lower s_or_b64              b64  mod exec -> popexec ; cmp %scc, %m, 0 @ne
lower s_and_b64             b64  mod exec -> andexec %ssrc1.lo ; cmp %scc, %m, 0 @ne

# s_andn2_b64 exec, exec, S1 is EXEC & ~S1, a narrowing from data, so it is
# safe the way the one above is. The complement is of S1 and not of EXEC,
# and the compare that takes it is gated, so a lane that is off stays off
# whatever it last left in S1. ggml's HIP kernels write it on gfx942.

lower s_andn2_b64           b64  mod exec -> cmp %t, %ssrc1.lo, 0 @eq ; andexec %t ; cmp %scc, %m, 0 @ne
lower s_andn2_b32           b32  mod exec -> cmp %t, %ssrc1, 0 @eq ; andexec %t ; cmp %scc, %m, 0 @ne
lower s_and_not1_b64        b64  mod exec -> cmp %t, %ssrc1.lo, 0 @eq ; andexec %t ; cmp %scc, %m, 0 @ne
lower s_and_not1_b32        b32  mod exec -> cmp %t, %ssrc1, 0 @eq ; andexec %t ; cmp %scc, %m, 0 @ne
lower s_mov_b64             b64  mod xall -> allexec
lower s_mov_b64             b64  mod xpop -> popexec
lower s_mov_b64             b64  mod xsave -> allexec ; andexec %ssrc0.lo
refuse s_mov_b64                 mod exec  maskgap
lower s_cbranch_execz       none -> brx %simm
lower s_cbranch_execnz      none -> brc %m, %simm
lower s_cbranch_vccz        pred -> vany %t, %vcc ; bnot %u, %t ; brcu %u, %simm
lower s_cbranch_vccnz       pred -> vany %t, %vcc ; brcu %t, %simm

lower v_mov_b32_e32         b32  -> mov  %vdst, %src0
lower v_mov_b32_e64         b32  -> mov  %vdst, %src0
lower v_add_u32_e32         u32  -> iadd %vdst, %src0, %vsrc1
lower v_add_u32_e64         u32  -> iadd %vdst, %src0, %src1
lower v_add_nc_u32_e32      u32  -> iadd %vdst, %src0, %vsrc1
lower v_add_nc_u32_e64      u32  -> iadd %vdst, %src0, %src1
lower v_add_f32_e32         f32  -> fadd %vdst, %src0, %vsrc1
lower v_add_f32_e64         f32  -> fadd %vdst, %src0, %src1
lower v_mul_lo_u32          u32  -> imul %vdst, %src0, %src1
lower v_mul_u32_u24_e32     u32  -> bshl %t, %src0, 8 ; bshr %t, %t, 8 ; bshl %u, %vsrc1, 8 ; bshr %u, %u, 8 ; imul %vdst, %t, %u
lower v_mul_u32_u24_e64     u32  -> bshl %t, %src0, 8 ; bshr %t, %t, 8 ; bshl %u, %src1, 8 ; bshr %u, %u, 8 ; imul %vdst, %t, %u

lower global_load_dword     b32  -> load  %vdst, %base, %off
lower global_load_b32       b32  -> load  %vdst, %base, %off
lower global_store_dword    b32  -> store %base, %off, %vdata
lower global_store_b32      b32  -> store %base, %off, %vdata

lower scratch_load_dword    b32  -> lload  %vdst, %base, %off
lower scratch_load_b32      b32  -> lload  %vdst, %base, %off
lower scratch_store_dword   b32  -> lstore %base, %off, %vdata
lower scratch_store_b32     b32  -> lstore %base, %off, %vdata
lower scratch_load_ubyte    u8   -> lload  %vdst, %base, %off
lower scratch_load_sbyte    i8   -> lload  %vdst, %base, %off
lower scratch_load_ushort   u16  -> lload  %vdst, %base, %off
lower scratch_load_sshort   i16  -> lload  %vdst, %base, %off
lower scratch_load_dwordx2  b64  -> lload  %vdst, %base, %off
lower scratch_load_u8       u8   -> lload  %vdst, %base, %off
lower scratch_load_i8       i8   -> lload  %vdst, %base, %off
lower scratch_load_u16      u16  -> lload  %vdst, %base, %off
lower scratch_load_i16      i16  -> lload  %vdst, %base, %off
lower scratch_load_b64      b64  -> lload  %vdst, %base, %off
lower scratch_store_byte    u8   -> lstore %base, %off, %vdata
lower scratch_store_short   u16  -> lstore %base, %off, %vdata
lower scratch_store_dwordx2 b64  -> lstore %base, %off, %vdata
lower scratch_store_b8      u8   -> lstore %base, %off, %vdata
lower scratch_store_b16     u16  -> lstore %base, %off, %vdata
lower scratch_store_b64     b64  -> lstore %base, %off, %vdata

lower ds_nop                none -> nop
lower ds_bpermute_b32       b32  when offset1 = 0 -> shuffle %vdst, %data0, %base

lower ds_read_b32           b32  -> sload  %vdst, %base, %off
lower ds_load_b32           b32  -> sload  %vdst, %base, %off
lower ds_read_b64           b64  -> sload  %vdst, %base, %off
lower ds_load_b64           b64  -> sload  %vdst, %base, %off
lower ds_read_u8            u8   -> sload  %vdst, %base, %off
lower ds_load_u8            u8   -> sload  %vdst, %base, %off
lower ds_read_i8            i8   -> sload  %vdst, %base, %off
lower ds_load_i8            i8   -> sload  %vdst, %base, %off
lower ds_read_u16           u16  -> sload  %vdst, %base, %off
lower ds_load_u16           u16  -> sload  %vdst, %base, %off
lower ds_read_i16           i16  -> sload  %vdst, %base, %off
lower ds_load_i16           i16  -> sload  %vdst, %base, %off

lower ds_write_b32          b32  -> sstore %base, %off, %data0
lower ds_store_b32          b32  -> sstore %base, %off, %data0
lower ds_write_b64          b64  -> sstore %base, %off, %data0
lower ds_store_b64          b64  -> sstore %base, %off, %data0
lower ds_write_b8           u8   -> sstore %base, %off, %data0
lower ds_store_b8           u8   -> sstore %base, %off, %data0
lower ds_write_b16          u16  -> sstore %base, %off, %data0
lower ds_store_b16          u16  -> sstore %base, %off, %data0

lower ds_read2_b32          b32  -> mov %t, %base :u32 ; sload %vdst, %t, %off0 ; sload %vdst.hi, %t, %off1
lower ds_load_2addr_b32     b32  -> mov %t, %base :u32 ; sload %vdst, %t, %off0 ; sload %vdst.hi, %t, %off1
lower ds_read2_b64          b64  -> mov %t, %base :u32 ; sload %vdst, %t, %off0 ; sload %vdst.hi, %t, %off1
lower ds_load_2addr_b64     b64  -> mov %t, %base :u32 ; sload %vdst, %t, %off0 ; sload %vdst.hi, %t, %off1
lower ds_write2_b32         b32  -> sstore %base, %off0, %data0 ; sstore %base, %off1, %data1
lower ds_store_2addr_b32    b32  -> sstore %base, %off0, %data0 ; sstore %base, %off1, %data1
lower ds_write2_b64         b64  -> sstore %base, %off0, %data0 ; sstore %base, %off1, %data1
lower ds_store_2addr_b64    b64  -> sstore %base, %off0, %data0 ; sstore %base, %off1, %data1

lower ds_read2st64_b32      b32  -> mov %t, %base :u32 ; imul %u, %off0, 64 ; sload %vdst, %t, %u ; imul %u, %off1, 64 ; sload %vdst.hi, %t, %u
lower ds_load_2addr_stride64_b32 b32 -> mov %t, %base :u32 ; imul %u, %off0, 64 ; sload %vdst, %t, %u ; imul %u, %off1, 64 ; sload %vdst.hi, %t, %u
lower ds_read2st64_b64      b64  -> mov %t, %base :u32 ; imul %u, %off0, 64 ; sload %vdst, %t, %u ; imul %u, %off1, 64 ; sload %vdst.hi, %t, %u
lower ds_load_2addr_stride64_b64 b64 -> mov %t, %base :u32 ; imul %u, %off0, 64 ; sload %vdst, %t, %u ; imul %u, %off1, 64 ; sload %vdst.hi, %t, %u
lower ds_write2st64_b32     b32  -> imul %t, %off0, 64 ; sstore %base, %t, %data0 ; imul %u, %off1, 64 ; sstore %base, %u, %data1
lower ds_store_2addr_stride64_b32 b32 -> imul %t, %off0, 64 ; sstore %base, %t, %data0 ; imul %u, %off1, 64 ; sstore %base, %u, %data1
lower ds_write2st64_b64     b64  -> imul %t, %off0, 64 ; sstore %base, %t, %data0 ; imul %u, %off1, 64 ; sstore %base, %u, %data1
lower ds_store_2addr_stride64_b64 b64 -> imul %t, %off0, 64 ; sstore %base, %t, %data0 ; imul %u, %off1, 64 ; sstore %base, %u, %data1

lower ds_read_b128          b64  -> mov %t, %base :u32 ; sload %vdst, %t, %off ; iadd %u, %off, 8 ; sload %vdst.hi, %t, %u
lower ds_load_b128          b64  -> mov %t, %base :u32 ; sload %vdst, %t, %off ; iadd %u, %off, 8 ; sload %vdst.hi, %t, %u
lower ds_write_b128         b64  -> sstore %base, %off, %data0 ; iadd %t, %off, 8 ; sstore %base, %t, %data0.hi
lower ds_store_b128         b64  -> sstore %base, %off, %data0 ; iadd %t, %off, 8 ; sstore %base, %t, %data0.hi
refuse ds_read_b96          wide128
refuse ds_load_b96          wide128
refuse ds_write_b96         wide128
refuse ds_store_b96         wide128

lower s_load_dword          b32  -> load %sdata, %base, %off
lower s_load_b32            b32  -> load %sdata, %base, %off
lower s_load_dwordx4        b64  -> mov %t, %base ; load %sdata, %t, %off ; iadd %u, %off, 8 ; load %sdata.hi, %t, %u
lower s_load_b128           b64  -> mov %t, %base ; load %sdata, %t, %off ; iadd %u, %off, 8 ; load %sdata.hi, %t, %u
lower s_load_b96            b64  -> mov %t, %base ; load %sdata, %t, %off ; iadd %u, %off, 8 ; load %sdata.hi, %t, %u :b32
lower s_load_dwordx8        b64  -> mov %t, %base ; load %sdata, %t, %off ; iadd %u, %off, 8 ; load %sdata.hi, %t, %u ; iadd %u, %u, 8 ; load %sdata.h2, %t, %u ; iadd %u, %u, 8 ; load %sdata.h3, %t, %u
lower s_load_b256           b64  -> mov %t, %base ; load %sdata, %t, %off ; iadd %u, %off, 8 ; load %sdata.hi, %t, %u ; iadd %u, %u, 8 ; load %sdata.h2, %t, %u ; iadd %u, %u, 8 ; load %sdata.h3, %t, %u
lower s_load_dwordx16       b64  -> mov %t, %base ; load %sdata, %t, %off ; iadd %u, %off, 8 ; load %sdata.hi, %t, %u ; iadd %u, %u, 8 ; load %sdata.h2, %t, %u ; iadd %u, %u, 8 ; load %sdata.h3, %t, %u ; iadd %u, %u, 8 ; load %sdata.h4, %t, %u ; iadd %u, %u, 8 ; load %sdata.h5, %t, %u ; iadd %u, %u, 8 ; load %sdata.h6, %t, %u ; iadd %u, %u, 8 ; load %sdata.h7, %t, %u
lower s_load_b512           b64  -> mov %t, %base ; load %sdata, %t, %off ; iadd %u, %off, 8 ; load %sdata.hi, %t, %u ; iadd %u, %u, 8 ; load %sdata.h2, %t, %u ; iadd %u, %u, 8 ; load %sdata.h3, %t, %u ; iadd %u, %u, 8 ; load %sdata.h4, %t, %u ; iadd %u, %u, 8 ; load %sdata.h5, %t, %u ; iadd %u, %u, 8 ; load %sdata.h6, %t, %u ; iadd %u, %u, 8 ; load %sdata.h7, %t, %u

# v_alignbit_b32 and v_alignbyte_b32 shift a 64-bit value whose high dword
# is src0 and low dword is src1 right by src2 bits or bytes, and keep the low
# dword. The high half goes left by one and then by 31 less the count, so a
# count of nought never asks for a shift of 32. MI300 12.11 numbers 462 and 463.

lower v_alignbit_b32        b32  -> band %t, %src2, 31 ; bshr %u, %src1, %t ; bxor %t, %t, 31 ; bshl %vdst, %src0, 1 ; bshl %vdst, %vdst, %t ; bor %vdst, %vdst, %u
lower v_alignbyte_b32       b32  -> band %t, %src2, 3 ; bshl %t, %t, 3 ; bshr %u, %src1, %t ; bxor %t, %t, 31 ; bshl %vdst, %src0, 1 ; bshl %vdst, %vdst, %t ; bor %vdst, %vdst, %u

lower v_ashrrev_i32_e32     i32  -> bsar %vdst, %vsrc1, %src0
lower v_ashrrev_i32_e64     i32  -> bsar %vdst, %src1, %src0
lower v_lshrrev_b32_e32     b32  -> bshr %vdst, %vsrc1, %src0
lower v_lshrrev_b32_e64     b32  -> bshr %vdst, %src1, %src0
lower v_lshlrev_b32_e32     b32  -> bshl %vdst, %vsrc1, %src0
lower v_lshlrev_b32_e64     b32  -> bshl %vdst, %src1, %src0
lower v_lshlrev_b64         b64  -> bshl %vdst, %src1, %src0.lo
lower v_lshlrev_b64_e32     b64  -> bshl %vdst, %vsrc1, %src0.lo
lower v_lshrrev_b64         b64  -> bshr %vdst, %src1, %src0.lo
lower v_ashrrev_i64         i64  -> bsar %vdst, %src1, %src0.lo
lower v_lshl_add_u32        u32  -> bshl %t, %src0, %src1 ; iadd %vdst, %t, %src2
lower v_lshl_add_u64        u64  mod cnt4 -> bshl %t, %src0, %src1.lo ; iadd %vdst, %t, %src2
lower v_lshl_or_b32         b32  -> bshl %t, %src0, %src1 ; bor  %vdst, %t, %src2
lower v_and_or_b32          b32  -> band %t, %src0, %src1 ; bor  %vdst, %t, %src2
lower v_add3_u32            u32  -> iadd %t, %src0, %src1 ; iadd %vdst, %t, %src2

lower v_cmp_lt_i32_e32     i32   -> cmp %vcc, %src0, %vsrc1 @lt
lower v_cmp_eq_i32_e32     i32   -> cmp %vcc, %src0, %vsrc1 @eq
lower v_cmp_le_i32_e32     i32   -> cmp %vcc, %src0, %vsrc1 @le
lower v_cmp_gt_i32_e32     i32   -> cmp %vcc, %src0, %vsrc1 @gt
lower v_cmp_ne_i32_e32     i32   -> cmp %vcc, %src0, %vsrc1 @ne
lower v_cmp_ge_i32_e32     i32   -> cmp %vcc, %src0, %vsrc1 @ge

lower v_cmp_lt_u32_e32     u32   -> cmp %vcc, %src0, %vsrc1 @lt
lower v_cmp_eq_u32_e32     u32   -> cmp %vcc, %src0, %vsrc1 @eq
lower v_cmp_le_u32_e32     u32   -> cmp %vcc, %src0, %vsrc1 @le
lower v_cmp_gt_u32_e32     u32   -> cmp %vcc, %src0, %vsrc1 @gt
lower v_cmp_ne_u32_e32     u32   -> cmp %vcc, %src0, %vsrc1 @ne
lower v_cmp_ge_u32_e32     u32   -> cmp %vcc, %src0, %vsrc1 @ge

lower v_cmp_lt_i64_e32     i64   -> cmp %vcc, %src0, %vsrc1 @lt
lower v_cmp_eq_i64_e32     i64   -> cmp %vcc, %src0, %vsrc1 @eq
lower v_cmp_le_i64_e32     i64   -> cmp %vcc, %src0, %vsrc1 @le
lower v_cmp_gt_i64_e32     i64   -> cmp %vcc, %src0, %vsrc1 @gt
lower v_cmp_ne_i64_e32     i64   -> cmp %vcc, %src0, %vsrc1 @ne
lower v_cmp_ge_i64_e32     i64   -> cmp %vcc, %src0, %vsrc1 @ge

lower v_cmp_lt_u64_e32     u64   -> cmp %vcc, %src0, %vsrc1 @lt
lower v_cmp_eq_u64_e32     u64   -> cmp %vcc, %src0, %vsrc1 @eq
lower v_cmp_le_u64_e32     u64   -> cmp %vcc, %src0, %vsrc1 @le
lower v_cmp_gt_u64_e32     u64   -> cmp %vcc, %src0, %vsrc1 @gt
lower v_cmp_ne_u64_e32     u64   -> cmp %vcc, %src0, %vsrc1 @ne
lower v_cmp_ge_u64_e32     u64   -> cmp %vcc, %src0, %vsrc1 @ge

lower v_cndmask_b32_e32     b32  -> sel %vdst, %vsrc1, %src0, %vcc
lower v_cndmask_b32_e64     b32  -> sel %vdst, %src1, %src0, %src2

lower v_readlane_b32        b32  -> readlane %vdst.s, %src0, %src1
lower v_readfirstlane_b32   b32  -> readfrst %vdst.s, %src0
lower v_mbcnt_lo_u32_b32    u32  mod xsrc -> sreg %t @lane ; bshl %t, 1, %t :u64 ; isub %t, %t, 1 :u64 ; band %t, %t, %xm :u64 ; bpopc %t, %t ; iadd %vdst, %t, %src1
lower v_mbcnt_hi_u32_b32    u32  mod xsrc -> sreg %t @lane ; bshl %t, 1, %t :u64 ; isub %t, %t, 1 :u64 ; band %t, %t, %xm :u64 ; bshr %t, %t, 32 :u64 ; bpopc %t, %t ; iadd %vdst, %t, %src1
lower v_mbcnt_lo_u32_b32    u32  mod xvcc -> ballot %u, %vcc :b64 ; sreg %t @lane ; bshl %t, 1, %t :u64 ; isub %t, %t, 1 :u64 ; band %t, %t, %u :u64 ; bpopc %t, %t ; iadd %vdst, %t, %src1
lower v_mbcnt_hi_u32_b32    u32  mod xvcc -> ballot %u, %vcc :b64 ; sreg %t @lane ; bshl %t, 1, %t :u64 ; isub %t, %t, 1 :u64 ; band %t, %t, %u :u64 ; bshr %t, %t, 32 :u64 ; bpopc %t, %t ; iadd %vdst, %t, %src1
lower v_mbcnt_lo_u32_b32    u32  mod xbit -> sreg %t @lane ; bshl %t, 1, %t :u64 ; isub %t, %t, 1 :u64 ; band %t, %t, %src0 ; bpopc %t, %t ; iadd %vdst, %t, %src1
lower v_mbcnt_hi_u32_b32    u32  mod xbit -> sreg %t @lane ; bshl %t, 1, %t :u64 ; isub %t, %t, 1 :u64 ; bshr %t, %t, 32 :u64 ; band %t, %t, %src0 ; bpopc %t, %t ; iadd %vdst, %t, %src1
refuse v_mbcnt_lo_u32_b32   maskgap
refuse v_mbcnt_hi_u32_b32   maskgap

lower s_and_saveexec_b32    b32  -> mov %sdst, %m ; pushexec ; andexec %ssrc0 ; cmp %scc, %m, 0 @ne
lower s_andn2_saveexec_b32  b32  -> mov %sdst, %m ; elseexec ; cmp %scc, %m, 0 @ne
lower s_and_not1_saveexec_b32 b32 -> mov %sdst, %m ; elseexec ; cmp %scc, %m, 0 @ne
lower s_or_b32              b32  mod exec -> popexec ; cmp %scc, %m, 0 @ne
lower s_and_b32             b32  mod exec -> andexec %ssrc1 ; cmp %scc, %m, 0 @ne
lower s_xor_b32             b32  mod exec -> elseexec ; cmp %scc, %m, 0 @ne
lower s_xor_b64             b64  mod exec -> elseexec ; cmp %scc, %m, 0 @ne
lower s_mov_b32             b32  mod xall -> allexec
lower s_mov_b32             b32  mod xpop -> popexec
lower s_mov_b32             b32  mod xsave -> allexec ; andexec %ssrc0
refuse s_mov_b32                 mod exec  maskgap
lower s_mov_b64             b64  -> mov  %sdst, %ssrc0
lower s_and_b32             b32  -> band %sdst, %ssrc0, %ssrc1 ; cmp %scc, %sdst, 0 @ne
lower s_or_b32              b32  -> bor  %sdst, %ssrc0, %ssrc1 ; cmp %scc, %sdst, 0 @ne
lower s_xor_b32             b32  -> bxor %sdst, %ssrc0, %ssrc1 ; cmp %scc, %sdst, 0 @ne
lower s_and_b64             b64  -> band %sdst, %ssrc0, %ssrc1 ; cmp %scc, %sdst, 0 @ne
lower s_or_b64              b64  -> bor  %sdst, %ssrc0, %ssrc1 ; cmp %scc, %sdst, 0 @ne
lower s_xor_b64             b64  -> bxor %sdst, %ssrc0, %ssrc1 ; cmp %scc, %sdst, 0 @ne

lower s_delay_alu           none -> nop
lower s_clause              none -> nop
lower s_waitcnt_depctr      none -> nop
lower s_wait_alu            none -> nop
lower s_singleuse_vdst      none -> nop
lower s_wait_idle           none -> fence
lower s_waitcnt_vscnt       none -> fence
lower s_waitcnt_vmcnt       none -> fence
lower s_waitcnt_expcnt      none -> fence
lower s_waitcnt_lgkmcnt     none -> fence
lower s_wait_kmcnt          none -> fence
lower s_wait_loadcnt        none -> fence
lower s_wait_storecnt       none -> fence
lower s_wait_dscnt          none -> fence
lower s_wait_expcnt         none -> fence
lower s_wait_samplecnt      none -> fence
lower s_wait_bvhcnt         none -> fence
lower s_wait_loadcnt_dscnt  none -> fence
lower s_wait_storecnt_dscnt none -> fence
lower buffer_wbinvl1        none -> fence
lower buffer_wbinvl1_vol    none -> fence
lower buffer_wbl2           none -> fence
lower buffer_inv            none -> fence
lower buffer_invl2          none -> fence
lower buffer_gl0_inv        none -> fence
lower buffer_gl1_inv        none -> fence

lower global_load_ubyte     u8   -> load  %vdst, %base, %off
lower global_load_sbyte     i8   -> load  %vdst, %base, %off
lower global_load_ushort    u16  -> load  %vdst, %base, %off
lower global_load_sshort    i16  -> load  %vdst, %base, %off
lower global_store_byte     u8   -> store %base, %off, %vdata
lower global_store_short    u16  -> store %base, %off, %vdata
lower global_load_u8        u8   -> load  %vdst, %base, %off
lower global_load_i8        i8   -> load  %vdst, %base, %off
lower global_load_u16       u16  -> load  %vdst, %base, %off
lower global_load_i16       i16  -> load  %vdst, %base, %off
lower global_store_b8       u8   -> store %base, %off, %vdata
lower global_store_b16      u16  -> store %base, %off, %vdata
lower global_load_dwordx2   b64  -> load  %vdst, %base, %off
lower global_load_b64       b64  -> load  %vdst, %base, %off
lower global_store_dwordx2  b64  -> store %base, %off, %vdata
lower global_store_b64      b64  -> store %base, %off, %vdata
lower global_load_dwordx4   b64  -> load  %vdst, %base, %off ; iadd %t, %off, 8 ; load %vdst.hi, %base, %t
lower global_load_b128      b64  -> load  %vdst, %base, %off ; iadd %t, %off, 8 ; load %vdst.hi, %base, %t
lower global_store_dwordx4  b64  -> store %base, %off, %vdata ; iadd %t, %off, 8 ; store %base, %t, %vdata.hi
lower global_store_b128     b64  -> store %base, %off, %vdata ; iadd %t, %off, 8 ; store %base, %t, %vdata.hi

lower flat_load_ubyte       u8   -> load  %vdst, %base, %off
lower flat_load_sbyte       i8   -> load  %vdst, %base, %off
lower flat_load_ushort      u16  -> load  %vdst, %base, %off
lower flat_load_sshort      i16  -> load  %vdst, %base, %off
lower flat_load_dword       b32  -> load  %vdst, %base, %off
lower flat_load_dwordx2     b64  -> load  %vdst, %base, %off
lower flat_store_byte       u8   -> store %base, %off, %vdata
lower flat_store_short      u16  -> store %base, %off, %vdata
lower flat_store_dword      b32  -> store %base, %off, %vdata
lower flat_store_dwordx2    b64  -> store %base, %off, %vdata
lower flat_load_u8          u8   -> load  %vdst, %base, %off
lower flat_load_i8          i8   -> load  %vdst, %base, %off
lower flat_load_u16         u16  -> load  %vdst, %base, %off
lower flat_load_i16         i16  -> load  %vdst, %base, %off
lower flat_load_b32         b32  -> load  %vdst, %base, %off
lower flat_load_b64         b64  -> load  %vdst, %base, %off
lower flat_store_b8         u8   -> store %base, %off, %vdata
lower flat_store_b16        u16  -> store %base, %off, %vdata
lower flat_store_b32        b32  -> store %base, %off, %vdata
lower flat_store_b64        b64  -> store %base, %off, %vdata
lower flat_load_dwordx4     b64  -> load  %vdst, %base, %off ; iadd %t, %off, 8 ; load %vdst.hi, %base, %t
lower flat_load_b128        b64  -> load  %vdst, %base, %off ; iadd %t, %off, 8 ; load %vdst.hi, %base, %t
lower flat_store_dwordx4    b64  -> store %base, %off, %vdata ; iadd %t, %off, 8 ; store %base, %t, %vdata.hi
lower flat_store_b128       b64  -> store %base, %off, %vdata ; iadd %t, %off, 8 ; store %base, %t, %vdata.hi

lower v_add_co_u32           u32  -> iadd %t, %src0, %src1  ; cmp %sdst, %t, %src0 @lt ; mov %vdst, %t
lower v_add_co_u32_e64       u32  -> iadd %t, %src0, %src1  ; cmp %sdst, %t, %src0 @lt ; mov %vdst, %t
lower v_add_co_u32_e32       u32  -> iadd %t, %src0, %vsrc1 ; cmp %vcc,  %t, %src0 @lt ; mov %vdst, %t
lower v_sub_co_u32           u32  -> isub %t, %src0, %src1  ; cmp %sdst, %src0, %src1  @lt ; mov %vdst, %t
lower v_sub_co_u32_e64       u32  -> isub %t, %src0, %src1  ; cmp %sdst, %src0, %src1  @lt ; mov %vdst, %t
lower v_sub_co_u32_e32       u32  -> isub %t, %src0, %vsrc1 ; cmp %vcc,  %src0, %vsrc1 @lt ; mov %vdst, %t
lower v_subrev_co_u32        u32  -> isub %t, %src1, %src0  ; cmp %sdst, %src1, %src0  @lt ; mov %vdst, %t
lower v_subrev_co_u32_e64    u32  -> isub %t, %src1, %src0  ; cmp %sdst, %src1, %src0  @lt ; mov %vdst, %t
lower v_subrev_co_u32_e32    u32  -> isub %t, %vsrc1, %src0 ; cmp %vcc,  %vsrc1, %src0 @lt ; mov %vdst, %t

lower v_add_co_ci_u32_e64    u32  mod nocout -> sel %u, 1, 0, %src2 ; iadd %t, %src0, %src1 ; iadd %vdst, %t, %u
lower v_addc_co_u32_e64      u32  mod nocout -> sel %u, 1, 0, %src2 ; iadd %t, %src0, %src1 ; iadd %vdst, %t, %u
lower v_sub_co_ci_u32_e64    u32  mod nocout -> sel %u, 1, 0, %src2 ; isub %t, %src0, %src1 ; isub %vdst, %t, %u
lower v_subb_co_u32_e64      u32  mod nocout -> sel %u, 1, 0, %src2 ; isub %t, %src0, %src1 ; isub %vdst, %t, %u
lower v_subrev_co_ci_u32_e64 u32  mod nocout -> sel %u, 1, 0, %src2 ; isub %t, %src1, %src0 ; isub %vdst, %t, %u
lower v_subbrev_co_u32_e64   u32  mod nocout -> sel %u, 1, 0, %src2 ; isub %t, %src1, %src0 ; isub %vdst, %t, %u

lower v_sub_nc_u32_e32      u32  -> isub %vdst, %src0, %vsrc1
lower v_sub_nc_u32_e64      u32  -> isub %vdst, %src0, %src1
lower v_sub_u32_e32         u32  -> isub %vdst, %src0, %vsrc1
lower v_sub_u32_e64         u32  -> isub %vdst, %src0, %src1
lower v_subrev_nc_u32_e32   u32  -> isub %vdst, %vsrc1, %src0
lower v_subrev_nc_u32_e64   u32  -> isub %vdst, %src1, %src0
lower v_subrev_u32_e32      u32  -> isub %vdst, %vsrc1, %src0
lower v_subrev_u32_e64      u32  -> isub %vdst, %src1, %src0

lower v_and_b32_e32         b32  -> band %vdst, %src0, %vsrc1
lower v_and_b32_e64         b32  -> band %vdst, %src0, %src1
lower v_or_b32_e32          b32  -> bor  %vdst, %src0, %vsrc1
lower v_or_b32_e64          b32  -> bor  %vdst, %src0, %src1
lower v_xor_b32_e32         b32  -> bxor %vdst, %src0, %vsrc1
lower v_xor_b32_e64         b32  -> bxor %vdst, %src0, %src1
lower v_not_b32_e32         b32  -> bnot %vdst, %src0
lower v_not_b32_e64         b32  -> bnot %vdst, %src0
lower v_bfrev_b32_e32       b32  -> bbrev %vdst, %src0
lower v_perm_b32            b32  -> bperm %vdst, %src1, %src0, %src2
lower v_bfrev_b32_e64       b32  -> bbrev %vdst, %src0
lower v_bcnt_u32_b32        u32  -> bpopc %t, %src0 ; iadd %vdst, %t, %src1
lower v_ffbh_u32_e32        u32  -> bclz %t, %src0 ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_ffbh_u32_e64        u32  -> bclz %t, %src0 ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_clz_i32_u32_e32     u32  -> bclz %t, %src0 ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_clz_i32_u32_e64     u32  -> bclz %t, %src0 ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u

lower v_min_i32_e32         i32  -> imin %vdst, %src0, %vsrc1
lower v_min_i32_e64         i32  -> imin %vdst, %src0, %src1
lower v_max_i32_e32         i32  -> imax %vdst, %src0, %vsrc1
lower v_max_i32_e64         i32  -> imax %vdst, %src0, %src1
lower v_min_u32_e32         u32  -> imin %vdst, %src0, %vsrc1
lower v_min_u32_e64         u32  -> imin %vdst, %src0, %src1
lower v_max_u32_e32         u32  -> imax %vdst, %src0, %vsrc1
lower v_max_u32_e64         u32  -> imax %vdst, %src0, %src1
lower v_mul_hi_u32          u32  -> imulh %vdst, %src0, %src1
lower v_mul_hi_i32          i32  -> imulh %vdst, %src0, %src1
lower v_mov_b64_e32         b64  -> mov %vdst, %src0
lower v_mov_b64_e64         b64  -> mov %vdst, %src0

lower v_mul_f32_e32         f32  -> fmul %vdst, %src0, %vsrc1
lower v_mul_f32_e64         f32  -> fmul %vdst, %src0, %src1
lower v_sub_f32_e32         f32  -> fsub %vdst, %src0, %vsrc1
lower v_sub_f32_e64         f32  -> fsub %vdst, %src0, %src1
lower v_subrev_f32_e32      f32  -> fsub %vdst, %vsrc1, %src0
lower v_subrev_f32_e64      f32  -> fsub %vdst, %src1, %src0
lower v_fma_f32             f32  -> fma %vdst, %src0, %src1, %src2
lower v_fmac_f32_e32        f32  -> fma %vdst, %src0, %vsrc1, %vdst
lower v_fmac_f32_e64        f32  -> fma %vdst, %src0, %src1, %vdst
lower v_rcp_f32_e32         f32  -> frcp %vdst, %src0
lower v_rcp_f32_e64         f32  -> frcp %vdst, %src0
lower v_rcp_iflag_f32_e32   f32  -> frcp %vdst, %src0
lower v_rcp_iflag_f32_e64   f32  -> frcp %vdst, %src0
lower v_sqrt_f32_e32        f32  -> fsqrt %vdst, %src0
lower v_sqrt_f32_e64        f32  -> fsqrt %vdst, %src0
lower v_rsq_f32_e32         f32  -> fsqrt %t, %src0 ; frcp %vdst, %t
lower v_rsq_f32_e64         f32  -> fsqrt %t, %src0 ; frcp %vdst, %t
lower v_log_f32_e32         f32  -> flog2 %vdst, %src0
lower v_log_f32_e64         f32  -> flog2 %vdst, %src0
lower v_exp_f32_e32         f32  -> fexp2 %vdst, %src0
lower v_exp_f32_e64         f32  -> fexp2 %vdst, %src0
lower v_trunc_f32_e32       f32  -> ftrunc %vdst, %src0
lower v_trunc_f32_e64       f32  -> ftrunc %vdst, %src0
lower v_floor_f32_e32       f32  -> ffloor %vdst, %src0
lower v_floor_f32_e64       f32  -> ffloor %vdst, %src0
lower v_ceil_f32_e32        f32  -> fceil %vdst, %src0
lower v_ceil_f32_e64        f32  -> fceil %vdst, %src0
lower v_rndne_f32_e32       f32  -> fround %vdst, %src0
lower v_rndne_f32_e64       f32  -> fround %vdst, %src0
lower v_ldexp_f32           f32  -> fldexp %vdst, %src0, %src1
lower v_frexp_mant_f32_e32  f32  -> ffrexpm %vdst, %src0
lower v_frexp_mant_f32_e64  f32  -> ffrexpm %vdst, %src0
lower v_frexp_exp_i32_f32_e32 f32 -> ffrexpe %t, %src0 ; mov %vdst, %t :i32
lower v_frexp_exp_i32_f32_e64 f32 -> ffrexpe %t, %src0 ; mov %vdst, %t :i32

lower v_add_f64             f64  -> fadd %vdst, %src0, %src1
lower v_add_f64_e32         f64  -> fadd %vdst, %src0, %vsrc1
lower v_add_f64_e64         f64  -> fadd %vdst, %src0, %src1
lower v_mul_f64             f64  -> fmul %vdst, %src0, %src1
lower v_mul_f64_e32         f64  -> fmul %vdst, %src0, %vsrc1
lower v_mul_f64_e64         f64  -> fmul %vdst, %src0, %src1
lower v_fma_f64             f64  -> fma %vdst, %src0, %src1, %src2
lower v_fmac_f64_e32        f64  -> fma %vdst, %src0, %vsrc1, %vdst
lower v_fmac_f64_e64        f64  -> fma %vdst, %src0, %src1, %vdst
lower v_ldexp_f64           f64  -> fldexp %vdst, %src0, %src1.lo
lower v_frexp_mant_f64_e32  f64  -> ffrexpm %vdst, %src0
lower v_frexp_mant_f64_e64  f64  -> ffrexpm %vdst, %src0
lower v_frexp_exp_i32_f64_e32 f64 -> ffrexpe %t, %src0 ; mov %vdst, %t :i32
lower v_frexp_exp_i32_f64_e64 f64 -> ffrexpe %t, %src0 ; mov %vdst, %t :i32

lower v_cmp_lt_f32_e32      f32  -> cmp %vcc, %src0, %vsrc1 @lt
lower v_cmp_eq_f32_e32      f32  -> cmp %vcc, %src0, %vsrc1 @eq
lower v_cmp_le_f32_e32      f32  -> cmp %vcc, %src0, %vsrc1 @le
lower v_cmp_gt_f32_e32      f32  -> cmp %vcc, %src0, %vsrc1 @gt
lower v_cmp_lg_f32_e32      f32  -> cmp %vcc, %src0, %vsrc1 @ne
lower v_cmp_ge_f32_e32      f32  -> cmp %vcc, %src0, %vsrc1 @ge
lower v_cmp_o_f32_e32       f32  -> cmp %vcc, %src0, %vsrc1 @num
lower v_cmp_u_f32_e32       f32  -> cmp %vcc, %src0, %vsrc1 @nan
lower v_cmp_nge_f32_e32     f32  -> cmp %vcc, %src0, %vsrc1 @ltu
lower v_cmp_nlg_f32_e32     f32  -> cmp %vcc, %src0, %vsrc1 @equ
lower v_cmp_ngt_f32_e32     f32  -> cmp %vcc, %src0, %vsrc1 @leu
lower v_cmp_nle_f32_e32     f32  -> cmp %vcc, %src0, %vsrc1 @gtu
lower v_cmp_neq_f32_e32     f32  -> cmp %vcc, %src0, %vsrc1 @neu
lower v_cmp_nlt_f32_e32     f32  -> cmp %vcc, %src0, %vsrc1 @geu

lower v_cmp_lt_f64_e32      f64  -> cmp %vcc, %src0, %vsrc1 @lt
lower v_cmp_eq_f64_e32      f64  -> cmp %vcc, %src0, %vsrc1 @eq
lower v_cmp_le_f64_e32      f64  -> cmp %vcc, %src0, %vsrc1 @le
lower v_cmp_gt_f64_e32      f64  -> cmp %vcc, %src0, %vsrc1 @gt
lower v_cmp_lg_f64_e32      f64  -> cmp %vcc, %src0, %vsrc1 @ne
lower v_cmp_ge_f64_e32      f64  -> cmp %vcc, %src0, %vsrc1 @ge
lower v_cmp_o_f64_e32       f64  -> cmp %vcc, %src0, %vsrc1 @num
lower v_cmp_u_f64_e32       f64  -> cmp %vcc, %src0, %vsrc1 @nan
lower v_cmp_nge_f64_e32     f64  -> cmp %vcc, %src0, %vsrc1 @ltu
lower v_cmp_nlg_f64_e32     f64  -> cmp %vcc, %src0, %vsrc1 @equ
lower v_cmp_ngt_f64_e32     f64  -> cmp %vcc, %src0, %vsrc1 @leu
lower v_cmp_nle_f64_e32     f64  -> cmp %vcc, %src0, %vsrc1 @gtu
lower v_cmp_neq_f64_e32     f64  -> cmp %vcc, %src0, %vsrc1 @neu
lower v_cmp_nlt_f64_e32     f64  -> cmp %vcc, %src0, %vsrc1 @geu

lower v_cmp_lt_i32_e64         i32   -> cmp %vdst.s, %src0, %src1 @lt
lower v_cmp_eq_i32_e64         i32   -> cmp %vdst.s, %src0, %src1 @eq
lower v_cmp_le_i32_e64         i32   -> cmp %vdst.s, %src0, %src1 @le
lower v_cmp_gt_i32_e64         i32   -> cmp %vdst.s, %src0, %src1 @gt
lower v_cmp_ne_i32_e64         i32   -> cmp %vdst.s, %src0, %src1 @ne
lower v_cmp_ge_i32_e64         i32   -> cmp %vdst.s, %src0, %src1 @ge

lower v_cmp_lt_u32_e64         u32   -> cmp %vdst.s, %src0, %src1 @lt
lower v_cmp_eq_u32_e64         u32   -> cmp %vdst.s, %src0, %src1 @eq
lower v_cmp_le_u32_e64         u32   -> cmp %vdst.s, %src0, %src1 @le
lower v_cmp_gt_u32_e64         u32   -> cmp %vdst.s, %src0, %src1 @gt
lower v_cmp_ne_u32_e64         u32   -> cmp %vdst.s, %src0, %src1 @ne
lower v_cmp_ge_u32_e64         u32   -> cmp %vdst.s, %src0, %src1 @ge

lower v_cmp_lt_i64_e64         i64   -> cmp %vdst.s, %src0, %src1 @lt
lower v_cmp_eq_i64_e64         i64   -> cmp %vdst.s, %src0, %src1 @eq
lower v_cmp_le_i64_e64         i64   -> cmp %vdst.s, %src0, %src1 @le
lower v_cmp_gt_i64_e64         i64   -> cmp %vdst.s, %src0, %src1 @gt
lower v_cmp_ne_i64_e64         i64   -> cmp %vdst.s, %src0, %src1 @ne
lower v_cmp_ge_i64_e64         i64   -> cmp %vdst.s, %src0, %src1 @ge

lower v_cmp_lt_u64_e64         u64   -> cmp %vdst.s, %src0, %src1 @lt
lower v_cmp_eq_u64_e64         u64   -> cmp %vdst.s, %src0, %src1 @eq
lower v_cmp_le_u64_e64         u64   -> cmp %vdst.s, %src0, %src1 @le
lower v_cmp_gt_u64_e64         u64   -> cmp %vdst.s, %src0, %src1 @gt
lower v_cmp_ne_u64_e64         u64   -> cmp %vdst.s, %src0, %src1 @ne
lower v_cmp_ge_u64_e64         u64   -> cmp %vdst.s, %src0, %src1 @ge

lower v_cmp_lt_f32_e64         f32   -> cmp %vdst.s, %src0, %src1 @lt
lower v_cmp_eq_f32_e64         f32   -> cmp %vdst.s, %src0, %src1 @eq
lower v_cmp_le_f32_e64         f32   -> cmp %vdst.s, %src0, %src1 @le
lower v_cmp_gt_f32_e64         f32   -> cmp %vdst.s, %src0, %src1 @gt
lower v_cmp_lg_f32_e64         f32   -> cmp %vdst.s, %src0, %src1 @ne
lower v_cmp_ge_f32_e64         f32   -> cmp %vdst.s, %src0, %src1 @ge
lower v_cmp_o_f32_e64          f32   -> cmp %vdst.s, %src0, %src1 @num
lower v_cmp_u_f32_e64          f32   -> cmp %vdst.s, %src0, %src1 @nan
lower v_cmp_nge_f32_e64        f32   -> cmp %vdst.s, %src0, %src1 @ltu
lower v_cmp_nlg_f32_e64        f32   -> cmp %vdst.s, %src0, %src1 @equ
lower v_cmp_ngt_f32_e64        f32   -> cmp %vdst.s, %src0, %src1 @leu
lower v_cmp_nle_f32_e64        f32   -> cmp %vdst.s, %src0, %src1 @gtu
lower v_cmp_neq_f32_e64        f32   -> cmp %vdst.s, %src0, %src1 @neu
lower v_cmp_nlt_f32_e64        f32   -> cmp %vdst.s, %src0, %src1 @geu

lower v_cmp_lt_f64_e64         f64   -> cmp %vdst.s, %src0, %src1 @lt
lower v_cmp_eq_f64_e64         f64   -> cmp %vdst.s, %src0, %src1 @eq
lower v_cmp_le_f64_e64         f64   -> cmp %vdst.s, %src0, %src1 @le
lower v_cmp_gt_f64_e64         f64   -> cmp %vdst.s, %src0, %src1 @gt
lower v_cmp_lg_f64_e64         f64   -> cmp %vdst.s, %src0, %src1 @ne
lower v_cmp_ge_f64_e64         f64   -> cmp %vdst.s, %src0, %src1 @ge
lower v_cmp_o_f64_e64          f64   -> cmp %vdst.s, %src0, %src1 @num
lower v_cmp_u_f64_e64          f64   -> cmp %vdst.s, %src0, %src1 @nan
lower v_cmp_nge_f64_e64        f64   -> cmp %vdst.s, %src0, %src1 @ltu
lower v_cmp_nlg_f64_e64        f64   -> cmp %vdst.s, %src0, %src1 @equ
lower v_cmp_ngt_f64_e64        f64   -> cmp %vdst.s, %src0, %src1 @leu
lower v_cmp_nle_f64_e64        f64   -> cmp %vdst.s, %src0, %src1 @gtu
lower v_cmp_neq_f64_e64        f64   -> cmp %vdst.s, %src0, %src1 @neu
lower v_cmp_nlt_f64_e64        f64   -> cmp %vdst.s, %src0, %src1 @geu

lower v_cmpx_lt_i32_e32   i32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_i32_e64   i32   in gfx1010.. -> cmp %t, %src0, %src1 @lt ; pushexec ; andexec %t
lower v_cmpx_eq_i32_e32   i32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_i32_e64   i32   in gfx1010.. -> cmp %t, %src0, %src1 @eq ; pushexec ; andexec %t
lower v_cmpx_le_i32_e32   i32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @le ; pushexec ; andexec %t
lower v_cmpx_le_i32_e64   i32   in gfx1010.. -> cmp %t, %src0, %src1 @le ; pushexec ; andexec %t
lower v_cmpx_gt_i32_e32   i32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_i32_e64   i32   in gfx1010.. -> cmp %t, %src0, %src1 @gt ; pushexec ; andexec %t
lower v_cmpx_ne_i32_e32   i32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ne ; pushexec ; andexec %t
lower v_cmpx_ne_i32_e64   i32   in gfx1010.. -> cmp %t, %src0, %src1 @ne ; pushexec ; andexec %t
lower v_cmpx_ge_i32_e32   i32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_i32_e64   i32   in gfx1010.. -> cmp %t, %src0, %src1 @ge ; pushexec ; andexec %t

lower v_cmpx_lt_u32_e32   u32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_u32_e64   u32   in gfx1010.. -> cmp %t, %src0, %src1 @lt ; pushexec ; andexec %t
lower v_cmpx_eq_u32_e32   u32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_u32_e64   u32   in gfx1010.. -> cmp %t, %src0, %src1 @eq ; pushexec ; andexec %t
lower v_cmpx_le_u32_e32   u32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @le ; pushexec ; andexec %t
lower v_cmpx_le_u32_e64   u32   in gfx1010.. -> cmp %t, %src0, %src1 @le ; pushexec ; andexec %t
lower v_cmpx_gt_u32_e32   u32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_u32_e64   u32   in gfx1010.. -> cmp %t, %src0, %src1 @gt ; pushexec ; andexec %t
lower v_cmpx_ne_u32_e32   u32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ne ; pushexec ; andexec %t
lower v_cmpx_ne_u32_e64   u32   in gfx1010.. -> cmp %t, %src0, %src1 @ne ; pushexec ; andexec %t
lower v_cmpx_ge_u32_e32   u32   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_u32_e64   u32   in gfx1010.. -> cmp %t, %src0, %src1 @ge ; pushexec ; andexec %t

lower v_cmpx_lt_i64_e32   i64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_i64_e64   i64   in gfx1010.. -> cmp %t, %src0, %src1 @lt ; pushexec ; andexec %t
lower v_cmpx_eq_i64_e32   i64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_i64_e64   i64   in gfx1010.. -> cmp %t, %src0, %src1 @eq ; pushexec ; andexec %t
lower v_cmpx_le_i64_e32   i64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @le ; pushexec ; andexec %t
lower v_cmpx_le_i64_e64   i64   in gfx1010.. -> cmp %t, %src0, %src1 @le ; pushexec ; andexec %t
lower v_cmpx_gt_i64_e32   i64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_i64_e64   i64   in gfx1010.. -> cmp %t, %src0, %src1 @gt ; pushexec ; andexec %t
lower v_cmpx_ne_i64_e32   i64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ne ; pushexec ; andexec %t
lower v_cmpx_ne_i64_e64   i64   in gfx1010.. -> cmp %t, %src0, %src1 @ne ; pushexec ; andexec %t
lower v_cmpx_ge_i64_e32   i64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_i64_e64   i64   in gfx1010.. -> cmp %t, %src0, %src1 @ge ; pushexec ; andexec %t

lower v_cmpx_lt_u64_e32   u64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_u64_e64   u64   in gfx1010.. -> cmp %t, %src0, %src1 @lt ; pushexec ; andexec %t
lower v_cmpx_eq_u64_e32   u64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_u64_e64   u64   in gfx1010.. -> cmp %t, %src0, %src1 @eq ; pushexec ; andexec %t
lower v_cmpx_le_u64_e32   u64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @le ; pushexec ; andexec %t
lower v_cmpx_le_u64_e64   u64   in gfx1010.. -> cmp %t, %src0, %src1 @le ; pushexec ; andexec %t
lower v_cmpx_gt_u64_e32   u64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_u64_e64   u64   in gfx1010.. -> cmp %t, %src0, %src1 @gt ; pushexec ; andexec %t
lower v_cmpx_ne_u64_e32   u64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ne ; pushexec ; andexec %t
lower v_cmpx_ne_u64_e64   u64   in gfx1010.. -> cmp %t, %src0, %src1 @ne ; pushexec ; andexec %t
lower v_cmpx_ge_u64_e32   u64   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_u64_e64   u64   in gfx1010.. -> cmp %t, %src0, %src1 @ge ; pushexec ; andexec %t

lower v_cmpx_lt_i32_e32   i32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @lt ; pushexec ; andexec %vcc
lower v_cmpx_eq_i32_e32   i32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @eq ; pushexec ; andexec %vcc
lower v_cmpx_le_i32_e32   i32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @le ; pushexec ; andexec %vcc
lower v_cmpx_gt_i32_e32   i32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gt ; pushexec ; andexec %vcc
lower v_cmpx_ne_i32_e32   i32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ne ; pushexec ; andexec %vcc
lower v_cmpx_ge_i32_e32   i32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ge ; pushexec ; andexec %vcc

lower v_cmpx_lt_u32_e32   u32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @lt ; pushexec ; andexec %vcc
lower v_cmpx_eq_u32_e32   u32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @eq ; pushexec ; andexec %vcc
lower v_cmpx_le_u32_e32   u32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @le ; pushexec ; andexec %vcc
lower v_cmpx_gt_u32_e32   u32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gt ; pushexec ; andexec %vcc
lower v_cmpx_ne_u32_e32   u32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ne ; pushexec ; andexec %vcc
lower v_cmpx_ge_u32_e32   u32   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ge ; pushexec ; andexec %vcc

lower v_cmpx_lt_i64_e32   i64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @lt ; pushexec ; andexec %vcc
lower v_cmpx_eq_i64_e32   i64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @eq ; pushexec ; andexec %vcc
lower v_cmpx_le_i64_e32   i64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @le ; pushexec ; andexec %vcc
lower v_cmpx_gt_i64_e32   i64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gt ; pushexec ; andexec %vcc
lower v_cmpx_ne_i64_e32   i64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ne ; pushexec ; andexec %vcc
lower v_cmpx_ge_i64_e32   i64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ge ; pushexec ; andexec %vcc

lower v_cmpx_lt_u64_e32   u64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @lt ; pushexec ; andexec %vcc
lower v_cmpx_eq_u64_e32   u64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @eq ; pushexec ; andexec %vcc
lower v_cmpx_le_u64_e32   u64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @le ; pushexec ; andexec %vcc
lower v_cmpx_gt_u64_e32   u64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gt ; pushexec ; andexec %vcc
lower v_cmpx_ne_u64_e32   u64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ne ; pushexec ; andexec %vcc
lower v_cmpx_ge_u64_e32   u64   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ge ; pushexec ; andexec %vcc


lower s_add_u32             u32  -> iadd %t, %ssrc0, %ssrc1 ; cmp %scc, %t, %ssrc0 @lt ; mov %sdst, %t
lower s_sub_u32             u32  -> isub %t, %ssrc0, %ssrc1 ; cmp %scc, %ssrc0, %ssrc1 @lt ; mov %sdst, %t
lower s_add_i32             i32  -> iadd %t, %ssrc0, %ssrc1 ; cmp %scc, %t, %ssrc0 @lt ; cmp %u, %ssrc1, 0 @lt ; bxor %scc, %scc, %u ; mov %sdst, %t
lower s_sub_i32             i32  -> isub %t, %ssrc0, %ssrc1 ; cmp %scc, %ssrc0, %t @lt ; cmp %u, %ssrc1, 0 @lt ; bxor %scc, %scc, %u ; mov %sdst, %t
lower s_add_co_u32          u32  -> iadd %t, %ssrc0, %ssrc1 ; cmp %scc, %t, %ssrc0 @lt ; mov %sdst, %t
lower s_sub_co_u32          u32  -> isub %t, %ssrc0, %ssrc1 ; cmp %scc, %ssrc0, %ssrc1 @lt ; mov %sdst, %t
lower s_add_co_i32          i32  -> iadd %t, %ssrc0, %ssrc1 ; cmp %scc, %t, %ssrc0 @lt ; cmp %u, %ssrc1, 0 @lt ; bxor %scc, %scc, %u ; mov %sdst, %t
lower s_sub_co_i32          i32  -> isub %t, %ssrc0, %ssrc1 ; cmp %scc, %ssrc0, %t @lt ; cmp %u, %ssrc1, 0 @lt ; bxor %scc, %scc, %u ; mov %sdst, %t
lower s_add_nc_u64          u64  -> iadd %sdst, %ssrc0, %ssrc1
lower s_sub_nc_u64          u64  -> isub %sdst, %ssrc0, %ssrc1
lower s_mul_u64             u64  -> imul  %sdst, %ssrc0, %ssrc1
lower s_mul_hi_u32          u32  -> imulh %sdst, %ssrc0, %ssrc1
lower s_mul_hi_i32          i32  -> imulh %sdst, %ssrc0, %ssrc1
lower s_min_i32             i32  -> cmp %scc, %ssrc0, %ssrc1 @lt ; imin %sdst, %ssrc0, %ssrc1
lower s_max_i32             i32  -> cmp %scc, %ssrc0, %ssrc1 @ge ; imax %sdst, %ssrc0, %ssrc1
lower s_min_u32             u32  -> cmp %scc, %ssrc0, %ssrc1 @lt ; imin %sdst, %ssrc0, %ssrc1
lower s_max_u32             u32  -> cmp %scc, %ssrc0, %ssrc1 @ge ; imax %sdst, %ssrc0, %ssrc1
lower s_absdiff_i32         i32  -> isub %t, %ssrc0, %ssrc1 ; ineg %u, %t ; imax %sdst, %t, %u ; cmp %scc, %sdst, 0 @ne

lower s_lshl_b32            b32  -> bshl %sdst, %ssrc0, %ssrc1 ; cmp %scc, %sdst, 0 @ne
lower s_lshr_b32            b32  -> bshr %sdst, %ssrc0, %ssrc1 ; cmp %scc, %sdst, 0 @ne
lower s_ashr_i32            i32  -> bsar %sdst, %ssrc0, %ssrc1 ; cmp %scc, %sdst, 0 @ne
lower s_lshl_b64            b64  -> bshl %sdst, %ssrc0, %ssrc1.lo ; cmp %scc, %sdst, 0 @ne
lower s_lshr_b64            b64  -> bshr %sdst, %ssrc0, %ssrc1.lo ; cmp %scc, %sdst, 0 @ne
lower s_ashr_i64            i64  -> bsar %sdst, %ssrc0, %ssrc1.lo ; cmp %scc, %sdst, 0 @ne
lower s_lshl1_add_u32       u32  -> bshr %u, %ssrc0, 31 ; bshl %t, %ssrc0, 1 ; cmp %u, %u, 0 @ne ; iadd %sdst, %t, %ssrc1 ; cmp %scc, %sdst, %t @lt ; bor %scc, %scc, %u
lower s_lshl2_add_u32       u32  -> bshr %u, %ssrc0, 30 ; bshl %t, %ssrc0, 2 ; cmp %u, %u, 0 @ne ; iadd %sdst, %t, %ssrc1 ; cmp %scc, %sdst, %t @lt ; bor %scc, %scc, %u
lower s_lshl3_add_u32       u32  -> bshr %u, %ssrc0, 29 ; bshl %t, %ssrc0, 3 ; cmp %u, %u, 0 @ne ; iadd %sdst, %t, %ssrc1 ; cmp %scc, %sdst, %t @lt ; bor %scc, %scc, %u
lower s_lshl4_add_u32       u32  -> bshr %u, %ssrc0, 28 ; bshl %t, %ssrc0, 4 ; cmp %u, %u, 0 @ne ; iadd %sdst, %t, %ssrc1 ; cmp %scc, %sdst, %t @lt ; bor %scc, %scc, %u

lower s_andn2_b32           b32  -> bnot %t, %ssrc1 ; band %sdst, %ssrc0, %t ; cmp %scc, %sdst, 0 @ne
lower s_andn2_b64           b64  -> bnot %t, %ssrc1 ; band %sdst, %ssrc0, %t ; cmp %scc, %sdst, 0 @ne
lower s_and_not1_b32        b32  -> bnot %t, %ssrc1 ; band %sdst, %ssrc0, %t ; cmp %scc, %sdst, 0 @ne
lower s_and_not1_b64        b64  -> bnot %t, %ssrc1 ; band %sdst, %ssrc0, %t ; cmp %scc, %sdst, 0 @ne

# The scalar complements, per cdna3-isa 12.1 and 12.3. The register may be a
# mask, whose own bit is the lowest one, so the front end takes that bit
# where a mask is asked for.
lower s_not_b32             b32  -> bnot %sdst, %ssrc0 ; cmp %scc, %sdst, 0 @ne
lower s_orn2_b32            b32  -> bnot %t, %ssrc1 ; bor %sdst, %ssrc0, %t ; cmp %scc, %sdst, 0 @ne
lower s_or_not1_b32         b32  -> bnot %t, %ssrc1 ; bor %sdst, %ssrc0, %t ; cmp %scc, %sdst, 0 @ne
lower s_nand_b32            b32  -> band %t, %ssrc0, %ssrc1 ; bnot %sdst, %t ; cmp %scc, %sdst, 0 @ne
lower s_nor_b32            b32  -> bor %t, %ssrc0, %ssrc1 ; bnot %sdst, %t ; cmp %scc, %sdst, 0 @ne
lower s_xnor_b32            b32  -> bxor %t, %ssrc0, %ssrc1 ; bnot %sdst, %t ; cmp %scc, %sdst, 0 @ne
lower s_not_b64             b64  -> bnot %sdst, %ssrc0 ; cmp %scc, %sdst, 0 @ne
lower s_orn2_b64            b64  -> bnot %t, %ssrc1 ; bor %sdst, %ssrc0, %t ; cmp %scc, %sdst, 0 @ne
lower s_or_not1_b64         b64  -> bnot %t, %ssrc1 ; bor %sdst, %ssrc0, %t ; cmp %scc, %sdst, 0 @ne
lower s_nand_b64            b64  -> band %t, %ssrc0, %ssrc1 ; bnot %sdst, %t ; cmp %scc, %sdst, 0 @ne
lower s_nor_b64            b64  -> bor %t, %ssrc0, %ssrc1 ; bnot %sdst, %t ; cmp %scc, %sdst, 0 @ne
lower s_xnor_b64            b64  -> bxor %t, %ssrc0, %ssrc1 ; bnot %sdst, %t ; cmp %scc, %sdst, 0 @ne

lower s_movk_i32            i32  -> mov  %sdst, %simm
lower s_addk_i32            i32  -> iadd %t, %sdst, %simm ; cmp %scc, %t, %sdst @lt ; cmp %u, %simm, 0 @lt ; bxor %scc, %scc, %u ; mov %sdst, %t
lower s_addk_co_i32         i32  -> iadd %t, %sdst, %simm ; cmp %scc, %t, %sdst @lt ; cmp %u, %simm, 0 @lt ; bxor %scc, %scc, %u ; mov %sdst, %t
lower s_mulk_i32            i32  -> imul %sdst, %sdst, %simm

lower v_cvt_f32_u32_e32        f32   -> mov %t, %src0 :u32 ; cvt %vdst, %t
lower v_cvt_f32_u32_e64        f32   -> mov %t, %src0 :u32 ; cvt %vdst, %t

lower v_cvt_f32_i32_e32        f32   -> mov %t, %src0 :i32 ; cvt %vdst, %t
lower v_cvt_f32_i32_e64        f32   -> mov %t, %src0 :i32 ; cvt %vdst, %t

lower v_cvt_f32_f64_e32        f32   -> mov %t, %src0 :f64 ; cvt %vdst, %t
lower v_cvt_f32_f64_e64        f32   -> mov %t, %src0 :f64 ; cvt %vdst, %t

lower v_cvt_f64_u32_e32        f64   -> mov %t, %src0 :u32 ; cvt %vdst, %t
lower v_cvt_f64_u32_e64        f64   -> mov %t, %src0 :u32 ; cvt %vdst, %t

lower v_cvt_f64_i32_e32        f64   -> mov %t, %src0 :i32 ; cvt %vdst, %t
lower v_cvt_f64_i32_e64        f64   -> mov %t, %src0 :i32 ; cvt %vdst, %t

lower v_cvt_f64_f32_e32        f64   -> mov %t, %src0 :f32 ; cvt %vdst, %t
lower v_cvt_f64_f32_e64        f64   -> mov %t, %src0 :f32 ; cvt %vdst, %t

lower v_cvt_u32_f32_e32        u32   -> mov %t, %src0 :f32 ; cvt %vdst, %t
lower v_cvt_u32_f32_e64        u32   -> mov %t, %src0 :f32 ; cvt %vdst, %t

lower v_cvt_i32_f32_e32        i32   -> mov %t, %src0 :f32 ; cvt %vdst, %t
lower v_cvt_i32_f32_e64        i32   -> mov %t, %src0 :f32 ; cvt %vdst, %t

lower v_cvt_u32_f64_e32        u32   -> mov %t, %src0 :f64 ; cvt %vdst, %t
lower v_cvt_u32_f64_e64        u32   -> mov %t, %src0 :f64 ; cvt %vdst, %t

lower v_cvt_i32_f64_e32        i32   -> mov %t, %src0 :f64 ; cvt %vdst, %t
lower v_cvt_i32_f64_e64        i32   -> mov %t, %src0 :f64 ; cvt %vdst, %t

lower v_addc_co_u32_e32      u32  -> sel %u, 1, 0, %vcc ; iadd %t, %src0, %vsrc1 ; cmp %vcc, %t, %src0 @lt ; iadd %vdst, %t, %u ; cmp %u, %vdst, %u @lt ; bor %vcc, %vcc, %u
lower v_add_co_ci_u32_e32    u32  -> sel %u, 1, 0, %vcc ; iadd %t, %src0, %vsrc1 ; cmp %vcc, %t, %src0 @lt ; iadd %vdst, %t, %u ; cmp %u, %vdst, %u @lt ; bor %vcc, %vcc, %u
lower v_subb_co_u32_e32      u32  -> sel %u, 1, 0, %vcc ; isub %t, %src0, %vsrc1 ; cmp %vcc, %src0, %vsrc1 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u
lower v_sub_co_ci_u32_e32    u32  -> sel %u, 1, 0, %vcc ; isub %t, %src0, %vsrc1 ; cmp %vcc, %src0, %vsrc1 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u
lower v_subbrev_co_u32_e32   u32  -> sel %u, 1, 0, %vcc ; isub %t, %vsrc1, %src0 ; cmp %vcc, %vsrc1, %src0 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u
lower v_subrev_co_ci_u32_e32 u32  -> sel %u, 1, 0, %vcc ; isub %t, %vsrc1, %src0 ; cmp %vcc, %vsrc1, %src0 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u

lower v_addc_co_u32_e64      u32  -> sel %u, 1, 0, %src2 ; iadd %t, %src0, %src1 ; cmp %sdst, %t, %src0 @lt ; iadd %vdst, %t, %u ; cmp %u, %vdst, %u @lt ; bor %sdst, %sdst, %u
lower v_add_co_ci_u32_e64    u32  -> sel %u, 1, 0, %src2 ; iadd %t, %src0, %src1 ; cmp %sdst, %t, %src0 @lt ; iadd %vdst, %t, %u ; cmp %u, %vdst, %u @lt ; bor %sdst, %sdst, %u
lower v_subb_co_u32_e64      u32  -> sel %u, 1, 0, %src2 ; isub %t, %src0, %src1 ; cmp %sdst, %src0, %src1 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %sdst, %sdst, %u
lower v_sub_co_ci_u32_e64    u32  -> sel %u, 1, 0, %src2 ; isub %t, %src0, %src1 ; cmp %sdst, %src0, %src1 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %sdst, %sdst, %u
lower v_subbrev_co_u32_e64   u32  -> sel %u, 1, 0, %src2 ; isub %t, %src1, %src0 ; cmp %sdst, %src1, %src0 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %sdst, %sdst, %u
lower v_subrev_co_ci_u32_e64 u32  -> sel %u, 1, 0, %src2 ; isub %t, %src1, %src0 ; cmp %sdst, %src1, %src0 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %sdst, %sdst, %u

lower v_ffbl_b32_e32        u32  -> bbrev %t, %src0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_ffbl_b32_e64        u32  -> bbrev %t, %src0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_ctz_i32_b32_e32     u32  -> bbrev %t, %src0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_ctz_i32_b32_e64     u32  -> bbrev %t, %src0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower s_ff1_i32_b32         u32  -> bbrev %t, %ssrc0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %sdst, %t, %u
lower s_ctz_i32_b32         u32  -> bbrev %t, %ssrc0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %sdst, %t, %u

lower v_lshl_add_u64        u64  -> band %t, %src1.lo, 7 ; cmp %u, %t, 5 @lt ; sel %t, %t, 0, %u ; bshl %t, %src0, %t ; iadd %vdst, %t, %src2

lower v_mad_u64_u32         u64  -> imul %t, %src0.lo, %src1.lo ; iadd %t, %t, %src2 ; cmp %sdst, %t, %src2 @lt ; mov %vdst, %t
lower v_mad_co_u64_u32      u64  -> imul %t, %src0.lo, %src1.lo ; iadd %t, %t, %src2 ; cmp %sdst, %t, %src2 @lt ; mov %vdst, %t

lower v_cmpx_lt_i32_e64      i32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @lt ; pushexec ; andexec %vdst.s
lower v_cmpx_eq_i32_e64      i32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_le_i32_e64      i32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @le ; pushexec ; andexec %vdst.s
lower v_cmpx_gt_i32_e64      i32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gt ; pushexec ; andexec %vdst.s
lower v_cmpx_ne_i32_e64      i32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_ge_i32_e64      i32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ge ; pushexec ; andexec %vdst.s

lower v_cmpx_lt_u32_e64      u32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @lt ; pushexec ; andexec %vdst.s
lower v_cmpx_eq_u32_e64      u32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_le_u32_e64      u32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @le ; pushexec ; andexec %vdst.s
lower v_cmpx_gt_u32_e64      u32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gt ; pushexec ; andexec %vdst.s
lower v_cmpx_ne_u32_e64      u32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_ge_u32_e64      u32   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ge ; pushexec ; andexec %vdst.s

lower v_cmpx_lt_i64_e64      i64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @lt ; pushexec ; andexec %vdst.s
lower v_cmpx_eq_i64_e64      i64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_le_i64_e64      i64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @le ; pushexec ; andexec %vdst.s
lower v_cmpx_gt_i64_e64      i64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gt ; pushexec ; andexec %vdst.s
lower v_cmpx_ne_i64_e64      i64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_ge_i64_e64      i64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ge ; pushexec ; andexec %vdst.s

lower v_cmpx_lt_u64_e64      u64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @lt ; pushexec ; andexec %vdst.s
lower v_cmpx_eq_u64_e64      u64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_le_u64_e64      u64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @le ; pushexec ; andexec %vdst.s
lower v_cmpx_gt_u64_e64      u64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gt ; pushexec ; andexec %vdst.s
lower v_cmpx_ne_u64_e64      u64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_ge_u64_e64      u64   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ge ; pushexec ; andexec %vdst.s

lower v_dual_fmac_f32__v_dual_fmac_f32               b32 -> fma  %t, %src0, %vsrc1, %vdst :f32 ; fma  %u, %src1, %vsrc1y, %vdsty :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_mul_f32                b32 -> fma  %t, %src0, %vsrc1, %vdst :f32 ; fmul %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_add_f32                b32 -> fma  %t, %src0, %vsrc1, %vdst :f32 ; fadd %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_sub_f32                b32 -> fma  %t, %src0, %vsrc1, %vdst :f32 ; fsub %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_subrev_f32             b32 -> fma  %t, %src0, %vsrc1, %vdst :f32 ; fsub %u, %vsrc1y, %src1 :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_mov_b32                b32 -> fma  %t, %src0, %vsrc1, %vdst :f32 ; mov  %u, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_cndmask_b32            b32 -> fma  %t, %src0, %vsrc1, %vdst :f32 ; sel  %u, %vsrc1y, %src1, %vcc ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_add_nc_u32             b32 -> fma  %t, %src0, %vsrc1, %vdst :f32 ; iadd %u, %src1, %vsrc1y :u32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_lshlrev_b32            b32 -> fma  %t, %src0, %vsrc1, %vdst :f32 ; bshl %u, %vsrc1y, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_and_b32                b32 -> fma  %t, %src0, %vsrc1, %vdst :f32 ; band %u, %src1, %vsrc1y ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_fmac_f32                b32 -> fmul %t, %src0, %vsrc1 :f32 ; fma  %u, %src1, %vsrc1y, %vdsty :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_mul_f32                 b32 -> fmul %t, %src0, %vsrc1 :f32 ; fmul %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_add_f32                 b32 -> fmul %t, %src0, %vsrc1 :f32 ; fadd %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_sub_f32                 b32 -> fmul %t, %src0, %vsrc1 :f32 ; fsub %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_subrev_f32              b32 -> fmul %t, %src0, %vsrc1 :f32 ; fsub %u, %vsrc1y, %src1 :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_mov_b32                 b32 -> fmul %t, %src0, %vsrc1 :f32 ; mov  %u, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_cndmask_b32             b32 -> fmul %t, %src0, %vsrc1 :f32 ; sel  %u, %vsrc1y, %src1, %vcc ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_add_nc_u32              b32 -> fmul %t, %src0, %vsrc1 :f32 ; iadd %u, %src1, %vsrc1y :u32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_lshlrev_b32             b32 -> fmul %t, %src0, %vsrc1 :f32 ; bshl %u, %vsrc1y, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_and_b32                 b32 -> fmul %t, %src0, %vsrc1 :f32 ; band %u, %src1, %vsrc1y ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_fmac_f32                b32 -> fadd %t, %src0, %vsrc1 :f32 ; fma  %u, %src1, %vsrc1y, %vdsty :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_mul_f32                 b32 -> fadd %t, %src0, %vsrc1 :f32 ; fmul %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_add_f32                 b32 -> fadd %t, %src0, %vsrc1 :f32 ; fadd %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_sub_f32                 b32 -> fadd %t, %src0, %vsrc1 :f32 ; fsub %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_subrev_f32              b32 -> fadd %t, %src0, %vsrc1 :f32 ; fsub %u, %vsrc1y, %src1 :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_mov_b32                 b32 -> fadd %t, %src0, %vsrc1 :f32 ; mov  %u, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_cndmask_b32             b32 -> fadd %t, %src0, %vsrc1 :f32 ; sel  %u, %vsrc1y, %src1, %vcc ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_add_nc_u32              b32 -> fadd %t, %src0, %vsrc1 :f32 ; iadd %u, %src1, %vsrc1y :u32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_lshlrev_b32             b32 -> fadd %t, %src0, %vsrc1 :f32 ; bshl %u, %vsrc1y, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_and_b32                 b32 -> fadd %t, %src0, %vsrc1 :f32 ; band %u, %src1, %vsrc1y ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_fmac_f32                b32 -> fsub %t, %src0, %vsrc1 :f32 ; fma  %u, %src1, %vsrc1y, %vdsty :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_mul_f32                 b32 -> fsub %t, %src0, %vsrc1 :f32 ; fmul %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_add_f32                 b32 -> fsub %t, %src0, %vsrc1 :f32 ; fadd %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_sub_f32                 b32 -> fsub %t, %src0, %vsrc1 :f32 ; fsub %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_subrev_f32              b32 -> fsub %t, %src0, %vsrc1 :f32 ; fsub %u, %vsrc1y, %src1 :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_mov_b32                 b32 -> fsub %t, %src0, %vsrc1 :f32 ; mov  %u, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_cndmask_b32             b32 -> fsub %t, %src0, %vsrc1 :f32 ; sel  %u, %vsrc1y, %src1, %vcc ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_add_nc_u32              b32 -> fsub %t, %src0, %vsrc1 :f32 ; iadd %u, %src1, %vsrc1y :u32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_lshlrev_b32             b32 -> fsub %t, %src0, %vsrc1 :f32 ; bshl %u, %vsrc1y, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_and_b32                 b32 -> fsub %t, %src0, %vsrc1 :f32 ; band %u, %src1, %vsrc1y ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_fmac_f32             b32 -> fsub %t, %vsrc1, %src0 :f32 ; fma  %u, %src1, %vsrc1y, %vdsty :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_mul_f32              b32 -> fsub %t, %vsrc1, %src0 :f32 ; fmul %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_add_f32              b32 -> fsub %t, %vsrc1, %src0 :f32 ; fadd %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_sub_f32              b32 -> fsub %t, %vsrc1, %src0 :f32 ; fsub %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_subrev_f32           b32 -> fsub %t, %vsrc1, %src0 :f32 ; fsub %u, %vsrc1y, %src1 :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_mov_b32              b32 -> fsub %t, %vsrc1, %src0 :f32 ; mov  %u, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_cndmask_b32          b32 -> fsub %t, %vsrc1, %src0 :f32 ; sel  %u, %vsrc1y, %src1, %vcc ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_add_nc_u32           b32 -> fsub %t, %vsrc1, %src0 :f32 ; iadd %u, %src1, %vsrc1y :u32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_lshlrev_b32          b32 -> fsub %t, %vsrc1, %src0 :f32 ; bshl %u, %vsrc1y, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_and_b32              b32 -> fsub %t, %vsrc1, %src0 :f32 ; band %u, %src1, %vsrc1y ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_fmac_f32                b32 -> mov  %t, %src0 ; fma  %u, %src1, %vsrc1y, %vdsty :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_mul_f32                 b32 -> mov  %t, %src0 ; fmul %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_add_f32                 b32 -> mov  %t, %src0 ; fadd %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_sub_f32                 b32 -> mov  %t, %src0 ; fsub %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_subrev_f32              b32 -> mov  %t, %src0 ; fsub %u, %vsrc1y, %src1 :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_mov_b32                 b32 -> mov  %t, %src0 ; mov  %u, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_cndmask_b32             b32 -> mov  %t, %src0 ; sel  %u, %vsrc1y, %src1, %vcc ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_add_nc_u32              b32 -> mov  %t, %src0 ; iadd %u, %src1, %vsrc1y :u32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_lshlrev_b32             b32 -> mov  %t, %src0 ; bshl %u, %vsrc1y, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_and_b32                 b32 -> mov  %t, %src0 ; band %u, %src1, %vsrc1y ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_fmac_f32            b32 -> sel  %t, %vsrc1, %src0, %vcc ; fma  %u, %src1, %vsrc1y, %vdsty :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_mul_f32             b32 -> sel  %t, %vsrc1, %src0, %vcc ; fmul %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_add_f32             b32 -> sel  %t, %vsrc1, %src0, %vcc ; fadd %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_sub_f32             b32 -> sel  %t, %vsrc1, %src0, %vcc ; fsub %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_subrev_f32          b32 -> sel  %t, %vsrc1, %src0, %vcc ; fsub %u, %vsrc1y, %src1 :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_mov_b32             b32 -> sel  %t, %vsrc1, %src0, %vcc ; mov  %u, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_cndmask_b32         b32 -> sel  %t, %vsrc1, %src0, %vcc ; sel  %u, %vsrc1y, %src1, %vcc ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_add_nc_u32          b32 -> sel  %t, %vsrc1, %src0, %vcc ; iadd %u, %src1, %vsrc1y :u32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_lshlrev_b32         b32 -> sel  %t, %vsrc1, %src0, %vcc ; bshl %u, %vsrc1y, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_and_b32             b32 -> sel  %t, %vsrc1, %src0, %vcc ; band %u, %src1, %vsrc1y ; mov %vdst, %t ; mov %vdsty, %u

lower v_fmamk_f32           f32  -> fma %vdst, %src0, %lit, %vsrc1
lower v_fmaak_f32           f32  -> fma %vdst, %src0, %vsrc1, %lit

lower s_cbranch_scc1        pred -> brc %scc, %simm
lower s_cbranch_scc0        pred -> bnot %t, %scc ; brc %t, %simm
lower s_cselect_b32         b32  -> sel %sdst, %ssrc0, %ssrc1, %scc
lower s_cselect_b64         b64  -> sel %sdst, %ssrc0, %ssrc1, %scc

lower s_addc_u32            u32  -> sel %u, 1, 0, %scc ; iadd %t, %ssrc0, %ssrc1 ; cmp %scc, %t, %ssrc0 @lt ; iadd %sdst, %t, %u ; cmp %u, %sdst, %u @lt ; bor %scc, %scc, %u
lower s_add_co_ci_u32       u32  -> sel %u, 1, 0, %scc ; iadd %t, %ssrc0, %ssrc1 ; cmp %scc, %t, %ssrc0 @lt ; iadd %sdst, %t, %u ; cmp %u, %sdst, %u @lt ; bor %scc, %scc, %u
lower s_subb_u32            u32  -> sel %u, 1, 0, %scc ; isub %t, %ssrc0, %ssrc1 ; cmp %scc, %ssrc0, %ssrc1 @lt ; isub %sdst, %t, %u ; cmp %u, %t, %u @lt ; bor %scc, %scc, %u
lower s_sub_co_ci_u32       u32  -> sel %u, 1, 0, %scc ; isub %t, %ssrc0, %ssrc1 ; cmp %scc, %ssrc0, %ssrc1 @lt ; isub %sdst, %t, %u ; cmp %u, %t, %u @lt ; bor %scc, %scc, %u

lower s_cmp_eq_i32          i32  -> cmp %scc, %ssrc0, %ssrc1 @eq
lower s_cmp_lg_i32          i32  -> cmp %scc, %ssrc0, %ssrc1 @ne
lower s_cmp_gt_i32          i32  -> cmp %scc, %ssrc0, %ssrc1 @gt
lower s_cmp_ge_i32          i32  -> cmp %scc, %ssrc0, %ssrc1 @ge
lower s_cmp_lt_i32          i32  -> cmp %scc, %ssrc0, %ssrc1 @lt
lower s_cmp_le_i32          i32  -> cmp %scc, %ssrc0, %ssrc1 @le
lower s_cmp_eq_u32          u32  -> cmp %scc, %ssrc0, %ssrc1 @eq
lower s_cmp_lg_u32          u32  -> cmp %scc, %ssrc0, %ssrc1 @ne
lower s_cmp_gt_u32          u32  -> cmp %scc, %ssrc0, %ssrc1 @gt
lower s_cmp_ge_u32          u32  -> cmp %scc, %ssrc0, %ssrc1 @ge
lower s_cmp_lt_u32          u32  -> cmp %scc, %ssrc0, %ssrc1 @lt
lower s_cmp_le_u32          u32  -> cmp %scc, %ssrc0, %ssrc1 @le
lower s_cmp_eq_u64          u64  -> cmp %scc, %ssrc0, %ssrc1 @eq
lower s_cmp_lg_u64          u64  -> cmp %scc, %ssrc0, %ssrc1 @ne

lower s_bitcmp0_b32         b32  -> bshr %t, %ssrc0, %ssrc1 ; band %t, %t, 1 ; cmp %scc, %t, 0 @eq
lower s_bitcmp1_b32         b32  -> bshr %t, %ssrc0, %ssrc1 ; band %t, %t, 1 ; cmp %scc, %t, 0 @ne
lower s_bitcmp0_b64         b64  -> bshr %t, %ssrc0, %ssrc1.lo ; band %t, %t, 1 ; cmp %scc, %t, 0 @eq
lower s_bitcmp1_b64         b64  -> bshr %t, %ssrc0, %ssrc1.lo ; band %t, %t, 1 ; cmp %scc, %t, 0 @ne

lower s_cmpk_eq_i32         i32  -> cmp %scc, %sdst, %simm @eq
lower s_cmpk_lg_i32         i32  -> cmp %scc, %sdst, %simm @ne
lower s_cmpk_gt_i32         i32  -> cmp %scc, %sdst, %simm @gt
lower s_cmpk_ge_i32         i32  -> cmp %scc, %sdst, %simm @ge
lower s_cmpk_lt_i32         i32  -> cmp %scc, %sdst, %simm @lt
lower s_cmpk_le_i32         i32  -> cmp %scc, %sdst, %simm @le
lower s_cmpk_eq_u32         u32  -> cmp %scc, %sdst, %simm @eq
lower s_cmpk_lg_u32         u32  -> cmp %scc, %sdst, %simm @ne
lower s_cmpk_gt_u32         u32  -> cmp %scc, %sdst, %simm @gt
lower s_cmpk_ge_u32         u32  -> cmp %scc, %sdst, %simm @ge
lower s_cmpk_lt_u32         u32  -> cmp %scc, %sdst, %simm @lt
lower s_cmpk_le_u32         u32  -> cmp %scc, %sdst, %simm @le

lower global_atomic_swap             b32  mod aret -> atomxch %vdst, %base, %off, %vdata
lower global_atomic_swap             b32           -> atomxch %t, %base, %off, %vdata
lower global_atomic_swap_b32         b32  mod aret -> atomxch %vdst, %base, %off, %vdata
lower global_atomic_swap_b32         b32           -> atomxch %t, %base, %off, %vdata

lower global_atomic_add              u32  mod aret -> atomadd %vdst, %base, %off, %vdata
lower global_atomic_add              u32           -> atomadd %t, %base, %off, %vdata
lower global_atomic_add_u32          u32  mod aret -> atomadd %vdst, %base, %off, %vdata
lower global_atomic_add_u32          u32           -> atomadd %t, %base, %off, %vdata

lower global_atomic_and              b32  mod aret -> atomand %vdst, %base, %off, %vdata
lower global_atomic_and              b32           -> atomand %t, %base, %off, %vdata
lower global_atomic_and_b32          b32  mod aret -> atomand %vdst, %base, %off, %vdata
lower global_atomic_and_b32          b32           -> atomand %t, %base, %off, %vdata

lower global_atomic_or               b32  mod aret -> atomor %vdst, %base, %off, %vdata
lower global_atomic_or               b32           -> atomor %t, %base, %off, %vdata
lower global_atomic_or_b32           b32  mod aret -> atomor %vdst, %base, %off, %vdata
lower global_atomic_or_b32           b32           -> atomor %t, %base, %off, %vdata

lower global_atomic_xor              b32  mod aret -> atomxor %vdst, %base, %off, %vdata
lower global_atomic_xor              b32           -> atomxor %t, %base, %off, %vdata
lower global_atomic_xor_b32          b32  mod aret -> atomxor %vdst, %base, %off, %vdata
lower global_atomic_xor_b32          b32           -> atomxor %t, %base, %off, %vdata

lower global_atomic_smin             i32  mod aret -> atommin %vdst, %base, %off, %vdata
lower global_atomic_smin             i32           -> atommin %t, %base, %off, %vdata
lower global_atomic_min_i32          i32  mod aret -> atommin %vdst, %base, %off, %vdata
lower global_atomic_min_i32          i32           -> atommin %t, %base, %off, %vdata

lower global_atomic_umin             u32  mod aret -> atommin %vdst, %base, %off, %vdata
lower global_atomic_umin             u32           -> atommin %t, %base, %off, %vdata
lower global_atomic_min_u32          u32  mod aret -> atommin %vdst, %base, %off, %vdata
lower global_atomic_min_u32          u32           -> atommin %t, %base, %off, %vdata

lower global_atomic_smax             i32  mod aret -> atommax %vdst, %base, %off, %vdata
lower global_atomic_smax             i32           -> atommax %t, %base, %off, %vdata
lower global_atomic_max_i32          i32  mod aret -> atommax %vdst, %base, %off, %vdata
lower global_atomic_max_i32          i32           -> atommax %t, %base, %off, %vdata

lower global_atomic_umax             u32  mod aret -> atommax %vdst, %base, %off, %vdata
lower global_atomic_umax             u32           -> atommax %t, %base, %off, %vdata
lower global_atomic_max_u32          u32  mod aret -> atommax %vdst, %base, %off, %vdata
lower global_atomic_max_u32          u32           -> atommax %t, %base, %off, %vdata

lower global_atomic_sub              u32  mod aret -> ineg %t, %vdata ; atomadd %vdst, %base, %off, %t
lower global_atomic_sub              u32           -> ineg %t, %vdata ; atomadd %u, %base, %off, %t
lower global_atomic_sub_u32          u32  mod aret -> ineg %t, %vdata ; atomadd %vdst, %base, %off, %t
lower global_atomic_sub_u32          u32           -> ineg %t, %vdata ; atomadd %u, %base, %off, %t

lower s_ff1_i32_b64         u64  -> bbrev %t, %ssrc0 ; bclz %t, %t ; bshr %u, %t, 6 ; ineg %u, %u ; bor %t, %t, %u ; mov %sdst, %t :u32
lower s_ctz_i32_b64         u64  -> bbrev %t, %ssrc0 ; bclz %t, %t ; bshr %u, %t, 6 ; ineg %u, %u ; bor %t, %t, %u ; mov %sdst, %t :u32

lower s_add_f32             f32  -> fadd %sdst, %ssrc0, %ssrc1
lower s_sub_f32             f32  -> fsub %sdst, %ssrc0, %ssrc1
lower s_mul_f32             f32  -> fmul %sdst, %ssrc0, %ssrc1
lower s_fmac_f32            f32  -> fma  %sdst, %ssrc0, %ssrc1, %sdst

lower s_ceil_f32            f32  -> fceil  %sdst, %ssrc0
lower s_floor_f32           f32  -> ffloor %sdst, %ssrc0
lower s_trunc_f32           f32  -> ftrunc %sdst, %ssrc0
lower s_rndne_f32           f32  -> fround %sdst, %ssrc0

lower s_cvt_f32_i32         f32  -> mov %t, %ssrc0 :i32 ; cvt %sdst, %t
lower s_cvt_f32_u32         f32  -> mov %t, %ssrc0 :u32 ; cvt %sdst, %t
lower s_cvt_i32_f32         i32  -> mov %t, %ssrc0 :f32 ; cvt %sdst, %t
lower s_cvt_u32_f32         u32  -> mov %t, %ssrc0 :f32 ; cvt %sdst, %t

lower s_cmp_lt_f32          f32  -> cmp %scc, %ssrc0, %ssrc1 @lt
lower s_cmp_eq_f32          f32  -> cmp %scc, %ssrc0, %ssrc1 @eq
lower s_cmp_le_f32          f32  -> cmp %scc, %ssrc0, %ssrc1 @le
lower s_cmp_gt_f32          f32  -> cmp %scc, %ssrc0, %ssrc1 @gt
lower s_cmp_lg_f32          f32  -> cmp %scc, %ssrc0, %ssrc1 @ne
lower s_cmp_ge_f32          f32  -> cmp %scc, %ssrc0, %ssrc1 @ge
lower s_cmp_o_f32           f32  -> cmp %scc, %ssrc0, %ssrc1 @num
lower s_cmp_u_f32           f32  -> cmp %scc, %ssrc0, %ssrc1 @nan
lower s_cmp_nge_f32         f32  -> cmp %scc, %ssrc0, %ssrc1 @ltu
lower s_cmp_nlg_f32         f32  -> cmp %scc, %ssrc0, %ssrc1 @equ
lower s_cmp_ngt_f32         f32  -> cmp %scc, %ssrc0, %ssrc1 @leu
lower s_cmp_nle_f32         f32  -> cmp %scc, %ssrc0, %ssrc1 @gtu
lower s_cmp_neq_f32         f32  -> cmp %scc, %ssrc0, %ssrc1 @neu
lower s_cmp_nlt_f32         f32  -> cmp %scc, %ssrc0, %ssrc1 @geu

lower v_bfe_u32             u32  -> bshl %u, 1, %src2 ; isub %u, %u, 1 ; bshr %t, %src0, %src1 ; band %vdst, %t, %u
lower v_bfe_i32             i32  -> bshl %u, 1, %src2 ; bsar %t, %src0, %src1 ; bshr %vdst, %u, 1 ; isub %u, %u, 1 ; band %t, %t, %u ; bxor %t, %t, %vdst ; isub %vdst, %t, %vdst
lower v_bfi_b32             b32  -> band %t, %src0, %src1 ; bnot %u, %src0 ; band %u, %u, %src2 ; bor %vdst, %t, %u
lower v_bfm_b32             u32  -> bshl %t, 1, %src0 ; isub %t, %t, 1 ; bshl %vdst, %t, %src1
lower s_bfe_u32             u32  -> bshl %u, %ssrc1, 9 :u32 ; bshr %u, %u, 25 :u32 ; imin %u, %u, 32 ; bshl %u, 1, %u :u64 ; isub %u, %u, 1 :u64 ; bshr %t, %ssrc0, %ssrc1 ; band %sdst, %t, %u ; cmp %scc, %sdst, 0 @ne
lower s_bfe_i32             i32  -> bshl %u, %ssrc1, 9 :u32 ; bshr %u, %u, 25 :u32 ; imin %u, %u, 32 ; bshl %u, 1, %u :u64 ; isub %u, %u, 1 :u64 ; bshr %t, %ssrc0, %ssrc1 ; band %t, %t, %u ; iadd %u, %u, 1 :u64 ; bshr %u, %u, 1 :u64 ; bxor %t, %t, %u ; isub %sdst, %t, %u ; cmp %scc, %sdst, 0 @ne
lower s_bfm_b32             u32  -> bshl %t, 1, %ssrc0 ; isub %t, %t, 1 ; bshl %sdst, %t, %ssrc1
lower s_bfm_b64             u64  -> bshl %t, 1, %ssrc0.lo ; isub %t, %t, 1 ; bshl %sdst, %t, %ssrc1.lo

lower v_or3_b32             b32  -> bor  %t, %src0, %src1 ; bor  %vdst, %t, %src2
lower v_xor3_b32            b32  -> bxor %t, %src0, %src1 ; bxor %vdst, %t, %src2
lower v_xnor_b32_e32        b32  -> bxor %t, %src0, %vsrc1 ; bnot %vdst, %t
lower v_xnor_b32_e64        b32  -> bxor %t, %src0, %src1 ; bnot %vdst, %t
lower v_xad_u32             u32  -> bxor %t, %src0, %src1 ; iadd %vdst, %t, %src2
lower v_add_lshl_u32        u32  -> iadd %t, %src0, %src1 ; bshl %vdst, %t, %src2

lower v_add_i32             i32  -> iadd %vdst, %src0, %src1
lower v_sub_i32             i32  -> isub %vdst, %src0, %src1
lower v_add_nc_i32          i32  -> iadd %vdst, %src0, %src1
lower v_sub_nc_i32          i32  -> isub %vdst, %src0, %src1
lower v_lshlrev_b64_e64     b64  -> bshl %vdst, %src1, %src0.lo

lower v_min3_i32            i32  -> imin %t, %src0, %src1 ; imin %vdst, %t, %src2
lower v_min3_u32            u32  -> imin %t, %src0, %src1 ; imin %vdst, %t, %src2
lower v_max3_i32            i32  -> imax %t, %src0, %src1 ; imax %vdst, %t, %src2
lower v_max3_u32            u32  -> imax %t, %src0, %src1 ; imax %vdst, %t, %src2
lower v_minmax_i32          i32  -> imin %t, %src0, %src1 ; imax %vdst, %t, %src2
lower v_minmax_u32          u32  -> imin %t, %src0, %src1 ; imax %vdst, %t, %src2
lower v_maxmin_i32          i32  -> imax %t, %src0, %src1 ; imin %vdst, %t, %src2
lower v_maxmin_u32          u32  -> imax %t, %src0, %src1 ; imin %vdst, %t, %src2
lower v_med3_i32            i32  -> imin %t, %src0, %src1 ; imax %u, %src0, %src1 ; imin %u, %u, %src2 ; imax %vdst, %t, %u
lower v_med3_u32            u32  -> imin %t, %src0, %src1 ; imax %u, %src0, %src1 ; imin %u, %u, %src2 ; imax %vdst, %t, %u
lower v_sad_u32             u32  -> imax %t, %src0, %src1 ; imin %u, %src0, %src1 ; isub %t, %t, %u ; iadd %vdst, %t, %src2

lower v_mul_u32_u24_e32     u32  -> bshl %t, %src0, 8 ; bshr %t, %t, 8 ; bshl %u, %vsrc1, 8 ; bshr %u, %u, 8 ; imul %vdst, %t, %u
lower v_mul_u32_u24_e64     u32  -> bshl %t, %src0, 8 ; bshr %t, %t, 8 ; bshl %u, %src1, 8 ; bshr %u, %u, 8 ; imul %vdst, %t, %u
lower v_mul_hi_u32_u24_e32  u32  -> bshl %t, %src0, 8 ; bshr %t, %t, 8 ; bshl %u, %vsrc1, 8 ; bshr %u, %u, 8 ; imulh %vdst, %t, %u
lower v_mul_hi_u32_u24_e64  u32  -> bshl %t, %src0, 8 ; bshr %t, %t, 8 ; bshl %u, %src1, 8 ; bshr %u, %u, 8 ; imulh %vdst, %t, %u
lower v_mad_u32_u24         u32  -> bshl %t, %src0, 8 ; bshr %t, %t, 8 ; bshl %u, %src1, 8 ; bshr %u, %u, 8 ; imul %t, %t, %u ; iadd %vdst, %t, %src2
lower v_mul_i32_i24_e32     i32  -> bshl %t, %src0, 8 ; bsar %t, %t, 8 ; bshl %u, %vsrc1, 8 ; bsar %u, %u, 8 ; imul %vdst, %t, %u
lower v_mul_i32_i24_e64     i32  -> bshl %t, %src0, 8 ; bsar %t, %t, 8 ; bshl %u, %src1, 8 ; bsar %u, %u, 8 ; imul %vdst, %t, %u
lower v_mul_hi_i32_i24_e32  i32  -> bshl %t, %src0, 8 ; bsar %t, %t, 8 ; bshl %u, %vsrc1, 8 ; bsar %u, %u, 8 ; imulh %vdst, %t, %u
lower v_mul_hi_i32_i24_e64  i32  -> bshl %t, %src0, 8 ; bsar %t, %t, 8 ; bshl %u, %src1, 8 ; bsar %u, %u, 8 ; imulh %vdst, %t, %u
lower v_mad_i32_i24         i32  -> bshl %t, %src0, 8 ; bsar %t, %t, 8 ; bshl %u, %src1, 8 ; bsar %u, %u, 8 ; imul %t, %t, %u ; iadd %vdst, %t, %src2

lower v_ffbh_i32_e32        i32  -> bsar %t, %src0, 31 ; bxor %t, %t, %src0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_ffbh_i32_e64        i32  -> bsar %t, %src0, 31 ; bxor %t, %t, %src0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_cls_i32_e32         i32  -> bsar %t, %src0, 31 ; bxor %t, %t, %src0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_cls_i32_e64         i32  -> bsar %t, %src0, 31 ; bxor %t, %t, %src0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u

lower v_cvt_f32_ubyte0_e32  f32  -> bshl %t, %src0, 24 :u32 ; bshr %t, %t, 24 :u32 ; cvt %vdst, %t
lower v_cvt_f32_ubyte0_e64  f32  -> bshl %t, %src0, 24 :u32 ; bshr %t, %t, 24 :u32 ; cvt %vdst, %t
lower v_cvt_f32_ubyte1_e32  f32  -> bshl %t, %src0, 16 :u32 ; bshr %t, %t, 24 :u32 ; cvt %vdst, %t
lower v_cvt_f32_ubyte1_e64  f32  -> bshl %t, %src0, 16 :u32 ; bshr %t, %t, 24 :u32 ; cvt %vdst, %t
lower v_cvt_f32_ubyte2_e32  f32  -> bshl %t, %src0, 8 :u32 ; bshr %t, %t, 24 :u32 ; cvt %vdst, %t
lower v_cvt_f32_ubyte2_e64  f32  -> bshl %t, %src0, 8 :u32 ; bshr %t, %t, 24 :u32 ; cvt %vdst, %t
lower v_cvt_f32_ubyte3_e32  f32  -> bshr %t, %src0, 24 :u32 ; cvt %vdst, %t
lower v_cvt_f32_ubyte3_e64  f32  -> bshr %t, %src0, 24 :u32 ; cvt %vdst, %t

lower v_min_f32_e32         f32  mod ieee -> fminnum %vdst, %src0, %vsrc1
lower v_min_f32_e64         f32  mod ieee -> fminnum %vdst, %src0, %src1
lower v_max_f32_e32         f32  mod ieee -> fmaxnum %vdst, %src0, %vsrc1
lower v_max_f32_e64         f32  mod ieee -> fmaxnum %vdst, %src0, %src1
lower v_min_f64             f64  mod ieee -> fminnum %vdst, %src0, %src1
lower v_max_f64             f64  mod ieee -> fmaxnum %vdst, %src0, %src1
lower s_min_f32             f32  mod ieee -> fminnum %sdst, %ssrc0, %ssrc1
lower s_max_f32             f32  mod ieee -> fmaxnum %sdst, %ssrc0, %ssrc1
lower v_min3_f32            f32  mod ieee -> fminnum %t, %src0, %src1 ; fminnum %vdst, %t, %src2
lower v_max3_f32            f32  mod ieee -> fmaxnum %t, %src0, %src1 ; fmaxnum %vdst, %t, %src2
lower v_minmax_f32          f32  mod ieee -> fminnum %t, %src0, %src1 ; fmaxnum %vdst, %t, %src2
lower v_maxmin_f32          f32  mod ieee -> fmaxnum %t, %src0, %src1 ; fminnum %vdst, %t, %src2

refuse v_min_f32_e32        numsnan
refuse v_min_f32_e64        numsnan
refuse v_max_f32_e32        numsnan
refuse v_max_f32_e64        numsnan
refuse v_min_f64            numsnan
refuse v_max_f64            numsnan
refuse s_min_f32            numsnan
refuse s_max_f32            numsnan
refuse v_min3_f32           numsnan
refuse v_max3_f32           numsnan
refuse v_minmax_f32         numsnan
refuse v_maxmin_f32         numsnan
refuse v_min_num_f32_e32    numsnan
refuse v_min_num_f32_e64    numsnan
refuse v_max_num_f32_e32    numsnan
refuse v_max_num_f32_e64    numsnan
refuse v_min_num_f64_e32    numsnan
refuse v_min_num_f64_e64    numsnan
refuse v_max_num_f64_e32    numsnan
refuse v_max_num_f64_e64    numsnan
refuse s_min_num_f32        numsnan
refuse s_max_num_f32        numsnan
refuse v_min3_num_f32       numsnan
refuse v_max3_num_f32       numsnan
refuse v_minmax_num_f32     numsnan
refuse v_maxmin_num_f32     numsnan

lower v_floor_f64_e32       f64  -> ffloor %vdst, %src0
lower v_floor_f64_e64       f64  -> ffloor %vdst, %src0
lower v_ceil_f64_e32        f64  -> fceil  %vdst, %src0
lower v_ceil_f64_e64        f64  -> fceil  %vdst, %src0
lower v_trunc_f64_e32       f64  -> ftrunc %vdst, %src0
lower v_trunc_f64_e64       f64  -> ftrunc %vdst, %src0
lower v_rndne_f64_e32       f64  -> fround %vdst, %src0
lower v_rndne_f64_e64       f64  -> fround %vdst, %src0
lower v_sqrt_f64_e32        f64  -> fsqrt  %vdst, %src0
lower v_sqrt_f64_e64        f64  -> fsqrt  %vdst, %src0
lower v_rcp_f64_e32         f64  -> frcp   %vdst, %src0
lower v_rcp_f64_e64         f64  -> frcp   %vdst, %src0
lower v_rsq_f64_e32         f64  -> fsqrt %t, %src0 ; frcp %vdst, %t
lower v_rsq_f64_e64         f64  -> fsqrt %t, %src0 ; frcp %vdst, %t

lower v_dual_add_f32__v_dual_max_f32                       b32  mod ieee -> fadd %t, %src0, %vsrc1 :f32 ; fmaxnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_add_f32__v_dual_min_f32                       b32  mod ieee -> fadd %t, %src0, %vsrc1 :f32 ; fminnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_max_f32                   b32  mod ieee -> sel  %t, %vsrc1, %src0, %vcc ; fmaxnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_cndmask_b32__v_dual_min_f32                   b32  mod ieee -> sel  %t, %vsrc1, %src0, %vcc ; fminnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_max_f32                      b32  mod ieee -> fma  %t, %src0, %vsrc1, %vdst :f32 ; fmaxnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_fmac_f32__v_dual_min_f32                      b32  mod ieee -> fma  %t, %src0, %vsrc1, %vdst :f32 ; fminnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_add_f32                       b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; fadd %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_add_nc_u32                    b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; iadd %u, %src1, %vsrc1y :u32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_and_b32                       b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; band %u, %src1, %vsrc1y ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_cndmask_b32                   b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; sel  %u, %vsrc1y, %src1, %vcc ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_fmac_f32                      b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; fma  %u, %src1, %vsrc1y, %vdsty :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_lshlrev_b32                   b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; bshl %u, %vsrc1y, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_max_f32                       b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; fmaxnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_min_f32                       b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; fminnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_mov_b32                       b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; mov  %u, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_mul_f32                       b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; fmul %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_sub_f32                       b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; fsub %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_max_f32__v_dual_subrev_f32                    b32  mod ieee -> fmaxnum %t, %src0, %vsrc1 :f32 ; fsub %u, %vsrc1y, %src1 :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_add_f32                       b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; fadd %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_add_nc_u32                    b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; iadd %u, %src1, %vsrc1y :u32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_and_b32                       b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; band %u, %src1, %vsrc1y ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_cndmask_b32                   b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; sel  %u, %vsrc1y, %src1, %vcc ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_fmac_f32                      b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; fma  %u, %src1, %vsrc1y, %vdsty :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_lshlrev_b32                   b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; bshl %u, %vsrc1y, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_max_f32                       b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; fmaxnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_min_f32                       b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; fminnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_mov_b32                       b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; mov  %u, %src1 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_mul_f32                       b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; fmul %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_sub_f32                       b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; fsub %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_min_f32__v_dual_subrev_f32                    b32  mod ieee -> fminnum %t, %src0, %vsrc1 :f32 ; fsub %u, %vsrc1y, %src1 :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_max_f32                       b32  mod ieee -> mov  %t, %src0 ; fmaxnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mov_b32__v_dual_min_f32                       b32  mod ieee -> mov  %t, %src0 ; fminnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_max_f32                       b32  mod ieee -> fmul %t, %src0, %vsrc1 :f32 ; fmaxnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_mul_f32__v_dual_min_f32                       b32  mod ieee -> fmul %t, %src0, %vsrc1 :f32 ; fminnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_max_f32                       b32  mod ieee -> fsub %t, %src0, %vsrc1 :f32 ; fmaxnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_sub_f32__v_dual_min_f32                       b32  mod ieee -> fsub %t, %src0, %vsrc1 :f32 ; fminnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_max_f32                    b32  mod ieee -> fsub %t, %vsrc1, %src0 :f32 ; fmaxnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u
lower v_dual_subrev_f32__v_dual_min_f32                    b32  mod ieee -> fsub %t, %vsrc1, %src0 :f32 ; fminnum %u, %src1, %vsrc1y :f32 ; mov %vdst, %t ; mov %vdsty, %u

refuse v_dual_add_f32__v_dual_max_f32                       numsnan
refuse v_dual_add_f32__v_dual_min_f32                       numsnan
refuse v_dual_cndmask_b32__v_dual_max_f32                   numsnan
refuse v_dual_cndmask_b32__v_dual_min_f32                   numsnan
refuse v_dual_fmac_f32__v_dual_max_f32                      numsnan
refuse v_dual_fmac_f32__v_dual_min_f32                      numsnan
refuse v_dual_max_f32__v_dual_add_f32                       numsnan
refuse v_dual_max_f32__v_dual_add_nc_u32                    numsnan
refuse v_dual_max_f32__v_dual_and_b32                       numsnan
refuse v_dual_max_f32__v_dual_cndmask_b32                   numsnan
refuse v_dual_max_f32__v_dual_fmac_f32                      numsnan
refuse v_dual_max_f32__v_dual_lshlrev_b32                   numsnan
refuse v_dual_max_f32__v_dual_max_f32                       numsnan
refuse v_dual_max_f32__v_dual_min_f32                       numsnan
refuse v_dual_max_f32__v_dual_mov_b32                       numsnan
refuse v_dual_max_f32__v_dual_mul_f32                       numsnan
refuse v_dual_max_f32__v_dual_sub_f32                       numsnan
refuse v_dual_max_f32__v_dual_subrev_f32                    numsnan
refuse v_dual_min_f32__v_dual_add_f32                       numsnan
refuse v_dual_min_f32__v_dual_add_nc_u32                    numsnan
refuse v_dual_min_f32__v_dual_and_b32                       numsnan
refuse v_dual_min_f32__v_dual_cndmask_b32                   numsnan
refuse v_dual_min_f32__v_dual_fmac_f32                      numsnan
refuse v_dual_min_f32__v_dual_lshlrev_b32                   numsnan
refuse v_dual_min_f32__v_dual_max_f32                       numsnan
refuse v_dual_min_f32__v_dual_min_f32                       numsnan
refuse v_dual_min_f32__v_dual_mov_b32                       numsnan
refuse v_dual_min_f32__v_dual_mul_f32                       numsnan
refuse v_dual_min_f32__v_dual_sub_f32                       numsnan
refuse v_dual_min_f32__v_dual_subrev_f32                    numsnan
refuse v_dual_mov_b32__v_dual_max_f32                       numsnan
refuse v_dual_mov_b32__v_dual_min_f32                       numsnan
refuse v_dual_mul_f32__v_dual_max_f32                       numsnan
refuse v_dual_mul_f32__v_dual_min_f32                       numsnan
refuse v_dual_sub_f32__v_dual_max_f32                       numsnan
refuse v_dual_sub_f32__v_dual_min_f32                       numsnan
refuse v_dual_subrev_f32__v_dual_max_f32                    numsnan
refuse v_dual_subrev_f32__v_dual_min_f32                    numsnan

lower v_add_f16_e32         f16  -> fadd %vdst.lo16, %src0, %vsrc1
lower v_add_f16_e64         f16  -> fadd %vdst.lo16, %src0, %src1
lower v_sub_f16_e32         f16  -> fsub %vdst.lo16, %src0, %vsrc1
lower v_sub_f16_e64         f16  -> fsub %vdst.lo16, %src0, %src1
lower v_subrev_f16_e32      f16  -> fsub %vdst.lo16, %vsrc1, %src0
lower v_subrev_f16_e64      f16  -> fsub %vdst.lo16, %src1, %src0
lower v_mul_f16_e32         f16  -> fmul %vdst.lo16, %src0, %vsrc1
lower v_mul_f16_e64         f16  -> fmul %vdst.lo16, %src0, %src1
lower v_fma_f16             f16  -> fma %vdst.lo16, %src0, %src1, %src2
lower v_fmac_f16_e32        f16  -> fma %vdst.lo16, %src0, %vsrc1, %vdst
lower v_fmac_f16_e64        f16  -> fma %vdst.lo16, %src0, %src1, %vdst
lower v_fmamk_f16           f16  -> fma %vdst.lo16, %src0, %lit, %vsrc1
lower v_fmaak_f16           f16  -> fma %vdst.lo16, %src0, %vsrc1, %lit
lower v_sqrt_f16_e32        f16  -> fsqrt %vdst.lo16, %src0
lower v_sqrt_f16_e64        f16  -> fsqrt %vdst.lo16, %src0
lower v_rcp_f16_e32         f16  -> frcp %vdst.lo16, %src0
lower v_rcp_f16_e64         f16  -> frcp %vdst.lo16, %src0
lower v_rsq_f16_e32         f16  -> fsqrt %t, %src0 ; frcp %vdst.lo16, %t
lower v_rsq_f16_e64         f16  -> fsqrt %t, %src0 ; frcp %vdst.lo16, %t
lower v_log_f16_e32         f16  -> flog2 %vdst.lo16, %src0
lower v_log_f16_e64         f16  -> flog2 %vdst.lo16, %src0
lower v_exp_f16_e32         f16  -> fexp2 %vdst.lo16, %src0
lower v_exp_f16_e64         f16  -> fexp2 %vdst.lo16, %src0
lower v_floor_f16_e32       f16  -> ffloor %vdst.lo16, %src0
lower v_floor_f16_e64       f16  -> ffloor %vdst.lo16, %src0
lower v_ceil_f16_e32        f16  -> fceil  %vdst.lo16, %src0
lower v_ceil_f16_e64        f16  -> fceil  %vdst.lo16, %src0
lower v_trunc_f16_e32       f16  -> ftrunc %vdst.lo16, %src0
lower v_trunc_f16_e64       f16  -> ftrunc %vdst.lo16, %src0
lower v_rndne_f16_e32       f16  -> fround %vdst.lo16, %src0
lower v_rndne_f16_e64       f16  -> fround %vdst.lo16, %src0
lower v_frexp_mant_f16_e32  f16  -> ffrexpm %vdst.lo16, %src0
lower v_frexp_mant_f16_e64  f16  -> ffrexpm %vdst.lo16, %src0
lower v_frexp_exp_i16_f16_e32 f16 -> ffrexpe %t, %src0 ; mov %vdst.lo16, %t :i16
lower v_frexp_exp_i16_f16_e64 f16 -> ffrexpe %t, %src0 ; mov %vdst.lo16, %t :i16

lower v_min_f16_e32         f16  mod ieee -> fminnum %vdst.lo16, %src0, %vsrc1
lower v_min_f16_e64         f16  mod ieee -> fminnum %vdst.lo16, %src0, %src1
lower v_max_f16_e32         f16  mod ieee -> fmaxnum %vdst.lo16, %src0, %vsrc1
lower v_max_f16_e64         f16  mod ieee -> fmaxnum %vdst.lo16, %src0, %src1
lower v_min3_f16            f16  mod ieee -> fminnum %t, %src0, %src1 ; fminnum %vdst.lo16, %t, %src2
lower v_max3_f16            f16  mod ieee -> fmaxnum %t, %src0, %src1 ; fmaxnum %vdst.lo16, %t, %src2

refuse v_min_f16_e32        numsnan
refuse v_min_f16_e64        numsnan
refuse v_max_f16_e32        numsnan
refuse v_max_f16_e64        numsnan
refuse v_min3_f16           numsnan
refuse v_max3_f16           numsnan
refuse v_min_num_f16_e32    numsnan
refuse v_min_num_f16_e64    numsnan
refuse v_max_num_f16_e32    numsnan
refuse v_max_num_f16_e64    numsnan
refuse s_min_f16            numsnan
refuse s_max_f16            numsnan
refuse s_min_num_f16        numsnan
refuse s_max_num_f16        numsnan
refuse v_min3_num_f16       numsnan
refuse v_max3_num_f16       numsnan
refuse v_minmax_f16         numsnan
refuse v_maxmin_f16         numsnan
refuse v_minmax_num_f16     numsnan
refuse v_maxmin_num_f16     numsnan

lower v_add_u16_e32         u16  -> iadd %vdst.lo16, %src0, %vsrc1
lower v_add_u16_e64         u16  -> iadd %vdst.lo16, %src0, %src1
lower v_add_nc_u16          u16  -> iadd %vdst.lo16, %src0, %src1
lower v_add_i16             i16  -> iadd %vdst.lo16, %src0, %src1
lower v_add_nc_i16          i16  -> iadd %vdst.lo16, %src0, %src1
lower v_sub_u16_e32         u16  -> isub %vdst.lo16, %src0, %vsrc1
lower v_sub_u16_e64         u16  -> isub %vdst.lo16, %src0, %src1
lower v_sub_nc_u16          u16  -> isub %vdst.lo16, %src0, %src1
lower v_sub_i16             i16  -> isub %vdst.lo16, %src0, %src1
lower v_sub_nc_i16          i16  -> isub %vdst.lo16, %src0, %src1
lower v_subrev_u16_e32      u16  -> isub %vdst.lo16, %vsrc1, %src0
lower v_subrev_u16_e64      u16  -> isub %vdst.lo16, %src1, %src0
lower v_mul_lo_u16          u16  -> imul %vdst.lo16, %src0, %src1
lower v_mul_lo_u16_e32      u16  -> imul %vdst.lo16, %src0, %vsrc1
lower v_mul_lo_u16_e64      u16  -> imul %vdst.lo16, %src0, %src1
lower v_lshlrev_b16         b16  -> bshl %vdst.lo16, %src1, %src0
lower v_lshlrev_b16_e32     b16  -> bshl %vdst.lo16, %vsrc1, %src0
lower v_lshlrev_b16_e64     b16  -> bshl %vdst.lo16, %src1, %src0
lower v_lshrrev_b16         b16  -> bshr %vdst.lo16, %src1, %src0
lower v_lshrrev_b16_e32     b16  -> bshr %vdst.lo16, %vsrc1, %src0
lower v_lshrrev_b16_e64     b16  -> bshr %vdst.lo16, %src1, %src0
lower v_ashrrev_i16         i16  -> bsar %vdst.lo16, %src1, %src0
lower v_ashrrev_i16_e32     i16  -> bsar %vdst.lo16, %vsrc1, %src0
lower v_ashrrev_i16_e64     i16  -> bsar %vdst.lo16, %src1, %src0
lower v_and_b16             b16  -> band %vdst.lo16, %src0, %src1
lower v_or_b16              b16  -> bor  %vdst.lo16, %src0, %src1
lower v_xor_b16             b16  -> bxor %vdst.lo16, %src0, %src1
lower v_not_b16_e32         b16  -> bnot %vdst.lo16, %src0
lower v_not_b16_e64         b16  -> bnot %vdst.lo16, %src0
lower v_mov_b16_e32         b16  -> mov  %vdst.lo16, %src0
lower v_cndmask_b16         b16  -> sel  %vdst.lo16, %src1, %src0, %src2
lower v_min_i16             i16  -> imin %vdst.lo16, %src0, %src1
lower v_min_i16_e32         i16  -> imin %vdst.lo16, %src0, %vsrc1
lower v_min_i16_e64         i16  -> imin %vdst.lo16, %src0, %src1
lower v_max_i16             i16  -> imax %vdst.lo16, %src0, %src1
lower v_max_i16_e32         i16  -> imax %vdst.lo16, %src0, %vsrc1
lower v_max_i16_e64         i16  -> imax %vdst.lo16, %src0, %src1
lower v_min_u16             u16  -> imin %vdst.lo16, %src0, %src1
lower v_min_u16_e32         u16  -> imin %vdst.lo16, %src0, %vsrc1
lower v_min_u16_e64         u16  -> imin %vdst.lo16, %src0, %src1
lower v_max_u16             u16  -> imax %vdst.lo16, %src0, %src1
lower v_max_u16_e32         u16  -> imax %vdst.lo16, %src0, %vsrc1
lower v_max_u16_e64         u16  -> imax %vdst.lo16, %src0, %src1
lower v_min3_i16            i16  -> imin %t, %src0, %src1 ; imin %vdst.lo16, %t, %src2
lower v_min3_u16            u16  -> imin %t, %src0, %src1 ; imin %vdst.lo16, %t, %src2
lower v_max3_i16            i16  -> imax %t, %src0, %src1 ; imax %vdst.lo16, %t, %src2
lower v_max3_u16            u16  -> imax %t, %src0, %src1 ; imax %vdst.lo16, %t, %src2
lower v_med3_i16            i16  -> imin %t, %src0, %src1 ; imax %u, %src0, %src1 ; imin %u, %u, %src2 ; imax %vdst.lo16, %t, %u
lower v_med3_u16            u16  -> imin %t, %src0, %src1 ; imax %u, %src0, %src1 ; imin %u, %u, %src2 ; imax %vdst.lo16, %t, %u
lower v_mad_u16             u16  -> imul %t, %src0, %src1 ; iadd %vdst.lo16, %t, %src2
lower v_mad_i16             i16  -> imul %t, %src0, %src1 ; iadd %vdst.lo16, %t, %src2
lower v_mad_u32_u16         u32  -> mov %t, %src0 :u16 ; mov %u, %src1 :u16 ; imul %t, %t, %u ; iadd %vdst, %t, %src2
lower v_mad_i32_i16         i32  -> mov %t, %src0 :i16 ; mov %u, %src1 :i16 ; imul %t, %t, %u ; iadd %vdst, %t, %src2

lower v_pack_b32_f16        b32  -> bshl %t, %src0, 16 ; bshr %t, %t, 16 ; bshl %u, %src1, 16 ; bor %vdst, %t, %u

lower v_cvt_f16_f32_e32     f16  -> mov %t, %src0 :f32 ; cvt %vdst.lo16, %t
lower v_cvt_f16_f32_e64     f16  -> mov %t, %src0 :f32 ; cvt %vdst.lo16, %t
lower v_cvt_f32_f16_e32     f32  -> mov %t, %src0 :f16 ; cvt %vdst, %t
lower v_cvt_f32_f16_e64     f32  -> mov %t, %src0 :f16 ; cvt %vdst, %t
lower v_cvt_f16_i16_e32     f16  -> mov %t, %src0 :i16 ; cvt %vdst.lo16, %t
lower v_cvt_f16_i16_e64     f16  -> mov %t, %src0 :i16 ; cvt %vdst.lo16, %t
lower v_cvt_f16_u16_e32     f16  -> mov %t, %src0 :u16 ; cvt %vdst.lo16, %t
lower v_cvt_f16_u16_e64     f16  -> mov %t, %src0 :u16 ; cvt %vdst.lo16, %t
lower v_cvt_i16_f16_e32     i16  -> mov %t, %src0 :f16 ; cvt %vdst.lo16, %t
lower v_cvt_i16_f16_e64     i16  -> mov %t, %src0 :f16 ; cvt %vdst.lo16, %t
lower v_cvt_u16_f16_e32     u16  -> mov %t, %src0 :f16 ; cvt %vdst.lo16, %t
lower v_cvt_u16_f16_e64     u16  -> mov %t, %src0 :f16 ; cvt %vdst.lo16, %t
lower v_cvt_i32_i16_e32     i32  -> mov %t, %src0 :i16 ; cvt %vdst, %t
lower v_cvt_i32_i16_e64     i32  -> mov %t, %src0 :i16 ; cvt %vdst, %t
lower v_cvt_u32_u16_e32     u32  -> mov %t, %src0 :u16 ; cvt %vdst, %t
lower v_cvt_u32_u16_e64     u32  -> mov %t, %src0 :u16 ; cvt %vdst, %t

lower v_pk_add_f32          f32  when opselh = 3 -> fadd %vdst, %src0, %src1 ; fadd %vdst.hi, %src0.hi, %src1.hi
lower v_pk_mul_f32          f32  when opselh = 3 -> fmul %vdst, %src0, %src1 ; fmul %vdst.hi, %src0.hi, %src1.hi

refuse v_accvgpr_read_b32   noreg
refuse v_accvgpr_write_b32  noreg
refuse v_accvgpr_mov_b32    noreg

lower v_mfma_f32_16x16x4f32      f32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k4f32
lower v_mfma_f32_32x32x2f32      f32 -> matmul %vdst, %src0, %src1, %src2 @m32n32k2f32
lower v_mfma_f32_16x16x16f16     f32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16f16
lower v_mfma_f32_32x32x8f16      f32 -> matmul %vdst, %src0, %src1, %src2 @m32n32k8f16
lower v_mfma_f32_16x16x16bf16_1k f32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16bf16
lower v_mfma_f32_32x32x8bf16_1k  f32 -> matmul %vdst, %src0, %src1, %src2 @m32n32k8bf16
lower v_mfma_i32_16x16x16i8      i32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16i8
lower v_mfma_i32_32x32x8i8       i32 -> matmul %vdst, %src0, %src1, %src2 @m32n32k8i8

lower v_mfma_f32_16x16x4_f32     f32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k4f32
lower v_mfma_f32_32x32x2_f32     f32 -> matmul %vdst, %src0, %src1, %src2 @m32n32k2f32
lower v_mfma_f32_16x16x16_f16    f32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16f16
lower v_mfma_f32_32x32x8_f16     f32 -> matmul %vdst, %src0, %src1, %src2 @m32n32k8f16
lower v_mfma_f32_16x16x16_bf16   f32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16bf16
lower v_mfma_f32_32x32x8_bf16    f32 -> matmul %vdst, %src0, %src1, %src2 @m32n32k8bf16
lower v_mfma_i32_16x16x32_i8     i32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k32i8
lower v_mfma_i32_32x32x16_i8     i32 -> matmul %vdst, %src0, %src1, %src2 @m32n32k16i8

lower v_mov_b32_dpp                b32  -> mov %vdst, %vsrc0
lower v_mul_u32_u24_dpp            u32  -> bshl %t, %vsrc0, 8 ; bshr %t, %t, 8 ; bshl %u, %vsrc1, 8 ; bshr %u, %u, 8 ; imul %vdst, %t, %u
lower v_cvt_f32_i32_dpp            f32  -> mov %t, %vsrc0 :i32 ; cvt %vdst, %t
lower v_cvt_f32_u32_dpp            f32  -> mov %t, %vsrc0 :u32 ; cvt %vdst, %t
lower v_cvt_u32_f32_dpp            u32  -> mov %t, %vsrc0 :f32 ; cvt %vdst, %t
lower v_cvt_i32_f32_dpp            i32  -> mov %t, %vsrc0 :f32 ; cvt %vdst, %t
lower v_trunc_f32_dpp              f32  -> ftrunc %vdst, %vsrc0
lower v_ceil_f32_dpp               f32  -> fceil %vdst, %vsrc0
lower v_rndne_f32_dpp              f32  -> fround %vdst, %vsrc0
lower v_floor_f32_dpp              f32  -> ffloor %vdst, %vsrc0
lower v_exp_f32_dpp                f32  -> fexp2 %vdst, %vsrc0
lower v_log_f32_dpp                f32  -> flog2 %vdst, %vsrc0
lower v_rcp_f32_dpp                f32  -> frcp %vdst, %vsrc0
lower v_rcp_iflag_f32_dpp          f32  -> frcp %vdst, %vsrc0
lower v_rsq_f32_dpp                f32  -> fsqrt %t, %vsrc0 ; frcp %vdst, %t
lower v_sqrt_f32_dpp               f32  -> fsqrt %vdst, %vsrc0
lower v_not_b32_dpp                b32  -> bnot %vdst, %vsrc0
lower v_bfrev_b32_dpp              b32  -> bbrev %vdst, %vsrc0
lower v_ffbh_u32_dpp               u32  -> bclz %t, %vsrc0 ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_ffbl_b32_dpp               u32  -> bbrev %t, %vsrc0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_frexp_exp_i32_f32_dpp      f32  -> ffrexpe %t, %vsrc0 ; mov %vdst, %t :i32
lower v_frexp_mant_f32_dpp         f32  -> ffrexpm %vdst, %vsrc0
lower v_clz_i32_u32_dpp            u32  -> bclz %t, %vsrc0 ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_ctz_i32_b32_dpp            u32  -> bbrev %t, %vsrc0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u

lower v_cndmask_b32_dpp            b32  -> sel %vdst, %vsrc1, %vsrc0, %vcc
lower v_add_f32_dpp                f32  -> fadd %vdst, %vsrc0, %vsrc1
lower v_sub_f32_dpp                f32  -> fsub %vdst, %vsrc0, %vsrc1
lower v_subrev_f32_dpp             f32  -> fsub %vdst, %vsrc1, %vsrc0
lower v_mul_f32_dpp                f32  -> fmul %vdst, %vsrc0, %vsrc1
lower v_min_i32_dpp                i32  -> imin %vdst, %vsrc0, %vsrc1
lower v_max_i32_dpp                i32  -> imax %vdst, %vsrc0, %vsrc1
lower v_min_u32_dpp                u32  -> imin %vdst, %vsrc0, %vsrc1
lower v_max_u32_dpp                u32  -> imax %vdst, %vsrc0, %vsrc1
lower v_lshrrev_b32_dpp            b32  -> bshr %vdst, %vsrc1, %vsrc0
lower v_ashrrev_i32_dpp            i32  -> bsar %vdst, %vsrc1, %vsrc0
lower v_lshlrev_b32_dpp            b32  -> bshl %vdst, %vsrc1, %vsrc0
lower v_and_b32_dpp                b32  -> band %vdst, %vsrc0, %vsrc1
lower v_or_b32_dpp                 b32  -> bor %vdst, %vsrc0, %vsrc1
lower v_xor_b32_dpp                b32  -> bxor %vdst, %vsrc0, %vsrc1
lower v_add_co_u32_dpp             u32  -> iadd %t, %vsrc0, %vsrc1 ; cmp %vcc, %t, %vsrc0 @lt ; mov %vdst, %t
lower v_sub_co_u32_dpp             u32  -> isub %t, %vsrc0, %vsrc1 ; cmp %vcc, %vsrc0, %vsrc1 @lt ; mov %vdst, %t
lower v_subrev_co_u32_dpp          u32  -> isub %t, %vsrc1, %vsrc0 ; cmp %vcc, %vsrc1, %vsrc0 @lt ; mov %vdst, %t
lower v_addc_co_u32_dpp            u32  -> sel %u, 1, 0, %vcc ; iadd %t, %vsrc0, %vsrc1 ; cmp %vcc, %t, %vsrc0 @lt ; iadd %vdst, %t, %u ; cmp %u, %vdst, %u @lt ; bor %vcc, %vcc, %u
lower v_subb_co_u32_dpp            u32  -> sel %u, 1, 0, %vcc ; isub %t, %vsrc0, %vsrc1 ; cmp %vcc, %vsrc0, %vsrc1 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u
lower v_subbrev_co_u32_dpp         u32  -> sel %u, 1, 0, %vcc ; isub %t, %vsrc1, %vsrc0 ; cmp %vcc, %vsrc1, %vsrc0 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u
lower v_add_u32_dpp                u32  -> iadd %vdst, %vsrc0, %vsrc1
lower v_sub_u32_dpp                u32  -> isub %vdst, %vsrc0, %vsrc1
lower v_subrev_u32_dpp             u32  -> isub %vdst, %vsrc1, %vsrc0
lower v_fmac_f32_dpp               f32  -> fma %vdst, %vsrc0, %vsrc1, %vdst
lower v_add_nc_u32_dpp             u32  -> iadd %vdst, %vsrc0, %vsrc1
lower v_sub_nc_u32_dpp             u32  -> isub %vdst, %vsrc0, %vsrc1
lower v_subrev_nc_u32_dpp          u32  -> isub %vdst, %vsrc1, %vsrc0
lower v_add_co_ci_u32_dpp          u32  -> sel %u, 1, 0, %vcc ; iadd %t, %vsrc0, %vsrc1 ; cmp %vcc, %t, %vsrc0 @lt ; iadd %vdst, %t, %u ; cmp %u, %vdst, %u @lt ; bor %vcc, %vcc, %u
lower v_sub_co_ci_u32_dpp          u32  -> sel %u, 1, 0, %vcc ; isub %t, %vsrc0, %vsrc1 ; cmp %vcc, %vsrc0, %vsrc1 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u
lower v_subrev_co_ci_u32_dpp       u32  -> sel %u, 1, 0, %vcc ; isub %t, %vsrc1, %vsrc0 ; cmp %vcc, %vsrc1, %vsrc0 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u

lower v_cmp_lt_f32                 f32  -> cmp %vcc, %vsrc0, %vsrc1 @lt
lower v_cmp_eq_f32                 f32  -> cmp %vcc, %vsrc0, %vsrc1 @eq
lower v_cmp_le_f32                 f32  -> cmp %vcc, %vsrc0, %vsrc1 @le
lower v_cmp_gt_f32                 f32  -> cmp %vcc, %vsrc0, %vsrc1 @gt
lower v_cmp_lg_f32                 f32  -> cmp %vcc, %vsrc0, %vsrc1 @ne
lower v_cmp_ge_f32                 f32  -> cmp %vcc, %vsrc0, %vsrc1 @ge
lower v_cmp_o_f32                  f32  -> cmp %vcc, %vsrc0, %vsrc1 @num
lower v_cmp_u_f32                  f32  -> cmp %vcc, %vsrc0, %vsrc1 @nan
lower v_cmp_nge_f32                f32  -> cmp %vcc, %vsrc0, %vsrc1 @ltu
lower v_cmp_nlg_f32                f32  -> cmp %vcc, %vsrc0, %vsrc1 @equ
lower v_cmp_ngt_f32                f32  -> cmp %vcc, %vsrc0, %vsrc1 @leu
lower v_cmp_nle_f32                f32  -> cmp %vcc, %vsrc0, %vsrc1 @gtu
lower v_cmp_neq_f32                f32  -> cmp %vcc, %vsrc0, %vsrc1 @neu
lower v_cmp_nlt_f32                f32  -> cmp %vcc, %vsrc0, %vsrc1 @geu
lower v_cmp_lt_i32                 i32  -> cmp %vcc, %vsrc0, %vsrc1 @lt
lower v_cmp_eq_i32                 i32  -> cmp %vcc, %vsrc0, %vsrc1 @eq
lower v_cmp_le_i32                 i32  -> cmp %vcc, %vsrc0, %vsrc1 @le
lower v_cmp_gt_i32                 i32  -> cmp %vcc, %vsrc0, %vsrc1 @gt
lower v_cmp_ne_i32                 i32  -> cmp %vcc, %vsrc0, %vsrc1 @ne
lower v_cmp_ge_i32                 i32  -> cmp %vcc, %vsrc0, %vsrc1 @ge
lower v_cmp_lt_u32                 u32  -> cmp %vcc, %vsrc0, %vsrc1 @lt
lower v_cmp_eq_u32                 u32  -> cmp %vcc, %vsrc0, %vsrc1 @eq
lower v_cmp_le_u32                 u32  -> cmp %vcc, %vsrc0, %vsrc1 @le
lower v_cmp_gt_u32                 u32  -> cmp %vcc, %vsrc0, %vsrc1 @gt
lower v_cmp_ne_u32                 u32  -> cmp %vcc, %vsrc0, %vsrc1 @ne
lower v_cmp_ge_u32                 u32  -> cmp %vcc, %vsrc0, %vsrc1 @ge

lower v_mov_b32_sdwa               b32  -> mov %vdst, %vsrc0
lower v_mul_u32_u24_sdwa           u32  -> bshl %t, %vsrc0, 8 ; bshr %t, %t, 8 ; bshl %u, %vsrc1, 8 ; bshr %u, %u, 8 ; imul %vdst, %t, %u
lower v_cvt_f32_i32_sdwa           f32  -> mov %t, %vsrc0 :i32 ; cvt %vdst, %t
lower v_cvt_f32_u32_sdwa           f32  -> mov %t, %vsrc0 :u32 ; cvt %vdst, %t
lower v_cvt_u32_f32_sdwa           u32  -> mov %t, %vsrc0 :f32 ; cvt %vdst, %t
lower v_cvt_i32_f32_sdwa           i32  -> mov %t, %vsrc0 :f32 ; cvt %vdst, %t
lower v_trunc_f32_sdwa             f32  -> ftrunc %vdst, %vsrc0
lower v_ceil_f32_sdwa              f32  -> fceil %vdst, %vsrc0
lower v_rndne_f32_sdwa             f32  -> fround %vdst, %vsrc0
lower v_floor_f32_sdwa             f32  -> ffloor %vdst, %vsrc0
lower v_exp_f32_sdwa               f32  -> fexp2 %vdst, %vsrc0
lower v_log_f32_sdwa               f32  -> flog2 %vdst, %vsrc0
lower v_rcp_f32_sdwa               f32  -> frcp %vdst, %vsrc0
lower v_rcp_iflag_f32_sdwa         f32  -> frcp %vdst, %vsrc0
lower v_rsq_f32_sdwa               f32  -> fsqrt %t, %vsrc0 ; frcp %vdst, %t
lower v_sqrt_f32_sdwa              f32  -> fsqrt %vdst, %vsrc0
lower v_not_b32_sdwa               b32  -> bnot %vdst, %vsrc0
lower v_bfrev_b32_sdwa             b32  -> bbrev %vdst, %vsrc0
lower v_ffbh_u32_sdwa              u32  -> bclz %t, %vsrc0 ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_ffbl_b32_sdwa              u32  -> bbrev %t, %vsrc0 ; bclz %t, %t ; bshr %u, %t, 5 ; ineg %u, %u ; bor %vdst, %t, %u
lower v_frexp_exp_i32_f32_sdwa     f32  -> ffrexpe %t, %vsrc0 ; mov %vdst, %t :i32
lower v_frexp_mant_f32_sdwa        f32  -> ffrexpm %vdst, %vsrc0

lower v_cndmask_b32_sdwa           b32  -> sel %vdst, %vsrc1, %vsrc0, %vcc
lower v_add_f32_sdwa               f32  -> fadd %vdst, %vsrc0, %vsrc1
lower v_sub_f32_sdwa               f32  -> fsub %vdst, %vsrc0, %vsrc1
lower v_subrev_f32_sdwa            f32  -> fsub %vdst, %vsrc1, %vsrc0
lower v_mul_f32_sdwa               f32  -> fmul %vdst, %vsrc0, %vsrc1
lower v_min_i32_sdwa               i32  -> imin %vdst, %vsrc0, %vsrc1
lower v_max_i32_sdwa               i32  -> imax %vdst, %vsrc0, %vsrc1
lower v_min_u32_sdwa               u32  -> imin %vdst, %vsrc0, %vsrc1
lower v_max_u32_sdwa               u32  -> imax %vdst, %vsrc0, %vsrc1
lower v_lshrrev_b32_sdwa           b32  -> bshr %vdst, %vsrc1, %vsrc0
lower v_ashrrev_i32_sdwa           i32  -> bsar %vdst, %vsrc1, %vsrc0
lower v_lshlrev_b32_sdwa           b32  -> bshl %vdst, %vsrc1, %vsrc0
lower v_and_b32_sdwa               b32  -> band %vdst, %vsrc0, %vsrc1
lower v_or_b32_sdwa                b32  -> bor %vdst, %vsrc0, %vsrc1
lower v_xor_b32_sdwa               b32  -> bxor %vdst, %vsrc0, %vsrc1
lower v_add_co_u32_sdwa            u32  -> iadd %t, %vsrc0, %vsrc1 ; cmp %vcc, %t, %vsrc0 @lt ; mov %vdst, %t
lower v_sub_co_u32_sdwa            u32  -> isub %t, %vsrc0, %vsrc1 ; cmp %vcc, %vsrc0, %vsrc1 @lt ; mov %vdst, %t
lower v_subrev_co_u32_sdwa         u32  -> isub %t, %vsrc1, %vsrc0 ; cmp %vcc, %vsrc1, %vsrc0 @lt ; mov %vdst, %t
lower v_addc_co_u32_sdwa           u32  -> sel %u, 1, 0, %vcc ; iadd %t, %vsrc0, %vsrc1 ; cmp %vcc, %t, %vsrc0 @lt ; iadd %vdst, %t, %u ; cmp %u, %vdst, %u @lt ; bor %vcc, %vcc, %u
lower v_subb_co_u32_sdwa           u32  -> sel %u, 1, 0, %vcc ; isub %t, %vsrc0, %vsrc1 ; cmp %vcc, %vsrc0, %vsrc1 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u
lower v_subbrev_co_u32_sdwa        u32  -> sel %u, 1, 0, %vcc ; isub %t, %vsrc1, %vsrc0 ; cmp %vcc, %vsrc1, %vsrc0 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u
lower v_add_u32_sdwa               u32  -> iadd %vdst, %vsrc0, %vsrc1
lower v_sub_u32_sdwa               u32  -> isub %vdst, %vsrc0, %vsrc1
lower v_subrev_u32_sdwa            u32  -> isub %vdst, %vsrc1, %vsrc0
lower v_add_nc_u32_sdwa            u32  -> iadd %vdst, %vsrc0, %vsrc1
lower v_sub_nc_u32_sdwa            u32  -> isub %vdst, %vsrc0, %vsrc1
lower v_subrev_nc_u32_sdwa         u32  -> isub %vdst, %vsrc1, %vsrc0
lower v_add_co_ci_u32_sdwa         u32  -> sel %u, 1, 0, %vcc ; iadd %t, %vsrc0, %vsrc1 ; cmp %vcc, %t, %vsrc0 @lt ; iadd %vdst, %t, %u ; cmp %u, %vdst, %u @lt ; bor %vcc, %vcc, %u
lower v_sub_co_ci_u32_sdwa         u32  -> sel %u, 1, 0, %vcc ; isub %t, %vsrc0, %vsrc1 ; cmp %vcc, %vsrc0, %vsrc1 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u
lower v_subrev_co_ci_u32_sdwa      u32  -> sel %u, 1, 0, %vcc ; isub %t, %vsrc1, %vsrc0 ; cmp %vcc, %vsrc1, %vsrc0 @lt ; isub %vdst, %t, %u ; cmp %u, %t, %u @lt ; bor %vcc, %vcc, %u

lower v_cmp_lt_f32_sdwa            f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @lt
lower v_cmp_eq_f32_sdwa            f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @eq
lower v_cmp_le_f32_sdwa            f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @le
lower v_cmp_gt_f32_sdwa            f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @gt
lower v_cmp_lg_f32_sdwa            f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @ne
lower v_cmp_ge_f32_sdwa            f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @ge
lower v_cmp_o_f32_sdwa             f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @num
lower v_cmp_u_f32_sdwa             f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @nan
lower v_cmp_nge_f32_sdwa           f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @ltu
lower v_cmp_nlg_f32_sdwa           f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @equ
lower v_cmp_ngt_f32_sdwa           f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @leu
lower v_cmp_nle_f32_sdwa           f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @gtu
lower v_cmp_neq_f32_sdwa           f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @neu
lower v_cmp_nlt_f32_sdwa           f32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @geu
lower v_cmp_lt_i32_sdwa            i32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @lt
lower v_cmp_eq_i32_sdwa            i32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @eq
lower v_cmp_le_i32_sdwa            i32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @le
lower v_cmp_gt_i32_sdwa            i32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @gt
lower v_cmp_ne_i32_sdwa            i32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @ne
lower v_cmp_ge_i32_sdwa            i32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @ge
lower v_cmp_lt_u32_sdwa            u32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @lt
lower v_cmp_eq_u32_sdwa            u32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @eq
lower v_cmp_le_u32_sdwa            u32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @le
lower v_cmp_gt_u32_sdwa            u32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @gt
lower v_cmp_ne_u32_sdwa            u32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @ne
lower v_cmp_ge_u32_sdwa            u32  when sd = 0 -> cmp %vcc, %vsrc0, %vsrc1 @ge
lower v_cmp_eq_f16_e32      f16  -> cmp %vcc, %src0, %vsrc1 @eq
lower v_cmp_eq_f16_e64         f16   -> cmp %vdst.s, %src0, %src1 @eq
lower v_cmp_eq_i16_e32     i16   -> cmp %vcc, %src0, %vsrc1 @eq
lower v_cmp_eq_i16_e64         i16   -> cmp %vdst.s, %src0, %src1 @eq
lower v_cmp_eq_u16_e32     u16   -> cmp %vcc, %src0, %vsrc1 @eq
lower v_cmp_eq_u16_e64         u16   -> cmp %vdst.s, %src0, %src1 @eq
lower v_cmp_ge_f16_e32      f16  -> cmp %vcc, %src0, %vsrc1 @ge
lower v_cmp_ge_f16_e64         f16   -> cmp %vdst.s, %src0, %src1 @ge
lower v_cmp_ge_i16_e32     i16   -> cmp %vcc, %src0, %vsrc1 @ge
lower v_cmp_ge_i16_e64         i16   -> cmp %vdst.s, %src0, %src1 @ge
lower v_cmp_ge_u16_e32     u16   -> cmp %vcc, %src0, %vsrc1 @ge
lower v_cmp_ge_u16_e64         u16   -> cmp %vdst.s, %src0, %src1 @ge
lower v_cmp_gt_f16_e32      f16  -> cmp %vcc, %src0, %vsrc1 @gt
lower v_cmp_gt_f16_e64         f16   -> cmp %vdst.s, %src0, %src1 @gt
lower v_cmp_gt_i16_e32     i16   -> cmp %vcc, %src0, %vsrc1 @gt
lower v_cmp_gt_i16_e64         i16   -> cmp %vdst.s, %src0, %src1 @gt
lower v_cmp_gt_u16_e32     u16   -> cmp %vcc, %src0, %vsrc1 @gt
lower v_cmp_gt_u16_e64         u16   -> cmp %vdst.s, %src0, %src1 @gt
lower v_cmp_le_f16_e32      f16  -> cmp %vcc, %src0, %vsrc1 @le
lower v_cmp_le_f16_e64         f16   -> cmp %vdst.s, %src0, %src1 @le
lower v_cmp_le_i16_e32     i16   -> cmp %vcc, %src0, %vsrc1 @le
lower v_cmp_le_i16_e64         i16   -> cmp %vdst.s, %src0, %src1 @le
lower v_cmp_le_u16_e32     u16   -> cmp %vcc, %src0, %vsrc1 @le
lower v_cmp_le_u16_e64         u16   -> cmp %vdst.s, %src0, %src1 @le
lower v_cmp_lg_f16_e32      f16  -> cmp %vcc, %src0, %vsrc1 @ne
lower v_cmp_lg_f16_e64         f16   -> cmp %vdst.s, %src0, %src1 @ne
lower v_cmp_lt_f16_e32      f16  -> cmp %vcc, %src0, %vsrc1 @lt
lower v_cmp_lt_f16_e64         f16   -> cmp %vdst.s, %src0, %src1 @lt
lower v_cmp_lt_i16_e32     i16   -> cmp %vcc, %src0, %vsrc1 @lt
lower v_cmp_lt_i16_e64         i16   -> cmp %vdst.s, %src0, %src1 @lt
lower v_cmp_lt_u16_e32     u16   -> cmp %vcc, %src0, %vsrc1 @lt
lower v_cmp_lt_u16_e64         u16   -> cmp %vdst.s, %src0, %src1 @lt
lower v_cmp_ne_i16_e32     i16   -> cmp %vcc, %src0, %vsrc1 @ne
lower v_cmp_ne_i16_e64         i16   -> cmp %vdst.s, %src0, %src1 @ne
lower v_cmp_ne_u16_e32     u16   -> cmp %vcc, %src0, %vsrc1 @ne
lower v_cmp_ne_u16_e64         u16   -> cmp %vdst.s, %src0, %src1 @ne
lower v_cmp_neq_f16_e32     f16  -> cmp %vcc, %src0, %vsrc1 @neu
lower v_cmp_neq_f16_e64        f16   -> cmp %vdst.s, %src0, %src1 @neu
lower v_cmp_nge_f16_e32     f16  -> cmp %vcc, %src0, %vsrc1 @ltu
lower v_cmp_nge_f16_e64        f16   -> cmp %vdst.s, %src0, %src1 @ltu
lower v_cmp_ngt_f16_e32     f16  -> cmp %vcc, %src0, %vsrc1 @leu
lower v_cmp_ngt_f16_e64        f16   -> cmp %vdst.s, %src0, %src1 @leu
lower v_cmp_nle_f16_e32     f16  -> cmp %vcc, %src0, %vsrc1 @gtu
lower v_cmp_nle_f16_e64        f16   -> cmp %vdst.s, %src0, %src1 @gtu
lower v_cmp_nlg_f16_e32     f16  -> cmp %vcc, %src0, %vsrc1 @equ
lower v_cmp_nlg_f16_e64        f16   -> cmp %vdst.s, %src0, %src1 @equ
lower v_cmp_nlt_f16_e32     f16  -> cmp %vcc, %src0, %vsrc1 @geu
lower v_cmp_nlt_f16_e64        f16   -> cmp %vdst.s, %src0, %src1 @geu
lower v_cmp_o_f16_e32       f16  -> cmp %vcc, %src0, %vsrc1 @num
lower v_cmp_o_f16_e64          f16   -> cmp %vdst.s, %src0, %src1 @num
lower v_cmp_u_f16_e32       f16  -> cmp %vcc, %src0, %vsrc1 @nan
lower v_cmp_u_f16_e64          f16   -> cmp %vdst.s, %src0, %src1 @nan
lower v_cmpx_eq_i16_e32   i16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_i16_e32   i16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @eq ; pushexec ; andexec %vcc
lower v_cmpx_eq_i16_e64   i16   in gfx1010.. -> cmp %t, %src0, %src1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_i16_e64      i16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_eq_u16_e32   u16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_u16_e32   u16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @eq ; pushexec ; andexec %vcc
lower v_cmpx_eq_u16_e64   u16   in gfx1010.. -> cmp %t, %src0, %src1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_u16_e64      u16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_ge_i16_e32   i16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_i16_e32   i16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ge ; pushexec ; andexec %vcc
lower v_cmpx_ge_i16_e64   i16   in gfx1010.. -> cmp %t, %src0, %src1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_i16_e64      i16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ge ; pushexec ; andexec %vdst.s
lower v_cmpx_ge_u16_e32   u16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_u16_e32   u16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ge ; pushexec ; andexec %vcc
lower v_cmpx_ge_u16_e64   u16   in gfx1010.. -> cmp %t, %src0, %src1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_u16_e64      u16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ge ; pushexec ; andexec %vdst.s
lower v_cmpx_gt_i16_e32   i16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_i16_e32   i16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gt ; pushexec ; andexec %vcc
lower v_cmpx_gt_i16_e64   i16   in gfx1010.. -> cmp %t, %src0, %src1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_i16_e64      i16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gt ; pushexec ; andexec %vdst.s
lower v_cmpx_gt_u16_e32   u16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_u16_e32   u16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gt ; pushexec ; andexec %vcc
lower v_cmpx_gt_u16_e64   u16   in gfx1010.. -> cmp %t, %src0, %src1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_u16_e64      u16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gt ; pushexec ; andexec %vdst.s
lower v_cmpx_le_i16_e32   i16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @le ; pushexec ; andexec %t
lower v_cmpx_le_i16_e32   i16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @le ; pushexec ; andexec %vcc
lower v_cmpx_le_i16_e64   i16   in gfx1010.. -> cmp %t, %src0, %src1 @le ; pushexec ; andexec %t
lower v_cmpx_le_i16_e64      i16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @le ; pushexec ; andexec %vdst.s
lower v_cmpx_le_u16_e32   u16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @le ; pushexec ; andexec %t
lower v_cmpx_le_u16_e32   u16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @le ; pushexec ; andexec %vcc
lower v_cmpx_le_u16_e64   u16   in gfx1010.. -> cmp %t, %src0, %src1 @le ; pushexec ; andexec %t
lower v_cmpx_le_u16_e64      u16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @le ; pushexec ; andexec %vdst.s
lower v_cmpx_lt_i16_e32   i16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_i16_e32   i16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @lt ; pushexec ; andexec %vcc
lower v_cmpx_lt_i16_e64   i16   in gfx1010.. -> cmp %t, %src0, %src1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_i16_e64      i16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @lt ; pushexec ; andexec %vdst.s
lower v_cmpx_lt_u16_e32   u16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_u16_e32   u16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @lt ; pushexec ; andexec %vcc
lower v_cmpx_lt_u16_e64   u16   in gfx1010.. -> cmp %t, %src0, %src1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_u16_e64      u16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @lt ; pushexec ; andexec %vdst.s
lower v_cmpx_ne_i16_e32   i16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ne ; pushexec ; andexec %t
lower v_cmpx_ne_i16_e32   i16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ne ; pushexec ; andexec %vcc
lower v_cmpx_ne_i16_e64   i16   in gfx1010.. -> cmp %t, %src0, %src1 @ne ; pushexec ; andexec %t
lower v_cmpx_ne_i16_e64      i16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_ne_u16_e32   u16   in gfx1010.. -> cmp %t, %src0, %vsrc1 @ne ; pushexec ; andexec %t
lower v_cmpx_ne_u16_e32   u16   in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ne ; pushexec ; andexec %vcc
lower v_cmpx_ne_u16_e64   u16   in gfx1010.. -> cmp %t, %src0, %src1 @ne ; pushexec ; andexec %t
lower v_cmpx_ne_u16_e64      u16   in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ne ; pushexec ; andexec %vdst.s

lower v_cmpx_eq_f32_e32          f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @eq ; pushexec ; andexec %vcc
lower v_cmpx_eq_f32_e32          f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_f32_e64          f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_eq_f32_e64          f32  in gfx1010.. -> cmp %t, %src0, %src1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_f64_e32          f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @eq ; pushexec ; andexec %vcc
lower v_cmpx_eq_f64_e32          f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_f64_e64          f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_eq_f64_e64          f64  in gfx1010.. -> cmp %t, %src0, %src1 @eq ; pushexec ; andexec %t
lower v_cmpx_ge_f32_e32          f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ge ; pushexec ; andexec %vcc
lower v_cmpx_ge_f32_e32          f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_f32_e64          f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ge ; pushexec ; andexec %vdst.s
lower v_cmpx_ge_f32_e64          f32  in gfx1010.. -> cmp %t, %src0, %src1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_f64_e32          f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ge ; pushexec ; andexec %vcc
lower v_cmpx_ge_f64_e32          f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_f64_e64          f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ge ; pushexec ; andexec %vdst.s
lower v_cmpx_ge_f64_e64          f64  in gfx1010.. -> cmp %t, %src0, %src1 @ge ; pushexec ; andexec %t
lower v_cmpx_gt_f32_e32          f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gt ; pushexec ; andexec %vcc
lower v_cmpx_gt_f32_e32          f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_f32_e64          f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gt ; pushexec ; andexec %vdst.s
lower v_cmpx_gt_f32_e64          f32  in gfx1010.. -> cmp %t, %src0, %src1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_f64_e32          f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gt ; pushexec ; andexec %vcc
lower v_cmpx_gt_f64_e32          f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_f64_e64          f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gt ; pushexec ; andexec %vdst.s
lower v_cmpx_gt_f64_e64          f64  in gfx1010.. -> cmp %t, %src0, %src1 @gt ; pushexec ; andexec %t
lower v_cmpx_le_f32_e32          f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @le ; pushexec ; andexec %vcc
lower v_cmpx_le_f32_e32          f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @le ; pushexec ; andexec %t
lower v_cmpx_le_f32_e64          f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @le ; pushexec ; andexec %vdst.s
lower v_cmpx_le_f32_e64          f32  in gfx1010.. -> cmp %t, %src0, %src1 @le ; pushexec ; andexec %t
lower v_cmpx_le_f64_e32          f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @le ; pushexec ; andexec %vcc
lower v_cmpx_le_f64_e32          f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @le ; pushexec ; andexec %t
lower v_cmpx_le_f64_e64          f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @le ; pushexec ; andexec %vdst.s
lower v_cmpx_le_f64_e64          f64  in gfx1010.. -> cmp %t, %src0, %src1 @le ; pushexec ; andexec %t
lower v_cmpx_lg_f32_e32          f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ne ; pushexec ; andexec %vcc
lower v_cmpx_lg_f32_e32          f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @ne ; pushexec ; andexec %t
lower v_cmpx_lg_f32_e64          f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_lg_f32_e64          f32  in gfx1010.. -> cmp %t, %src0, %src1 @ne ; pushexec ; andexec %t
lower v_cmpx_lg_f64_e32          f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ne ; pushexec ; andexec %vcc
lower v_cmpx_lg_f64_e32          f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @ne ; pushexec ; andexec %t
lower v_cmpx_lg_f64_e64          f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_lg_f64_e64          f64  in gfx1010.. -> cmp %t, %src0, %src1 @ne ; pushexec ; andexec %t
lower v_cmpx_lt_f32_e32          f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @lt ; pushexec ; andexec %vcc
lower v_cmpx_lt_f32_e32          f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_f32_e64          f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @lt ; pushexec ; andexec %vdst.s
lower v_cmpx_lt_f32_e64          f32  in gfx1010.. -> cmp %t, %src0, %src1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_f64_e32          f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @lt ; pushexec ; andexec %vcc
lower v_cmpx_lt_f64_e32          f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_f64_e64          f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @lt ; pushexec ; andexec %vdst.s
lower v_cmpx_lt_f64_e64          f64  in gfx1010.. -> cmp %t, %src0, %src1 @lt ; pushexec ; andexec %t
lower v_cmpx_neq_f32_e32         f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @neu ; pushexec ; andexec %vcc
lower v_cmpx_neq_f32_e32         f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @neu ; pushexec ; andexec %t
lower v_cmpx_neq_f32_e64         f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @neu ; pushexec ; andexec %vdst.s
lower v_cmpx_neq_f32_e64         f32  in gfx1010.. -> cmp %t, %src0, %src1 @neu ; pushexec ; andexec %t
lower v_cmpx_neq_f64_e32         f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @neu ; pushexec ; andexec %vcc
lower v_cmpx_neq_f64_e32         f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @neu ; pushexec ; andexec %t
lower v_cmpx_neq_f64_e64         f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @neu ; pushexec ; andexec %vdst.s
lower v_cmpx_neq_f64_e64         f64  in gfx1010.. -> cmp %t, %src0, %src1 @neu ; pushexec ; andexec %t
lower v_cmpx_nge_f32_e32         f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ltu ; pushexec ; andexec %vcc
lower v_cmpx_nge_f32_e32         f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @ltu ; pushexec ; andexec %t
lower v_cmpx_nge_f32_e64         f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ltu ; pushexec ; andexec %vdst.s
lower v_cmpx_nge_f32_e64         f32  in gfx1010.. -> cmp %t, %src0, %src1 @ltu ; pushexec ; andexec %t
lower v_cmpx_nge_f64_e32         f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ltu ; pushexec ; andexec %vcc
lower v_cmpx_nge_f64_e32         f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @ltu ; pushexec ; andexec %t
lower v_cmpx_nge_f64_e64         f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ltu ; pushexec ; andexec %vdst.s
lower v_cmpx_nge_f64_e64         f64  in gfx1010.. -> cmp %t, %src0, %src1 @ltu ; pushexec ; andexec %t
lower v_cmpx_ngt_f32_e32         f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @leu ; pushexec ; andexec %vcc
lower v_cmpx_ngt_f32_e32         f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @leu ; pushexec ; andexec %t
lower v_cmpx_ngt_f32_e64         f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @leu ; pushexec ; andexec %vdst.s
lower v_cmpx_ngt_f32_e64         f32  in gfx1010.. -> cmp %t, %src0, %src1 @leu ; pushexec ; andexec %t
lower v_cmpx_ngt_f64_e32         f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @leu ; pushexec ; andexec %vcc
lower v_cmpx_ngt_f64_e32         f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @leu ; pushexec ; andexec %t
lower v_cmpx_ngt_f64_e64         f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @leu ; pushexec ; andexec %vdst.s
lower v_cmpx_ngt_f64_e64         f64  in gfx1010.. -> cmp %t, %src0, %src1 @leu ; pushexec ; andexec %t
lower v_cmpx_nle_f32_e32         f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gtu ; pushexec ; andexec %vcc
lower v_cmpx_nle_f32_e32         f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @gtu ; pushexec ; andexec %t
lower v_cmpx_nle_f32_e64         f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gtu ; pushexec ; andexec %vdst.s
lower v_cmpx_nle_f32_e64         f32  in gfx1010.. -> cmp %t, %src0, %src1 @gtu ; pushexec ; andexec %t
lower v_cmpx_nle_f64_e32         f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gtu ; pushexec ; andexec %vcc
lower v_cmpx_nle_f64_e32         f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @gtu ; pushexec ; andexec %t
lower v_cmpx_nle_f64_e64         f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gtu ; pushexec ; andexec %vdst.s
lower v_cmpx_nle_f64_e64         f64  in gfx1010.. -> cmp %t, %src0, %src1 @gtu ; pushexec ; andexec %t
lower v_cmpx_nlg_f32_e32         f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @equ ; pushexec ; andexec %vcc
lower v_cmpx_nlg_f32_e32         f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @equ ; pushexec ; andexec %t
lower v_cmpx_nlg_f32_e64         f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @equ ; pushexec ; andexec %vdst.s
lower v_cmpx_nlg_f32_e64         f32  in gfx1010.. -> cmp %t, %src0, %src1 @equ ; pushexec ; andexec %t
lower v_cmpx_nlg_f64_e32         f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @equ ; pushexec ; andexec %vcc
lower v_cmpx_nlg_f64_e32         f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @equ ; pushexec ; andexec %t
lower v_cmpx_nlg_f64_e64         f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @equ ; pushexec ; andexec %vdst.s
lower v_cmpx_nlg_f64_e64         f64  in gfx1010.. -> cmp %t, %src0, %src1 @equ ; pushexec ; andexec %t
lower v_cmpx_nlt_f32_e32         f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @geu ; pushexec ; andexec %vcc
lower v_cmpx_nlt_f32_e32         f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @geu ; pushexec ; andexec %t
lower v_cmpx_nlt_f32_e64         f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @geu ; pushexec ; andexec %vdst.s
lower v_cmpx_nlt_f32_e64         f32  in gfx1010.. -> cmp %t, %src0, %src1 @geu ; pushexec ; andexec %t
lower v_cmpx_nlt_f64_e32         f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @geu ; pushexec ; andexec %vcc
lower v_cmpx_nlt_f64_e32         f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @geu ; pushexec ; andexec %t
lower v_cmpx_nlt_f64_e64         f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @geu ; pushexec ; andexec %vdst.s
lower v_cmpx_nlt_f64_e64         f64  in gfx1010.. -> cmp %t, %src0, %src1 @geu ; pushexec ; andexec %t
lower v_cmpx_o_f32_e32           f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @num ; pushexec ; andexec %vcc
lower v_cmpx_o_f32_e32           f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @num ; pushexec ; andexec %t
lower v_cmpx_o_f32_e64           f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @num ; pushexec ; andexec %vdst.s
lower v_cmpx_o_f32_e64           f32  in gfx1010.. -> cmp %t, %src0, %src1 @num ; pushexec ; andexec %t
lower v_cmpx_o_f64_e32           f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @num ; pushexec ; andexec %vcc
lower v_cmpx_o_f64_e32           f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @num ; pushexec ; andexec %t
lower v_cmpx_o_f64_e64           f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @num ; pushexec ; andexec %vdst.s
lower v_cmpx_o_f64_e64           f64  in gfx1010.. -> cmp %t, %src0, %src1 @num ; pushexec ; andexec %t
lower v_cmpx_u_f32_e32           f32  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @nan ; pushexec ; andexec %vcc
lower v_cmpx_u_f32_e32           f32  in gfx1010.. -> cmp %t, %src0, %vsrc1 @nan ; pushexec ; andexec %t
lower v_cmpx_u_f32_e64           f32  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @nan ; pushexec ; andexec %vdst.s
lower v_cmpx_u_f32_e64           f32  in gfx1010.. -> cmp %t, %src0, %src1 @nan ; pushexec ; andexec %t
lower v_cmpx_u_f64_e32           f64  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @nan ; pushexec ; andexec %vcc
lower v_cmpx_u_f64_e32           f64  in gfx1010.. -> cmp %t, %src0, %vsrc1 @nan ; pushexec ; andexec %t
lower v_cmpx_u_f64_e64           f64  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @nan ; pushexec ; andexec %vdst.s
lower v_cmpx_u_f64_e64           f64  in gfx1010.. -> cmp %t, %src0, %src1 @nan ; pushexec ; andexec %t

lower v_cmpx_eq_f16_e32          f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @eq ; pushexec ; andexec %vcc
lower v_cmpx_eq_f16_e32          f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @eq ; pushexec ; andexec %t
lower v_cmpx_eq_f16_e64          f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_eq_f16_e64          f16  in gfx1010.. -> cmp %t, %src0, %src1 @eq ; pushexec ; andexec %t
lower v_cmpx_ge_f16_e32          f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ge ; pushexec ; andexec %vcc
lower v_cmpx_ge_f16_e32          f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @ge ; pushexec ; andexec %t
lower v_cmpx_ge_f16_e64          f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ge ; pushexec ; andexec %vdst.s
lower v_cmpx_ge_f16_e64          f16  in gfx1010.. -> cmp %t, %src0, %src1 @ge ; pushexec ; andexec %t
lower v_cmpx_gt_f16_e32          f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gt ; pushexec ; andexec %vcc
lower v_cmpx_gt_f16_e32          f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @gt ; pushexec ; andexec %t
lower v_cmpx_gt_f16_e64          f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gt ; pushexec ; andexec %vdst.s
lower v_cmpx_gt_f16_e64          f16  in gfx1010.. -> cmp %t, %src0, %src1 @gt ; pushexec ; andexec %t
lower v_cmpx_le_f16_e32          f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @le ; pushexec ; andexec %vcc
lower v_cmpx_le_f16_e32          f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @le ; pushexec ; andexec %t
lower v_cmpx_le_f16_e64          f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @le ; pushexec ; andexec %vdst.s
lower v_cmpx_le_f16_e64          f16  in gfx1010.. -> cmp %t, %src0, %src1 @le ; pushexec ; andexec %t
lower v_cmpx_lg_f16_e32          f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ne ; pushexec ; andexec %vcc
lower v_cmpx_lg_f16_e32          f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @ne ; pushexec ; andexec %t
lower v_cmpx_lg_f16_e64          f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_lg_f16_e64          f16  in gfx1010.. -> cmp %t, %src0, %src1 @ne ; pushexec ; andexec %t
lower v_cmpx_lt_f16_e32          f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @lt ; pushexec ; andexec %vcc
lower v_cmpx_lt_f16_e32          f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @lt ; pushexec ; andexec %t
lower v_cmpx_lt_f16_e64          f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @lt ; pushexec ; andexec %vdst.s
lower v_cmpx_lt_f16_e64          f16  in gfx1010.. -> cmp %t, %src0, %src1 @lt ; pushexec ; andexec %t
lower v_cmpx_neq_f16_e32         f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @neu ; pushexec ; andexec %vcc
lower v_cmpx_neq_f16_e32         f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @neu ; pushexec ; andexec %t
lower v_cmpx_neq_f16_e64         f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @neu ; pushexec ; andexec %vdst.s
lower v_cmpx_neq_f16_e64         f16  in gfx1010.. -> cmp %t, %src0, %src1 @neu ; pushexec ; andexec %t
lower v_cmpx_nge_f16_e32         f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @ltu ; pushexec ; andexec %vcc
lower v_cmpx_nge_f16_e32         f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @ltu ; pushexec ; andexec %t
lower v_cmpx_nge_f16_e64         f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @ltu ; pushexec ; andexec %vdst.s
lower v_cmpx_nge_f16_e64         f16  in gfx1010.. -> cmp %t, %src0, %src1 @ltu ; pushexec ; andexec %t
lower v_cmpx_ngt_f16_e32         f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @leu ; pushexec ; andexec %vcc
lower v_cmpx_ngt_f16_e32         f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @leu ; pushexec ; andexec %t
lower v_cmpx_ngt_f16_e64         f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @leu ; pushexec ; andexec %vdst.s
lower v_cmpx_ngt_f16_e64         f16  in gfx1010.. -> cmp %t, %src0, %src1 @leu ; pushexec ; andexec %t
lower v_cmpx_nle_f16_e32         f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @gtu ; pushexec ; andexec %vcc
lower v_cmpx_nle_f16_e32         f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @gtu ; pushexec ; andexec %t
lower v_cmpx_nle_f16_e64         f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @gtu ; pushexec ; andexec %vdst.s
lower v_cmpx_nle_f16_e64         f16  in gfx1010.. -> cmp %t, %src0, %src1 @gtu ; pushexec ; andexec %t
lower v_cmpx_nlg_f16_e32         f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @equ ; pushexec ; andexec %vcc
lower v_cmpx_nlg_f16_e32         f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @equ ; pushexec ; andexec %t
lower v_cmpx_nlg_f16_e64         f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @equ ; pushexec ; andexec %vdst.s
lower v_cmpx_nlg_f16_e64         f16  in gfx1010.. -> cmp %t, %src0, %src1 @equ ; pushexec ; andexec %t
lower v_cmpx_nlt_f16_e32         f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @geu ; pushexec ; andexec %vcc
lower v_cmpx_nlt_f16_e32         f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @geu ; pushexec ; andexec %t
lower v_cmpx_nlt_f16_e64         f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @geu ; pushexec ; andexec %vdst.s
lower v_cmpx_nlt_f16_e64         f16  in gfx1010.. -> cmp %t, %src0, %src1 @geu ; pushexec ; andexec %t
lower v_cmpx_o_f16_e32           f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @num ; pushexec ; andexec %vcc
lower v_cmpx_o_f16_e32           f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @num ; pushexec ; andexec %t
lower v_cmpx_o_f16_e64           f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @num ; pushexec ; andexec %vdst.s
lower v_cmpx_o_f16_e64           f16  in gfx1010.. -> cmp %t, %src0, %src1 @num ; pushexec ; andexec %t
lower v_cmpx_u_f16_e32           f16  in gfx900..gfx942 -> cmp %vcc, %src0, %vsrc1 @nan ; pushexec ; andexec %vcc
lower v_cmpx_u_f16_e32           f16  in gfx1010.. -> cmp %t, %src0, %vsrc1 @nan ; pushexec ; andexec %t
lower v_cmpx_u_f16_e64           f16  in gfx900..gfx942 -> cmp %vdst.s, %src0, %src1 @nan ; pushexec ; andexec %vdst.s
lower v_cmpx_u_f16_e64           f16  in gfx1010.. -> cmp %t, %src0, %src1 @nan ; pushexec ; andexec %t

lower v_cmp_f_f16_e32            u32  -> cmp %vcc, 0, 0 @ne
lower v_cmp_f_f16_e64            u32  -> cmp %vdst.s, 0, 0 @ne
lower v_cmp_f_f32_e32            u32  -> cmp %vcc, 0, 0 @ne
lower v_cmp_f_f32_e64            u32  -> cmp %vdst.s, 0, 0 @ne
lower v_cmp_f_f64_e32            u32  -> cmp %vcc, 0, 0 @ne
lower v_cmp_f_f64_e64            u32  -> cmp %vdst.s, 0, 0 @ne
lower v_cmp_f_i16_e32            u32  -> cmp %vcc, 0, 0 @ne
lower v_cmp_f_i16_e64            u32  -> cmp %vdst.s, 0, 0 @ne
lower v_cmp_f_i32_e32            u32  -> cmp %vcc, 0, 0 @ne
lower v_cmp_f_i32_e64            u32  -> cmp %vdst.s, 0, 0 @ne
lower v_cmp_f_i64_e32            u32  -> cmp %vcc, 0, 0 @ne
lower v_cmp_f_i64_e64            u32  -> cmp %vdst.s, 0, 0 @ne
lower v_cmp_f_u16_e32            u32  -> cmp %vcc, 0, 0 @ne
lower v_cmp_f_u16_e64            u32  -> cmp %vdst.s, 0, 0 @ne
lower v_cmp_f_u32_e32            u32  -> cmp %vcc, 0, 0 @ne
lower v_cmp_f_u32_e64            u32  -> cmp %vdst.s, 0, 0 @ne
lower v_cmp_f_u64_e32            u32  -> cmp %vcc, 0, 0 @ne
lower v_cmp_f_u64_e64            u32  -> cmp %vdst.s, 0, 0 @ne
lower v_cmp_t_f16_e32            u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_t_f16_e64            u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_t_f32_e32            u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_t_f32_e64            u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_t_f64_e32            u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_t_f64_e64            u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_t_i16_e32            u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_t_i16_e64            u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_t_i32_e32            u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_t_i32_e64            u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_t_i64_e32            u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_t_i64_e64            u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_t_u16_e32            u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_t_u16_e64            u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_t_u32_e32            u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_t_u32_e64            u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_t_u64_e32            u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_t_u64_e64            u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_tru_f16_e32          u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_tru_f16_e64          u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_tru_f32_e32          u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_tru_f32_e64          u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmp_tru_f64_e32          u32  -> cmp %vcc, 0, 0 @eq
lower v_cmp_tru_f64_e64          u32  -> cmp %vdst.s, 0, 0 @eq
lower v_cmpx_f_f16_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @ne ; pushexec ; andexec %vcc
lower v_cmpx_f_f16_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_f16_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_f_f16_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_f32_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @ne ; pushexec ; andexec %vcc
lower v_cmpx_f_f32_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_f32_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_f_f32_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_f64_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @ne ; pushexec ; andexec %vcc
lower v_cmpx_f_f64_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_f64_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_f_f64_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_i16_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @ne ; pushexec ; andexec %vcc
lower v_cmpx_f_i16_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_f_i32_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @ne ; pushexec ; andexec %vcc
lower v_cmpx_f_i32_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_i32_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_f_i32_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_i64_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @ne ; pushexec ; andexec %vcc
lower v_cmpx_f_i64_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_i64_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_f_i64_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_u16_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @ne ; pushexec ; andexec %vcc
lower v_cmpx_f_u16_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_f_u32_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @ne ; pushexec ; andexec %vcc
lower v_cmpx_f_u32_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_u32_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_f_u32_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_u64_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @ne ; pushexec ; andexec %vcc
lower v_cmpx_f_u64_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_f_u64_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @ne ; pushexec ; andexec %vdst.s
lower v_cmpx_f_u64_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @ne ; pushexec ; andexec %t
lower v_cmpx_t_f16_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_f16_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_f32_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_f32_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_f64_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_f64_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_i16_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @eq ; pushexec ; andexec %vcc
lower v_cmpx_t_i16_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_t_i32_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @eq ; pushexec ; andexec %vcc
lower v_cmpx_t_i32_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_i32_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_t_i32_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_i64_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @eq ; pushexec ; andexec %vcc
lower v_cmpx_t_i64_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_i64_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_t_i64_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_u16_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @eq ; pushexec ; andexec %vcc
lower v_cmpx_t_u16_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_t_u32_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @eq ; pushexec ; andexec %vcc
lower v_cmpx_t_u32_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_u32_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_t_u32_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_u64_e32           u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @eq ; pushexec ; andexec %vcc
lower v_cmpx_t_u64_e32           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_t_u64_e64           u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_t_u64_e64           u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_tru_f16_e32         u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @eq ; pushexec ; andexec %vcc
lower v_cmpx_tru_f16_e32         u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_tru_f16_e64         u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_tru_f16_e64         u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_tru_f32_e32         u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @eq ; pushexec ; andexec %vcc
lower v_cmpx_tru_f32_e32         u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_tru_f32_e64         u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_tru_f32_e64         u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_tru_f64_e32         u32  in gfx900..gfx942 -> cmp %vcc, 0, 0 @eq ; pushexec ; andexec %vcc
lower v_cmpx_tru_f64_e32         u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t
lower v_cmpx_tru_f64_e64         u32  in gfx900..gfx942 -> cmp %vdst.s, 0, 0 @eq ; pushexec ; andexec %vdst.s
lower v_cmpx_tru_f64_e64         u32  in gfx1010.. -> cmp %t, 0, 0 @eq ; pushexec ; andexec %t

lower v_cmp_class_f32_e32   f32  -> fclass %vcc, %src0, %vsrc1
lower v_cmp_class_f32_e64   f32  -> fclass %vdst.s, %src0, %src1
lower v_cmp_class_f64_e32   f64  -> fclass %vcc, %src0, %vsrc1
lower v_cmp_class_f64_e64   f64  -> fclass %vdst.s, %src0, %src1
lower v_cmp_class_f16_e32   f16  -> fclass %vcc, %src0, %vsrc1
lower v_cmp_class_f16_e64   f16  -> fclass %vdst.s, %src0, %src1

lower v_cmpx_class_f32_e32  f32  in gfx900..gfx942 -> fclass %vcc, %src0, %vsrc1 ; pushexec ; andexec %vcc
lower v_cmpx_class_f64_e32  f64  in gfx900..gfx942 -> fclass %vcc, %src0, %vsrc1 ; pushexec ; andexec %vcc
lower v_cmpx_class_f16_e32  f16  in gfx900..gfx942 -> fclass %vcc, %src0, %vsrc1 ; pushexec ; andexec %vcc
lower v_cmpx_class_f32_e64  f32  in gfx900..gfx942 -> fclass %vdst.s, %src0, %src1 ; pushexec ; andexec %vdst.s
lower v_cmpx_class_f64_e64  f64  in gfx900..gfx942 -> fclass %vdst.s, %src0, %src1 ; pushexec ; andexec %vdst.s
lower v_cmpx_class_f16_e64  f16  in gfx900..gfx942 -> fclass %vdst.s, %src0, %src1 ; pushexec ; andexec %vdst.s
lower v_cmpx_class_f32_e32  f32  in gfx1010.. -> fclass %t, %src0, %vsrc1 ; pushexec ; andexec %t
lower v_cmpx_class_f64_e32  f64  in gfx1010.. -> fclass %t, %src0, %vsrc1 ; pushexec ; andexec %t
lower v_cmpx_class_f16_e32  f16  in gfx1010.. -> fclass %t, %src0, %vsrc1 ; pushexec ; andexec %t
lower v_cmpx_class_f32_e64  f32  in gfx1010.. -> fclass %t, %src0, %src1 ; pushexec ; andexec %t
lower v_cmpx_class_f64_e64  f64  in gfx1010.. -> fclass %t, %src0, %src1 ; pushexec ; andexec %t
lower v_cmpx_class_f16_e64  f16  in gfx1010.. -> fclass %t, %src0, %src1 ; pushexec ; andexec %t

lower v_pk_add_f16       f16 when opselh = 3 -> fadd %t, %src0, %src1 ; fadd %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_mul_f16       f16 when opselh = 3 -> fmul %t, %src0, %src1 ; fmul %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_add_u16       u16 when opselh = 3 -> iadd %t, %src0, %src1 ; iadd %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_add_i16       i16 when opselh = 3 -> iadd %t, %src0, %src1 ; iadd %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_sub_u16       u16 when opselh = 3 -> isub %t, %src0, %src1 ; isub %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_sub_i16       i16 when opselh = 3 -> isub %t, %src0, %src1 ; isub %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_mul_lo_u16    u16 when opselh = 3 -> imul %t, %src0, %src1 ; imul %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_min_i16       i16 when opselh = 3 -> imin %t, %src0, %src1 ; imin %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_max_i16       i16 when opselh = 3 -> imax %t, %src0, %src1 ; imax %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_min_u16       u16 when opselh = 3 -> imin %t, %src0, %src1 ; imin %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_max_u16       u16 when opselh = 3 -> imax %t, %src0, %src1 ; imax %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_lshlrev_b16   b16 when opselh = 3 -> bshl %t, %src1, %src0 ; bshl %u, %src1.hi16, %src0.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_lshrrev_b16   b16 when opselh = 3 -> bshr %t, %src1, %src0 ; bshr %u, %src1.hi16, %src0.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_ashrrev_i16   i16 when opselh = 3 -> bsar %t, %src1, %src0 ; bsar %u, %src1.hi16, %src0.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_min_f16       f16 mod ieee when opselh = 3 -> fminnum %t, %src0, %src1 ; fminnum %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32
lower v_pk_max_f16       f16 mod ieee when opselh = 3 -> fmaxnum %t, %src0, %src1 ; fmaxnum %u, %src0.hi16, %src1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %vdst, %t, %u :b32

refuse v_pk_min_f16      numsnan
refuse v_pk_max_f16      numsnan
refuse v_pk_min_num_f16  numsnan
refuse v_pk_max_num_f16  numsnan

refuse v_mad_f32            madround
refuse v_mad_f16            madround
refuse v_mad_legacy_f32     madround
refuse v_mad_legacy_f16     madround
refuse v_madmk_f32          madround
refuse v_madak_f32          madround
refuse v_madmk_f16          madround
refuse v_madak_f16          madround
refuse v_mac_f32_e32        madround
refuse v_mac_f32_e64        madround
refuse v_mac_f16_e32        madround
refuse v_mac_f16_e64        madround
refuse v_mad_legacy_i16     madround
refuse v_mad_legacy_u16     madround

refuse v_minimum_f16        numprop
refuse v_minimum_f32        numprop
refuse v_minimum_f64        numprop
refuse v_maximum_f16        numprop
refuse v_maximum_f32        numprop
refuse v_maximum_f64        numprop
refuse v_minimum3_f16       numprop
refuse v_minimum3_f32       numprop
refuse v_maximum3_f16       numprop
refuse v_maximum3_f32       numprop
refuse v_minimummaximum_f16 numprop
refuse v_minimummaximum_f32 numprop
refuse v_maximumminimum_f16 numprop
refuse v_maximumminimum_f32 numprop
refuse v_pk_minimum_f16     numprop
refuse v_pk_maximum_f16     numprop
refuse s_minimum_f16        numprop
refuse s_minimum_f32        numprop
refuse s_maximum_f16        numprop
refuse s_maximum_f32        numprop

refuse v_sin_f32_e32        turnarg
refuse v_sin_f32_e64        turnarg
refuse v_cos_f32_e32        turnarg
refuse v_cos_f32_e64        turnarg
refuse v_sin_f16_e32        turnarg
refuse v_sin_f16_e64        turnarg
refuse v_cos_f16_e32        turnarg
refuse v_cos_f16_e64        turnarg

refuse v_div_fixup_f16      divhelp
refuse v_trig_preop_f64     divhelp

lower v_wmma_f32_16x16x16_f16   f32 mod w32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16f16r32
lower v_wmma_f32_16x16x16_f16   f32 mod w64 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16f16r64
lower v_wmma_f32_16x16x16_bf16  f32 mod w32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16bf16r32
lower v_wmma_f32_16x16x16_bf16  f32 mod w64 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16bf16r64
lower v_wmma_i32_16x16x16_iu8   i32 mod w32 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16i8r32
lower v_wmma_i32_16x16x16_iu8   i32 mod w64 -> matmul %vdst, %src0, %src1, %src2 @m16n16k16i8r64

refuse v_wmma_f32_16x16x16_f16   matwave
refuse v_wmma_f32_16x16x16_bf16  matwave
refuse v_wmma_i32_16x16x16_iu8   matwave
refuse v_wmma_f16_16x16x16_f16   matacc
refuse v_wmma_bf16_16x16x16_bf16 matacc
refuse v_wmma_i32_16x16x16_iu4   mattype

refuse @mai                 nomatrix
refuse @vop3p               packhalf
refuse @vop1dpp             dpplane
refuse @vop2dpp             dpplane
refuse @vopcdpp             dpplane
refuse @vop1dpp8            dpplane
refuse @vop2dpp8            dpplane
refuse @vopcdpp8            dpplane
refuse @vop1sdwa            subdword
refuse @vop2sdwa            subdword
refuse @vopcsdwa            subdword
