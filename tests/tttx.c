/*
 * tttx.c — Tensix decode.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_ttx.h"
#include "lt_why.h"
#include "ltfz.h"

static lt_tinst_t I;

static uint32_t fld(const char *n)
{
    for (uint32_t i = 0; i < I.nf && i < LT_MAX_TF; i++)
        if (strcmp(I.fnm[i], n) == 0) return I.fv[i];
    return 0xFFFFFFFFu;
}

static uint32_t enc(const lt_ti_t *e, uint32_t seed)
{
    uint32_t w = (uint32_t)e->op << 24;

    for (uint32_t i = 0; i < e->nf && i < LT_MAX_TF; i++) {
        const lt_tf_t *f = &lt_ttx_fld[e->fbase + i];
        uint32_t m = (1u << f->w) - 1u;
        w |= ((seed >> (i % 7u)) & m) << f->lo;
    }
    return w;
}

static uint32_t count(lt_tarch_t a)
{
    uint32_t n = 0;
    for (uint32_t op = 0; op < 256u; op++)
        if (lt_ttx_idx[(uint32_t)a * 256u + op] >= 0) n++;
    return n;
}

#define CHF(n, v) CHEQX(fld(n), (v))

/* ---- Tables ---- */

static void ttx01(void)
{
    CHEQI(count(LT_T_UNK), 0);
    CHEQI(count(LT_T_WORMHOLE), 128);
    CHEQI(count(LT_T_BLACKHOLE), 137);
    CHEQI(lt_ttx_insn, 128 + 137);
    for (uint32_t a = 1; a < (uint32_t)LT_T_COUNT; a++) {
        CHNE(lt_ttx_src[a], NULL);
        CHEQI(strncmp(lt_ttx_src[a], "tt-llk@", 7), 0);
    }
    PASS();
}
TH_REG("ttx", 1, "128 wormhole and 137 blackhole instructions, sourced", ttx01)

static void ttx02(void)
{
    for (uint32_t i = 0; i < lt_ttx_insn; i++) {
        const lt_ti_t *e = &lt_ttx_ins[i];
        uint32_t used = 0;
        CHECK(e->nf <= LT_MAX_TF);
        CHECK((uint32_t)e->fbase + e->nf <= lt_ttx_fldn);
        for (uint32_t k = 0; k < e->nf; k++) {
            const lt_tf_t *f = &lt_ttx_fld[e->fbase + k];
            uint32_t m = ((1u << f->w) - 1u) << f->lo;
            CHECK(f->w > 0u && (uint32_t)f->lo + f->w <= 24u);
            CHEQX(used & m, 0u);
            used |= m;
        }
    }
    PASS();
}
TH_REG("ttx", 2, "every field sits below the opcode and overlaps nothing", ttx02)

static void ttx03(void)
{
    for (uint32_t op = 0; op < 256u; op++) {
        int16_t w = lt_ttx_idx[(uint32_t)LT_T_WORMHOLE * 256u + op];
        int16_t b = lt_ttx_idx[(uint32_t)LT_T_BLACKHOLE * 256u + op];
        if (w >= 0 && b >= 0)
            CHSTR(lt_ttx_ins[w].mnem, lt_ttx_ins[b].mnem);
        if (w >= 0) CHECK(b >= 0);
    }
    PASS();
}
TH_REG("ttx", 3, "one opcode space: blackhole is a superset, nothing renumbered", ttx03)

/* ---- Hostile words ---- */

static void ttx04(void)
{
    static const uint32_t W[] = { 0x00000000u, 0xFFFFFFFFu };

    for (uint32_t a = 1; a < (uint32_t)LT_T_COUNT; a++) {
        for (uint32_t i = 0; i < 2u; i++) {
            int16_t k = lt_ttx_idx[a * 256u + (W[i] >> 24)];
            lt_res_t r = lt_tdec(&I, W[i], (lt_tarch_t)a);
            if (k < 0) {
                CHEQI(r, LT_EHOLE);
                CHEQ(I.mnem, NULL);
            } else {
                CHEQI(r, LT_OK);
                CHSTR(I.mnem, lt_ttx_ins[k].mnem);
            }
        }
    }
    CHEQI(lt_ttx_idx[(uint32_t)LT_T_WORMHOLE * 256u], -1);
    CHEQI(lt_ttx_idx[(uint32_t)LT_T_BLACKHOLE * 256u + 255u], -1);
    PASS();
}
TH_REG("ttx", 4, "all-zero and all-ones words are holes on both", ttx04)

static void ttx05(void)
{
    CHEQI(lt_tdec(&I, 0x02000000u, LT_T_UNK), LT_EISA);
    CHEQ(I.mnem, NULL);
    CHEQI(lt_tdec(&I, 0x02000000u, LT_T_COUNT), LT_EISA);
    CHEQI(lt_tdec(&I, 0x02000000u, (lt_tarch_t)0x7FFFFFFF), LT_EISA);
    CHEQI(lt_tdec(&I, 0x02000000u, (lt_tarch_t)-1), LT_EISA);
    CHEQI(lt_tdec(&I, 0x02000000u, LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "NOP");
    CHEQI(I.nf, 0);
    PASS();
}
TH_REG("ttx", 5, "unknown architecture is LT_EISA, not a lookup", ttx05)

static void ttx06(void)
{
    CHEQI(lt_tdec(&I, 0x97000000u, LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(lt_tdec(&I, 0xA7000000u, LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(lt_tdec(&I, 0xB8000000u, LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(lt_tdec(&I, 0x05000000u, LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(lt_tdec(&I, 0x0C000000u, LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(lt_tdec(&I, 0x96000000u, LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(lt_tdec(&I, 0x98000000u, LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(lt_tdec(&I, 0x99000000u, LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(lt_tdec(&I, 0xB7000000u, LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(lt_tdec(&I, 0x97000000u, LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "SFPGT");
    CHEQI(lt_tdec(&I, 0xB8000000u, LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "CFGSHIFTMASK");
    CHEQI(lt_tdec(&I, 0x05000000u, LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "RESOURCEDECL");
    PASS();
}
TH_REG("ttx", 6, "the nine blackhole-only opcodes are holes on wormhole", ttx06)

/* ---- Round trip ---- */

static void trip(lt_tarch_t a, uint32_t seed)
{
    for (uint32_t op = 0; op < 256u; op++) {
        int16_t k = lt_ttx_idx[(uint32_t)a * 256u + op];
        if (k < 0) continue;

        const lt_ti_t *e = &lt_ttx_ins[k];
        uint32_t w = enc(e, seed);

        CHEQI(lt_tdec(&I, w, a), LT_OK);
        CHSTR(I.mnem, e->mnem);
        CHEQI(I.op, op);
        CHEQI(I.nf, e->nf);
        for (uint32_t i = 0; i < e->nf; i++) {
            const lt_tf_t *f = &lt_ttx_fld[e->fbase + i];
            CHSTR(I.fnm[i], f->name);
            CHEQX(I.fv[i], (seed >> (i % 7u)) & ((1u << f->w) - 1u));
        }
    }
    PASS();
}

static void ttx07(void) { trip(LT_T_WORMHOLE,  0x00A5C3E1u); }
TH_REG("ttx", 7, "wormhole: decode(encode(x)) recovers every field", ttx07)

static void ttx08(void) { trip(LT_T_BLACKHOLE, 0x00A5C3E1u); }
TH_REG("ttx", 8, "blackhole: decode(encode(x)) recovers every field", ttx08)

static void ttx09(void) { trip(LT_T_WORMHOLE, 0xFFFFFFFFu); trip(LT_T_BLACKHOLE, 0xFFFFFFFFu); }
TH_REG("ttx", 9, "every field saturated still round-trips", ttx09)

/* ---- tt-llk macros, wormhole ---- */
/* From TT-metal's own repository. Validates the decoder against the
   compiler's own macro definitions,  This is not a reverse-engineered guess. */

#define TT_OP(o, p) (((uint32_t)(o) << 24) + (uint32_t)(p))

#define TT_OP_ELWADD(clear_dvalid, dest_accum_en, instr_mod19, addr_mode, dst) \
    TT_OP(0x28, (((clear_dvalid) << 22) + ((dest_accum_en) << 21) + ((instr_mod19) << 19) + ((addr_mode) << 15) + ((dst) << 0)))
#define TT_OP_ELWMUL(clear_dvalid, dest_accum_en, instr_mod19, addr_mode, dst) \
    TT_OP(0x27, (((clear_dvalid) << 22) + ((dest_accum_en) << 21) + ((instr_mod19) << 19) + ((addr_mode) << 15) + ((dst) << 0)))
#define TT_OP_ELWSUB(clear_dvalid, dest_accum_en, instr_mod19, addr_mode, dst) \
    TT_OP(0x30, (((clear_dvalid) << 22) + ((dest_accum_en) << 21) + ((instr_mod19) << 19) + ((addr_mode) << 15) + ((dst) << 0)))
#define TT_OP_MVMUL(clear_dvalid, instr_mod19, addr_mode, dst) \
    TT_OP(0x26, (((clear_dvalid) << 22) + ((instr_mod19) << 19) + ((addr_mode) << 15) + ((dst) << 0)))
#define TT_OP_DOTPV(clear_dvalid, dest_accum_en, instr_mod19, addr_mode, dst) \
    TT_OP(0x29, (((clear_dvalid) << 22) + ((dest_accum_en) << 21) + ((instr_mod19) << 19) + ((addr_mode) << 15) + ((dst) << 0)))
#define TT_OP_GMPOOL(clear_dvalid, instr_mod19, addr_mode, max_pool_index_en, dst) \
    TT_OP(0x33, (((clear_dvalid) << 22) + ((instr_mod19) << 19) + ((addr_mode) << 15) + ((max_pool_index_en) << 14) + ((dst) << 0)))
#define TT_OP_ZEROACC(clear_mode, AddrMode, dst)    TT_OP(0x10, (((clear_mode) << 19) + ((AddrMode) << 15) + ((dst) << 0)))
#define TT_OP_SETRWC(clear_ab_vld, rwc_cr, rwc_d, rwc_b, rwc_a, BitMask) \
    TT_OP(0x37, (((clear_ab_vld) << 22) + ((rwc_cr) << 18) + ((rwc_d) << 14) + ((rwc_b) << 10) + ((rwc_a) << 6) + ((BitMask) << 0)))
#define TT_OP_INCRWC(rwc_cr, rwc_d, rwc_b, rwc_a) TT_OP(0x38, (((rwc_cr) << 18) + ((rwc_d) << 14) + ((rwc_b) << 10) + ((rwc_a) << 6)))
#define TT_OP_STALLWAIT(stall_res, wait_res)    TT_OP(0xa2, (((stall_res) << 15) + ((wait_res) << 0)))
#define TT_OP_SEMWAIT(stall_res, sem_sel, wait_sem_cond) TT_OP(0xa6, (((stall_res) << 15) + ((sem_sel) << 2) + ((wait_sem_cond) << 0)))
#define TT_OP_SEMPOST(sem_sel)    TT_OP(0xa4, (((sem_sel) << 2)))
#define TT_OP_ATGETM(mutex_index)    TT_OP(0xa0, (((mutex_index) << 0)))
#define TT_OP_SETC16(setc16_reg, setc16_value)    TT_OP(0xb2, (((setc16_reg) << 16) + ((setc16_value) << 0)))
#define TT_OP_RMWCIB0(Mask, Data, CfgRegAddr)    TT_OP(0xb3, (((Mask) << 16) + ((Data) << 8) + ((CfgRegAddr) << 0)))
#define TT_OP_SETDMAREG(Payload_SigSelSize, Payload_SigSel, SetSignalsMode, RegIndex16b) \
    TT_OP(0x45, (((Payload_SigSelSize) << 22) + ((Payload_SigSel) << 8) + ((SetSignalsMode) << 7) + ((RegIndex16b) << 0)))
#define TT_OP_ADDDMAREG(OpBisConst, ResultRegIndex, OpBRegIndex, OpARegIndex) \
    TT_OP(0x58, (((OpBisConst) << 23) + ((ResultRegIndex) << 12) + ((OpBRegIndex) << 6) + ((OpARegIndex) << 0)))
#define TT_OP_XMOV(Mov_block_selection, Last)    TT_OP(0x40, (((Mov_block_selection) << 23) + ((Last) << 0)))
#define TT_OP_MOP(mop_type, loop_count, zmask_lo16)    TT_OP(0x01, (((mop_type) << 23) + ((loop_count) << 16) + ((zmask_lo16) << 0)))
#define TT_OP_REPLAY(start_idx, len, execute_while_loading, load_mode) \
    TT_OP(0x04, (((start_idx) << 14) + ((len) << 4) + ((execute_while_loading) << 1) + ((load_mode) << 0)))
#define TT_OP_NOP TT_OP(0x02, 0)
#define TT_OP_UNPACR(Unpack_block_selection, AddrMode, CfgContextCntInc, CfgContextId, AddrCntContextId, OvrdThreadId, SetDatValid, rareb_en, ZeroWrite2, AutoIncContextID, RowSearch, SearchCacheFlush, Last) \
    TT_OP(0x42, (((Unpack_block_selection) << 23) + ((AddrMode) << 15) + ((CfgContextCntInc) << 13) + ((CfgContextId) << 10) + ((AddrCntContextId) << 8) + \
                 ((OvrdThreadId) << 7) + ((SetDatValid) << 6) + ((rareb_en) << 5) + ((ZeroWrite2) << 4) + ((AutoIncContextID) << 3) + ((RowSearch) << 2) + \
                 ((SearchCacheFlush) << 1) + ((Last) << 0)))
#define TT_OP_PACR(AddrMode, ZeroWrite, PackSel, OvrdThreadId, Concat, Flush, Last) \
    TT_OP(0x41, (((AddrMode) << 15) + ((ZeroWrite) << 12) + ((PackSel) << 8) + ((OvrdThreadId) << 7) + ((Concat) << 4) + ((Flush) << 1) + ((Last) << 0)))
#define TT_OP_MOVB2D(dest_32b_lo, src, addr_mode, instr_mod, dst) \
    TT_OP(0x13, (((dest_32b_lo) << 23) + ((src) << 17) + ((addr_mode) << 15) + ((instr_mod) << 12) + ((dst) << 0)))
#define TT_OP_SFPLOAD(lreg_ind, instr_mod0, sfpu_addr_mode, dest_reg_addr) \
    TT_OP(0x70, (((lreg_ind) << 20) + ((instr_mod0) << 16) + ((sfpu_addr_mode) << 14) + ((dest_reg_addr) << 0)))
#define TT_OP_SFPSTORE(lreg_ind, instr_mod0, sfpu_addr_mode, dest_reg_addr) \
    TT_OP(0x72, (((lreg_ind) << 20) + ((instr_mod0) << 16) + ((sfpu_addr_mode) << 14) + ((dest_reg_addr) << 0)))
#define TT_OP_SFPLOADI(lreg_ind, instr_mod0, imm16)    TT_OP(0x71, (((lreg_ind) << 20) + ((instr_mod0) << 16) + ((imm16) << 0)))
#define TT_OP_SFPMAD(lreg_src_a, lreg_src_b, lreg_src_c, lreg_dest, instr_mod1) \
    TT_OP(0x84, (((lreg_src_a) << 16) + ((lreg_src_b) << 12) + ((lreg_src_c) << 8) + ((lreg_dest) << 4) + ((instr_mod1) << 0)))
#define TT_OP_SFPADD(lreg_src_a, lreg_src_b, lreg_src_c, lreg_dest, instr_mod1) \
    TT_OP(0x85, (((lreg_src_a) << 16) + ((lreg_src_b) << 12) + ((lreg_src_c) << 8) + ((lreg_dest) << 4) + ((instr_mod1) << 0)))

static void ttx10(void)
{
    CHEQI(lt_tdec(&I, TT_OP_ELWADD(3, 1, 2, 5, 0x123), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "ELWADD");
    CHF("clear_dvalid", 3); CHF("dest_accum_en", 1); CHF("instr_mod19", 2);
    CHF("addr_mode", 5);    CHF("dst", 0x123);
    CHEQI(lt_tdec(&I, TT_OP_ELWMUL(1, 0, 3, 2, 0x3FF), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "ELWMUL");
    CHF("clear_dvalid", 1); CHF("dest_accum_en", 0); CHF("instr_mod19", 3);
    CHF("addr_mode", 2);    CHF("dst", 0x3FF);
    CHEQI(lt_tdec(&I, TT_OP_ELWSUB(2, 1, 0, 7, 0x040), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "ELWSUB");
    CHF("clear_dvalid", 2); CHF("addr_mode", 7); CHF("dst", 0x040);
    CHEQI(lt_tdec(&I, TT_OP_MVMUL(1, 2, 3, 0x200), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "MVMUL");
    CHF("clear_dvalid", 1); CHF("instr_mod19", 2); CHF("addr_mode", 3); CHF("dst", 0x200);
    CHEQI(lt_tdec(&I, TT_OP_DOTPV(0, 1, 1, 4, 0x0F0), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "DOTPV");
    CHF("dest_accum_en", 1); CHF("instr_mod19", 1); CHF("addr_mode", 4); CHF("dst", 0x0F0);
    CHEQI(lt_tdec(&I, TT_OP_GMPOOL(3, 5, 1, 1, 0x011), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "GMPOOL");
    CHF("clear_dvalid", 3); CHF("instr_mod19", 5); CHF("addr_mode", 1);
    CHF("max_pool_index_en", 1); CHF("dst", 0x011);
    CHEQI(lt_tdec(&I, TT_OP_ZEROACC(0x1F, 9, 0x7FFF), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "ZEROACC");
    CHF("clear_mode", 0x1F); CHF("AddrMode", 9); CHF("dst", 0x7FFF);
    PASS();
}
TH_REG("ttx", 10, "matrix unit words from the tt-llk macros", ttx10)

static void ttx11(void)
{
    CHEQI(lt_tdec(&I, TT_OP_SETRWC(3, 0xA, 0xF, 0x5, 0xA, 0x3C), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SETRWC");
    CHF("clear_ab_vld", 3); CHF("rwc_cr", 0xA);  CHF("rwc_d", 0xF);
    CHF("rwc_b", 0x5);      CHF("rwc_a", 0xA);   CHF("BitMask", 0x3C);
    CHEQI(lt_tdec(&I, TT_OP_INCRWC(0x15, 1, 2, 3), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "INCRWC");
    CHF("rwc_cr", 0x15); CHF("rwc_d", 1); CHF("rwc_b", 2); CHF("rwc_a", 3);
    CHEQI(lt_tdec(&I, TT_OP_STALLWAIT(0x1FF, 0x7FFF), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "STALLWAIT");
    CHF("stall_res", 0x1FF); CHF("wait_res", 0x7FFF);
    CHEQI(lt_tdec(&I, TT_OP_SEMWAIT(0x040, 0x1234, 2), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SEMWAIT");
    CHF("stall_res", 0x040); CHF("sem_sel", 0x1234); CHF("wait_sem_cond", 2);
    CHEQI(lt_tdec(&I, TT_OP_SEMPOST(0x81), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SEMPOST");
    CHF("sem_sel", 0x81);
    CHEQI(lt_tdec(&I, TT_OP_ATGETM(0x123456), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "ATGETM");
    CHF("mutex_index", 0x123456);
    PASS();
}
TH_REG("ttx", 11, "counter and sync words from the tt-llk macros", ttx11)

static void ttx12(void)
{
    CHEQI(lt_tdec(&I, TT_OP_SETC16(0x5A, 0xBEEF), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SETC16");
    CHF("setc16_reg", 0x5A); CHF("setc16_value", 0xBEEF);
    CHEQI(lt_tdec(&I, TT_OP_RMWCIB0(0xF0, 0x3C, 0x81), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "RMWCIB0");
    CHF("Mask", 0xF0); CHF("Data", 0x3C); CHF("CfgRegAddr", 0x81);
    CHEQI(lt_tdec(&I, TT_OP_SETDMAREG(1, 0x2ABC, 1, 0x55), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SETDMAREG");
    CHF("Payload_SigSelSize", 1); CHF("Payload_SigSel", 0x2ABC);
    CHF("SetSignalsMode", 1);     CHF("RegIndex16b", 0x55);
    CHEQI(lt_tdec(&I, TT_OP_ADDDMAREG(1, 0x555, 0x2A, 0x15), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "ADDDMAREG");
    CHF("OpBisConst", 1); CHF("ResultRegIndex", 0x555);
    CHF("OpBRegIndex", 0x2A); CHF("OpARegIndex", 0x15);
    CHEQI(lt_tdec(&I, TT_OP_XMOV(1, 1), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "XMOV");
    CHF("Mov_block_selection", 1); CHF("Last", 1);
    CHEQI(lt_tdec(&I, TT_OP_MOP(1, 0x7F, 0xCAFE), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "MOP");
    CHF("mop_type", 1); CHF("loop_count", 0x7F); CHF("zmask_lo16", 0xCAFE);
    CHEQI(lt_tdec(&I, TT_OP_REPLAY(0x3FF, 0x155, 5, 1), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "REPLAY");
    CHF("start_idx", 0x3FF); CHF("len", 0x155);
    CHF("execute_while_loading", 5); CHF("load_mode", 1);
    CHEQI(lt_tdec(&I, TT_OP_NOP, LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "NOP");
    CHEQI(I.nf, 0);
    PASS();
}
TH_REG("ttx", 12, "config, GPR, mover and frontend words from the macros", ttx12)

static void ttx13(void)
{
    CHEQI(lt_tdec(&I, TT_OP_UNPACR(1, 0x55, 2, 5, 3, 1, 0, 1, 0, 1, 0, 1, 1),
                  LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "UNPACR");
    CHEQI(I.nf, 13);
    CHF("Unpack_block_selection", 1); CHF("AddrMode", 0x55);
    CHF("CfgContextCntInc", 2);       CHF("CfgContextId", 5);
    CHF("AddrCntContextId", 3);       CHF("OvrdThreadId", 1);
    CHF("SetDatValid", 0);            CHF("rareb_en", 1);
    CHF("ZeroWrite2", 0);             CHF("AutoIncContextID", 1);
    CHF("RowSearch", 0);              CHF("SearchCacheFlush", 1);
    CHF("Last", 1);
    CHEQI(lt_tdec(&I, TT_OP_PACR(0x1AA, 5, 0xC, 1, 5, 3, 1), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "PACR");
    CHEQI(I.nf, 7);
    CHF("AddrMode", 0x1AA); CHF("ZeroWrite", 5); CHF("PackSel", 0xC);
    CHF("OvrdThreadId", 1); CHF("Concat", 5);    CHF("Flush", 3); CHF("Last", 1);
    CHEQI(lt_tdec(&I, TT_OP_MOVB2D(1, 0x2A, 2, 5, 0xABC), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "MOVB2D");
    CHF("dest_32b_lo", 1); CHF("src", 0x2A); CHF("addr_mode", 2);
    CHF("instr_mod", 5);   CHF("dst", 0xABC);
    PASS();
}
TH_REG("ttx", 13, "unpacker, packer and move words from the macros", ttx13)

static void ttx14(void)
{
    CHEQI(lt_tdec(&I, TT_OP_SFPLOAD(7, 9, 2, 0x2ABC), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SFPLOAD");
    CHF("lreg_ind", 7); CHF("instr_mod0", 9); CHF("sfpu_addr_mode", 2);
    CHF("dest_reg_addr", 0x2ABC);
    CHEQI(lt_tdec(&I, TT_OP_SFPSTORE(0xF, 0, 3, 0x0001), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SFPSTORE");
    CHF("lreg_ind", 0xF); CHF("instr_mod0", 0); CHF("sfpu_addr_mode", 3);
    CHF("dest_reg_addr", 0x0001);
    CHEQI(lt_tdec(&I, TT_OP_SFPLOADI(3, 8, 0x3F80), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SFPLOADI");
    CHF("lreg_ind", 3); CHF("instr_mod0", 8); CHF("imm16", 0x3F80);
    CHEQI(lt_tdec(&I, TT_OP_SFPMAD(1, 2, 3, 4, 5), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SFPMAD");
    CHF("lreg_src_a", 1); CHF("lreg_src_b", 2); CHF("lreg_src_c", 3);
    CHF("lreg_dest", 4);  CHF("instr_mod1", 5);
    CHEQI(lt_tdec(&I, TT_OP_SFPADD(0xF, 0xE, 0xD, 0xC, 0xB), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SFPADD");
    CHF("lreg_src_a", 0xF); CHF("lreg_src_b", 0xE); CHF("lreg_src_c", 0xD);
    CHF("lreg_dest", 0xC);  CHF("instr_mod1", 0xB);
    PASS();
}
TH_REG("ttx", 14, "vector unit words from the tt-llk macros", ttx14)

/* ---- tt-llk macros, blackhole ---- */
/* From TT-metal's own repository for the Blackhole chip. Validates the decoder against the
   compiler's own macro definitions,  This isnot a reverse-engineered guess. */

#define BH_OP_ELWADD(clear_dvalid, dest_accum_en, instr_mod19, addr_mode, dst) \
    TT_OP(0x28, (((clear_dvalid) << 22) + ((dest_accum_en) << 21) + ((instr_mod19) << 19) + ((addr_mode) << 14) + ((dst) << 0)))
#define BH_OP_ZEROACC(clear_mode, use_32_bit_mode, clear_zero_flags, addr_mode, where) \
    TT_OP(0x10, (((clear_mode) << 19) + ((use_32_bit_mode) << 18) + ((clear_zero_flags) << 17) + ((addr_mode) << 14) + ((where) << 0)))
#define BH_OP_SFPLOAD(lreg_ind, instr_mod0, sfpu_addr_mode, dest_reg_addr) \
    TT_OP(0x70, (((lreg_ind) << 20) + ((instr_mod0) << 16) + ((sfpu_addr_mode) << 13) + ((dest_reg_addr) << 0)))
#define BH_OP_MOVB2D(dest_32b_lo, src, addr_mode, movb2d_instr_mod, dst) \
    TT_OP(0x13, (((dest_32b_lo) << 23) + ((src) << 17) + ((addr_mode) << 14) + ((movb2d_instr_mod) << 11) + ((dst) << 0)))
#define BH_OP_PACR(CfgContext, RowPadZero, DstAccessMode, AddrMode, AddrCntContext, ZeroWrite, ReadIntfSel, OvrdThreadId, Concat, CtxtCtrl, Flush, Last) \
    TT_OP(0x41, (((CfgContext) << 21) + ((RowPadZero) << 18) + ((DstAccessMode) << 17) + ((AddrMode) << 15) + ((AddrCntContext) << 13) + ((ZeroWrite) << 12) + \
                 ((ReadIntfSel) << 8) + ((OvrdThreadId) << 7) + ((Concat) << 4) + ((CtxtCtrl) << 2) + ((Flush) << 1) + ((Last) << 0)))
#define BH_OP_SFPGT(imm12_math, lreg_c, lreg_dest, instr_mod1) TT_OP(0x97, (((imm12_math) << 12) + ((lreg_c) << 8) + ((lreg_dest) << 4) + ((instr_mod1) << 0)))
#define BH_OP_STREAMWAIT(stall_res, target_value, target_sel, wait_stream_sel) \
    TT_OP(0xa7, (((stall_res) << 15) + ((target_value) << 4) + ((target_sel) << 3) + ((wait_stream_sel) << 0)))
#define BH_OP_CFGSHIFTMASK(disable_mask_on_old_val, operation, mask_width, right_cshift_amt, scratch_sel, CfgReg) \
    TT_OP(0xb8, (((disable_mask_on_old_val) << 23) + ((operation) << 20) + ((mask_width) << 15) + ((right_cshift_amt) << 10) + ((scratch_sel) << 8) + \
                 ((CfgReg) << 0)))
#define BH_OP_RESOURCEDECL(linger_time, resources, op_class) TT_OP(0x05, (((linger_time) << 13) + ((resources) << 4) + ((op_class) << 0)))

static void ttx15(void)
{
    CHEQI(lt_tdec(&I, BH_OP_ELWADD(3, 1, 2, 0x15, 0x123), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "ELWADD");
    CHF("clear_dvalid", 3); CHF("dest_accum_en", 1); CHF("instr_mod19", 2);
    CHF("addr_mode", 0x15); CHF("dst", 0x123);
    CHEQI(lt_tdec(&I, TT_OP_ELWADD(3, 1, 2, 5, 0x123), LT_T_BLACKHOLE), LT_OK);
    CHF("addr_mode", 0x0A); CHF("dst", 0x123);
    CHEQI(lt_tdec(&I, BH_OP_ZEROACC(0x1F, 1, 0, 5, 0x2ABC), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "ZEROACC");
    CHF("clear_mode", 0x1F); CHF("use_32_bit_mode", 1); CHF("clear_zero_flags", 0);
    CHF("addr_mode", 5);     CHF("where", 0x2ABC);
    CHEQI(lt_tdec(&I, BH_OP_SFPLOAD(7, 9, 6, 0x1ABC), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "SFPLOAD");
    CHF("lreg_ind", 7); CHF("instr_mod0", 9); CHF("sfpu_addr_mode", 6);
    CHF("dest_reg_addr", 0x1ABC);
    CHEQI(lt_tdec(&I, BH_OP_MOVB2D(1, 0x2A, 5, 6, 0x5BC), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "MOVB2D");
    CHF("dest_32b_lo", 1); CHF("src", 0x2A); CHF("addr_mode", 5);
    CHF("movb2d_instr_mod", 6); CHF("dst", 0x5BC);
    CHEQI(lt_tdec(&I, BH_OP_PACR(5, 6, 1, 2, 3, 1, 0xA, 1, 5, 2, 1, 1), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "PACR");
    CHEQI(I.nf, 12);
    CHF("CfgContext", 5);   CHF("RowPadZero", 6);  CHF("DstAccessMode", 1);
    CHF("AddrMode", 2);     CHF("AddrCntContext", 3); CHF("ZeroWrite", 1);
    CHF("ReadIntfSel", 0xA); CHF("OvrdThreadId", 1); CHF("Concat", 5);
    CHF("CtxtCtrl", 2);     CHF("Flush", 1);       CHF("Last", 1);
    PASS();
}
TH_REG("ttx", 15, "blackhole moved addr_mode down a bit and reworked PACR", ttx15)

static void ttx16(void)
{
    CHEQI(lt_tdec(&I, BH_OP_SFPGT(0xABC, 3, 4, 5), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "SFPGT");
    CHF("imm12_math", 0xABC); CHF("lreg_c", 3); CHF("lreg_dest", 4); CHF("instr_mod1", 5);
    CHEQI(lt_tdec(&I, BH_OP_STREAMWAIT(0x1FF, 0x555, 1, 5), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "STREAMWAIT");
    CHF("stall_res", 0x1FF); CHF("target_value", 0x555);
    CHF("target_sel", 1);    CHF("wait_stream_sel", 5);
    CHEQI(lt_tdec(&I, BH_OP_CFGSHIFTMASK(1, 5, 0x1F, 0x0A, 2, 0xC3), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "CFGSHIFTMASK");
    CHF("disable_mask_on_old_val", 1); CHF("operation", 5); CHF("mask_width", 0x1F);
    CHF("right_cshift_amt", 0x0A);     CHF("scratch_sel", 2); CHF("CfgReg", 0xC3);
    CHEQI(lt_tdec(&I, BH_OP_RESOURCEDECL(0x555, 0x1AA, 9), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "RESOURCEDECL");
    CHF("linger_time", 0x555); CHF("resources", 0x1AA); CHF("op_class", 9);
    PASS();
}
TH_REG("ttx", 16, "blackhole-only words from the tt-llk macros", ttx16)

/* ---- Lowering ---- */

static lt_blk_t  B;
static lt_vmap_t VM;
static lt_tlw_t  G;

static uint32_t s1(uint32_t op, uint32_t imm12, uint32_t c, uint32_t d,
                   uint32_t m)
{
    return TT_OP(op, ((imm12) << 12) + ((c) << 8) + ((d) << 4) + (m));
}

static void lini(lt_tarch_t a)
{
    lt_bini(&B);
    lt_vini(&VM);
    lt_tlini(&G, &B, &VM, a);
    lt_wclr();
}

static lt_res_t lstep(uint32_t w, lt_tarch_t a)
{
    if (lt_tdec(&I, w, a) != LT_OK) return LT_EBAD;
    return lt_tlem(&G, &I, 0u);
}

static lt_res_t low(uint32_t w, lt_tarch_t a)
{
    lini(a);
    return lstep(w, a);
}

static uint32_t code(void)
{
    return lt_wn() > 0u ? lt_wat(0)->code : 0u;
}

static int known(const char *m)
{
    for (uint32_t a = 1; a < (uint32_t)LT_T_COUNT; a++)
        for (uint32_t o = 0; o < 256u; o++) {
            int16_t x = lt_ttx_idx[a * 256u + o];
            if (x >= 0 && strcmp(lt_ttx_ins[x].mnem, m) == 0) return 1;
        }
    return 0;
}

static void ttx17(void)
{
    CHNE(lt_ttx_lsrc, NULL);
    CHEQI(strncmp(lt_ttx_lsrc, "tt-isa-documentation@", 21), 0);
    CHECK(lt_ttx_lrulen > 0u);
    for (uint32_t k = 0; k < lt_ttx_lrulen; k++) {
        const lt_lrule_t *r = &lt_ttx_lrule[k];

        CHECK(r->nstep <= LT_MAX_LSTEP);
        CHECK(r->nstep > 0u || r->why != 0u);
        CHECK(r->ity < LT_IT_COUNT);
        CHECK(known(r->base));
        for (uint32_t j = 0; j < r->nstep; j++) {
            const lt_lstep_t *s = &lt_ttx_lstep[r->step + j];

            CHECK(s->op < lt_ir_opn);
            CHEQI(s->na, lt_ir_ops[s->op].arity);
        }
    }
    PASS();
}
TH_REG("ttx", 17, "every rule names a real op, arity and mnemonic", ttx17)

static void ttx18(void)
{
    CHEQI(low(TT_OP_SFPMAD(1, 2, 3, 4, 0), LT_T_WORMHOLE), LT_OK);
    CHEQI(B.nins, 1);
    CHEQI(B.ins[0].op, LT_IR_FMA);
    CHEQI(B.ins[0].na, 4);

    CHEQI(low(TT_OP_SFPMAD(1, 2, 3, 4, 1), LT_T_WORMHOLE), LT_OK);
    CHEQI(B.nins, 2);
    CHEQI(B.ins[0].op, LT_IR_FNEG);
    CHEQI(B.ins[1].op, LT_IR_FMA);

    CHEQI(low(TT_OP_SFPADD(10, 2, 3, 4, 0), LT_T_WORMHOLE), LT_OK);
    CHEQI(B.nins, 2);
    CHEQI(B.ins[0].op, LT_IR_CONST);
    CHEQX(B.ins[0].imm, 0x3F800000u);
    CHEQI(B.ins[1].op, LT_IR_FMA);

    CHEQI(low(TT_OP_SFPMAD(1, 2, 9, 4, 0) + (0x86u << 24) - (0x84u << 24),
              LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SFPMUL");
    CHEQI(B.nins, 2);
    CHEQI(B.ins[0].op, LT_IR_CONST);
    CHEQI(B.ins[0].imm, 0);
    PASS();
}
TH_REG("ttx", 18, "mad, add and mul are one fma, constants from LReg", ttx18)

static void ttx19(void)
{
    lini(LT_T_BLACKHOLE);
    CHEQI(lstep(s1(0x87, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(B.nins, 1);
    CHEQI(B.ins[0].op, LT_IR_PUSHEXEC);

    CHEQI(lstep(s1(0x7B, 0, 3, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "SFPSETCC");
    CHEQI(B.nins, 4);
    CHEQI(B.ins[1].op, LT_IR_CONST);
    CHEQI(B.ins[2].op, LT_IR_CMP);
    CHEQI(B.ins[3].op, LT_IR_ANDEXEC);
    CHEQI(G.nmask, 1);

    CHEQI(lstep(s1(0x8B, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "SFPCOMPC");
    CHEQI(B.nins, 6);
    CHEQI(B.ins[4].op, LT_IR_ELSEEXEC);
    CHEQI(B.ins[5].op, LT_IR_BNOT);
    CHEQI(G.nmask, 1);

    CHEQI(lstep(s1(0x7B, 0, 3, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(B.nins, 10);
    CHEQI(B.ins[8].op, LT_IR_ANDEXEC);
    CHEQI(B.ins[9].op, LT_IR_BAND);
    CHEQI(B.ins[9].a[1], B.ins[5].a[0]);

    CHEQI(lstep(s1(0x88, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "SFPPOPC");
    CHEQI(B.ins[10].op, LT_IR_POPEXEC);
    CHEQI(G.nmask, 0);
    CHEQI(G.cur, LT_V_NONE);
    PASS();
}
TH_REG("ttx", 19, "setcc is andexec, pushc and popc are the exec stack", ttx19)

static void ttx20(void)
{
    static const uint32_t W3[2] = {
        TT_OP_SFPLOAD(0, 0, 0, 0), TT_OP_SFPSTORE(0, 0, 0, 0)
    };
    static const uint32_t W2[6] = {
        TT_OP_MOP(1, 0x7F, 0xCAFE), TT_OP_REPLAY(0x3FF, 0x155, 5, 1),
        TT_OP_UNPACR(1, 0x55, 2, 5, 3, 1, 0, 1, 0, 1, 0, 1, 1),
        TT_OP_PACR(0x1AA, 5, 0xC, 1, 5, 3, 1),
        TT_OP_MVMUL(1, 2, 3, 0x200), TT_OP_ZEROACC(0x1F, 9, 0x7FFF)
    };
    static const uint32_t S[2] = { 0x73000000u, 0x95000000u };
    static const uint32_t N[4] = { 0x8A00000Au, 0x8C000000u, 0x94000000u,
                                   0x98000000u };
    static const uint16_t NW[4] = { LT_W_BADEXEC, LT_W_NOREG, LT_W_NOREG,
                                    LT_W_NOREG };

    for (uint32_t k = 0; k < 2u; k++) {
        CHEQI(low(W3[k], LT_T_WORMHOLE), LT_EHOLE);
        CHEQI(code(), LT_W_NOSTATE);
    }
    for (uint32_t k = 0; k < 6u; k++) {
        CHEQI(low(W2[k], LT_T_WORMHOLE), LT_EHOLE);
        CHEQI(code(), LT_W_NORULE);
    }
    for (uint32_t k = 0; k < 2u; k++) {
        CHEQI(low(S[k], LT_T_WORMHOLE), LT_EHOLE);
        CHEQI(code(), LT_W_NORULE);
    }
    for (uint32_t k = 0; k < 4u; k++) {
        CHEQI(low(N[k], LT_T_BLACKHOLE), LT_EHOLE);
        CHEQI(code(), NW[k]);
    }
    PASS();
}
TH_REG("ttx", 20, "the dataflow half refuses by name, and Dst says which field it lacks", ttx20)

static void ttx21(void)
{
    CHEQI(low(s1(0x7C, 0, 1, 12, 0), LT_T_BLACKHOLE), LT_EHOLE);
    CHSTR(I.mnem, "SFPMOV");
    CHEQI(code(), LT_W_FIELDVAL);

    CHEQI(low(TT_OP_SFPMAD(0x10, 2, 3, 4, 0), LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_FIELDVAL);

    CHEQI(low(s1(0x7C, 0, 1, 5, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(B.nins, 1);
    CHEQI(B.ins[0].op, LT_IR_MOV);

    CHEQI(low(s1(0x88, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_BADEXEC);
    PASS();
}
TH_REG("ttx", 21, "a bad register field and an unpaired pop refuse", ttx21)

static void ttx22(void)
{
    CHEQI(low(s1(0x7A, 3, 0, 5, 1), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SFPSHFT");
    CHEQI(B.ins[B.nins - 1u].op, LT_IR_BSHL);

    CHEQI(low(s1(0x7A, 0xFFD, 0, 5, 1), LT_T_WORMHOLE), LT_OK);
    CHEQI(B.ins[0].op, LT_IR_CONST);
    CHEQX(B.ins[0].imm, 0xFFFFFFFDu);
    CHEQI(B.ins[B.nins - 1u].op, LT_IR_BSHR);

    CHEQI(low(s1(0x7A, 0xFFD, 0, 5, 3), LT_T_BLACKHOLE), LT_OK);
    CHEQI(B.ins[B.nins - 1u].op, LT_IR_BSAR);

    CHEQI(low(s1(0x7A, 0, 2, 5, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(B.ins[B.nins - 1u].op, LT_IR_SEL);
    PASS();
}
TH_REG("ttx", 22, "the sign of the shift immediate picks the direction", ttx22)

static void ttx23(void)
{
    CHEQI(low(TT_OP_SFPLOADI(3, 0, 0x3F80), LT_T_WORMHOLE), LT_OK);
    CHEQI(B.nins, 3);
    CHEQX(B.ins[0].imm, 0x3F80u);
    CHEQI(B.ins[2].op, LT_IR_BSHL);

    CHEQI(low(TT_OP_SFPLOADI(3, 2, 0xBEEF), LT_T_WORMHOLE), LT_OK);
    CHEQI(B.nins, 2);
    CHEQI(B.ins[1].op, LT_IR_MOV);
    CHEQX(B.ins[0].imm, 0xBEEFu);

    CHEQI(low(TT_OP_SFPLOADI(3, 1, 0x3F80), LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_NORULE);

    CHEQI(low(s1(0x79, 0xFFF, 2, 1, 5), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SFPIADD");
    CHEQI(B.nins, 2);
    CHEQX(B.ins[0].imm, 0xFFFFFFFFu);
    CHEQI(B.ins[1].op, LT_IR_IADD);
    PASS();
}
TH_REG("ttx", 23, "loadi widens its immediate, iadd sign extends its own", ttx23)

/* ---- Running one lane of what came out ---- */

static uint32_t VV[LT_MAX_BVAL];

static uint32_t alu(uint32_t op, uint32_t p, uint32_t q, int *ok)
{
    if (op == (uint8_t)LT_IR_MOV)  return p;
    if (op == (uint8_t)LT_IR_BAND) return p & q;
    if (op == (uint8_t)LT_IR_BOR)  return p | q;
    if (op == (uint8_t)LT_IR_BXOR) return p ^ q;
    if (op == (uint8_t)LT_IR_BNOT) return ~p;
    if (op == (uint8_t)LT_IR_BSHL) return (q >= 32u) ? 0u : (p << q);
    if (op == (uint8_t)LT_IR_BSHR) return (q >= 32u) ? 0u : (p >> q);
    if (op == (uint8_t)LT_IR_BSAR)
        return (uint32_t)((int32_t)p >> ((q >= 32u) ? 31u : q));
    if (op == (uint8_t)LT_IR_IADD) return p + q;
    if (op == (uint8_t)LT_IR_ISUB) return p - q;
    if (op == (uint8_t)LT_IR_INEG) return (uint32_t)(-(int32_t)p);
    if (op == (uint8_t)LT_IR_IMAX)
        return ((int32_t)p > (int32_t)q) ? p : q;
    *ok = 0;
    return 0u;
}

static int evb(void)
{
    int ok = 1;

    for (uint32_t i = 0; i < B.nins; i++) {
        const lt_bin_t *n = &B.ins[i];
        uint32_t r;

        if (n->na == 0u || n->a[0] < 0) return 0;
        if (n->op == (uint8_t)LT_IR_CONST) r = (uint32_t)n->imm;
        else r = alu(n->op, (n->na > 1u) ? VV[n->a[1]] : 0u,
                     (n->na > 2u) ? VV[n->a[2]] : 0u, &ok);
        if (!ok) return 0;
        VV[n->a[0]] = r;
    }
    return 1;
}

static uint32_t lreg2(uint32_t w, lt_tarch_t a, uint32_t d0, uint32_t c0)
{
    int32_t d, c;

    if (low(w, a) != LT_OK) return 0xDEADBEEFu;
    d = lt_tlreg(&G, 1u);
    c = lt_tlreg(&G, 2u);
    if (d == LT_V_NONE || c == LT_V_NONE) return 0xDEADBEEFu;
    memset(VV, 0, sizeof VV);
    VV[d] = d0;
    VV[c] = c0;
    if (!evb()) return 0xDEADBEEFu;
    return VV[d];
}

/* ---- Inserting a field into an fp32 ---- */

static uint32_t msetsgn(uint32_t b, uint32_t c, uint32_t m, uint32_t im)
{
    uint32_t sign = (m & 1u) ? (im & 1u) : (b >> 31);

    return (sign << 31) | (((c >> 23) & 0xFFu) << 23) | (c & 0x7FFFFFu);
}

static uint32_t msetman(uint32_t b, uint32_t c, uint32_t m, uint32_t im)
{
    uint32_t man = (m & 1u) ? ((im & 0xFFFu) << 11) : (b & 0x7FFFFFu);

    return (c & 0x80000000u) | (((c >> 23) & 0xFFu) << 23) | man;
}

static uint32_t msetexp(uint32_t b, uint32_t c, uint32_t m, uint32_t im)
{
    uint32_t e = (m & 1u) ? (im & 0xFFu)
               : ((m & 2u) ? ((b >> 23) & 0xFFu) : (b & 0xFFu));

    return (c & 0x80000000u) | (e << 23) | (c & 0x7FFFFFu);
}

static void ttx24(void)
{
    static const uint32_t V[6] = { 0x3F800000u, 0xC0490FDBu, 0u,
                                   0xFFFFFFFFu, 0x7F7FFFFFu, 0x0000007Fu };

    for (uint32_t i = 0; i < 6u; i++)
        for (uint32_t j = 0; j < 6u; j++) {
            uint32_t b = V[i], c = V[j];

            CHEQX(lreg2(s1(0x89, 0, 2, 1, 0), LT_T_BLACKHOLE, b, c),
                  msetsgn(b, c, 0u, 0u));
            CHEQX(lreg2(s1(0x89, 1, 2, 1, 1), LT_T_BLACKHOLE, b, c),
                  msetsgn(b, c, 1u, 1u));
            CHEQX(lreg2(s1(0x83, 0, 2, 1, 0), LT_T_BLACKHOLE, b, c),
                  msetman(b, c, 0u, 0u));
            CHEQX(lreg2(s1(0x83, 0xABC, 2, 1, 1), LT_T_BLACKHOLE, b, c),
                  msetman(b, c, 1u, 0xABCu));
            CHEQX(lreg2(s1(0x82, 0, 2, 1, 0), LT_T_BLACKHOLE, b, c),
                  msetexp(b, c, 0u, 0u));
            CHEQX(lreg2(s1(0x82, 0xC7, 2, 1, 1), LT_T_BLACKHOLE, b, c),
                  msetexp(b, c, 1u, 0xC7u));
            CHEQX(lreg2(s1(0x82, 0, 2, 1, 2), LT_T_BLACKHOLE, b, c),
                  msetexp(b, c, 2u, 0u));
            CHEQX(lreg2(s1(0x76, 0x5A, 2, 1, 0), LT_T_BLACKHOLE, b, c),
                  (c & 0x807FFFFFu) | (0x5Au << 23));
        }
    PASS();
}
TH_REG("ttx", 24, "sign, mantissa and exponent go in without a mask a rule cannot spell", ttx24)

static void ttx25(void)
{
    CHEQI(low(s1(0x92, 0, 2, 1, 0), LT_T_BLACKHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_NOSTATE);

    lini(LT_T_BLACKHOLE);
    CHEQI(lt_tcset(&G.cfg, LT_TS_DESTIDX, 1u), LT_OK);
    CHEQI(lstep(s1(0x92, 0, 2, 1, 0), LT_T_BLACKHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_NOREG);

    lini(LT_T_BLACKHOLE);
    CHEQI(lt_tcset(&G.cfg, LT_TS_DESTIDX, 0u), LT_OK);
    CHEQI(lstep(s1(0x92, 0, 2, 1, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(B.nins, 3);
    CHEQI(B.ins[0].op, LT_IR_MOV);
    CHEQI(B.ins[1].op, LT_IR_MOV);
    CHEQI(B.ins[2].op, LT_IR_MOV);
    CHEQI(B.ins[1].a[0], lt_tlreg(&G, 1u));
    CHEQI(B.ins[1].a[1], lt_tlreg(&G, 2u));
    CHEQI(B.ins[2].a[0], lt_tlreg(&G, 2u));
    CHEQI(B.ins[2].a[1], B.ins[0].a[0]);

    lini(LT_T_BLACKHOLE);
    CHEQI(lt_tcset(&G.cfg, LT_TS_DESTIDX, 0u), LT_OK);
    CHEQI(lstep(s1(0x92, 0, 2, 1, 1), LT_T_BLACKHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_TOOLONG);
    PASS();
}
TH_REG("ttx", 25, "the swap is three movs, and only while dest index is nought", ttx25)

static void ttx26(void)
{
    CHEQI(low(s1(0x94, 0, 2, 1, 3), LT_T_BLACKHOLE), LT_OK);
    CHEQI(B.nins, 9);
    CHEQI(B.ins[0].op, LT_IR_SREG);
    CHEQX(B.ins[0].imm, LT_SR_LANE);
    CHEQI(B.ins[8].op, LT_IR_SHUFFLE);
    CHEQI(B.ins[8].a[0], lt_tlreg(&G, 1u));
    CHEQI(B.ins[8].a[1], lt_tlreg(&G, 2u));

    CHEQI(low(s1(0x94, 0, 2, 1, 4), LT_T_BLACKHOLE), LT_OK);
    CHEQI(B.ins[0].op, LT_IR_SREG);
    CHEQI(B.ins[B.nins - 1u].op, LT_IR_SEL);

    CHEQI(low(s1(0x94, 0, 2, 1, 5), LT_T_BLACKHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_NOREG);
    PASS();
}
TH_REG("ttx", 26, "the two lane slides are a shuffle off the lane index", ttx26)

static void ttx27(void)
{
    for (uint32_t d = 0; d < 15u; d++) {
        CHEQI(low(s1(0x91, 0, 0, d, 0), LT_T_BLACKHOLE), LT_OK);
        CHEQI(B.nins, 0);
    }
    CHEQI(low(s1(0x91, 0, 0, 15u, 0), LT_T_BLACKHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_BADEXEC);

    lini(LT_T_BLACKHOLE);
    CHEQI(lt_tcset(&G.cfg, LT_TS_DESTIDX, 0u), LT_OK);
    CHEQI(lstep(s1(0x91, 0, 0, 4u, 0), LT_T_BLACKHOLE), LT_OK);
    CHECK(lt_tcgot(&G.cfg, LT_TS_DESTIDX));
    CHEQI(lstep(s1(0x91, 0, 0, 15u, 0), LT_T_BLACKHOLE), LT_EHOLE);
    CHECK(!lt_tcgot(&G.cfg, LT_TS_DESTIDX));

    CHEQI(low(TT_OP(0x93, 0), LT_T_BLACKHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_NOMACRO);
    CHEQI(low(TT_OP(0x93, 0), LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_NOMACRO);
    PASS();
}
TH_REG("ttx", 27, "SFPCONFIG lowers to nothing until it names LaneConfig, and the macro never does", ttx27)

static void ttx28(void)
{
    CHEQI(low(s1(0x90, 0, 3, 2, 0), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SFPCAST");
    CHEQI(B.nins, 10);
    CHEQI(B.ins[4].op, LT_IR_CVT);
    CHEQI(B.ins[4].ty, LT_IT_F32);
    CHEQI(B.ins[B.nins - 1u].op, LT_IR_BOR);

    CHEQI(low(s1(0x90, 0, 3, 2, 1), LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_NORULE);

    CHEQI(low(s1(0x90, 0, 3, 2, 3), LT_T_BLACKHOLE), LT_OK);
    CHEQI(B.ins[B.nins - 1u].op, LT_IR_SEL);
    PASS();
}
TH_REG("ttx", 28, "the cast is a convert of the magnitude with the sign put back", ttx28)

static void ttx29(void)
{
    lini(LT_T_WORMHOLE);
    CHEQI(lstep(s1(0x77, 0, 0, 2, 10), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SFPEXEXP");
    CHEQI(B.ins[B.nins - 1u].op, LT_IR_ANDEXEC);
    CHEQI(B.ins[B.nins - 2u].op, LT_IR_CMP);
    CHEQI(B.ins[B.nins - 2u].imm, LT_CM_GE);
    CHEQI(G.nmask, 0);
    CHEQI(G.cur, B.ins[B.nins - 1u].a[0]);

    CHEQI(low(s1(0x77, 0, 0, 2, 2), LT_T_WORMHOLE), LT_OK);
    CHEQI(B.ins[B.nins - 2u].imm, LT_CM_LT);

    CHEQI(low(s1(0x77, 0, 0, 2, 8), LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_BADEXEC);

    for (uint32_t m = 4u; m < 16u; m++) {
        CHEQI(low(TT_OP_SFPMAD(1, 2, 3, 4, m), LT_T_WORMHOLE), LT_EHOLE);
        CHEQI(code(), LT_W_NOREG);
    }
    PASS();
}
TH_REG("ttx", 29, "the exponent sign is andexec, and an indirect mad names no register", ttx29)

/* ---- The arithmetic, against the functional model ---- */

static fz_mac_t M;

/* per tt-isa TensixCoprocessor/SFPCAST.md */
static uint32_t smf(uint32_t c)
{
    uint32_t sg = c & 0x80000000u;
    uint32_t mg = c & 0x7FFFFFFFu;
    uint32_t lz = 157u, nm, d;

    if (mg != 0u)
        for (lz = 0u; lz < 32u && (mg & (0x80000000u >> lz)) == 0u; lz++) { }
    nm = mg << (lz & 31u);
    d  = sg + ((157u - lz) << 23) + (nm >> 8);
    if ((nm & 0x80u) != 0u && (nm & 0x17Fu) != 0u) d += 1u;
    return d;
}

/* per tt-isa TensixCoprocessor/SFPSHFT.md */
static uint32_t shf(uint32_t x, uint32_t a)
{
    if ((int32_t)a >= 0) return x << (a & 31u);
    return x >> ((0u - a) & 31u);
}

static int seed(int32_t v, uint32_t k)
{
    return lt_bemit(&B, (uint32_t)LT_IR_CONST, (uint32_t)LT_IT_U32, &v, 1u,
                    (int64_t)k, 0u) == LT_OK;
}

static void ttx30(void)
{
    static const uint32_t IN[10] = {
        0u, 1u, 0x80000000u, 0x80000001u, 0x7FFFFFFFu, 0x00FFFFFFu,
        0x01000001u, 0x01000003u, 0x00003039u, 0x80003039u
    };

    for (uint32_t k = 0; k < 10u; k++) {
        int32_t c, d;

        lini(LT_T_WORMHOLE);
        c = lt_tlreg(&G, 3u);
        CHECK(seed(c, IN[k]));
        CHEQI(lstep(s1(0x90, 0, 3, 2, 0), LT_T_WORMHOLE), LT_OK);
        d = lt_tlreg(&G, 2u);
        fz_run(&M, &B, 1u);
        CHEQI(M.err, 0);
        CHEQX((uint32_t)M.sl[0][d], smf(IN[k]));
    }
    PASS();
}
TH_REG("ttx", 30, "the cast answers what the hardware model answers", ttx30)

static void ttx31(void)
{
    static const uint32_t A[8] = {
        0u, 1u, 5u, 31u, 32u, 0xFFFFFFFFu, 0xFFFFFFE1u, 0x80000000u
    };

    for (uint32_t k = 0; k < 8u; k++) {
        int32_t x, a;

        lini(LT_T_WORMHOLE);
        x = lt_tlreg(&G, 0u);
        a = lt_tlreg(&G, 1u);
        CHECK(seed(x, 0x0F0F1234u));
        CHECK(seed(a, A[k]));
        CHEQI(lstep(s1(0x7A, 0, 1, 0, 0), LT_T_WORMHOLE), LT_OK);
        fz_run(&M, &B, 1u);
        CHEQI(M.err, 0);
        CHEQX((uint32_t)M.sl[0][x], shf(0x0F0F1234u, A[k]));
    }
    PASS();
}
TH_REG("ttx", 31, "the register shift picks its direction at run time", ttx31)

static void ttx32(void)
{
    for (uint32_t m = 0u; m < 16u; m++) {
        for (uint32_t v = 0u; v < 4u; v++) {
            int ei = (m & 2u) != 0u, ec = (m & 1u) != 0u, ri = (m & 8u) != 0u;
            int ok = (ei ? (v & 1u) != 0u : !ec) && (!ri || (v & 2u) != 0u);

            CHEQI(low(s1(0x8a, v, 0, 0, m), LT_T_WORMHOLE),
                  ok ? LT_OK : LT_EHOLE);
            CHSTR(I.mnem, "SFPENCC");
            if (ok) CHEQI(B.ins[B.nins - 1u].op, LT_IR_ALLEXEC);
            else    CHEQI(code(), LT_W_BADEXEC);
        }
    }

    lini(LT_T_BLACKHOLE);
    CHEQI(lstep(s1(0x7b, 0, 3, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHSTR(I.mnem, "SFPSETCC");
    CHEQI(lstep(s1(0x87, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(lstep(s1(0x7b, 0, 3, 0, 2), LT_T_BLACKHOLE), LT_OK);
    CHEQI(G.nmask, 1);
    CHEQI(lstep(s1(0x8a, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(G.nmask, 1);
    CHEQI(B.ins[B.nins - 1u].op, LT_IR_ALLEXEC);
    CHEQI(G.cur, LT_V_NONE);
    CHEQI(lstep(s1(0x88, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(G.nmask, 0);
    CHEQI(G.cur, G.mask[0]);
    PASS();
}
TH_REG("ttx", 32, "SFPENCC is allexec when it leaves the lane flags in charge and sets them", ttx32)

#define TT_OP_SEMINIT(mx, v, sel) TT_OP(0xa3, (((mx) << 20) + ((v) << 16) + ((sel) << 2)))
#define TT_OP_SEMGET(sel)         TT_OP(0xa5, (((sel) << 2)))

static void ttx33(void)
{
    CHEQI(low(TT_OP_SEMWAIT(0, 1, 1), LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_NOSTATE);
    CHSTR(lt_wat(0)->what, "sem0");

    CHEQI(low(TT_OP_SEMINIT(1, 0, 3), LT_T_WORMHOLE), LT_OK);
    CHSTR(I.mnem, "SEMINIT");
    CHEQI(B.nins, 0);
    CHEQI(lstep(TT_OP_SEMWAIT(0, 1, 1), LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_HNOWAIT);

    CHEQI(low(TT_OP_SEMINIT(1, 0, 3), LT_T_BLACKHOLE), LT_OK);
    CHEQI(lstep(TT_OP_SEMPOST(1), LT_T_BLACKHOLE), LT_OK);
    CHEQI(lstep(TT_OP_SEMWAIT(0, 1, 1), LT_T_BLACKHOLE), LT_OK);
    CHEQI(lstep(TT_OP_SEMGET(1), LT_T_BLACKHOLE), LT_OK);
    CHEQI(lstep(TT_OP_SEMWAIT(0, 1, 2), LT_T_BLACKHOLE), LT_OK);
    CHEQI(B.nins, 0);
    CHEQI(lstep(TT_OP_SEMWAIT(0, 2, 1), LT_T_BLACKHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_HNOWAIT);
    CHSTR(lt_wat(0)->what, "sem1");

    CHEQI(low(TT_OP_SEMINIT(1, 1, 1), LT_T_WORMHOLE), LT_OK);
    CHEQI(lstep(TT_OP_SEMWAIT(0, 1, 2), LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_HNOWAIT);

    lini(LT_T_WORMHOLE);
    CHEQI(lt_tcset(&G.cfg, LT_TS_SEM0, 1u), LT_OK);
    CHEQI(lstep(TT_OP_SEMWAIT(0, 1, 1), LT_T_WORMHOLE), LT_OK);
    CHEQI(lstep(TT_OP_SEMWAIT(0, 1, 3), LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_NOSTATE);
    CHSTR(lt_wat(0)->what, "smax0");

    CHEQI(low(TT_OP_SEMINIT(15, 14, 0x80), LT_T_WORMHOLE), LT_OK);
    for (uint32_t k = 0; k < 4u; k++)
        CHEQI(lstep(TT_OP_SEMPOST(0x80), LT_T_WORMHOLE), LT_OK);
    CHEQX(lt_tcval(&G.cfg, LT_TS_SEM7), 15u);
    CHEQI(lt_tcgot(&G.cfg, LT_TS_SEM0), 0);

    CHEQI(low(TT_OP_SEMWAIT(0, 1, 0), LT_T_WORMHOLE), LT_EHOLE);
    CHEQI(code(), LT_W_NORULE);
    PASS();
}
TH_REG("ttx", 33, "a semaphore wait lowers to nothing once it is already met, and refuses when nothing here can meet it", ttx33)

static void ttx34(void)
{
    int32_t was;

    lini(LT_T_BLACKHOLE);
    for (uint32_t k = 0u; k < 12u; k++)
        CHEQI(lstep(s1(0x7b, 0, 3, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(G.nmask, 0);
    was = G.cur;

    CHEQI(lstep(s1(0x87, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(lstep(s1(0x7b, 0, 3, 0, 2), LT_T_BLACKHOLE), LT_OK);
    CHEQI(lstep(s1(0x7b, 0, 3, 0, 4), LT_T_BLACKHOLE), LT_OK);
    CHEQI(G.nmask, 1);
    CHEQI(lstep(s1(0x88, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(G.nmask, 0);
    CHEQI(G.cur, was);

    lini(LT_T_BLACKHOLE);
    for (uint32_t k = 0u; k < LT_MAX_TMASK; k++)
        CHEQI(lstep(s1(0x87, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_OK);
    CHEQI(lstep(s1(0x87, 0, 0, 0, 0), LT_T_BLACKHOLE), LT_EFULL);
    CHEQI(code(), LT_W_EXECFULL);
    PASS();
}
TH_REG("ttx", 34, "the flag stack is eight pushes deep, and a setcc narrows without taking one", ttx34)

static void ttx35(void)
{
    static const lt_tarch_t A[2] = { LT_T_WORMHOLE, LT_T_BLACKHOLE };

    for (uint32_t a = 0u; a < 2u; a++) {
        for (uint32_t r = 8u; r < 16u; r++) {
            lini(A[a]);
            for (uint32_t f = 0u; f < (uint32_t)LT_TS_COUNT; f++)
                (void)lt_tcset(&G.cfg, f, 0u);
            CHEQI(lstep(TT_OP(0x72, (r << 20) + (3u << 16)), A[a]),
                  r < 11u ? LT_OK : LT_EHOLE);
            if (r >= 11u) CHEQI(code(), LT_W_NOREG);

            lini(A[a]);
            for (uint32_t f = 0u; f < (uint32_t)LT_TS_COUNT; f++)
                (void)lt_tcset(&G.cfg, f, 0u);
            CHEQI(lstep(TT_OP(0x70, (r << 20) + (3u << 16)), A[a]), LT_EHOLE);
            CHEQI(code(), LT_W_NOREG);
        }
    }
    PASS();
}
TH_REG("ttx", 35, "a store reads the three constant registers, and a load writes none of them", ttx35)
