/*
 * lt_x86.h — x86-64 host back end.
 *
 * Turns a block of Lingua into a callable function. One slot per value,
 * no register allocator, one lane at a time.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_X86_H
#define LT_X86_H

#include "lt_blk.h"
#include "lt_lnch.h"

/* ---- Ceilings ---- */

#define LT_MAX_CODE  (16u * 1024u * 1024u)
#define LT_MAX_XFIX  262144u
#define LT_MAX_XSLAB (64u * 1024u * 1024u)
#define LT_MAX_XBAR  32768u
#define LT_MAX_XDEP  16u
#define LT_MAX_XREG  4u
#define LT_MAX_XLOK  64u

/* ---- Launch ---- */

typedef void   (*lt_kfn_t)(const lt_lnch_t *);
typedef float  (*lt_f32fn_t)(float);
typedef double (*lt_f64fn_t)(double);
typedef uint64_t (*lt_lnfn_t)(const lt_lnch_t *);

/* ---- Module ---- */

typedef struct {
    uint8_t  code[LT_MAX_CODE];
    uint32_t clen;

    int32_t  slot[LT_MAX_BVAL];
    uint32_t lat[LT_MAX_BLBL];

    struct { uint32_t at; uint32_t lbl; } fix[LT_MAX_XFIX];
    uint32_t nfix;

    int32_t  frame;
    uint32_t slabsz;
    uint32_t stride;
    uint32_t lstp;
    uint32_t pitc;
    uint32_t wlan;
    uint32_t vmaj;
    uint32_t smem;
    uint32_t gmem;
    uint32_t nbar;
    uint32_t kbar;
    int32_t  reso;
    int32_t  liveo;
    int32_t  execo;
    int32_t  xexo;
    int32_t  xsno;
    uint32_t nexec;
    uint32_t nlan;
    uint32_t wave;
    uint32_t edep;
    uint32_t bat[LT_MAX_XBAR + 1u];
    uint32_t btab;
    int32_t  mxo;
    uint32_t mxon;
    int32_t  lmo;
    int32_t  lmbo;
    uint32_t lmsz;
    int32_t  tido;
    int32_t  ntdo;
    int32_t  ntro;
    uint32_t narg;
    uint32_t nfma;
    uint32_t nsse41;
    uint32_t nf16c;
    uint32_t nevex;
    uint32_t npopc;
    uint32_t nval;
    uint32_t wide;
    int32_t  wendo;
    int32_t  curid;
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
    int32_t  rval[LT_MAX_XREG];
    uint32_t rage[LT_MAX_XREG];
    uint8_t  rdrt[LT_MAX_XREG];
    uint8_t  rw32[LT_MAX_XREG];
    uint32_t rclk;
    uint32_t rgon;
    uint32_t rkep;
    uint8_t  rlv[LT_MAX_BINS];
    uint32_t nsld;
    uint32_t nsst;
    uint32_t otrc;
    uint32_t gen;
    uint32_t fenc;
    uint32_t opix;
    uint32_t nerr;
} lt_xmod_t;

/* ---- src/be/x86 ---- */

void     lt_xini(lt_xmod_t *x);
lt_res_t lt_xemit(lt_xmod_t *x, const lt_blk_t *b);
void     lt_xhfn(lt_lnch_t *l);
lt_res_t lt_xrun(const lt_xmod_t *x, lt_lnch_t *l);
uint64_t lt_xval(const lt_xmod_t *x, const lt_lnch_t *l, int32_t v);

#endif /* LT_X86_H */
