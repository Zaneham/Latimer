/*
 * dvc.h — the device's own state, shared inside src/dev/core and nowhere
 * else. Not an interface; lt_dvc.h is the interface.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_DVC_PRIV_H
#define LT_DVC_PRIV_H

#include "lt_dvc.h"
#include "mmap_ids.h"

/* ---- Identity ---- */

#define LT_DV_GPU    0x1E1Eu
#define LT_DV_NODE   1u
#define LT_DV_VEND   0x1002u
#define LT_DV_GFXV   110000u
#define LT_DV_TRIP   "amdgcn-amd-amdhsa--"
#define LT_DV_PFX    "passing-"
#define LT_DV_NAME   "passing-gfx1100"

/* ---- The interface version the device answers for, not the one it read ---- */

#define LT_DV_KMAJ   1u
#define LT_DV_KMIN   13u

/* ---- A clock that ticks per reading, because determinism is load-bearing ---- */

#define LT_DV_TICK   1000000000ull
#define LT_DV_STEP   1000ull
#define LT_DV_POOL   (24ull * 1024ull * 1024ull * 1024ull)

/* ---- Where the fictions start ---- */

#define LT_DV_MBASE  0x0000000100000000ull
#define LT_DV_PAGE   4096ull

/* ---- What this device's video BIOS says about itself ---- */

#define LT_DV_VBPN   "PASSING-GFX1100"
#define LT_DV_VBDT   "09/05/26 22:04"
#define LT_DV_SCLK   250000u
#define LT_DV_MCLK   100000u
#define LT_DV_FWREV  0x00010000u

/* ---- State ---- */

typedef struct { uint64_t lo, hi; } lt_dsv_t;

struct lt_dvst {
    lt_dnod_t nod;
    char      isab[LT_MAX_DISA];
    char      namb[LT_MAX_DISA];
    lt_dbo_t  bo[LT_MAX_DBO];
    lt_dq_t   q[LT_MAX_DQ];
    lt_devt_t ev[LT_MAX_DEVT];
    lt_dkr_t  kr[LT_MAX_DKRN];
    lt_dprp_t prp[LT_MAX_DPRP];
    lt_dsys_t sys[LT_MAX_DSYS];
    lt_dvm_t  vm[LT_MAX_DVM];
    lt_dsv_t  sv[LT_MAX_DSVM];
    uint64_t  aplo;
    uint64_t  aphi;
    uint64_t  apfb;
    uint64_t  nexth;
    uint64_t  nextv;
    uint64_t  nextm;
    uint32_t  ix;
    uint32_t  gpu;
    uint32_t  eng;
    uint32_t  nextq;
    uint32_t  nexte;
    uint32_t  nbo;
    uint32_t  nsv;
    uint32_t  nq;
    uint32_t  nev;
    uint32_t  nkr;
    uint32_t  nprp;
    uint32_t  nsys;
    uint32_t  rmode;
    uint32_t  pold;
    uint32_t  pnew;
    uint64_t  pbase;
    uint64_t  psize;
    uint64_t  scr;
    uint64_t  tba;
    uint64_t  tma;
    uint64_t  clk;
    uint32_t  irq;
    uint8_t   up;
    uint8_t   fnup;
    uint8_t   mstr;
    uint8_t   vm1;
    uint32_t  vmf;
    uint8_t   run;
    uint8_t   apon;
};

extern lt_dvst_t LT_DV[LT_MAX_DEV];

/* ---- Inside src/dev/core ---- */

uint64_t lt_dvdb(const lt_dvst_t *d);
uint64_t lt_dvmm(const lt_dvst_t *d);
uint64_t lt_dvhnd(const lt_dvst_t *d, uint64_t i);
lt_res_t lt_dvkill(lt_dvst_t *d, lt_dq_t *q, uint16_t why);
lt_res_t lt_dvsig(lt_dvst_t *d, uint32_t vmid, uint64_t sig, int64_t by);
void     lt_dvkclr(lt_dvst_t *d, uint64_t bo);
void     lt_dvkinv(lt_dvst_t *d, uint64_t lo, uint64_t hi);
void     lt_dvexc(lt_dvst_t *d);
void     lt_dvtpi(lt_dvst_t *d);
void     lt_dvhcl(void);
void     lt_dvvcl(lt_dvst_t *d);

#endif /* LT_DVC_PRIV_H */
