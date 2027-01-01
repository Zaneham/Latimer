// EXEC written every way gfx9 has, and addresses made from the PC.
//
// Every kernel runs one wave of sixty-four. It reads the word in[lane],
// makes a mask A in s[8:9] from bit 0 and a mask B in s[10:11] from bit 1,
// and writes out[lane]. The x kernels start from EXEC = A, run the one
// instruction they are named for with B as its scalar source, and mark the
// lanes that are on afterwards in bit 0 and the saved mask in bit 1. The
// y kernels name EXEC and the two masks directly and save nothing. The
// wait states are not here because nothing assembles this for a card.

.amdgcn_target "amdgcn-amd-amdhsa--gfx942"

.macro HEAD name
	.globl \name
	.p2align 8
	.type \name,@function
\name:
	s_load_dwordx2 s[4:5], s[0:1], 0x0
	s_load_dwordx2 s[6:7], s[0:1], 0x8
	v_lshlrev_b32 v1, 2, v0
	s_waitcnt lgkmcnt(0)
	global_load_dword v2, v1, s[4:5]
	s_waitcnt vmcnt(0)
	v_and_b32 v3, 1, v2
	v_cmp_ne_u32_e64 s[8:9], 0, v3
	v_and_b32 v3, 2, v2
	v_cmp_ne_u32_e64 s[10:11], 0, v3
	v_mov_b32 v5, 0
.endm

.macro TAIL name
	s_mov_b64 exec, -1
	global_store_dword v1, v5, s[6:7]
	s_endpgm
.Lend_\name:
	.size \name, .Lend_\name-\name
	.pushsection .rodata
	.p2align 6
	.amdhsa_kernel \name
		.amdhsa_user_sgpr_kernarg_segment_ptr 1
		.amdhsa_enable_private_segment 1
		.amdhsa_private_segment_fixed_size 16
		.amdhsa_system_vgpr_workitem_id 0
		.amdhsa_next_free_vgpr 16
		.amdhsa_next_free_sgpr 32
		.amdhsa_accum_offset 16
	.end_amdhsa_kernel
	.popsection
.endm

.macro SAVE name, op
	HEAD \name
	s_mov_b64 exec, s[8:9]
	\op s[12:13], s[10:11]
	v_mov_b32 v5, 1
	s_mov_b64 exec, -1
	v_cndmask_b32_e64 v6, 0, 2, s[12:13]
	v_or_b32 v5, v5, v6
	TAIL \name
.endm

.macro BOTH name, op, s0, s1
	HEAD \name
	s_mov_b64 exec, s[8:9]
	\op exec, \s0, \s1
	v_mov_b32 v5, 1
	TAIL \name
.endm

.text
	SAVE x_and,    s_and_saveexec_b64
	SAVE x_or,     s_or_saveexec_b64
	SAVE x_xor,    s_xor_saveexec_b64
	SAVE x_andn2,  s_andn2_saveexec_b64
	SAVE x_orn2,   s_orn2_saveexec_b64
	SAVE x_nand,   s_nand_saveexec_b64
	SAVE x_nor,    s_nor_saveexec_b64
	SAVE x_xnor,   s_xnor_saveexec_b64
	SAVE x_andn1,  s_andn1_saveexec_b64
	SAVE x_orn1,   s_orn1_saveexec_b64
	SAVE x_wr1,    s_andn1_wrexec_b64
	SAVE x_wr2,    s_andn2_wrexec_b64
	BOTH y_and,    s_and_b64,   exec,    s[10:11]
	BOTH y_or,     s_or_b64,    exec,    s[10:11]
	BOTH y_xor,    s_xor_b64,   exec,    s[10:11]
	BOTH y_andn2,  s_andn2_b64, exec,    s[10:11]
	BOTH y_orn2,   s_orn2_b64,  exec,    s[10:11]
	BOTH y_nand,   s_nand_b64,  exec,    s[10:11]
	BOTH y_nor,    s_nor_b64,   exec,    s[10:11]
	BOTH y_xnor,   s_xnor_b64,  exec,    s[10:11]
	BOTH y_rev,    s_andn2_b64, s[10:11], exec
	BOTH y_imm,    s_and_b64,   exec,    0x3c

// A mask turned over by an exclusive or is still a mask, and so is one
// turned over by s_not.
	HEAD m_inv
	s_xor_b64 s[12:13], s[8:9], -1
	s_not_b64 s[14:15], s[10:11]
	v_cndmask_b32_e64 v5, 0, 1, s[12:13]
	v_cndmask_b32_e64 v6, 0, 2, s[14:15]
	v_or_b32 v5, v5, v6
	TAIL m_inv

// A compare inside a narrowed wave writes noughts for the lanes that are
// off, whatever the mask held before.
	HEAD m_cmp
	s_mov_b64 s[12:13], -1
	s_mov_b64 exec, s[8:9]
	v_cmp_ne_u32_e64 s[12:13], 0, v3
	s_mov_b64 exec, -1
	v_cndmask_b32_e64 v5, 0, 1, s[12:13]
	TAIL m_cmp

// v5 counts to bits 7:2 of the input, one lane leaving at a time. The lanes
// still to come round are kept in s[12:13] and not on any stack.
	HEAD m_loop
	v_bfe_u32 v4, v2, 2, 6
	s_mov_b64 exec, s[8:9]
	s_mov_b64 s[12:13], 0
.Lloop:
	s_mov_b64 s[12:13], 0
	v_cmp_lt_u32_e32 vcc, v5, v4
	s_and_b64 vcc, exec, vcc
	s_mov_b64 exec, vcc
	s_cbranch_execz .Lout
	v_add_u32 v5, 1, v5
	s_or_b64 s[12:13], s[12:13], exec
	s_mov_b64 exec, s[12:13]
	s_cbranch_execnz .Lloop
.Lout:
	TAIL m_loop

// The first lane on is not lane 0 here, and a scalar add runs whether any
// lane is on or not.
	HEAD m_first
	s_mov_b32 s16, 5
	s_mov_b64 exec, s[8:9]
	v_readfirstlane_b32 s16, v2
	s_mov_b64 exec, 0
	s_add_u32 s16, s16, 1
	s_mov_b64 exec, -1
	v_mov_b32 v5, s16
	TAIL m_first

// Each way v_mbcnt can be given its mask.
	HEAD m_count
	v_cmp_ne_u32_e32 vcc, 0, v3
	s_mov_b64 exec, s[8:9]
	v_mbcnt_lo_u32_b32 v5, vcc_lo, 0
	v_mbcnt_hi_u32_b32 v5, vcc_hi, v5
	s_mov_b64 exec, -1
	v_mbcnt_lo_u32_b32 v6, -1, 0
	v_mbcnt_hi_u32_b32 v6, -1, v6
	v_lshlrev_b32 v6, 8, v6
	v_or_b32 v5, v5, v6
	v_mbcnt_lo_u32_b32 v6, v2, 0
	v_mbcnt_hi_u32_b32 v6, v2, v6
	v_lshlrev_b32 v6, 16, v6
	v_or_b32 v5, v5, v6
	TAIL m_count

// Scratch with no register in its address, and with one.
	HEAD m_scr
	scratch_store_dword off, v2, off
	scratch_store_dword off, v0, off offset:4
	v_mov_b32 v6, 4
	scratch_load_dword v5, off, off
	scratch_load_dword v7, v6, off
	s_waitcnt vmcnt(0)
	v_add_u32 v5, v5, v7
	TAIL m_scr

// Two calls to one function, which calls another, and a table read by an
// address made from the PC.
	HEAD p_call
	s_mov_b64 exec, s[8:9]
	s_getpc_b64 s[20:21]
.Lpc0:
	s_add_u32 s20, s20, .Lfn-.Lpc0
	s_addc_u32 s21, s21, 0
	s_swappc_b64 s[20:21], s[20:21]
	s_getpc_b64 s[20:21]
.Lpc1:
	s_add_u32 s20, s20, .Lfn-.Lpc1
	s_addc_u32 s21, s21, 0
	s_swappc_b64 s[20:21], s[20:21]
	s_getpc_b64 s[24:25]
.Lpc2:
	s_add_u32 s24, s24, tab-.Lpc2
	s_addc_u32 s25, s25, -1
	v_and_b32 v6, 7, v2
	v_lshlrev_b32 v6, 2, v6
	global_load_dword v7, v6, s[24:25]
	s_waitcnt vmcnt(0)
	v_add_u32 v5, v5, v7
	TAIL p_call

	.p2align 8
.Lfn:
	v_cmp_eq_u32_e32 vcc, 0, v3
	s_and_saveexec_b64 s[26:27], vcc
	s_cbranch_execz .Lskip
	v_add_u32 v5, 0x100, v5
.Lskip:
	s_mov_b64 exec, s[26:27]
	s_getpc_b64 s[22:23]
.Lpc3:
	s_add_u32 s22, s22, .Lleaf-.Lpc3
	s_addc_u32 s23, s23, 0
	s_swappc_b64 s[22:23], s[22:23]
	s_setpc_b64 s[20:21]
.Lleaf:
	v_add_u32 v5, 0x10000, v5
	s_setpc_b64 s[22:23]

.section .rodata
	.p2align 6
tab:
	.long 3, 1, 4, 1, 5, 9, 2, 6
