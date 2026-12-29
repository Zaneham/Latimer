// late.hsaco: an AMD code object for gfx90a
    .amdgcn_target "amdgcn-amd-amdhsa--gfx90a"
    .text

    .globl late
    .p2align 8
    .type late,@function
late:
    v_mov_b32 v7, v0
    s_load_dwordx2 s[6:7], s[0:1], 0
    s_load_dwordx2 s[8:9], s[0:1], 8
    s_mov_b32 s4, 0
    v_mov_b32 v0, 0
    v_mov_b32 v4, 0
    scratch_store_dword off, v0, s4
    v_mov_b32 v3, 0
    v_mov_b32 v6, 3
    v_mov_b32 v5, 0
    v_mov_b32 v2, 1
    v_mov_b32 v1, 0
    v_mov_b32 v0, 2
    v_mul_lo_u32 v13, v4, 4
    v_mul_lo_u32 v12, v0, 4
    v_mov_b32 v4, 0
    scratch_store_dword off, v1, s4 offset:4
    v_mul_lo_u32 v11, v2, 4
    v_mul_lo_u32 v3, v3, 4
    v_mul_lo_u32 v2, v5, 4
    v_mov_b32 v10, v7
    v_mul_lo_u32 v1, v6, 4
    v_mov_b32 v9, 0
    v_mov_b32 v0, 0x9e3779b1
    scratch_store_dword off, v4, s4 offset:8
    v_mul_lo_u32 v8, v10, v0
    v_add_u32 v7, v9, v3
    v_add_u32 v6, v9, v1
    v_mov_b32 v5, 0
    v_mov_b32 v4, 1
    v_add_u32 v3, v9, v13
    v_add_u32 v2, v9, v2
    v_add_u32 v1, v9, v11
    v_add_u32 v0, v9, v12
    s_waitcnt lgkmcnt(0)
    s_mov_b32 s12, s8
    v_mov_b32 v0, v1
    v_mov_b32 v0, v2
    v_mov_b32 v0, v3
    v_add_u32 v2, v8, v4
    scratch_store_dword off, v5, s4 offset:12
    v_mov_b32 v0, v6
    v_mov_b32 v0, 0
    v_mov_b32 v0, v7
    s_mov_b32 s12, 0
.LBB0:
    s_cmp_lt_i32 s12, 3
    s_cbranch_scc1 .LBB1
    s_branch .LBB5
.LBB1:
    v_mov_b32 v0, 0x19660d
    s_cmp_eq_u32 s12, 2
    v_mul_lo_u32 v1, v2, v0
    v_mov_b32 v0, 0x3c6ef35f
    v_add_u32 v3, v1, v0
    s_cbranch_scc1 .LBB2
    s_branch .LBB3
.LBB2:
    v_mov_b32 v0, 27
    v_lshrrev_b32 v2, v0, v2
.LBB3:
    v_mov_b32 v0, 0
    v_cmp_eq_u32 v2, v0
    s_and_saveexec_b64 s[10:11], vcc
    s_cbranch_execz .LBB4
    v_mov_b32 v2, 1
.LBB4:
    s_or_b64 exec, exec, s[10:11]
    scratch_load_dword v1, off, s4
    v_mov_b32 v0, 31
    s_waitcnt vmcnt(0)
    v_mul_lo_u32 v0, v1, v0
    v_add_u32 v0, v0, v2
    scratch_store_dword off, v0, s4
    s_add_i32 s12, s12, 1
    v_mov_b32 v2, v3
    s_branch .LBB0
.LBB5:
    scratch_load_dword v3, off, s4
    v_mov_b32 v2, 0
    v_mov_b32 v0, 0
    v_mul_lo_u32 v1, v10, 4
    v_mul_lo_u32 v0, v0, 4
    v_add_u32 v1, v2, v1
    v_add_u32 v0, v9, v0
    s_waitcnt vmcnt(0)
    global_store_dword v1, v3, s[6:7]
    s_endpgm
    .section .rodata,"a",@progbits
    .p2align 6
    .amdhsa_kernel late
        .amdhsa_group_segment_fixed_size 0
        .amdhsa_private_segment_fixed_size 16
        .amdhsa_kernarg_size 16
        .amdhsa_user_sgpr_count 2
        .amdhsa_user_sgpr_private_segment_buffer 0
        .amdhsa_user_sgpr_dispatch_ptr 0
        .amdhsa_user_sgpr_queue_ptr 0
        .amdhsa_user_sgpr_kernarg_segment_ptr 1
        .amdhsa_user_sgpr_dispatch_id 0
        .amdhsa_user_sgpr_flat_scratch_init 0
        .amdhsa_user_sgpr_private_segment_size 0
        .amdhsa_user_sgpr_kernarg_preload_length 0
        .amdhsa_user_sgpr_kernarg_preload_offset 0
        .amdhsa_uses_dynamic_stack 0
        .amdhsa_system_sgpr_private_segment_wavefront_offset 1
        .amdhsa_system_sgpr_workgroup_id_x 1
        .amdhsa_system_sgpr_workgroup_id_y 0
        .amdhsa_system_sgpr_workgroup_id_z 0
        .amdhsa_system_sgpr_workgroup_info 0
        .amdhsa_system_vgpr_workitem_id 0
        .amdhsa_next_free_vgpr 14
        .amdhsa_next_free_sgpr 13
        .amdhsa_accum_offset 16
        .amdhsa_reserve_vcc 1
        .amdhsa_reserve_flat_scratch 1
        .amdhsa_reserve_xnack_mask 1
        .amdhsa_float_round_mode_32 0
        .amdhsa_float_round_mode_16_64 0
        .amdhsa_float_denorm_mode_32 3
        .amdhsa_float_denorm_mode_16_64 3
        .amdhsa_dx10_clamp 1
        .amdhsa_ieee_mode 1
        .amdhsa_fp16_overflow 0
        .amdhsa_tg_split 0
        .amdhsa_exception_fp_ieee_invalid_op 0
        .amdhsa_exception_fp_denorm_src 0
        .amdhsa_exception_fp_ieee_div_zero 0
        .amdhsa_exception_fp_ieee_overflow 0
        .amdhsa_exception_fp_ieee_underflow 0
        .amdhsa_exception_fp_ieee_inexact 0
        .amdhsa_exception_int_div_zero 0
    .end_amdhsa_kernel
    .k_args late
        .k_arg offset:0 size:8 kind:global_buffer space:global
        .k_arg offset:8 size:4 kind:by_value
    .k_end
    .text
