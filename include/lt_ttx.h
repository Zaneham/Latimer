/*
 * lt_ttx.h — Tensix front end.
 *
 * The architecture enum is generated from spec/ttx/archs.spec, and the
 * tables from spec/ttx/<arch>.spec, one 32-bit word with the opcode on top.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_TTX_H
#define LT_TTX_H

#include "lt.h"
#include "lt_blk.h"
#include "ttx_arch.h"
#include "ttx_fld.h"
#include "ttx_state.h"

/* ---- Ceilings ---- */

#define LT_MAX_TF     16u
#define LT_MAX_TMASK  8u
#define LT_MAX_TMOD   12u
#define LT_MAX_TNAME  4u
#define LT_MAX_TAMOD  8u
#define LT_T_DROW     1024u
#define LT_T_DCOL     16u
#define LT_T_DSIZE    (LT_T_DROW * LT_T_DCOL * 2u)

/* ---- Generated tables ---- */

typedef struct {
    const char *name;
    uint8_t     lo;
    uint8_t     w;
} lt_tf_t;

typedef struct {
    uint8_t     op;
    uint8_t     nf;
    uint16_t    fbase;
    const char *mnem;
} lt_ti_t;

extern const lt_tf_t   lt_ttx_fld[];
extern const uint32_t  lt_ttx_fldn;
extern const lt_ti_t   lt_ttx_ins[];
extern const uint32_t  lt_ttx_insn;
extern const int16_t   lt_ttx_idx[];
extern const char *const lt_ttx_src[];
extern const char *const lt_ttx_fnm[];

/* ---- Generated device state map ---- */

typedef struct {
    uint8_t  bank;
    int16_t  idx;
    uint8_t  sh;
    uint32_t mask;
} lt_tst_t;

typedef struct {
    uint8_t lbits;
    uint8_t sbits;
    uint8_t lconv;
    uint8_t sconv;
} lt_tdf_t;

extern const lt_tst_t     lt_ttx_st[][LT_TS_COUNT];
extern const lt_tdf_t     lt_ttx_dfmt[][16];
extern const char *const  lt_ttx_stnm[];
extern const char *const  lt_ttx_cvnm[];
extern const char *const  lt_ttx_stsrc;

/* ---- What is not ready on the next cycle ---- */

typedef struct {
    const char *mnem;
    uint16_t    mods;
    uint8_t     lo;
    uint8_t     hi;
} lt_tlate_t;

typedef struct {
    uint8_t lo;
    uint8_t hi;
} lt_tspan_t;

typedef struct {
    const char *mnem;
    uint8_t     bhi;
    uint8_t     blo;
    uint8_t     mask;
    uint8_t     lo;
    uint8_t     hi;
} lt_tblind_t;

extern const lt_tlate_t  lt_ttx_late[];
extern const uint32_t    lt_ttx_laten;
extern const lt_tspan_t  lt_ttx_stall[];
extern const uint32_t    lt_ttx_stalln;
extern const lt_tblind_t lt_ttx_blind[];
extern const uint32_t    lt_ttx_blindn;

/* ---- Decoded instruction ---- */

typedef struct {
    const char *mnem;
    uint32_t    op;
    uint32_t    nf;
    const char *fnm[LT_MAX_TF];
    uint32_t    fv[LT_MAX_TF];
} lt_tinst_t;

/* ---- Generated lowering ---- */

extern const char *const lt_ttx_imod[];
extern const uint32_t    lt_ttx_imodn;
extern const lt_lstep_t  lt_ttx_lstep[];
extern const lt_lrule_t  lt_ttx_lrule[];
extern const uint32_t    lt_ttx_lrulen;
extern const char *const lt_ttx_lsrc;

/* ---- Device state ---- */

typedef struct {
    uint32_t   v[LT_TS_COUNT];
    uint64_t   got;
    lt_tarch_t arch;
} lt_tcfg_t;

typedef struct {
    uint32_t row;
    uint32_t row2;
    uint32_t odd;
    uint8_t  bits;
    uint8_t  conv;
} lt_tdst_t;

/* ---- Lowering state ---- */

typedef struct {
    lt_blk_t  *b;
    lt_vmap_t *vm;
    lt_tarch_t arch;
    lt_tcfg_t  cfg;
    int32_t    cur;
    int32_t    mask[LT_MAX_TMASK];
    uint32_t   nmask;
} lt_tlw_t;

/* ---- src/fe/ttx ---- */

lt_res_t lt_tdec(lt_tinst_t *out, uint32_t word, lt_tarch_t arch);

void     lt_tcini(lt_tcfg_t *c, lt_tarch_t arch);
lt_res_t lt_tcset(lt_tcfg_t *c, uint32_t f, uint32_t v);
int      lt_tcgot(const lt_tcfg_t *c, uint32_t f);
uint32_t lt_tcval(const lt_tcfg_t *c, uint32_t f);
void     lt_tcbad(lt_tcfg_t *c, uint32_t f);
int      lt_tccfg(lt_tcfg_t *c, const lt_tinst_t *i);
lt_res_t lt_tscfg(const lt_tinst_t *i, uint32_t at);
lt_res_t lt_tcwai(const lt_tcfg_t *c, const lt_tinst_t *i, uint32_t at);
lt_res_t lt_tcadr(lt_tcfg_t *c, const lt_tinst_t *i, uint32_t at, int st,
                  lt_tdst_t *out);

void     lt_tlini(lt_tlw_t *g, lt_blk_t *b, lt_vmap_t *vm, lt_tarch_t arch);
int32_t  lt_tlreg(lt_tlw_t *g, uint32_t n);
int32_t  lt_tlrd(lt_tlw_t *g, uint32_t n, lt_itype_t ty, uint32_t line);
lt_res_t lt_tdlo(lt_tlw_t *g, const lt_tinst_t *i, uint32_t at);
lt_res_t lt_tmod(char *out, uint32_t n, const lt_tinst_t *i);
lt_res_t lt_tlrul(const lt_tinst_t *i, lt_lrule_t *out);
lt_res_t lt_tlem(lt_tlw_t *g, const lt_tinst_t *i, uint32_t at);

#endif
