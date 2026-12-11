/*
 * ltfz.h — a differential fuzzer over Lingua.
 *
 * A generator that only builds blocks a front end could have built, an
 * interpreter that gives the IR its own meaning, and the comparison
 * between that and whatever the native back end did with the same block.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LTFZ_H
#define LTFZ_H

#include "lt.h"
#include "lt_blk.h"
#include "lt_lnch.h"

/* ---- Ceilings ---- */

#define FZ_LANE  8u
#define FZ_MEM   256u
#define FZ_OUT   1024u
#define FZ_ADDR  (FZ_MEM + FZ_OUT)
#define FZ_SHM   128u
#define FZ_MAXV  224u
#define FZ_ROOM  40u
#define FZ_MAXI  280u
#define FZ_KEEP  12u
#define FZ_STEP  300000u
#define FZ_PASS  8192u
#define FZ_SLAB  (512u * 1024u)
#define FZ_TRIP  6u
#define FZ_EDEP  16u

/* ---- Pins ---- */

#define FZ_P_DIV  0x01u

/* ---- What the generator reached ---- */

typedef struct {
    uint64_t op[LT_IR_COUNT];
    uint64_t ty[LT_IT_COUNT];
    uint64_t md[LT_CM_COUNT];
    uint64_t rm[LT_RM_COUNT];
    uint64_t sr[LT_SR_COUNT];
    uint64_t blk;
    uint64_t emit;
    uint64_t ran;
    uint64_t ins;
} fz_cov_t;

/* ---- The front end fuzzer's ceilings ---- */

#define FG_PAIR  16384u
#define FG_ENT   8192u
#define FG_FMTR  256u
#define FG_RUL   2048u
#define FG_WHY   512u

/* ---- What the front end fuzzer reached ---- */

typedef struct {
    uint8_t  ent[FG_ENT];
    uint8_t  fmt[FG_FMTR];
    uint8_t  rul[FG_RUL];
    uint8_t  tgt[16];
    uint64_t why[FG_WHY];
    uint64_t drew;
    uint64_t dec;
    uint64_t alias;
    uint64_t deref;
    uint64_t prref;
    uint64_t paref;
    uint64_t asref;
    uint64_t lowref;
    uint64_t text;
    uint64_t bytes;
    uint64_t exact;
    uint64_t simm;
    uint64_t low;
    uint64_t ran;
    uint64_t stop;
    uint64_t dbl;
} fg_cov_t;

/* ---- The generator ---- */

typedef struct {
    uint8_t ty;
    uint8_t ptr;
    uint8_t frz;
    uint8_t def;
} fz_val_t;

typedef struct {
    lt_blk_t *b;
    fz_cov_t *cv;
    uint64_t  s;
    fz_val_t  v[FZ_MAXV];
    uint32_t  nv;
    uint32_t  cap;
    uint32_t  vcap;
    uint32_t  pin;
    uint32_t  dep;
    uint32_t  edep;
    uint32_t  nl;
    uint32_t  nbar;
    int32_t   pmem;
    int32_t   pout;
    int32_t   pshm;
} fz_gen_t;

/* ---- The interpreter ---- */

#define FZ_E_STEP  1
#define FZ_E_ADDR  2
#define FZ_E_PASS  3
#define FZ_E_SLOT  4

typedef struct {
    uint64_t sl[FZ_LANE][FZ_MAXV];
    uint8_t  mem[FZ_ADDR];
    uint8_t  shm[FZ_SHM];
    uint32_t wv;
    uint32_t pc[FZ_LANE];
    uint8_t  live[FZ_LANE];
    uint8_t  arm[FZ_LANE];
    uint8_t  xm[FZ_LANE];
    uint64_t xv[FZ_LANE];
    uint8_t  ex[FZ_LANE];
    uint8_t  ed[FZ_LANE];
    uint8_t  est[FZ_LANE][FZ_EDEP];
    uint64_t arg[2];
    uint32_t lsz[3];
    uint32_t gsz[3];
    uint32_t gid[3];
    uint32_t nl;
    uint8_t  rev;
    uint8_t  lst;
    uint8_t  trp;
    uint8_t  rzv;
    uint32_t key[FZ_LANE];
    uint32_t rnd[FZ_LANE];
    uint64_t bc[FZ_LANE];
    uint32_t gpc;
    uint32_t now;
    uint64_t step;
    uint32_t err;
} fz_mac_t;

/* ---- tests/fuzz ---- */

int      fz_gen(fz_gen_t *g, lt_blk_t *b, fz_cov_t *c, uint64_t sd,
                uint32_t pin);
uint32_t fz_nbar(const lt_blk_t *b);
void     fz_run(fz_mac_t *m, const lt_blk_t *b, uint32_t nl);

int      fz_one(uint64_t sd, uint32_t pin, fz_cov_t *c, int loud);
int      fz_soak(uint64_t sd, uint64_t n, uint32_t pin, fz_cov_t *c,
                 int loud);
void     fz_rep(FILE *f, const fz_cov_t *c);

uint32_t fg_np(void);
int      fg_one(uint64_t sd, fg_cov_t *c, int loud);
int      fg_soak(uint64_t sd, uint64_t n, fg_cov_t *c, int loud);
void     fg_rep(FILE *f, const fg_cov_t *c);

int         fz_two(const lt_blk_t *b, uint64_t sd);
const char *fz_what(void);
void        fz_ivm(int on);

#endif /* LTFZ_H */
