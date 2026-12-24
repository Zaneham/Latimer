# Tensix device state, and what a Dst datum means. Explained in lower.spec.

isa     ttx
format  state
source  tt-isa-documentation@9600a914b59e03ed4a8701aa22aba145a58ead6f,tt-metal@81989dcdb8f9b340c932ae7a71a346f4f08703eb

state stateid  thd wormhole     0  0 0x1
state dstoff   thd wormhole     1  0 0xfff
state stateid  thd blackhole    0  0 0x1
state dstoff   thd blackhole    1  0 0xfff

state amodset  thd wormhole     2  0 0x1
state amod0    thd wormhole    23  0 0xffff
state amod1    thd wormhole    24  0 0xffff
state amod2    thd wormhole    25  0 0xffff
state amod3    thd wormhole    26  0 0xffff
state amod4    thd wormhole    27  0 0xffff
state amod5    thd wormhole    28  0 0xffff
state amod6    thd wormhole    29  0 0xffff
state amod7    thd wormhole    30  0 0xffff
state bias0    thd wormhole    48  0 0xffff
state bias1    thd wormhole    49  0 0xffff
state bias2    thd wormhole    50  0 0xffff
state bias3    thd wormhole    51  0 0xffff
state bias4    thd wormhole    52  0 0xffff
state bias5    thd wormhole    53  0 0xffff
state bias6    thd wormhole    54  0 0xffff
state bias7    thd wormhole    55  0 0xffff

state sfpfmte  thd blackhole    4  0 0x1
state sfpfmtb  thd blackhole    4  1 0x1e
state amod0    thd blackhole   28  0 0xffff
state amod1    thd blackhole   29  0 0xffff
state amod2    thd blackhole   30  0 0xffff
state amod3    thd blackhole   31  0 0xffff
state amod4    thd blackhole   32  0 0xffff
state amod5    thd blackhole   33  0 0xffff
state amod6    thd blackhole   34  0 0xffff
state amod7    thd blackhole   35  0 0xffff
state spincr   thd blackhole   36  0 0x3ff
state bias0    thd blackhole   47  0 0xffff
state bias1    thd blackhole   48  0 0xffff
state bias2    thd blackhole   49  0 0xffff
state bias3    thd blackhole   50  0 0xffff
state bias4    thd blackhole   51  0 0xffff
state bias5    thd blackhole   52  0 0xffff
state bias6    thd blackhole   53  0 0xffff
state bias7    thd blackhole   54  0 0xffff

state srcbovr  cfg wormhole     0  9 0x200
state srcbval  cfg wormhole     0  5 0x1e0
state srcb1    cfg wormhole     1 21 0x1e00000
state fp32en   cfg wormhole     1 30 0x40000000
state dstbase  cfg wormhole     6  0 0xffff
state srcbovr  cfg blackhole    0  9 0x200
state srcbval  cfg blackhole    0  5 0x1e0
state srcb1    cfg blackhole    1 21 0x1e00000
state fp32en   cfg blackhole    1 30 0x40000000
state dstbase  cfg blackhole    6  0 0xffff
state spbase   cfg blackhole    7  0 0xffff
state swzl32   cfg blackhole  220  0 0x1
state remap    cfg blackhole  220  1 0x2

state rwcdst   rwc wormhole     0  0 0x3ff
state rwcdcr   rwc wormhole     0  0 0x3ff
state rwcdst   rwc blackhole    0  0 0x3ff
state rwcdcr   rwc blackhole    0  0 0x3ff
state rwcsp    rwc blackhole    0  0 0x3ff
state rwcxb    rwc wormhole     0  0 0x1

state rdcolx   lan wormhole     0  0 0x1
state wrcolx   lan wormhole     0  0 0x1
state blkrd    lan wormhole     0  0 0x1
state blkwr    lan wormhole     0  0 0x1
state destidx  lan wormhole     0  0 0x1
state rdcolx   lan blackhole    0  0 0x1
state wrcolx   lan blackhole    0  0 0x1
state blkrd    lan blackhole    0  0 0x1
state blkwr    lan blackhole    0  0 0x1
state destidx  lan blackhole    0  0 0x1

state sem0     syn wormhole     0  0 0xf
state sem1     syn wormhole     1  0 0xf
state sem2     syn wormhole     2  0 0xf
state sem3     syn wormhole     3  0 0xf
state sem4     syn wormhole     4  0 0xf
state sem5     syn wormhole     5  0 0xf
state sem6     syn wormhole     6  0 0xf
state sem7     syn wormhole     7  0 0xf
state sem0     syn blackhole    0  0 0xf
state sem1     syn blackhole    1  0 0xf
state sem2     syn blackhole    2  0 0xf
state sem3     syn blackhole    3  0 0xf
state sem4     syn blackhole    4  0 0xf
state sem5     syn blackhole    5  0 0xf
state sem6     syn blackhole    6  0 0xf
state sem7     syn blackhole    7  0 0xf
state smax0    syn wormhole     0  4 0xf0
state smax1    syn wormhole     1  4 0xf0
state smax2    syn wormhole     2  4 0xf0
state smax3    syn wormhole     3  4 0xf0
state smax4    syn wormhole     4  4 0xf0
state smax5    syn wormhole     5  4 0xf0
state smax6    syn wormhole     6  4 0xf0
state smax7    syn wormhole     7  4 0xf0
state smax0    syn blackhole    0  4 0xf0
state smax1    syn blackhole    1  4 0xf0
state smax2    syn blackhole    2  4 0xf0
state smax3    syn blackhole    3  4 0xf0
state smax4    syn blackhole    4  4 0xf0
state smax5    syn blackhole    5  4 0xf0
state smax6    syn blackhole    6  4 0xf0
state smax7    syn blackhole    7  4 0xf0

dfmt wormhole    0 srcb     0 srcb     0 srcb
dfmt wormhole    1 fp16    16 fp16    16 tofp16
dfmt wormhole    2 bf16    16 bf16    16 tobf16
dfmt wormhole    3 fp32    32 fp32    32 tofp32
dfmt wormhole    4 int32   32 fp32    32 enc32
dfmt wormhole    5 int8    16 sm8     16 sm11f
dfmt wormhole    6 uint16  16 raw     16 lo
dfmt wormhole    7 hi16    16 hi      32 raw32
dfmt wormhole    8 int16   16 sm16    16 tosm16
dfmt wormhole    9 lo16    16 raw     32 rot32
dfmt wormhole   10 i32all  32 all     32 all
dfmt wormhole   11 zero     0 zero    16 zero
dfmt wormhole   12 i32sm   32 fp32sm  32 tosm32
dfmt wormhole   13 i8comp  16 sm11c   16 sm11f
dfmt wormhole   14 lo16o   16 rawlo   16 lo
dfmt wormhole   15 hi16o   16 rawhi   16 hi16s

dfmt blackhole   0 srcb     0 srcb     0 srcb
dfmt blackhole   1 fp16    16 fp16    16 tofp16
dfmt blackhole   2 bf16    16 bf16    16 tobf16
dfmt blackhole   3 fp32    32 fp32    32 tofp32
dfmt blackhole   4 int32   32 fp32    32 enc32
dfmt blackhole   5 int8    16 sm9     16 sm11f
dfmt blackhole   6 uint16  16 raw     16 lo
dfmt blackhole   7 hi16    16 hi      32 raw32
dfmt blackhole   8 int16   16 sm16    16 tosm16
dfmt blackhole   9 lo16    16 raw     32 rot32
dfmt blackhole  10 i32all  32 all     32 all
dfmt blackhole  11 zero     0 zero    16 zero
dfmt blackhole  12 i32sm   32 fp32    32 enc32
dfmt blackhole  13 i8comp  16 sm11    16 sm11f
dfmt blackhole  14 lo16o   16 rawlo   16 lo
dfmt blackhole  15 hi16o   16 rawhi   16 hi16s
