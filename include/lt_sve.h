/*
 * lt_sve.h — aarch64 host back end.
 *
 * Turns a block of Lingua into a callable function. One slot per value,
 * no register allocator, one lane at a time. Scalar for now.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_SVE_H
#define LT_SVE_H

#include "lt_blk.h"
#include "lt_lnch.h"

/* ---- Ceilings ---- */

#define LT_MAX_SCODE (256u * 1024u)
#define LT_MAX_SFIX  16384u
#define LT_MAX_SSLAB (64u * 1024u * 1024u)
#define LT_MAX_SBAR  64u
#define LT_MAX_SDEP  16u

/* ---- Launch ---- */

typedef void   (*lt_skfn_t)(const lt_lnch_t *);
typedef float  (*lt_sf32_t)(float);
typedef double (*lt_sf64_t)(double);
typedef uint64_t (*lt_slfn_t)(const lt_lnch_t *);

/* ---- Module ---- */

typedef struct {
    uint32_t code[LT_MAX_SCODE];
    uint32_t clen;

    int32_t  slot[LT_MAX_BVAL];
    uint32_t lat[LT_MAX_BLBL];

    struct { uint32_t at; uint32_t lbl; } fix[LT_MAX_SFIX];
    uint32_t nfix;

    int32_t  frame;
    uint32_t slabsz;
    uint32_t stride;
    uint32_t lstp;
    uint32_t pitc;
    uint32_t wlan;
    uint32_t vmaj;
    uint32_t smem;
    uint32_t nbar;
    uint32_t kbar;
    int32_t  reso;
    int32_t  liveo;
    int32_t  execo;
    int32_t  xexo;
    int32_t  xsno;
    uint32_t rdv;
    uint32_t gath;
    uint32_t nbr;
    uint32_t kbr;
    uint32_t nbcu;
    int32_t  survo;
    int32_t  mino;
    int32_t  rnco;
    int32_t  rndo;
    int32_t  bcuo;
    uint32_t nexec;
    uint32_t nlan;
    uint32_t wave;
    uint32_t edep;
    uint32_t bat[LT_MAX_SBAR + 1u];
    uint32_t bfx[LT_MAX_SBAR + 1u];
    int32_t  fpo;
    int32_t  lmo;
    int32_t  lmbo;
    uint32_t lmsz;
    int32_t  tido;
    int32_t  ntdo;
    int32_t  ntro;
    uint32_t narg;
    uint32_t nval;
    uint32_t otrc;
    uint32_t gen;
    uint32_t nerr;
} lt_smod_t;

/* ---- src/be/sve ---- */

void     lt_sini(lt_smod_t *s);
lt_res_t lt_semit(lt_smod_t *s, const lt_blk_t *b);
void     lt_shfn(lt_lnch_t *l);
lt_res_t lt_srun(const lt_smod_t *s, lt_lnch_t *l);
uint64_t lt_sval(const lt_smod_t *s, const lt_lnch_t *l, int32_t v);

#endif /* LT_SVE_H */
