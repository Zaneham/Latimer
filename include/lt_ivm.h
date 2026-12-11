/*
 * lt_ivm.h — deterministic pure-C99 Lingua IR virtual machine.
 *
 * Evaluates a block of Lingua directly over a launch descriptor with no
 * native code emission or page protection changes, so WebAssembly and
 * non-JIT hosts run and single-step kernels with the same semantics.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_IVM_H
#define LT_IVM_H

#include "lt_blk.h"
#include "lt_lnch.h"

/* ---- Ceilings ---- */

/* Maximum lanes per work-group supported by the Lingua VM. */
#define LT_MAX_ILAN  1024u
/* Maximum structured execution-mask nesting depth per lane. */
#define LT_MAX_IDEP  16u
/* Maximum intra-block subroutine call nesting depth per lane. */
#define LT_MAX_ICDP  16u
/* Default static backing slab byte size when lt_lnch_t.slab is zero. */
#define LT_MAX_ISLB  (8u * 1024u * 1024u)

/* ---- Access journal ---- */

#define LT_MAX_IVJ  8192u

typedef struct {
    uint64_t ad;
    uint32_t lane;
    uint8_t  nb;
    uint8_t  wr;
    uint8_t  shr;
} lt_ivjr_t;

/* ---- Prepared VM module ---- */

/*
 * lt_ivm_t — prepared Lingua block layout for deterministic evaluation.
 *
 * @blk:    pointer to the validated Lingua IR block being evaluated.
 * @nval:   number of 64-bit SSA value slots per lane.
 * @lmsz:   16-byte-aligned per-lane local memory size in bytes.
 * @smsz:   16-byte-aligned per-group shared memory base size in bytes.
 * @wave:   wavefront width from the block (0 when unspecified).
 * @rzv:    non-zero when a uniform branch must gather its wave (lt_blsk).
 * @xexo:   byte offset in a lane's slab frame holding the active bit.
 * @xsno:   byte offset in a lane's slab frame holding cross-lane source data.
 * @xlno:   byte offset in a lane's slab frame holding cross-lane lane index.
 * @lmo:    byte offset in a lane's slab frame where local memory begins.
 * @stride: total 16-byte-aligned byte stride per lane inside the slab.
 * @lat:    resolved instruction index for each block label [0, blk->nlbl).
 * @cval:   immediate value recorded for each LT_IR_CONST destination slot.
 * @chas:   non-zero flag when slot v was defined by an LT_IR_CONST op.
 */
typedef struct {
    const lt_blk_t *blk;
    uint32_t        nval;
    uint32_t        lmsz;
    uint32_t        smsz;
    uint32_t        wave;
    uint32_t        rzv;
    uint32_t        xexo;
    uint32_t        xsno;
    uint32_t        xlno;
    uint32_t        lmo;
    uint32_t        stride;
    uint32_t        lat[LT_MAX_BLBL];
    int64_t         cval[LT_MAX_BVAL];
    uint8_t         chas[LT_MAX_BVAL];
} lt_ivm_t;

/* ---- src/ir ---- */

/*
 * lt_ivini — validate a Lingua block and prepare its VM frame layout.
 *
 * @m: destination VM descriptor to populate.
 * @b: lowered Lingua IR block to validate and bind.
 * Returns LT_OK on success, LT_EFULL if ceilings are exceeded, or LT_EHOLE if
 * block label/SSA verification fails or an unsupported rounding/cvt appears.
 */
lt_res_t lt_ivini(lt_ivm_t *m, const lt_blk_t *b);

/*
 * lt_ivrun — deterministically execute one work-group of a prepared block.
 *
 * @m: prepared VM module created by lt_ivini().
 * @l: launch descriptor supplying arguments, grid/local sizes, and buffers.
 * Returns LT_OK on completion or clean debugger stop, LT_EFULL if the slab
 * cannot hold the requested lanes/shared memory, or LT_EBAD on trap/fault.
 */
lt_res_t lt_ivrun(const lt_ivm_t *m, lt_lnch_t *l);

lt_res_t lt_ivbeg(const lt_ivm_t *m, lt_lnch_t *l);
lt_res_t lt_ivstp(const lt_ivm_t *m, lt_lnch_t *l, int *more);
uint32_t lt_ivat(const lt_ivm_t *m, uint32_t lane);
void     lt_ivjon(int on);
uint32_t lt_ivjn(void);
const lt_ivjr_t *lt_ivjr(uint32_t k);
void     lt_ivput(const lt_ivm_t *m, lt_lnch_t *l, uint32_t lane, int32_t v,
                  uint64_t x);

/*
 * lt_ivval — read a 64-bit SSA value slot from the most recent VM launch.
 *
 * @m:    prepared VM module used for the launch.
 * @l:    launch descriptor used for the launch.
 * @lane: linear lane index within the work-group.
 * @v:    SSA value index in [0, m->nval).
 * Returns the raw 64-bit slot bit pattern, or 0 if out of range.
 */
uint64_t lt_ivval(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane,
                  int32_t v);

/*
 * lt_ivmsk — build a 64-bit active execution bitmask for a wave of lanes.
 *
 * @m:    prepared VM module used for the launch.
 * @l:    launch descriptor used for the launch.
 * @base: starting linear lane index (clamped to at most 64 lanes).
 * Returns a bitmask whose bit k is 1 when lane (base + k) has exec != 0.
 */
uint64_t lt_ivmsk(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t base);

#endif /* LT_IVM_H */
