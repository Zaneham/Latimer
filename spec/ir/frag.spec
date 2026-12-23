# How a warp holds a matrix fragment, as a mixed radix map.
#
# spec/ir/matrix.spec already says where an element of A, B or D lives, but
# in four numbers per operand, and its own last note says why those four
# cannot reach NVIDIA: the card takes a fragment's row from laneid >> 2 and
# its k from laneid % 4, and the AMD form reads first off the low bits of
# the lane, so no dl makes the two agree. The note names the shape that
# would close it, a list of digits over the lane and the element with a
# coefficient into each index, and this is that shape. It is a widening in
# kind, not a fifth number, so it lives in its own file and its own op
# rather than as a row matmul would have to read two ways.
#
# A map is read against a lane l, counted from the low end of the wave, and
# an item e, counted from the low end of the operand's register run. Each
# term takes a field of one of those two, a run of w bits shifted up by sh,
# and places it into one of the matrix's two logical indices at bit at, so
# the coefficient the note asks for is a power of two and the whole map is
# bit scatter. A term reads l when its source is l and e when it is i.
#
#   index = OR over the index's terms of  ((src >> sh) & (2^w - 1)) << at
#
# Because every coefficient is a place value and the fields partition the
# bits of l and e, the map is a bijection and its inverse is the same
# scatter run backwards: a field of an index at bit at goes back to l or e
# at bit sh. A host that has the accumulator element (l, e) reads d forward
# to learn its (row, col); a host that wants A[row, k] reads a backward to
# learn the lane and the item that hold it. A lane bit no term of a map
# reads is a bit that operand replicates over, and the inverse leaves it
# nought, which names the one lane that is the canonical holder.
#
# A and B are the multiplicands and their two indices are (row, k) and
# (k, col). D is the accumulator and its indices are (row, col). rw is the
# register width the run is packed at, 32 for a warp and 64 for a wave that
# pairs its registers, and an item of width t sits at bit (e mod (rw/t)) * t
# of register e / (rw/t), little-endian, the same packing matrix.spec walks.
#
# rw packs the multiplicands. cw packs the accumulator, which is a separate
# width because it need not match: a warp holds A and B in 32-bit registers
# and its f16 accumulator in 32-bit registers too, two elements to a register,
# where the f32 accumulator is one. So cw/tc is how many accumulator elements
# ride in one register, and the frag op writes one register at a time, every
# element it packs. When cw equals the accumulator type it is one element a
# register and nothing below changes.
#
# The four NVIDIA shapes below are ptx-isa-full 9.7.14.5, differenced twice:
# the field forms against the figures there, and the msz and type bits the
# SASS front end selects them by against ptxas output in the ggml corpus.
# hmma at sm75.. carries one 16-bit shape, m16n8k16, in two accumulator
# types: nv_h16816f accumulates in f32, one element a register, and
# nv_h16816h accumulates in f16, two to a register, the case that used to
# refuse at matacc. Both share A, B and the (lane, e) to (row, col) map of
# 9.7.14.5.8, differing only in tc and cw, since the accumulator layout is
# the same figure for either type. imma carries the two signed 8-bit shapes
# ggml emits, k16 and k32.
# The m16n8k8 hmma shape and the unsigned and mixed-sign imma shapes are not
# here because no ptxas output on this disk states their msz bits, and they
# refuse by name until one does rather than being guessed.
#
# The last shape is AMD's m16n16k16 f16 written in this form, the same one
# matrix.spec holds in four numbers, and it is here to show the map states
# both vendors and is differenced against lt_mmul over every cell. Its
# emission for a CDNA host is a later task; here it proves the descriptor.
#
# A term is: src sh w at, with src one of l or i. A map is: the row name,
# its terms, a slash, the second index name, its terms.

isa     ir
format  frag
source  ptx-isa-full+cdna3-isa

shape nv_h16816f w 32 m 16 n 8 k 16 ta f16 tb f16 tc f32 rw 32 cw 32 a row l 2 3 0 i 1 1 3 / k l 0 2 1 i 0 1 0 i 2 1 3 b k l 0 2 1 i 0 1 0 i 1 1 3 / n l 2 3 0 d row l 2 3 0 i 1 1 3 / col l 0 2 1 i 0 1 0

shape nv_i16816s w 32 m 16 n 8 k 16 ta i8 tb i8 tc i32 rw 32 cw 32 a row l 2 3 0 i 2 1 3 / k l 0 2 2 i 0 2 0 b k l 0 2 2 i 0 2 0 / n l 2 3 0 d row l 2 3 0 i 1 1 3 / col l 0 2 1 i 0 1 0

shape nv_i16832s w 32 m 16 n 8 k 32 ta i8 tb i8 tc i32 rw 32 cw 32 a row l 2 3 0 i 2 1 3 / k l 0 2 2 i 0 2 0 i 3 1 4 b k l 0 2 2 i 0 2 0 i 2 1 4 / n l 2 3 0 d row l 2 3 0 i 1 1 3 / col l 0 2 1 i 0 1 0

shape amd_h1616f w 64 m 16 n 16 k 16 ta f16 tb f16 tc f32 rw 64 cw 32 a row l 0 4 0 / k l 4 2 2 i 0 2 0 b k l 4 2 2 i 0 2 0 / n l 0 4 0 d row l 4 2 2 i 0 2 0 / col l 0 4 0

shape nv_h16816h w 32 m 16 n 8 k 16 ta f16 tb f16 tc f16 rw 32 cw 32 a row l 2 3 0 i 1 1 3 / k l 0 2 1 i 0 1 0 i 2 1 3 b k l 0 2 1 i 0 1 0 i 1 1 3 / n l 2 3 0 d row l 2 3 0 i 1 1 3 / col l 0 2 1 i 0 1 0
shape nv_h16816bf w 32 m 16 n 8 k 16 ta bf16 tb bf16 tc f32 rw 32 cw 32 a row l 2 3 0 i 1 1 3 / k l 0 2 1 i 0 1 0 i 2 1 3 b k l 0 2 1 i 0 1 0 i 1 1 3 / n l 2 3 0 d row l 2 3 0 i 1 1 3 / col l 0 2 1 i 0 1 0
shape nv_h16816bh w 32 m 16 n 8 k 16 ta bf16 tb bf16 tc f16 rw 32 cw 32 a row l 2 3 0 i 1 1 3 / k l 0 2 1 i 0 1 0 i 2 1 3 b k l 0 2 1 i 0 1 0 i 1 1 3 / n l 2 3 0 d row l 2 3 0 i 1 1 3 / col l 0 2 1 i 0 1 0
shape nv_t1688f w 32 m 16 n 8 k 8 ta tf32 tb tf32 tc f32 rw 32 cw 32 a row l 2 3 0 i 0 1 3 / k l 0 2 0 i 1 1 2 b k l 0 2 0 i 0 1 2 / n l 2 3 0 d row l 2 3 0 i 1 1 3 / col l 0 2 1 i 0 1 0

shape nv_w83216f w 32 m 8 n 32 k 16 ta f16 tb f16 tc f32 rw 32 cw 32 a row l 0 3 0 / k i 0 4 0 b k i 0 4 0 / n l 0 5 0 d row i 0 3 0 / col l 0 5 0
