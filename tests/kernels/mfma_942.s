// One MFMA, the shape a gfx942 GEMM inner loop is built out of.
//
// D = A*B over a 16x16x16 f16 tile, accumulating into a zeroed f32
// accumulator, so the answer depends on every one of the sixty-four
// lanes: lane l's four results read A rows and B columns that live in
// lanes l%16, l%16+16, l%16+32 and l%16+48.
//
// A and B arrive as two dwords a lane, four f16 packed little-endian,
// which is the item order cdna3-isa 7.1.4 gives. D leaves as four
// dwords a lane.
//
// out[4l + e] = D[4*(l/16) + e][l%16]

.amdgcn_target "amdgcn-amd-amdhsa--gfx942"
.text
.globl mfma_tile
.p2align 8
.type mfma_tile,@function
mfma_tile:
	s_load_dwordx2 s[4:5], s[0:1], 0x0
	s_load_dwordx2 s[6:7], s[0:1], 0x8
	s_load_dwordx2 s[8:9], s[0:1], 0x10
	v_lshlrev_b32 v1, 3, v0
	v_mov_b32 v8, 0
	v_mov_b32 v9, 0
	v_mov_b32 v10, 0
	v_mov_b32 v11, 0
	s_waitcnt lgkmcnt(0)
	global_load_dword v2, v1, s[6:7]
	global_load_dword v3, v1, s[6:7] offset:4
	global_load_dword v4, v1, s[8:9]
	global_load_dword v5, v1, s[8:9] offset:4
	s_waitcnt vmcnt(0)
	v_mfma_f32_16x16x16_f16 v[8:11], v[2:3], v[4:5], v[8:11]
	s_nop 7
	s_nop 7
	v_lshlrev_b32 v1, 4, v0
	global_store_dword v1, v8, s[4:5]
	global_store_dword v1, v9, s[4:5] offset:4
	global_store_dword v1, v10, s[4:5] offset:8
	global_store_dword v1, v11, s[4:5] offset:12
	s_endpgm
.Lfunc_end0:
.size mfma_tile, .Lfunc_end0-mfma_tile

// The other shape a gfx942 GEMM uses, and the one whose accumulator is
// not laid out the obvious way: sixteen dwords a lane, four rows at a
// time, four rows apart between the two halves of the wave and eight
// between the groups.
//
// out[16l + e] = D[8*(e/4) + 4*(l/32) + e%4][l%32]

.globl mfma_big
.p2align 8
.type mfma_big,@function
mfma_big:
	s_load_dwordx2 s[4:5], s[0:1], 0x0
	s_load_dwordx2 s[6:7], s[0:1], 0x8
	s_load_dwordx2 s[8:9], s[0:1], 0x10
	v_lshlrev_b32 v1, 3, v0
	v_mov_b32 v16, 0
	v_mov_b32 v17, 0
	v_mov_b32 v18, 0
	v_mov_b32 v19, 0
	v_mov_b32 v20, 0
	v_mov_b32 v21, 0
	v_mov_b32 v22, 0
	v_mov_b32 v23, 0
	v_mov_b32 v24, 0
	v_mov_b32 v25, 0
	v_mov_b32 v26, 0
	v_mov_b32 v27, 0
	v_mov_b32 v28, 0
	v_mov_b32 v29, 0
	v_mov_b32 v30, 0
	v_mov_b32 v31, 0
	s_waitcnt lgkmcnt(0)
	global_load_dword v2, v1, s[6:7]
	global_load_dword v3, v1, s[6:7] offset:4
	global_load_dword v4, v1, s[8:9]
	global_load_dword v5, v1, s[8:9] offset:4
	s_waitcnt vmcnt(0)
	v_mfma_f32_32x32x8_f16 v[16:31], v[2:3], v[4:5], v[16:31]
	s_nop 7
	s_nop 7
	v_lshlrev_b32 v1, 6, v0
	global_store_dword v1, v16, s[4:5]
	global_store_dword v1, v17, s[4:5] offset:4
	global_store_dword v1, v18, s[4:5] offset:8
	global_store_dword v1, v19, s[4:5] offset:12
	global_store_dword v1, v20, s[4:5] offset:16
	global_store_dword v1, v21, s[4:5] offset:20
	global_store_dword v1, v22, s[4:5] offset:24
	global_store_dword v1, v23, s[4:5] offset:28
	global_store_dword v1, v24, s[4:5] offset:32
	global_store_dword v1, v25, s[4:5] offset:36
	global_store_dword v1, v26, s[4:5] offset:40
	global_store_dword v1, v27, s[4:5] offset:44
	global_store_dword v1, v28, s[4:5] offset:48
	global_store_dword v1, v29, s[4:5] offset:52
	global_store_dword v1, v30, s[4:5] offset:56
	global_store_dword v1, v31, s[4:5] offset:60
	s_endpgm
.Lfunc_end1:
.size mfma_big, .Lfunc_end1-mfma_big

// The same tile with half the wave switched off. cdna3-isa 7.1.2 says a
// matrix instruction forces every lane on regardless, so every lane gets
// its answer. It stores the first of its four dwords and no more.

.globl mfma_half
.p2align 8
.type mfma_half,@function
mfma_half:
	s_load_dwordx2 s[4:5], s[0:1], 0x0
	s_load_dwordx2 s[6:7], s[0:1], 0x8
	s_load_dwordx2 s[8:9], s[0:1], 0x10
	v_lshlrev_b32 v1, 3, v0
	v_mov_b32 v8, 0
	v_mov_b32 v9, 0
	v_mov_b32 v10, 0
	v_mov_b32 v11, 0
	v_mov_b32 v6, 32
	s_waitcnt lgkmcnt(0)
	global_load_dword v2, v1, s[6:7]
	global_load_dword v3, v1, s[6:7] offset:4
	global_load_dword v4, v1, s[8:9]
	global_load_dword v5, v1, s[8:9] offset:4
	s_waitcnt vmcnt(0)
	v_cmp_lt_u32 vcc, v0, v6
	s_and_saveexec_b64 s[10:11], vcc
	v_mfma_f32_16x16x16_f16 v[8:11], v[2:3], v[4:5], v[8:11]
	s_nop 7
	s_nop 7
	s_or_b64 exec, exec, s[10:11]
	v_lshlrev_b32 v1, 4, v0
	global_store_dword v1, v8, s[4:5]
	s_endpgm
.Lfunc_end2:
.size mfma_half, .Lfunc_end2-mfma_half


// The f32 shape, where K_L is one and a lane holds a single element of A
// and of B rather than a run of four. Different enough in the layout to
// be worth running and not only declaring.
//
// out[4l + e] = D[4*(l/16) + e][l%16]

.globl mfma_sgl
.p2align 8
.type mfma_sgl,@function
mfma_sgl:
	s_load_dwordx2 s[4:5], s[0:1], 0x0
	s_load_dwordx2 s[6:7], s[0:1], 0x8
	s_load_dwordx2 s[8:9], s[0:1], 0x10
	v_lshlrev_b32 v1, 2, v0
	v_mov_b32 v8, 0
	v_mov_b32 v9, 0
	v_mov_b32 v10, 0
	v_mov_b32 v11, 0
	s_waitcnt lgkmcnt(0)
	global_load_dword v2, v1, s[6:7]
	global_load_dword v3, v1, s[8:9]
	s_waitcnt vmcnt(0)
	v_mfma_f32_16x16x4_f32 v[8:11], v2, v3, v[8:11]
	s_nop 7
	s_nop 7
	v_lshlrev_b32 v1, 4, v0
	global_store_dword v1, v8, s[4:5]
	global_store_dword v1, v9, s[4:5] offset:4
	global_store_dword v1, v10, s[4:5] offset:8
	global_store_dword v1, v11, s[4:5] offset:12
	s_endpgm
.Lfunc_end3:
.size mfma_sgl, .Lfunc_end3-mfma_sgl


.rodata
.p2align 6
.amdhsa_kernel mfma_tile
	.amdhsa_user_sgpr_kernarg_segment_ptr 1
	.amdhsa_system_vgpr_workitem_id 0
	.amdhsa_next_free_vgpr 16
	.amdhsa_next_free_sgpr 16
	.amdhsa_accum_offset 16
.end_amdhsa_kernel

.p2align 6
.amdhsa_kernel mfma_big
	.amdhsa_user_sgpr_kernarg_segment_ptr 1
	.amdhsa_system_vgpr_workitem_id 0
	.amdhsa_next_free_vgpr 32
	.amdhsa_next_free_sgpr 16
	.amdhsa_accum_offset 32
.end_amdhsa_kernel

.p2align 6
.amdhsa_kernel mfma_half
	.amdhsa_user_sgpr_kernarg_segment_ptr 1
	.amdhsa_system_vgpr_workitem_id 0
	.amdhsa_next_free_vgpr 16
	.amdhsa_next_free_sgpr 16
	.amdhsa_accum_offset 16
.end_amdhsa_kernel

.p2align 6
.amdhsa_kernel mfma_sgl
	.amdhsa_user_sgpr_kernarg_segment_ptr 1
	.amdhsa_system_vgpr_workitem_id 0
	.amdhsa_next_free_vgpr 16
	.amdhsa_next_free_sgpr 16
	.amdhsa_accum_offset 16
.end_amdhsa_kernel
