/*
 * lt_sfpu.h — Tensix SFPU back end.
 *
 * Thirty-two lanes of thirty-two bits under the hardware's own lane mask,
 * which is a wave, and eight general purpose LRegs with nowhere to spill to.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_SFPU_H
#define LT_SFPU_H

#include "lt.h"
#include "lt_blk.h"
#include "ttx_arch.h"

/* ---- Ceilings ---- */

#define LT_MAX_UINS  4096u
#define LT_MAX_UDEP  8u
#define LT_U_LREG    8u
#define LT_MAX_USLOT 32u

/* ---- Spill window ---- */

typedef struct {
    uint32_t imm;
    uint32_t n;
    uint8_t  amod;
    uint8_t  zinc;
} lt_uwin_t;

/* ---- Module ---- */

typedef struct {
    uint32_t   code[LT_MAX_UINS];
    uint32_t   n;
    lt_tarch_t tgt;
    uint8_t    late;
    int32_t    reg[LT_U_LREG];
    int8_t     home[LT_MAX_BVAL];
    uint32_t   last[LT_MAX_BVAL];
    uint32_t   def[LT_MAX_BVAL];
    uint16_t   nuse[LT_MAX_BVAL];
    uint16_t   zuse[LT_MAX_BVAL];
    uint8_t    uop[LT_MAX_BVAL];
    uint8_t    kz[LT_MAX_BVAL];
    uint32_t   kval[LT_MAX_BVAL];
    uint8_t    kgot[LT_MAX_BVAL];
    int32_t    csrc[LT_MAX_BVAL];
    uint8_t    cmod[LT_MAX_BVAL];
    uint8_t    skip[LT_MAX_BINS];
    uint32_t   depth;
    uint32_t   nerr;
    lt_uwin_t  win;
    uint8_t    spill;
    uint32_t   nspill;
    int16_t    slot[LT_MAX_BVAL];
    uint8_t    held[LT_MAX_USLOT];
} lt_umod_t;

/* ---- src/be/sfpu ---- */

void     lt_uini(lt_umod_t *u, lt_tarch_t t);
lt_res_t lt_uspil(lt_umod_t *u, const lt_uwin_t *w);
lt_res_t lt_uemit(lt_umod_t *u, const lt_blk_t *b);

#endif
