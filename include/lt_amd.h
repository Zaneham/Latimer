/*
 * lt_amd.h — AMDGCN host back end.
 *
 * Turns a block of Lingua into a kernel for a CDNA3 or RDNA3 card and
 * wraps it in the code object the HSA loader expects.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_AMD_H
#define LT_AMD_H

#include "lt_blk.h"
#include "gcn_tgt.h"

/* ---- Ceilings ---- */

#define LT_MAX_ACODE (256u * 1024u)
#define LT_MAX_AOBJ  (512u * 1024u)
#define LT_MAX_AFIX  16384u
#define LT_MAX_ADEP  16u
#define LT_MAX_AMSK  24u
#define LT_MAX_AARG  64u
#define LT_MAX_AVGPR 256u
#define LT_MAX_ANAME 1024u
#define LT_MAX_ARLY  12u
#define LT_MAX_AEDG  64u
#define LT_MAX_AMIT  4096u
#define LT_MAX_AOBB  8192u

#define LT_AX_NO   0
#define LT_AX_SKIP 1
#define LT_AX_PARK 2

/* ---- Registers ---- */

#define V_TID  0u
#define V_T    1u
#define V_A    2u
#define V_B    4u
#define V_C    6u
#define V_D    8u
#define V_BASE 8u

#define S_KARG 0u
#define S_TGID 2u
#define S_A    6u
#define S_RED  8u
#define S_PARK 10u
#define S_STK  16u
#define S_MSK  48u
#define S_NUM  96u

/* ---- Module ---- */

typedef struct {
    uint8_t   code[LT_MAX_ACODE];
    uint32_t  clen;
    uint8_t   obj[LT_MAX_AOBJ];
    uint32_t  olen;
    uint32_t  kd[16];
    uint32_t  kdoff;

    lt_gtgt_t tgt;
    uint32_t  t11;
    uint32_t  w64;
    uint32_t  wave;

    int32_t   vreg[LT_MAX_BVAL];
    uint8_t   vt[LT_MAX_BVAL];
    int32_t   vlo[LT_MAX_BVAL];
    int32_t   vhi[LT_MAX_BVAL];
    uint32_t  vcs[LT_MAX_BVAL];
    int32_t   vhm[LT_MAX_BVAL];
    uint8_t   vdv[LT_MAX_BVAL];
    uint8_t   vsk[LT_MAX_BVAL];
    uint8_t   dep[LT_MAX_BINS];
    uint8_t   cdv[LT_MAX_BINS];
    uint8_t   argw[LT_MAX_AARG];
    uint32_t  lat[LT_MAX_BLBL];
    struct { uint32_t at; uint32_t lbl; } fix[LT_MAX_AFIX];
    uint32_t  nfix;
    uint16_t  lreg[LT_MAX_BLBL];
    uint16_t  creg[LT_MAX_BINS];
    uint32_t  mlo[LT_MAX_AMIT];
    uint32_t  mhi[LT_MAX_AMIT];
    uint32_t  mins[LT_MAX_AMIT];
    uint16_t  mord[LT_MAX_AMIT];
    uint32_t  esrc[LT_MAX_AMIT];
    uint32_t  etgt[LT_MAX_AMIT];
    uint32_t  nmit;
    uint32_t  nedg;

    uint32_t  hb;
    uint32_t  mb;
    uint32_t  mn;
    uint32_t  mab;
    uint32_t  mar;
    uint32_t  mbr;
    uint32_t  mlive;
    uint32_t  mfr;
    uint32_t  msh;
    uint32_t  mnx;
    uint32_t  frg;
    uint32_t  nfrg;
    uint32_t  rly;
    uint32_t  vbas;
    uint32_t  vlow;
    uint32_t  vtop;
    uint32_t  smax;
    uint8_t   pack;
    uint32_t  nspl;
    uint32_t  nspu;
    uint32_t  spb;
    uint32_t  sgb;
    uint32_t  sgn;
    uint32_t  nvgpr;
    uint32_t  nsgpr;
    uint32_t  nmask;
    uint32_t  nmreg;
    uint32_t  mvb;
    uint32_t  park;
    uint32_t  xpk;
    uint32_t  nbk;
    uint32_t  depth;
    uint32_t  narg;
    uint32_t  usesz;
    uint32_t  maxdim;
    uint32_t  smem;
    uint32_t  lmem;
    uint32_t  stk;
    uint32_t  gbl;
    uint32_t  gsz;
    uint32_t  trp;
    uint32_t  flat;
    uint32_t  lit;
    uint32_t  hc;
    uint32_t  hs[128];
    uint32_t  hv[LT_MAX_AVGPR + 1u];
    uint32_t  nerr;
    lt_res_t  res;
    uint8_t   gdat[LT_MAX_GDAT];
} lt_amod_t;

/* ---- src/be/amd ---- */

lt_res_t lt_aral(lt_amod_t *a, const lt_blk_t *b);
const lt_blk_t *lt_aord(const lt_blk_t *b);
lt_res_t lt_amsk(lt_amod_t *a, const lt_blk_t *b);
int      lt_axok(const lt_blk_t *b, uint32_t i, uint32_t *lo, uint32_t *hi);
void     lt_aini(lt_amod_t *a, lt_gtgt_t t);
lt_res_t lt_aemit(lt_amod_t *a, const lt_blk_t *b);
lt_res_t lt_ahsa(lt_amod_t *a, const char *name);

#endif
