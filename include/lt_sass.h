/*
 * lt_sass.h — NVIDIA SASS front end.
 *
 * Every bit position was transcribed from Mesa's NAK encoder, and the
 * commit it came from reaches the table as data.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_SASS_H
#define LT_SASS_H

#include "lt.h"
#include "lt_blk.h"
#include "lt_prm.h"
#include "lt_xdis.h"
#include "sass_tgt.h"
#include "sass_fld.h"

/* ---- Ceilings ---- */

#define LT_MAX_SNAME  16u
#define LT_MAX_SFN    64u
#define LT_MAX_SSITE  512u
#define LT_MAX_SCBK   32u

/* ---- Instruction flags ---- */

#define LT_SF_BRANCH  0x01u
#define LT_SF_EXIT    0x02u
#define LT_SF_WAIT    0x04u
#define LT_SF_REL     0x08u

/* ---- Slot parts ---- */

#define LT_SS_REG  0x01u
#define LT_SS_IMM  0x02u
#define LT_SS_CBO  0x04u
#define LT_SS_CBI  0x08u
#define LT_SS_UR   0x10u
#define LT_SS_NEG  0x20u
#define LT_SS_ABS  0x40u
#define LT_SS_CX   0x80u
#define LT_SS_SWZ  0x100u

typedef enum {
    LT_SK_NONE = 0,
    LT_SK_REG,
    LT_SK_IMM,
    LT_SK_CB,
    LT_SK_UREG,
    LT_SK_COUNT
} lt_skind_t;

/* ---- Generated tables ---- */

typedef struct {
    uint8_t hi;
    uint8_t lo;
} lt_sbit_t;

typedef struct {
    lt_sbit_t reg;
    lt_sbit_t imm;
    lt_sbit_t cbo;
    lt_sbit_t cbi;
    lt_sbit_t ur;
    lt_sbit_t swz;
    uint8_t   neg;
    uint8_t   abs;
    uint8_t   cx;
    uint32_t  has;
} lt_sslot_t;

typedef struct {
    lt_skind_t bkind;
    uint8_t    bsrc;
    uint8_t    csrc;
} lt_sform_t;

typedef struct {
    uint8_t id;
    uint8_t hi;
    uint8_t lo;
    uint8_t src;
} lt_sfld_t;

typedef struct {
    uint16_t    op;
    uint8_t     fixed;
    uint8_t     forms;
    uint8_t     srcs;
    uint8_t     mods;
    uint8_t     lo;
    uint8_t     hi;
    uint32_t    flags;
    uint16_t    fbase;
    uint16_t    fcnt;
    int16_t     rel;
    const char *mnem;
} lt_si_t;

typedef struct {
    uint16_t mask;
    uint16_t sig;
    uint16_t idx;
} lt_smat_t;

/* ---- What a field's values are called ---- */

typedef enum {
    LT_SV_NONE = 0,
    LT_SV_NUM,
    LT_SV_UNNAMED,
    LT_SV_REG,
    LT_SV_UREG,
    LT_SV_PRED,
    LT_SV_UPRED,
    LT_SV_NAMED,
    LT_SV_COUNT
} lt_svk_t;

typedef struct {
    uint8_t     fld;
    uint8_t     val;
    const char *mnem;
    const char *name;
} lt_sval_t;

extern const uint8_t     lt_svsnt[LT_SV_COUNT];
extern const char *const lt_svsnm[LT_SV_COUNT];
extern const uint8_t     lt_svknd[];
extern const lt_sval_t   lt_svtb[];
extern const uint32_t    lt_svtbn;

lt_svk_t    lt_svkd(const char *mn, uint32_t f);
const char *lt_svnm(const char *mn, uint32_t f, uint64_t v);
int         lt_svfv(const char *mn, uint32_t f, const char *nm, uint64_t *v);

extern const lt_sslot_t  lt_sslot[2][3];
extern const lt_sform_t  lt_sform[8];
extern const lt_sfld_t   lt_sfld[];
extern const uint32_t    lt_sfldn;
extern const lt_si_t     lt_sins[];
extern const uint32_t    lt_sinsn;
extern const lt_smat_t   lt_smat[];
extern const uint32_t    lt_smatn;
extern const uint32_t    lt_scomn;
extern const uint8_t     lt_sprdf;
extern const uint8_t     lt_snotf;
extern const uint8_t     lt_sctlf[];
extern const uint32_t    lt_sctln;
extern const char *const lt_sfnm[];
extern const char *const lt_sprov;
extern const char *const lt_sprov2;
extern const char *const lt_sprobed[];
extern const uint32_t    lt_sprobedn;
extern const char *const lt_sfsrc[];
extern const uint32_t    lt_sfsrcn;
extern const uint32_t    lt_stgtsm[];
extern const uint32_t    lt_stgtn;

const char *lt_sfsc(const char *mn, uint32_t f);

/* ---- Decoded instruction ---- */

typedef struct {
    lt_skind_t kind;
    uint32_t   reg;
    uint32_t   imm;
    uint32_t   cbi;
    uint32_t   cbo;
    uint8_t    neg;
    uint8_t    abs;
    uint8_t    swz;
    uint8_t    cx;
} lt_ssrc_t;

typedef struct {
    const char *mnem;
    uint32_t    op;
    uint32_t    form;
    uint32_t    flags;
    int64_t     rel;
    lt_ssrc_t   src[3];
    uint64_t    f[LT_SN_COUNT];
    uint8_t     on[LT_SN_COUNT];
} lt_sinst_t;

/* ---- Generated lowering ---- */

typedef struct {
    uint8_t idx;
    uint8_t sr;
} lt_ssr_t;

#define LT_SCB_ZERO  0xFFu

typedef struct {
    uint16_t off;
    uint8_t  sr;
} lt_scb_t;

extern const lt_scb_t    lt_sass_cbank[];
extern const uint32_t    lt_sass_cbankn;
extern const char *const lt_sass_cbsrc;

extern const lt_ssr_t    lt_sass_sreg[];
extern const uint32_t    lt_sass_sregn;
extern const char *const lt_sass_srsrc;

extern const char *const lt_sass_imod[];
extern const uint32_t    lt_sass_imodn;
extern const lt_lstep_t  lt_sass_lstep[];
extern const lt_lrule_t  lt_sass_lrule[];
extern const uint32_t    lt_sass_lrulen;
extern const char *const lt_sass_lsrc;
extern const lt_mmap_t   lt_sass_mord[];
extern const uint32_t    lt_sass_mordn;
extern const lt_mmap_t   lt_sass_mscp[];
extern const uint32_t    lt_sass_mscpn;
extern const uint8_t     lt_sass_mfd;
extern const uint8_t     lt_sass_mfs;
extern const lt_macc_t   lt_sass_acc[];
extern const uint32_t    lt_sass_accn;
extern const char *const lt_sass_msrc;

/* ---- Kernel parameters ---- */

#define LT_MAX_SPRM  64u

typedef struct {
    uint16_t off[LT_MAX_SPRM];
    uint16_t siz[LT_MAX_SPRM];
    uint32_t n;
    uint32_t cbase;
    uint32_t psize;
} lt_prms_t;

/* ---- Kernel descriptor ---- */

typedef struct {
    uint32_t sect;
    uint32_t code;
    uint32_t size;
    uint32_t cbank;
    uint32_t cbase;
    uint32_t psize;
    uint32_t smem;
    uint32_t lmem;
} lt_skd_t;

/* ---- What a kernel says about itself ---- */

#define LT_KA_MTHR 0x01u
#define LT_KA_LMEM 0x02u
#define LT_KA_REGS 0x04u
#define LT_KA_PTX  0x08u

typedef struct {
    uint32_t have;
    uint32_t mthr;
    uint32_t smem;
    uint32_t cmem;
    uint32_t lmem;
    uint32_t regs;
    uint32_t ptx;
    uint32_t bin;
} lt_skat_t;

/* ---- The call graph a kernel reaches ---- */

typedef struct {
    const uint8_t *p;
    uint32_t       sect;
    uint32_t       base;
    uint32_t       size;
    uint32_t       sym;
} lt_sfn_t;

typedef struct {
    uint32_t caller;
    uint32_t callee;
    uint32_t at;
} lt_ssite_t;

/* ---- A constant bank beside the one holding parameters ---- */

typedef struct {
    uint32_t at;
    uint32_t size;
    uint32_t sect;
} lt_scbk_t;

/* ---- Lowering state ---- */

typedef struct {
    lt_blk_t       *b;
    lt_vmap_t      *vm;
    const lt_skd_t *kd;
    const lt_img_t *img;
    lt_stgt_t       sm;
    lt_xtg_t        tg;
    lt_sfn_t        fn[LT_MAX_SFN];
    uint32_t        nfn;
    uint32_t        cur;
    uint32_t        uni;
    lt_ssite_t      site[LT_MAX_SSITE];
    uint32_t        nsite;
    lt_scbk_t       cbk[LT_MAX_SCBK];
} lt_slw_t;

/* ---- src/fe/sass ---- */

const lt_si_t *lt_sent(uint32_t op, lt_stgt_t sm);
lt_res_t lt_sdec(lt_sinst_t *out, uint64_t lo, uint64_t hi, lt_stgt_t sm);
lt_res_t lt_stgt(const lt_img_t *img, lt_stgt_t *out);

void     lt_slini(lt_slw_t *s, lt_blk_t *b, lt_vmap_t *vm, lt_stgt_t sm,
                  const lt_skd_t *kd);
lt_res_t lt_slrul(const lt_sinst_t *i, lt_lrule_t *out);
lt_res_t lt_slem(lt_slw_t *s, const lt_sinst_t *i, uint32_t at);
lt_res_t lt_slpre(lt_slw_t *s);
lt_res_t lt_slkrn(lt_slw_t *s, const uint8_t *code, uint32_t size);
lt_res_t lt_slimg(lt_slw_t *s, const lt_img_t *img, const char *name);
lt_res_t lt_slgrf(lt_slw_t *s, const lt_img_t *img, const char *name);

uint32_t    lt_snkr(const lt_img_t *img);
const char *lt_sknm(const lt_img_t *img, uint32_t n);
lt_res_t    lt_skd(lt_skd_t *kd, const lt_img_t *img, const char *name,
                   uint32_t cbase);
lt_res_t    lt_scal(lt_sfn_t *fn, const lt_img_t *img, uint32_t sym);
lt_res_t    lt_sprm(lt_prms_t *pr, const lt_img_t *img, const char *name);
lt_res_t    lt_sshp(lt_kprm_t *kp, const lt_img_t *img, const char *name,
                    uint32_t cbase);
lt_res_t    lt_skat(lt_skat_t *ka, const lt_img_t *img, const char *name);

#endif
