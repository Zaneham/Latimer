/*
 * lt_gcn.h — AMDGCN front end.
 *
 * The target enum and the operand field enum are generated from
 * spec/gcn, so release order and field identity live in the spec rather
 * than in the order this header declares.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_GCN_H
#define LT_GCN_H

#include "lt.h"
#include "lt_ir.h"
#include "lt_blk.h"
#include "lt_prm.h"
#include "lt_xdis.h"
#include "gcn_tgt.h"
#include "gcn_fld.h"
#include "gcn_opmod.h"

/* ---- Ceilings ---- */

#define LT_MAX_GDW    3u
#define LT_MAX_GMASK  16u
#define LT_MAX_GFWD   32u
#define LT_GS_WORDS   4u
#define LT_GF_WORDS   (((uint32_t)LT_GF_COUNT + 63u) / 64u)
#define LT_MAX_GNAME  16u
#define LT_MAX_GPCR   4u
#define LT_MAX_GFRM   4u
#define LT_MAX_GCAL   32u

/* ---- Instruction flags ---- */

#define LT_F_BRANCH   0x01u
#define LT_F_EXIT     0x02u
#define LT_F_UNCOND   0x04u
#define LT_F_DIVERGE  0x08u
#define LT_F_WAIT     0x10u
#define LT_F_REL      0x20u

/* ---- Operand modifier tables ---- */

typedef struct {
    uint8_t     fld;
    uint32_t    lo;
    uint32_t    hi;
    uint32_t    sub;
    uint8_t     prm;
    uint8_t     tlo;
    uint8_t     thi;
} lt_gdpp_t;

typedef struct {
    const char *name;
    uint8_t     code;
    uint8_t     off;
    uint8_t     wid;
} lt_gsel_t;

extern const lt_gdpp_t   lt_gcn_dpp[];
extern const uint32_t    lt_gcn_dppn;
extern const lt_gsel_t   lt_gcn_sel[];
extern const uint32_t    lt_gcn_seln;
extern const char *const lt_gcn_dsrc;

/* ---- Generated table entry ---- */

typedef struct {
    uint16_t    op;
    uint8_t     lo;
    uint8_t     hi;
    uint32_t    flags;
    uint32_t    pmask;
    uint32_t    pval;
    const char *mnem;
    const char *fmt;
} lt_gi_t;

/* ---- Generated tables ---- */

typedef struct {
    uint8_t     id;
    uint8_t     hi;
    uint8_t     lo;
} lt_gfld_t;

typedef struct {
    uint32_t    mask;
    uint32_t    sig;
    uint32_t    opn;
    uint32_t    oplo;
    uint32_t    stride;
    uint32_t    xbase;
    uint32_t    fbase;
    uint32_t    nfld;
    uint8_t     tgt;
    uint8_t     ndw;
    const char *name;
    const char *src;
} lt_gfmt_t;

extern const char *const lt_gcn_fnm[];
extern const lt_gfld_t lt_gcn_fld[];
extern const lt_gfmt_t lt_gcn_fmt[];
extern const uint32_t  lt_gcn_fmtn;
extern const lt_gi_t   lt_gcn_ins[];
extern const uint32_t  lt_gcn_insn;

extern const int16_t   lt_gcn_idx[];

/* ---- What a source operand value is called ---- */

typedef struct {
    uint16_t    lit;
    uint16_t    sgpr;
    uint16_t    vbase;
    uint16_t    vgpr;
} lt_gopr_t;

typedef struct {
    uint16_t    v;
    uint8_t     lo;
    uint8_t     hi;
    const char *nm;
} lt_gonm_t;

extern const char *const lt_gcn_tnm[];
extern const lt_gopr_t   lt_gcn_opr[];
extern const lt_gonm_t   lt_gcn_onm[];
extern const uint32_t    lt_gcn_onmn;
extern const char *const lt_gcn_osrc;

extern const char *const lt_gcn_imod[];
extern const uint32_t    lt_gcn_imodn;
extern const lt_lstep_t  lt_gcn_lstep[];
extern const lt_lrule_t  lt_gcn_lrule[];
extern const uint32_t    lt_gcn_lrulen;
extern const char *const lt_gcn_lsrc;

/* ---- Kernel argument kinds ---- */

typedef struct {
    const char *name;
    lt_kkind_t  kind;
} lt_gkind_t;

extern const lt_gkind_t  lt_gcn_kind[];
extern const uint32_t    lt_gcn_kindn;
extern const char *const lt_gcn_ksrc;

/* ---- Wait counters ---- */

#define LT_GW_RET    0u
#define LT_GW_NORET  1u
#define LT_GW_ANY    2u
#define LT_GW_NONE   255u

typedef struct {
    const char *name;
    uint8_t     lo;
    uint8_t     hi;
} lt_gctr_t;

typedef struct {
    const char *fmt;
    uint8_t     kind;
    uint8_t     ctr;
    uint8_t     ord;
    uint8_t     wgt;
    uint8_t     lo;
    uint8_t     hi;
} lt_gfeed_t;

typedef struct {
    const char *name;
    uint8_t     ctr;
    uint8_t     alo;
    uint8_t     ahi;
    uint8_t     blo;
    uint8_t     bhi;
    uint8_t     sgpr;
    uint8_t     lo;
    uint8_t     hi;
} lt_gwait_t;

extern const lt_gctr_t   lt_gcn_ctr[];
extern const uint32_t    lt_gcn_ctrn;
extern const lt_gfeed_t  lt_gcn_feed[];
extern const uint32_t    lt_gcn_feedn;
extern const lt_gwait_t  lt_gcn_wait[];
extern const uint32_t    lt_gcn_waitn;

/* ---- What a wait or cache instruction is worth ---- */

#define LT_GM_ANY   0u
#define LT_GM_NONE  1u
#define LT_GM_SC0   2u
#define LT_GM_SC1   3u
#define LT_GM_BOTH  4u
#define LT_GM_GLC   5u
#define LT_GM_DLC   6u
#define LT_GM_GD    7u
#define LT_GM_CU    8u
#define LT_GM_SE    9u
#define LT_GM_DEV   10u
#define LT_GM_SYS   11u

typedef struct {
    const char *name;
    uint8_t     lo;
    uint8_t     hi;
    uint8_t     bits;
    uint8_t     ord;
    uint8_t     scp;
} lt_gmem_t;

extern const lt_gmem_t   lt_gcn_mem[];
extern const uint32_t    lt_gcn_memn;

/* ---- What an access is worth ---- */

#define LT_GK_LOAD  0u
#define LT_GK_STORE 1u
#define LT_GK_ATOM  2u

#define LT_GA_VMEM  0u
#define LT_GA_LDS   1u

typedef struct {
    uint8_t     kind;
    uint8_t     space;
    uint8_t     lo;
    uint8_t     hi;
    uint8_t     bits;
    uint8_t     ord;
    uint8_t     scp;
} lt_gacc_t;

extern const lt_gacc_t   lt_gcn_acc[];
extern const uint32_t    lt_gcn_accn;

/* ---- Decoded instruction ---- */

typedef struct {
    const char *mnem;
    const char *fmt;
    uint32_t    op;
    uint32_t    flags;
    int32_t     simm;
    uint32_t    len;
    uint32_t    lit;
    uint64_t    has[LT_GF_WORDS];
    uint32_t    f[LT_GF_COUNT];
    uint8_t     fw[LT_GF_COUNT];
} lt_inst_t;

/* ---- What hardware puts in the user SGPRs before the first instruction ---- */

typedef enum {
    LT_GU_PSB = 0,
    LT_GU_DISP,
    LT_GU_QUEUE,
    LT_GU_KARG,
    LT_GU_DID,
    LT_GU_FSI,
    LT_GU_PSS,
    LT_GU_COUNT
} lt_gusgpr_t;

#define LT_GU_NONE 0xFFFFFFFFu

/* ---- Kernel descriptor ---- */

typedef struct {
    uint32_t    code;
    uint32_t    size;
    uint32_t    kprop;
    uint32_t    rsrc1;
    uint32_t    rsrc2;
    uint32_t    kargsz;
    uint32_t    groupsz;
    uint32_t    privsz;
} lt_gkd_t;

/* ---- Lowering state ---- */

typedef struct {
    uint32_t    at;
    uint32_t    nmask;
    uint32_t    ndep;
    int32_t     mask[LT_MAX_GMASK];
    uint8_t     pdep[LT_MAX_GMASK];
    uint8_t     psrc[LT_MAX_GMASK];
} lt_gfwd_t;

typedef struct {
    int64_t     off;     /* from the kernel's first byte */
    uint32_t    lit;
    uint8_t     reg;
    uint8_t     st;
} lt_gpcr_t;

typedef struct {
    uint32_t    lo;
    uint32_t    hi;
    uint32_t    ret;
    uint32_t    id;
    uint32_t    sd;
    lt_xtg_t    tg;
} lt_gfrm_t;

typedef struct {
    lt_blk_t   *b;
    lt_vmap_t  *vm;
    lt_gtgt_t   tgt;
    int32_t     mask[LT_MAX_GMASK];
    uint32_t    nmask;
    uint8_t     pdep[LT_MAX_GMASK];
    uint8_t     psrc[LT_MAX_GMASK];
    uint32_t    ndep;
    uint32_t    sm[LT_GS_WORDS];
    lt_xtg_t    tg;
    lt_gfwd_t   fw[LT_MAX_GFWD];
    uint32_t    nfw;
    uint8_t     dead;
    uint8_t     ieee;

    uint8_t     trk;     /* EXEC is a value of its own */
    uint8_t     turn;    /* something here takes a complement */
    uint8_t     pair;    /* something here reads a mask as 64 bits */
    uint8_t     open;
    uint8_t     all;     /* nothing has narrowed EXEC yet */
    uint32_t    xlim;

    const uint8_t  *vw;
    const lt_img_t *img;
    uint32_t    vn;
    uint32_t    vk;
    uint8_t     live;    /* the launch hands over the kernel's own address */
    uint8_t     praw;
    uint64_t    dlo;
    uint64_t    dhi;
    lt_gpcr_t   pc[LT_MAX_GPCR];
    uint32_t    npc;
    lt_gfrm_t   fr[LT_MAX_GFRM];
    uint32_t    nfr;
    uint32_t    ncal;
} lt_glow_t;

/* ---- src/fe/gcn ---- */

lt_gtgt_t lt_gtgt(uint32_t eflags);
lt_res_t  lt_gdec(lt_inst_t *out, const uint32_t *w, uint32_t n, lt_gtgt_t tgt);
uint32_t  lt_gxlit(const lt_gfmt_t *f, const lt_inst_t *i);
int       lt_gxsrc(uint32_t id);
int       lt_ghas(const lt_inst_t *i, lt_gfid_t f);
void      lt_gset(lt_inst_t *i, uint32_t f);
lt_res_t  lt_gkd(lt_gkd_t *kd, const lt_img_t *img, const char *name);
lt_res_t  lt_gprm(lt_kprm_t *kp, const lt_img_t *img, const char *name);

void      lt_glini(lt_glow_t *g, lt_blk_t *b, lt_vmap_t *vm, lt_gtgt_t tgt);
void      lt_glvw(lt_glow_t *g, const lt_img_t *img, const uint8_t *vw,
                  uint32_t n, uint32_t at);
lt_res_t  lt_gspan(const uint8_t *vw, uint32_t n, uint32_t at, uint32_t size,
                   lt_gtgt_t tgt, uint32_t *out);
lt_res_t  lt_glow(const lt_inst_t *i, lt_gtgt_t tgt, lt_lrule_t *out);
lt_res_t  lt_glowx(const lt_glow_t *g, const lt_inst_t *i, lt_lrule_t *out);
lt_res_t  lt_gemit(lt_glow_t *g, const lt_inst_t *i, uint32_t at);
void      lt_gusr(const lt_gkd_t *kd, uint32_t *out);
lt_res_t  lt_gpre(lt_glow_t *g, const lt_gkd_t *kd);
lt_res_t  lt_gkern(lt_glow_t *g, const uint8_t *code, uint32_t size,
                   const lt_gkd_t *kd);

#endif
