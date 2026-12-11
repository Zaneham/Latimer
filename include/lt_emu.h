/*
 * lt_emu.h — the emulator.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_EMU_H
#define LT_EMU_H

#include "lt.h"
#include "lt_blk.h"
#include "lt_ivm.h"
#include "lt_lnch.h"
#include "lt_gcn.h"
#include "lt_sass.h"
#include "lt_ttx.h"
#include "lt_ptx.h"

#define LT_MAX_EFND  64u
#define LT_MAX_EPND  128u
#define LT_MAX_EDST  16u
#define LT_MAX_EWAV  32u
#define LT_MAX_ELAN  64u
#define LT_MAX_ECTR  16u
#define LT_MAX_ESTR  4096u
#define LT_MAX_ESHD  16384u
#define LT_MAX_ESTP  4000000u

typedef struct {
    uint16_t    why;
    uint32_t    at;
    uint32_t    wave;
    uint32_t    src;
    const char *reg;
} lt_efnd_t;

typedef struct {
    uint64_t  seed;
    uint32_t  nstep;
    uint32_t  nland;
    uint32_t  nfnd;
    uint32_t  lost;
    lt_efnd_t fnd[LT_MAX_EFND];
} lt_emu_t;

lt_res_t lt_emlow(lt_emu_t *e, lt_blk_t *b, const lt_img_t *img,
                  const char *name, lt_gtgt_t tgt);
lt_res_t lt_emkd(lt_emu_t *e, lt_blk_t *b, const uint8_t *code, uint32_t n,
                 const lt_gkd_t *kd, lt_gtgt_t tgt);
lt_res_t lt_emsas(lt_emu_t *e, lt_blk_t *b, const lt_img_t *img,
                  const char *name, lt_stgt_t sm, uint32_t opt);
lt_res_t lt_emttx(lt_emu_t *e, lt_blk_t *b, const uint32_t *code, uint32_t n,
                  lt_tarch_t arch, const lt_tcfg_t *cfg);
lt_res_t lt_emptx(lt_emu_t *e, lt_blk_t *b, const lt_pmod_t *mod, uint32_t fn);
lt_res_t lt_emrun(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l);

#endif /* LT_EMU_H */
