# What an AMDGCN wait or cache maintenance instruction is worth, per target.
#
# AMDGPUUsage maps an ordering onto a sequence. This file reads those tables
# backwards, from sequence to ordering, because a guest binary hands us one
# instruction at a time and never the LLVM node the sequence came from. Each
# row is the ordering and scope that one instruction carries on its own, so
# that a sequence lowers to a set of fences whose join is at least the
# ordering the sequence was emitted for.
#
# Reading it backwards is sound in one direction only. A row may claim more
# than the instruction delivers and the translation is then slower than it
# needed to be; a row that claims less is a wrong answer under contention.
# So where a bit combination is one AMDGPUUsage never emits, the row takes
# the strongest reach the instruction has rather than guessing at a weaker
# one, and says so.
#
# Two mechanisms split the work and the split is the whole of this file.
#
# A wait orders the wave against itself. It makes nothing visible and
# invalidates nothing, so its reach is the scope at which the memory system
# is already coherent with no cache maintenance. That scope is read off the
# tables as the widest one whose release sequence is the wait alone, and it
# falls as the cache hierarchy grows: system on gfx6-gfx9, agent once gfx90a
# adds an L2 writeback to the system release, group once gfx942 needs that
# writeback for an agent release too.
#
# A cache maintenance instruction supplies the reach and only one half of the
# ordering. A writeback is the release half, an invalidate is the acquire
# half, and the bits say how far each goes.
#
# The RDNA line splits the counters instead of the caches. Plain s_waitcnt on
# gfx10 and gfx11 has vmcnt, expcnt and lgkmcnt and no vscnt, so it cannot
# drain a vector store and cannot be the release half of anything wider than
# LDS. s_waitcnt_vscnt is that half, and on those targets it is the whole of
# a system release because AMDGPUUsage names no cache instruction in the
# gfx10-gfx11 release sequence at any scope.
#
# nt is not here. It is a cache policy hint on an access, llvm-mc encodes
# buffer_inv nt to the same word as buffer_inv, and no AMDGPUUsage sequence
# selects on it. It orders nothing.
#
# Nothing in this file was measured. There is no AMD card on this desk.

isa     gcn
format  gcnmem
source  llvm-amdgpu-usage@b72f1f9f6b02d31c415beec1bc6d3689aacd68d6

# ---- Waits ----
#
# gfx6-gfx9 release at agent and at system is the wait alone.
#                                     AMDHSA Memory Model Code Sequences GFX6-GFX9

mem s_waitcnt           any     acqrel  system  in gfx900

# gfx90a release at agent is the wait alone, at system it needs buffer_wbl2.
#                                     AMDHSA Memory Model Code Sequences GFX90A

mem s_waitcnt           any     acqrel  agent   in gfx90a

# gfx942 release at agent needs buffer_wbl2 sc1, so the wait stops at the
# workgroup.                          AMDHSA Memory Model Code Sequences GFX942

mem s_waitcnt           any     acqrel  group   in gfx942

# gfx10-gfx11 and gfx12 alike: plain s_waitcnt drains no vector store, so it
# is a release for LDS and nothing wider.
#                                     AMDHSA Memory Model Code Sequences GFX10-GFX11

mem s_waitcnt           any     acqrel  group   in gfx1010..
mem s_waitcnt_vmcnt     any     acqrel  group   in gfx1010..gfx1151
mem s_waitcnt_expcnt    any     acqrel  group   in gfx1010..gfx1151
mem s_waitcnt_lgkmcnt   any     acqrel  group   in gfx1010..gfx1151

# The vector store counter is the release half, and on gfx10-gfx11 it is the
# whole of a release at every scope because those sequences name no cache
# instruction.                        AMDHSA Memory Model Code Sequences GFX10-GFX11

mem s_waitcnt_vscnt     any     release system  in gfx1010..gfx1151

# s_wait_idle waits every counter, vscnt included, which on gfx10-gfx11 is
# the whole of a release at system. gfx12 puts global_wb in that sequence, so
# there it stops where the other waits do.
#                                     AMDHSA Memory Model Code Sequences GFX12

mem s_wait_idle         any     acqrel  system  in gfx1010..gfx1151
mem s_wait_idle         any     acqrel  group   in gfx1200

mem s_wait_loadcnt      any     acqrel  group   in gfx1200
mem s_wait_storecnt     any     acqrel  group   in gfx1200
mem s_wait_dscnt        any     acqrel  group   in gfx1200
mem s_wait_kmcnt        any     acqrel  group   in gfx1200
mem s_wait_expcnt       any     acqrel  group   in gfx1200
mem s_wait_samplecnt    any     acqrel  group   in gfx1200
mem s_wait_bvhcnt       any     acqrel  group   in gfx1200
mem s_wait_loadcnt_dscnt  any   acqrel  group   in gfx1200
mem s_wait_storecnt_dscnt any   acqrel  group   in gfx1200

# ---- Cache maintenance ----
#
# The L1 invalidate is the acquire half. On gfx6-gfx9 it is the whole of an
# acquire at system; on gfx90a the system acquire adds buffer_invl2, so there
# it reaches the agent and no further. gfx942 names it in no sequence at all,
# having buffer_inv instead, so it takes the widest reach it has.
#                                     AMDHSA Memory Model Code Sequences GFX6-GFX9

mem buffer_wbinvl1      any     acquire system  in gfx900
mem buffer_wbinvl1_vol  any     acquire system  in gfx900
mem buffer_wbinvl1      any     acquire agent   in gfx90a
mem buffer_wbinvl1_vol  any     acquire agent   in gfx90a
mem buffer_wbinvl1      any     acquire system  in gfx942
mem buffer_wbinvl1_vol  any     acquire system  in gfx942

# gfx90a has no bits on either L2 instruction and uses each at system only.
#                                     AMDHSA Memory Model Code Sequences GFX90A

mem buffer_invl2        any     acquire system  in gfx90a
mem buffer_wbl2         any     release system  in gfx90a

# gfx942 puts the reach in sc0 and sc1. sc0 is the L1, sc1 is the L2, and the
# three combinations AMDGPUUsage emits are workgroup, agent and system in
# that order. Neither instruction is emitted with both bits clear, so that
# row takes the widest reach rather than reading a bare word as a no-op.
#                                     AMDHSA Memory Model Code Sequences GFX942

mem buffer_inv          none    acquire system  in gfx942
mem buffer_inv          sc0     acquire group   in gfx942
mem buffer_inv          sc1     acquire agent   in gfx942
mem buffer_inv          sc0sc1  acquire system  in gfx942

# buffer_wbl2 sc0 alone is emitted nowhere either, and takes the same reading.

mem buffer_wbl2         none    release system  in gfx942
mem buffer_wbl2         sc0     release system  in gfx942
mem buffer_wbl2         sc1     release agent   in gfx942
mem buffer_wbl2         sc0sc1  release system  in gfx942

# gfx10-gfx11 name the two levels in the mnemonic and carry no bits. GL0 is
# the per-CU cache and appears in the workgroup acquire; GL1 appears only in
# the acquire at agent and system.
#                                     AMDHSA Memory Model Code Sequences GFX10-GFX11

mem buffer_gl0_inv      any     acquire group   in gfx1010..gfx1151
mem buffer_gl1_inv      any     acquire system  in gfx1010..gfx1151

# ---- Accesses ----
#
# The other half of the same reading. A load, a store or an atomic carries a
# strength and a reach and no ordering half: on AMDGCN the acquire and the
# release are always the cache maintenance beside the access and never the
# access itself, which is why every row below is relaxed and only the scope
# moves. That is the same shape NVIDIA has, and it is why the two sides meet.
#
# A row is a kind, an address space, the cache bits, and what the pair is
# worth. The kind matters because the three do not agree: on gfx942 a bare
# atomic reaches the agent while a bare load reaches only the wave. The space
# matters because LDS is coherent across the work-group with no bits at all
# and vector memory is not.
#
# The bits are read as the target names them. gfx6-gfx11 have glc and dlc,
# gfx942 has sc0 and sc1, and gfx12 replaced both with a two bit scope field
# that says the answer outright. A combination AMDGPUUsage never emits takes
# the widest reach the instruction has, the same way the wait rows above do.
#
# Reading a non-atomic access is the point of the exercise and the reason the
# rows are what they are. A guest binary does not say whether its compiler
# emitted an instruction for a plain load or for a monotonic atomic one,
# because on this machine those are the same word, so the row has to answer
# for both and answers with the wider.

acc load  lds   any     relaxed group   in gfx900..
acc store lds   any     relaxed group   in gfx900..
acc atom  lds   any     relaxed group   in gfx900..

# gfx6-gfx9 and gfx90a alike. A bare load reaches the work-group, since the
# workgroup row omits glc outside TgSplit; glc takes it to the system. A store
# and an atomic carry no bit at any scope, so each is a system release on its
# own. dlc does not exist on either target and the rows are unreachable; they
# take the widest reach so that no bit pattern reads as a no-op.
#                                     AMDHSA Memory Model Code Sequences GFX90A

acc load  vmem  none    relaxed group   in gfx900..gfx90a
acc load  vmem  glc     relaxed system  in gfx900..gfx90a
acc load  vmem  dlc     relaxed system  in gfx900..gfx90a
acc load  vmem  glcdlc  relaxed system  in gfx900..gfx90a
acc store vmem  any     relaxed system  in gfx900..gfx90a
acc atom  vmem  any     relaxed system  in gfx900..gfx90a

# gfx942 puts the reach in sc0 and sc1 on the access as well as on the cache
# instruction, and here the three kinds part company. A load and a store climb
# the whole ladder with the bits.
#
# An atomic does not, because sc0 on an atomic is also the bit that says
# return the old value, so the same word means an agent scope atomic that
# returns and a work-group scope one that does not. Reading it as the
# work-group would weaken every returning atomic in the binary, so both sc0
# rows take the reach the bit does not contradict: the agent with sc1 clear
# and the system with it set.
#                                     AMDHSA Memory Model Code Sequences GFX942

acc load  vmem  none    relaxed wave    in gfx942
acc load  vmem  sc0     relaxed group   in gfx942
acc load  vmem  sc1     relaxed agent   in gfx942
acc load  vmem  sc0sc1  relaxed system  in gfx942
acc store vmem  none    relaxed wave    in gfx942
acc store vmem  sc0     relaxed group   in gfx942
acc store vmem  sc1     relaxed agent   in gfx942
acc store vmem  sc0sc1  relaxed system  in gfx942
acc atom  vmem  none    relaxed agent   in gfx942
acc atom  vmem  sc0     relaxed agent   in gfx942
acc atom  vmem  sc1     relaxed system  in gfx942
acc atom  vmem  sc0sc1  relaxed system  in gfx942

# gfx10 needs both bits to leave the work-group, so glc alone stops there. dlc
# alone is emitted nowhere and takes the widest reach.
#                                     AMDHSA Memory Model Code Sequences GFX10-GFX11

acc load  vmem  none    relaxed group   in gfx1010..gfx1030
acc load  vmem  glc     relaxed group   in gfx1010..gfx1030
acc load  vmem  dlc     relaxed system  in gfx1010..gfx1030
acc load  vmem  glcdlc  relaxed system  in gfx1010..gfx1030
acc store vmem  any     relaxed system  in gfx1010..gfx1030
acc atom  vmem  any     relaxed system  in gfx1010..gfx1030

# gfx11 omits dlc from the same sequence, so on these targets glc alone is
# already the agent and the system load.
#                                     AMDHSA Memory Model Code Sequences GFX10-GFX11

acc load  vmem  none    relaxed group   in gfx1100..gfx1151
acc load  vmem  glc     relaxed system  in gfx1100..gfx1151
acc load  vmem  dlc     relaxed system  in gfx1100..gfx1151
acc load  vmem  glcdlc  relaxed system  in gfx1100..gfx1151
acc store vmem  any     relaxed system  in gfx1100..gfx1151
acc atom  vmem  any     relaxed system  in gfx1100..gfx1151

# gfx12 says it outright. The scopes table maps SCOPE_SE to the work-group,
# SCOPE_DEV to the agent and SCOPE_SYS to the system, and gives the work-group
# no scope at all in CU wavefront mode, which is why SCOPE_CU is read as the
# work-group rather than as the wave.
#                              AMDHSA Memory Model Code Sequences GFX12 - Instruction Scopes

acc load  vmem  cu      relaxed group   in gfx1200
acc load  vmem  se      relaxed group   in gfx1200
acc load  vmem  dev     relaxed agent   in gfx1200
acc load  vmem  sys     relaxed system  in gfx1200
acc store vmem  cu      relaxed group   in gfx1200
acc store vmem  se      relaxed group   in gfx1200
acc store vmem  dev     relaxed agent   in gfx1200
acc store vmem  sys     relaxed system  in gfx1200
acc atom  vmem  cu      relaxed group   in gfx1200
acc atom  vmem  se      relaxed group   in gfx1200
acc atom  vmem  dev     relaxed agent   in gfx1200
acc atom  vmem  sys     relaxed system  in gfx1200
