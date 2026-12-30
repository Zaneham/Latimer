# NVIDIA SASS to Lingua. Names IR operations only, never a host.
#
# Twelve instructions aren't in here at all.
#
# s2r gets its register out of spec/sass/sregs.spec, and the one index that
# file has no row for is built there too. imad64 builds a register pair.
# lop3, plop3 and shf carry their whole operation in a field,
# so a rule per value would be a table wearing a specification as a hat.
# f2f, f2i and i2f want a source and a destination of different types, and a
# rule only gets one type. frnd takes its type from two widths that have to
# agree, and a rule can test only one field. uldc reads the constant bank,
# which is an addressing mode, not an operand slot. fdivchk takes fifteen
# steps and a rule gets six. p2r spends a sel and a bor on every set bit of a
# mask that is an operand, so its length is not a property of the instruction.
#
# All twelve lower in src/fe/sass/lt_slow.c instead. Nothing else does.
#
# p2r's mask is eight bits, bit k is Pk, bit 7 reads nought, and the bits
# the mask leaves out come from slot a. spec/sass/sm70p.spec has the sweep.
# Slot a is anded with the complement of the mask and each live bit adds a
# sel of that bit against nought on its predicate, which is how a carry
# already reaches a register here. A register in the mask slot refuses on
# noslot, since only the immediate form decodes.
#
# fdivchk is three unsigned range checks on the two exponent fields, anded
# together and inverted, and spec/sass/sm70p.spec has the sweep that settled
# the bounds. Each check is a subtract and one unsigned compare, because
# lo <= x <= hi is x - lo <= hi - lo once the subtract wraps, and the third
# one takes the difference of the two exponents first so the same shape
# covers it. Nothing in it looks at a mantissa or a sign, because the card
# says neither reaches the answer.
#
# The one thing worth arguing with is that this makes Latimer decide the
# divide's fast path for itself rather than deferring to it. Forcing the
# predicate true would take the slowpath every time, and the slowpath is
# full IEEE, so every answer would still come out right. That is not a rule,
# it is a bet that nobody looks at the predicate, and the moment a kernel
# stores it the bet is lost. The bounds above are what the card does.
#
# f2i only ever rounds toward zero here. Two of its bits I got off the
# driver, because there is no document.
#
# NTZ is set on 0x105 and clear on 0x111 in every word the driver writes,
# same in every rounding mode. Five probes made it look like it tracked the
# source width, but an f32 source into a 64-bit integer takes 0x111 and
# clears it, so it follows the opcode. What it does came off the card, and
# spec/sass/sm70p.spec has the runs: it decides what a NaN converts to, 0
# when set and the top bit of the destination alone when clear, on either
# opcode. So a word carrying either value lowers, and a clear one selects
# that top bit for a NaN after the convert.
#
# FTZ we just accept, but only where the rounding lets us. A denormal
# truncates to zero anyway, so flushing it first can't change the answer,
# and the same holds for nearest, where a denormal is nowhere near the
# halfway point. Toward an infinity it stops holding: floor of a small
# negative denormal is -1 and floor of -0 is -0. So f2i and fadd both
# refuse ftz with rm or rp, and the code is nosource rather than nomod,
# because the question is what the card does and there is nobody to ask.
#
# hmma, imma and ldsm lower in the front end now, not by a rule here. The
# thing once missing was a word for the fragment, and spec/ir/frag.spec is it:
# the mixed radix map that states where NVIDIA puts a row and a k, which the
# four-number matrix.spec descriptor could not. hmma and imma decode their
# shape and type bits and hand the frag op the right shape in do_hmma and
# do_imma; an f16 accumulate is nv_h16816h, two elements to a register, and
# lowers the same way the f32 form does, while a shape no ptxas output on this
# disk differences still refuses at matfrag by name. The int8 imma shapes and
# the f16 accumulate lower to frag here but their host emission is deferred:
# the card refuses them by name, mati8 and matf16.
# ldsm is a load and scatters its tile into fragment order with the shuffle
# and shared reads every host already has, in do_ldsm. A rule gets one
# instruction and can do none of that, so the lowering is in the front end.
#
# shfl lowers in the front end rather than by a rule here. Mesa settled the
# mode at 59:58 and the ladder its immediate forms use, so spec/sass/sm70.spec
# names every field, and the one thing left was that the IR's shuffle answers
# nought for a lane it cannot reach where the card hands that lane's reader
# its own word. shflown is the word for that, and the front end computes the
# source lane from the mode, the segment and the clamp, marks a source the
# segment does not reach as one outside the section, and hands the rest to
# shflown. A rule gets one instruction and cannot do that arithmetic, so the
# lowering is in do_shfl.
#
# prmt and sgxt decode and then refuse.
#
# prmt shuffles bytes under a four nibble selector that turns up as an
# operand. Even when it's an immediate, one rule per value is sixty five
# thousand rules.
#
# sgxt keeps the low n bits of a word, n being an operand. OpSgxt::fold
# splits it three ways: zero when n is nought, the word untouched when n
# hits thirty two, a shift pair in between. Keeping the count in range costs
# an imax and an imin. The middle case is another isub and two shifts. The
# zero case wants a compare and a sel on top. Seven steps, ceiling is four.
# So the literal was never the missing half.
#
# There's a wrap bit that picks a fourth regime. sm70_encode.rs always
# writes it clear and no fold covers it, so I've got nothing there either.
#
# A bare decimal is a literal operand. Everything else carries a sigil, %
# for something read out of the instruction, @ for a mode. So a token
# starting with a digit can only be a constant. # is already the comment
# character, and $ substitutes a type over in spec/sass/corpus.spec, so
# neither of those was free.
#
# %t and %u are the two scratch values a rule can name. Why two: a rule
# whose only destination is a predicate has nowhere to stage an operand.
#
# flo counts leading zeros. OpFlo::fold takes clz of the complement when the
# signed form gets a negative word, which is clz of x xor the sign broadcast
# either way, then returns thirty one minus that. Unless
# return_shift_amount wants the raw count. Its pd is a source-was-zero
# predicate, nothing here reads it, so a live one refuses.
#
# bssy and bsync come out as nothing. They tell the hardware where lanes
# that split up meet again, and every back end works that out from the
# labels already. Nothing left for them to say.
#
# break comes out as nothing for the same reason. It takes a thread off one
# of those barriers on the way past, so it is bookkeeping on a thing that
# was already nothing here, and the card agrees it writes no register and no
# memory. Its source predicate is ignored rather than read, which is safe
# only because the rule is a nop under either answer, and that is the whole
# of the argument.
#
# meet comes out as nothing too, and what ties it to the barriers is now
# measured rather than absent. In front of a bsync it answers exactly as
# break naming that bsync's barrier answers, and leaves the active mask
# where it is; spec/sass/sm70p.spec has the rig. So it is break without a
# barrier index and it is the same nothing. Nothing has produced a
# predicated one, so unlike break it still refuses on a live predicate
# rather than ignoring it.
#
# nanosleep comes out as nothing too. It holds a lane back a while and the
# IR has no clock to hold it against. Writes no register, orders no memory.
# That last part is the whole difference between it and bar.
#
# warpsync is bar.warp.sync, a reconvergence of the lanes a mask names, and it
# comes out as nothing as well. Its reconvergence half is the labels' job, the
# one bssy and bsync already do. Its ordering half the model has no word for:
# 8.5 in spec/mm/ptx.model says the warp is not a scope, so there is no rung a
# fence could name it at, and a wave runs as one instruction stream on every
# host here, so program order already holds its accesses in order. Nothing for
# a fence to add and nowhere to hang one, so unlike bar it takes no fence. The
# mask goes unread, safe because the rule is a nop under any mask.
#
# bar is a fence either side of a rendezvous rather than a bare one, because
# on this machine the barrier is both. The driver compiles bar.sync 0 between
# a global store and a global load to STG BAR LDG with no membar anywhere,
# and PTX 9.7.13.1 says that instruction orders memory relative to every
# thread in the CTA, so the barrier is carrying the ordering itself. NAK
# reaches the same place from the other side, pairing OpMemBar with OpBar
# wherever a NIR barrier names a memory scope. Either reading, the guest has
# stated an ordering, and bar in spec/ir/ops.spec states none.
#
# The mode at 79:77 is not read yet, so bar.arrive decodes as this and takes
# the acquire half it has not earned. Too strong rather than too weak, and
# the mode is what wants naming rather than the fence.
#
# A branch target is the address after the branch plus four times the signed
# offset. NAK's arithmetic, in encode_sm70_shader, where the instruction
# pointer counts dwords.
#
# A mod names what the decoder pulled out of a field. u and s are the
# signedness of a compare, f its ordering, and the memory mods are the width
# and sign of the access.
#
# fadd carries r or k because its second operand moves between source one
# and source two depending on whether it's a register. dsetp does the same,
# which is why sm70.spec gives its register form and the rest as two
# entries. NAK hands anything that isn't a register to the src2 slot.
#
# isetp carries a second predicate in lcmp and ln. With ex set, two equal
# high halves make that predicate the answer instead of the high compare.
# That's how you build one 64-bit compare out of two 32-bit ones.
# OpISetP::fold in ir.rs is the rule, its builder isetp64 is the pair. With
# ex clear nothing reads the predicate, so the x mods are the only rules
# that name it.
#
# A compare can also take a predicate in and fold it into the answer. Doing
# nothing is a 7 in acc. Except the negate bit has to agree with the
# operation too, so and idles true while or and xor idle false.
#
# iadd3 carries two predicates in and two out, and all four idle
# differently.
#
# A predicate destination idles at Dst::None, which set_pred_dst writes as
# the true register, so pov0 and pov1 idle at 7. A predicate source idles at
# SrcRef::False, and set_pred_src writes that as the true register with the
# negate bit on, so x0 and x1 idle at 7 with xn0 and xn1 at one.
#
# Not one of them idles at nought. That one cost me an afternoon.
#
# The x that makes iadd3.x is bit 74, which is where slot c keeps its abs on
# every other ALU instruction. NAK gets away with reusing it because an
# integer source never wants abs, and OpIAdd3X sets it where OpIAdd3
# doesn't.
#
# It matters past the carries. Without it the source negate bits mean two's
# complement negate. With it they mean bitwise not. That's why the x rules
# are b32 and the rest are u32. sm70.spec still reads that bit as slot c's
# abs, so lt_slow.c is where the two readings get told apart, and any other
# slot claiming abs still refuses.
#
# OpIAdd3::fold adds the three sources as a 34-bit unsigned quantity, and
# takes a negated source very literally as !src + 1. So a negated zero
# contributes a whole 2^32 rather than nothing. pov0 is that sum reaching
# 2^32, pov1 is it reaching 2^33.
#
# Building the carry out of a three source sum wants two adds, two compares
# and an or. Five steps, ceiling is four, so the cout rules insist the third
# source is RZ and refuse otherwise.
#
# With two sources it's one compare. None negated, it's the sum below the
# first source. Exactly one negated, it's the difference at or below the
# source that wasn't, which is the borrow out of a subtract and holds at the
# negated zero too. Both negated needs a wider compare than a rule has, and
# NAK's legalize asserts it never reaches an encoder with an overflow live,
# so that one refuses. pov1 refuses everywhere, since it can only be live
# when all three sources are.
#
# The carry in is an addend, not a flag, so iadd3.x is summing five things.
# One live carry fits in four steps. Both live doesn't, and refuses.
#
# A carry becomes a nought or a one with sel rather than by adding the
# predicate. What a predicate looks like in a register is the host's
# business, not ours.
#
# The forms a rule cannot reach lower in do_iadd3 now rather than refusing on
# norule: iadd3.x with both carries in, and the two carries out, pov0 and pov1,
# that a plain three-source add produces. A rule stages an operand in one of
# two scratch values and reads one type; do_iadd3 sums the three sources as a
# 34-bit unsigned quantity in u64 the way OpIAdd3::fold states it, a negated
# source as !src + 1, then the low word is the destination and each carry out
# is that sum reaching 2^32 and 2^33. So "both live refuses" and "pov1 refuses
# everywhere" above were the rule's ceiling, not the front end's.
#
# uiadd3 I've left alone and it keeps refusing on the field. OpIAdd3X reads
# its carries with set_upred_src, out of the uniform predicate file, while
# OpIAdd3 writes its overflow with set_pred_dst, out of P0 to P6. The two
# halves of a uniform carry chain don't name the same file in NAK. So NAK is
# no evidence for what the driver's uiadd3 pair is doing, and a rule here
# would be guessing which file a predicate name meant.
#
# imad, imad64 and lea carry the same thing iadd3 does, one carry in rather
# than two, and spec/sass/sm70p.spec has what the card said. Bit 74 enables
# it, 89:87 names the predicate and 90 negates it, and with 74 clear the four
# bits do nothing at all, so the rules with no x in them ignore them.
#
# Bit 75 is slot c's negate and it reads two ways for the same reason iadd3's
# sources do. Without the enable it is a two's complement negate and the rule
# subtracts. With it, it is a bitwise not, which is why those rules are b32
# and why the not is written out: imad has no mods flag, so the negate is a
# field of its own rather than something slotv applies.
#
# imad64's negate covers the whole addend pair and its carry adds one to the
# bottom of the pair, which is do_wide's job in lt_slow.c rather than a rule
# here. A carry in and a live carry out together refuse, because the carry
# out of a three-term sum wants two compares and an or, and nothing in the
# corpus asks for the pair.
#
# lea gets the same two rules and nothing in the corpus reaches them. It is
# measured rather than assumed: with x set the card added the predicate to
# 3 + 5 and gave 9 where the refused carry gave 8.
#
# imadhi is imad64 with the low half thrown away, and it goes through the
# same code for that reason. It read as imad's rule with imulh instead of
# imul for as long as nothing had been measured with a live addend, and that
# was wrong: slot c is a register pair the way imad64's is, so the word that
# reaches the answer is Rc+1 and not Rc. I probed the opcode rather than
# reading it out of NAK. Bit 73 sits where OpIMad and OpIMad64 both put
# signed, and the high half is the one place that bit changes the answer.
#
# What settled it. ptxas builds mul.hi.u32 %a, %b, K then add %a, %b out of
# one imadhi with Rc held at nought and Rc+1 holding the addend, and the card
# answers hi(a*K) + b where the old rule answered hi(a*K). Turn the pair
# round, with mul.wide.u32 plus a 32-bit addend so Rc carries the word and
# Rc+1 is nought, and the card answers hi(a*b) plus the carry out of the low
# half where the old rule answered hi(a*b) + Rc. One arrangement each way,
# and the pair reading is the only one that gets both.
#
# It cost more than one instruction. The driver's own integer divide by a
# constant is a magic reciprocal ending in two imadhi with a live addend, so
# every div.u32, div.s32, rem.u32 and rem.s32 by a literal was silently
# wrong, and test_nested is a kernel that turns on the answer.
#
# mufu's field is NAK's MuFuOp in encoder order. Six of the ten are IR
# operations, and rsq is a sqrt and a reciprocal.
#
# rcp64h and rsq64h take the high half of a double and hand back an
# approximation of the high half of its reciprocal, which is why NAK counts
# them as fp64 rather than the f32 the rest of mufu is. tanh is the tenth.
# None of the three is anything the IR can say, so all three refuse by name.
# shf's wrap bit picks between two ways of handling a shift count past the
# width, and the card settled which is which. Take the three shifts ptxas
# builds out of shl.b32, shr.u32 and shr.s32, all of them clamping, and feed
# 0x87654321 a count at a time. Past 31 the answers stop moving: 0, 0 and
# 0xFFFFFFFF at 32, the same at 33, at 63, at 64 and at 0xFFFFFFFF. Set bit
# 75 on the first of the three, nothing else touched, and 32 gives
# 0x87654321 back, 33 gives 0x0ECA8642 and 64 gives 0x87654321. So wrap set
# is the count modulo the width and wrap clear is the count clamped to it.
#
# The 64-bit types clamp at 64, not at 32. shl.b64 of 0x8765432187654321 by
# 63 still shifts, and the high word comes out 0x80000000, so the count
# reaches 63. Bit 75 set on that same instruction turns 64 into 0, 65 into 1
# and 96 into 32, which is the count modulo 64.
#
# Clamping at 32 costs nothing here, because the shift itself runs on the
# 64-bit pair and 32 is inside it. Clamping at 64 does not fit: the IR takes
# a shift count modulo the type width, so 64 on a u64 is 0. Two of the four
# 64-bit cases do not care. A left shift keeping the low word is zero for
# any count from 32 up, and a right shift keeping the high word is zero the
# same way, so 63 answers for 64. A signed right shift does not care either,
# since a 64-bit value shifted right 63 is already the sign broadcast. That
# leaves a left shift keeping the high word and an unsigned right shift
# keeping the low word, and those two get a compare and a select.
#
# flo's shift amount form was wrong and the card said so. bfind.shiftamt.u32
# of zero is 0xFFFFFFFF in PTX, and FLO with bit 74 set answers 0xFFFFFFFF
# for zero in every combination of the other bits, while bclz answers the
# width. The unsigned rule now folds the 32 back to -1 the way GCN's
# v_ffbh_u32 already does, three extra steps. The signed one would need the
# same three on top of the four it already has, so it is gone and .SAMT with
# a sign refuses. Nothing in the corpus or in Moa emits it.
#
# vote and voteu hand their register the ballot, which is the mask of lanes
# whose predicate held. That is what the card gave back for both of them,
# and it did not change when the operation in 73:72 changed, so that field
# only decides what reaches the predicate destination. A live one refuses on
# pd anyway, which is what makes ignoring the field safe.
#
# redux carries its operation in three bits and its signedness in one, so
# it gets nine rules rather than one. and, or and xor take b32 and refuse
# outright with bit 73 set, because PTX has no signed form of those and an
# encoding nobody can produce is not one to guess at. add, min and max
# split on the bit into i32 and u32, which is where the IR keeps signedness
# anyway. The value being reduced is slot a's register, read as a field
# because the instruction decodes fixed.
#
# uimad, uflo and upopc are the vector rules over again with a uniform
# destination, and uimad64 goes through the same code imad64 does.
#
# b2r and r2b move a word into and out of state no back end can name, so the
# pair is worth nothing to a host that works its convergence out from the
# labels, the same argument bssy and bsync already lower under. r2b writes
# no register and no memory, measured, so it is a nop outright. b2r writes
# the register at 23:16, and there is no way to produce the value it writes,
# so only the RZ form is a nop and the rest refuse. In Moa two thirds of
# them are the RZ form.
#
# The ten in Moa that write a real register refuse on noname now rather than
# on norule, because norule said a rule was missing and one isn't.
#
# The obvious rule is to make the pair a save and a restore: have r2b
# remember the value in the front end and b2r hand it back. Moa argues for
# it, since all thirty-one b2r and all ten r2b are in gp_kern, the ten live
# destinations are R71, R2, R2, R16, R70, R69, R69, R69, R16 and R16, and
# the ten r2b sources are those same ten registers. Nothing else ever reads
# one. So the pair really is a save and a restore of an opaque word.
#
# It does not work, and the seed is not why. tools/bchk.ptx settles the
# entry state and the card is happy to give it: every slot of the first
# file reads nought before anything has run, on every lane, at one, eight,
# thirty-two, sixty-four, a hundred and twenty-eight and two hundred and
# fifty-six lanes, three launches each and a grid of two. A front end that
# remembered stores and started from nought would start from a value the
# card agrees with.
#
# What it would miss is the other writer. bssy installs the mask too, and
# every one of the ten live b2r reads a slot a bssy opened one to six
# instructions earlier rather than one an r2b stored. Seeded with nought
# all ten would answer nought where the card answers a mask, and the one at
# 0x250 is only the first of them rather than a special case.
#
# So the front end would have to model bssy, and what bssy installs is the
# active mask, which readexec is already the word for. That is the rule
# that nearly works, and it is worth writing down why it doesn't. Nothing
# in this file narrows EXEC. SASS divergence is a branch rather than an
# exec operation, so a block carries no exec op, and readexec then answers
# for the whole wave. That is the participant mask only where the bssy ran
# fully converged, and the first live b2r reads a barrier opened at 0x1f0,
# downstream of the predicated exit at 0x60. A rule that is right only
# while no lane has left is not a rule.
#
# break settles the rest of it. A break naming the slot takes the lanes
# running it off the mask, measured, so the word is not fixed between the
# bssy and the read even inside one block. So it stays refused.

# cs2r with a special register index of 255 hands back nought. Every one of
# them in Moa asks for the 64-bit form and the card gave nought in both
# halves. A single lane cannot tell nought from a lane number, but a lane
# number has no 64-bit reading and the high half was nought too, and cs2r
# sets no write barrier where s2r does, so it is not reading anything that
# takes time to arrive. 255 is the same sentinel RZ, URZ and PT already use.
# A 64-bit cs2r asking for any other register still refuses, since a 32-bit
# special register in a 64-bit slot would be a lie about the high word.

# membar takes a scope and fence does not, so all three scopes come out as
# fence. A CTA fence answered device wide is stronger than the guest asked
# for and never wrong for ordering, where the other direction would be. The
# scope reaches the rule as a mod rather than being ignored, so the SM scope
# NAK comments out and the four values nothing names still refuse.
#
# atomgc is the only new atomic that lowers. satom and satomc address shared
# memory, where every atomic in spec/ir/ops.spec is global, the same way
# sload and sstore are operations of their own. suatom, sucas and sured
# address an image, which the IR does not carry at all. Either one is a word
# for the IR and seven hosts, not a rule.

isa     sass
format  lower
source  nak-mesa-90320e129e94e2dd68868db068c7625f4054e547

lower nop       none  -> nop
lower bar       none  -> fence @release.group ; bar ; fence @acquire.group
lower exit      none  -> exit
lower bpt       none  -> trap
lower bssy      none  -> nop
lower bsync     none  -> nop
lower break     none  -> nop
lower meet      none  -> nop
lower nanosleep none  -> nop
lower warpsync  none  -> nop
lower ldgdepbar none  -> nop
lower depbar    none  -> nop
lower cctl      none  -> nop
lower bra       none  mod any    -> br  %off
lower bra       none  mod cond   -> brc %ps, %off
lower bra       none  mod whole  -> br  %off
lower bra       none  mod split  -> nop

lower mov       b32   -> mov  %dst, %1
lower umov      b32   -> mov  %udst, %1
lower sel       b32   -> sel  %dst, %0, %1, %ps
lower usel      b32   -> sel  %udst, %0, %1, %ups
lower fsel      f32   -> sel  %dst, %0, %1, %ps
lower iadd3     u32   mod add     -> iadd %t, %0, %1 ; iadd %dst, %t, %2
lower iadd3     u32   mod cout    -> iadd %t, %0, %1 ; cmp %pov0, %t, %0 @lt ; iadd %dst, %t, %2
lower iadd3     u32   mod cout.n0 -> iadd %t, %0, %1 ; cmp %pov0, %t, %1 @le ; iadd %dst, %t, %2
lower iadd3     u32   mod cout.n1 -> iadd %t, %0, %1 ; cmp %pov0, %t, %0 @le ; iadd %dst, %t, %2
lower iadd3     b32   mod x       -> iadd %t, %0, %1 ; iadd %dst, %t, %2
lower iadd3     b32   mod x.c0    -> sel %u, 1, 0, %x0 ; iadd %t, %0, %1 ; iadd %t, %t, %2 ; iadd %dst, %t, %u
lower iadd3     b32   mod x.c1    -> sel %u, 1, 0, %x1 ; iadd %t, %0, %1 ; iadd %t, %t, %2 ; iadd %dst, %t, %u
lower imad      u32   -> imul %t, %0, %1 ; iadd %dst, %t, %2
lower imad      u32   mod neg     -> imul %t, %0, %1 ; isub %dst, %t, %2
lower imad      b32   mod x       -> imul %t, %0, %1 ; iadd %dst, %t, %2
lower imad      b32   mod x.neg   -> bnot %u, %2 ; imul %t, %0, %1 ; iadd %dst, %t, %u
lower imad      b32   mod x.c     -> sel %u, 1, 0, %x1 ; imul %t, %0, %1 ; iadd %t, %t, %2 ; iadd %dst, %t, %u
lower imad      b32   mod x.c.neg -> sel %u, 1, 0, %x1 ; bnot %t, %2 ; iadd %u, %u, %t ; imul %t, %0, %1 ; iadd %dst, %t, %u
lower lea       u32   -> bshl %t, %0, %sh ; iadd %dst, %t, %1
lower lea       b32   mod x       -> bshl %t, %0, %sh ; iadd %dst, %t, %1
lower lea       b32   mod x.c     -> sel %u, 1, 0, %x1 ; bshl %t, %0, %sh ; iadd %t, %t, %1 ; iadd %dst, %t, %u
lower uiadd3    u32   mod add     -> iadd %t, %0, %1 ; iadd %udst, %t, %2
lower uiadd3    b32   mod x       -> iadd %t, %0, %1 ; iadd %udst, %t, %2
lower uiadd3    b32   mod x.c0    -> sel %u, 1, 0, %x0 ; iadd %t, %0, %1 ; iadd %t, %t, %2 ; iadd %udst, %t, %u
lower uiadd3    b32   mod x.c1    -> sel %u, 1, 0, %x1 ; iadd %t, %0, %1 ; iadd %t, %t, %2 ; iadd %udst, %t, %u
lower ulea      u32   -> bshl %t, %0, %sh ; iadd %udst, %t, %1
lower iabs      i32   -> ineg %t, %1 ; imax %dst, %1, %t
lower imnmx     u32   mod u.min  -> imin %dst, %0, %1
lower imnmx     u32   mod u.max  -> imax %dst, %0, %1
lower imnmx     i32   mod s.min  -> imin %dst, %0, %1
lower imnmx     i32   mod s.max  -> imax %dst, %0, %1
lower brev      b32   -> bbrev %dst, %1
lower popc      b32   -> bpopc %dst, %1
lower upopc     b32   -> bpopc %udst, %1
lower uimad     u32   -> imul %t, %0, %1 ; iadd %udst, %t, %2
lower vote      b32   -> ballot %dst, %ps
lower voteu     b32   -> ballot %udst, %ps
lower r2ur      b32   -> readfrst %udst, %ra
lower redux     b32   mod and    -> redand %udst, %ra
lower redux     b32   mod or     -> redor  %udst, %ra
lower redux     b32   mod xor    -> redxor %udst, %ra
lower redux     i32   mod add.s  -> redadd %udst, %ra
lower redux     u32   mod add.u  -> redadd %udst, %ra
lower redux     i32   mod min.s  -> redmin %udst, %ra
lower redux     u32   mod min.u  -> redmin %udst, %ra
lower redux     i32   mod max.s  -> redmax %udst, %ra
lower redux     u32   mod max.u  -> redmax %udst, %ra
lower b2r       none  mod dead -> nop
lower r2b       none  -> nop

lower membar    none  mod cta -> fence
lower membar    none  mod gpu -> fence
lower membar    none  mod sys -> fence
lower membar2   none  -> fence

lower flo       u32   mod u        -> bclz %t, %1 ; isub %dst, 31, %t
lower flo       u32   mod u.samt   -> bclz %t, %1 ; bshr %u, %t, 5 ; ineg %u, %u ; bor %dst, %t, %u
lower flo       i32   mod s        -> bsar %t, %1, 31 ; bxor %u, %1, %t ; bclz %t, %u ; isub %dst, 31, %t

lower uflo      u32   mod u        -> bclz %t, %1 ; isub %udst, 31, %t
lower uflo      u32   mod u.samt   -> bclz %t, %1 ; bshr %u, %t, 5 ; ineg %u, %u ; bor %udst, %t, %u
lower uflo      i32   mod s        -> bsar %t, %1, 31 ; bxor %u, %1, %t ; bclz %t, %u ; isub %udst, 31, %t

lower isetp     u32   mod u.eq   -> cmp %pd, %0, %1 @eq
lower isetp     u32   mod u.ne   -> cmp %pd, %0, %1 @ne
lower isetp     u32   mod u.lt   -> cmp %pd, %0, %1 @lt
lower isetp     u32   mod u.le   -> cmp %pd, %0, %1 @le
lower isetp     u32   mod u.gt   -> cmp %pd, %0, %1 @gt
lower isetp     u32   mod u.ge   -> cmp %pd, %0, %1 @ge
lower isetp     i32   mod s.eq   -> cmp %pd, %0, %1 @eq
lower isetp     i32   mod s.ne   -> cmp %pd, %0, %1 @ne
lower isetp     i32   mod s.lt   -> cmp %pd, %0, %1 @lt
lower isetp     i32   mod s.le   -> cmp %pd, %0, %1 @le
lower isetp     i32   mod s.gt   -> cmp %pd, %0, %1 @gt
lower isetp     i32   mod s.ge   -> cmp %pd, %0, %1 @ge

lower isetp     u32   mod u.eq.and    -> cmp %t, %0, %1 @eq ; band %pd, %t, %acc
lower isetp     u32   mod u.ne.and    -> cmp %t, %0, %1 @ne ; band %pd, %t, %acc
lower isetp     u32   mod u.lt.and    -> cmp %t, %0, %1 @lt ; band %pd, %t, %acc
lower isetp     u32   mod u.le.and    -> cmp %t, %0, %1 @le ; band %pd, %t, %acc
lower isetp     u32   mod u.gt.and    -> cmp %t, %0, %1 @gt ; band %pd, %t, %acc
lower isetp     u32   mod u.ge.and    -> cmp %t, %0, %1 @ge ; band %pd, %t, %acc

lower isetp     u32   mod u.eq.or     -> cmp %t, %0, %1 @eq ; bor %pd, %t, %acc
lower isetp     u32   mod u.ne.or     -> cmp %t, %0, %1 @ne ; bor %pd, %t, %acc
lower isetp     u32   mod u.lt.or     -> cmp %t, %0, %1 @lt ; bor %pd, %t, %acc
lower isetp     u32   mod u.le.or     -> cmp %t, %0, %1 @le ; bor %pd, %t, %acc
lower isetp     u32   mod u.gt.or     -> cmp %t, %0, %1 @gt ; bor %pd, %t, %acc
lower isetp     u32   mod u.ge.or     -> cmp %t, %0, %1 @ge ; bor %pd, %t, %acc

lower isetp     u32   mod u.eq.xor    -> cmp %t, %0, %1 @eq ; bxor %pd, %t, %acc
lower isetp     u32   mod u.ne.xor    -> cmp %t, %0, %1 @ne ; bxor %pd, %t, %acc
lower isetp     u32   mod u.lt.xor    -> cmp %t, %0, %1 @lt ; bxor %pd, %t, %acc
lower isetp     u32   mod u.le.xor    -> cmp %t, %0, %1 @le ; bxor %pd, %t, %acc
lower isetp     u32   mod u.gt.xor    -> cmp %t, %0, %1 @gt ; bxor %pd, %t, %acc
lower isetp     u32   mod u.ge.xor    -> cmp %t, %0, %1 @ge ; bxor %pd, %t, %acc

lower isetp     i32   mod s.eq.and    -> cmp %t, %0, %1 @eq ; band %pd, %t, %acc
lower isetp     i32   mod s.ne.and    -> cmp %t, %0, %1 @ne ; band %pd, %t, %acc
lower isetp     i32   mod s.lt.and    -> cmp %t, %0, %1 @lt ; band %pd, %t, %acc
lower isetp     i32   mod s.le.and    -> cmp %t, %0, %1 @le ; band %pd, %t, %acc
lower isetp     i32   mod s.gt.and    -> cmp %t, %0, %1 @gt ; band %pd, %t, %acc
lower isetp     i32   mod s.ge.and    -> cmp %t, %0, %1 @ge ; band %pd, %t, %acc

lower isetp     i32   mod s.eq.or     -> cmp %t, %0, %1 @eq ; bor %pd, %t, %acc
lower isetp     i32   mod s.ne.or     -> cmp %t, %0, %1 @ne ; bor %pd, %t, %acc
lower isetp     i32   mod s.lt.or     -> cmp %t, %0, %1 @lt ; bor %pd, %t, %acc
lower isetp     i32   mod s.le.or     -> cmp %t, %0, %1 @le ; bor %pd, %t, %acc
lower isetp     i32   mod s.gt.or     -> cmp %t, %0, %1 @gt ; bor %pd, %t, %acc
lower isetp     i32   mod s.ge.or     -> cmp %t, %0, %1 @ge ; bor %pd, %t, %acc

lower isetp     i32   mod s.eq.xor    -> cmp %t, %0, %1 @eq ; bxor %pd, %t, %acc
lower isetp     i32   mod s.ne.xor    -> cmp %t, %0, %1 @ne ; bxor %pd, %t, %acc
lower isetp     i32   mod s.lt.xor    -> cmp %t, %0, %1 @lt ; bxor %pd, %t, %acc
lower isetp     i32   mod s.le.xor    -> cmp %t, %0, %1 @le ; bxor %pd, %t, %acc
lower isetp     i32   mod s.gt.xor    -> cmp %t, %0, %1 @gt ; bxor %pd, %t, %acc
lower isetp     i32   mod s.ge.xor    -> cmp %t, %0, %1 @ge ; bxor %pd, %t, %acc

lower isetp     u32   mod u.eq.x -> cmp %u, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     u32   mod u.ne.x -> cmp %u, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     u32   mod u.lt.x -> cmp %u, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     u32   mod u.le.x -> cmp %u, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     u32   mod u.gt.x -> cmp %u, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     u32   mod u.ge.x -> cmp %u, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     i32   mod s.eq.x -> cmp %u, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     i32   mod s.ne.x -> cmp %u, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     i32   mod s.lt.x -> cmp %u, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     i32   mod s.le.x -> cmp %u, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     i32   mod s.gt.x -> cmp %u, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t
lower isetp     i32   mod s.ge.x -> cmp %u, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t

lower isetp     u32   mod u.eq.x.and  -> cmp %u, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc
lower isetp     u32   mod u.ne.x.and  -> cmp %u, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc
lower isetp     u32   mod u.lt.x.and  -> cmp %u, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc
lower isetp     u32   mod u.le.x.and  -> cmp %u, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc
lower isetp     u32   mod u.gt.x.and  -> cmp %u, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc
lower isetp     u32   mod u.ge.x.and  -> cmp %u, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc

lower isetp     u32   mod u.eq.x.or   -> cmp %u, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc
lower isetp     u32   mod u.ne.x.or   -> cmp %u, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc
lower isetp     u32   mod u.lt.x.or   -> cmp %u, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc
lower isetp     u32   mod u.le.x.or   -> cmp %u, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc
lower isetp     u32   mod u.gt.x.or   -> cmp %u, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc
lower isetp     u32   mod u.ge.x.or   -> cmp %u, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc

lower isetp     u32   mod u.eq.x.xor  -> cmp %u, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc
lower isetp     u32   mod u.ne.x.xor  -> cmp %u, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc
lower isetp     u32   mod u.lt.x.xor  -> cmp %u, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc
lower isetp     u32   mod u.le.x.xor  -> cmp %u, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc
lower isetp     u32   mod u.gt.x.xor  -> cmp %u, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc
lower isetp     u32   mod u.ge.x.xor  -> cmp %u, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc

lower isetp     i32   mod s.eq.x.and  -> cmp %u, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc
lower isetp     i32   mod s.ne.x.and  -> cmp %u, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc
lower isetp     i32   mod s.lt.x.and  -> cmp %u, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc
lower isetp     i32   mod s.le.x.and  -> cmp %u, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc
lower isetp     i32   mod s.gt.x.and  -> cmp %u, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc
lower isetp     i32   mod s.ge.x.and  -> cmp %u, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; band %pd, %pd, %acc

lower isetp     i32   mod s.eq.x.or   -> cmp %u, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc
lower isetp     i32   mod s.ne.x.or   -> cmp %u, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc
lower isetp     i32   mod s.lt.x.or   -> cmp %u, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc
lower isetp     i32   mod s.le.x.or   -> cmp %u, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc
lower isetp     i32   mod s.gt.x.or   -> cmp %u, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc
lower isetp     i32   mod s.ge.x.or   -> cmp %u, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bor %pd, %pd, %acc

lower isetp     i32   mod s.eq.x.xor  -> cmp %u, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc
lower isetp     i32   mod s.ne.x.xor  -> cmp %u, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc
lower isetp     i32   mod s.lt.x.xor  -> cmp %u, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc
lower isetp     i32   mod s.le.x.xor  -> cmp %u, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc
lower isetp     i32   mod s.gt.x.xor  -> cmp %u, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc
lower isetp     i32   mod s.ge.x.xor  -> cmp %u, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %pd, %lcmp, %u, %t ; bxor %pd, %pd, %acc

lower uisetp    u32   mod u.eq   -> cmp %upd, %0, %1 @eq
lower uisetp    u32   mod u.ne   -> cmp %upd, %0, %1 @ne
lower uisetp    u32   mod u.lt   -> cmp %upd, %0, %1 @lt
lower uisetp    u32   mod u.le   -> cmp %upd, %0, %1 @le
lower uisetp    u32   mod u.gt   -> cmp %upd, %0, %1 @gt
lower uisetp    u32   mod u.ge   -> cmp %upd, %0, %1 @ge
lower uisetp    i32   mod s.eq   -> cmp %upd, %0, %1 @eq
lower uisetp    i32   mod s.ne   -> cmp %upd, %0, %1 @ne
lower uisetp    i32   mod s.lt   -> cmp %upd, %0, %1 @lt
lower uisetp    i32   mod s.le   -> cmp %upd, %0, %1 @le
lower uisetp    i32   mod s.gt   -> cmp %upd, %0, %1 @gt
lower uisetp    i32   mod s.ge   -> cmp %upd, %0, %1 @ge
lower uisetp    u32   mod u.eq.and    -> cmp %t, %0, %1 @eq ; band %upd, %t, %uacc
lower uisetp    u32   mod u.ne.and    -> cmp %t, %0, %1 @ne ; band %upd, %t, %uacc
lower uisetp    u32   mod u.lt.and    -> cmp %t, %0, %1 @lt ; band %upd, %t, %uacc
lower uisetp    u32   mod u.le.and    -> cmp %t, %0, %1 @le ; band %upd, %t, %uacc
lower uisetp    u32   mod u.gt.and    -> cmp %t, %0, %1 @gt ; band %upd, %t, %uacc
lower uisetp    u32   mod u.ge.and    -> cmp %t, %0, %1 @ge ; band %upd, %t, %uacc
lower uisetp    u32   mod u.eq.or     -> cmp %t, %0, %1 @eq ; bor %upd, %t, %uacc
lower uisetp    u32   mod u.ne.or     -> cmp %t, %0, %1 @ne ; bor %upd, %t, %uacc
lower uisetp    u32   mod u.lt.or     -> cmp %t, %0, %1 @lt ; bor %upd, %t, %uacc
lower uisetp    u32   mod u.le.or     -> cmp %t, %0, %1 @le ; bor %upd, %t, %uacc
lower uisetp    u32   mod u.gt.or     -> cmp %t, %0, %1 @gt ; bor %upd, %t, %uacc
lower uisetp    u32   mod u.ge.or     -> cmp %t, %0, %1 @ge ; bor %upd, %t, %uacc
lower uisetp    u32   mod u.eq.xor    -> cmp %t, %0, %1 @eq ; bxor %upd, %t, %uacc
lower uisetp    u32   mod u.ne.xor    -> cmp %t, %0, %1 @ne ; bxor %upd, %t, %uacc
lower uisetp    u32   mod u.lt.xor    -> cmp %t, %0, %1 @lt ; bxor %upd, %t, %uacc
lower uisetp    u32   mod u.le.xor    -> cmp %t, %0, %1 @le ; bxor %upd, %t, %uacc
lower uisetp    u32   mod u.gt.xor    -> cmp %t, %0, %1 @gt ; bxor %upd, %t, %uacc
lower uisetp    u32   mod u.ge.xor    -> cmp %t, %0, %1 @ge ; bxor %upd, %t, %uacc
lower uisetp    i32   mod s.eq.and    -> cmp %t, %0, %1 @eq ; band %upd, %t, %uacc
lower uisetp    i32   mod s.ne.and    -> cmp %t, %0, %1 @ne ; band %upd, %t, %uacc
lower uisetp    i32   mod s.lt.and    -> cmp %t, %0, %1 @lt ; band %upd, %t, %uacc
lower uisetp    i32   mod s.le.and    -> cmp %t, %0, %1 @le ; band %upd, %t, %uacc
lower uisetp    i32   mod s.gt.and    -> cmp %t, %0, %1 @gt ; band %upd, %t, %uacc
lower uisetp    i32   mod s.ge.and    -> cmp %t, %0, %1 @ge ; band %upd, %t, %uacc
lower uisetp    i32   mod s.eq.or     -> cmp %t, %0, %1 @eq ; bor %upd, %t, %uacc
lower uisetp    i32   mod s.ne.or     -> cmp %t, %0, %1 @ne ; bor %upd, %t, %uacc
lower uisetp    i32   mod s.lt.or     -> cmp %t, %0, %1 @lt ; bor %upd, %t, %uacc
lower uisetp    i32   mod s.le.or     -> cmp %t, %0, %1 @le ; bor %upd, %t, %uacc
lower uisetp    i32   mod s.gt.or     -> cmp %t, %0, %1 @gt ; bor %upd, %t, %uacc
lower uisetp    i32   mod s.ge.or     -> cmp %t, %0, %1 @ge ; bor %upd, %t, %uacc
lower uisetp    i32   mod s.eq.xor    -> cmp %t, %0, %1 @eq ; bxor %upd, %t, %uacc
lower uisetp    i32   mod s.ne.xor    -> cmp %t, %0, %1 @ne ; bxor %upd, %t, %uacc
lower uisetp    i32   mod s.lt.xor    -> cmp %t, %0, %1 @lt ; bxor %upd, %t, %uacc
lower uisetp    i32   mod s.le.xor    -> cmp %t, %0, %1 @le ; bxor %upd, %t, %uacc
lower uisetp    i32   mod s.gt.xor    -> cmp %t, %0, %1 @gt ; bxor %upd, %t, %uacc
lower uisetp    i32   mod s.ge.xor    -> cmp %t, %0, %1 @ge ; bxor %upd, %t, %uacc
lower uisetp    u32   mod u.eq.x -> cmp %upd, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    u32   mod u.ne.x -> cmp %upd, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    u32   mod u.lt.x -> cmp %upd, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    u32   mod u.le.x -> cmp %upd, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    u32   mod u.gt.x -> cmp %upd, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    u32   mod u.ge.x -> cmp %upd, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    i32   mod s.eq.x -> cmp %upd, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    i32   mod s.ne.x -> cmp %upd, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    i32   mod s.lt.x -> cmp %upd, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    i32   mod s.le.x -> cmp %upd, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    i32   mod s.gt.x -> cmp %upd, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    i32   mod s.ge.x -> cmp %upd, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t
lower uisetp    u32   mod u.eq.x.and  -> cmp %upd, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    u32   mod u.ne.x.and  -> cmp %upd, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    u32   mod u.lt.x.and  -> cmp %upd, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    u32   mod u.le.x.and  -> cmp %upd, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    u32   mod u.gt.x.and  -> cmp %upd, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    u32   mod u.ge.x.and  -> cmp %upd, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    u32   mod u.eq.x.or   -> cmp %upd, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    u32   mod u.ne.x.or   -> cmp %upd, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    u32   mod u.lt.x.or   -> cmp %upd, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    u32   mod u.le.x.or   -> cmp %upd, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    u32   mod u.gt.x.or   -> cmp %upd, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    u32   mod u.ge.x.or   -> cmp %upd, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    u32   mod u.eq.x.xor  -> cmp %upd, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    u32   mod u.ne.x.xor  -> cmp %upd, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    u32   mod u.lt.x.xor  -> cmp %upd, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    u32   mod u.le.x.xor  -> cmp %upd, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    u32   mod u.gt.x.xor  -> cmp %upd, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    u32   mod u.ge.x.xor  -> cmp %upd, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    i32   mod s.eq.x.and  -> cmp %upd, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    i32   mod s.ne.x.and  -> cmp %upd, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    i32   mod s.lt.x.and  -> cmp %upd, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    i32   mod s.le.x.and  -> cmp %upd, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    i32   mod s.gt.x.and  -> cmp %upd, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    i32   mod s.ge.x.and  -> cmp %upd, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; band %upd, %upd, %uacc
lower uisetp    i32   mod s.eq.x.or   -> cmp %upd, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    i32   mod s.ne.x.or   -> cmp %upd, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    i32   mod s.lt.x.or   -> cmp %upd, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    i32   mod s.le.x.or   -> cmp %upd, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    i32   mod s.gt.x.or   -> cmp %upd, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    i32   mod s.ge.x.or   -> cmp %upd, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bor %upd, %upd, %uacc
lower uisetp    i32   mod s.eq.x.xor  -> cmp %upd, %0, %1 @eq ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    i32   mod s.ne.x.xor  -> cmp %upd, %0, %1 @ne ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    i32   mod s.lt.x.xor  -> cmp %upd, %0, %1 @lt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    i32   mod s.le.x.xor  -> cmp %upd, %0, %1 @le ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    i32   mod s.gt.x.xor  -> cmp %upd, %0, %1 @gt ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc
lower uisetp    i32   mod s.ge.x.xor  -> cmp %upd, %0, %1 @ge ; cmp %t, %0, %1 @eq ; sel %upd, %lcmp, %upd, %t ; bxor %upd, %upd, %uacc

lower fadd      f32   mod r      -> fadd %dst, %0, %1
lower fadd      f32   mod r.sat      -> fadd %dst, %0, %1 ; fsat %dst, %dst
lower fadd      f32   mod k      -> fadd %dst, %0, %2
lower fadd      f32   mod k.sat      -> fadd %dst, %0, %2 ; fsat %dst, %dst
lower fadd      f32   mod r.ftz  -> fftz %t, %1 ; fftz %dst, %0 ; fadd %dst, %dst, %t ; fftz %dst, %dst
lower fadd      f32   mod r.ftz.sat  -> fftz %t, %1 ; fftz %dst, %0 ; fadd %dst, %dst, %t ; fftz %dst, %dst ; fsat %dst, %dst
lower fadd      f32   mod k.ftz  -> fftz %t, %2 ; fftz %dst, %0 ; fadd %dst, %dst, %t ; fftz %dst, %dst
lower fadd      f32   mod k.ftz.sat  -> fftz %t, %2 ; fftz %dst, %0 ; fadd %dst, %dst, %t ; fftz %dst, %dst ; fsat %dst, %dst
lower fmul      f32   -> fmul %dst, %0, %1
lower fmul      f32   mod sat        -> fmul %dst, %0, %1 ; fsat %dst, %dst
lower dadd      f64   -> fadd %dst, %0, %2
lower dmul      f64   -> fmul %dst, %0, %1
lower dfma      f64   -> fma  %dst, %0, %1, %2
lower ffma      f32   -> fma  %dst, %0, %1, %2
lower ffma      f32   mod sat        -> fma  %dst, %0, %1, %2 ; fsat %dst, %dst

lower fadd      f32   mod r.rm   -> fadd %dst, %0, %1 @rtn
lower fadd      f32   mod r.rm.sat   -> fadd %dst, %0, %1 @rtn ; fsat %dst, %dst
lower fadd      f32   mod r.rp   -> fadd %dst, %0, %1 @rtp
lower fadd      f32   mod r.rp.sat   -> fadd %dst, %0, %1 @rtp ; fsat %dst, %dst
lower fadd      f32   mod r.rz   -> fadd %dst, %0, %1 @rtz
lower fadd      f32   mod r.rz.sat   -> fadd %dst, %0, %1 @rtz ; fsat %dst, %dst
lower fadd      f32   mod k.rm   -> fadd %dst, %0, %2 @rtn
lower fadd      f32   mod k.rm.sat   -> fadd %dst, %0, %2 @rtn ; fsat %dst, %dst
lower fadd      f32   mod k.rp   -> fadd %dst, %0, %2 @rtp
lower fadd      f32   mod k.rp.sat   -> fadd %dst, %0, %2 @rtp ; fsat %dst, %dst
lower fadd      f32   mod k.rz   -> fadd %dst, %0, %2 @rtz
lower fadd      f32   mod k.rz.sat   -> fadd %dst, %0, %2 @rtz ; fsat %dst, %dst
refuse fadd     mod r.ftz.rm   nosource
refuse fadd     mod r.ftz.rp   nosource
lower fadd      f32   mod r.ftz.rz -> fftz %t, %1 ; fftz %dst, %0 ; fadd %dst, %dst, %t @rtz ; fftz %dst, %dst
lower fadd      f32   mod r.ftz.rz.sat -> fftz %t, %1 ; fftz %dst, %0 ; fadd %dst, %dst, %t @rtz ; fftz %dst, %dst ; fsat %dst, %dst
refuse fadd     mod k.ftz.rm   nosource
refuse fadd     mod k.ftz.rp   nosource
lower fadd      f32   mod k.ftz.rz -> fftz %t, %2 ; fftz %dst, %0 ; fadd %dst, %dst, %t @rtz ; fftz %dst, %dst
lower fadd      f32   mod k.ftz.rz.sat -> fftz %t, %2 ; fftz %dst, %0 ; fadd %dst, %dst, %t @rtz ; fftz %dst, %dst ; fsat %dst, %dst

lower fmul      f32   mod ftz    -> fftz %t, %1 ; fftz %dst, %0 ; fmul %dst, %dst, %t ; fftz %dst, %dst
lower fmul      f32   mod ftz.sat    -> fftz %t, %1 ; fftz %dst, %0 ; fmul %dst, %dst, %t ; fftz %dst, %dst ; fsat %dst, %dst
refuse fmul     mod ftz.rm     nosource
refuse fmul     mod ftz.rp     nosource
lower fmul      f32   mod ftz.rz -> fftz %t, %1 ; fftz %dst, %0 ; fmul %dst, %dst, %t @rtz ; fftz %dst, %dst
lower fmul      f32   mod ftz.rz.sat -> fftz %t, %1 ; fftz %dst, %0 ; fmul %dst, %dst, %t @rtz ; fftz %dst, %dst ; fsat %dst, %dst
lower ffma      f32   mod ftz    -> fftz %t, %1 ; fftz %u, %2 ; fftz %dst, %0 ; fma %dst, %dst, %t, %u ; fftz %dst, %dst
lower ffma      f32   mod ftz.sat    -> fftz %t, %1 ; fftz %u, %2 ; fftz %dst, %0 ; fma %dst, %dst, %t, %u ; fftz %dst, %dst ; fsat %dst, %dst
refuse ffma     mod ftz.rm     nosource
refuse ffma     mod ftz.rp     nosource
lower ffma      f32   mod ftz.rz -> fftz %t, %1 ; fftz %u, %2 ; fftz %dst, %0 ; fma %dst, %dst, %t, %u @rtz ; fftz %dst, %dst
lower ffma      f32   mod ftz.rz.sat -> fftz %t, %1 ; fftz %u, %2 ; fftz %dst, %0 ; fma %dst, %dst, %t, %u @rtz ; fftz %dst, %dst ; fsat %dst, %dst

lower fmul      f32   mod rm     -> fmul %dst, %0, %1 @rtn
lower fmul      f32   mod rm.sat     -> fmul %dst, %0, %1 @rtn ; fsat %dst, %dst
lower fmul      f32   mod rp     -> fmul %dst, %0, %1 @rtp
lower fmul      f32   mod rp.sat     -> fmul %dst, %0, %1 @rtp ; fsat %dst, %dst
lower fmul      f32   mod rz     -> fmul %dst, %0, %1 @rtz
lower fmul      f32   mod rz.sat     -> fmul %dst, %0, %1 @rtz ; fsat %dst, %dst
lower ffma      f32   mod rm     -> fma  %dst, %0, %1, %2 @rtn
lower ffma      f32   mod rm.sat     -> fma  %dst, %0, %1, %2 @rtn ; fsat %dst, %dst
lower ffma      f32   mod rp     -> fma  %dst, %0, %1, %2 @rtp
lower ffma      f32   mod rp.sat     -> fma  %dst, %0, %1, %2 @rtp ; fsat %dst, %dst
lower ffma      f32   mod rz     -> fma  %dst, %0, %1, %2 @rtz
lower ffma      f32   mod rz.sat     -> fma  %dst, %0, %1, %2 @rtz ; fsat %dst, %dst

lower dadd      f64   mod rm     -> fadd %dst, %0, %2 @rtn
lower dadd      f64   mod rp     -> fadd %dst, %0, %2 @rtp
lower dadd      f64   mod rz     -> fadd %dst, %0, %2 @rtz
lower dmul      f64   mod rm     -> fmul %dst, %0, %1 @rtn
lower dmul      f64   mod rp     -> fmul %dst, %0, %1 @rtp
lower dmul      f64   mod rz     -> fmul %dst, %0, %1 @rtz
lower dfma      f64   mod rm     -> fma  %dst, %0, %1, %2 @rtn
lower dfma      f64   mod rp     -> fma  %dst, %0, %1, %2 @rtp
lower dfma      f64   mod rz     -> fma  %dst, %0, %1, %2 @rtz
lower fmnmx     f32   mod min    -> fminnum %dst, %0, %1
lower fmnmx     f32   mod max    -> fmaxnum %dst, %0, %1
lower fmnmx     f32   mod min.ftz -> fftz %t, %1 ; fftz %dst, %0 ; fminnum %dst, %dst, %t
lower fmnmx     f32   mod max.ftz -> fftz %t, %1 ; fftz %dst, %0 ; fmaxnum %dst, %dst, %t

lower fsetp     f32   mod f.eq   -> cmp %pd, %0, %1 @eq
lower fsetp     f32   mod f.ne   -> cmp %pd, %0, %1 @ne
lower fsetp     f32   mod f.lt   -> cmp %pd, %0, %1 @lt
lower fsetp     f32   mod f.le   -> cmp %pd, %0, %1 @le
lower fsetp     f32   mod f.gt   -> cmp %pd, %0, %1 @gt
lower fsetp     f32   mod f.ge   -> cmp %pd, %0, %1 @ge
lower fsetp     f32   mod f.equ  -> cmp %pd, %0, %1 @equ
lower fsetp     f32   mod f.neu  -> cmp %pd, %0, %1 @neu
lower fsetp     f32   mod f.ltu  -> cmp %pd, %0, %1 @ltu
lower fsetp     f32   mod f.leu  -> cmp %pd, %0, %1 @leu
lower fsetp     f32   mod f.gtu  -> cmp %pd, %0, %1 @gtu
lower fsetp     f32   mod f.geu  -> cmp %pd, %0, %1 @geu
lower fsetp     f32   mod f.num  -> cmp %pd, %0, %1 @num
lower fsetp     f32   mod f.nan  -> cmp %pd, %0, %1 @nan

lower fsetp     f32   mod f.eq.and    -> cmp %t, %0, %1 @eq ; band %pd, %t, %acc
lower fsetp     f32   mod f.ne.and    -> cmp %t, %0, %1 @ne ; band %pd, %t, %acc
lower fsetp     f32   mod f.lt.and    -> cmp %t, %0, %1 @lt ; band %pd, %t, %acc
lower fsetp     f32   mod f.le.and    -> cmp %t, %0, %1 @le ; band %pd, %t, %acc
lower fsetp     f32   mod f.gt.and    -> cmp %t, %0, %1 @gt ; band %pd, %t, %acc
lower fsetp     f32   mod f.ge.and    -> cmp %t, %0, %1 @ge ; band %pd, %t, %acc
lower fsetp     f32   mod f.equ.and   -> cmp %t, %0, %1 @equ ; band %pd, %t, %acc
lower fsetp     f32   mod f.neu.and   -> cmp %t, %0, %1 @neu ; band %pd, %t, %acc
lower fsetp     f32   mod f.ltu.and   -> cmp %t, %0, %1 @ltu ; band %pd, %t, %acc
lower fsetp     f32   mod f.leu.and   -> cmp %t, %0, %1 @leu ; band %pd, %t, %acc
lower fsetp     f32   mod f.gtu.and   -> cmp %t, %0, %1 @gtu ; band %pd, %t, %acc
lower fsetp     f32   mod f.geu.and   -> cmp %t, %0, %1 @geu ; band %pd, %t, %acc
lower fsetp     f32   mod f.num.and   -> cmp %t, %0, %1 @num ; band %pd, %t, %acc
lower fsetp     f32   mod f.nan.and   -> cmp %t, %0, %1 @nan ; band %pd, %t, %acc

lower fsetp     f32   mod f.eq.or     -> cmp %t, %0, %1 @eq ; bor %pd, %t, %acc
lower fsetp     f32   mod f.ne.or     -> cmp %t, %0, %1 @ne ; bor %pd, %t, %acc
lower fsetp     f32   mod f.lt.or     -> cmp %t, %0, %1 @lt ; bor %pd, %t, %acc
lower fsetp     f32   mod f.le.or     -> cmp %t, %0, %1 @le ; bor %pd, %t, %acc
lower fsetp     f32   mod f.gt.or     -> cmp %t, %0, %1 @gt ; bor %pd, %t, %acc
lower fsetp     f32   mod f.ge.or     -> cmp %t, %0, %1 @ge ; bor %pd, %t, %acc
lower fsetp     f32   mod f.equ.or    -> cmp %t, %0, %1 @equ ; bor %pd, %t, %acc
lower fsetp     f32   mod f.neu.or    -> cmp %t, %0, %1 @neu ; bor %pd, %t, %acc
lower fsetp     f32   mod f.ltu.or    -> cmp %t, %0, %1 @ltu ; bor %pd, %t, %acc
lower fsetp     f32   mod f.leu.or    -> cmp %t, %0, %1 @leu ; bor %pd, %t, %acc
lower fsetp     f32   mod f.gtu.or    -> cmp %t, %0, %1 @gtu ; bor %pd, %t, %acc
lower fsetp     f32   mod f.geu.or    -> cmp %t, %0, %1 @geu ; bor %pd, %t, %acc
lower fsetp     f32   mod f.num.or    -> cmp %t, %0, %1 @num ; bor %pd, %t, %acc
lower fsetp     f32   mod f.nan.or    -> cmp %t, %0, %1 @nan ; bor %pd, %t, %acc

lower fsetp     f32   mod f.eq.xor    -> cmp %t, %0, %1 @eq ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.ne.xor    -> cmp %t, %0, %1 @ne ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.lt.xor    -> cmp %t, %0, %1 @lt ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.le.xor    -> cmp %t, %0, %1 @le ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.gt.xor    -> cmp %t, %0, %1 @gt ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.ge.xor    -> cmp %t, %0, %1 @ge ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.equ.xor   -> cmp %t, %0, %1 @equ ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.neu.xor   -> cmp %t, %0, %1 @neu ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.ltu.xor   -> cmp %t, %0, %1 @ltu ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.leu.xor   -> cmp %t, %0, %1 @leu ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.gtu.xor   -> cmp %t, %0, %1 @gtu ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.geu.xor   -> cmp %t, %0, %1 @geu ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.num.xor   -> cmp %t, %0, %1 @num ; bxor %pd, %t, %acc
lower fsetp     f32   mod f.nan.xor   -> cmp %t, %0, %1 @nan ; bxor %pd, %t, %acc

lower fsetp     f32   mod f.eq.ftz      -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @eq
lower fsetp     f32   mod f.ne.ftz      -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ne
lower fsetp     f32   mod f.lt.ftz      -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @lt
lower fsetp     f32   mod f.le.ftz      -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @le
lower fsetp     f32   mod f.gt.ftz      -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @gt
lower fsetp     f32   mod f.ge.ftz      -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ge
lower fsetp     f32   mod f.equ.ftz     -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @equ
lower fsetp     f32   mod f.neu.ftz     -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @neu
lower fsetp     f32   mod f.ltu.ftz     -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ltu
lower fsetp     f32   mod f.leu.ftz     -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @leu
lower fsetp     f32   mod f.gtu.ftz     -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @gtu
lower fsetp     f32   mod f.geu.ftz     -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @geu
lower fsetp     f32   mod f.num.ftz     -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @num
lower fsetp     f32   mod f.nan.ftz     -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @nan

lower fsetp     f32   mod f.eq.and.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @eq ; band %pd, %pd, %acc
lower fsetp     f32   mod f.ne.and.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ne ; band %pd, %pd, %acc
lower fsetp     f32   mod f.lt.and.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @lt ; band %pd, %pd, %acc
lower fsetp     f32   mod f.le.and.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @le ; band %pd, %pd, %acc
lower fsetp     f32   mod f.gt.and.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @gt ; band %pd, %pd, %acc
lower fsetp     f32   mod f.ge.and.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ge ; band %pd, %pd, %acc
lower fsetp     f32   mod f.equ.and.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @equ ; band %pd, %pd, %acc
lower fsetp     f32   mod f.neu.and.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @neu ; band %pd, %pd, %acc
lower fsetp     f32   mod f.ltu.and.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ltu ; band %pd, %pd, %acc
lower fsetp     f32   mod f.leu.and.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @leu ; band %pd, %pd, %acc
lower fsetp     f32   mod f.gtu.and.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @gtu ; band %pd, %pd, %acc
lower fsetp     f32   mod f.geu.and.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @geu ; band %pd, %pd, %acc
lower fsetp     f32   mod f.num.and.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @num ; band %pd, %pd, %acc
lower fsetp     f32   mod f.nan.and.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @nan ; band %pd, %pd, %acc

lower fsetp     f32   mod f.eq.or.ftz   -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @eq ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.ne.or.ftz   -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ne ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.lt.or.ftz   -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @lt ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.le.or.ftz   -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @le ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.gt.or.ftz   -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @gt ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.ge.or.ftz   -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ge ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.equ.or.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @equ ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.neu.or.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @neu ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.ltu.or.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ltu ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.leu.or.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @leu ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.gtu.or.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @gtu ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.geu.or.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @geu ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.num.or.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @num ; bor %pd, %pd, %acc
lower fsetp     f32   mod f.nan.or.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @nan ; bor %pd, %pd, %acc

lower fsetp     f32   mod f.eq.xor.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @eq ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.ne.xor.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ne ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.lt.xor.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @lt ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.le.xor.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @le ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.gt.xor.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @gt ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.ge.xor.ftz  -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ge ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.equ.xor.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @equ ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.neu.xor.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @neu ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.ltu.xor.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @ltu ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.leu.xor.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @leu ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.gtu.xor.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @gtu ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.geu.xor.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @geu ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.num.xor.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @num ; bxor %pd, %pd, %acc
lower fsetp     f32   mod f.nan.xor.ftz -> fftz %t, %0 ; fftz %u, %1 ; cmp %pd, %t, %u @nan ; bxor %pd, %pd, %acc

# The card's sin and cos count in turns. cos of a quarter is nought and sin of
# it is one, and the driver multiplies by one over two pi before it asks. Two
# pi is not a literal a rule can hold, so both are written out in
# src/fe/sass/lt_slow.c. Per pythia/asm/lt_trig.sass.
lower mufu      f32   mod exp2   -> fexp2 %dst, %1
lower mufu      f32   mod log2   -> flog2 %dst, %1
lower mufu      f32   mod rcp    -> frcp  %dst, %1
lower mufu      f32   mod sqrt   -> fsqrt %dst, %1
lower mufu      f32   mod rsq    -> fsqrt %t, %1 ; frcp %dst, %t
lower mufu      f32   mod tanh   -> ftanh %dst, %1

# The packed half set. %N.lo16 and %N.hi16 are the two halves of an ALU
# slot, which is the sentence the GCN side already says about a field. A
# slot is not a field on this side, so the rule language grew the same word
# for a slot index rather than a general expression: the low half needs no
# sigil anywhere else, because a step at a sixteen-bit type already means
# the low sixteen, but a packed rule reads both halves of the same operand
# in one line and naming only one of them reads as though the other were
# the whole register.
#
# The swizzle never reaches a rule. { swizzle } says which half of the
# source feeds which half of the result, so it is a question about the
# operand and the front end answers it where it resolves one: Xx makes
# both halves read the low one, Yy makes both read the high one, and the
# value NAK names only for a scalar f16 source is a value nothing on a
# packed opcode explains, so it refuses. One rule an instruction, and the
# mod key stays out of it.
#
# hadd2 gets its rule and every one of them in ggml still refuses, on the
# f32 bit. That is deliberate: the rule is right for what the bit clear
# means, and what it set means is a separate question with its own answer
# below.

# hadd2 with bit 78 set is a different instruction wearing the same opcode.
# NAK carries the bit as a flag called f32 on an add of two F16v2 sources
# and says nothing else about it, and every one of the 243006 in ggml has
# the same shape: slot a is RZ negated, slot b carries the swizzle, and one
# f32 comes out. pythia/tools/sprobe put the rest of the space to the card
# and the card refuses it: with slot a anything but a negated RZ the launch
# stops with an illegal instruction, so there is no general form to describe
# and no way to measure one. obj/nvx/hadd2f32.jrnl has the runs.
#
# The addend drops out rather than being ignored. Slot a is RZ, so both its
# halves are nought, and the negate makes them minus nought. Minus nought
# plus x is x for every x under round to nearest, minus nought included,
# and f16 to f32 is exact, so the answer is the selected half converted and
# the add cannot move it.

lower hadd2     f16   -> fadd %t, %0.lo16, %1.lo16 ; fadd %u, %0.hi16, %1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %dst, %t, %u :b32
lower hmul2     f16   -> fmul %t, %0.lo16, %1.lo16 ; fmul %u, %0.hi16, %1.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %dst, %t, %u :b32
lower hfma2     f16   -> fma %t, %0.lo16, %1.lo16, %2.lo16 ; fma %u, %0.hi16, %1.hi16, %2.hi16 ; bshl %t, %t, 16 :b32 ; bshr %t, %t, 16 :b32 ; bshl %u, %u, 16 :b32 ; bor %dst, %t, %u :b32
lower hadd2     f32   mod cvt -> mov %t, %1.lo16 :f16 ; cvt %dst, %t
refuse hadd2    mod f32  nosource
lower hadd2     f32   mod cvt2 -> mov %t, %2.lo16 :f16 ; cvt %dst, %t
refuse hadd2    mod far  nosource

lower ldg       u8    mod u8     -> load %dst, %base, %off
lower ldg       i8    mod s8     -> load %dst, %base, %off
lower ldg       u16   mod u16    -> load %dst, %base, %off
lower ldg       i16   mod s16    -> load %dst, %base, %off
lower ldg       b32   mod b32    -> load %dst, %base, %off
lower ldg       b64   mod b64    -> load %dst, %base, %off
lower ldg       b64   mod b128   -> load %dst, %base, %off ; iadd %t, %off, 8 ; load %dst.hi, %base, %t

lower stg       u8    mod u8     -> store %base, %off, %rb
lower stg       i8    mod s8     -> store %base, %off, %rb
lower stg       u16   mod u16    -> store %base, %off, %rb
lower stg       i16   mod s16    -> store %base, %off, %rb
lower stg       b32   mod b32    -> store %base, %off, %rb
lower stg       b64   mod b64    -> store %base, %off, %rb
lower stg       b64   mod b128   -> store %base, %off, %rb ; iadd %t, %off, 8 ; store %base, %t, %rb.hi

lower lds       u8    mod u8     -> sload %dst, %base, %off
lower lds       i8    mod s8     -> sload %dst, %base, %off
lower lds       u16   mod u16    -> sload %dst, %base, %off
lower lds       i16   mod s16    -> sload %dst, %base, %off
lower lds       b32   mod b32    -> sload %dst, %base, %off
lower lds       b64   mod b64    -> sload %dst, %base, %off
lower lds       b64   mod b128   -> sload %dst, %base, %off ; iadd %t, %off, 8 ; sload %dst.hi, %base, %t

lower sts       u8    mod u8     -> sstore %base, %off, %rb
lower sts       i8    mod s8     -> sstore %base, %off, %rb
lower sts       u16   mod u16    -> sstore %base, %off, %rb
lower sts       i16   mod s16    -> sstore %base, %off, %rb
lower sts       b32   mod b32    -> sstore %base, %off, %rb
lower sts       b64   mod b64    -> sstore %base, %off, %rb
lower sts       b64   mod b128   -> sstore %base, %off, %rb ; iadd %t, %off, 8 ; sstore %base, %t, %rb.hi

lower ldl       u8    mod u8     -> lload %dst, %base, %off
lower ldl       i8    mod s8     -> lload %dst, %base, %off
lower ldl       u16   mod u16    -> lload %dst, %base, %off
lower ldl       i16   mod s16    -> lload %dst, %base, %off
lower ldl       b32   mod b32    -> lload %dst, %base, %off
lower ldl       b64   mod b64    -> lload %dst, %base, %off
lower ldl       b64   mod b128   -> lload %dst, %base, %off ; iadd %t, %off, 8 ; lload %dst.hi, %base, %t

lower stl       u8    mod u8     -> lstore %base, %off, %rb
lower stl       i8    mod s8     -> lstore %base, %off, %rb
lower stl       u16   mod u16    -> lstore %base, %off, %rb
lower stl       i16   mod s16    -> lstore %base, %off, %rb
lower stl       b32   mod b32    -> lstore %base, %off, %rb
lower stl       b64   mod b64    -> lstore %base, %off, %rb
lower stl       b64   mod b128   -> lstore %base, %off, %rb ; iadd %t, %off, 8 ; lstore %base, %t, %rb.hi

lower ld        u8    mod u8     -> gload %dst, %base, %off
lower ld        i8    mod s8     -> gload %dst, %base, %off
lower ld        u16   mod u16    -> gload %dst, %base, %off
lower ld        i16   mod s16    -> gload %dst, %base, %off
lower ld        b32   mod b32    -> gload %dst, %base, %off
lower ld        b64   mod b64    -> gload %dst, %base, %off
lower ld        b64   mod b128   -> gload %dst, %base, %off ; iadd %t, %off, 8 ; gload %dst.hi, %base, %t

lower st        u8    mod u8     -> gstore %base, %off, %rb
lower st        i8    mod s8     -> gstore %base, %off, %rb
lower st        u16   mod u16    -> gstore %base, %off, %rb
lower st        i16   mod s16    -> gstore %base, %off, %rb
lower st        b32   mod b32    -> gstore %base, %off, %rb
lower st        b64   mod b64    -> gstore %base, %off, %rb
lower st        b64   mod b128   -> gstore %base, %off, %rb ; iadd %t, %off, 8 ; gstore %base, %t, %rb.hi

lower atomg     u32   mod add    -> atomadd %dst, %base, %off, %rb
lower atomg     u32   mod min    -> atommin %dst, %base, %off, %rb
lower atomg     u32   mod max    -> atommax %dst, %base, %off, %rb
lower atomg     u32   mod and    -> atomand %dst, %base, %off, %rb
lower atomg     u32   mod or     -> atomor  %dst, %base, %off, %rb
lower atomg     u32   mod xor    -> atomxor %dst, %base, %off, %rb
lower atomg     u32   mod exch   -> atomxch %dst, %base, %off, %rb
lower atomgc    u32   -> atomcas %dst, %base, %off, %rb, %rc

lower red       u32   mod add    -> atomadd %dst, %base, %off, %rb
lower red       u32   mod min    -> atommin %dst, %base, %off, %rb
lower red       u32   mod max    -> atommax %dst, %base, %off, %rb
lower red       u32   mod and    -> atomand %dst, %base, %off, %rb
lower red       u32   mod or     -> atomor  %dst, %base, %off, %rb
lower red       u32   mod xor    -> atomxor %dst, %base, %off, %rb

lower dsetp     f64   mod f.eq.r       -> cmp %pd, %0, %1 @eq
lower dsetp     f64   mod f.eq.k       -> cmp %pd, %0, %2 @eq
lower dsetp     f64   mod f.ne.r       -> cmp %pd, %0, %1 @ne
lower dsetp     f64   mod f.ne.k       -> cmp %pd, %0, %2 @ne
lower dsetp     f64   mod f.lt.r       -> cmp %pd, %0, %1 @lt
lower dsetp     f64   mod f.lt.k       -> cmp %pd, %0, %2 @lt
lower dsetp     f64   mod f.le.r       -> cmp %pd, %0, %1 @le
lower dsetp     f64   mod f.le.k       -> cmp %pd, %0, %2 @le
lower dsetp     f64   mod f.gt.r       -> cmp %pd, %0, %1 @gt
lower dsetp     f64   mod f.gt.k       -> cmp %pd, %0, %2 @gt
lower dsetp     f64   mod f.ge.r       -> cmp %pd, %0, %1 @ge
lower dsetp     f64   mod f.ge.k       -> cmp %pd, %0, %2 @ge
lower dsetp     f64   mod f.equ.r      -> cmp %pd, %0, %1 @equ
lower dsetp     f64   mod f.equ.k      -> cmp %pd, %0, %2 @equ
lower dsetp     f64   mod f.neu.r      -> cmp %pd, %0, %1 @neu
lower dsetp     f64   mod f.neu.k      -> cmp %pd, %0, %2 @neu
lower dsetp     f64   mod f.ltu.r      -> cmp %pd, %0, %1 @ltu
lower dsetp     f64   mod f.ltu.k      -> cmp %pd, %0, %2 @ltu
lower dsetp     f64   mod f.leu.r      -> cmp %pd, %0, %1 @leu
lower dsetp     f64   mod f.leu.k      -> cmp %pd, %0, %2 @leu
lower dsetp     f64   mod f.gtu.r      -> cmp %pd, %0, %1 @gtu
lower dsetp     f64   mod f.gtu.k      -> cmp %pd, %0, %2 @gtu
lower dsetp     f64   mod f.geu.r      -> cmp %pd, %0, %1 @geu
lower dsetp     f64   mod f.geu.k      -> cmp %pd, %0, %2 @geu
lower dsetp     f64   mod f.num.r      -> cmp %pd, %0, %1 @num
lower dsetp     f64   mod f.num.k      -> cmp %pd, %0, %2 @num
lower dsetp     f64   mod f.nan.r      -> cmp %pd, %0, %1 @nan
lower dsetp     f64   mod f.nan.k      -> cmp %pd, %0, %2 @nan

lower dsetp     f64   mod f.eq.and.r   -> cmp %t, %0, %1 @eq ; band %pd, %t, %acc
lower dsetp     f64   mod f.eq.and.k   -> cmp %t, %0, %2 @eq ; band %pd, %t, %acc
lower dsetp     f64   mod f.ne.and.r   -> cmp %t, %0, %1 @ne ; band %pd, %t, %acc
lower dsetp     f64   mod f.ne.and.k   -> cmp %t, %0, %2 @ne ; band %pd, %t, %acc
lower dsetp     f64   mod f.lt.and.r   -> cmp %t, %0, %1 @lt ; band %pd, %t, %acc
lower dsetp     f64   mod f.lt.and.k   -> cmp %t, %0, %2 @lt ; band %pd, %t, %acc
lower dsetp     f64   mod f.le.and.r   -> cmp %t, %0, %1 @le ; band %pd, %t, %acc
lower dsetp     f64   mod f.le.and.k   -> cmp %t, %0, %2 @le ; band %pd, %t, %acc
lower dsetp     f64   mod f.gt.and.r   -> cmp %t, %0, %1 @gt ; band %pd, %t, %acc
lower dsetp     f64   mod f.gt.and.k   -> cmp %t, %0, %2 @gt ; band %pd, %t, %acc
lower dsetp     f64   mod f.ge.and.r   -> cmp %t, %0, %1 @ge ; band %pd, %t, %acc
lower dsetp     f64   mod f.ge.and.k   -> cmp %t, %0, %2 @ge ; band %pd, %t, %acc
lower dsetp     f64   mod f.equ.and.r  -> cmp %t, %0, %1 @equ ; band %pd, %t, %acc
lower dsetp     f64   mod f.equ.and.k  -> cmp %t, %0, %2 @equ ; band %pd, %t, %acc
lower dsetp     f64   mod f.neu.and.r  -> cmp %t, %0, %1 @neu ; band %pd, %t, %acc
lower dsetp     f64   mod f.neu.and.k  -> cmp %t, %0, %2 @neu ; band %pd, %t, %acc
lower dsetp     f64   mod f.ltu.and.r  -> cmp %t, %0, %1 @ltu ; band %pd, %t, %acc
lower dsetp     f64   mod f.ltu.and.k  -> cmp %t, %0, %2 @ltu ; band %pd, %t, %acc
lower dsetp     f64   mod f.leu.and.r  -> cmp %t, %0, %1 @leu ; band %pd, %t, %acc
lower dsetp     f64   mod f.leu.and.k  -> cmp %t, %0, %2 @leu ; band %pd, %t, %acc
lower dsetp     f64   mod f.gtu.and.r  -> cmp %t, %0, %1 @gtu ; band %pd, %t, %acc
lower dsetp     f64   mod f.gtu.and.k  -> cmp %t, %0, %2 @gtu ; band %pd, %t, %acc
lower dsetp     f64   mod f.geu.and.r  -> cmp %t, %0, %1 @geu ; band %pd, %t, %acc
lower dsetp     f64   mod f.geu.and.k  -> cmp %t, %0, %2 @geu ; band %pd, %t, %acc
lower dsetp     f64   mod f.num.and.r  -> cmp %t, %0, %1 @num ; band %pd, %t, %acc
lower dsetp     f64   mod f.num.and.k  -> cmp %t, %0, %2 @num ; band %pd, %t, %acc
lower dsetp     f64   mod f.nan.and.r  -> cmp %t, %0, %1 @nan ; band %pd, %t, %acc
lower dsetp     f64   mod f.nan.and.k  -> cmp %t, %0, %2 @nan ; band %pd, %t, %acc

lower dsetp     f64   mod f.eq.or.r    -> cmp %t, %0, %1 @eq ; bor %pd, %t, %acc
lower dsetp     f64   mod f.eq.or.k    -> cmp %t, %0, %2 @eq ; bor %pd, %t, %acc
lower dsetp     f64   mod f.ne.or.r    -> cmp %t, %0, %1 @ne ; bor %pd, %t, %acc
lower dsetp     f64   mod f.ne.or.k    -> cmp %t, %0, %2 @ne ; bor %pd, %t, %acc
lower dsetp     f64   mod f.lt.or.r    -> cmp %t, %0, %1 @lt ; bor %pd, %t, %acc
lower dsetp     f64   mod f.lt.or.k    -> cmp %t, %0, %2 @lt ; bor %pd, %t, %acc
lower dsetp     f64   mod f.le.or.r    -> cmp %t, %0, %1 @le ; bor %pd, %t, %acc
lower dsetp     f64   mod f.le.or.k    -> cmp %t, %0, %2 @le ; bor %pd, %t, %acc
lower dsetp     f64   mod f.gt.or.r    -> cmp %t, %0, %1 @gt ; bor %pd, %t, %acc
lower dsetp     f64   mod f.gt.or.k    -> cmp %t, %0, %2 @gt ; bor %pd, %t, %acc
lower dsetp     f64   mod f.ge.or.r    -> cmp %t, %0, %1 @ge ; bor %pd, %t, %acc
lower dsetp     f64   mod f.ge.or.k    -> cmp %t, %0, %2 @ge ; bor %pd, %t, %acc
lower dsetp     f64   mod f.equ.or.r   -> cmp %t, %0, %1 @equ ; bor %pd, %t, %acc
lower dsetp     f64   mod f.equ.or.k   -> cmp %t, %0, %2 @equ ; bor %pd, %t, %acc
lower dsetp     f64   mod f.neu.or.r   -> cmp %t, %0, %1 @neu ; bor %pd, %t, %acc
lower dsetp     f64   mod f.neu.or.k   -> cmp %t, %0, %2 @neu ; bor %pd, %t, %acc
lower dsetp     f64   mod f.ltu.or.r   -> cmp %t, %0, %1 @ltu ; bor %pd, %t, %acc
lower dsetp     f64   mod f.ltu.or.k   -> cmp %t, %0, %2 @ltu ; bor %pd, %t, %acc
lower dsetp     f64   mod f.leu.or.r   -> cmp %t, %0, %1 @leu ; bor %pd, %t, %acc
lower dsetp     f64   mod f.leu.or.k   -> cmp %t, %0, %2 @leu ; bor %pd, %t, %acc
lower dsetp     f64   mod f.gtu.or.r   -> cmp %t, %0, %1 @gtu ; bor %pd, %t, %acc
lower dsetp     f64   mod f.gtu.or.k   -> cmp %t, %0, %2 @gtu ; bor %pd, %t, %acc
lower dsetp     f64   mod f.geu.or.r   -> cmp %t, %0, %1 @geu ; bor %pd, %t, %acc
lower dsetp     f64   mod f.geu.or.k   -> cmp %t, %0, %2 @geu ; bor %pd, %t, %acc
lower dsetp     f64   mod f.num.or.r   -> cmp %t, %0, %1 @num ; bor %pd, %t, %acc
lower dsetp     f64   mod f.num.or.k   -> cmp %t, %0, %2 @num ; bor %pd, %t, %acc
lower dsetp     f64   mod f.nan.or.r   -> cmp %t, %0, %1 @nan ; bor %pd, %t, %acc
lower dsetp     f64   mod f.nan.or.k   -> cmp %t, %0, %2 @nan ; bor %pd, %t, %acc

lower dsetp     f64   mod f.eq.xor.r   -> cmp %t, %0, %1 @eq ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.eq.xor.k   -> cmp %t, %0, %2 @eq ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.ne.xor.r   -> cmp %t, %0, %1 @ne ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.ne.xor.k   -> cmp %t, %0, %2 @ne ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.lt.xor.r   -> cmp %t, %0, %1 @lt ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.lt.xor.k   -> cmp %t, %0, %2 @lt ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.le.xor.r   -> cmp %t, %0, %1 @le ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.le.xor.k   -> cmp %t, %0, %2 @le ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.gt.xor.r   -> cmp %t, %0, %1 @gt ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.gt.xor.k   -> cmp %t, %0, %2 @gt ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.ge.xor.r   -> cmp %t, %0, %1 @ge ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.ge.xor.k   -> cmp %t, %0, %2 @ge ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.equ.xor.r  -> cmp %t, %0, %1 @equ ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.equ.xor.k  -> cmp %t, %0, %2 @equ ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.neu.xor.r  -> cmp %t, %0, %1 @neu ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.neu.xor.k  -> cmp %t, %0, %2 @neu ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.ltu.xor.r  -> cmp %t, %0, %1 @ltu ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.ltu.xor.k  -> cmp %t, %0, %2 @ltu ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.leu.xor.r  -> cmp %t, %0, %1 @leu ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.leu.xor.k  -> cmp %t, %0, %2 @leu ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.gtu.xor.r  -> cmp %t, %0, %1 @gtu ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.gtu.xor.k  -> cmp %t, %0, %2 @gtu ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.geu.xor.r  -> cmp %t, %0, %1 @geu ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.geu.xor.k  -> cmp %t, %0, %2 @geu ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.num.xor.r  -> cmp %t, %0, %1 @num ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.num.xor.k  -> cmp %t, %0, %2 @num ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.nan.xor.r  -> cmp %t, %0, %1 @nan ; bxor %pd, %t, %acc
lower dsetp     f64   mod f.nan.xor.k  -> cmp %t, %0, %2 @nan ; bxor %pd, %t, %acc
