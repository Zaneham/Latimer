# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN VOP3A: vector ALU, three sources with modifiers.

isa     gcn
format  vop3
width   64
match   31:26 = 0b110100         in gfx900..gfx942
match   31:26 = 0b110101         in gfx1010..
source  llvm-mc

field   neg     63:61
field   omod    60:59
field   src2    58:50
field   src1    49:41
field   src0    40:32
field   op      25:16
field   clamp   15
field   opsel   14:11
field   abs     10:8
field   vdst    7:0

insn v_cmp_class_f32_e64    op=0x010               in gfx900..gfx942
insn v_cmpx_class_f32_e64   op=0x011               in gfx900..gfx942
insn v_cmp_class_f64_e64    op=0x012               in gfx900..gfx942
insn v_cmpx_class_f64_e64   op=0x013               in gfx900..gfx942
insn v_cmp_class_f16_e64    op=0x014               in gfx900..gfx942
insn v_cmpx_class_f16_e64   op=0x015               in gfx900..gfx942
insn v_cmp_f_f16_e64        op=0x020               in gfx900..gfx942
insn v_cmp_lt_f16_e64       op=0x021               in gfx900..gfx942
insn v_cmp_eq_f16_e64       op=0x022               in gfx900..gfx942
insn v_cmp_le_f16_e64       op=0x023               in gfx900..gfx942
insn v_cmp_gt_f16_e64       op=0x024               in gfx900..gfx942
insn v_cmp_lg_f16_e64       op=0x025               in gfx900..gfx942
insn v_cmp_ge_f16_e64       op=0x026               in gfx900..gfx942
insn v_cmp_o_f16_e64        op=0x027               in gfx900..gfx942
insn v_cmp_u_f16_e64        op=0x028               in gfx900..gfx942
insn v_cmp_nge_f16_e64      op=0x029               in gfx900..gfx942
insn v_cmp_nlg_f16_e64      op=0x02A               in gfx900..gfx942
insn v_cmp_ngt_f16_e64      op=0x02B               in gfx900..gfx942
insn v_cmp_nle_f16_e64      op=0x02C               in gfx900..gfx942
insn v_cmp_neq_f16_e64      op=0x02D               in gfx900..gfx942
insn v_cmp_nlt_f16_e64      op=0x02E               in gfx900..gfx942
insn v_cmp_tru_f16_e64      op=0x02F               in gfx900..gfx942
insn v_cmpx_f_f16_e64       op=0x030               in gfx900..gfx942
insn v_cmpx_lt_f16_e64      op=0x031               in gfx900..gfx942
insn v_cmpx_eq_f16_e64      op=0x032               in gfx900..gfx942
insn v_cmpx_le_f16_e64      op=0x033               in gfx900..gfx942
insn v_cmpx_gt_f16_e64      op=0x034               in gfx900..gfx942
insn v_cmpx_lg_f16_e64      op=0x035               in gfx900..gfx942
insn v_cmpx_ge_f16_e64      op=0x036               in gfx900..gfx942
insn v_cmpx_o_f16_e64       op=0x037               in gfx900..gfx942
insn v_cmpx_u_f16_e64       op=0x038               in gfx900..gfx942
insn v_cmpx_nge_f16_e64     op=0x039               in gfx900..gfx942
insn v_cmpx_nlg_f16_e64     op=0x03A               in gfx900..gfx942
insn v_cmpx_ngt_f16_e64     op=0x03B               in gfx900..gfx942
insn v_cmpx_nle_f16_e64     op=0x03C               in gfx900..gfx942
insn v_cmpx_neq_f16_e64     op=0x03D               in gfx900..gfx942
insn v_cmpx_nlt_f16_e64     op=0x03E               in gfx900..gfx942
insn v_cmpx_tru_f16_e64     op=0x03F               in gfx900..gfx942
insn v_cmp_f_f32_e64        op=0x040               in gfx900..gfx942
insn v_cmp_lt_f32_e64       op=0x041               in gfx900..gfx942
insn v_cmp_eq_f32_e64       op=0x042               in gfx900..gfx942
insn v_cmp_le_f32_e64       op=0x043               in gfx900..gfx942
insn v_cmp_gt_f32_e64       op=0x044               in gfx900..gfx942
insn v_cmp_lg_f32_e64       op=0x045               in gfx900..gfx942
insn v_cmp_ge_f32_e64       op=0x046               in gfx900..gfx942
insn v_cmp_o_f32_e64        op=0x047               in gfx900..gfx942
insn v_cmp_u_f32_e64        op=0x048               in gfx900..gfx942
insn v_cmp_nge_f32_e64      op=0x049               in gfx900..gfx942
insn v_cmp_nlg_f32_e64      op=0x04A               in gfx900..gfx942
insn v_cmp_ngt_f32_e64      op=0x04B               in gfx900..gfx942
insn v_cmp_nle_f32_e64      op=0x04C               in gfx900..gfx942
insn v_cmp_neq_f32_e64      op=0x04D               in gfx900..gfx942
insn v_cmp_nlt_f32_e64      op=0x04E               in gfx900..gfx942
insn v_cmp_tru_f32_e64      op=0x04F               in gfx900..gfx942
insn v_cmpx_f_f32_e64       op=0x050               in gfx900..gfx942
insn v_cmpx_lt_f32_e64      op=0x051               in gfx900..gfx942
insn v_cmpx_eq_f32_e64      op=0x052               in gfx900..gfx942
insn v_cmpx_le_f32_e64      op=0x053               in gfx900..gfx942
insn v_cmpx_gt_f32_e64      op=0x054               in gfx900..gfx942
insn v_cmpx_lg_f32_e64      op=0x055               in gfx900..gfx942
insn v_cmpx_ge_f32_e64      op=0x056               in gfx900..gfx942
insn v_cmpx_o_f32_e64       op=0x057               in gfx900..gfx942
insn v_cmpx_u_f32_e64       op=0x058               in gfx900..gfx942
insn v_cmpx_nge_f32_e64     op=0x059               in gfx900..gfx942
insn v_cmpx_nlg_f32_e64     op=0x05A               in gfx900..gfx942
insn v_cmpx_ngt_f32_e64     op=0x05B               in gfx900..gfx942
insn v_cmpx_nle_f32_e64     op=0x05C               in gfx900..gfx942
insn v_cmpx_neq_f32_e64     op=0x05D               in gfx900..gfx942
insn v_cmpx_nlt_f32_e64     op=0x05E               in gfx900..gfx942
insn v_cmpx_tru_f32_e64     op=0x05F               in gfx900..gfx942
insn v_cmp_f_f64_e64        op=0x060               in gfx900..gfx942
insn v_cmp_lt_f64_e64       op=0x061               in gfx900..gfx942
insn v_cmp_eq_f64_e64       op=0x062               in gfx900..gfx942
insn v_cmp_le_f64_e64       op=0x063               in gfx900..gfx942
insn v_cmp_gt_f64_e64       op=0x064               in gfx900..gfx942
insn v_cmp_lg_f64_e64       op=0x065               in gfx900..gfx942
insn v_cmp_ge_f64_e64       op=0x066               in gfx900..gfx942
insn v_cmp_o_f64_e64        op=0x067               in gfx900..gfx942
insn v_cmp_u_f64_e64        op=0x068               in gfx900..gfx942
insn v_cmp_nge_f64_e64      op=0x069               in gfx900..gfx942
insn v_cmp_nlg_f64_e64      op=0x06A               in gfx900..gfx942
insn v_cmp_ngt_f64_e64      op=0x06B               in gfx900..gfx942
insn v_cmp_nle_f64_e64      op=0x06C               in gfx900..gfx942
insn v_cmp_neq_f64_e64      op=0x06D               in gfx900..gfx942
insn v_cmp_nlt_f64_e64      op=0x06E               in gfx900..gfx942
insn v_cmp_tru_f64_e64      op=0x06F               in gfx900..gfx942
insn v_cmpx_f_f64_e64       op=0x070               in gfx900..gfx942
insn v_cmpx_lt_f64_e64      op=0x071               in gfx900..gfx942
insn v_cmpx_eq_f64_e64      op=0x072               in gfx900..gfx942
insn v_cmpx_le_f64_e64      op=0x073               in gfx900..gfx942
insn v_cmpx_gt_f64_e64      op=0x074               in gfx900..gfx942
insn v_cmpx_lg_f64_e64      op=0x075               in gfx900..gfx942
insn v_cmpx_ge_f64_e64      op=0x076               in gfx900..gfx942
insn v_cmpx_o_f64_e64       op=0x077               in gfx900..gfx942
insn v_cmpx_u_f64_e64       op=0x078               in gfx900..gfx942
insn v_cmpx_nge_f64_e64     op=0x079               in gfx900..gfx942
insn v_cmpx_nlg_f64_e64     op=0x07A               in gfx900..gfx942
insn v_cmpx_ngt_f64_e64     op=0x07B               in gfx900..gfx942
insn v_cmpx_nle_f64_e64     op=0x07C               in gfx900..gfx942
insn v_cmpx_neq_f64_e64     op=0x07D               in gfx900..gfx942
insn v_cmpx_nlt_f64_e64     op=0x07E               in gfx900..gfx942
insn v_cmpx_tru_f64_e64     op=0x07F               in gfx900..gfx942
insn v_cmp_f_i16_e64        op=0x0A0               in gfx900..gfx942
insn v_cmp_lt_i16_e64       op=0x0A1               in gfx900..gfx942
insn v_cmp_eq_i16_e64       op=0x0A2               in gfx900..gfx942
insn v_cmp_le_i16_e64       op=0x0A3               in gfx900..gfx942
insn v_cmp_gt_i16_e64       op=0x0A4               in gfx900..gfx942
insn v_cmp_ne_i16_e64       op=0x0A5               in gfx900..gfx942
insn v_cmp_ge_i16_e64       op=0x0A6               in gfx900..gfx942
insn v_cmp_t_i16_e64        op=0x0A7               in gfx900..gfx942
insn v_cmp_f_u16_e64        op=0x0A8               in gfx900..gfx942
insn v_cmp_lt_u16_e64       op=0x0A9               in gfx900..gfx1030
insn v_cmp_eq_u16_e64       op=0x0AA               in gfx900..gfx1030
insn v_cmp_le_u16_e64       op=0x0AB               in gfx900..gfx1030
insn v_cmp_gt_u16_e64       op=0x0AC               in gfx900..gfx1030
insn v_cmp_ne_u16_e64       op=0x0AD               in gfx900..gfx1030
insn v_cmp_ge_u16_e64       op=0x0AE               in gfx900..gfx1030
insn v_cmp_t_u16_e64        op=0x0AF               in gfx900..gfx942
insn v_cmpx_f_i16_e64       op=0x0B0               in gfx900..gfx942
insn v_cmpx_lt_i16_e64      op=0x0B1               in gfx900..gfx942
insn v_cmpx_eq_i16_e64      op=0x0B2               in gfx900..gfx942
insn v_cmpx_le_i16_e64      op=0x0B3               in gfx900..gfx942
insn v_cmpx_gt_i16_e64      op=0x0B4               in gfx900..gfx942
insn v_cmpx_ne_i16_e64      op=0x0B5               in gfx900..gfx942
insn v_cmpx_ge_i16_e64      op=0x0B6               in gfx900..gfx942
insn v_cmpx_t_i16_e64       op=0x0B7               in gfx900..gfx942
insn v_cmpx_f_u16_e64       op=0x0B8               in gfx900..gfx942
insn v_cmpx_lt_u16_e64      op=0x0B9               in gfx900..gfx942
insn v_cmpx_eq_u16_e64      op=0x0BA               in gfx900..gfx942
insn v_cmpx_le_u16_e64      op=0x0BB               in gfx900..gfx942
insn v_cmpx_gt_u16_e64      op=0x0BC               in gfx900..gfx942
insn v_cmpx_ne_u16_e64      op=0x0BD               in gfx900..gfx942
insn v_cmpx_ge_u16_e64      op=0x0BE               in gfx900..gfx942
insn v_cmpx_t_u16_e64       op=0x0BF               in gfx900..gfx942
insn v_cmp_f_i32_e64        op=0x0C0               in gfx900..gfx942
insn v_cmp_lt_i32_e64       op=0x0C1               in gfx900..gfx942
insn v_cmp_eq_i32_e64       op=0x0C2               in gfx900..gfx942
insn v_cmp_le_i32_e64       op=0x0C3               in gfx900..gfx942
insn v_cmp_gt_i32_e64       op=0x0C4               in gfx900..gfx942
insn v_cmp_ne_i32_e64       op=0x0C5               in gfx900..gfx942
insn v_cmp_ge_i32_e64       op=0x0C6               in gfx900..gfx942
insn v_cmp_t_i32_e64        op=0x0C7               in gfx900..gfx942
insn v_cmp_f_u32_e64        op=0x0C8               in gfx900..gfx942
insn v_cmp_lt_u32_e64       op=0x0C9               in gfx900..gfx942
insn v_cmp_eq_u32_e64       op=0x0CA               in gfx900..gfx942
insn v_cmp_le_u32_e64       op=0x0CB               in gfx900..gfx942
insn v_cmp_gt_u32_e64       op=0x0CC               in gfx900..gfx942
insn v_cmp_ne_u32_e64       op=0x0CD               in gfx900..gfx942
insn v_cmp_ge_u32_e64       op=0x0CE               in gfx900..gfx942
insn v_cmp_t_u32_e64        op=0x0CF               in gfx900..gfx942
insn v_cmpx_f_i32_e64       op=0x0D0               in gfx900..gfx942
insn v_cmpx_lt_i32_e64      op=0x0D1               in gfx900..gfx942
insn v_cmpx_eq_i32_e64      op=0x0D2               in gfx900..gfx942
insn v_cmpx_le_i32_e64      op=0x0D3               in gfx900..gfx942
insn v_cmpx_gt_i32_e64      op=0x0D4               in gfx900..gfx942
insn v_cmpx_ne_i32_e64      op=0x0D5               in gfx900..gfx942
insn v_cmpx_ge_i32_e64      op=0x0D6               in gfx900..gfx942
insn v_cmpx_t_i32_e64       op=0x0D7               in gfx900..gfx942
insn v_cmpx_f_u32_e64       op=0x0D8               in gfx900..gfx942
insn v_cmpx_lt_u32_e64      op=0x0D9               in gfx900..gfx942
insn v_cmpx_eq_u32_e64      op=0x0DA               in gfx900..gfx942
insn v_cmpx_le_u32_e64      op=0x0DB               in gfx900..gfx942
insn v_cmpx_gt_u32_e64      op=0x0DC               in gfx900..gfx942
insn v_cmpx_ne_u32_e64      op=0x0DD               in gfx900..gfx942
insn v_cmpx_ge_u32_e64      op=0x0DE               in gfx900..gfx942
insn v_cmpx_t_u32_e64       op=0x0DF               in gfx900..gfx942
insn v_cmp_f_i64_e64        op=0x0E0               in gfx900..gfx942
insn v_cmp_lt_i64_e64       op=0x0E1               in gfx900..gfx942
insn v_cmp_eq_i64_e64       op=0x0E2               in gfx900..gfx942
insn v_cmp_le_i64_e64       op=0x0E3               in gfx900..gfx942
insn v_cmp_gt_i64_e64       op=0x0E4               in gfx900..gfx942
insn v_cmp_ne_i64_e64       op=0x0E5               in gfx900..gfx942
insn v_cmp_ge_i64_e64       op=0x0E6               in gfx900..gfx942
insn v_cmp_t_i64_e64        op=0x0E7               in gfx900..gfx942
insn v_cmp_f_u64_e64        op=0x0E8               in gfx900..gfx942
insn v_cmp_lt_u64_e64       op=0x0E9               in gfx900..gfx942
insn v_cmp_eq_u64_e64       op=0x0EA               in gfx900..gfx942
insn v_cmp_le_u64_e64       op=0x0EB               in gfx900..gfx942
insn v_cmp_gt_u64_e64       op=0x0EC               in gfx900..gfx942
insn v_cmp_ne_u64_e64       op=0x0ED               in gfx900..gfx942
insn v_cmp_ge_u64_e64       op=0x0EE               in gfx900..gfx942
insn v_cmp_t_u64_e64        op=0x0EF               in gfx900..gfx942
insn v_cmpx_f_i64_e64       op=0x0F0               in gfx900..gfx942
insn v_cmpx_lt_i64_e64      op=0x0F1               in gfx900..gfx942
insn v_cmpx_eq_i64_e64      op=0x0F2               in gfx900..gfx942
insn v_cmpx_le_i64_e64      op=0x0F3               in gfx900..gfx942
insn v_cmpx_gt_i64_e64      op=0x0F4               in gfx900..gfx942
insn v_cmpx_ne_i64_e64      op=0x0F5               in gfx900..gfx942
insn v_cmpx_ge_i64_e64      op=0x0F6               in gfx900..gfx942
insn v_cmpx_t_i64_e64       op=0x0F7               in gfx900..gfx942
insn v_cmpx_f_u64_e64       op=0x0F8               in gfx900..gfx942
insn v_cmpx_lt_u64_e64      op=0x0F9               in gfx900..gfx942
insn v_cmpx_eq_u64_e64      op=0x0FA               in gfx900..gfx942
insn v_cmpx_le_u64_e64      op=0x0FB               in gfx900..gfx942
insn v_cmpx_gt_u64_e64      op=0x0FC               in gfx900..gfx942
insn v_cmpx_ne_u64_e64      op=0x0FD               in gfx900..gfx942
insn v_cmpx_ge_u64_e64      op=0x0FE               in gfx900..gfx942
insn v_cmpx_t_u64_e64       op=0x0FF               in gfx900..gfx942
insn v_cndmask_b32_e64      op=0x100               in gfx900..gfx942
insn v_add_f32_e64          op=0x101               in gfx900..gfx942
insn v_sub_f32_e64          op=0x102               in gfx900..gfx942
insn v_subrev_f32_e64       op=0x103               in gfx900..gfx942
insn v_mul_legacy_f32_e64   op=0x104               in gfx900
insn v_mul_f32_e64          op=0x105               in gfx900..gfx942
insn v_mul_i32_i24_e64      op=0x106               in gfx900..gfx942
insn v_mul_hi_i32_i24_e64   op=0x107               in gfx900..gfx942
insn v_mul_u32_u24_e64      op=0x108               in gfx900..gfx942
insn v_mul_hi_u32_u24_e64   op=0x109               in gfx900..gfx942
insn v_min_f32_e64          op=0x10A               in gfx900..gfx942
insn v_max_f32_e64          op=0x10B               in gfx900..gfx942
insn v_min_i32_e64          op=0x10C               in gfx900..gfx942
insn v_max_i32_e64          op=0x10D               in gfx900..gfx942
insn v_min_u32_e64          op=0x10E               in gfx900..gfx942
insn v_max_u32_e64          op=0x10F               in gfx900..gfx942
insn v_lshrrev_b32_e64      op=0x110               in gfx900..gfx942
insn v_ashrrev_i32_e64      op=0x111               in gfx900..gfx942
insn v_lshlrev_b32_e64      op=0x112               in gfx900..gfx942
insn v_and_b32_e64          op=0x113               in gfx900..gfx942
insn v_or_b32_e64           op=0x114               in gfx900..gfx942
insn v_xor_b32_e64          op=0x115               in gfx900..gfx942
insn v_mac_f32_e64          op=0x116               in gfx900..gfx90a
insn v_add_f16_e64          op=0x11F               in gfx900..gfx942
insn v_sub_f16_e64          op=0x120               in gfx900..gfx942
insn v_subrev_f16_e64       op=0x121               in gfx900..gfx942
insn v_mul_f16_e64          op=0x122               in gfx900..gfx942
insn v_mac_f16_e64          op=0x123               in gfx900..gfx942
insn v_add_u16_e64          op=0x126               in gfx900..gfx942
insn v_sub_u16_e64          op=0x127               in gfx900..gfx942
insn v_subrev_u16_e64       op=0x128               in gfx900..gfx942
insn v_mul_lo_u16_e64       op=0x129               in gfx900..gfx942
insn v_lshlrev_b16_e64      op=0x12A               in gfx900..gfx942
insn v_lshrrev_b16_e64      op=0x12B               in gfx900..gfx942
insn v_ashrrev_i16_e64      op=0x12C               in gfx900..gfx942
insn v_max_f16_e64          op=0x12D               in gfx900..gfx942
insn v_min_f16_e64          op=0x12E               in gfx900..gfx942
insn v_max_u16_e64          op=0x12F               in gfx900..gfx942
insn v_max_i16_e64          op=0x130               in gfx900..gfx942
insn v_min_u16_e64          op=0x131               in gfx900..gfx942
insn v_min_i16_e64          op=0x132               in gfx900..gfx942
insn v_ldexp_f16_e64        op=0x133               in gfx900..gfx942
insn v_add_u32_e64          op=0x134               in gfx900..gfx942
insn v_sub_u32_e64          op=0x135               in gfx900..gfx942
insn v_subrev_u32_e64       op=0x136               in gfx900..gfx942
insn v_nop                  op=0x140               in gfx900..gfx942
insn v_mov_b32_e64          op=0x141               in gfx900..gfx942
insn v_cvt_i32_f64_e64      op=0x143               in gfx900..gfx942
insn v_cvt_f64_i32_e64      op=0x144               in gfx900..gfx942
insn v_cvt_f32_i32_e64      op=0x145               in gfx900..gfx942
insn v_cvt_f32_u32_e64      op=0x146               in gfx900..gfx942
insn v_cvt_u32_f32_e64      op=0x147               in gfx900..gfx942
insn v_cvt_i32_f32_e64      op=0x148               in gfx900..gfx942
insn v_cvt_f16_f32_e64      op=0x14A               in gfx900..gfx942
insn v_cvt_f32_f16_e64      op=0x14B               in gfx900..gfx942
insn v_cvt_rpi_i32_f32_e64  op=0x14C               in gfx900..gfx942
insn v_cvt_flr_i32_f32_e64  op=0x14D               in gfx900..gfx942
insn v_cvt_off_f32_i4_e64   op=0x14E               in gfx900..gfx942
insn v_cvt_f32_f64_e64      op=0x14F               in gfx900..gfx942
insn v_cvt_f64_f32_e64      op=0x150               in gfx900..gfx942
insn v_cvt_f32_ubyte0_e64   op=0x151               in gfx900..gfx942
insn v_cvt_f32_ubyte1_e64   op=0x152               in gfx900..gfx942
insn v_cvt_f32_ubyte2_e64   op=0x153               in gfx900..gfx942
insn v_cvt_f32_ubyte3_e64   op=0x154               in gfx900..gfx942
insn v_cvt_u32_f64_e64      op=0x155               in gfx900..gfx942
insn v_cvt_f64_u32_e64      op=0x156               in gfx900..gfx942
insn v_trunc_f64_e64        op=0x157               in gfx900..gfx942
insn v_ceil_f64_e64         op=0x158               in gfx900..gfx942
insn v_rndne_f64_e64        op=0x159               in gfx900..gfx942
insn v_floor_f64_e64        op=0x15A               in gfx900..gfx942
insn v_fract_f32_e64        op=0x15B               in gfx900..gfx942
insn v_trunc_f32_e64        op=0x15C               in gfx900..gfx942
insn v_ceil_f32_e64         op=0x15D               in gfx900..gfx942
insn v_rndne_f32_e64        op=0x15E               in gfx900..gfx942
insn v_floor_f32_e64        op=0x15F               in gfx900..gfx942
insn v_exp_f32_e64          op=0x160               in gfx900..gfx942
insn v_log_f32_e64          op=0x161               in gfx900..gfx942
insn v_rcp_f32_e64          op=0x162               in gfx900..gfx942
insn v_rcp_iflag_f32_e64    op=0x163               in gfx900..gfx942
insn v_rsq_f32_e64          op=0x164               in gfx900..gfx942
insn v_rcp_f64_e64          op=0x165               in gfx900..gfx942
insn v_rsq_f64_e64          op=0x166               in gfx900..gfx942
insn v_sqrt_f32_e64         op=0x167               in gfx900..gfx942
insn v_sqrt_f64_e64         op=0x168               in gfx900..gfx942
insn v_sin_f32_e64          op=0x169               in gfx900..gfx942
insn v_cos_f32_e64          op=0x16A               in gfx900..gfx942
insn v_not_b32_e64          op=0x16B               in gfx900..gfx942
insn v_bfrev_b32_e64        op=0x16C               in gfx900..gfx942
insn v_ffbh_u32_e64         op=0x16D               in gfx900..gfx942
insn v_ffbl_b32_e64         op=0x16E               in gfx900..gfx942
insn v_ffbh_i32_e64         op=0x16F               in gfx900..gfx942
insn v_frexp_exp_i32_f64_e64 op=0x170               in gfx900..gfx942
insn v_frexp_mant_f64_e64   op=0x171               in gfx900..gfx942
insn v_fract_f64_e64        op=0x172               in gfx900..gfx942
insn v_frexp_exp_i32_f32_e64 op=0x173               in gfx900..gfx942
insn v_frexp_mant_f32_e64   op=0x174               in gfx900..gfx942
insn v_clrexcp              op=0x175               in gfx900..gfx942
insn v_screen_partition_4se_b32_e64 op=0x177               in gfx900..gfx942
insn v_cvt_f16_u16_e64      op=0x179               in gfx900..gfx942
insn v_cvt_f16_i16_e64      op=0x17A               in gfx900..gfx942
insn v_cvt_u16_f16_e64      op=0x17B               in gfx900..gfx942
insn v_cvt_i16_f16_e64      op=0x17C               in gfx900..gfx942
insn v_rcp_f16_e64          op=0x17D               in gfx900..gfx942
insn v_sqrt_f16_e64         op=0x17E               in gfx900..gfx942
insn v_rsq_f16_e64          op=0x17F               in gfx900..gfx942
insn v_log_f16_e64          op=0x180               in gfx900..gfx942
insn v_exp_f16_e64          op=0x181               in gfx900..gfx942
insn v_frexp_mant_f16_e64   op=0x182               in gfx900..gfx942
insn v_frexp_exp_i16_f16_e64 op=0x183               in gfx900..gfx942
insn v_floor_f16_e64        op=0x184               in gfx900..gfx942
insn v_ceil_f16_e64         op=0x185               in gfx900..gfx942
insn v_trunc_f16_e64        op=0x186               in gfx900..gfx942
insn v_rndne_f16_e64        op=0x187               in gfx900..gfx942
insn v_fract_f16_e64        op=0x188               in gfx900..gfx942
insn v_sin_f16_e64          op=0x189               in gfx900..gfx942
insn v_cos_f16_e64          op=0x18A               in gfx900..gfx942
insn v_exp_legacy_f32_e64   op=0x18B               in gfx900..gfx942
insn v_log_legacy_f32_e64   op=0x18C               in gfx900..gfx942
insn v_cvt_norm_i16_f16_e64 op=0x18D               in gfx900..gfx942
insn v_cvt_norm_u16_f16_e64 op=0x18E               in gfx900..gfx942
insn v_sat_pk_u8_i16_e64    op=0x18F               in gfx900..gfx942
insn v_mad_legacy_f32       op=0x1C0               in gfx900..gfx90a
insn v_mad_f32              op=0x1C1               in gfx900..gfx90a
insn v_mad_i32_i24          op=0x1C2               in gfx900..gfx942
insn v_mad_u32_u24          op=0x1C3               in gfx900..gfx942
insn v_cubeid_f32           op=0x1C4               in gfx900..gfx942
insn v_cubesc_f32           op=0x1C5               in gfx900..gfx942
insn v_cubetc_f32           op=0x1C6               in gfx900..gfx942
insn v_cubema_f32           op=0x1C7               in gfx900..gfx942
insn v_bfe_u32              op=0x1C8               in gfx900..gfx942
insn v_bfe_i32              op=0x1C9               in gfx900..gfx942
insn v_bfi_b32              op=0x1CA               in gfx900..gfx942
insn v_fma_f32              op=0x1CB               in gfx900..gfx942
insn v_fma_f64              op=0x1CC               in gfx900..gfx942
insn v_lerp_u8              op=0x1CD               in gfx900..gfx942
insn v_alignbit_b32         op=0x1CE               in gfx900..gfx942
insn v_alignbyte_b32        op=0x1CF               in gfx900..gfx942
insn v_min3_f32             op=0x1D0               in gfx900..gfx942
insn v_min3_i32             op=0x1D1               in gfx900..gfx942
insn v_min3_u32             op=0x1D2               in gfx900..gfx942
insn v_max3_f32             op=0x1D3               in gfx900..gfx942
insn v_max3_i32             op=0x1D4               in gfx900..gfx942
insn v_max3_u32             op=0x1D5               in gfx900..gfx942
insn v_med3_f32             op=0x1D6               in gfx900..gfx942
insn v_med3_i32             op=0x1D7               in gfx900..gfx942
insn v_med3_u32             op=0x1D8               in gfx900..gfx942
insn v_sad_u8               op=0x1D9               in gfx900..gfx942
insn v_sad_hi_u8            op=0x1DA               in gfx900..gfx942
insn v_sad_u16              op=0x1DB               in gfx900..gfx942
insn v_sad_u32              op=0x1DC               in gfx900..gfx942
insn v_cvt_pk_u8_f32        op=0x1DD               in gfx900..gfx942
insn v_div_fixup_f32        op=0x1DE               in gfx900..gfx942
insn v_div_fixup_f64        op=0x1DF               in gfx900..gfx942
insn v_div_fmas_f32         op=0x1E2               in gfx900..gfx942
insn v_div_fmas_f64         op=0x1E3               in gfx900..gfx942
insn v_msad_u8              op=0x1E4               in gfx900..gfx942
insn v_qsad_pk_u16_u8       op=0x1E5               in gfx900..gfx942
insn v_mqsad_pk_u16_u8      op=0x1E6               in gfx900..gfx942
insn v_mqsad_u32_u8         op=0x1E7               in gfx900..gfx942
insn v_mad_legacy_f16       op=0x1EA               in gfx900..gfx942
insn v_mad_legacy_u16       op=0x1EB               in gfx900..gfx942
insn v_mad_legacy_i16       op=0x1EC               in gfx900..gfx942
insn v_perm_b32             op=0x1ED               in gfx900..gfx942
insn v_fma_legacy_f16       op=0x1EE               in gfx900..gfx942
insn v_div_fixup_legacy_f16 op=0x1EF               in gfx900..gfx942
insn v_cvt_pkaccum_u8_f32   op=0x1F0               in gfx900..gfx942
insn v_mad_u32_u16          op=0x1F1               in gfx900..gfx942
insn v_mad_i32_i16          op=0x1F2               in gfx900..gfx942
insn v_xad_u32              op=0x1F3               in gfx900..gfx942
insn v_min3_f16             op=0x1F4               in gfx900..gfx942
insn v_min3_i16             op=0x1F5               in gfx900..gfx942
insn v_min3_u16             op=0x1F6               in gfx900..gfx942
insn v_max3_f16             op=0x1F7               in gfx900..gfx942
insn v_max3_i16             op=0x1F8               in gfx900..gfx942
insn v_max3_u16             op=0x1F9               in gfx900..gfx942
insn v_med3_f16             op=0x1FA               in gfx900..gfx942
insn v_med3_i16             op=0x1FB               in gfx900..gfx942
insn v_med3_u16             op=0x1FC               in gfx900..gfx942
insn v_lshl_add_u32         op=0x1FD               in gfx900..gfx942
insn v_add_lshl_u32         op=0x1FE               in gfx900..gfx942
insn v_add3_u32             op=0x1FF               in gfx900..gfx942
insn v_lshl_or_b32          op=0x200               in gfx900..gfx942
insn v_and_or_b32           op=0x201               in gfx900..gfx942
insn v_or3_b32              op=0x202               in gfx900..gfx942
insn v_mad_f16              op=0x203               in gfx900..gfx942
insn v_mad_u16              op=0x204               in gfx900..gfx942
insn v_mad_i16              op=0x205               in gfx900..gfx942
insn v_fma_f16              op=0x206               in gfx900..gfx942
insn v_div_fixup_f16        op=0x207               in gfx900..gfx942
insn v_interp_p1_f32_e64    op=0x270               in gfx900
insn v_interp_p2_f32_e64    op=0x271               in gfx900
insn v_interp_mov_f32_e64   op=0x272               in gfx900
insn v_interp_p1ll_f16      op=0x274               in gfx900
insn v_interp_p1lv_f16      op=0x275               in gfx900
insn v_interp_p2_legacy_f16 op=0x276               in gfx900
insn v_interp_p2_f16        op=0x277               in gfx900
insn v_add_f64              op=0x280               in gfx900..gfx942
insn v_mul_f64              op=0x281               in gfx900..gfx942
insn v_min_f64              op=0x282               in gfx900..gfx942
insn v_max_f64              op=0x283               in gfx900..gfx942
insn v_ldexp_f64            op=0x284               in gfx900..gfx942
insn v_mul_lo_u32           op=0x285               in gfx900..gfx942
insn v_mul_hi_u32           op=0x286               in gfx900..gfx942
insn v_mul_hi_i32           op=0x287               in gfx900..gfx942
insn v_ldexp_f32            op=0x288               in gfx900..gfx942
insn v_readlane_b32         op=0x289               in gfx900..gfx942
insn v_writelane_b32        op=0x28A               in gfx900..gfx942
insn v_bcnt_u32_b32         op=0x28B               in gfx900..gfx942
insn v_mbcnt_lo_u32_b32     op=0x28C               in gfx900..gfx942
insn v_mbcnt_hi_u32_b32     op=0x28D               in gfx900..gfx942
insn v_lshlrev_b64          op=0x28F               in gfx900..gfx942
insn v_lshrrev_b64          op=0x290               in gfx900..gfx942
insn v_ashrrev_i64          op=0x291               in gfx900..gfx942
insn v_trig_preop_f64       op=0x292               in gfx900..gfx942
insn v_bfm_b32              op=0x293               in gfx900..gfx942
insn v_cvt_pknorm_i16_f32   op=0x294               in gfx900..gfx942
insn v_cvt_pknorm_u16_f32   op=0x295               in gfx900..gfx942
insn v_cvt_pkrtz_f16_f32    op=0x296               in gfx900..gfx942
insn v_cvt_pk_u16_u32       op=0x297               in gfx900..gfx942
insn v_cvt_pk_i16_i32       op=0x298               in gfx900..gfx942
insn v_cvt_pknorm_i16_f16   op=0x299               in gfx900..gfx942
insn v_cvt_pknorm_u16_f16   op=0x29A               in gfx900..gfx942
insn v_add_i32              op=0x29C               in gfx900..gfx942
insn v_sub_i32              op=0x29D               in gfx900..gfx942
insn v_add_i16              op=0x29E               in gfx900..gfx942
insn v_sub_i16              op=0x29F               in gfx900..gfx942
insn v_pack_b32_f16         op=0x2A0               in gfx900..gfx942

insn v_fmac_f64_e64         op=0x104               in gfx90a..gfx942
insn v_dot2c_f32_f16_e64    op=0x137               in gfx90a..gfx942
insn v_dot2c_i32_i16_e64    op=0x138               in gfx90a..gfx942
insn v_dot4c_i32_i8_e64     op=0x139               in gfx90a..gfx942
insn v_dot8c_i32_i4_e64     op=0x13A               in gfx90a..gfx942
insn v_fmac_f32_e64         op=0x13B               in gfx90a..gfx942
insn v_xnor_b32_e64         op=0x13D               in gfx90a..gfx942
insn v_mul_legacy_f32       op=0x2A1               in gfx90a..gfx942

insn v_mov_b64_e64          op=0x178               in gfx942
insn v_cvt_f32_fp8_e64      op=0x194               in gfx942
insn v_cvt_f32_bf8_e64      op=0x195               in gfx942
insn v_cvt_pk_f32_fp8_e64   op=0x196               in gfx942
insn v_cvt_pk_f32_bf8_e64   op=0x197               in gfx942
insn v_lshl_add_u64         op=0x208               in gfx942
insn v_cvt_pk_fp8_f32       op=0x2A2               in gfx942
insn v_cvt_pk_bf8_f32       op=0x2A3               in gfx942
insn v_cvt_sr_fp8_f32       op=0x2A4               in gfx942
insn v_cvt_sr_bf8_f32       op=0x2A5               in gfx942

insn v_cmp_f_f32_e64        op=0x000               in gfx1010..gfx1030
insn v_cmp_lt_f32_e64       op=0x001               in gfx1010..gfx1030
insn v_cmp_eq_f32_e64       op=0x002               in gfx1010..gfx1030
insn v_cmp_le_f32_e64       op=0x003               in gfx1010..gfx1030
insn v_cmp_gt_f32_e64       op=0x004               in gfx1010..gfx1030
insn v_cmp_lg_f32_e64       op=0x005               in gfx1010..gfx1030
insn v_cmp_ge_f32_e64       op=0x006               in gfx1010..gfx1030
insn v_cmp_o_f32_e64        op=0x007               in gfx1010..gfx1030
insn v_cmp_u_f32_e64        op=0x008               in gfx1010..gfx1030
insn v_cmp_nge_f32_e64      op=0x009               in gfx1010..gfx1030
insn v_cmp_nlg_f32_e64      op=0x00A               in gfx1010..gfx1030
insn v_cmp_ngt_f32_e64      op=0x00B               in gfx1010..gfx1030
insn v_cmp_nle_f32_e64      op=0x00C               in gfx1010..gfx1030
insn v_cmp_neq_f32_e64      op=0x00D               in gfx1010..gfx1030
insn v_cmp_nlt_f32_e64      op=0x00E               in gfx1010..gfx1030
insn v_cmp_tru_f32_e64      op=0x00F               in gfx1010..gfx1030
insn v_cmpx_f_f32_e64       op=0x010 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lt_f32_e64      op=0x011 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_eq_f32_e64      op=0x012 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_le_f32_e64      op=0x013 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_gt_f32_e64      op=0x014 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lg_f32_e64      op=0x015 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ge_f32_e64      op=0x016 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_o_f32_e64       op=0x017 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_u_f32_e64       op=0x018 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nge_f32_e64     op=0x019 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nlg_f32_e64     op=0x01A pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ngt_f32_e64     op=0x01B pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nle_f32_e64     op=0x01C pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_neq_f32_e64     op=0x01D pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nlt_f32_e64     op=0x01E pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_tru_f32_e64     op=0x01F pin vdst=0x7E in gfx1010..gfx1030
insn v_cmp_f_f64_e64        op=0x020               in gfx1010..gfx1151
insn v_cmp_lt_f64_e64       op=0x021               in gfx1010..
insn v_cmp_eq_f64_e64       op=0x022               in gfx1010..
insn v_cmp_le_f64_e64       op=0x023               in gfx1010..
insn v_cmp_gt_f64_e64       op=0x024               in gfx1010..
insn v_cmp_lg_f64_e64       op=0x025               in gfx1010..
insn v_cmp_ge_f64_e64       op=0x026               in gfx1010..
insn v_cmp_o_f64_e64        op=0x027               in gfx1010..
insn v_cmp_u_f64_e64        op=0x028               in gfx1010..
insn v_cmp_nge_f64_e64      op=0x029               in gfx1010..
insn v_cmp_nlg_f64_e64      op=0x02A               in gfx1010..
insn v_cmp_ngt_f64_e64      op=0x02B               in gfx1010..
insn v_cmp_nle_f64_e64      op=0x02C               in gfx1010..
insn v_cmp_neq_f64_e64      op=0x02D               in gfx1010..
insn v_cmp_nlt_f64_e64      op=0x02E               in gfx1010..
insn v_cmp_tru_f64_e64      op=0x02F               in gfx1010..gfx1030
insn v_cmpx_f_f64_e64       op=0x030 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lt_f64_e64      op=0x031 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_eq_f64_e64      op=0x032 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_le_f64_e64      op=0x033 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_gt_f64_e64      op=0x034 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lg_f64_e64      op=0x035 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ge_f64_e64      op=0x036 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_o_f64_e64       op=0x037 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_u_f64_e64       op=0x038 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nge_f64_e64     op=0x039 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nlg_f64_e64     op=0x03A pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ngt_f64_e64     op=0x03B pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nle_f64_e64     op=0x03C pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_neq_f64_e64     op=0x03D pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nlt_f64_e64     op=0x03E pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_tru_f64_e64     op=0x03F pin vdst=0x7E in gfx1010..gfx1030
insn v_cmp_f_i32_e64        op=0x080               in gfx1010..gfx1030
insn v_cmp_lt_i32_e64       op=0x081               in gfx1010..gfx1030
insn v_cmp_eq_i32_e64       op=0x082               in gfx1010..gfx1030
insn v_cmp_le_i32_e64       op=0x083               in gfx1010..gfx1030
insn v_cmp_gt_i32_e64       op=0x084               in gfx1010..gfx1030
insn v_cmp_ne_i32_e64       op=0x085               in gfx1010..gfx1030
insn v_cmp_ge_i32_e64       op=0x086               in gfx1010..gfx1030
insn v_cmp_t_i32_e64        op=0x087               in gfx1010..gfx1030
insn v_cmp_class_f32_e64    op=0x088               in gfx1010..gfx1030
insn v_cmp_lt_i16_e64       op=0x089               in gfx1010..gfx1030
insn v_cmp_eq_i16_e64       op=0x08A               in gfx1010..gfx1030
insn v_cmp_le_i16_e64       op=0x08B               in gfx1010..gfx1030
insn v_cmp_gt_i16_e64       op=0x08C               in gfx1010..gfx1030
insn v_cmp_ne_i16_e64       op=0x08D               in gfx1010..gfx1030
insn v_cmp_ge_i16_e64       op=0x08E               in gfx1010..gfx1030
insn v_cmp_class_f16_e64    op=0x08F               in gfx1010..gfx1030
insn v_cmpx_f_i32_e64       op=0x090 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lt_i32_e64      op=0x091 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_eq_i32_e64      op=0x092 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_le_i32_e64      op=0x093 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_gt_i32_e64      op=0x094 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ne_i32_e64      op=0x095 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ge_i32_e64      op=0x096 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_t_i32_e64       op=0x097 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_class_f32_e64   op=0x098 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lt_i16_e64      op=0x099 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_eq_i16_e64      op=0x09A pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_le_i16_e64      op=0x09B pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_gt_i16_e64      op=0x09C pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ne_i16_e64      op=0x09D pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ge_i16_e64      op=0x09E pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_class_f16_e64   op=0x09F pin vdst=0x7E in gfx1010..gfx1030
insn v_cmp_f_i64_e64        op=0x0A0               in gfx1010..gfx1030
insn v_cmp_lt_i64_e64       op=0x0A1               in gfx1010..gfx1030
insn v_cmp_eq_i64_e64       op=0x0A2               in gfx1010..gfx1030
insn v_cmp_le_i64_e64       op=0x0A3               in gfx1010..gfx1030
insn v_cmp_gt_i64_e64       op=0x0A4               in gfx1010..gfx1030
insn v_cmp_ne_i64_e64       op=0x0A5               in gfx1010..gfx1030
insn v_cmp_ge_i64_e64       op=0x0A6               in gfx1010..gfx1030
insn v_cmp_t_i64_e64        op=0x0A7               in gfx1010..gfx1030
insn v_cmp_class_f64_e64    op=0x0A8               in gfx1010..gfx1030
insn v_cmpx_f_i64_e64       op=0x0B0 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lt_i64_e64      op=0x0B1 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_eq_i64_e64      op=0x0B2 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_le_i64_e64      op=0x0B3 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_gt_i64_e64      op=0x0B4 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ne_i64_e64      op=0x0B5 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ge_i64_e64      op=0x0B6 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_t_i64_e64       op=0x0B7 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_class_f64_e64   op=0x0B8 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lt_u16_e64      op=0x0B9 pin vdst=0x7E in gfx1010..
insn v_cmpx_eq_u16_e64      op=0x0BA pin vdst=0x7E in gfx1010..
insn v_cmpx_le_u16_e64      op=0x0BB pin vdst=0x7E in gfx1010..
insn v_cmpx_gt_u16_e64      op=0x0BC pin vdst=0x7E in gfx1010..
insn v_cmpx_ne_u16_e64      op=0x0BD pin vdst=0x7E in gfx1010..
insn v_cmpx_ge_u16_e64      op=0x0BE pin vdst=0x7E in gfx1010..
insn v_cmp_f_u32_e64        op=0x0C0               in gfx1010..gfx1030
insn v_cmp_lt_u32_e64       op=0x0C1               in gfx1010..gfx1030
insn v_cmp_eq_u32_e64       op=0x0C2               in gfx1010..gfx1030
insn v_cmp_le_u32_e64       op=0x0C3               in gfx1010..gfx1030
insn v_cmp_gt_u32_e64       op=0x0C4               in gfx1010..gfx1030
insn v_cmp_ne_u32_e64       op=0x0C5               in gfx1010..gfx1030
insn v_cmp_ge_u32_e64       op=0x0C6               in gfx1010..gfx1030
insn v_cmp_t_u32_e64        op=0x0C7               in gfx1010..gfx1030
insn v_cmp_f_f16_e64        op=0x0C8               in gfx1010..gfx1030
insn v_cmp_lt_f16_e64       op=0x0C9               in gfx1010..gfx1030
insn v_cmp_eq_f16_e64       op=0x0CA               in gfx1010..gfx1030
insn v_cmp_le_f16_e64       op=0x0CB               in gfx1010..gfx1030
insn v_cmp_gt_f16_e64       op=0x0CC               in gfx1010..gfx1030
insn v_cmp_lg_f16_e64       op=0x0CD               in gfx1010..gfx1030
insn v_cmp_ge_f16_e64       op=0x0CE               in gfx1010..gfx1030
insn v_cmp_o_f16_e64        op=0x0CF               in gfx1010..gfx1030
insn v_cmpx_f_u32_e64       op=0x0D0 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lt_u32_e64      op=0x0D1 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_eq_u32_e64      op=0x0D2 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_le_u32_e64      op=0x0D3 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_gt_u32_e64      op=0x0D4 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ne_u32_e64      op=0x0D5 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ge_u32_e64      op=0x0D6 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_t_u32_e64       op=0x0D7 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_f_f16_e64       op=0x0D8 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lt_f16_e64      op=0x0D9 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_eq_f16_e64      op=0x0DA pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_le_f16_e64      op=0x0DB pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_gt_f16_e64      op=0x0DC pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lg_f16_e64      op=0x0DD pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ge_f16_e64      op=0x0DE pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_o_f16_e64       op=0x0DF pin vdst=0x7E in gfx1010..gfx1030
insn v_cmp_f_u64_e64        op=0x0E0               in gfx1010..gfx1030
insn v_cmp_lt_u64_e64       op=0x0E1               in gfx1010..gfx1030
insn v_cmp_eq_u64_e64       op=0x0E2               in gfx1010..gfx1030
insn v_cmp_le_u64_e64       op=0x0E3               in gfx1010..gfx1030
insn v_cmp_gt_u64_e64       op=0x0E4               in gfx1010..gfx1030
insn v_cmp_ne_u64_e64       op=0x0E5               in gfx1010..gfx1030
insn v_cmp_ge_u64_e64       op=0x0E6               in gfx1010..gfx1030
insn v_cmp_t_u64_e64        op=0x0E7               in gfx1010..gfx1030
insn v_cmp_u_f16_e64        op=0x0E8               in gfx1010..gfx1030
insn v_cmp_nge_f16_e64      op=0x0E9               in gfx1010..gfx1030
insn v_cmp_nlg_f16_e64      op=0x0EA               in gfx1010..gfx1030
insn v_cmp_ngt_f16_e64      op=0x0EB               in gfx1010..gfx1030
insn v_cmp_nle_f16_e64      op=0x0EC               in gfx1010..gfx1030
insn v_cmp_neq_f16_e64      op=0x0ED               in gfx1010..gfx1030
insn v_cmp_nlt_f16_e64      op=0x0EE               in gfx1010..gfx1030
insn v_cmp_tru_f16_e64      op=0x0EF               in gfx1010..gfx1030
insn v_cmpx_f_u64_e64       op=0x0F0 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_lt_u64_e64      op=0x0F1 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_eq_u64_e64      op=0x0F2 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_le_u64_e64      op=0x0F3 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_gt_u64_e64      op=0x0F4 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ne_u64_e64      op=0x0F5 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ge_u64_e64      op=0x0F6 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_t_u64_e64       op=0x0F7 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_u_f16_e64       op=0x0F8 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nge_f16_e64     op=0x0F9 pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nlg_f16_e64     op=0x0FA pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_ngt_f16_e64     op=0x0FB pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nle_f16_e64     op=0x0FC pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_neq_f16_e64     op=0x0FD pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_nlt_f16_e64     op=0x0FE pin vdst=0x7E in gfx1010..gfx1030
insn v_cmpx_tru_f16_e64     op=0x0FF pin vdst=0x7E in gfx1010..gfx1030
insn v_cndmask_b32_e64      op=0x101               in gfx1010..
insn v_add_f32_e64          op=0x103               in gfx1010..
insn v_sub_f32_e64          op=0x104               in gfx1010..
insn v_subrev_f32_e64       op=0x105               in gfx1010..
insn v_mac_legacy_f32_e64   op=0x106               in gfx1010..gfx1013
insn v_mul_legacy_f32_e64   op=0x107               in gfx1010..gfx1030
insn v_mul_f32_e64          op=0x108               in gfx1010..
insn v_mul_i32_i24_e64      op=0x109               in gfx1010..
insn v_mul_hi_i32_i24_e64   op=0x10A               in gfx1010..
insn v_mul_u32_u24_e64      op=0x10B               in gfx1010..
insn v_mul_hi_u32_u24_e64   op=0x10C               in gfx1010..
insn v_min_f32_e64          op=0x10F               in gfx1010..gfx1151
insn v_max_f32_e64          op=0x110               in gfx1010..gfx1151
insn v_min_i32_e64          op=0x111               in gfx1010..
insn v_max_i32_e64          op=0x112               in gfx1010..
insn v_min_u32_e64          op=0x113               in gfx1010..
insn v_max_u32_e64          op=0x114               in gfx1010..
insn v_lshrrev_b32_e64      op=0x116               in gfx1010..gfx1030
insn v_ashrrev_i32_e64      op=0x118               in gfx1010..gfx1030
insn v_lshlrev_b32_e64      op=0x11A               in gfx1010..gfx1030
insn v_and_b32_e64          op=0x11B               in gfx1010..
insn v_or_b32_e64           op=0x11C               in gfx1010..
insn v_xor_b32_e64          op=0x11D               in gfx1010..
insn v_xnor_b32_e64         op=0x11E               in gfx1010..
insn v_mac_f32_e64          op=0x11F               in gfx1010..gfx1013
insn v_add_nc_u32_e64       op=0x125               in gfx1010..
insn v_sub_nc_u32_e64       op=0x126               in gfx1010..
insn v_subrev_nc_u32_e64    op=0x127               in gfx1010..
insn v_fmac_f32_e64         op=0x12B               in gfx1010..
insn v_cvt_pkrtz_f16_f32_e64 op=0x12F               in gfx1010..gfx1030
insn v_add_f16_e64          op=0x132               in gfx1010..
insn v_sub_f16_e64          op=0x133               in gfx1010..
insn v_subrev_f16_e64       op=0x134               in gfx1010..
insn v_mul_f16_e64          op=0x135               in gfx1010..
insn v_fmac_f16_e64         op=0x136               in gfx1010..
insn v_max_f16_e64          op=0x139               in gfx1010..gfx1151
insn v_min_f16_e64          op=0x13A               in gfx1010..gfx1151
insn v_ldexp_f16_e64        op=0x13B               in gfx1010..
insn v_mad_legacy_f32       op=0x140               in gfx1010..gfx1013
insn v_mad_f32              op=0x141               in gfx1010..gfx1013
insn v_mad_i32_i24          op=0x142               in gfx1010..gfx1030
insn v_mad_u32_u24          op=0x143               in gfx1010..gfx1030
insn v_cubeid_f32           op=0x144               in gfx1010..gfx1030
insn v_cubesc_f32           op=0x145               in gfx1010..gfx1030
insn v_cubetc_f32           op=0x146               in gfx1010..gfx1030
insn v_cubema_f32           op=0x147               in gfx1010..gfx1030
insn v_bfe_u32              op=0x148               in gfx1010..gfx1030
insn v_bfe_i32              op=0x149               in gfx1010..gfx1030
insn v_bfi_b32              op=0x14A               in gfx1010..gfx1030
insn v_fma_f32              op=0x14B               in gfx1010..gfx1030
insn v_fma_f64              op=0x14C               in gfx1010..gfx1030
insn v_lerp_u8              op=0x14D               in gfx1010..gfx1030
insn v_alignbit_b32         op=0x14E               in gfx1010..gfx1030
insn v_alignbyte_b32        op=0x14F               in gfx1010..gfx1030
insn v_mullit_f32           op=0x150               in gfx1010..gfx1030
insn v_min3_f32             op=0x151               in gfx1010..gfx1030
insn v_min3_i32             op=0x152               in gfx1010..gfx1030
insn v_min3_u32             op=0x153               in gfx1010..gfx1030
insn v_max3_f32             op=0x154               in gfx1010..gfx1030
insn v_max3_i32             op=0x155               in gfx1010..gfx1030
insn v_max3_u32             op=0x156               in gfx1010..gfx1030
insn v_med3_f32             op=0x157               in gfx1010..gfx1030
insn v_med3_i32             op=0x158               in gfx1010..gfx1030
insn v_med3_u32             op=0x159               in gfx1010..gfx1030
insn v_sad_u8               op=0x15A               in gfx1010..gfx1030
insn v_sad_hi_u8            op=0x15B               in gfx1010..gfx1030
insn v_sad_u16              op=0x15C               in gfx1010..gfx1030
insn v_sad_u32              op=0x15D               in gfx1010..gfx1030
insn v_cvt_pk_u8_f32        op=0x15E               in gfx1010..gfx1030
insn v_div_fixup_f32        op=0x15F               in gfx1010..gfx1030
insn v_div_fixup_f64        op=0x160               in gfx1010..gfx1030
insn v_add_f64              op=0x164               in gfx1010..gfx1030
insn v_mul_f64              op=0x165               in gfx1010..gfx1030
insn v_min_f64              op=0x166               in gfx1010..gfx1030
insn v_max_f64              op=0x167               in gfx1010..gfx1030
insn v_ldexp_f64            op=0x168               in gfx1010..gfx1030
insn v_mul_lo_u32           op=0x169               in gfx1010..gfx1030
insn v_mul_hi_u32           op=0x16A               in gfx1010..gfx1030
insn v_mul_lo_i32           op=0x16B               in gfx1010..gfx1013
insn v_mul_hi_i32           op=0x16C               in gfx1010..gfx1030
insn v_div_fmas_f32         op=0x16F               in gfx1010..gfx1030
insn v_div_fmas_f64         op=0x170               in gfx1010..gfx1030
insn v_msad_u8              op=0x171               in gfx1010..gfx1030
insn v_qsad_pk_u16_u8       op=0x172               in gfx1010..gfx1030
insn v_mqsad_pk_u16_u8      op=0x173               in gfx1010..gfx1030
insn v_trig_preop_f64       op=0x174               in gfx1010..gfx1030
insn v_mqsad_u32_u8         op=0x175               in gfx1010..gfx1030
insn v_xor3_b32             op=0x178               in gfx1010..gfx1030
insn v_nop                  op=0x180               in gfx1010..
insn v_mov_b32_e64          op=0x181               in gfx1010..
insn v_cvt_i32_f64_e64      op=0x183               in gfx1010..
insn v_cvt_f64_i32_e64      op=0x184               in gfx1010..
insn v_cvt_f32_i32_e64      op=0x185               in gfx1010..
insn v_cvt_f32_u32_e64      op=0x186               in gfx1010..
insn v_cvt_u32_f32_e64      op=0x187               in gfx1010..
insn v_cvt_i32_f32_e64      op=0x188               in gfx1010..
insn v_cvt_f16_f32_e64      op=0x18A               in gfx1010..
insn v_cvt_f32_f16_e64      op=0x18B               in gfx1010..
insn v_cvt_rpi_i32_f32_e64  op=0x18C               in gfx1010..gfx1030
insn v_cvt_flr_i32_f32_e64  op=0x18D               in gfx1010..gfx1030
insn v_cvt_off_f32_i4_e64   op=0x18E               in gfx1010..
insn v_cvt_f32_f64_e64      op=0x18F               in gfx1010..
insn v_cvt_f64_f32_e64      op=0x190               in gfx1010..
insn v_cvt_f32_ubyte0_e64   op=0x191               in gfx1010..
insn v_cvt_f32_ubyte1_e64   op=0x192               in gfx1010..
insn v_cvt_f32_ubyte2_e64   op=0x193               in gfx1010..
insn v_cvt_f32_ubyte3_e64   op=0x194               in gfx1010..
insn v_cvt_u32_f64_e64      op=0x195               in gfx1010..
insn v_cvt_f64_u32_e64      op=0x196               in gfx1010..
insn v_trunc_f64_e64        op=0x197               in gfx1010..
insn v_ceil_f64_e64         op=0x198               in gfx1010..
insn v_rndne_f64_e64        op=0x199               in gfx1010..
insn v_floor_f64_e64        op=0x19A               in gfx1010..
insn v_pipeflush            op=0x19B               in gfx1010..
insn v_fract_f32_e64        op=0x1A0               in gfx1010..
insn v_trunc_f32_e64        op=0x1A1               in gfx1010..
insn v_ceil_f32_e64         op=0x1A2               in gfx1010..
insn v_rndne_f32_e64        op=0x1A3               in gfx1010..
insn v_floor_f32_e64        op=0x1A4               in gfx1010..
insn v_exp_f32_e64          op=0x1A5               in gfx1010..
insn v_log_f32_e64          op=0x1A7               in gfx1010..
insn v_rcp_f32_e64          op=0x1AA               in gfx1010..
insn v_rcp_iflag_f32_e64    op=0x1AB               in gfx1010..
insn v_rsq_f32_e64          op=0x1AE               in gfx1010..
insn v_rcp_f64_e64          op=0x1AF               in gfx1010..
insn v_rsq_f64_e64          op=0x1B1               in gfx1010..
insn v_sqrt_f32_e64         op=0x1B3               in gfx1010..
insn v_sqrt_f64_e64         op=0x1B4               in gfx1010..
insn v_sin_f32_e64          op=0x1B5               in gfx1010..
insn v_cos_f32_e64          op=0x1B6               in gfx1010..
insn v_not_b32_e64          op=0x1B7               in gfx1010..
insn v_bfrev_b32_e64        op=0x1B8               in gfx1010..
insn v_ffbh_u32_e64         op=0x1B9               in gfx1010..gfx1030
insn v_ffbl_b32_e64         op=0x1BA               in gfx1010..gfx1030
insn v_ffbh_i32_e64         op=0x1BB               in gfx1010..gfx1030
insn v_frexp_exp_i32_f64_e64 op=0x1BC               in gfx1010..
insn v_frexp_mant_f64_e64   op=0x1BD               in gfx1010..
insn v_fract_f64_e64        op=0x1BE               in gfx1010..
insn v_frexp_exp_i32_f32_e64 op=0x1BF               in gfx1010..
insn v_frexp_mant_f32_e64   op=0x1C0               in gfx1010..
insn v_clrexcp              op=0x1C1               in gfx1010..gfx1030
insn v_movreld_b32_e64      op=0x1C2               in gfx1010..
insn v_movrels_b32_e64      op=0x1C3               in gfx1010..
insn v_movrelsd_b32_e64     op=0x1C4               in gfx1010..
insn v_movrelsd_2_b32_e64   op=0x1C8               in gfx1010..
insn v_cvt_f16_u16_e64      op=0x1D0               in gfx1010..
insn v_cvt_f16_i16_e64      op=0x1D1               in gfx1010..
insn v_cvt_u16_f16_e64      op=0x1D2               in gfx1010..
insn v_cvt_i16_f16_e64      op=0x1D3               in gfx1010..
insn v_rcp_f16_e64          op=0x1D4               in gfx1010..
insn v_sqrt_f16_e64         op=0x1D5               in gfx1010..
insn v_rsq_f16_e64          op=0x1D6               in gfx1010..
insn v_log_f16_e64          op=0x1D7               in gfx1010..
insn v_exp_f16_e64          op=0x1D8               in gfx1010..
insn v_frexp_mant_f16_e64   op=0x1D9               in gfx1010..
insn v_frexp_exp_i16_f16_e64 op=0x1DA               in gfx1010..
insn v_floor_f16_e64        op=0x1DB               in gfx1010..
insn v_ceil_f16_e64         op=0x1DC               in gfx1010..
insn v_trunc_f16_e64        op=0x1DD               in gfx1010..
insn v_rndne_f16_e64        op=0x1DE               in gfx1010..
insn v_fract_f16_e64        op=0x1DF               in gfx1010..
insn v_sin_f16_e64          op=0x1E0               in gfx1010..
insn v_cos_f16_e64          op=0x1E1               in gfx1010..
insn v_sat_pk_u8_i16_e64    op=0x1E2               in gfx1010..
insn v_cvt_norm_i16_f16_e64 op=0x1E3               in gfx1010..
insn v_cvt_norm_u16_f16_e64 op=0x1E4               in gfx1010..
insn v_interp_p1_f32_e64    op=0x200               in gfx1010..gfx1030
insn v_interp_p2_f32_e64    op=0x201               in gfx1010..gfx1030
insn v_interp_mov_f32_e64   op=0x202               in gfx1010..gfx1030
insn v_lshlrev_b64          op=0x2FF               in gfx1010..gfx1030
insn v_lshrrev_b64          op=0x300               in gfx1010..gfx1030
insn v_ashrrev_i64          op=0x301               in gfx1010..gfx1030
insn v_add_nc_u16           op=0x303               in gfx1010..
insn v_sub_nc_u16           op=0x304               in gfx1010..
insn v_mul_lo_u16           op=0x305               in gfx1010..
insn v_lshrrev_b16          op=0x307               in gfx1010..gfx1030
insn v_ashrrev_i16          op=0x308               in gfx1010..gfx1030
insn v_max_u16              op=0x309               in gfx1010..
insn v_max_i16              op=0x30A               in gfx1010..
insn v_min_u16              op=0x30B               in gfx1010..
insn v_min_i16              op=0x30C               in gfx1010..
insn v_add_nc_i16           op=0x30D               in gfx1010..
insn v_sub_nc_i16           op=0x30E               in gfx1010..
insn v_pack_b32_f16         op=0x311               in gfx1010..
insn v_cvt_pknorm_i16_f16   op=0x312               in gfx1010..gfx1030
insn v_cvt_pknorm_u16_f16   op=0x313               in gfx1010..gfx1030
insn v_lshlrev_b16          op=0x314               in gfx1010..gfx1030
insn v_mad_u16              op=0x340               in gfx1010..gfx1030
insn v_interp_p1ll_f16      op=0x342               in gfx1010..gfx1030
insn v_interp_p1lv_f16      op=0x343               in gfx1010..gfx1030
insn v_perm_b32             op=0x344               in gfx1010..gfx1030
insn v_xad_u32              op=0x345               in gfx1010..gfx1030
insn v_lshl_add_u32         op=0x346               in gfx1010..gfx1030
insn v_add_lshl_u32         op=0x347               in gfx1010..gfx1030
insn v_fma_f16              op=0x34B               in gfx1010..gfx1030
insn v_min3_f16             op=0x351               in gfx1010..gfx1030
insn v_min3_i16             op=0x352               in gfx1010..gfx1030
insn v_min3_u16             op=0x353               in gfx1010..gfx1030
insn v_max3_f16             op=0x354               in gfx1010..gfx1030
insn v_max3_i16             op=0x355               in gfx1010..gfx1030
insn v_max3_u16             op=0x356               in gfx1010..gfx1030
insn v_med3_f16             op=0x357               in gfx1010..gfx1030
insn v_med3_i16             op=0x358               in gfx1010..gfx1030
insn v_med3_u16             op=0x359               in gfx1010..gfx1030
insn v_interp_p2_f16        op=0x35A               in gfx1010..gfx1030
insn v_mad_i16              op=0x35E               in gfx1010..gfx1030
insn v_div_fixup_f16        op=0x35F               in gfx1010..gfx1030
insn v_readlane_b32         op=0x360               in gfx1010..
insn v_writelane_b32        op=0x361               in gfx1010..
insn v_ldexp_f32            op=0x362               in gfx1010..gfx1030
insn v_bfm_b32              op=0x363               in gfx1010..gfx1030
insn v_bcnt_u32_b32         op=0x364               in gfx1010..gfx1030
insn v_mbcnt_lo_u32_b32     op=0x365               in gfx1010..gfx1030
insn v_mbcnt_hi_u32_b32     op=0x366               in gfx1010..gfx1030
insn v_cvt_pknorm_i16_f32   op=0x368               in gfx1010..gfx1030
insn v_cvt_pknorm_u16_f32   op=0x369               in gfx1010..gfx1030
insn v_cvt_pk_u16_u32       op=0x36A               in gfx1010..gfx1030
insn v_cvt_pk_i16_i32       op=0x36B               in gfx1010..gfx1030
insn v_add3_u32             op=0x36D               in gfx1010..gfx1030
insn v_lshl_or_b32          op=0x36F               in gfx1010..gfx1030
insn v_and_or_b32           op=0x371               in gfx1010..gfx1030
insn v_or3_b32              op=0x372               in gfx1010..gfx1030
insn v_mad_u32_u16          op=0x373               in gfx1010..gfx1030
insn v_mad_i32_i16          op=0x375               in gfx1010..gfx1030
insn v_sub_nc_i32           op=0x376               in gfx1010..gfx1030
insn v_permlane16_b32       op=0x377               in gfx1010..gfx1030
insn v_permlanex16_b32      op=0x378               in gfx1010..gfx1030
insn v_add_nc_i32           op=0x37F               in gfx1010..gfx1030

insn v_fmac_legacy_f32_e64  op=0x106               in gfx1030
insn v_fma_legacy_f32       op=0x140               in gfx1030

insn v_cmp_f_f16_e64        op=0x000               in gfx1100..gfx1151
insn v_cmp_lt_f16_e64       op=0x001               in gfx1100..
insn v_cmp_eq_f16_e64       op=0x002               in gfx1100..
insn v_cmp_le_f16_e64       op=0x003               in gfx1100..
insn v_cmp_gt_f16_e64       op=0x004               in gfx1100..
insn v_cmp_lg_f16_e64       op=0x005               in gfx1100..
insn v_cmp_ge_f16_e64       op=0x006               in gfx1100..
insn v_cmp_o_f16_e64        op=0x007               in gfx1100..
insn v_cmp_u_f16_e64        op=0x008               in gfx1100..
insn v_cmp_nge_f16_e64      op=0x009               in gfx1100..
insn v_cmp_nlg_f16_e64      op=0x00A               in gfx1100..
insn v_cmp_ngt_f16_e64      op=0x00B               in gfx1100..
insn v_cmp_nle_f16_e64      op=0x00C               in gfx1100..
insn v_cmp_neq_f16_e64      op=0x00D               in gfx1100..
insn v_cmp_nlt_f16_e64      op=0x00E               in gfx1100..
insn v_cmp_t_f16_e64        op=0x00F               in gfx1100..gfx1151
insn v_cmp_f_f32_e64        op=0x010               in gfx1100..gfx1151
insn v_cmp_lt_f32_e64       op=0x011               in gfx1100..
insn v_cmp_eq_f32_e64       op=0x012               in gfx1100..
insn v_cmp_le_f32_e64       op=0x013               in gfx1100..
insn v_cmp_gt_f32_e64       op=0x014               in gfx1100..
insn v_cmp_lg_f32_e64       op=0x015               in gfx1100..
insn v_cmp_ge_f32_e64       op=0x016               in gfx1100..
insn v_cmp_o_f32_e64        op=0x017               in gfx1100..
insn v_cmp_u_f32_e64        op=0x018               in gfx1100..
insn v_cmp_nge_f32_e64      op=0x019               in gfx1100..
insn v_cmp_nlg_f32_e64      op=0x01A               in gfx1100..
insn v_cmp_ngt_f32_e64      op=0x01B               in gfx1100..
insn v_cmp_nle_f32_e64      op=0x01C               in gfx1100..
insn v_cmp_neq_f32_e64      op=0x01D               in gfx1100..
insn v_cmp_nlt_f32_e64      op=0x01E               in gfx1100..
insn v_cmp_t_f32_e64        op=0x01F               in gfx1100..gfx1151
insn v_cmp_t_f64_e64        op=0x02F               in gfx1100..gfx1151
insn v_cmp_lt_i16_e64       op=0x031               in gfx1100..
insn v_cmp_eq_i16_e64       op=0x032               in gfx1100..
insn v_cmp_le_i16_e64       op=0x033               in gfx1100..
insn v_cmp_gt_i16_e64       op=0x034               in gfx1100..
insn v_cmp_ne_i16_e64       op=0x035               in gfx1100..
insn v_cmp_ge_i16_e64       op=0x036               in gfx1100..
insn v_cmp_lt_u16_e64       op=0x039               in gfx1100..
insn v_cmp_eq_u16_e64       op=0x03A               in gfx1100..
insn v_cmp_le_u16_e64       op=0x03B               in gfx1100..
insn v_cmp_gt_u16_e64       op=0x03C               in gfx1100..
insn v_cmp_ne_u16_e64       op=0x03D               in gfx1100..
insn v_cmp_ge_u16_e64       op=0x03E               in gfx1100..
insn v_cmp_f_i32_e64        op=0x040               in gfx1100..gfx1151
insn v_cmp_lt_i32_e64       op=0x041               in gfx1100..
insn v_cmp_eq_i32_e64       op=0x042               in gfx1100..
insn v_cmp_le_i32_e64       op=0x043               in gfx1100..
insn v_cmp_gt_i32_e64       op=0x044               in gfx1100..
insn v_cmp_ne_i32_e64       op=0x045               in gfx1100..
insn v_cmp_ge_i32_e64       op=0x046               in gfx1100..
insn v_cmp_t_i32_e64        op=0x047               in gfx1100..gfx1151
insn v_cmp_f_u32_e64        op=0x048               in gfx1100..gfx1151
insn v_cmp_lt_u32_e64       op=0x049               in gfx1100..
insn v_cmp_eq_u32_e64       op=0x04A               in gfx1100..
insn v_cmp_le_u32_e64       op=0x04B               in gfx1100..
insn v_cmp_gt_u32_e64       op=0x04C               in gfx1100..
insn v_cmp_ne_u32_e64       op=0x04D               in gfx1100..
insn v_cmp_ge_u32_e64       op=0x04E               in gfx1100..
insn v_cmp_t_u32_e64        op=0x04F               in gfx1100..gfx1151
insn v_cmp_f_i64_e64        op=0x050               in gfx1100..gfx1151
insn v_cmp_lt_i64_e64       op=0x051               in gfx1100..
insn v_cmp_eq_i64_e64       op=0x052               in gfx1100..
insn v_cmp_le_i64_e64       op=0x053               in gfx1100..
insn v_cmp_gt_i64_e64       op=0x054               in gfx1100..
insn v_cmp_ne_i64_e64       op=0x055               in gfx1100..
insn v_cmp_ge_i64_e64       op=0x056               in gfx1100..
insn v_cmp_t_i64_e64        op=0x057               in gfx1100..gfx1151
insn v_cmp_f_u64_e64        op=0x058               in gfx1100..gfx1151
insn v_cmp_lt_u64_e64       op=0x059               in gfx1100..
insn v_cmp_eq_u64_e64       op=0x05A               in gfx1100..
insn v_cmp_le_u64_e64       op=0x05B               in gfx1100..
insn v_cmp_gt_u64_e64       op=0x05C               in gfx1100..
insn v_cmp_ne_u64_e64       op=0x05D               in gfx1100..
insn v_cmp_ge_u64_e64       op=0x05E               in gfx1100..
insn v_cmp_t_u64_e64        op=0x05F               in gfx1100..gfx1151
insn v_cmp_class_f16_e64    op=0x07D               in gfx1100..
insn v_cmp_class_f32_e64    op=0x07E               in gfx1100..
insn v_cmp_class_f64_e64    op=0x07F               in gfx1100..
insn v_cmpx_f_f16_e64       op=0x080 pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_lt_f16_e64      op=0x081 pin vdst=0x7E in gfx1100..
insn v_cmpx_eq_f16_e64      op=0x082 pin vdst=0x7E in gfx1100..
insn v_cmpx_le_f16_e64      op=0x083 pin vdst=0x7E in gfx1100..
insn v_cmpx_gt_f16_e64      op=0x084 pin vdst=0x7E in gfx1100..
insn v_cmpx_lg_f16_e64      op=0x085 pin vdst=0x7E in gfx1100..
insn v_cmpx_ge_f16_e64      op=0x086 pin vdst=0x7E in gfx1100..
insn v_cmpx_o_f16_e64       op=0x087 pin vdst=0x7E in gfx1100..
insn v_cmpx_u_f16_e64       op=0x088 pin vdst=0x7E in gfx1100..
insn v_cmpx_nge_f16_e64     op=0x089 pin vdst=0x7E in gfx1100..
insn v_cmpx_nlg_f16_e64     op=0x08A pin vdst=0x7E in gfx1100..
insn v_cmpx_ngt_f16_e64     op=0x08B pin vdst=0x7E in gfx1100..
insn v_cmpx_nle_f16_e64     op=0x08C pin vdst=0x7E in gfx1100..
insn v_cmpx_neq_f16_e64     op=0x08D pin vdst=0x7E in gfx1100..
insn v_cmpx_nlt_f16_e64     op=0x08E pin vdst=0x7E in gfx1100..
insn v_cmpx_t_f16_e64       op=0x08F pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_f_f32_e64       op=0x090 pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_lt_f32_e64      op=0x091 pin vdst=0x7E in gfx1100..
insn v_cmpx_eq_f32_e64      op=0x092 pin vdst=0x7E in gfx1100..
insn v_cmpx_le_f32_e64      op=0x093 pin vdst=0x7E in gfx1100..
insn v_cmpx_gt_f32_e64      op=0x094 pin vdst=0x7E in gfx1100..
insn v_cmpx_lg_f32_e64      op=0x095 pin vdst=0x7E in gfx1100..
insn v_cmpx_ge_f32_e64      op=0x096 pin vdst=0x7E in gfx1100..
insn v_cmpx_o_f32_e64       op=0x097 pin vdst=0x7E in gfx1100..
insn v_cmpx_u_f32_e64       op=0x098 pin vdst=0x7E in gfx1100..
insn v_cmpx_nge_f32_e64     op=0x099 pin vdst=0x7E in gfx1100..
insn v_cmpx_nlg_f32_e64     op=0x09A pin vdst=0x7E in gfx1100..
insn v_cmpx_ngt_f32_e64     op=0x09B pin vdst=0x7E in gfx1100..
insn v_cmpx_nle_f32_e64     op=0x09C pin vdst=0x7E in gfx1100..
insn v_cmpx_neq_f32_e64     op=0x09D pin vdst=0x7E in gfx1100..
insn v_cmpx_nlt_f32_e64     op=0x09E pin vdst=0x7E in gfx1100..
insn v_cmpx_t_f32_e64       op=0x09F pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_f_f64_e64       op=0x0A0 pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_lt_f64_e64      op=0x0A1 pin vdst=0x7E in gfx1100..
insn v_cmpx_eq_f64_e64      op=0x0A2 pin vdst=0x7E in gfx1100..
insn v_cmpx_le_f64_e64      op=0x0A3 pin vdst=0x7E in gfx1100..
insn v_cmpx_gt_f64_e64      op=0x0A4 pin vdst=0x7E in gfx1100..
insn v_cmpx_lg_f64_e64      op=0x0A5 pin vdst=0x7E in gfx1100..
insn v_cmpx_ge_f64_e64      op=0x0A6 pin vdst=0x7E in gfx1100..
insn v_cmpx_o_f64_e64       op=0x0A7 pin vdst=0x7E in gfx1100..
insn v_cmpx_u_f64_e64       op=0x0A8 pin vdst=0x7E in gfx1100..
insn v_cmpx_nge_f64_e64     op=0x0A9 pin vdst=0x7E in gfx1100..
insn v_cmpx_nlg_f64_e64     op=0x0AA pin vdst=0x7E in gfx1100..
insn v_cmpx_ngt_f64_e64     op=0x0AB pin vdst=0x7E in gfx1100..
insn v_cmpx_nle_f64_e64     op=0x0AC pin vdst=0x7E in gfx1100..
insn v_cmpx_neq_f64_e64     op=0x0AD pin vdst=0x7E in gfx1100..
insn v_cmpx_nlt_f64_e64     op=0x0AE pin vdst=0x7E in gfx1100..
insn v_cmpx_t_f64_e64       op=0x0AF pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_lt_i16_e64      op=0x0B1 pin vdst=0x7E in gfx1100..
insn v_cmpx_eq_i16_e64      op=0x0B2 pin vdst=0x7E in gfx1100..
insn v_cmpx_le_i16_e64      op=0x0B3 pin vdst=0x7E in gfx1100..
insn v_cmpx_gt_i16_e64      op=0x0B4 pin vdst=0x7E in gfx1100..
insn v_cmpx_ne_i16_e64      op=0x0B5 pin vdst=0x7E in gfx1100..
insn v_cmpx_ge_i16_e64      op=0x0B6 pin vdst=0x7E in gfx1100..
insn v_cmpx_f_i32_e64       op=0x0C0 pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_lt_i32_e64      op=0x0C1 pin vdst=0x7E in gfx1100..
insn v_cmpx_eq_i32_e64      op=0x0C2 pin vdst=0x7E in gfx1100..
insn v_cmpx_le_i32_e64      op=0x0C3 pin vdst=0x7E in gfx1100..
insn v_cmpx_gt_i32_e64      op=0x0C4 pin vdst=0x7E in gfx1100..
insn v_cmpx_ne_i32_e64      op=0x0C5 pin vdst=0x7E in gfx1100..
insn v_cmpx_ge_i32_e64      op=0x0C6 pin vdst=0x7E in gfx1100..
insn v_cmpx_t_i32_e64       op=0x0C7 pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_f_u32_e64       op=0x0C8 pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_lt_u32_e64      op=0x0C9 pin vdst=0x7E in gfx1100..
insn v_cmpx_eq_u32_e64      op=0x0CA pin vdst=0x7E in gfx1100..
insn v_cmpx_le_u32_e64      op=0x0CB pin vdst=0x7E in gfx1100..
insn v_cmpx_gt_u32_e64      op=0x0CC pin vdst=0x7E in gfx1100..
insn v_cmpx_ne_u32_e64      op=0x0CD pin vdst=0x7E in gfx1100..
insn v_cmpx_ge_u32_e64      op=0x0CE pin vdst=0x7E in gfx1100..
insn v_cmpx_t_u32_e64       op=0x0CF pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_f_i64_e64       op=0x0D0 pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_lt_i64_e64      op=0x0D1 pin vdst=0x7E in gfx1100..
insn v_cmpx_eq_i64_e64      op=0x0D2 pin vdst=0x7E in gfx1100..
insn v_cmpx_le_i64_e64      op=0x0D3 pin vdst=0x7E in gfx1100..
insn v_cmpx_gt_i64_e64      op=0x0D4 pin vdst=0x7E in gfx1100..
insn v_cmpx_ne_i64_e64      op=0x0D5 pin vdst=0x7E in gfx1100..
insn v_cmpx_ge_i64_e64      op=0x0D6 pin vdst=0x7E in gfx1100..
insn v_cmpx_t_i64_e64       op=0x0D7 pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_f_u64_e64       op=0x0D8 pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_lt_u64_e64      op=0x0D9 pin vdst=0x7E in gfx1100..
insn v_cmpx_eq_u64_e64      op=0x0DA pin vdst=0x7E in gfx1100..
insn v_cmpx_le_u64_e64      op=0x0DB pin vdst=0x7E in gfx1100..
insn v_cmpx_gt_u64_e64      op=0x0DC pin vdst=0x7E in gfx1100..
insn v_cmpx_ne_u64_e64      op=0x0DD pin vdst=0x7E in gfx1100..
insn v_cmpx_ge_u64_e64      op=0x0DE pin vdst=0x7E in gfx1100..
insn v_cmpx_t_u64_e64       op=0x0DF pin vdst=0x7E in gfx1100..gfx1151
insn v_cmpx_class_f16_e64   op=0x0FD pin vdst=0x7E in gfx1100..
insn v_cmpx_class_f32_e64   op=0x0FE pin vdst=0x7E in gfx1100..
insn v_cmpx_class_f64_e64   op=0x0FF pin vdst=0x7E in gfx1100..
insn v_fmac_dx9_zero_f32_e64 op=0x106               in gfx1100..gfx1151
insn v_mul_dx9_zero_f32_e64 op=0x107               in gfx1100..
insn v_lshlrev_b32_e64      op=0x118               in gfx1100..
insn v_lshrrev_b32_e64      op=0x119               in gfx1100..
insn v_ashrrev_i32_e64      op=0x11A               in gfx1100..
insn v_cvt_pk_rtz_f16_f32_e64 op=0x12F               in gfx1100..
insn v_cvt_nearest_i32_f32_e64 op=0x18C               in gfx1100..
insn v_cvt_floor_i32_f32_e64 op=0x18D               in gfx1100..
insn v_clz_i32_u32_e64      op=0x1B9               in gfx1100..
insn v_ctz_i32_b32_e64      op=0x1BA               in gfx1100..
insn v_cls_i32_e64          op=0x1BB               in gfx1100..
insn v_not_b16_e64          op=0x1E9               in gfx1100..
insn v_cvt_i32_i16_e64      op=0x1EA               in gfx1100..
insn v_cvt_u32_u16_e64      op=0x1EB               in gfx1100..
insn v_fma_dx9_zero_f32     op=0x209               in gfx1100..
insn v_mad_i32_i24          op=0x20A               in gfx1100..
insn v_mad_u32_u24          op=0x20B               in gfx1100..
insn v_cubeid_f32           op=0x20C               in gfx1100..
insn v_cubesc_f32           op=0x20D               in gfx1100..
insn v_cubetc_f32           op=0x20E               in gfx1100..
insn v_cubema_f32           op=0x20F               in gfx1100..
insn v_bfe_u32              op=0x210               in gfx1100..
insn v_bfe_i32              op=0x211               in gfx1100..
insn v_bfi_b32              op=0x212               in gfx1100..
insn v_fma_f32              op=0x213               in gfx1100..
insn v_fma_f64              op=0x214               in gfx1100..
insn v_lerp_u8              op=0x215               in gfx1100..
insn v_alignbit_b32         op=0x216               in gfx1100..
insn v_alignbyte_b32        op=0x217               in gfx1100..
insn v_mullit_f32           op=0x218               in gfx1100..
insn v_min3_f32             op=0x219               in gfx1100..gfx1151
insn v_min3_i32             op=0x21A               in gfx1100..
insn v_min3_u32             op=0x21B               in gfx1100..
insn v_max3_f32             op=0x21C               in gfx1100..gfx1151
insn v_max3_i32             op=0x21D               in gfx1100..
insn v_max3_u32             op=0x21E               in gfx1100..
insn v_med3_f32             op=0x21F               in gfx1100..gfx1151
insn v_med3_i32             op=0x220               in gfx1100..
insn v_med3_u32             op=0x221               in gfx1100..
insn v_sad_u8               op=0x222               in gfx1100..
insn v_sad_hi_u8            op=0x223               in gfx1100..
insn v_sad_u16              op=0x224               in gfx1100..
insn v_sad_u32              op=0x225               in gfx1100..
insn v_cvt_pk_u8_f32        op=0x226               in gfx1100..
insn v_div_fixup_f32        op=0x227               in gfx1100..
insn v_div_fixup_f64        op=0x228               in gfx1100..
insn v_div_fmas_f32         op=0x237               in gfx1100..
insn v_div_fmas_f64         op=0x238               in gfx1100..
insn v_msad_u8              op=0x239               in gfx1100..
insn v_qsad_pk_u16_u8       op=0x23A               in gfx1100..
insn v_mqsad_pk_u16_u8      op=0x23B               in gfx1100..
insn v_mqsad_u32_u8         op=0x23D               in gfx1100..
insn v_xor3_b32             op=0x240               in gfx1100..
insn v_mad_u16              op=0x241               in gfx1100..
insn v_perm_b32             op=0x244               in gfx1100..
insn v_xad_u32              op=0x245               in gfx1100..
insn v_lshl_add_u32         op=0x246               in gfx1100..
insn v_add_lshl_u32         op=0x247               in gfx1100..
insn v_fma_f16              op=0x248               in gfx1100..
insn v_min3_f16             op=0x249               in gfx1100..gfx1151
insn v_min3_i16             op=0x24A               in gfx1100..
insn v_min3_u16             op=0x24B               in gfx1100..
insn v_max3_f16             op=0x24C               in gfx1100..gfx1151
insn v_max3_i16             op=0x24D               in gfx1100..
insn v_max3_u16             op=0x24E               in gfx1100..
insn v_med3_f16             op=0x24F               in gfx1100..gfx1151
insn v_med3_i16             op=0x250               in gfx1100..
insn v_med3_u16             op=0x251               in gfx1100..
insn v_mad_i16              op=0x253               in gfx1100..
insn v_div_fixup_f16        op=0x254               in gfx1100..
insn v_add3_u32             op=0x255               in gfx1100..
insn v_lshl_or_b32          op=0x256               in gfx1100..
insn v_and_or_b32           op=0x257               in gfx1100..
insn v_or3_b32              op=0x258               in gfx1100..
insn v_mad_u32_u16          op=0x259               in gfx1100..
insn v_mad_i32_i16          op=0x25A               in gfx1100..
insn v_permlane16_b32       op=0x25B               in gfx1100..
insn v_permlanex16_b32      op=0x25C               in gfx1100..
insn v_cndmask_b16          op=0x25D               in gfx1100..
insn v_maxmin_f32           op=0x25E               in gfx1100..gfx1151
insn v_minmax_f32           op=0x25F               in gfx1100..gfx1151
insn v_maxmin_f16           op=0x260               in gfx1100..gfx1151
insn v_minmax_f16           op=0x261               in gfx1100..gfx1151
insn v_maxmin_u32           op=0x262               in gfx1100..
insn v_minmax_u32           op=0x263               in gfx1100..
insn v_maxmin_i32           op=0x264               in gfx1100..
insn v_minmax_i32           op=0x265               in gfx1100..
insn v_dot2_f16_f16         op=0x266               in gfx1100..
insn v_dot2_bf16_bf16       op=0x267               in gfx1100..
insn v_cvt_pk_i16_f32       op=0x306               in gfx1100..
insn v_cvt_pk_u16_f32       op=0x307               in gfx1100..
insn v_cvt_pk_norm_i16_f16  op=0x312               in gfx1100..
insn v_cvt_pk_norm_u16_f16  op=0x313               in gfx1100..
insn v_ldexp_f32            op=0x31C               in gfx1100..
insn v_bfm_b32              op=0x31D               in gfx1100..
insn v_bcnt_u32_b32         op=0x31E               in gfx1100..
insn v_mbcnt_lo_u32_b32     op=0x31F               in gfx1100..
insn v_mbcnt_hi_u32_b32     op=0x320               in gfx1100..
insn v_cvt_pk_norm_i16_f32  op=0x321               in gfx1100..
insn v_cvt_pk_norm_u16_f32  op=0x322               in gfx1100..
insn v_cvt_pk_u16_u32       op=0x323               in gfx1100..
insn v_cvt_pk_i16_i32       op=0x324               in gfx1100..
insn v_sub_nc_i32           op=0x325               in gfx1100..
insn v_add_nc_i32           op=0x326               in gfx1100..
insn v_add_f64              op=0x327               in gfx1100..gfx1151
insn v_mul_f64              op=0x328               in gfx1100..gfx1151
insn v_min_f64              op=0x329               in gfx1100..gfx1151
insn v_max_f64              op=0x32A               in gfx1100..gfx1151
insn v_ldexp_f64            op=0x32B               in gfx1100..
insn v_mul_lo_u32           op=0x32C               in gfx1100..
insn v_mul_hi_u32           op=0x32D               in gfx1100..
insn v_mul_hi_i32           op=0x32E               in gfx1100..
insn v_trig_preop_f64       op=0x32F               in gfx1100..
insn v_lshlrev_b16          op=0x338               in gfx1100..
insn v_lshrrev_b16          op=0x339               in gfx1100..
insn v_ashrrev_i16          op=0x33A               in gfx1100..
insn v_lshlrev_b64          op=0x33C               in gfx1100..gfx1151
insn v_lshrrev_b64          op=0x33D               in gfx1100..
insn v_ashrrev_i64          op=0x33E               in gfx1100..
insn v_and_b16              op=0x362               in gfx1100..
insn v_or_b16               op=0x363               in gfx1100..
insn v_xor_b16              op=0x364               in gfx1100..

insn v_add_f64_e64          op=0x102               in gfx1200
insn v_mul_f64_e64          op=0x106               in gfx1200
insn v_min_num_f64_e64      op=0x10D               in gfx1200
insn v_max_num_f64_e64      op=0x10E               in gfx1200
insn v_min_num_f32_e64      op=0x115               in gfx1200
insn v_max_num_f32_e64      op=0x116               in gfx1200
insn v_lshlrev_b64_e64      op=0x11F               in gfx1200
insn v_min_num_f16_e64      op=0x130               in gfx1200
insn v_max_num_f16_e64      op=0x131               in gfx1200
insn v_cvt_f32_fp8_e64      op=0x1EC               in gfx1200
insn v_cvt_f32_bf8_e64      op=0x1ED               in gfx1200
insn v_cvt_pk_f32_fp8_e64   op=0x1EE               in gfx1200
insn v_cvt_pk_f32_bf8_e64   op=0x1EF               in gfx1200
insn v_min3_num_f32         op=0x229               in gfx1200
insn v_max3_num_f32         op=0x22A               in gfx1200
insn v_min3_num_f16         op=0x22B               in gfx1200
insn v_max3_num_f16         op=0x22C               in gfx1200
insn v_minimum3_f32         op=0x22D               in gfx1200
insn v_maximum3_f32         op=0x22E               in gfx1200
insn v_minimum3_f16         op=0x22F               in gfx1200
insn v_maximum3_f16         op=0x230               in gfx1200
insn v_med3_num_f32         op=0x231               in gfx1200
insn v_med3_num_f16         op=0x232               in gfx1200
insn v_minmax_num_f32       op=0x268               in gfx1200
insn v_maxmin_num_f32       op=0x269               in gfx1200
insn v_minmax_num_f16       op=0x26A               in gfx1200
insn v_maxmin_num_f16       op=0x26B               in gfx1200
insn v_minimummaximum_f32   op=0x26C               in gfx1200
insn v_maximumminimum_f32   op=0x26D               in gfx1200
insn v_minimummaximum_f16   op=0x26E               in gfx1200
insn v_maximumminimum_f16   op=0x26F               in gfx1200
insn v_s_exp_f32            op=0x280               in gfx1200
insn v_s_exp_f16            op=0x281               in gfx1200
insn v_s_log_f32            op=0x282               in gfx1200
insn v_s_log_f16            op=0x283               in gfx1200
insn v_s_rcp_f32            op=0x284               in gfx1200
insn v_s_rcp_f16            op=0x285               in gfx1200
insn v_s_rsq_f32            op=0x286               in gfx1200
insn v_s_rsq_f16            op=0x287               in gfx1200
insn v_s_sqrt_f32           op=0x288               in gfx1200
insn v_s_sqrt_f16           op=0x289               in gfx1200
insn v_permlane16_var_b32   op=0x30F               in gfx1200
insn v_permlanex16_var_b32  op=0x310               in gfx1200
insn v_minimum_f64          op=0x341               in gfx1200
insn v_maximum_f64          op=0x342               in gfx1200
insn v_minimum_f32          op=0x365               in gfx1200
insn v_maximum_f32          op=0x366               in gfx1200
insn v_minimum_f16          op=0x367               in gfx1200
insn v_maximum_f16          op=0x368               in gfx1200
insn v_cvt_pk_fp8_f32       op=0x369               in gfx1200
insn v_cvt_pk_bf8_f32       op=0x36A               in gfx1200
insn v_cvt_sr_fp8_f32       op=0x36B               in gfx1200
insn v_cvt_sr_bf8_f32       op=0x36C               in gfx1200
