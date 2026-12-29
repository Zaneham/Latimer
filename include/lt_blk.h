/*
 * lt_blk.h — a translated block of Lingua.
 *
 * Flat, bounded and allocated once. Enough materialisation for register
 * allocation and ordering to see a whole block, and no more.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_BLK_H
#define LT_BLK_H

#include "lt_ir.h"
#include <stdio.h>

/* ---- Ceilings ---- */

#define LT_MAX_BINS  262144u
#define LT_MAX_BVAL  262144u
#define LT_MAX_VMAP  16384u
#define LT_MAX_BLBL  4096u
#define LT_MAX_VNAME 24u
#define LT_MAX_GDAT  (64u * 1024u)

#define LT_V_NONE    (-1)
#define LT_L_NONE    (-1)

/* ---- Block ---- */

typedef struct {
    uint8_t  op;
    uint8_t  ty;
    uint8_t  na;
    int32_t  a[LT_MAX_LARG];
    int64_t  imm;
    uint32_t line;
} lt_bin_t;

typedef struct {
    char    name[LT_MAX_VNAME];
    int32_t at;
} lt_lbl_t;

typedef struct {
    lt_bin_t ins[LT_MAX_BINS];
    lt_lbl_t lbl[LT_MAX_BLBL];
    uint32_t nins;
    uint32_t nval;
    uint32_t nlbl;
    uint32_t nterm;
    uint32_t lmem;
    uint32_t smem;
    uint32_t gmem;
    uint32_t wave;
    uint32_t pat;
    uint32_t psz;
    uint32_t rsm;
    uint8_t  gdat[LT_MAX_GDAT];
} lt_blk_t;

/* ---- Guest name to value ---- */

typedef struct {
    char    name[LT_MAX_VNAME];
    int32_t val;
} lt_vent_t;

typedef struct {
    lt_vent_t e[LT_MAX_VMAP];
    uint32_t  n;
} lt_vmap_t;

/* ---- src/ir ---- */

void     lt_bini(lt_blk_t *b);
int32_t  lt_bval(lt_blk_t *b);
lt_res_t lt_bemit(lt_blk_t *b, uint32_t op, uint32_t ty, const int32_t *a,
                  uint32_t na, int64_t imm, uint32_t line);
void     lt_bdump(FILE *f, const lt_blk_t *b);

int32_t  lt_bget(lt_blk_t *b, const char *s, uint32_t n);
lt_res_t lt_bmark(lt_blk_t *b, const char *s, uint32_t n);
lt_res_t lt_bfix(const lt_blk_t *b);
uint32_t lt_bnarg(const lt_blk_t *b);
lt_res_t lt_bdef(const lt_blk_t *b);
int      lt_blsk(const lt_blk_t *b);
int      lt_bbsk(const lt_blk_t *b);

typedef struct {
    uint64_t       at;
    uint64_t       len;
    const uint8_t *p;
} lt_prng_t;

uint32_t lt_bprn(uint8_t *ring, uint32_t size, const lt_prng_t *rg,
                 uint32_t nrg, char *out, uint32_t max, uint32_t *lost);

void     lt_vini(lt_vmap_t *m);
int32_t  lt_vget(lt_vmap_t *m, lt_blk_t *b, const char *s, uint32_t n);
int32_t  lt_vfind(const lt_vmap_t *m, const char *s, uint32_t n);

#endif /* LT_BLK_H */
