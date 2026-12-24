# Lingua operations. The contract between guest and host.
#
# Four things the list below never said. Five back ends had each quietly
# picked their own answer, so here they are.
#
# NaN. If a float op comes out NaN, it comes out as the quiet one.
# 0x7FC00000 at f32, 0x7FF8000000000000 at f64. Nothing of the input
# survives.
#
# Which means we don't care which operand a host prefers, or whether it
# fused the multiply into the add. Good, because they all disagreed.
#
# fneg, fabs and fftz only touch sign and exponent, so a NaN sails through.
#
# fmin is x < y ? x : y. fmax is x > y ? x : y. Equal operands go to the
# second one. That includes -0 against +0, which is the sort of thing you
# find out at 1am.
#
# fminnum and fmaxnum are the other pair, and they are a different
# operation rather than a tidier spelling of the first one. A NaN loses to
# a number, so one quiet NaN returns the other operand and two of them
# return the quiet NaN. Minus nought sits below plus nought whichever
# order the two arrive in. A signalling NaN in either operand returns the
# quiet NaN, which is what every other float operation in here already
# does with one.
#
# That is IEEE 754-2008's minNum and maxNum. 754-2019 renamed the pair
# minimumNumber and maximumNumber and changed the signalling case to
# return the other operand, and AMD renamed the instruction at the same
# boundary: V_MIN_F32 with the wave's IEEE mode set is the 2008 rule and
# gfx12's V_MIN_NUM_F32 is the 2019 one. Every kernel a compute compiler
# emits has that mode set, 1995 of the 2138 in the corpus do, and the AMD
# host sets it in the descriptor it writes for itself, so 2008 is the rule
# the silicon under discussion actually runs.
#
# fmin cannot stand in. It answers the quiet NaN for a NaN in either
# operand, so by the time it has run the operand that should have won is
# gone, and the sign of a nought is not something a compare can see.
#
# fclass. Which of the ten a float is.
#
# The categories are IEEE's and there are ten of them: signalling NaN,
# quiet NaN, negative infinity, negative normal, negative subnormal,
# negative zero, positive zero, positive subnormal, positive normal,
# positive infinity. A value is in exactly one. fclass takes a mask with
# a bit for each, in that order and starting at nought, and answers
# whether the value's own category is named. Bits past the tenth are not
# read.
#
# The order is the number line with the NaNs in front of it, which is
# what anybody would write down, and it is the order AMD encodes and the
# order the categories are listed in 754 clause 5.7.2.
#
# It is a word rather than a composition because the mask is an operand.
# Testing a category against a bit whose position is the answer to the
# test is a table lookup, and cmp cannot index anything. Two of the ten
# already have compare modes, num and nan, and the other eight cannot be
# reached that way at all: no comparison distinguishes a subnormal from a
# normal, and none distinguishes the two zeros.
#
# A host without the instruction reads the bit pattern, which is exact
# and needs no float arithmetic, so nothing here is an approximation.
#
# Float to int rounds toward zero and clamps. NaN gives 0, past a limit
# gives the limit. Why clamp: aarch64 and AMD do it for free, and x86's
# indefinite value would've cost the other three a fixup each. Three
# against one.
#
# Widths. bshl, bshr and bsar take the count modulo the type width and shift
# inside that width. So 40 on a u32 is 8.
#
# bshr brings zeros in from the top of the type. bsar copies the top bit of
# the type. Doesn't matter what class the type is, they're bit operations
# and the width is all they know.
#
# bpopc, bclz and bbrev work over the type width and nothing wider. bclz of
# zero is the width.
#
# The 64-bit value slot is just how hosts happen to store things. The
# vocabulary doesn't get to leak it.
#
# f16 and bf16. f16 is IEEE binary16. bf16 is the top half of a binary32.
#
# Both compute now. Round to nearest even, subnormals in and out, and a NaN
# out of arithmetic is the type's own quiet one, 0x7E00 and 0x7FC0.
#
# A host with no 16-bit float unit widens to f32, works there, and rounds
# once on the way back. That is not an approximation. One rounding through
# a wider format is exact when the wider one carries 2p+2 significand bits,
# f16 needs 24 and bf16 needs 18, and f32 has 24. So add, subtract,
# multiply, divide and square root come back correctly rounded.
#
# fma does not, and I had this wrong until someone went and found the
# number. Take 1.5 times 683. That is exactly 1024.5, which is an f16
# midpoint. Add the smallest f16 subnormal and it vanishes in the f32
# rounding, then the tie breaks to even and you get 1024 where the answer
# is 1025.
#
# Going through f64 rescues f16 and still loses bf16, because bf16
# subnormals reach 2^-133 while its results reach 2^0 and nothing is wide
# enough to hold both ends. So on a host without the hardware, fma refuses
# at both types. The code is dblrnd rather than notype, because "no
# encoding for that type" would be a lie about why.
#
# A host with the real thing may lower it, and AMD does. V_FMA_F16 is half
# precision the whole way through, 0.5 ULP with denormals, so there is no
# second rounding to survive. x86 and aarch64 refusing while AMD lowers is
# not the hosts disagreeing about what fma means. It is one of them having
# the hardware.
#
# Careful there though. V_MAD_F16 sits right next to it and looks like the
# same instruction. It is 1 ULP with denormals flushed. Picking that one
# loses precision and says nothing.
#
# Same reason kills a convert into either type from f64, and a convert into
# bf16 from an integer wider than sixteen bits. A convert into f16 from a
# 32 or 64-bit integer is fine, which looks inconsistent and is not: an
# integer needing more than 24 bits is already past f16's range, so both
# routes say infinity and agree.
#
# mov, load, store, sel and the bit ops still carry the sixteen bits around
# untouched, which is what a front end needs when it has to spill something
# it was never asked to compute with.
#
# AMD computes now. The CDNA3 document turned up, so f16 and bf16 both take
# the same widen-to-f32 route there, and that is a choice rather than a
# shortcut: V_CVT_F32_F16 is 0 ULP and V_CVT_F16_F32 is 0.5 ULP with
# denormals, and the kernel descriptor already asks for nearest-even and
# denormals in and out. Two instructions we can reason about beat sixteen
# we cannot test.
#
# CDNA3 has no bf16 arithmetic at all, by the way. Only matrix instructions
# and a packed atomic. So bf16 widens there like everywhere else, and
# fma.bf16 refuses on AMD too.
#
# NVIDIA still refuses, and still for the same reason as before: no
# permitted source for the SASS opcodes. Before any of this was written
# down, x86 and aarch64 ran fadd.f16 as an f32 add over the raw bits. No
# error, no warning, just a wrong number handed back with confidence.
#
# Rounding. The IR had one mode and the guests have four.
#
# rne, rtn, rtp and rtz. Nearest with ties to even, toward negative
# infinity, toward positive infinity, and toward zero. Those are IEEE
# 754's roundTiesToEven, roundTowardNegative, roundTowardPositive and
# roundTowardZero, shortened. No two guests spell them the same way. PTX
# names the infinity, rm and rp. AMD names a direction. SASS numbers
# them. IEEE is the thing all three claim to be, so IEEE gets to name it.
#
# roundTiesToAway is the fifth and is deliberately absent. No guest here
# can produce it and one host in seven could do it if one did. If that
# changes it goes on the end, so nothing already numbered moves.
#
# rne is zero. Every emit site that never heard of rounding therefore
# still means nearest-even, which is what it always meant. That is the
# reason for the numbering, not a coincidence in it.
#
# The mode rides in the same slot as a comparison mode and a special
# register index, so the operation's flags decide what the immediate
# means. fadd, fsub, fmul, fdiv, fma, fsqrt and cvt carry one. Nothing
# else does.
#
# Not fmin, fmax, fneg or fabs, which return an input or a bit of one.
# Not frcp, flog2, fexp2, fsin, fcos or ftanh, which are approximations with
# no correctly rounded answer to be rounded toward. Not ffloor, fceil,
# fround or ftrunc, which are the four directed roundings already spelt
# as operations.
#
# rnd says how the exact result is squeezed into the destination format.
# An operation whose destination is not a float has nothing to squeeze
# and carries rne meaning it. So cvt into an integer is still the
# truncate and clamp above, one thing rather than four. Wanting an
# integral float under some other rule is ffloor, fceil or fround and
# then the convert, which is exact.
#
# A host that cannot reach a mode refuses it by name, code nornd.
# Nearest is not a quiet substitute for toward zero. It is a different
# answer that happens to look like one.
#
# cvt names both types.
#
# The type on the operation is where the value lands. Where it came from
# rides in the same immediate, above the rounding mode, because the guest
# already knows and the host cannot work it out. PTX writes
# cvt.rn.f32.s32, AMD writes v_cvt_f32_i32, and a lowering rule moves the
# source into a scratch value at the type it means.
#
# Nothing else settles it. The instruction that defined a value has a
# type of its own and it is not always this one, so an integer a bit
# operation produced reads as unsigned, and a convert of minus one to
# f32 comes back as two to the thirty-two. That was the x86 host until a
# half precision GEMM kernel found it.
#
# So nought is not a source type. A site that cannot say what it is
# converting from is refused here rather than guessed at seven hosts
# down.
#
# EXEC. One bit per lane.
#
# andexec clears the bit of a lane whose predicate is zero. pushexec saves
# it, popexec restores it, and the two pair inside a block. While a lane's
# bit is clear it writes neither its destination nor memory.
#
# Branches, exit, barriers and the exec ops themselves aren't gated. On a
# wave machine those are scalar and EXEC never reaches them.
#
# A host that runs one lane at a time to completion still needs the bit.
# Taking its silence as proof these were no-ops loses every predicated
# store, which is exactly what x86 and aarch64 were doing.
#
# What the wave-wide operations see of a lane whose bit is clear was left
# open here and is now closed: nothing. A lane that is off takes no part.
# Its ballot bit is zero and so is its readexec bit, and vany, vall and the
# six reductions fold the lanes that are on and no others, so an off lane
# contributes the fold's identity, nought to vany and one to vall, which is
# the same sentence the reduction paragraph below already writes for redadd
# and its five siblings.
#
# That is AMD's answer, and it was already what the AMD host emitted, since
# the compare feeding a ballot runs under EXEC and leaves an off lane's bit
# clear. The lane-serial hosts were the ones disagreeing, reading whatever
# the lane last wrote, and a snapshot taken before the barrier is what fixes
# them. Live EXEC cannot be read there: lane 0 resumes past the barrier and
# restores its bit before lane 1 has run its copy.
#
# readexec. The mask, as a value.
#
# One bit per lane of this wave, bit k for the kth lane, into a b32 or a
# b64. A lane the block does not reach reads zero, the way ballot and
# readlane already answer for one. It is ballot of a predicate that is true
# everywhere, and it is here as a word of its own because that predicate
# cannot be written down: it would have to be true in lanes that are off,
# and an operation that is off writes nothing.
#
# allexec. Every lane back on.
#
# This said reading was all of it, and that there was no writing EXEC from
# a value. Two reasons stood behind that and only one of them survives.
#
# The one that does not is the lane-serial host, where an assignment was
# said to be a barrier and then a scatter into other lanes' frames. That
# is only true of a mask read as a word of bits. A mask in here is one bit
# per lane sitting in the lane's own slot, which is how andexec already
# takes one, so an assignment is the lane's own bit and nobody looks
# sideways for it.
#
# The one that does is that EXEC is machine state, so nothing gates an
# exec operation, and an exec operation that reads a value reads it in
# lanes that are off. A lane that is off has written nothing since it went
# off, so what it holds is whatever it last wrote while it was running.
# andexec never had to care, because a stale predicate can only leave a
# lane off and a lane that is on holds an answer it computed. Narrowing is
# safe from data and widening is not, and that is the whole difference.
#
# So the one thing no value can say is all of them. A literal reaches a
# value through const and const is gated, so the lanes an all-ones restore
# exists to turn back on are exactly the lanes that never wrote the all
# ones. allexec takes no operand for the reason elseexec takes none: the
# mask it installs cannot be handed over.
#
# s_mov_b64 exec, -1 is allexec and nothing else. Lowering it to popexec
# was an approximation twice over, since a pop restores what was pushed
# and there may have been no push at all.
#
# EXEC from a saved mask needs no word of its own either, and it is worth
# saying what it is rather than adding one. allexec and then andexec is
# that assignment: every lane is on for the andexec, so every lane reads
# its own bit of the mask. What it needs is that the mask was written
# while the wave was whole, and a guest cannot always promise that. A save
# inside a region another mask already narrowed writes nothing in the
# lanes that region turned off, so the value it left says nothing about
# them and only the stack still knows. That is why the exec stack stays
# and why a guest whose save and restore nest lowers to pushexec and
# popexec rather than to this.
#
# It is a front end question and not an IR one, and it is answerable. The
# front end emits the save, so it knows whether anything had narrowed
# when it did, and it can carry that one bit per guest register through to
# the restore. Where the bit holds, the restore is the two operations
# above and nothing is guessed. Where a push is live, the stack is the
# better reading of the same instruction, since it also keeps the depth
# balanced. Where neither holds, the mask is not all there and the front
# end says so by name.
#
# allexec ends every narrowing that reached it, so a front end tracking
# the mask as a value has to drop what it was carrying when one appears.
# It does not touch the stack, so the depth a push and pop count is not
# the depth of that chain and the two cannot share a counter. Reading a
# stale chain past an allexec is how the copy kernel's second region got
# the first region's compare folded into it.
#
# So EXEC narrows one way and widens three. andexec narrows from a
# predicate, popexec and elseexec widen from the stack, and allexec widens
# to the whole wave.
#
# elseexec. The other arm.
#
# EXEC becomes the mask the matching pushexec saved, and not EXEC. It takes
# no operand, and the stack is why: an else arm's mask is the one the if
# arm was cut from, and every host already holds that, on the frame stack
# or in a scalar register.
#
# It cannot be composed. bnot of the current mask and then andexec is
# wrong, because bnot is gated by EXEC and the lanes wanting the complement
# are exactly the ones that are off. The operand of an else is only
# meaningful where nothing is running, so an else is an exec operation or
# it is nothing.
#
# It does not touch the depth. pushexec and popexec still pair, and
# elseexec sits between them.
#
# bar and fence. The control half and the memory half.
#
# bar is a rendezvous and nothing else. Every lane of the work-group arrives
# before any lane leaves, and that is the whole of it: no ordering, no scope,
# nothing said about what memory another lane can see afterwards. It is the
# one operation in the sync class carrying no ladder, and the absence is the
# statement rather than an omission.
#
# fence is the other half and carries both ladders. A guest whose barrier
# orders memory lowers to the pair, a release before and an acquire after, at
# the scope the guest's own document names. A guest whose barrier only
# rendezvous lowers to bar alone.
#
# The split is here so a host is never guessing. AMDGCN's s_barrier orders
# nothing and its s_waitcnt is what does, which is two instructions and two
# words. PTX writes one instruction that means both, and 9.7.13.1 says so in
# as many words, so the front end spends two words on it. A host that put a
# fence beside every bar out of caution would pay for AMDGCN's barrier as
# well, and a host that put none anywhere would lose PTX's.

# brcu. A branch the whole wave takes.
#
# brc is the shape a predicate hands you and says nothing about whether
# the lanes agree. A conditional branch lifted from a scalar branch is
# taken by the whole wave together and one lifted from a predicated branch
# is not, and until now they were the same word, so a host with real waves
# had no ground to allow a fold inside the first and refuse it inside the
# second, and refused both.
#
# brcu is brc where every lane of this wave answers the condition the same
# way. It is the front end's claim, the way the wave width is the front
# end's claim, and it may only be made where the condition is a wave-wide
# answer. vany over VCC is one. A lane's own EXEC bit is not, and neither
# is a lane's copy of a flag the hardware keeps once for the wave.
#
# br carries the same flag and always did, because an unconditional branch
# cannot divide a wave. Lanes standing in different places when they reach
# one were parted by something else, and that something else is the branch
# to ask about.
#
# What it buys is one thing: a cross-lane operation between a uniform
# branch and its target is answerable, because the wave arrives there
# whole. A host that runs one lane to completion is right to ignore it
# anyway, since at the fold the other lanes have not reached this
# iteration whatever the branch promised.
#
# Nothing else changes. A host emits brcu the way it emits brc, because a
# condition every lane agrees on is still that lane's own condition.
#
# trap. The kernel stops and the launch says so.
#
# A guest that finds itself somewhere it was never meant to reach says so
# with one instruction, and it is the only thing in here whose whole point
# is to not finish.
#
# What it is not is abort. A host back end is a function the runtime
# called, so a lowering that killed the process would take the runtime's
# own reporting with it and every other launch in flight with that. The
# refusal record already exists to say what went wrong and where, a trap is
# a thing that went wrong, and the caller is the one entitled to decide
# what happens next. So the wave stops where it stands, the launch comes
# back an error, and nothing else in the process notices.
#
# It is a terminator and takes no operand, so nothing gates it and nothing
# follows it. A lane that never reached it has either finished already or
# never will, and the launch is over either way.
#
# PTX says abort and interrupt the host, which is exactly this.
#
# AMD's S_TRAP is not, and that is worth writing down rather than smoothing
# over. It jumps to the address in TBA carrying a four-bit identifier whose
# meaning the ISA leaves to whoever installed the handler, and with
# STATUS.TRAP_EN clear the hardware turns the instruction into a NOP. One
# encoding therefore means stop, means stop for a debugger, and means carry
# on, and which of the three is not in the image being translated. That is
# notrap, and it is a refusal about the machine rather than a gap in here.
#
# readfrst. The value in the lowest lane that is on.
#
# readlane at lane zero is not this, and the gap between them is the whole
# reason for the word. Lane zero may be off, and then readlane hands back
# whatever a lane that is not running last wrote.
#
# The lane is the lowest whose EXEC bit is set, and lane zero of the wave
# when no bit is set at all. The read itself overrides the mask, so the
# value arrives from the chosen lane whether or not that lane has written
# since it went off; only the choice of lane respects EXEC. That is AMD's
# own pseudocode taken as written, and it is the one cross-lane operation
# here where an off lane's register is read rather than skipped.
#
# Every active lane gets the same answer, which is what makes this how a
# wave-wide value leaves and re-enters a per-lane register file. A register
# allocator spilling a uniform value writes one scalar rather than one slot
# a lane, and the reload is this operation and nothing else, so code a host
# emits that way cannot be read back in without it.
#
# No widening multiply, and none is wanted.
#
# A guest multiplying two 32-bit values into a 64-bit one is asking for a
# convert and a multiply, and both are already here. cvt widens exactly,
# the product of two widened halves fits the wider type so the multiply is
# exact, and the answer is the one the guest wrote down. A word of its own
# would want a destination twice the width of its own type, a shape only
# cmp and ffrexpe have, and both of those have one fixed destination type
# rather than eight of them.
#
# What it needs instead is that a lowering rule can name the type of a
# step, which the rule language already carried and one front end already
# read.
#
# Reduction. One value out of the whole wave.
#
# Six operations rather than one carrying a mode. Signedness already rides
# the type everywhere else in here, imin and atommin included, and once min
# knows i32 from u32 a mode has nothing left to say. No redmul, because
# neither SASS nor PTX has one and a word no guest can speak is not a word.
#
# The wave is the one ballot already answers for. That does not settle how
# wide it is and the hosts still disagree, a lane-serial host reducing over
# the whole block row and AMD over its hardware wave. Fixing that here
# would have put the answer where nobody would look for it.
#
# A lane whose EXEC bit is clear contributes the operation's identity, and
# every active lane gets the same answer. The three guests say it three
# ways and mean the same thing. SPIR-V reduces over the tangle, which is
# whoever arrived. PTX names its lanes in a membermask and is undefined
# about anybody else. AMD says to set an unused lane to a value that does
# not affect the result before a scan, which is what an identity is.
#
# Identity is 0 for add, or and xor, all ones for and, and the type's own
# limit for min and max.
#
# They are the integer and the bit reductions, and they take what iadd,
# imin, imax, band, bor and bxor take, which is anything. A type is a width
# and a class in here, not a permission. A predicate folded by and or by or
# is vall and vany, which were already here.
#
# There is no float reduction, and that is about the operation and not
# about the type. Float addition is not associative and float min and max
# part company over a signed zero, so the answer turns on the order the
# lanes are folded in, and no guest documents the order its hardware uses.
# SPIR-V says outright that the method is implementation defined. Any order
# picked here would be one the card does not use. The guests agree,
# redux.sync being s32, u32 and b32 and nothing else.
#
# Scaling and splitting. fldexp, ffrexpm and ffrexpe.
#
# x times exp2 of n is not fldexp, and that is the point of having the
# word. The composition is IEEE-correct only while 2^n is itself a normal
# float, and hands back infinity where the answer is finite and small.
#
# fldexp is C99's ldexp and IEEE 754's scaleB. One rounding, in the
# destination format, so a result in the subnormal range is the correctly
# rounded one rather than what two roundings left. The exponent operand is
# a signed 32-bit integer whatever type the value carrying it has. Out of
# range it saturates, up to infinity and down to zero, keeping the sign.
#
# ffrexpm and ffrexpe are C99's frexp cut in two, because an operation
# here has one destination. x is ffrexpm(x) scaled by ffrexpe(x), the
# mantissa lands in (-1,-0.5] or [0.5,1), and a subnormal input is
# normalised rather than left where it sits.
#
# Zero gives zero and an exponent of zero, sign kept. Infinity gives the
# same infinity and an exponent of zero, which is AMD's answer where C has
# none. A NaN gives the type's own quiet one and an exponent of zero,
# which is AMD's answer bent to the rule at the top of this file, because
# a host that widens f16 to work in f32 quiets the input on the way in and
# cannot hand back what it was given.
#
# ffrexpe's type names its operand and its destination is an i32, the way
# cmp's type names its operands and its destination is a pred. lt_idty is
# where the IR says so, rather than every host guessing from the type.
#
# Byte permute. bperm.
#
# Four output bytes, each one byte of a sixty-four bit value made from two
# source words and chosen by one byte of a third. a holds bytes 0 to 3 and
# b holds 4 to 7, low end first, which is the way round a little-endian
# machine reads it and the opposite of the way AMD writes it down.
#
# A selector byte of 0 to 7 names a byte. 8, 9, 10 and 11 spread the top
# bit of bytes 1, 3, 5 and 7 across the whole output byte, which is how a
# narrow signed value gets widened. 12 gives zero bits and anything above
# gives one bits.
#
# That table is AMD's, and it is the IR's because a selector arrives in a
# register rather than in the encoding, so a guest that means something
# else by it cannot be rewritten on the way in. NVIDIA packs eight
# four-bit selectors into the word and lets any byte be the one whose sign
# is spread, and neither table is a relabelling of the other: AMD cannot
# say the sign of byte 2 and NVIDIA cannot say a constant. So prmt does
# not reach this word on its own: a host with it rewrites each selector
# byte into a nibble first and masks the constant bytes in after.
#
# Saturation. fsat.
#
# One operation and not a modifier, because both guests that have it apply
# it to the result after the rounding, so it composes: the multiply and
# then the clamp is the same number the one instruction hands back. A
# modifier would also want a slot the operations carrying it do not have,
# fadd, fmul and fma having spent theirs on the rounding mode.
#
# Not a property of the type either. The same f32 is saturated in one
# instruction and not in the next one along.
#
# fsat clamps to [0.0, 1.0]. A NaN comes out +0, and so does a negative
# zero. That is AMD's CLAMP bit stated plainly and it is what NVIDIA's
# sat means as well, and it is fmin of fmax against nought and one under
# the definitions of fmin and fmax already above. It is a word rather
# than two steps because a lowering rule cannot spell 1.0, whose bits are
# larger than a rule's literal, and because both guests spend one
# instruction on it.
#
# Integer saturation is a different shape, not a different type. A clamp
# after the fact cannot recover what the wrap threw away, so it would be
# a saturating add and a saturating subtract rather than a fsat for
# integers. AMD's CLAMP bit does say it, but no kernel in either corpus
# sets CLAMP at all, so there is nothing here to measure a word against.
#
# How wide a wave is.
#
# Deferred three times and each deferral was right, because a width only
# one operation respected would be worse than none. Here it is, and every
# operation that can see another lane respects it.
#
# The width is the guest's, not the host's and not the launch's. A kernel
# built for a wave of 64 and the same source built for 32 compute
# different numbers out of the same ballot, so the width is part of what
# the guest program means and the translator has to reproduce it. A host
# whose own wave is a different size does not get to substitute it.
#
# So it rides on the block, lt_blk_t's wave, and the front end sets it.
# AMD reads bit 10 of the kernel descriptor's properties word on gfx1030
# and later, and is 64 before that, the bit established by assembling one
# kernel descriptor twice and differencing it. NVIDIA is 32, both from
# SASS and from PTX, where it is WARP_SZ. Tensix is 32, which is the row
# of eight by four its lane index already decomposes into.
#
# Zero means the block never said, and then every operation below refuses
# by name rather than guessing from the block size, which is the guess
# that made a lane-serial host and AMD answer a reduction differently.
# The width must be a power of two and no more than 64.
#
# Respecting it: sreg lane is the thread's index within its own wave and
# not within the block, so it is the counter modulo the width. ballot
# names bit k for the kth lane of this wave, and so does readexec. vany and
# vall fold this wave and no other. shuffle and readlane take a lane within
# this wave, and a lane the block does not reach reads zero. The six
# reductions fold this wave. A block wider than one wave therefore holds
# several, and the last one is short where the block size is not a multiple
# of the width.
#
# A hundred and twenty-eight bits.
#
# There is no b128 in the list below and there is not going to be, because
# no guest here asks for one. Every 128-bit thing on all three guests is an
# access and never a value. SASS carries it in ty, NAK's MemType ending at
# B128, and lands it in four consecutive 32-bit registers. AMD spells it
# dwordx4 or b128 and lands it in four consecutive 32-bit registers. PTX
# spells it .v4.b32 and names all four registers at the call site. Nothing
# on any of them adds, compares or shifts one, and the widest arithmetic
# the three have between them is sixty-four bits.
#
# So a wide access is two 64-bit accesses eight apart, which is what
# s_load_dwordx4 has been since the AMD side first read one, and the front
# end builds each register pair the way it already builds one for a 64-bit
# access. Nothing is narrowed. The low half of a little-endian 128-bit
# access is the first two registers and the high half is the next two, so
# the four words land where the guest put them.
#
# The alternative was a scalar b128 and it costs more than it looks. Every
# host decides a width by asking lt_itbits and then taking the widest
# branch it has, and every one of those branches is sixty-four bits. x86
# falls through to a rexw mov. z asks whether the width is at least
# sixty-four and picks LG. A hundred and fifty-nine of those questions are
# asked across the seven hosts and a 128-bit type reaching one of them is a
# quietly truncated access rather than a refusal. A word that makes six
# hosts wrong by default, to carry a value no guest can speak, is not a
# word.
#
# A vector of four 32-bit values was the other alternative and it wants a
# shape this vocabulary does not have, four destinations on one operation.
#
# None of it touches a float. A wide access moves bits and does not read
# them, so four floats come back as they went in, NaN payloads and signed
# zeros included, and there is no rounding to argue about.
#
# Every value read has a definition in the same block. A block is a whole
# kernel and nothing is live coming into one, so a use with no def has no
# value to name and the read is of whatever the host's frame held. Five of
# the six hosts gave a frame slot to every value from 0 to nval-1 whether
# anything wrote it or not, and answered with a plausible number. SPIR-V
# only makes an OpVariable for a value it saw defined, which is why it was
# the one refusing.
#
# The def is the first operand of any operation that is not a sink, and a
# sink reads all of its operands. The last operand of a label operation is
# a label rather than a value. Those three sentences are the whole rule and
# lt_bdef is where it is checked, at every host's door.

# A declared permutation is a lane operation.
#
# lperm reads the lane spec/ir/lperm.spec says this lane reads. It is not
# shuffle with the arithmetic done first. shuffle takes the lane it wants
# as a value, so expressing a permutation through it means computing that
# value from the lane number in IR operations, and a lowering rule has
# nothing that can name the lane number. The permutation is a property of
# a control code the instruction carries, and a control code is a
# permutation, so it rides in the immediate the way matmul's shape does
# and the row is read rather than the arithmetic rebuilt.
#
# The immediate carries the permutation and the parameter the instruction
# supplies, because a family carries its own count: rowshr is fifteen
# control codes and one row, and a full permute of four lanes is two
# hundred and fifty-six control codes and one row. So a host implements
# one loop over the row and gains every code that row covers.
#
# The third operand is what a lane gets when the row says its source is
# out of range. A permutation is total this way, which is what lets it be
# one operation: the guest decides whether an unreachable lane reads zero
# or keeps what it had, and the difference is which value the rule hands
# in. A source lane the exec mask has turned off is out of range too, and
# for the same reason: it holds nothing this launch wrote.
#
# It is deliberately not AMD's DPP. Reading a named lane of a group is
# what DS_SWIZZLE does, what PTX spells shfl.up and shfl.bfly, and what a
# SPIR-V group rotate is, and none of those is a superset of the others.
# What they share is the row: a group width, an index inside it, and what
# a lane outside the group gets.

# A matrix product is a lane operation.
#
# matmul is D = A*B + C where all four are held across the whole wave, so
# lane n's answer reads registers belonging to every other lane. That is
# what every operation in the lane class already does, and it is why this
# one joins them rather than founding a category: a host already has a
# contract for an operation that reads the whole wave, and lanesk already
# reasons about where one may sit.
#
# It says a matrix multiply and not one machine's instruction. A host with
# matrix hardware may lower it back to that hardware, a host without runs
# the loops, and a host that can do neither refuses by name. That is the
# whole reason for carrying the intent rather than the expansion.
#
# The shape rides in the immediate, from the list spec/ir/matrix.spec
# declares, and the register count is a function of it. So the operand
# names a lane's whole slice of A and of B, at 32 or 64 bits, and no
# operand ever has to name a range. That is also why there is one matmul
# an accumulator register rather than one an instruction: the accumulator
# is between one and sixteen registers and an operation defines its first
# operand, so a single matmul writing sixteen of them would leave fifteen
# values in the block with no definition. The element number rides in the
# immediate above the shape.
#
# A partly active wave has an answer and it is the awkward one. AMD's
# MI300 document says a matrix instruction "ignores exec mask from MODE
# and forces it to 1 for all threads", so every lane contributes and
# every lane's share of D is written whatever EXEC holds. That is the one
# thing the execution model here cannot say: EXEC is machine state, every
# operation runs under it, and a definition is gated in all seven hosts.
#
# So a matmul the guest reaches with a narrowing live refuses with
# matexec. Not because nobody knows, but because the answer is known to
# be the one shape the IR has no word for, and computing the gated
# version would be wrong rather than merely narrow. The wave whole is the
# case that lowers, and it is the case a GEMM inner loop is in.

# A shuffle that keeps its own word. shflown.
#
# shuffle answers nought for a lane outside the section, and the card a warp
# shuffle came off answers the reader its own word instead. That is the one
# difference, and it is a word of its own because it cannot be made up after
# the fact: the section width is machine state the reader queries, the same
# width every other lane operation here reads, and a rule that had already
# emitted the shuffle has no second lane to put the reader's own value back
# from. So shflown reads within the current section under the current mask
# exactly as shuffle does, and hands back operand a where shuffle would have
# handed back nought.
#
# It carries no scope of its own. The section is the wave, which is the scope
# every lane operation above already runs at without saying so, and adding a
# rung for a boundary they all share would be a ladder with one place to
# stand. The lane it reads is a value like shuffle's, so a guest whose warp
# shuffle names a mode, a segment and a clamp resolves those to the one lane
# on the way in and marks a source the segment does not reach as one outside
# the section, which is the answer shflown already has a word for.

# How a block's lanes are numbered.
#
# A block is three-dimensional and a host that walks its lanes one at a time
# walks one number, so the two have to agree on which lane is which. The
# order is the one CUDA states, tid = x + y * ntid.x + z * ntid.x * ntid.y,
# and every host that numbers its own lanes counts in it. lid.x, lid.y and
# lid.z are that number taken apart again, and the launch block carries all
# three so that reading one costs a load rather than a division.
#
# Wave membership falls out of the same number. A wave is a run of w
# consecutive lanes in it, so lanes sharing a wave on a card share one here
# and a reduction folds the same operands either side. That is why the order
# is sourced rather than chosen. A different one would still run, and it
# would quietly reduce over the wrong lanes.
#
# A host that numbers lanes along one dimension only says so with lane1d
# rather than answering nought for lid.y, which is the same answer a
# one-dimensional block has and cannot be told apart from it.

isa     ir
format  ops
source  latimer

type  none   bits 0    class none
type  pred   bits 1    class pred
type  i8     bits 8    class sint
type  i16    bits 16   class sint
type  i32    bits 32   class sint
type  i64    bits 64   class sint
type  u8     bits 8    class uint
type  u16    bits 16   class uint
type  u32    bits 32   class uint
type  u64    bits 64   class uint
type  b8     bits 8    class bits
type  b16    bits 16   class bits
type  b32    bits 32   class bits
type  b64    bits 64   class bits
type  f16    bits 16   class float
type  f32    bits 32   class float
type  f64    bits 64   class float
type  bf16   bits 16   class float
type  tf32   bits 32   class float

mode  eq
mode  ne
mode  lt
mode  le
mode  gt
mode  ge
mode  equ
mode  neu
mode  ltu
mode  leu
mode  gtu
mode  geu
mode  num
mode  nan

rnd   rne
rnd   rtn
rnd   rtp
rnd   rtz

ord   weak
ord   relaxed
ord   acquire
ord   release
ord   acqrel
ord   sc

scp   lane
scp   wave
scp   group
scp   cluster
scp   agent
scp   system

sreg  lid.x
sreg  lid.y
sreg  lid.z
sreg  lsz.x
sreg  lsz.y
sreg  lsz.z
sreg  gid.x
sreg  gid.y
sreg  gid.z
sreg  gsz.x
sreg  gsz.y
sreg  gsz.z
sreg  lane
sreg  lmem
sreg  stack
sreg  acc
sreg  smem
sreg  gmem

op  nop        arity 0   class misc
op  const      arity 1   class misc   is imm
op  sreg       arity 1   class misc   is sysreg
op  arg        arity 2   class misc

op  iadd       arity 3   class arith
op  isub       arity 3   class arith
op  imul       arity 3   class arith
op  imulh      arity 3   class arith
op  idiv       arity 3   class arith
op  irem       arity 3   class arith
op  ineg       arity 2   class arith
op  imin       arity 3   class arith
op  imax       arity 3   class arith

op  fadd       arity 3   class arith  is rnd
op  fsub       arity 3   class arith  is rnd
op  fmul       arity 3   class arith  is rnd
op  fdiv       arity 3   class arith  is rnd
op  fma        arity 4   class arith  is rnd
op  fneg       arity 2   class arith
op  fabs       arity 2   class arith
op  fmin       arity 3   class arith
op  fmax       arity 3   class arith
op  fminnum    arity 3   class arith
op  fmaxnum    arity 3   class arith
op  fsqrt      arity 2   class arith  is rnd
op  frcp       arity 2   class arith
op  flog2      arity 2   class arith
op  fexp2      arity 2   class arith
op  fsin       arity 2   class arith
op  fcos       arity 2   class arith
op  ffloor     arity 2   class arith
op  fceil      arity 2   class arith
op  fround     arity 2   class arith
op  ftrunc     arity 2   class arith
op  fftz       arity 2   class arith
op  fsat       arity 2   class arith
op  fldexp     arity 3   class arith
op  ffrexpm    arity 2   class arith
op  ffrexpe    arity 2   class arith

op  band       arity 3   class bit
op  bor        arity 3   class bit
op  bxor       arity 3   class bit
op  bnot       arity 2   class bit
op  bshl       arity 3   class bit
op  bshr       arity 3   class bit
op  bsar       arity 3   class bit
op  bpopc      arity 2   class bit
op  bclz       arity 2   class bit
op  bbrev      arity 2   class bit
op  bperm      arity 4   class bit

op  mov        arity 2   class move
op  cvt        arity 2   class cvt    is rnd sty
op  cmp        arity 3   class cmp    is mode
op  fclass     arity 3   class cmp
op  sel        arity 4   class sel

op  load       arity 3   class mem    is memord
op  store      arity 3   class mem    is sink memord
op  sload      arity 3   class mem    is memord
op  sstore     arity 3   class mem    is sink memord
op  lload      arity 3   class mem    is memord
op  lstore     arity 3   class mem    is sink memord
op  atomadd    arity 4   class atom   is memord
op  atomand    arity 4   class atom   is memord
op  atomor     arity 4   class atom   is memord
op  atomxor    arity 4   class atom   is memord
op  atommin    arity 4   class atom   is memord
op  atommax    arity 4   class atom   is memord
op  atomxch    arity 4   class atom   is memord
op  atomcas    arity 5   class atom   is memord

op  br         arity 1   class ctrl   is term label sink uniform
op  brc        arity 2   class ctrl   is term label sink
op  brcu       arity 2   class ctrl   is term label sink uniform
op  brx        arity 1   class ctrl   is term label sink
op  call       arity 1   class ctrl   is label sink
op  ret        arity 0   class ctrl   is term
op  exit       arity 0   class ctrl   is term
op  trap       arity 0   class ctrl   is term

op  pushexec   arity 0   class exec
op  popexec    arity 0   class exec
op  andexec    arity 1   class exec   is sink
op  elseexec   arity 0   class exec   is sink
op  allexec    arity 0   class exec

op  fence      arity 0   class sync   is memord
op  bar        arity 0   class sync
op  wait       arity 1   class sync   is sink memord

op  readexec   arity 1   class lane
op  ballot     arity 2   class lane
op  vany       arity 2   class lane
op  vall       arity 2   class lane
op  gany       arity 2   class lane
op  gall       arity 2   class lane
op  gpopc      arity 2   class lane
op  shuffle    arity 3   class lane
op  readlane   arity 3   class lane
op  readfrst   arity 2   class lane
op  redadd     arity 2   class lane
op  redand     arity 2   class lane
op  redor      arity 2   class lane
op  redxor     arity 2   class lane
op  redmin     arity 2   class lane
op  redmax     arity 2   class lane
op  matmul     arity 4   class lane   is shape
op  lperm      arity 3   class lane
op  gload      arity 3   class mem    is memord
op  gstore     arity 3   class mem    is sink memord

op  ftanh      arity 2   class arith

op  shflown    arity 3   class lane

# A warp-level matrix multiply-accumulate that names its fragment. frag.
#
# matmul already multiplies matrices across a wave, but the shape it carries
# is spec/ir/matrix.spec, whose four-number descriptor is AMD's and cannot
# state where NVIDIA puts a fragment. frag is the same operation over the
# wider descriptor in spec/ir/frag.spec, the mixed radix map matmul's own
# note asks for, so hmma and imma have a word the way mfma does. It is a
# second op rather than a second reading of matmul because the shape it
# points at is a different table with a different walk, and a host that
# handles one and not the other should say so by the op rather than by
# decoding a shape index and finding it in neither table.
#
# It is arity four and shaped exactly as matmul: d is the accumulator
# element this instruction writes, a and b name the low register of the
# lane's A and B runs, c is the accumulator element read back in, and the
# immediate packs the shape with the element index so the front end emits
# one frag per element of the accumulator a lane holds. The reference host
# walks the descriptor to compute the product; a card emits its own tensor
# instruction from the same shape. ldsm has no op of its own: it is a load
# and lowers in the front end to the shuffle and shared reads that scatter a
# tile into fragment order, which every host already has.

op  frag       arity 4   class lane   is shape
