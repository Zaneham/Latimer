# PTX to Lingua. Names IR operations only, never a host.

# redux.sync names the lanes it reduces over in a membermask and the IR
# reduces over the ones whose EXEC bit is set, so the third operand goes
# nowhere. PTX is undefined when those two sets differ, since every thread
# named in the mask has to reach the same instruction, so where redux.sync
# has an answer at all the two readings agree.

isa     ptx
format  lower
source  ptx-isa-8.0

ignore  global local const generic
ignore  uni nc rn rzi approx sync
ignore  v2 v4

lower add       int    -> iadd  %0, %1, %2
lower add       float  -> fadd  %0, %1, %2
lower sub       int    -> isub  %0, %1, %2
lower sub       float  -> fsub  %0, %1, %2
lower mul       int    mod hi  -> imulh %0, %1, %2
lower mul       int    mod lo  -> imul  %0, %1, %2
lower mul       float  -> fmul  %0, %1, %2
lower div       int    -> idiv  %0, %1, %2
lower div       float  -> fdiv  %0, %1, %2
lower rem       int    -> irem  %0, %1, %2
lower neg       int    -> ineg  %0, %1
lower neg       float  -> fneg  %0, %1
lower abs       float  -> fabs  %0, %1
lower min       int    -> imin  %0, %1, %2
lower min       float  -> fminnum %0, %1, %2
lower max       int    -> imax  %0, %1, %2
lower max       float  -> fmaxnum %0, %1, %2
lower sqrt      float  -> fsqrt %0, %1
lower rcp       float  -> frcp  %0, %1
lower rsqrt     float  -> fsqrt %t, %1 ; frcp %0, %t
lower lg2       float  -> flog2 %0, %1
lower ex2       float  -> fexp2 %0, %1
lower sin       float  -> fsin  %0, %1
lower cos       float  -> fcos  %0, %1

lower mad       int    mod hi  -> imulh %t, %1, %2 ; iadd %0, %t, %3
lower mad       int    mod lo  -> imul  %t, %1, %2 ; iadd %0, %t, %3
lower mad       float  -> fma   %0, %1, %2, %3
lower fma       float  -> fma   %0, %1, %2, %3

lower mul       u16    mod wide -> cvt %t :u32, %1 ; cvt %u :u32, %2 ; imul %0 :u32, %t, %u
lower mul       i16    mod wide -> cvt %t :i32, %1 ; cvt %u :i32, %2 ; imul %0 :i32, %t, %u
lower mul       u32    mod wide -> cvt %t :u64, %1 ; cvt %u :u64, %2 ; imul %0 :u64, %t, %u
lower mul       i32    mod wide -> cvt %t :i64, %1 ; cvt %u :i64, %2 ; imul %0 :i64, %t, %u
lower mad       u16    mod wide -> cvt %t :u32, %1 ; cvt %u :u32, %2 ; imul %t :u32, %t, %u ; iadd %0 :u32, %t, %3
lower mad       i16    mod wide -> cvt %t :i32, %1 ; cvt %u :i32, %2 ; imul %t :i32, %t, %u ; iadd %0 :i32, %t, %3
lower mad       u32    mod wide -> cvt %t :u64, %1 ; cvt %u :u64, %2 ; imul %t :u64, %t, %u ; iadd %0 :u64, %t, %3
lower mad       i32    mod wide -> cvt %t :i64, %1 ; cvt %u :i64, %2 ; imul %t :i64, %t, %u ; iadd %0 :i64, %t, %3

# mul.wide and mad.wide take a concrete type rather than int, because the
# type they widen to is not the type they are written with and a rule has
# to name both. A rule with a concrete type is matched against the
# instruction's own type and beats a rule written for the class, so the
# int rules above still cover every mul that is not wide.
#
# The widening is a convert and then a multiply at the wider type, which
# is exact: the product of two widened halves cannot leave the type it is
# computed in. Nothing new was needed in spec/ir/ops.spec for it, only
# that a step may name its own type and that a rule may ask for a second
# temporary.

lower and       any    -> band  %0, %1, %2
lower or        any    -> bor   %0, %1, %2
lower xor       any    -> bxor  %0, %1, %2
lower not       any    -> bnot  %0, %1
lower popc      any    -> bpopc %0, %1
lower clz       any    -> bclz  %0, %1
lower brev      any    -> bbrev %0, %1
lower shl       any    -> bshl  %0, %1, %2
lower shr       u16    -> bshr  %0, %1, %2
lower shr       u32    -> bshr  %0, %1, %2
lower shr       u64    -> bshr  %0, %1, %2
lower shr       int    -> bsar  %0, %1, %2
lower shr       any    -> bshr  %0, %1, %2

lower mov       any    -> mov   %0, %1
lower cvt       float  mod rmi -> ffloor %0, %1
lower cvt       float  mod rpi -> fceil  %0, %1
lower cvt       float  mod rni -> fround %0, %1
lower cvt       float  mod rzi -> ftrunc %0, %1
lower cvt       any    -> cvt   %0, %1

# The ignore list already says global, local, const and generic are one flat
# space, so cvta between them is identity. A shared address is an offset into
# the block's shared memory, and smem is where that memory begins, so going to
# generic adds it and coming back takes it away, per ptx-isa-full 9.7.9.20. A
# bare .shared means ::cta. ::cluster reaches another block's memory and no
# rule names it. The base is a 64-bit address, so there is no rule at u32.
# A kernel parameter is not in memory here at all, so .param has no address
# to convert and refuses with noaddr.

refuse cvta            mod param          noaddr
refuse cvta            mod param::entry   noaddr
lower cvta      u64    mod to.shared      -> sreg %t @smem ; isub %0, %1, %t
lower cvta      u64    mod to.shared::cta -> sreg %t @smem ; isub %0, %1, %t
lower cvta      u64    mod shared         -> sreg %t @smem ; iadd %0, %1, %t
lower cvta      u64    mod shared::cta    -> sreg %t @smem ; iadd %0, %1, %t
lower cvta      any    mod to -> mov   %0, %1
lower cvta      any    -> mov   %0, %1

lower add       float  mod rz  -> fadd  %0, %1, %2 @rtz
lower add       float  mod rm  -> fadd  %0, %1, %2 @rtn
lower add       float  mod rp  -> fadd  %0, %1, %2 @rtp
lower sub       float  mod rz  -> fsub  %0, %1, %2 @rtz
lower sub       float  mod rm  -> fsub  %0, %1, %2 @rtn
lower sub       float  mod rp  -> fsub  %0, %1, %2 @rtp
lower mul       float  mod rz  -> fmul  %0, %1, %2 @rtz
lower mul       float  mod rm  -> fmul  %0, %1, %2 @rtn
lower mul       float  mod rp  -> fmul  %0, %1, %2 @rtp
lower div       float  mod rz  -> fdiv  %0, %1, %2 @rtz
lower div       float  mod rm  -> fdiv  %0, %1, %2 @rtn
lower div       float  mod rp  -> fdiv  %0, %1, %2 @rtp
lower sqrt      float  mod rz  -> fsqrt %0, %1 @rtz
lower sqrt      float  mod rm  -> fsqrt %0, %1 @rtn
lower sqrt      float  mod rp  -> fsqrt %0, %1 @rtp
lower mad       float  mod rz  -> fma   %0, %1, %2, %3 @rtz
lower mad       float  mod rm  -> fma   %0, %1, %2, %3 @rtn
lower mad       float  mod rp  -> fma   %0, %1, %2, %3 @rtp
lower fma       float  mod rz  -> fma   %0, %1, %2, %3 @rtz
lower fma       float  mod rm  -> fma   %0, %1, %2, %3 @rtn
lower fma       float  mod rp  -> fma   %0, %1, %2, %3 @rtp
lower cvt       any    mod rz  -> cvt   %0, %1 @rtz
lower cvt       any    mod rm  -> cvt   %0, %1 @rtn
lower cvt       any    mod rp  -> cvt   %0, %1 @rtp
lower selp      any    -> sel   %0, %1, %2, %3

lower setp      any    mod eq  -> cmp %0, %1, %2 @eq
lower setp      any    mod ne  -> cmp %0, %1, %2 @ne
lower setp      any    mod lt  -> cmp %0, %1, %2 @lt
lower setp      any    mod le  -> cmp %0, %1, %2 @le
lower setp      any    mod gt  -> cmp %0, %1, %2 @gt
lower setp      any    mod ge  -> cmp %0, %1, %2 @ge
lower setp      any    mod lo  -> cmp %0, %1, %2 @lt
lower setp      any    mod ls  -> cmp %0, %1, %2 @le
lower setp      any    mod hi  -> cmp %0, %1, %2 @gt
lower setp      any    mod hs  -> cmp %0, %1, %2 @ge
lower setp      float  mod equ -> cmp %0, %1, %2 @equ
lower setp      float  mod neu -> cmp %0, %1, %2 @neu
lower setp      float  mod ltu -> cmp %0, %1, %2 @ltu
lower setp      float  mod leu -> cmp %0, %1, %2 @leu
lower setp      float  mod gtu -> cmp %0, %1, %2 @gtu
lower setp      float  mod geu -> cmp %0, %1, %2 @geu
lower setp      float  mod num -> cmp %0, %1, %2 @num
lower setp      float  mod nan -> cmp %0, %1, %2 @nan

lower ld        any    mod param -> arg %0, %1.arg
lower ld        any    mod shared -> sload  %0, %1.base, %1.off
lower ld        any    -> load  %0, %1.base, %1.off
lower st        any    mod shared -> sstore %0.base, %0.off, %1
lower st        any    -> store %0.base, %0.off, %1
lower atom      any    mod add  -> atomadd %0, %1.base, %1.off, %2
lower atom      any    mod and  -> atomand %0, %1.base, %1.off, %2
lower atom      any    mod or   -> atomor  %0, %1.base, %1.off, %2
lower atom      any    mod xor  -> atomxor %0, %1.base, %1.off, %2
lower atom      any    mod min  -> atommin %0, %1.base, %1.off, %2
lower atom      any    mod max  -> atommax %0, %1.base, %1.off, %2
lower atom      any    mod exch -> atomxch %0, %1.base, %1.off, %2
lower atom      any    mod cas  -> atomcas %0, %1.base, %1.off, %2, %3
lower vote      any    mod ballot -> ballot  %0, %1
lower vote      any    mod any    -> vany    %0, %1
lower vote      any    mod all    -> vall    %0, %1
lower redux     int    mod add -> redadd %0, %1
lower redux     int    mod min -> redmin %0, %1
lower redux     int    mod max -> redmax %0, %1
lower redux     any    mod and -> redand %0, %1
lower redux     any    mod or  -> redor  %0, %1
lower redux     any    mod xor -> redxor %0, %1

lower bra       any    -> br    %0

# A call statement never reaches this rule. 7.1 puts its .param slots and the
# st.param that fills them in a scope of their own, and none of that means
# anything apart from the call, so the front end reads the whole construct as
# one element. A callee the module defines is lowered in place at the call, and
# any other is refused by name.

lower call      any    -> call  %0
lower ret       any    -> ret
lower exit      any    -> exit
lower trap      any    -> trap

# nanosleep asks for a delay the ISA guarantees only to land in [0, 2*t],
# so nought nanoseconds is one of the durations it promises. A hint that
# lowers to nothing rather than a substitution.
#                                                ptx-isa-full 9.7.19.2

lower nanosleep any    -> nop

lower membar    any    -> fence
lower fence     any    -> fence
# bar.sync is a barrier and a fence in one instruction, so it lowers to both.
# 9.7.13.1 gives it two guarantees: prior accesses are performed relative to
# every thread participating when the barrier completes, which is the release
# half, and no new access is requested before it completes, which is the
# acquire half. The scope is the participants, which is the CTA.
#                                                       ptx-isa 9.7.13.1

lower bar       any    mod warp -> nop
lower bar       any    mod sync -> fence @release.group ; bar ; fence @acquire.group
lower bar       any    mod red mod or   -> bar ; gany  %0, %2
lower bar       any    mod red mod and  -> bar ; gall  %0, %2
lower bar       any    mod red mod popc -> bar ; gpopc %0, %2

# wmma and mma hold a matrix fragment across the warp, and which thread
# holds which element is the shape's business rather than the program's.
# spec/ir/matrix.spec declares no shape laid out the way 9.7.14.5 says
# these are, so there is nothing here to lower onto. A braced operand
# list is a fragment and not a vector, and reading it as eight separate
# accesses would load the wrong elements quietly.
#                                                ptx-isa-full 9.7.14.5

refuse wmma nomatrix
refuse mma  nomatrix
