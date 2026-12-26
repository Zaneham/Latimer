# Generated from llvm-mc by gen/mkspec.py. Do not edit.
# AMDGCN VOP1 under DPP: one source, permuted across the row.

isa     gcn
format  vop1dpp
width   64
match   31:25 = 0b0111111
match   8:0   = 0b011111010
source  llvm-mc

field   vdst    24:17
field   op      16:9
field   rowmsk  63:60
field   bankmsk 59:56
field   dppmod  55:52
field   bc      51
field   fi      50              in gfx1010..
field   rsv     50:49           in gfx900..gfx942
field   rsv     49              in gfx1010..
field   dppctl  48:40
field   vsrc0   39:32

insn v_mov_b32_dpp          op=0x01  in gfx900..
insn v_cvt_f32_i32_dpp      op=0x05  in gfx900..
insn v_cvt_f32_u32_dpp      op=0x06  in gfx900..
insn v_cvt_u32_f32_dpp      op=0x07  in gfx900..
insn v_cvt_i32_f32_dpp      op=0x08  in gfx900..
insn v_cvt_f16_f32_dpp      op=0x0A  in gfx900..
insn v_cvt_f32_f16_dpp      op=0x0B  in gfx900..
insn v_cvt_rpi_i32_f32_dpp  op=0x0C  in gfx900..gfx1030
insn v_cvt_flr_i32_f32_dpp  op=0x0D  in gfx900..gfx1030
insn v_cvt_off_f32_i4_dpp   op=0x0E  in gfx900..
insn v_cvt_f32_ubyte0_dpp   op=0x11  in gfx900..
insn v_cvt_f32_ubyte1_dpp   op=0x12  in gfx900..
insn v_cvt_f32_ubyte2_dpp   op=0x13  in gfx900..
insn v_cvt_f32_ubyte3_dpp   op=0x14  in gfx900..
insn v_fract_f32_dpp        op=0x1B  in gfx900..gfx942
insn v_trunc_f32_dpp        op=0x1C  in gfx900..gfx942
insn v_ceil_f32_dpp         op=0x1D  in gfx900..gfx942
insn v_rndne_f32_dpp        op=0x1E  in gfx900..gfx942
insn v_floor_f32_dpp        op=0x1F  in gfx900..gfx942
insn v_exp_f32_dpp          op=0x20  in gfx900..gfx942
insn v_log_f32_dpp          op=0x21  in gfx900..gfx942
insn v_rcp_f32_dpp          op=0x22  in gfx900..gfx942
insn v_rcp_iflag_f32_dpp    op=0x23  in gfx900..gfx942
insn v_rsq_f32_dpp          op=0x24  in gfx900..gfx942
insn v_sqrt_f32_dpp         op=0x27  in gfx900..gfx942
insn v_sin_f32_dpp          op=0x29  in gfx900..gfx942
insn v_cos_f32_dpp          op=0x2A  in gfx900..gfx942
insn v_not_b32_dpp          op=0x2B  in gfx900..gfx942
insn v_bfrev_b32_dpp        op=0x2C  in gfx900..gfx942
insn v_ffbh_u32_dpp         op=0x2D  in gfx900..gfx942
insn v_ffbl_b32_dpp         op=0x2E  in gfx900..gfx942
insn v_ffbh_i32_dpp         op=0x2F  in gfx900..gfx942
insn v_frexp_exp_i32_f32_dpp op=0x33  in gfx900..gfx942
insn v_frexp_mant_f32_dpp   op=0x34  in gfx900..gfx942
insn v_screen_partition_4se_b32_dpp op=0x37  in gfx900..gfx942
insn v_cvt_f16_u16_dpp      op=0x39  in gfx900..gfx942
insn v_cvt_f16_i16_dpp      op=0x3A  in gfx900..gfx942
insn v_cvt_u16_f16_dpp      op=0x3B  in gfx900..gfx942
insn v_cvt_i16_f16_dpp      op=0x3C  in gfx900..gfx942
insn v_rcp_f16_dpp          op=0x3D  in gfx900..gfx942
insn v_sqrt_f16_dpp         op=0x3E  in gfx900..gfx942
insn v_rsq_f16_dpp          op=0x3F  in gfx900..gfx942
insn v_log_f16_dpp          op=0x40  in gfx900..gfx942
insn v_exp_f16_dpp          op=0x41  in gfx900..gfx942
insn v_frexp_mant_f16_dpp   op=0x42  in gfx900..gfx942
insn v_frexp_exp_i16_f16_dpp op=0x43  in gfx900..gfx942
insn v_floor_f16_dpp        op=0x44  in gfx900..gfx942
insn v_ceil_f16_dpp         op=0x45  in gfx900..gfx942
insn v_trunc_f16_dpp        op=0x46  in gfx900..gfx942
insn v_rndne_f16_dpp        op=0x47  in gfx900..gfx942
insn v_fract_f16_dpp        op=0x48  in gfx900..gfx942
insn v_sin_f16_dpp          op=0x49  in gfx900..gfx942
insn v_cos_f16_dpp          op=0x4A  in gfx900..gfx942
insn v_exp_legacy_f32_dpp   op=0x4B  in gfx900..gfx942
insn v_log_legacy_f32_dpp   op=0x4C  in gfx900..gfx942
insn v_cvt_norm_i16_f16_dpp op=0x4D  in gfx900..gfx942
insn v_cvt_norm_u16_f16_dpp op=0x4E  in gfx900..gfx942
insn v_sat_pk_u8_i16_dpp    op=0x4F  in gfx900..gfx942

insn v_cvt_i32_f64_dpp      op=0x03  in gfx90a..gfx942
insn v_cvt_f64_i32_dpp      op=0x04  in gfx90a..gfx942
insn v_cvt_f32_f64_dpp      op=0x0F  in gfx90a..gfx942
insn v_cvt_f64_f32_dpp      op=0x10  in gfx90a..gfx942
insn v_cvt_u32_f64_dpp      op=0x15  in gfx90a..gfx942
insn v_cvt_f64_u32_dpp      op=0x16  in gfx90a..gfx942
insn v_trunc_f64_dpp        op=0x17  in gfx90a..gfx942
insn v_ceil_f64_dpp         op=0x18  in gfx90a..gfx942
insn v_rndne_f64_dpp        op=0x19  in gfx90a..gfx942
insn v_floor_f64_dpp        op=0x1A  in gfx90a..gfx942
insn v_rcp_f64_dpp          op=0x25  in gfx90a..gfx942
insn v_rsq_f64_dpp          op=0x26  in gfx90a..gfx942
insn v_sqrt_f64_dpp         op=0x28  in gfx90a..gfx942
insn v_frexp_exp_i32_f64_dpp op=0x30  in gfx90a..gfx942
insn v_frexp_mant_f64_dpp   op=0x31  in gfx90a..gfx942
insn v_fract_f64_dpp        op=0x32  in gfx90a..gfx942

insn v_mov_b64_dpp          op=0x38  in gfx942
insn v_cvt_f32_fp8_dpp      op=0x54  in gfx942
insn v_cvt_f32_bf8_dpp      op=0x55  in gfx942
insn v_cvt_pk_f32_fp8_dpp   op=0x56  in gfx942
insn v_cvt_pk_f32_bf8_dpp   op=0x57  in gfx942

insn v_fract_f32_dpp        op=0x20  in gfx1010..
insn v_trunc_f32_dpp        op=0x21  in gfx1010..
insn v_ceil_f32_dpp         op=0x22  in gfx1010..
insn v_rndne_f32_dpp        op=0x23  in gfx1010..
insn v_floor_f32_dpp        op=0x24  in gfx1010..
insn v_exp_f32_dpp          op=0x25  in gfx1010..
insn v_log_f32_dpp          op=0x27  in gfx1010..
insn v_rcp_f32_dpp          op=0x2A  in gfx1010..
insn v_rcp_iflag_f32_dpp    op=0x2B  in gfx1010..
insn v_rsq_f32_dpp          op=0x2E  in gfx1010..
insn v_sqrt_f32_dpp         op=0x33  in gfx1010..
insn v_sin_f32_dpp          op=0x35  in gfx1010..
insn v_cos_f32_dpp          op=0x36  in gfx1010..
insn v_not_b32_dpp          op=0x37  in gfx1010..
insn v_bfrev_b32_dpp        op=0x38  in gfx1010..
insn v_ffbh_u32_dpp         op=0x39  in gfx1010..gfx1030
insn v_ffbl_b32_dpp         op=0x3A  in gfx1010..gfx1030
insn v_ffbh_i32_dpp         op=0x3B  in gfx1010..gfx1030
insn v_frexp_exp_i32_f32_dpp op=0x3F  in gfx1010..
insn v_frexp_mant_f32_dpp   op=0x40  in gfx1010..
insn v_movreld_b32_dpp      op=0x42  in gfx1010..
insn v_movrels_b32_dpp      op=0x43  in gfx1010..
insn v_movrelsd_b32_dpp     op=0x44  in gfx1010..
insn v_movrelsd_2_b32_dpp   op=0x48  in gfx1010..
insn v_cvt_f16_u16_dpp      op=0x50  in gfx1010..
insn v_cvt_f16_i16_dpp      op=0x51  in gfx1010..
insn v_cvt_u16_f16_dpp      op=0x52  in gfx1010..
insn v_cvt_i16_f16_dpp      op=0x53  in gfx1010..
insn v_rcp_f16_dpp          op=0x54  in gfx1010..
insn v_sqrt_f16_dpp         op=0x55  in gfx1010..
insn v_rsq_f16_dpp          op=0x56  in gfx1010..
insn v_log_f16_dpp          op=0x57  in gfx1010..
insn v_exp_f16_dpp          op=0x58  in gfx1010..
insn v_frexp_mant_f16_dpp   op=0x59  in gfx1010..
insn v_frexp_exp_i16_f16_dpp op=0x5A  in gfx1010..
insn v_floor_f16_dpp        op=0x5B  in gfx1010..
insn v_ceil_f16_dpp         op=0x5C  in gfx1010..
insn v_trunc_f16_dpp        op=0x5D  in gfx1010..
insn v_rndne_f16_dpp        op=0x5E  in gfx1010..
insn v_fract_f16_dpp        op=0x5F  in gfx1010..
insn v_sin_f16_dpp          op=0x60  in gfx1010..
insn v_cos_f16_dpp          op=0x61  in gfx1010..
insn v_sat_pk_u8_i16_dpp    op=0x62  in gfx1010..
insn v_cvt_norm_i16_f16_dpp op=0x63  in gfx1010..
insn v_cvt_norm_u16_f16_dpp op=0x64  in gfx1010..

insn v_cvt_nearest_i32_f32_dpp op=0x0C  in gfx1100..
insn v_cvt_floor_i32_f32_dpp op=0x0D  in gfx1100..
insn v_mov_b16_dpp          op=0x1C  in gfx1100..
insn v_clz_i32_u32_dpp      op=0x39  in gfx1100..
insn v_ctz_i32_b32_dpp      op=0x3A  in gfx1100..
insn v_cls_i32_dpp          op=0x3B  in gfx1100..
insn v_not_b16_dpp          op=0x69  in gfx1100..
insn v_cvt_i32_i16_dpp      op=0x6A  in gfx1100..
insn v_cvt_u32_u16_dpp      op=0x6B  in gfx1100..

insn v_cvt_f32_fp8_dpp      op=0x6C  in gfx1200
insn v_cvt_f32_bf8_dpp      op=0x6D  in gfx1200
