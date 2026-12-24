# Tensix to Lingua. Names IR operations only, never a host.
#
# Only the SFPU lowers, and the two instructions that do nothing.
#
# Tensix is a dataflow engine. Most of what it does is configure hardware
# state machines rather than compute anything, so MOP, MOP_CFG, REPLAY, the
# unpackers, the packers, the matrix engine and the whole configuration unit
# have nothing honest to say in an IR built around lanes and values. They
# all refuse by name.
#
# NOP and DMANOP are the exception to the exception. They compute nothing and
# they configure nothing, they consume a slot and a cycle, and an IR with no
# timing model says all of that with nop. SFPNOP already did. They refused
# until tscan counted them: the library pads a hazard with a NOP, so a run of
# SFPU work that lowers whole was failing on the padding between it.
#
# The SFPU is the exception. Thirty two lanes of thirty two bits, working
# lanewise. That's just a wave. Its arithmetic is what this file is about.
#
# The register file is LReg, seventeen entries of thirty two lanes.
#
# 0 to 7 are the general purpose ones. 8, 9, 10 and 15 are read only and
# hold 0.8373, zero, 1.0 and twice the lane index, so a rule naming one of
# those gets a constant, not a register. 11 to 14 are only writable by
# SFPCONFIG, 16 only by SFPLOADMACRO, so naming either refuses. A
# destination outside 0 to 7 refuses too, which is what the VD < 8 guard in
# the hardware model says.
#
# A mod is the modifier field, written as m and its decimal value. Comes out
# of instr_mod1 if the instruction has one, instr_mod0 otherwise.
#
# I left it as numbers rather than names. The same value means different
# things on different instructions, and a name table would have to live in
# C.
#
# If the instruction also carries imm12_math and its sign bit is set, the
# mod picks up a .n. That's how SFPSHFT tells left from right: the hardware
# reads the direction off the sign of the amount, and the amount is an
# immediate, so we know it here rather than at run time.
#
# The rules aren't split by architecture. Wormhole B0 rejects the modifier
# values Blackhole added, so a Wormhole instruction carrying one isn't
# something an assembler would emit. Nothing here checks that. idk if it
# should.
#
# EXEC is the interesting bit.
#
# The SFPU keeps a per lane LaneFlags bit and a per lane stack of them, and
# IsLaneEnabled reads LaneFlags once UseLaneFlagsForLaneEnable is set.
#
# SFPSETCC writes the comparison into LaneFlags, but only inside the lane
# enabled test. So a lane that was already off stays off, and the new mask
# is the old mask and the comparison. That's andexec, not a predicate. Took
# me a while to see it.
#
# SFPPUSHC with a nought modifier is pushexec. SFPPOPC with a nought
# modifier is popexec. Which means two SFPSETCC in a row AND for free, and
# that's how sfpi builds a greater-than out of a GTE0 and an NE0 without
# needing anything else.
#
# SFPCOMPC is the else. It sets LaneFlags to the saved mask and not the
# current one, so it is elseexec, one step. It used to be a pop, a push and
# an andexec of a complement taken before the pop, which is the shape the
# IR could say at the time and was wrong: bnot is gated, so the lanes it
# had to be right in were the ones not running it.
#
# SFPENCC still refuses, and the reason has moved. Widening EXEC is
# something the IR can say now and allexec is the word for it. What a rule
# cannot say is which SFPENCC this is: the answer turns on Imm2, which is a
# field beside the modifier rather than the modifier itself, and the EC
# forms toggle UseLaneFlagsForLaneEnable, which is state nothing here
# carries. So the mnemonic keeps its refusal until a rule can ask both.
#
# SFPMUL and SFPADD are both SFPMAD.
#
# All three encode four register fields, and the assembler writes LReg 9 or
# LReg 10 into whichever slot the instruction doesn't use. So one a times b
# plus c rule covers all three, and the identity comes out of the constant
# register rather than the opcode.
#
# The multiply and the add are partially fused, not fully fused, so fma is
# as close as the IR gets and the low bits will differ from the hardware.
# SFPMULI adds a literal zero afterwards, which turns a negative zero
# positive. fmul doesn't.
#
# SFPADDI and SFPMULI take their immediate as bfloat16, which is just the
# top half of an fp32. So imm16_math reaches a rule as the fp32 constant it
# denotes rather than as sixteen bits wanting a shift. A rule carries one
# type for all its steps, so building that constant with a shift inside a
# float rule was never on the table.
#
# SFPLOAD and SFPSTORE lower now, and this is the part worth spelling out,
# because they look like memory and aren't.
#
# They move between LReg and Dst, the matrix engine's destination register
# file, 1024 rows of 16 columns. One instruction moves all 32 lanes at once.
# The row is Addr with its low two bits cleared plus the lane over eight.
# The column is twice the low three bits of the lane, plus one when Addr has
# bit 1 set. So the immediate isn't an address. It's a group of four rows
# and a choice of even or odd columns.
#
# What stopped them was Addr, which is the immediate plus
# DEST_TARGET_REG_CFG_MATH_Offset plus the thread's Dst RWC plus
# DEST_REGW_BASE_Base plus the low two bits of the stack pointer offset.
# Four terms, and only the first is in the instruction.
#
# So the device state is modelled, in spec/ttx/state.spec. Thirty-nine
# fields, one line per field per architecture, carrying the bank and the
# index, shift and mask the field occupies. Four banks, because the hardware
# has four and they have different writers.
#
# thd is ThreadConfig, one bank per Tensix thread, written by SETC16 and by
# nothing else. cfg is Config, thread agnostic, written by WRCFG, RMWCIB and
# STREAMWRCFG. rwc is the addressing counters, moved by SETRWC, INCRWC and
# by the AddrMod every matrix and vector instruction carries. lan is the per
# lane SFPU configuration, written by SFPCONFIG.
#
# The indices are not in the ISA documentation. They come from
# cfg_defines.h, which tt-metal generates from the hardware description, and
# that is the second half of the source line. They differ per architecture,
# so ADDR_MOD_DST_SEC0 is thread word 23 on Wormhole and 28 on Blackhole,
# and eight fields exist on Blackhole and not Wormhole.
#
# Every field has a known bit and every field starts unknown. Nothing is
# assumed to be zero, including the fields nobody ever writes. An address
# that wants a field it hasn't been told refuses with nostate and names the
# field, which is the whole point of doing it this way rather than picking
# sensible defaults.
#
# The writers, and how exactly each one is followed.
#
# SETC16 is exact. It writes one sixteen bit ThreadConfig word from an
# immediate, and since the table holds every modelled field's index, a write
# to an index the table doesn't name provably cannot disturb one it does.
#
# WRCFG is not, and can't be. Its value comes from a Tensix GPR, and this
# doesn't model GPRs. Worse, writing anything at all to STATE_RESET_EN zeroes
# the whole bank, and STATE_RESET_EN isn't an index the table holds, so a
# WRCFG to an index that looks harmless might not be. Any WRCFG therefore
# puts the entire Config bank back to unknown. CFGSHIFTMASK and STREAMWRCFG
# go the same way.
#
# RMWCIB is exact, and it's the one that matters, because it's how ckernel's
# cfg_reg_rmw_tensix writes most things. It read-modify-writes one byte of
# one Config word with an immediate mask and an immediate value, and the
# documentation says explicitly that this is the writer that does not trigger
# the reset. A field the byte covers entirely gets its new value outright. A
# field the byte covers in part keeps its known bit only if it had one.
#
# SETRWC and INCRWC are exact, off the functional models. Neither has a page
# in the Blackhole tree; the Wormhole pages are what this is built from, and
# assembly.yaml gives byte identical encodings for both architectures.
#
# The AddrMod is the awkward one. SFPLOAD and SFPSTORE apply one after they
# run, so the Dst RWC moves under you and the next one needs to know by how
# much. That comes from ADDR_MOD_DST_SEC and ADDR_MOD_BIAS_SEC, eight of
# each, and those are ThreadConfig, so SETC16 sets them and we follow it. If
# the selected pair isn't known the counters go to unknown and the load
# itself still happens, which is the right order: the address it used was
# sound, and the next one refuses.
#
# Wormhole picks the section with two instruction bits plus four when either
# ExtraAddrModBit or ADDR_MOD_SET_Base is set. Blackhole widened the field
# to three bits and dropped ADDR_MOD_SET_Base out of cfg_defines.h entirely,
# so the field is the index. I've inferred that rather than read it, because
# the Blackhole tree has no RWCs page. The argument is that three bits reach
# all eight sections and an extra bit would have nothing left to select, and
# the register genuinely isn't there any more. Still an inference.
#
# The row remap is free, which surprised me. Blackhole's Adj16 and both
# architectures' Adj32 shuffle the row index around, and the row is a
# constant base plus the lane over eight. But the lane term only ever
# occupies bits nought and one, and every shuffle passes those two bits
# straight through. So the remap applies to the constant at translation time
# and the emitted code never sees it.
#
# Formats. instr_mod0 picks one of sixteen, and the two directions disagree
# about four of them, so state.spec carries a load pair and a store pair for
# each. Seven load and eight store lower. bf16, fp32, int32, uint16, lo16,
# hi16, zero and the two sixteen bit halves cover what the kernel library
# actually asks for.
#
# fp16 refuses because ReadFP16 branches on ENABLE_FP16A_INF, which is lane
# configuration, and this would be told it before it could lower. The sign
# magnitude conversions refuse on arithmetic, the same reason SFPSETEXP does.
# INT32_ALL refuses because it ignores the lane enable, and an operation
# that writes lanes that are off is not something this IR can say, which is
# the SFPENCC problem wearing another hat.
#
# The default format resolves rather than refusing. Mod nought is SRCB,
# which reads ALU_ACC_CTRL_SFPU_Fp32_enabled and then the backend SrcB
# format, both of which are now modelled, so it comes out as fp32 or bf16
# and refuses only when it lands on fp16.
#
# Where Dst lives on the host is one more launch value, sreg acc. The IR
# can't say Dst, so it says accumulator, which is what every vendor with a
# matrix unit calls the same register file. It reads a pointer out of the
# launch block exactly the way slab does, and the x86 runner supplies one if
# nothing else has. src/dev/lt_tdev.c is the thing that should: it owns the
# 32 KiB and the three threads' worth of configuration, and it is where a
# launch says what the code before this block left behind.
#
# Which splits the kernels cleanly in two, and it is worth being exact about
# which half is which.
#
# A kernel can set DEST_TARGET_REG_CFG_MATH_Offset, because that is SETC16,
# and it can set and increment its Dst RWC, because those are SETRWC and
# INCRWC. Those are precisely what the kernel library does: set_dst_write_addr
# and dest_section_flip are SETC16 of that one word, and inc_dst_addr is a
# SETRWC. So a kernel that moves its own Dst base around now translates, and
# that was the case the last note said could not.
#
# What a kernel cannot do is establish the base. DEST_REGW_BASE_Base is
# Config, so only WRCFG reaches it, and WRCFG is opaque. In fact nothing in
# tt-llk or tt-metal ever writes it, so it sits at whatever reset left there,
# and the launch has to say what that is. Same for DEST_SP_BASE_Base, the Sp
# counter, the two DEST_ACCESS_CFG bits and all five LaneConfig fields.
#
# The state id belongs on that second list too. Config has two banks and
# CFG_STATE_ID_StateID picks which one an instruction reads, so a Config
# field is only worth anything alongside the bank it came from. An address
# wants it known, and a SETC16 that moves it drops the whole Config bank.
#
# So the honest summary is that a kernel supplies the offset and the launch
# supplies the base, and both have to be present. A block with no launch
# state refuses even if it configures itself, and a block that runs a WRCFG
# at an index we hold goes back to refusing from that point on.
#
# Going the other way.
#
# The SFPU back end can spill now, and only when told where. lt_uspil takes
# a window: a first immediate, a slot count, and an AddrMod index whose Dst
# effect is nil. Slots sit two apart, because bit one of Addr picks the
# column parity, so consecutive immediates two apart are disjoint cells.
# Without a window a ninth live value still refuses with nohreg, which is
# right, because the back end has no more idea where Dst is than the front
# end did.
#
# Spills go out at INT32_ALL rather than INT32, and that is not a
# performance choice. Everything else obeys the lane enable, so a spill
# inside a narrowed mask would drop the lanes that were switched off and the
# reload would bring back rubbish. INT32_ALL is the one mode that ignores
# the mask. On Wormhole that is all it does. On Blackhole it also moves the
# SFPU stack pointer by SFPU_STACK_Incr, which would walk the addresses out
# from under a non-LIFO allocator, so lt_uspil refuses on Blackhole unless
# the host declares that increment zero.
#
# The victim is the register whose last use is furthest away, which is
# Belady over a straight line block and therefore optimal, which is a nicer
# thing to be able to say than it sounds. There is still no reload-free
# rematerialisation of constants, and there should be.
#
# SFPDIVP2, SFPSETEXP, SFPSETMAN and SFPSETSGN used to refuse on arithmetic.
# Each one inserts a field into an fp32 while taking the rest from another
# register, which is a mask and a shift on each half and an or to join them,
# and that was five steps against a ceiling of four. The ceiling is seven
# now, so all four lower.
#
# Two shapes do it. Sign and mantissa sit at the ends of the word, so a
# shift out and back clears everything else and the two halves or together
# in five. The exponent is in the middle and needs the other one: build the
# new field, xor it against the old word, mask the difference down to bits
# 23 to 30 with a shift left and two shifts back, and xor that into the
# original. Seven steps and one temporary, and it never has to name the
# 0x7f800000 a rule cannot spell.
#
# The immediate form of SFPSETSGN was called worse than the register form
# because the sign it writes is a bit of the immediate and a rule can't
# branch on an immediate. It doesn't have to branch. The bit is a value, so
# it masks and shifts into place like anything else.
#
# SFPDIVP2's adding mode still refuses. It leaves infinity and NaN alone,
# which is a compare and a select on top of the seven, and it wraps the
# exponent where every other route saturates.
#
# SFPGT and SFPLE refuse on the same budget, and this time it really is the
# budget. Their order treats the operand as sign magnitude, with -NaN below
# -Inf, and getting to an ordinary signed compare means xoring each operand
# with its own sign broadcast first. That broadcast is a bsar, a bshr and a
# bxor, three steps an operand, so six of the seven are gone before the
# compare. The IR has every word this needs and a rule cannot hold them.
#
# SFPMUL24 refuses because its documented behaviour is only clean when the
# third operand is zero, and a rule can't demand that a register slot names
# LReg 9. Its indirect modes take the register index out of the low bits of
# LReg 7, which is a register the lowering cannot name either.
#
# SFPMAD's indirect modes refuse, and of the four families the scanner ranked
# this is the one that cannot be done rather than the one nobody had done.
# Above mod three the A register index, the destination index, or both come
# out of the low four bits of LReg 7, per lane, so which register the
# instruction reads is a value rather than a field. That is SFPMUL24's
# refusal wearing the same hat and it takes the same code. SFPADD and SFPMUL
# point at the same functional model and refuse the same way.
#
# All four uses in the corpus are SFPLOADMACRO instruction templates that
# SFPCONFIG writes, so they are not executed where they sit either.
#
# SFPCAST's first mode lowers, and it is a cvt with the sign taken off and
# put back. The hardware normalises the magnitude itself and rounds to
# nearest with ties to even, which is what cvt already means, so the
# magnitude goes through cvt and the sign bit is ored onto what comes out.
# Zero falls out right without help: a magnitude of nought converts to +0.0
# and the sign bit makes it -0.0, which is the Sign plus nought the model
# spells. Its stochastic mode is the PRNG and refuses with the rest of them.
#
# Mod three is the other direction, two's complement to sign magnitude, and
# that is a negate, a sign bit and a select. Blackhole only.
#
# SFPSHFT with no immediate takes the amount out of a register and reads the
# direction off its sign at run time. The immediate forms settle that at
# translation time and this one cannot, so both shifts happen and a select
# picks. Seven steps, and the predicate has to live somewhere for the last of
# them, so it goes in the destination once both shifts have read it and
# before the select writes over it. Aliasing is why it goes there last and
# not first: lreg_c and lreg_dest are allowed to name the same register.
#
# SFPEXEXP's condition code modes lower. The exponent comes out the way it
# already did and the sign of it becomes the lane flag, which is andexec for
# the reason SFPSETCC is: the write sits inside the lane enabled test. The
# complement bit on its own is not, because with nothing setting the flag
# first it complements whatever the block before left there, so eight and
# nine refuse with badexec beside SFPENCC.
#
# The reciprocal mode of SFPARECIP lowers to frcp, on the same footing as
# mufu on the NVIDIA side. It's an approximation either way and the IR has
# no word for a particular one. Its exponential mode doesn't lower, because
# it takes the exponential of the magnitude and then reattaches the sign,
# which isn't exp.
#
# SFPTRANSP, SFPLUT and SFPLUTFP32 refuse on shape. The first transposes
# four registers at once, and the register a lane reads from depends on the
# lane, so no amount of shuffle says it. The last two index a table by the
# magnitude of LReg 3 and read a whole register group.
#
# SFPSWAP and SFPSHFT2 came off that list, in part.
#
# SFPSWAP writes two destinations, which sounded like the end of it and is
# not, because a rule is a sequence and the register file is not in single
# assignment. Its unconditional mode is three movs through a temporary and
# it lowers. Everything above that mode is a lanewise minimum and maximum in
# the sign magnitude total order, which is the sign broadcast SFPGT wants
# twice over and then two selects, so it refuses on length rather than on
# shape.
#
# The mode is not all of it. ENABLE_DEST_INDEX turns the swap into a
# different one, on LReg 4 to 7 chosen by the low bits of the operands, so
# the rule is only right while that bit is nought. It is LaneConfig, it is
# in state.spec, and the launch is what supplies it, so SFPSWAP asks the
# same question SFPLOAD asks and refuses with nostate when nobody answered.
# That check is in C because a rule cannot carry a condition on device
# state, which is the same reason SFPLOAD is in C.
#
# A swap naming LReg 8 to 10 or 15 on one side reads a constant and writes
# nowhere, and the rule reproduces that for free: the constant register
# resolves to a fresh value each time it is named, so the write lands on
# something nothing reads.
#
# SFPSHFT2 has seven modes and two of them are a lane rotate and a lane
# shift, one place, within each group of eight. Those are shuffle, and the
# lane a shuffle reads is arithmetic on the lane index, which sreg lane
# gives us. The rotate is six steps and the shift is six with a select for
# the lane that falls off the end.
#
# Its other five refuse. Three of them shuffle LReg 0 to 3 among themselves,
# which is four destinations a rule cannot name. The lanewise shift takes
# its source register out of the low four bits of the immediate field, and
# so does the immediate shift, and a rule turns an immediate into a number
# rather than into a register.
#
# SFP_STOCH_RND refuses, though not for the reason this file used to give.
# Only its mode 1 comes out of the hardware PRNG. Modes 0 and 2 force the
# PRNG bits to a constant and are perfectly deterministic, so determinism is
# not what stops us. Mode 0 is nearest with ties AWAY from zero, which the
# IR has no word for and which sfpi misnames RND_EVEN. Mode 2 is toward
# zero, is new in Blackhole, and the ISA document says it sometimes rounds
# away from zero instead. A rounding the vendor documents as wrong is not a
# rounding we can offer. See SFPSTOCHRND_FloatFloat.md, and the failing
# values in SFPSTOCHRND_FloatInt.md.
#
# There is a second reason and it is the harder one. RoundingMode is its own
# two bit field and not the modifier, so a rule cannot see it, and a rule that
# lowered the deterministic modes would be lowering the PRNG one to the same
# thing. Doing it in C the way SFPCONFIG is done would answer that, and then
# the arithmetic is still eleven or twelve steps for the float flavours,
# because a denormal goes to positive zero and a NaN goes to an infinity of
# the same sign, and each of those is a compare and a select on top of the
# rounding. So it stays refused, and the twelve most common call sites in
# tt-llk are FP32_TO_FP16B at RoundingMode nought, which is where to start if
# anyone picks it up.
# The read-from-special mode of SFPMOV refuses because it reads configuration
# rather than a value. The all-lanes-enabled mode of SFPMOV refuses because it
# runs outside EXEC.
#
# SFPCONFIG used to refuse alongside them and no longer does, and the reason
# is that config_dest says which piece of configuration is being written and
# fourteen of its sixteen values write something nothing here can see.
#
# 0 to 8 are LoadMacroConfig, which only SFPLOADMACRO reads and SFPLOADMACRO
# refuses. 9 and 10 do nothing, and the documentation says so in as many
# words. 11 to 14 write LReg 11 to 14, which a rule cannot name, so a rule
# cannot read back what was put there. That leaves 15, which writes
# LaneConfig, and LaneConfig carries ROW_MASK, and ROW_MASK is the first term
# of IsLaneEnabled. Turning a row of eight lanes off outside a push, or back
# on, is a mask nothing in the IR names, ROW_MASK being a row of eight and
# not the wave, so 15 refuses with badexec and the other fifteen lower to
# nothing at all.
#
# Which is a real instruction lowering to no IR, and that is the right shape
# rather than a convenient one. Every effect it has is either on state
# spec/ttx/state.spec models or on state nothing downstream may read, and the
# five LaneConfig fields the model does hold only go back to unknown when
# config_dest is 15, because that is the only value that reaches them. This
# is in C for the same reason SFPLOAD is: a rule dispatches on the modifier
# and the deciding field here is not the modifier.
#
# SFPLOADMACRO refuses, and it refuses twice over.
#
# Its body is LoadMacroConfig: up to four instructions taken from templates
# SFPCONFIG wrote, with a per sub-unit delay and a per sub-unit choice between
# counting cycles and counting issued instructions. None of that is modelled
# and modelling it would not be enough, because the four do not run here. They
# run on a later cycle, and an instruction the thread issues to the same
# sub-unit on that cycle is silently discarded. An IR built out of values in
# program order has no word for a side effect that arrives three cycles later
# and eats whatever it lands on. So the refusal is nomacro and it is permanent
# rather than pending a wider state model.
#
# It is also the largest hole in tests/tcover.sh and almost none of it is
# reachable, which is worth writing down because the number says otherwise.
# Of the 128 call sites in tt-llk, 124 sit in the arm of an #ifdef
# DISABLE_SFPLOADMACRO that compiles only when the macro path is wanted, and
# the other arm of the same conditional is a plain SFPLOAD, SFPMAD,
# SFP_STOCH_RND, SFPSHFT and SFPSTORE sequence doing the same arithmetic. The
# remaining 4 are in init_reduce_max_min, inside an lltt::record<NoExec>, so
# they are being written into the replay buffer rather than executed, and
# REPLAY refuses by name anyway. Build tt-llk with DISABLE_SFPLOADMACRO
# defined and the corpus is 1914 uses with 4 of them SFPLOADMACRO; build it
# without and it is 2331 with 128. tcover counts both arms of every such
# conditional, so its 2536 is the union of two builds and not the instruction
# mix of either.
#
# The define is not tt-llk's. tt-metal's rtoptions reads
# TT_METAL_DISABLE_SFPLOADMACRO out of the environment and jit_build adds
# -DDISABLE_SFPLOADMACRO to every kernel compile when it is set, and the thing
# that sets it is ttsim, Tenstorrent's own simulator, unconditionally. So the
# plain arm exists because their simulator does not run SFPLOADMACRO either,
# and refusing it puts us where they already are.
#
# Three sources, and the source line below names the first.
#
# The Tenstorrent ISA documentation is the primary one, a markdown file per
# instruction with a functional model in C. The other two are Tenstorrent's
# own compiler, and I read those as a check rather than as a statement: sfpi
# itself at sfpi@2dcc0b7736a9519f47d75a955f67f3233fcdbf74, and the machine
# description its gcc carries at
# sfpi-gcc@c66c85160977e490a6525fcd3fb2ea6782ca014a, in
# gcc/config/riscv/tt/rvtt-bh.md and rvtt-wh.md.
#
# The machine description is the better of the two, because it holds the
# assembler templates and so says what actually reaches the encoding. I
# found it late, after I'd already written down three things I'd only
# inferred. So this next bit is me going back and checking my own homework.
#
# It settles all three.
#
# SFPMUL emits "%x1, %x2, L9" and SFPADD emits "L10, %x1, %x2". So both
# really are SFPMAD with a constant register dropped into the unused slot,
# and all four register fields are encoded.
#
# SFPSHFT emits its immediate forms as "%0, L0, %2, %3 | 1" and "%0, %x1,
# %2, %3 | 5". So bit nought set means the amount is the immediate. That's
# the functional model, and not the reading sfpi_constants.h suggests when
# it names bit nought SFPSHFT_MOD1_SHIFT_LREGC. Nothing in sfpi ever passes
# that constant. The compiler ORs the bit in itself.
#
# And SFPCOMPC emits with no operands at all, so its unused register field
# is nought and the rule below can ask for that.
#
# One disagreement is left standing and I've gone with the documentation.
# SFPCAST_MOD1_SM32_TO_INT32 in sfpi sits at the value the documentation
# calls SFPCAST_MOD1_INT32_ABS. And the documentation says why: that
# encoding was meant to convert, and a hardware bug makes it take an
# absolute value instead. Absolute value is what the rule states.
# Going the other way.
#
# Tensix is now a host as well, in src/be/sfpu, and this is the only ISA here
# with both halves. Everything below is the guest direction and nothing in
# the back end reads it, but the two are inverses and the reasoning is shared,
# so the back end's part of it is written down here rather than in the C.
#
# Straight line only. The SFPU has no branch, so br, brc and call refuse, and
# exit and ret are accepted at the end of a block and emit nothing.
#
# SFPAND, SFPOR, SFPXOR and SFPIADD write the register they read, so a three
# address IR operation costs an SFPMOV in front unless the allocator has
# already put the answer where the first operand was. SFPIADD with a six
# computes lreg_c minus the destination, so a subtraction puts its operands
# in the other order.
#
# fadd is SFPADD with LReg 10 in the src_a slot and fmul is SFPMUL with LReg
# 9 in the src_c slot, which is what the sfpi-gcc templates quoted above
# emit. So the constant slots are read off Tenstorrent's own compiler rather
# than guessed. It does mean an emitted multiply is a multiply and then a
# literal zero, which is not fmul at negative zero, and that shows up as an
# fma when the block comes back through the front end.
#
# A constant is SFPLOADI with a two for sixteen bits, a four for a small
# negative, and a nought then a ten for a full thirty two.
#
# EXEC inverts cleanly. pushexec is SFPPUSHC and popexec is SFPPOPC, both
# with a nought, and elseexec is SFPCOMPC. andexec is SFPSETCC. A cmp
# against a constant zero, in one of the four modes SFPSETCC has, read once
# and only by an andexec, becomes that modifier, and the cmp and its zero
# emit nothing at all. Any other cmp refuses, because the SFPU has nowhere
# to put a comparison except the lane flags.
#
# SFPARECIP is Blackhole only and refuses on Wormhole.
#
# A shift is SFPSHFT once the count has settled, and the back end folds
# constants forward as it walks so that the band against 31 this file emits
# on the way in comes back out as an immediate on the way out. Left is a
# positive immediate and right is a negative one, because the hardware reads
# the direction off the sign, which is the same fact the guest direction uses
# and the reason both halves are written down together. Arithmetic right is
# Blackhole only, so bsar refuses on Wormhole. A count that is not a constant
# refuses: the SFPU would want it negated first and there is no register to
# negate it in.
#
# ineg is SFPIADD with a six against LReg 9, which is nought minus the
# destination. Not SFPMOV with a one, which flips the sign bit and is a
# sign magnitude negation.
#
# fadd against a constant whose low sixteen bits are nought is SFPADDI, since
# a bfloat16 immediate is the top half of an fp32 and such a constant is
# exactly that half with nothing lost. It is the same partially fused multiply
# and add SFPADD is, with the literal in the multiplicand slot instead of
# LReg 10, so the answer is the same to the bit and one register and up to two
# SFPLOADI go away. Eight registers is not many and this is where they come
# back from. Any other constant goes the long way.
#
# A shift left immediately followed by a shift right, on a value nothing else
# reads, is a bitfield extract, and the SFPU has exactly two of those.
# Left one then right twenty-four is the raw exponent byte, which is SFPEXEXP
# with a one, and left nine then right nine is the mantissa, which is SFPEXMAN
# with a one. Both are the functional model verbatim rather than a
# rearrangement of it. The pair is also what this file emits on the way in, so
# those two round trip now, and no other pair of counts is folded because no
# other pair has an instruction.
#
# SFPSWAP does not emit and it is the largest thing that does not, so here is
# why. Its unconditional mode is a swap and no IR operation is a swap. Every
# mode above it is a lanewise minimum and maximum in the sign magnitude total
# order, where -NaN sits below -Inf and -0 sits below +0. The IR says fmin is
# x < y ? x : y, so fmin(1.0, NaN) is NaN and SFPSWAP hands back 1.0, and the
# two zeroes part company as well. It is a min and a max, it is not this IR's
# min and max, and the fixups that would close the gap are longer than the
# thing they fix.
#
# SFPSHFT2 does not emit either. Its two lanewise modes are shuffle, and the
# whole lane class refuses on nowave above, so the back end never reaches an
# operation that would want one.
#
# SFPSETSGN does not emit and this one is a missing word rather than a missing
# instruction. It takes the sign from one register and the exponent and
# mantissa from another, which is copysign, and the IR has no copysign. The
# five step chain above is one spelling of it and a mask and an or is another,
# and a back end that matched either would be matching a spelling. Widening
# the IR is the fix and it is not a fix that belongs in this file.
#
# arg does not emit, and it is worth saying that it is a limit of the machine
# rather than a lowering nobody wrote. An SFPU instruction takes its operands
# from LRegs, from immediates in its own word, and from Dst at an immediate
# address. There is no scalar unit, no addressing register and no path from L1
# into the coprocessor except through Dst, so there is nowhere for the launch
# block to arrive. It also is not what stops a kernel. A saxpy block refuses
# sixteen times here and arg is only the first four: gid.x, lsz.x and lid.x
# have no register, imul has no instruction, and br and brc have no branch at
# all. Give arg an answer and the block still refuses twelve times.
#
# imax over a value and its own ineg is SFPCAST with a two, which the
# documentation says was meant to convert and takes an absolute value
# instead. It is exactly imax(x, -x), INT32_MIN included, so the back end
# folds the pair rather than refusing imax. Blackhole only, and the shape is
# the one SFPABS and SFPCAST emit on the way in, so that round trips.
#
# sreg lane is LReg 15 shifted right by one, LReg 15 holding twice the lane
# index in every lane. No other launch value reaches here.
#
# cvt refuses, and not for want of an instruction. SFPCAST converts a sign
# magnitude integer to fp32, and SFPCAST with a three converts two's
# complement to sign magnitude, so the pair is a cvt i32 to f32 for every
# input but one. INT32_MIN has no sign magnitude spelling, the conversion
# hands back sign magnitude -0, and the second cast turns that into -0.0f
# where the answer is -2147483648.0f. One wrong value out of four billion,
# with no Tensix here to catch it, is not a lowering.
#
# The whole lane class refuses on nowave, and that refusal used to say the
# fold wanted registers it could not spare. That was wrong, or at least it
# was the smaller of two reasons.
#
# The hardware is there. SFPSHFT2 with a three rotates each group of eight
# lanes right by one, so seven of those and seven folds reduce a row. Four
# movs into LReg 0 to 3, one SFPTRANSP and three folds reduce the four rows
# against each other, because a transpose of four copies of the same vector
# leaves register i holding row i broadcast everywhere. Twenty-one
# instructions and no cleverness.
#
# What stops it is the lane enable. Every cross-lane instruction here gates
# the write and not the read. SFPSHFT2 reads its neighbour's register
# whether or not that lane is enabled, and so does SFPTRANSP. The IR says a
# lane whose EXEC bit is clear contributes the operation's identity, and to
# make that true you have to write the identity into lanes that are off,
# which is the one thing a narrowed mask forbids. SFPCOMPC reaches the lanes
# off in the current mask and on in the saved one, and nothing reaches the
# rest.
#
# Nor can the back end prove the mask is full and skip the problem. Depth
# tracks SFPPUSHC and SFPPOPC, but SFPSETCC narrows without pushing, and a
# block inherits whatever LaneFlags the block before it left.
#
# shuffle and readlane have no hardware at all, since neither cross-lane
# instruction takes a lane index. ballot and readexec want a lane's bit at
# its own position, which is a variable shift by sreg lane and now within
# reach, but the fold on top of it is the same fold.
#
# So nowave stands, and it stands on the identity rule rather than on a
# register budget.
#
# Which makes a round trip that needs no hardware and no other tool. Emit a
# block, decode it with the front end, lower it back, and run both. They
# answer the same, and tests/tsfpu.c is where that happens.

isa     ttx
format  lower
source  tt-isa-documentation@9600a914b59e03ed4a8701aa22aba145a58ead6f

lower NOP        none            -> nop
lower DMANOP     none            -> nop
lower SFPNOP     none            -> nop

lower SFPMOV     b32  mod m0     -> mov  %lreg_dest, %lreg_c
lower SFPMOV     f32  mod m1     -> fneg %lreg_dest, %lreg_c

lower SFPABS     f32  mod m1     -> fabs %lreg_dest, %lreg_c
lower SFPABS     i32  mod m0     -> ineg %t, %lreg_c ; imax %lreg_dest, %lreg_c, %t

lower SFPNOT     b32  mod m0     -> bnot %lreg_dest, %lreg_c
lower SFPAND     b32  mod m0     -> band %lreg_dest, %lreg_dest, %lreg_c
lower SFPOR      b32  mod m0     -> bor  %lreg_dest, %lreg_dest, %lreg_c
lower SFPXOR     b32  mod m0     -> bxor %lreg_dest, %lreg_dest, %lreg_c

lower SFPLZ      u32  mod m0     -> bclz %lreg_dest, %lreg_c
lower SFPLZ      u32  mod m2     -> bclz %lreg_dest, %lreg_c ; cmp %t, %lreg_c, 0 @ne ; andexec %t
lower SFPLZ      u32  mod m4     -> bshl %t, %lreg_c, 1 ; bshr %u, %t, 1 ; bclz %lreg_dest, %u
lower SFPLZ      u32  mod m10    -> bclz %lreg_dest, %lreg_c ; cmp %t, %lreg_c, 0 @eq ; andexec %t

lower SFPIADD    i32  mod m0     -> iadd %lreg_dest, %lreg_c, %lreg_dest ; cmp %t, %lreg_dest, 0 @lt ; andexec %t
lower SFPIADD    i32  mod m1     -> iadd %lreg_dest, %lreg_c, %imm12_math ; cmp %t, %lreg_dest, 0 @lt ; andexec %t
lower SFPIADD    i32  mod m1.n   -> iadd %lreg_dest, %lreg_c, %imm12_math ; cmp %t, %lreg_dest, 0 @lt ; andexec %t
lower SFPIADD    i32  mod m2     -> isub %lreg_dest, %lreg_c, %lreg_dest ; cmp %t, %lreg_dest, 0 @lt ; andexec %t
lower SFPIADD    i32  mod m4     -> iadd %lreg_dest, %lreg_c, %lreg_dest
lower SFPIADD    i32  mod m5     -> iadd %lreg_dest, %lreg_c, %imm12_math
lower SFPIADD    i32  mod m5.n   -> iadd %lreg_dest, %lreg_c, %imm12_math
lower SFPIADD    i32  mod m6     -> isub %lreg_dest, %lreg_c, %lreg_dest
lower SFPIADD    i32  mod m8     -> iadd %lreg_dest, %lreg_c, %lreg_dest ; cmp %t, %lreg_dest, 0 @ge ; andexec %t
lower SFPIADD    i32  mod m9     -> iadd %lreg_dest, %lreg_c, %imm12_math ; cmp %t, %lreg_dest, 0 @ge ; andexec %t
lower SFPIADD    i32  mod m9.n   -> iadd %lreg_dest, %lreg_c, %imm12_math ; cmp %t, %lreg_dest, 0 @ge ; andexec %t
lower SFPIADD    i32  mod m10    -> isub %lreg_dest, %lreg_c, %lreg_dest ; cmp %t, %lreg_dest, 0 @ge ; andexec %t

lower SFPSHFT    u32  mod m0     -> band %t, %lreg_c, 31 ; bshl %t, %lreg_dest, %t ; ineg %u, %lreg_c :i32 ; band %u, %u, 31 ; bshr %u, %lreg_dest, %u ; cmp %lreg_dest, %lreg_c, 0 @ge :i32 ; sel %lreg_dest, %t, %u, %lreg_dest
lower SFPSHFT    u32  mod m0.n   -> band %t, %lreg_c, 31 ; bshl %t, %lreg_dest, %t ; ineg %u, %lreg_c :i32 ; band %u, %u, 31 ; bshr %u, %lreg_dest, %u ; cmp %lreg_dest, %lreg_c, 0 @ge :i32 ; sel %lreg_dest, %t, %u, %lreg_dest
lower SFPSHFT    u32  mod m2     -> band %t, %lreg_c, 31 ; bshl %t, %lreg_dest, %t ; ineg %u, %lreg_c :i32 ; band %u, %u, 31 ; bsar %u, %lreg_dest, %u :i32 ; cmp %lreg_dest, %lreg_c, 0 @ge :i32 ; sel %lreg_dest, %t, %u, %lreg_dest
lower SFPSHFT    u32  mod m2.n   -> band %t, %lreg_c, 31 ; bshl %t, %lreg_dest, %t ; ineg %u, %lreg_c :i32 ; band %u, %u, 31 ; bsar %u, %lreg_dest, %u :i32 ; cmp %lreg_dest, %lreg_c, 0 @ge :i32 ; sel %lreg_dest, %t, %u, %lreg_dest
lower SFPSHFT    u32  mod m1     -> band %t, %imm12_math, 31 ; bshl %lreg_dest, %lreg_dest, %t
lower SFPSHFT    u32  mod m1.n   -> ineg %t, %imm12_math ; band %u, %t, 31 ; bshr %lreg_dest, %lreg_dest, %u
lower SFPSHFT    u32  mod m3     -> band %t, %imm12_math, 31 ; bshl %lreg_dest, %lreg_dest, %t
lower SFPSHFT    i32  mod m3.n   -> ineg %t, %imm12_math ; band %u, %t, 31 ; bsar %lreg_dest, %lreg_dest, %u
lower SFPSHFT    u32  mod m5     -> band %t, %imm12_math, 31 ; bshl %lreg_dest, %lreg_c, %t
lower SFPSHFT    u32  mod m5.n   -> ineg %t, %imm12_math ; band %u, %t, 31 ; bshr %lreg_dest, %lreg_c, %u
lower SFPSHFT    u32  mod m7     -> band %t, %imm12_math, 31 ; bshl %lreg_dest, %lreg_c, %t
lower SFPSHFT    i32  mod m7.n   -> ineg %t, %imm12_math ; band %u, %t, 31 ; bsar %lreg_dest, %lreg_c, %u

lower SFPADDI    f32  mod m0     -> fadd %lreg_dest, %imm16_math, %lreg_dest
lower SFPADDI    f32  mod m2     -> fneg %t, %lreg_dest ; fadd %lreg_dest, %imm16_math, %t
lower SFPMULI    f32  mod m0     -> fmul %lreg_dest, %imm16_math, %lreg_dest
lower SFPMULI    f32  mod m2     -> fneg %t, %lreg_dest ; fmul %lreg_dest, %imm16_math, %t

lower SFPMAD     f32  mod m0     -> fma %lreg_dest, %lreg_src_a, %lreg_src_b, %lreg_src_c
lower SFPMAD     f32  mod m1     -> fneg %t, %lreg_src_a ; fma %lreg_dest, %t, %lreg_src_b, %lreg_src_c
lower SFPMAD     f32  mod m2     -> fneg %t, %lreg_src_c ; fma %lreg_dest, %lreg_src_a, %lreg_src_b, %t
lower SFPMAD     f32  mod m3     -> fneg %t, %lreg_src_a ; fneg %u, %lreg_src_c ; fma %lreg_dest, %t, %lreg_src_b, %u
lower SFPADD     f32  mod m0     -> fma %lreg_dest, %lreg_src_a, %lreg_src_b, %lreg_src_c
lower SFPADD     f32  mod m1     -> fneg %t, %lreg_src_a ; fma %lreg_dest, %t, %lreg_src_b, %lreg_src_c
lower SFPADD     f32  mod m2     -> fneg %t, %lreg_src_c ; fma %lreg_dest, %lreg_src_a, %lreg_src_b, %t
lower SFPADD     f32  mod m3     -> fneg %t, %lreg_src_a ; fneg %u, %lreg_src_c ; fma %lreg_dest, %t, %lreg_src_b, %u
lower SFPMUL     f32  mod m0     -> fma %lreg_dest, %lreg_src_a, %lreg_src_b, %lreg_src_c
lower SFPMUL     f32  mod m1     -> fneg %t, %lreg_src_a ; fma %lreg_dest, %t, %lreg_src_b, %lreg_src_c
lower SFPMUL     f32  mod m2     -> fneg %t, %lreg_src_c ; fma %lreg_dest, %lreg_src_a, %lreg_src_b, %t
lower SFPMUL     f32  mod m3     -> fneg %t, %lreg_src_a ; fneg %u, %lreg_src_c ; fma %lreg_dest, %t, %lreg_src_b, %u

lower SFPEXEXP   i32  mod m0     -> bshl %t, %lreg_c, 1 ; bshr %t, %t, 24 ; isub %u, %t, 64 ; isub %lreg_dest, %u, 63
lower SFPEXEXP   u32  mod m1     -> bshl %t, %lreg_c, 1 ; bshr %lreg_dest, %t, 24
lower SFPEXEXP   i32  mod m2     -> bshl %t, %lreg_c, 1 ; bshr %t, %t, 24 ; isub %u, %t, 64 ; isub %lreg_dest, %u, 63 ; cmp %t, %lreg_dest, 0 @lt ; andexec %t
lower SFPEXEXP   i32  mod m3     -> bshl %t, %lreg_c, 1 ; bshr %lreg_dest, %t, 24 ; cmp %t, %lreg_dest, 0 @lt ; andexec %t
lower SFPEXEXP   i32  mod m10    -> bshl %t, %lreg_c, 1 ; bshr %t, %t, 24 ; isub %u, %t, 64 ; isub %lreg_dest, %u, 63 ; cmp %t, %lreg_dest, 0 @ge ; andexec %t
lower SFPEXEXP   i32  mod m11    -> bshl %t, %lreg_c, 1 ; bshr %lreg_dest, %t, 24 ; cmp %t, %lreg_dest, 0 @ge ; andexec %t

lower SFPEXMAN   u32  mod m0     -> bshl %t, %lreg_c, 9 ; bshr %u, %t, 9 ; bshl %t, 1, 23 ; bor %lreg_dest, %u, %t
lower SFPEXMAN   u32  mod m1     -> bshl %t, %lreg_c, 9 ; bshr %lreg_dest, %t, 9

lower SFPSETCC   i32  mod m0     -> cmp %t, %lreg_c, 0 @lt ; andexec %t
lower SFPSETCC   i32  mod m1     -> band %t, %imm12_math, 1 ; cmp %u, %t, 0 @ne ; andexec %u
lower SFPSETCC   i32  mod m2     -> cmp %t, %lreg_c, 0 @ne ; andexec %t
lower SFPSETCC   i32  mod m4     -> cmp %t, %lreg_c, 0 @ge ; andexec %t
lower SFPSETCC   i32  mod m6     -> cmp %t, %lreg_c, 0 @eq ; andexec %t
lower SFPSETCC   i32  mod m8     -> andexec 0

lower SFPPUSHC   none mod m0     -> pushexec
lower SFPPOPC    none mod m0     -> popexec
lower SFPCOMPC   none mod m0     -> elseexec

lower SFPLOADI   u32  mod m0     -> bshl %lreg_ind, %imm16, 16
lower SFPLOADI   u32  mod m2     -> mov  %lreg_ind, %imm16
lower SFPLOADI   i32  mod m4     -> bshl %t, %imm16, 16 ; bsar %lreg_ind, %t, 16
lower SFPLOADI   u32  mod m8     -> bshl %t, %lreg_ind, 16 ; bshr %u, %t, 16 ; bshl %t, %imm16, 16 ; bor %lreg_ind, %t, %u
lower SFPLOADI   u32  mod m10    -> bshr %t, %lreg_ind, 16 ; bshl %u, %t, 16 ; bor %lreg_ind, %u, %imm16

lower SFPCAST    f32  mod m0     -> bshl %t, %lreg_src_c, 1 :i32 ; bshr %t, %t, 1 :i32 ; cvt %u, %t ; bshr %lreg_dest, %lreg_src_c, 31 :u32 ; bshl %lreg_dest, %lreg_dest, 31 :u32 ; bor %lreg_dest, %lreg_dest, %u :u32
lower SFPCAST    i32  mod m2     -> ineg %t, %lreg_src_c ; imax %lreg_dest, %lreg_src_c, %t
lower SFPCAST    i32  mod m3     -> ineg %t, %lreg_src_c ; bshr %u, %lreg_src_c, 31 :u32 ; bshl %u, %u, 31 :u32 ; bor %t, %t, %u :u32 ; cmp %u, %lreg_src_c, 0 @lt ; sel %lreg_dest, %t, %lreg_src_c, %u :u32

lower SFPARECIP  f32  mod m0     -> frcp %lreg_dest, %lreg_c

lower SFPSWAP    b32  mod m0     -> mov %t, %lreg_dest ; mov %lreg_dest, %lreg_src_c ; mov %lreg_src_c, %t

lower SFPSETSGN  u32  mod m0     -> bshr %t, %lreg_dest, 31 ; bshl %t, %t, 31 ; bshl %u, %lreg_c, 1 ; bshr %u, %u, 1 ; bor %lreg_dest, %t, %u
lower SFPSETSGN  u32  mod m1     -> band %t, %imm12_math, 1 ; bshl %t, %t, 31 ; bshl %u, %lreg_c, 1 ; bshr %u, %u, 1 ; bor %lreg_dest, %t, %u

lower SFPSETMAN  u32  mod m0     -> bshr %t, %lreg_c, 23 ; bshl %t, %t, 23 ; bshl %u, %lreg_dest, 9 ; bshr %u, %u, 9 ; bor %lreg_dest, %t, %u
lower SFPSETMAN  u32  mod m0.n   -> bshr %t, %lreg_c, 23 ; bshl %t, %t, 23 ; bshl %u, %lreg_dest, 9 ; bshr %u, %u, 9 ; bor %lreg_dest, %t, %u
lower SFPSETMAN  u32  mod m1     -> bshr %t, %lreg_c, 23 ; bshl %t, %t, 23 ; bshl %u, %imm12_math, 20 ; bshr %u, %u, 9 ; bor %lreg_dest, %t, %u
lower SFPSETMAN  u32  mod m1.n   -> bshr %t, %lreg_c, 23 ; bshl %t, %t, 23 ; bshl %u, %imm12_math, 20 ; bshr %u, %u, 9 ; bor %lreg_dest, %t, %u

lower SFPSETEXP  u32  mod m0     -> bshl %t, %lreg_dest, 24 ; bshr %t, %t, 1 ; bxor %t, %t, %lreg_c ; bshl %t, %t, 1 ; bshr %t, %t, 24 ; bshl %t, %t, 23 ; bxor %lreg_dest, %t, %lreg_c
lower SFPSETEXP  u32  mod m1     -> bshl %t, %imm12_math, 24 ; bshr %t, %t, 1 ; bxor %t, %t, %lreg_c ; bshl %t, %t, 1 ; bshr %t, %t, 24 ; bshl %t, %t, 23 ; bxor %lreg_dest, %t, %lreg_c
lower SFPSETEXP  u32  mod m2     -> bshr %t, %lreg_dest, 23 ; bshl %t, %t, 23 ; bxor %t, %t, %lreg_c ; bshl %t, %t, 1 ; bshr %t, %t, 24 ; bshl %t, %t, 23 ; bxor %lreg_dest, %t, %lreg_c
lower SFPSETEXP  u32  mod m3     -> bshl %t, %imm12_math, 24 ; bshr %t, %t, 1 ; bxor %t, %t, %lreg_c ; bshl %t, %t, 1 ; bshr %t, %t, 24 ; bshl %t, %t, 23 ; bxor %lreg_dest, %t, %lreg_c

lower SFPDIVP2   u32  mod m0     -> bshl %t, %imm12_math, 24 ; bshr %t, %t, 1 ; bxor %t, %t, %lreg_c ; bshl %t, %t, 1 ; bshr %t, %t, 24 ; bshl %t, %t, 23 ; bxor %lreg_dest, %t, %lreg_c

lower SFPSHFT2   b32  mod m3     -> sreg %t @lane :u32 ; iadd %u, %t, 7 :u32 ; band %u, %u, 7 :u32 ; band %t, %t, 24 :u32 ; bor %u, %t, %u :u32 ; shuffle %lreg_dest, %lreg_src_c, %u
lower SFPSHFT2   b32  mod m4     -> sreg %t @lane :u32 ; isub %u, %t, 1 :u32 ; shuffle %lreg_dest, %lreg_src_c, %u ; band %t, %t, 7 :u32 ; cmp %t, %t, 0 @ne :u32 ; sel %lreg_dest, %lreg_dest, 0, %t

refuse SFPSWAP   mod m1      toolong
refuse SFPSWAP   mod m2      toolong
refuse SFPSWAP   mod m3      toolong
refuse SFPSWAP   mod m4      toolong
refuse SFPSWAP   mod m5      toolong
refuse SFPSWAP   mod m6      toolong
refuse SFPSWAP   mod m7      toolong
refuse SFPSWAP   mod m8      toolong
refuse SFPSWAP   mod m9      toolong
refuse SFPSWAP   mod m10     toolong
refuse SFPSWAP   mod m11     toolong
refuse SFPSWAP   mod m12     toolong
refuse SFPSWAP   mod m13     toolong
refuse SFPSWAP   mod m14     toolong
refuse SFPSWAP   mod m15     toolong

refuse SFPGT     mod m1      toolong
refuse SFPGT     mod m2      toolong
refuse SFPGT     mod m8      toolong
refuse SFPLE     mod m1      toolong
refuse SFPLE     mod m2      toolong
refuse SFPLE     mod m8      toolong

refuse SFPDIVP2  mod m1      toolong

refuse SFPSHFT2  mod m0      noreg
refuse SFPSHFT2  mod m1      noreg
refuse SFPSHFT2  mod m2      noreg
refuse SFPSHFT2  mod m5      noreg
refuse SFPSHFT2  mod m6      noreg
refuse SFPSHFT2  mod m6.n    noreg

refuse SFPTRANSP mod m0      noreg

refuse SFPEXEXP  mod m8      badexec
refuse SFPEXEXP  mod m9      badexec

refuse SFPMAD    mod m4      noreg
refuse SFPMAD    mod m5      noreg
refuse SFPMAD    mod m6      noreg
refuse SFPMAD    mod m7      noreg
refuse SFPMAD    mod m8      noreg
refuse SFPMAD    mod m9      noreg
refuse SFPMAD    mod m10     noreg
refuse SFPMAD    mod m11     noreg
refuse SFPMAD    mod m12     noreg
refuse SFPMAD    mod m13     noreg
refuse SFPMAD    mod m14     noreg
refuse SFPMAD    mod m15     noreg

refuse SFPADD    mod m4      noreg
refuse SFPADD    mod m5      noreg
refuse SFPADD    mod m6      noreg
refuse SFPADD    mod m7      noreg
refuse SFPADD    mod m8      noreg
refuse SFPADD    mod m9      noreg
refuse SFPADD    mod m10     noreg
refuse SFPADD    mod m11     noreg
refuse SFPADD    mod m12     noreg
refuse SFPADD    mod m13     noreg
refuse SFPADD    mod m14     noreg
refuse SFPADD    mod m15     noreg

refuse SFPMUL    mod m4      noreg
refuse SFPMUL    mod m5      noreg
refuse SFPMUL    mod m6      noreg
refuse SFPMUL    mod m7      noreg
refuse SFPMUL    mod m8      noreg
refuse SFPMUL    mod m9      noreg
refuse SFPMUL    mod m10     noreg
refuse SFPMUL    mod m11     noreg
refuse SFPMUL    mod m12     noreg
refuse SFPMUL    mod m13     noreg
refuse SFPMUL    mod m14     noreg
refuse SFPMUL    mod m15     noreg

refuse SFPMUL24  mod m0      noreg
refuse SFPMUL24  mod m1      noreg
refuse SFPMUL24  mod m4      noreg
refuse SFPMUL24  mod m5      noreg
refuse SFPMUL24  mod m8      noreg
refuse SFPMUL24  mod m9      noreg
refuse SFPMUL24  mod m12     noreg
refuse SFPMUL24  mod m13     noreg

refuse SFPLOADMACRO mod m0   nomacro
refuse SFPLOADMACRO mod m1   nomacro
refuse SFPLOADMACRO mod m2   nomacro
refuse SFPLOADMACRO mod m3   nomacro
refuse SFPLOADMACRO mod m4   nomacro
refuse SFPLOADMACRO mod m5   nomacro
refuse SFPLOADMACRO mod m6   nomacro
refuse SFPLOADMACRO mod m7   nomacro
refuse SFPLOADMACRO mod m8   nomacro
refuse SFPLOADMACRO mod m9   nomacro
refuse SFPLOADMACRO mod m10  nomacro
refuse SFPLOADMACRO mod m11  nomacro
refuse SFPLOADMACRO mod m12  nomacro
refuse SFPLOADMACRO mod m13  nomacro
refuse SFPLOADMACRO mod m14  nomacro
refuse SFPLOADMACRO mod m15  nomacro

lower  SFPENCC   none mod m0 -> allexec
refuse SFPENCC   mod m1      badexec
lower  SFPENCC   none mod m2 when imm12_math = 1 -> allexec
lower  SFPENCC   none mod m2 when imm12_math = 3 -> allexec
refuse SFPENCC   mod m2      badexec
lower  SFPENCC   none mod m3 when imm12_math = 1 -> allexec
lower  SFPENCC   none mod m3 when imm12_math = 3 -> allexec
refuse SFPENCC   mod m3      badexec
lower  SFPENCC   none mod m4 -> allexec
refuse SFPENCC   mod m5      badexec
lower  SFPENCC   none mod m6 when imm12_math = 1 -> allexec
lower  SFPENCC   none mod m6 when imm12_math = 3 -> allexec
refuse SFPENCC   mod m6      badexec
lower  SFPENCC   none mod m7 when imm12_math = 1 -> allexec
lower  SFPENCC   none mod m7 when imm12_math = 3 -> allexec
refuse SFPENCC   mod m7      badexec
lower  SFPENCC   none mod m8 when imm12_math = 2 -> allexec
lower  SFPENCC   none mod m8 when imm12_math = 3 -> allexec
refuse SFPENCC   mod m8      badexec
refuse SFPENCC   mod m9      badexec
lower  SFPENCC   none mod m10 when imm12_math = 3 -> allexec
refuse SFPENCC   mod m10     badexec
lower  SFPENCC   none mod m11 when imm12_math = 3 -> allexec
refuse SFPENCC   mod m11     badexec
lower  SFPENCC   none mod m12 when imm12_math = 2 -> allexec
lower  SFPENCC   none mod m12 when imm12_math = 3 -> allexec
refuse SFPENCC   mod m12     badexec
refuse SFPENCC   mod m13     badexec
lower  SFPENCC   none mod m14 when imm12_math = 3 -> allexec
refuse SFPENCC   mod m14     badexec
lower  SFPENCC   none mod m15 when imm12_math = 3 -> allexec
refuse SFPENCC   mod m15     badexec
