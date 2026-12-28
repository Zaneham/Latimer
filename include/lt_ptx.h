/*
 * lt_ptx.h — NVIDIA PTX front end.
 *
 * PTX is a published language, so this is a parser over a documented
 * grammar rather than anything derived from a disassembler. It does help when you've already made a compiler 
 * with this
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_PTX_H
#define LT_PTX_H

#include "lt.h"
#include "lt_ir.h"
#include "lt_blk.h"

/* ---- Ceilings ---- */

#define LT_MAX_PFN    4096u
#define LT_MAX_PEL    262144u
#define LT_MAX_PPARM  64u
#define LT_MAX_PTGT   32u
#define LT_MAX_POPS   40u
#define LT_MAX_PMOD   8u
#define LT_MAX_PTYP   4u
#define LT_MAX_PGTOK  4096u
#define LT_MAX_PLEAD  4u
#define LT_MAX_PDTOK  64u
#define LT_MAX_PALN   4096u
#define LT_MAX_PSPC   (16u * 1024u * 1024u)
#define LT_MAX_PCTOK  1024u
#define LT_MAX_PCFWD  256u
#define LT_MAX_PDCL   1024u
#define LT_MAX_PCDEP  16u
#define LT_MAX_PSLT   512u
#define LT_MAX_PSHA   64u

/* ---- Tokens ---- */

typedef enum {
    LT_P_END = 0,
    LT_P_IDENT,
    LT_P_DIR,
    LT_P_REG,
    LT_P_LABEL,
    LT_P_NUM,
    LT_P_PUNCT,
    LT_P_BAD
} lt_pkind_t;

typedef struct {
    lt_pkind_t  kind;
    const char *s;
    uint32_t    n;
    uint32_t    line;
} lt_ptk_t;

typedef struct {
    const char *text;
    uint32_t    size;
    uint32_t    pos;
    uint32_t    line;
} lt_plex_t;

/* ---- Module ---- */

typedef struct {
    char        name[LT_MAX_NAME];
    const char *pnm[LT_MAX_PPARM];
    uint32_t    pnn[LT_MAX_PPARM];
    uint32_t    psz[LT_MAX_PPARM];
    uint8_t     preg[LT_MAX_PPARM];
    uint32_t    nparam;
    const char *nm;
    uint32_t    nmn;
    const char *rnm;
    uint32_t    rnn;
    uint32_t    rsz;
    uint32_t    nret;
    uint8_t     rreg;
    uint32_t    line;
    uint32_t    bpos;
    uint32_t    bline;
    uint8_t     entry;
} lt_pfn_t;

/* ---- Body elements ---- */

typedef enum {
    LT_PO_NONE = 0,
    LT_PO_REG,
    LT_PO_IMM,
    LT_PO_MEM,
    LT_PO_SYM
} lt_pokind_t;

typedef struct {
    lt_pokind_t kind;
    const char *s;
    uint32_t    n;
    int64_t     imm;
    int64_t     off;
} lt_pop_t;

typedef enum {
    LT_PE_END = 0,
    LT_PE_INSN,
    LT_PE_LABEL,
    LT_PE_DECL,
    LT_PE_CALL
} lt_pekind_t;

typedef enum {
    LT_PS_NONE = 0,
    LT_PS_LOCAL,
    LT_PS_SHARED,
    LT_PS_GLOBAL,
    LT_PS_PARAM
} lt_pspc_t;

typedef struct {
    lt_pekind_t kind;
    const char *name;
    uint32_t    namen;
    const char *pred;
    uint32_t    predn;
    uint8_t     pneg;
    uint8_t     spc;
    uint8_t     ext;
    uint8_t     dyn;
    const char *sym;
    uint32_t    symn;
    uint32_t    dsz;
    uint32_t    dal;
    uint32_t    iwid;
    uint32_t    ipos;
    uint32_t    iend;
    lt_pop_t    ops[LT_MAX_POPS];
    uint32_t    nop;
    uint32_t    nret;
    uint32_t    vec;
    uint32_t    vat;
    uint32_t    line;
    const char *cal;
    uint32_t    caln;
    uint8_t     ind;
    uint8_t     live;
} lt_pel_t;

typedef struct {
    const char *text;
    uint32_t    size;
    uint32_t    vmaj;
    uint32_t    vmin;
    char        target[LT_MAX_PTGT];
    uint32_t    abits;
    uint32_t    ndcl;
    uint32_t    dpos[LT_MAX_PDCL];
    uint32_t    dln[LT_MAX_PDCL];
    uint32_t    nfn;
    lt_pfn_t    fns[LT_MAX_PFN];
} lt_pmod_t;

/* ---- Opcode decomposition ---- */

typedef enum {
    LT_PT_NONE = 0,
    LT_PT_PRED,
    LT_PT_S8,  LT_PT_S16, LT_PT_S32, LT_PT_S64,
    LT_PT_U8,  LT_PT_U16, LT_PT_U32, LT_PT_U64,
    LT_PT_B8,  LT_PT_B16, LT_PT_B32, LT_PT_B64,
    LT_PT_F16, LT_PT_F32, LT_PT_F64,
    LT_PT_BF16,
    LT_PT_COUNT
} lt_ptype_t;

extern const lt_mmap_t lt_ptx_mord[];
extern const uint32_t   lt_ptx_mordn;
extern const lt_mmap_t lt_ptx_mscp[];
extern const uint32_t   lt_ptx_mscpn;
extern const uint8_t    lt_ptx_mfd;
extern const uint8_t    lt_ptx_mfs;
extern const char *const lt_ptx_msrc;

typedef struct {
    const char *base;
    uint32_t    basen;
    uint32_t    n;
    const char *mods[LT_MAX_PMOD];
    uint32_t    modn[LT_MAX_PMOD];
    uint32_t    nmod;
    lt_ptype_t  types[LT_MAX_PTYP];
    uint32_t    ntype;
} lt_pdec_t;

/* ---- Base opcode table ---- */

typedef enum {
    LT_PC_MISC = 0,
    LT_PC_ARITH,
    LT_PC_MOVE,
    LT_PC_CVT,
    LT_PC_CMP,
    LT_PC_SEL,
    LT_PC_LOAD,
    LT_PC_STORE,
    LT_PC_CTRL,
    LT_PC_COUNT
} lt_pclass_t;

#define LT_PF_BRANCH  0x01u
#define LT_PF_EXIT    0x02u
#define LT_PF_UNCOND  0x04u

typedef struct {
    const char  *base;
    lt_pclass_t  cls;
    uint32_t     flags;
} lt_pi_t;

extern const lt_pi_t      lt_ptx_ins[];
extern const uint32_t     lt_ptx_insn;
extern const char *const  lt_ptx_src;

/* ---- Lowering to Lingua ---- */

typedef struct {
    const char *name;
    lt_isreg_t  reg;
} lt_psr_t;

extern const lt_psr_t    lt_ptx_sreg[];
extern const uint32_t    lt_ptx_sregn;
extern const char *const lt_ptx_srsrc;

extern const char *const lt_ptx_imod[];
extern const uint32_t    lt_ptx_imodn;
extern const lt_lstep_t  lt_ptx_lstep[];
extern const lt_lrule_t  lt_ptx_lrule[];
extern const uint32_t    lt_ptx_lrulen;
extern const char *const lt_ptx_lsrc;

/* ---- src/fe/ptx ---- */

void     lt_plini(lt_plex_t *lx, const char *text, uint32_t size);
lt_res_t lt_ptok(lt_plex_t *lx, lt_ptk_t *t);
lt_res_t lt_pmod(lt_pmod_t *m, const char *text, uint32_t size);
int      lt_peq(const lt_ptk_t *t, const char *lit);
lt_res_t lt_pseek(const lt_pmod_t *m, uint32_t fn, lt_plex_t *lx);
lt_res_t lt_pel(lt_plex_t *lx, lt_pel_t *e);
lt_res_t lt_pdec(const char *op, uint32_t n, lt_pdec_t *d);
const char *lt_ptnm(lt_ptype_t t);
lt_res_t lt_plook(const char *base, uint32_t n, lt_pi_t *out);
lt_res_t lt_plow(const lt_pdec_t *d, lt_ltype_t ty, lt_lrule_t *out);
lt_res_t lt_pemit(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                  const lt_pel_t *e);
lt_res_t lt_pkern(lt_blk_t *b, lt_vmap_t *vm, const lt_pmod_t *m,
                  uint32_t fn);

#endif /* LT_PTX_H */
