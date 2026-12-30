/*
 * lt_rv.h — RV64 host back end.
 *
 * Turns a block of Lingua into a callable function. One slot per value,
 * no register allocator, one lane at a time. RV64IMAFD and nothing above
 * it, so no Zbb, no Zfh and no Zfa.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_RV_H
#define LT_RV_H

#include "lt_blk.h"
#include "lt_lnch.h"

/* ---- Ceilings ---- */

#define LT_MAX_RCODE (256u * 1024u)
#define LT_MAX_RFIX  16384u
#define LT_MAX_RSLAB (64u * 1024u * 1024u)
#define LT_MAX_RBAR  64u
#define LT_MAX_RDEP  16u

/* ---- Launch ---- */

typedef void     (*lt_rkfn_t)(const lt_lnch_t *);
typedef float    (*lt_rf32_t)(float);
typedef double   (*lt_rf64_t)(double);
typedef uint64_t (*lt_rlfn_t)(const lt_lnch_t *);

/* ---- Module ---- */

typedef struct {
    uint32_t code[LT_MAX_RCODE];
    uint32_t clen;

    int32_t  slot[LT_MAX_BVAL];
    uint32_t lat[LT_MAX_BLBL];

    struct { uint32_t at; uint32_t lbl; } fix[LT_MAX_RFIX];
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
    uint32_t bat[LT_MAX_RBAR + 1u];
    uint32_t bfx[LT_MAX_RBAR + 1u];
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
} lt_rmod_t;

/* ---- src/be/rv ---- */

void     lt_rini(lt_rmod_t *m);
lt_res_t lt_remit(lt_rmod_t *m, const lt_blk_t *b);
void     lt_rhfn(lt_lnch_t *l);
lt_res_t lt_rrun(const lt_rmod_t *m, lt_lnch_t *l);
uint64_t lt_rval(const lt_rmod_t *m, const lt_lnch_t *l, int32_t v);

#endif /* LT_RV_H */
