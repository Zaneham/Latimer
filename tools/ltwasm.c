/*
 * ltwasm.c — WebAssembly C ABI bridge for the Latimer web workbench.
 *
 * Exposes static linear-memory arenas and deterministic entry points for
 * container/fatbin inspection, SASS/AMDGCN assembly, disassembly, and
 * round-trip bit-diffing, lowering all four guests into Lingua IR, emitting
 * all eight host back ends with structured metrics, formatting refusals and
 * Booth-compatible abend dumps, and executing/single-stepping kernels in the
 * browser via lt_ivm.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt.h"
#include "lt_abd.h"
#include "lt_amd.h"
#include "lt_blk.h"
#include "lt_cfg.h"
#include "lt_dbg.h"
#include "lt_fat.h"
#include "lt_gas.h"
#include "lt_gcn.h"
#include "lt_ir.h"
#include "lt_ivm.h"
#include "lt_lnch.h"
#include "lt_nv.h"
#include "lt_obs.h"
#include "lt_prm.h"
#include "lt_ptx.h"
#include "lt_rv.h"
#include "lt_sas.h"
#include "lt_sass.h"
#include "lt_sfpu.h"
#include "lt_spv.h"
#include "lt_sve.h"
#include "lt_ttx.h"
#include "lt_why.h"
#include "lt_x86.h"
#include "lt_xlat.h"
#include "lt_xsto.h"
#include "lt_z.h"
#include <assert.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(__wasm__)
#define LTW_EXP __attribute__((visibility("default")))
#else
#define LTW_EXP
#endif

/* ---- Arena capacities ---- */

/* Maximum input byte payload (cubin, hsaco, PTX, assembly, or fatbin). */
#define LTW_ICAP  (8u * 1024u * 1024u)
/* Maximum formatted UTF-8 text/JSON output byte capacity. */
#define LTW_OCAP  (4u * 1024u * 1024u)
/* Maximum binary artefact output capacity (.cubin, .hsaco, .spv, .bin). */
#define LTW_BCAP  (2u * 1024u * 1024u)
/* Scratch execution arena matching ltrun's RN_SCR (1 MiB) for exact digests. */
#define LTW_SCAP  (1u << 20)
/* Offset in SCR where kernel buffers begin, matching ltrun's RN_HEAD. */
#define LTW_HEAD  (1u << 19)

/* Host backend selector constants exported to TypeScript. */
#define LTW_H_X86   0u
#define LTW_H_SVE   1u
#define LTW_H_RV    2u
#define LTW_H_Z     3u
#define LTW_H_SPV   4u
#define LTW_H_AMD   5u
#define LTW_H_NV    6u
#define LTW_H_SFPU  7u

/* ---- Static state ---- */

static uint8_t   IBUF[LTW_ICAP];
static char      TBUF[LTW_ICAP];
static char      OBUF[LTW_OCAP];
static uint8_t   BBUF[LTW_BCAP];
static uint8_t   SEED[LTW_SCAP];
static uint8_t   SCR[LTW_SCAP];
static uint8_t   PBLK[1024];
static uint8_t   GSEG[LT_MAX_GDAT];

static uint32_t  OLEN;
static uint32_t  BLEN;
static uint32_t  NBUF;
static uint32_t  GAP;
static int       HAS_BLK;
static uint32_t  LAST_HOST;
static uint32_t  LAST_SUB;
static int       HAS_HOST;

static lt_img_t  IMG;
static lt_pmod_t PMOD;
static lt_blk_t  BLK;
static lt_vmap_t VMAP;
static lt_kprm_t KPRM;
static lt_ivm_t  IVM;
static lt_lnch_t LNCH;
static lt_abd_t  ABD;

static lt_isa_t  CUR_ISA;
static uint32_t  CUR_TGT;
static uint32_t  CUR_FN;
static char      CUR_NAME[LT_MAX_NAME];
static uint64_t  OV_ARG[LT_MAX_KARG];
static uint8_t   OV_SET[LT_MAX_KARG];

/*
 * ltw_hmod_t — shared union of host backend modules so only one sits in .bss.
 *
 * @x86:  x86-64 host emitter state.
 * @sve:  aarch64 host emitter state.
 * @rv:   RV64 host emitter state.
 * @z:    z/Architecture HLASM emitter state.
 * @spv:  SPIR-V host emitter state.
 * @amd:  AMDGCN host emitter state.
 * @nv:   NVIDIA SASS host emitter state.
 * @sfpu: Tensix SFPU host emitter state.
 */
typedef union {
    lt_xmod_t x86;
    lt_smod_t sve;
    lt_rmod_t rv;
    lt_zmod_t z;
    lt_kmod_t spv;
    lt_amod_t amd;
    lt_nmod_t nv;
    lt_umod_t sfpu;
} ltw_hmod_t;

static ltw_hmod_t HM;

/* ---- Forward prototypes for all exported functions ---- */

LTW_EXP uint8_t *ltw_ibuf(void);
LTW_EXP uint32_t ltw_icap(void);
LTW_EXP char    *ltw_obuf(void);
LTW_EXP uint32_t ltw_ocap(void);
LTW_EXP uint32_t ltw_olen(void);
LTW_EXP uint8_t *ltw_bbuf(void);
LTW_EXP uint32_t ltw_bcap(void);
LTW_EXP uint32_t ltw_blen(void);
LTW_EXP uint8_t *ltw_sbuf(void);
LTW_EXP uint8_t *ltw_seed_ptr(void);
LTW_EXP uint32_t ltw_scap(void);
LTW_EXP uint32_t ltw_head(void);
LTW_EXP uint32_t ltw_nbuf(void);
LTW_EXP uint32_t ltw_gap(void);
LTW_EXP void     ltw_reset(void);
LTW_EXP int32_t  ltw_cset(uint32_t len);
LTW_EXP int32_t  ltw_cput(uint32_t id, uint32_t len);
LTW_EXP uint32_t ltw_copt(void);
LTW_EXP uint32_t ltw_ver(void);
LTW_EXP uint32_t ltw_opts(void);
LTW_EXP uint32_t ltw_whys(void);
LTW_EXP int32_t  ltw_fatn(uint32_t len);
LTW_EXP int32_t  ltw_fatx(uint32_t len, uint32_t idx);
LTW_EXP int32_t  ltw_insp(uint32_t len, uint32_t ghint, uint32_t ahint);
LTW_EXP int32_t  ltw_sasm(uint32_t len, uint32_t sm);
LTW_EXP int32_t  ltw_sdis(uint32_t len, uint32_t sm);
LTW_EXP int32_t  ltw_gasm(uint32_t len, uint32_t gt);
LTW_EXP int32_t  ltw_gdis(uint32_t len, uint32_t gt);
LTW_EXP int32_t  ltw_rtrip(uint32_t isa, uint32_t len, uint32_t tgt);
LTW_EXP int32_t  ltw_xlat(uint32_t len, uint32_t kidx, uint32_t ghint,
                          uint32_t ahint);
LTW_EXP int32_t  ltw_ir(void);
LTW_EXP int32_t  ltw_ir_json(void);
LTW_EXP int32_t  ltw_emit(uint32_t host, uint32_t sub);
LTW_EXP int32_t  ltw_hmeta(void);
LTW_EXP uint32_t ltw_why(void);
LTW_EXP uint32_t ltw_abd(uint32_t host);
LTW_EXP void     ltw_seed(uint32_t mode);
LTW_EXP void     ltw_clra(void);
LTW_EXP void     ltw_sarg(uint32_t idx, uint32_t lo, uint32_t hi);
LTW_EXP int32_t  ltw_run(uint32_t blocks, uint32_t lx, uint32_t ly,
                         uint32_t lz, uint32_t obs_cls);
LTW_EXP int32_t  ltw_step(uint32_t blocks, uint32_t lx, uint32_t ly,
                          uint32_t lz, int32_t budget, int32_t brk_op,
                          uint32_t obs_cls);
LTW_EXP int32_t  ltw_exec(uint32_t blocks, uint32_t lx, uint32_t ly,
                          uint32_t lz, int32_t budget, uint32_t obs_cls);
LTW_EXP uint64_t ltw_slot(uint32_t lane, int32_t v);
LTW_EXP uint32_t ltw_slot_lo(uint32_t lane, int32_t v);
LTW_EXP uint32_t ltw_slot_hi(uint32_t lane, int32_t v);
LTW_EXP uint64_t ltw_msk(uint32_t base);
LTW_EXP uint32_t ltw_msk_lo(uint32_t base);
LTW_EXP uint32_t ltw_msk_hi(uint32_t base);
LTW_EXP uint64_t ltw_fnv(void);
LTW_EXP uint32_t ltw_fnv_lo(void);
LTW_EXP uint32_t ltw_fnv_hi(void);
LTW_EXP uint32_t ltw_obs(void);

/* ---- Output buffer and JSON escaping helpers ---- */

/*
 * oclr — reset OBUF cursor and NUL-terminate at index 0.
 */
static void
oclr(void)
{
    OLEN    = 0u;
    OBUF[0] = '\0';
}

/*
 * oputf — append printf-formatted text to OBUF safely within LTW_OCAP.
 *
 * @fmt: printf format string.
 */
static void __attribute__((format(printf, 1, 2)))
oputf(const char *fmt, ...)
{
    va_list ap;
    int     n;

    if (OLEN + 1u >= LTW_OCAP) return;
    va_start(ap, fmt);
    n = vsnprintf(OBUF + OLEN, (size_t)(LTW_OCAP - OLEN), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if ((uint32_t)n >= LTW_OCAP - OLEN) OLEN = LTW_OCAP - 1u;
    else                                OLEN += (uint32_t)n;
    OBUF[OLEN] = '\0';
}

/*
 * ojson_str — append a JSON-quoted, control-escaped string literal to OBUF.
 *
 * @s: NUL-terminated UTF-8 string (NULL is emitted as "").
 */
static void
ojson_str(const char *s)
{
    oputf("\"");
    if (s != NULL) {
        for (size_t i = 0u; s[i] != '\0'; i++) {
            unsigned char c = (unsigned char)s[i];
            if (c == '"')       oputf("\\\"");
            else if (c == '\\') oputf("\\\\");
            else if (c == '\n') oputf("\\n");
            else if (c == '\r') oputf("\\r");
            else if (c == '\t') oputf("\\t");
            else if (c < 0x20u) oputf("\\u%04x", (unsigned)c);
            else                oputf("%c", (int)c);
        }
    }
    oputf("\"");
}

/*
 * fmt_ir_ins — format a single Lingua IR instruction into bounded @dst.
 *
 * @dst: destination text buffer.
 * @cap: capacity of @dst in bytes.
 * @b:   owning Lingua IR block.
 * @idx: instruction index within @b->ins.
 */
static void
fmt_ir_ins(char *dst, size_t cap, const lt_blk_t *b, uint32_t idx)
{
    const lt_bin_t *n  = &b->ins[idx];
    uint32_t        fl = lt_ir_ops[n->op].flags;
    size_t          at = 0u;
    int             w;

    dst[0] = '\0';
    w = snprintf(dst, cap, "%-9s %-5s", lt_irnm(n->op), lt_itnm(n->ty));
    if (w > 0) at = (size_t)w < cap ? (size_t)w : cap - 1u;
    for (uint32_t k = 0u; k < n->na && at + 1u < cap; k++) {
        int is_lbl = ((fl & LT_IF_LABEL) != 0u && k + 1u == n->na);
        w = snprintf(dst + at, cap - at, "%s %s%d", k ? "," : "",
                     is_lbl ? "L" : "v", n->a[k]);
        if (w > 0) at = (at + (size_t)w < cap) ? (at + (size_t)w) : (cap - 1u);
    }
    if ((fl & LT_IF_IMM) != 0u && at + 1u < cap) {
        w = snprintf(dst + at, cap - at, "%s %lld", n->na ? "," : "",
                     (long long)n->imm);
        if (w > 0) at = (at + (size_t)w < cap) ? (at + (size_t)w) : (cap - 1u);
    }
    if ((fl & LT_IF_SYSREG) != 0u && at + 1u < cap) {
        w = snprintf(dst + at, cap - at, ", %s", lt_srnm((uint32_t)n->imm));
        if (w > 0) at = (at + (size_t)w < cap) ? (at + (size_t)w) : (cap - 1u);
    }
    if ((fl & LT_IF_MODE) != 0u && at + 1u < cap) {
        w = snprintf(dst + at, cap - at, ", %s", lt_cmnm((uint32_t)n->imm));
        if (w > 0) at = (at + (size_t)w < cap) ? (at + (size_t)w) : (cap - 1u);
    }
    if ((fl & LT_IF_MEMORD) != 0u && at + 1u < cap) {
        w = snprintf(dst + at, cap - at, ", %s %s",
                     lt_monm(LT_MORD(n->imm)), lt_msnm(LT_MSCP(n->imm)));
        if (w > 0) at = (at + (size_t)w < cap) ? (at + (size_t)w) : (cap - 1u);
    }
    if ((fl & LT_IF_RND) != 0u && n->op != (uint8_t)LT_IR_CVT && at + 1u < cap) {
        w = snprintf(dst + at, cap - at, ", %s", lt_rmnm((uint32_t)n->imm));
        if (w > 0) at = (at + (size_t)w < cap) ? (at + (size_t)w) : (cap - 1u);
    }
    if (n->op == (uint8_t)LT_IR_CVT && at + 1u < cap) {
        w = snprintf(dst + at, cap - at, ", from %s (%s)",
                     lt_itnm(LT_CSTY(n->imm)), lt_rmnm(LT_CRND(n->imm)));
        if (w > 0) at = (at + (size_t)w < cap) ? (at + (size_t)w) : (cap - 1u);
    }
}

/*
 * mstream_dump_blk — format human-readable Lingua IR block listing into OBUF.
 *
 * @b: lowered Lingua IR block.
 */
static void
mstream_dump_blk(const lt_blk_t *b)
{
    oputf("; kernel %s — %u ops, %u values, %u labels, wave %u (lmem %u, smem %u, gmem %u)\n",
          CUR_NAME[0] ? CUR_NAME : "(unnamed)",
          b->nins, b->nval, b->nlbl, b->wave, b->lmem, b->smem, b->gmem);
    for (uint32_t i = 0u; i < b->nins; i++) {
        char line[192];

        for (uint32_t l = 0u; l < b->nlbl; l++) {
            if (b->lbl[l].at == (int32_t)i)
                oputf("L%u: ; %s\n", l, b->lbl[l].name);
        }
        fmt_ir_ins(line, sizeof line, b, i);
        oputf("%4u  %-56s ; @%u\n", i, line, b->ins[i].line);
    }
    for (uint32_t l = 0u; l < b->nlbl; l++) {
        if (b->lbl[l].at == (int32_t)b->nins)
            oputf("L%u: ; %s\n", l, b->lbl[l].name);
    }
}

/* ---- Arena getters & reset ---- */

/* ltw_ibuf — return base address of static input buffer IBUF. */
uint8_t *ltw_ibuf(void)     { return IBUF; }
/* ltw_icap — return byte capacity of static input buffer IBUF. */
uint32_t ltw_icap(void)     { return LTW_ICAP; }
/* ltw_obuf — return base address of static text/JSON output buffer OBUF. */
char    *ltw_obuf(void)     { return OBUF; }
/* ltw_ocap — return byte capacity of static output buffer OBUF. */
uint32_t ltw_ocap(void)     { return LTW_OCAP; }
/* ltw_olen — return active UTF-8 byte length written in OBUF. */
uint32_t ltw_olen(void)     { return OLEN; }
/* ltw_bbuf — return base address of static binary artefact buffer BBUF. */
uint8_t *ltw_bbuf(void)     { return BBUF; }
/* ltw_bcap — return byte capacity of static binary buffer BBUF. */
uint32_t ltw_bcap(void)     { return LTW_BCAP; }
/* ltw_blen — return active binary byte length written in BBUF. */
uint32_t ltw_blen(void)     { return BLEN; }
/* ltw_sbuf — return base address of 1 MiB kernel execution scratch buffer SCR. */
uint8_t *ltw_sbuf(void)     { return SCR; }
/* ltw_seed_ptr — return base address of 1 MiB reference seed buffer SEED. */
uint8_t *ltw_seed_ptr(void) { return SEED; }
/* ltw_scap — return byte capacity of SCR and SEED (1 MiB). */
uint32_t ltw_scap(void)     { return LTW_SCAP; }
/* ltw_head — return byte offset in SCR where kernel parameter buffers start. */
uint32_t ltw_head(void)     { return LTW_HEAD; }
/* ltw_nbuf — return number of pointer buffers allocated in the last launch. */
uint32_t ltw_nbuf(void)     { return NBUF; }
/* ltw_gap — return byte stride between pointer buffers in the last launch. */
uint32_t ltw_gap(void)      { return GAP; }

/*
 * ltw_reset — reset static translation store, arenas, debugger, and why state.
 */
void
ltw_reset(void)
{
    oclr();
    BLEN     = 0u;
    NBUF     = 0u;
    GAP      = 0u;
    HAS_BLK  = 0;
    HAS_HOST = 0;
    CUR_ISA  = LT_ISA_UNK;
    CUR_TGT  = 0u;
    CUR_FN   = 0u;
    CUR_NAME[0] = '\0';
    lt_wclr();
    lt_oclr();
    lt_oarm(0u);
    lt_dbarm(0);
    (void)lt_xsini(NULL, 0u);
    (void)lt_cfset(NULL);
    ltw_clra();
    ltw_seed(0u);
}

/* ---- Configuration & metadata queries ---- */

/*
 * ltw_cset — apply LT_OPT configuration string stored in IBUF[0..@len).
 *
 * @len: byte length of the LT_OPT specification in IBUF.
 * Returns LT_OK (0) on success or negative lt_res_t on refusal.
 */
int32_t
ltw_cset(uint32_t len)
{
    uint32_t n = (len < LTW_ICAP - 1u) ? len : (LTW_ICAP - 1u);

    memcpy(TBUF, IBUF, n);
    TBUF[n] = '\0';
    lt_wclr();
    return (int32_t)lt_cfset(TBUF);
}

/*
 * ltw_cput — set runtime configuration knob @id from IBUF[0..@len).
 *
 * @id:  knob ordinal in [0, LT_CV_COUNT).
 * @len: byte length in IBUF (0 clears the knob).
 * Returns LT_OK (0) on success or negative lt_res_t on error.
 */
int32_t
ltw_cput(uint32_t id, uint32_t len)
{
    uint32_t n = (len < LTW_ICAP - 1u) ? len : (LTW_ICAP - 1u);

    lt_wclr();
    if (len == 0u) return (int32_t)lt_cfput(id, NULL);
    memcpy(TBUF, IBUF, n);
    TBUF[n] = '\0';
    return (int32_t)lt_cfput(id, TBUF);
}

/*
 * ltw_copt — return the active LT_OPT bitmask from lt_cfg.
 *
 * Returns bitmask of enabled optimisation flags.
 */
uint32_t
ltw_copt(void)
{
    return lt_copt();
}

/*
 * ltw_ver — serialize Latimer version and catalogue counts to JSON in OBUF.
 *
 * Returns byte length written to OBUF.
 */
uint32_t
ltw_ver(void)
{
    oclr();
    (void)lt_xsini(NULL, 0u);
    oputf("{\"version\":");
    ojson_str(LT_VERSION);
    oputf(",\"irOps\":%u,\"whyCount\":%u,\"optCount\":%u,\"knobCount\":%u,",
          lt_ir_opn, lt_why_msgn, lt_cfg_optn, lt_cfg_knbn);
    oputf("\"guests\":[\"ptx\",\"sass\",\"gcn\",\"ttx\"],");
    oputf("\"hosts\":[\"x86-64\",\"aarch64\",\"rv64\",\"z\",\"spv\",\"amd\",\"nv\",\"sfpu\"]}");
    return OLEN;
}

/*
 * ltw_opts — serialize all LT_OPT levels, switches, and knobs to JSON in OBUF.
 *
 * Returns byte length written to OBUF.
 */
uint32_t
ltw_opts(void)
{
    oclr();
    oputf("{\"levels\":[");
    for (uint32_t l = 0u; l < LT_CFG_NLVL; l++) {
        if (l != 0u) oputf(",");
        oputf("{\"level\":%u,\"mask\":%u,\"text\":", l, lt_cfg_lvl[l]);
        ojson_str(lt_cfg_lvlt[l]);
        oputf("}");
    }
    oputf("],\"flags\":[");
    for (uint32_t i = 0u; i < lt_cfg_optn; i++) {
        const lt_cflg_t *o = &lt_cfg_opt[i];
        if (i != 0u) oputf(",");
        oputf("{\"id\":%u,\"name\":", o->id);
        ojson_str(o->name);
        oputf(",\"level\":%u,\"bit\":%u,\"need\":%u,\"optin\":%u,\"text\":",
              o->lvl, o->bit, o->need, o->optin);
        ojson_str(o->text);
        oputf(",\"model\":");
        ojson_str(o->model);
        oputf("}");
    }
    oputf("],\"knobs\":[");
    for (uint32_t i = 0u; i < lt_cfg_knbn; i++) {
        if (i != 0u) oputf(",");
        oputf("{\"id\":%u,\"name\":", lt_cfg_knb[i].id);
        ojson_str(lt_cfg_knb[i].name);
        oputf(",\"text\":");
        ojson_str(lt_cfg_knb[i].text);
        oputf("}");
    }
    oputf("]}");
    return OLEN;
}

/*
 * ltw_whys — serialize all refusal definitions and provenance rows to JSON.
 *
 * Returns byte length written to OBUF.
 */
uint32_t
ltw_whys(void)
{
    oclr();
    oputf("{\"codes\":[");
    for (uint32_t i = 0u; i < lt_why_msgn; i++) {
        const lt_wmsg_t *m = &lt_why_msg[i];
        uint16_t         ac = lt_abcod(m->code);
        if (i != 0u) oputf(",");
        oputf("{\"code\":%u,\"name\":", m->code);
        ojson_str(m->name);
        oputf(",\"stage\":");
        ojson_str(lt_abstg(ac));
        oputf(",\"abdName\":");
        ojson_str(lt_abnam(ac));
        oputf(",\"text\":");
        ojson_str(m->text);
        oputf("}");
    }
    oputf("],\"provenance\":[");
    for (uint32_t i = 0u; i < lt_provn; i++) {
        if (i != 0u) oputf(",");
        oputf("{\"isa\":");
        ojson_str(lt_prov[i].isa);
        oputf(",\"table\":");
        ojson_str(lt_prov[i].tab);
        oputf(",\"source\":");
        ojson_str(lt_prov[i].src);
        oputf("}");
    }
    oputf("]}");
    return OLEN;
}

/* ---- Fatbin scanning & extraction ---- */

/*
 * find_fat — locate the first 0xba55ed50 fatbin header inside IBUF[0..@len).
 *
 * @len: byte count in IBUF.
 * Returns pointer to fatbin header, or NULL if not found.
 */
static const void *
find_fat(uint32_t len)
{
    if (len < 16u || len > LTW_ICAP) return NULL;
    for (uint32_t at = 0u; at + 16u <= len; at += 4u) {
        uint32_t mg = 0u;
        memcpy(&mg, IBUF + at, 4u);
        if (mg == LT_F_MAGIC) return IBUF + at;
    }
    return NULL;
}

/*
 * ltw_fatn — inspect a fatbin image in IBUF[0..@len) and emit JSON entries.
 *
 * @len: input byte length in IBUF.
 * Returns entry count >= 0 on success, or negative lt_res_t if not a fatbin.
 */
int32_t
ltw_fatn(uint32_t len)
{
    const void *fat = find_fat(len);
    uint32_t    n   = 0u;
    uint32_t    em  = 0u;

    oclr();
    lt_wclr();
    if (fat == NULL || lt_fnum(fat, &n) != LT_OK) return (int32_t)LT_EBAD;
    oputf("[");
    for (uint32_t i = 0u; i < n; i++) {
        lt_fent_t e;
        if (lt_fget(fat, i, &e) != LT_OK) continue;
        if (em++ != 0u) oputf(",");
        oputf("{\"index\":%u,\"kind\":", i);
        ojson_str(e.kind == LT_FK_PTX ? "ptx" : "cubin");
        oputf(",\"arch\":%u,\"compressedSize\":%u,\"uncompressedSize\":%u,\"comp\":%u}",
              e.arch, e.len, e.dsz != 0u ? e.dsz : e.len, e.comp);
    }
    oputf("]");
    return (int32_t)n;
}

/*
 * ltw_fatx — unpack fatbin member @idx from IBUF[0..@len) into BBUF.
 *
 * @len: input byte length in IBUF.
 * @idx: 0-based fatbin member index.
 * Returns LT_OK (0) on success, with BLEN set to unpacked byte size.
 */
int32_t
ltw_fatx(uint32_t len, uint32_t idx)
{
    const void *fat = find_fat(len);
    lt_fent_t   e;

    BLEN = 0u;
    lt_wclr();
    if (fat == NULL) return (int32_t)LT_EBAD;
    if (lt_fget(fat, idx, &e) != LT_OK) return (int32_t)LT_EBAD;
    return (int32_t)lt_fdec(&e, BBUF, LTW_BCAP, &BLEN);
}

/* ---- Container & guest inspection ---- */

/*
 * gcn_kname — extract AMDGCN kernel name if symbol @sym ends with ".kd".
 *
 * @img: loaded ELF image.
 * @sym: symbol index.
 * @out: destination buffer of size LT_MAX_NAME.
 * Returns 1 if @sym is a kernel descriptor symbol, 0 otherwise.
 */
static int
gcn_kname(const lt_img_t *img, uint32_t sym, char *out)
{
    const char *s = lt_ynam(img, &img->syms[sym]);
    size_t      l = strlen(s);

    if (l < 4u || l - 3u >= LT_MAX_NAME || strcmp(s + l - 3u, ".kd") != 0)
        return 0;
    memcpy(out, s, l - 3u);
    out[l - 3u] = '\0';
    return 1;
}

/*
 * clamp_sm — clamp a SASS target index to [1, LT_S_COUNT - 1].
 *
 * @sm: requested SM enum ordinal.
 * Returns a valid lt_stgt_t enum value.
 */
static lt_stgt_t
clamp_sm(uint32_t sm)
{
    if (sm < (uint32_t)LT_S_COUNT && sm != (uint32_t)LT_S_UNK)
        return (lt_stgt_t)sm;
    return (lt_stgt_t)(LT_S_COUNT - 1);
}

/*
 * clamp_gt — clamp an AMDGCN target index to a valid lt_gtgt_t.
 *
 * @gt: requested GFX enum ordinal.
 * Returns a valid lt_gtgt_t enum value.
 */
static lt_gtgt_t
clamp_gt(uint32_t gt)
{
    if (gt < (uint32_t)LT_G_COUNT && gt != (uint32_t)LT_G_UNK)
        return (lt_gtgt_t)gt;
    return LT_G_GFX942;
}

/*
 * emit_prm_json — append parameter layout JSON array for @pr to OBUF.
 *
 * @pr: populated kernel parameter descriptor.
 */
static void
emit_prm_json(const lt_kprm_t *pr)
{
    oputf("[");
    for (uint32_t j = 0u; j < pr->n && j < LT_MAX_KPRM; j++) {
        if (j != 0u) oputf(",");
        oputf("{\"offset\":%u,\"size\":%u,\"kind\":",
              pr->a[j].off, pr->a[j].siz);
        ojson_str(lt_kknm(pr->a[j].kind));
        oputf("}");
    }
    oputf("]");
}

/*
 * ltw_insp — inspect container/text in IBUF[0..@len) and write JSON summary.
 *
 * @len:   byte length in IBUF.
 * @ghint: optional lt_isa_t hint (LT_ISA_TTX for raw Tensix words, 0 for auto).
 * @ahint: optional architecture ordinal hint.
 * Returns LT_OK (0) on success or negative lt_res_t on refusal.
 */
int32_t
ltw_insp(uint32_t len, uint32_t ghint, uint32_t ahint)
{
    oclr();
    lt_wclr();
    if (len == 0u || len > LTW_ICAP) return (int32_t)LT_EBAD;

    if (ghint == (uint32_t)LT_ISA_TTX) {
        lt_tarch_t ta = (ahint == (uint32_t)LT_T_BLACKHOLE)
                      ? LT_T_BLACKHOLE : LT_T_WORMHOLE;
        oputf("{\"isa\":\"ttx\",\"machine\":0,\"eflags\":0,\"abi\":0,\"target\":%u,\"targetName\":",
              (uint32_t)ta);
        ojson_str(ta == LT_T_BLACKHOLE ? "blackhole" : "wormhole");
        oputf(",\"kernels\":[{\"index\":0,\"name\":\"ttx_main\",\"size\":%u,\"params\":0,\"paramBytes\":0,\"smem\":0,\"lmem\":0,\"paramLayout\":[]}],\"sections\":[],\"symbols\":[],\"relocations\":[]}",
              len & ~3u);
        return 0;
    }

    if (len >= 4u && IBUF[0] == 0x7Fu && IBUF[1] == 'E'
        && IBUF[2] == 'L' && IBUF[3] == 'F') {
        uint32_t kcnt = 0u;

        if (lt_load(&IMG, IBUF, len) != LT_OK) return (int32_t)LT_EBAD;
        oputf("{\"isa\":");
        ojson_str(IMG.isa == LT_ISA_SASS ? "sass"
                : IMG.isa == LT_ISA_GCN  ? "gcn" : "unknown");
        oputf(",\"machine\":%u,\"eflags\":%u,\"abi\":%u,\"target\":",
              IMG.machine, IMG.eflags, IMG.abi);
        if (IMG.isa == LT_ISA_SASS) {
            lt_stgt_t sm = LT_S_UNK;
            (void)lt_stgt(&IMG, &sm);
            oputf("%u,\"targetName\":\"sm_%u\"", (uint32_t)sm, IMG.eflags & 0xFFu);
        } else if (IMG.isa == LT_ISA_GCN) {
            lt_gtgt_t gt = lt_gtgt(IMG.eflags);
            oputf("%u,\"targetName\":\"gfx_eflags_0x%x\"", (uint32_t)gt, IMG.eflags);
        } else {
            oputf("0,\"targetName\":\"unknown\"");
        }
        oputf(",\"kernels\":[");
        if (IMG.isa == LT_ISA_SASS) {
            for (uint32_t k = 0u; k < lt_snkr(&IMG); k++) {
                const char *kn = lt_sknm(&IMG, k);
                lt_skd_t    kd;
                lt_kprm_t   pr;
                if (kn == NULL) continue;
                memset(&kd, 0, sizeof kd);
                memset(&pr, 0, sizeof pr);
                (void)lt_skd(&kd, &IMG, kn, LT_NV_PBASE);
                (void)lt_sshp(&pr, &IMG, kn, LT_NV_PBASE);
                if (kcnt++ != 0u) oputf(",");
                oputf("{\"index\":%u,\"name\":", k);
                ojson_str(kn);
                oputf(",\"size\":%u,\"params\":%u,\"paramBytes\":%u,\"smem\":%u,\"lmem\":%u,\"paramLayout\":",
                      kd.size, pr.n, pr.size, kd.smem, kd.lmem);
                emit_prm_json(&pr);
                oputf("}");
            }
        } else if (IMG.isa == LT_ISA_GCN) {
            for (uint32_t s = 0u; s < IMG.nsym; s++) {
                char      kn[LT_MAX_NAME];
                lt_gkd_t  kd;
                lt_kprm_t pr;
                if (!gcn_kname(&IMG, s, kn)) continue;
                memset(&kd, 0, sizeof kd);
                memset(&pr, 0, sizeof pr);
                (void)lt_gkd(&kd, &IMG, kn);
                (void)lt_gprm(&pr, &IMG, kn);
                if (kcnt++ != 0u) oputf(",");
                oputf("{\"index\":%u,\"name\":", s);
                ojson_str(kn);
                oputf(",\"size\":%u,\"params\":%u,\"paramBytes\":%u,\"smem\":%u,\"lmem\":%u,\"paramLayout\":",
                      kd.size, pr.n, pr.size, kd.groupsz, kd.privsz);
                emit_prm_json(&pr);
                oputf("}");
            }
        }
        oputf("],\"sections\":[");
        for (uint32_t i = 0u; i < IMG.nsect && i < 64u; i++) {
            if (i != 0u) oputf(",");
            oputf("{\"name\":");
            ojson_str(lt_snam(&IMG, &IMG.sects[i]));
            oputf(",\"type\":%u,\"flags\":%llu,\"off\":%llu,\"size\":%llu}",
                  IMG.sects[i].type, (unsigned long long)IMG.sects[i].flags,
                  (unsigned long long)IMG.sects[i].off,
                  (unsigned long long)IMG.sects[i].size);
        }
        oputf("],\"symbols\":[");
        for (uint32_t i = 0u; i < IMG.nsym && i < 128u; i++) {
            if (i != 0u) oputf(",");
            oputf("{\"name\":");
            ojson_str(lt_ynam(&IMG, &IMG.syms[i]));
            oputf(",\"val\":%llu,\"size\":%llu,\"sect\":%u,\"info\":%u}",
                  (unsigned long long)IMG.syms[i].val,
                  (unsigned long long)IMG.syms[i].size,
                  IMG.syms[i].sect, IMG.syms[i].info);
        }
        oputf("],\"relocations\":[");
        for (uint32_t i = 0u; i < IMG.nrel && i < 128u; i++) {
            const lt_rel_t *r = &IMG.rels[i];
            const char     *sn = (r->sym < IMG.nsym) ? lt_ynam(&IMG, &IMG.syms[r->sym]) : "";
            if (i != 0u) oputf(",");
            oputf("{\"sect\":%llu,\"off\":%llu,\"type\":%u,\"sym\":%u,\"symName\":",
                  (unsigned long long)r->sect, (unsigned long long)r->off,
                  r->type, r->sym);
            ojson_str(sn);
            oputf(",\"add\":%lld}", (long long)r->add);
        }
        oputf("]}");
        return 0;
    }

    /* Text input: attempt PTX module parse */
    {
        uint32_t n = (len < LTW_ICAP - 1u) ? len : (LTW_ICAP - 1u);
        memcpy(TBUF, IBUF, n);
        TBUF[n] = '\0';
        if (lt_pmod(&PMOD, TBUF, n) != LT_OK) return (int32_t)LT_EBAD;
        oputf("{\"isa\":\"ptx\",\"machine\":0,\"eflags\":0,\"abi\":0,\"target\":0,\"targetName\":");
        ojson_str(PMOD.target[0] ? PMOD.target : "ptx");
        oputf(",\"versionMajor\":%u,\"versionMinor\":%u,\"addressSize\":%u,\"kernels\":[",
              PMOD.vmaj, PMOD.vmin, PMOD.abits);
        for (uint32_t i = 0u; i < PMOD.nfn; i++) {
            const lt_pfn_t *f = &PMOD.fns[i];
            uint32_t        off = 0u;
            if (i != 0u) oputf(",");
            oputf("{\"index\":%u,\"name\":", i);
            ojson_str(f->name);
            oputf(",\"entry\":%u,\"size\":0,\"params\":%u,\"smem\":0,\"lmem\":0,\"paramLayout\":[",
                  f->entry, f->nparam);
            for (uint32_t p = 0u; p < f->nparam; p++) {
                uint32_t sz = f->psz[p];
                if (p != 0u) oputf(",");
                oputf("{\"offset\":%u,\"size\":%u,\"kind\":", off, sz);
                ojson_str(sz == 8u ? "ptr" : "val");
                oputf("}");
                off += sz;
            }
            oputf("],\"paramBytes\":%u}", off);
        }
        oputf("],\"sections\":[],\"symbols\":[],\"relocations\":[]}");
        return 0;
    }
}

/* ---- SASS & AMDGCN Assemblers, Disassemblers & Round-Trip Diff ---- */

/*
 * ltw_sasm — assemble newline-separated SASS source in IBUF[0..@len).
 *
 * @len: byte length of SASS assembly text in IBUF.
 * @sm:  lt_stgt_t ordinal (0 selects latest supported target).
 * Returns LT_OK (0) on success, writing 128-bit words to BBUF and text to OBUF.
 */
int32_t
ltw_sasm(uint32_t len, uint32_t sm)
{
    lt_stgt_t tgt = clamp_sm(sm);
    uint32_t  n   = (len < LTW_ICAP - 1u) ? len : (LTW_ICAP - 1u);
    uint32_t  at  = 0u, ln_no = 0u;

    oclr();
    BLEN = 0u;
    lt_wclr();
    memcpy(TBUF, IBUF, n);
    TBUF[n] = '\0';

    while (at < n) {
        char     line[LT_MAX_SLINE];
        uint32_t k = 0u;
        uint64_t lo = 0u, hi = 0u;

        ln_no++;
        while (at < n && TBUF[at] != '\n') {
            if (TBUF[at] != '\r' && k + 1u < sizeof line) line[k++] = TBUF[at];
            at++;
        }
        if (at < n && TBUF[at] == '\n') at++;
        line[k] = '\0';
        if (lt_sabl(line)) continue;
        if (lt_sasm(&lo, &hi, line, tgt) != LT_OK) {
            oputf("{\"line\":%u,\"source\":", ln_no);
            ojson_str(line);
            oputf("}");
            return (int32_t)LT_EBAD;
        }
        if (BLEN + 16u > LTW_BCAP) return (int32_t)LT_EFULL;
        memcpy(BBUF + BLEN, &lo, 8u);
        memcpy(BBUF + BLEN + 8u, &hi, 8u);
        oputf("/* +%04x */ %-44s // %016llx %016llx\n",
              BLEN, line, (unsigned long long)lo, (unsigned long long)hi);
        BLEN += 16u;
    }
    return 0;
}

/*
 * ltw_sdis — disassemble a cubin or raw 128-bit SASS words in IBUF[0..@len).
 *
 * @len: byte length in IBUF.
 * @sm:  lt_stgt_t ordinal when disassembling raw words (cubin auto-detects).
 * Returns LT_OK (0) on success, writing SASS source into OBUF.
 */
int32_t
ltw_sdis(uint32_t len, uint32_t sm)
{
    lt_stgt_t  tgt = clamp_sm(sm);
    lt_sinst_t ins;
    char       txt[LT_MAX_SLINE];

    oclr();
    lt_wclr();
    if (len == 0u || len > LTW_ICAP) return (int32_t)LT_EBAD;

    if (len >= 4u && IBUF[0] == 0x7Fu && IBUF[1] == 'E'
        && IBUF[2] == 'L' && IBUF[3] == 'F') {
        if (lt_load(&IMG, IBUF, len) != LT_OK) return (int32_t)LT_EBAD;
        if (lt_stgt(&IMG, &tgt) != LT_OK) return (int32_t)LT_EISA;
        for (uint32_t k = 0u; k < lt_snkr(&IMG); k++) {
            const char *kn = lt_sknm(&IMG, k);
            lt_skd_t    kd;
            if (kn == NULL || lt_skd(&kd, &IMG, kn, LT_NV_PBASE) != LT_OK)
                continue;
            oputf("// kernel %s (%u bytes)\n", kn, kd.size);
            for (uint32_t o = 0u; o + 16u <= kd.size; o += 16u) {
                uint64_t lo, hi;
                memcpy(&lo, IMG.data + kd.code + o, 8u);
                memcpy(&hi, IMG.data + kd.code + o + 8u, 8u);
                if (lt_sdec(&ins, lo, hi, tgt) == LT_OK
                    && lt_sapr(txt, sizeof txt, &ins, tgt) == LT_OK)
                    oputf("/* %04x */ %s\n", o, txt);
                else
                    oputf("/* %04x */ // %016llx %016llx (undecoded)\n",
                          o, (unsigned long long)lo, (unsigned long long)hi);
            }
        }
        return 0;
    }

    for (uint32_t o = 0u; o + 16u <= len; o += 16u) {
        uint64_t lo, hi;
        memcpy(&lo, IBUF + o, 8u);
        memcpy(&hi, IBUF + o + 8u, 8u);
        if (lt_sdec(&ins, lo, hi, tgt) == LT_OK
            && lt_sapr(txt, sizeof txt, &ins, tgt) == LT_OK)
            oputf("/* %04x */ %s\n", o, txt);
        else
            oputf("/* %04x */ // %016llx %016llx (undecoded)\n",
                  o, (unsigned long long)lo, (unsigned long long)hi);
    }
    return 0;
}

/*
 * ltw_gasm — assemble newline-separated AMDGCN source in IBUF[0..@len).
 *
 * @len: byte length of AMDGCN assembly text in IBUF.
 * @gt:  lt_gtgt_t ordinal (0 defaults to gfx942).
 * Returns LT_OK (0) on success, writing 32-bit words to BBUF and listing to OBUF.
 */
int32_t
ltw_gasm(uint32_t len, uint32_t gt)
{
    lt_gtgt_t tgt = clamp_gt(gt);
    uint32_t  n   = (len < LTW_ICAP - 1u) ? len : (LTW_ICAP - 1u);
    uint32_t  at  = 0u, ln_no = 0u;

    oclr();
    BLEN = 0u;
    lt_wclr();
    memcpy(TBUF, IBUF, n);
    TBUF[n] = '\0';

    while (at < n) {
        char     line[LT_MAX_GLINE];
        uint32_t k = 0u, w[LT_MAX_GWORD], nw = 0u;

        ln_no++;
        while (at < n && TBUF[at] != '\n') {
            if (TBUF[at] != '\r' && k + 1u < sizeof line) line[k++] = TBUF[at];
            at++;
        }
        if (at < n && TBUF[at] == '\n') at++;
        line[k] = '\0';
        if (lt_gabl(line)) continue;
        if (lt_gasm(w, &nw, line, tgt) != LT_OK) {
            oputf("{\"line\":%u,\"source\":", ln_no);
            ojson_str(line);
            oputf("}");
            return (int32_t)LT_EBAD;
        }
        if (BLEN + nw * 4u > LTW_BCAP) return (int32_t)LT_EFULL;
        memcpy(BBUF + BLEN, w, nw * 4u);
        oputf("/* +%04x */ %-44s // %08x", BLEN, line, w[0]);
        if (nw > 1u) oputf(" %08x", w[1]);
        oputf("\n");
        BLEN += nw * 4u;
    }
    return 0;
}

/*
 * gdis_bytes — disassemble raw AMDGCN instruction bytes into OBUF.
 *
 * @code: byte pointer to AMDGCN machine code.
 * @size: code length in bytes.
 * @tgt:  AMDGCN chip target.
 */
static void
gdis_bytes(const uint8_t *code, uint32_t size, lt_gtgt_t tgt)
{
    uint32_t at = 0u;

    while (at + 4u <= size) {
        uint32_t  w[LT_MAX_GWORD];
        uint32_t  avail = (size - at) / 4u;
        uint32_t  nw    = avail < LT_MAX_GWORD ? avail : LT_MAX_GWORD;
        lt_inst_t ins;
        char      txt[LT_MAX_GLINE];

        memcpy(w, code + at, nw * 4u);
        if (lt_gdec(&ins, w, nw, tgt) == LT_OK
            && lt_gapr(txt, sizeof txt, &ins, tgt) == LT_OK) {
            oputf("/* %04x */ %s\n", at, txt);
            at += (ins.len != 0u ? ins.len : 1u) * 4u;
        } else {
            oputf("/* %04x */ // .long 0x%08x\n", at, w[0]);
            at += 4u;
        }
    }
}

/*
 * ltw_gdis — disassemble an hsaco or raw AMDGCN words in IBUF[0..@len).
 *
 * @len: byte length in IBUF.
 * @gt:  lt_gtgt_t ordinal when disassembling raw words.
 * Returns LT_OK (0) on success, writing AMDGCN assembly into OBUF.
 */
int32_t
ltw_gdis(uint32_t len, uint32_t gt)
{
    lt_gtgt_t tgt = clamp_gt(gt);

    oclr();
    lt_wclr();
    if (len == 0u || len > LTW_ICAP) return (int32_t)LT_EBAD;

    if (len >= 4u && IBUF[0] == 0x7Fu && IBUF[1] == 'E'
        && IBUF[2] == 'L' && IBUF[3] == 'F') {
        const lt_sect_t *tx;
        if (lt_load(&IMG, IBUF, len) != LT_OK) return (int32_t)LT_EBAD;
        tgt = lt_gtgt(IMG.eflags);
        if (tgt == LT_G_UNK) tgt = clamp_gt(gt);
        tx = lt_sect(&IMG, ".text");
        if (tx == NULL || tx->off + tx->size > IMG.size) return (int32_t)LT_EBAD;
        oputf("// .text (%llu bytes)\n", (unsigned long long)tx->size);
        gdis_bytes(IMG.data + tx->off, (uint32_t)tx->size, tgt);
        return 0;
    }
    gdis_bytes(IBUF, len, tgt);
    return 0;
}

/*
 * ltw_rtrip — run decode -> print -> re-assemble -> bit-diff (matching ltas -r).
 *
 * @isa: LT_ISA_SASS or LT_ISA_GCN.
 * @len: byte length of assembled machine words in IBUF.
 * @tgt: target ordinal (SM or GFX).
 * Returns LT_OK (0) on success, writing JSON verification summary into OBUF.
 */
int32_t
ltw_rtrip(uint32_t isa, uint32_t len, uint32_t tgt)
{
    uint32_t tot = 0u, exact = 0u, ndif = 0u;

    oclr();
    lt_wclr();
    if (len == 0u || len > LTW_ICAP) return (int32_t)LT_EBAD;

    oputf("{\"diffs\":[");
    if (isa == (uint32_t)LT_ISA_SASS) {
        lt_stgt_t sm = clamp_sm(tgt);
        for (uint32_t o = 0u; o + 16u <= len; o += 16u) {
            uint64_t   lo, hi, rlo = 0u, rhi = 0u;
            lt_sinst_t ins;
            char       txt[LT_MAX_SLINE];

            tot++;
            memcpy(&lo, IBUF + o, 8u);
            memcpy(&hi, IBUF + o + 8u, 8u);
            if (lt_sdec(&ins, lo, hi, sm) == LT_OK
                && lt_sapr(txt, sizeof txt, &ins, sm) == LT_OK
                && lt_sasm(&rlo, &rhi, txt, sm) == LT_OK
                && lo == rlo && hi == rhi) {
                exact++;
            } else if (ndif < 64u) {
                if (ndif++ != 0u) oputf(",");
                oputf("{\"offset\":%u,\"xorLo\":\"%016llx\",\"xorHi\":\"%016llx\"}",
                      o, (unsigned long long)(lo ^ rlo),
                      (unsigned long long)(hi ^ rhi));
            }
        }
    } else if (isa == (uint32_t)LT_ISA_GCN) {
        lt_gtgt_t gt = clamp_gt(tgt);
        uint32_t  o  = 0u;
        while (o + 4u <= len) {
            uint32_t  w[LT_MAX_GWORD], rw[LT_MAX_GWORD];
            uint32_t  av = (len - o) / 4u;
            uint32_t  nw = av < LT_MAX_GWORD ? av : LT_MAX_GWORD, rnw = 0u;
            lt_inst_t ins;
            char      txt[LT_MAX_GLINE];

            tot++;
            memcpy(w, IBUF + o, nw * 4u);
            if (lt_gdec(&ins, w, nw, gt) == LT_OK
                && lt_gapr(txt, sizeof txt, &ins, gt) == LT_OK
                && lt_gasm(rw, &rnw, txt, gt) == LT_OK
                && rnw == ins.len
                && memcmp(w, rw, rnw * 4u) == 0) {
                exact++;
                o += (ins.len != 0u ? ins.len : 1u) * 4u;
            } else {
                if (ndif < 64u) {
                    if (ndif++ != 0u) oputf(",");
                    oputf("{\"offset\":%u,\"xorLo\":\"%08x\",\"xorHi\":\"0\"}",
                          o, w[0] ^ (rnw > 0u ? rw[0] : 0u));
                }
                o += 4u;
            }
        }
    } else {
        return (int32_t)LT_EISA;
    }
    oputf("],\"total\":%u,\"exact\":%u,\"mismatches\":%u}",
          tot, exact, tot - exact);
    return 0;
}

/* ---- Lowering any of the 4 guests into Lingua IR ---- */

/*
 * xlat_ttx — decode and lower raw 32-bit Tensix words into BLK.
 *
 * @len:   byte length of raw 32-bit Tensix instruction words in IBUF.
 * @ahint: lt_tarch_t ordinal (Wormhole B0 or Blackhole).
 * Returns LT_OK on success or negative lt_res_t on refusal.
 */
static lt_res_t
xlat_ttx(uint32_t len, uint32_t ahint)
{
    lt_tarch_t ta = (ahint == (uint32_t)LT_T_BLACKHOLE)
                  ? LT_T_BLACKHOLE : LT_T_WORMHOLE;
    lt_tlw_t   tl;

    lt_bini(&BLK);
    lt_vini(&VMAP);
    BLK.wave = 32u;
    lt_tlini(&tl, &BLK, &VMAP, ta);
    for (uint32_t o = 0u; o + 4u <= len; o += 4u) {
        uint32_t   w = 0u;
        lt_tinst_t ins;
        lt_res_t   rc;

        memcpy(&w, IBUF + o, 4u);
        rc = lt_tdec(&ins, w, ta);
        if (rc != LT_OK) return rc;
        rc = lt_tlem(&tl, &ins, o);
        if (rc != LT_OK) return rc;
    }
    (void)lt_bemit(&BLK, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, len);
    CUR_ISA = LT_ISA_TTX;
    CUR_TGT = (uint32_t)ta;
    CUR_FN  = 0u;
    (void)snprintf(CUR_NAME, sizeof CUR_NAME, "ttx_main");
    return LT_OK;
}

/*
 * xlat_raw_sass — decode and lower raw 128-bit SASS words into BLK.
 *
 * @len:   byte length of raw 128-bit SASS instruction words in IBUF.
 * @ahint: lt_stgt_t ordinal (0 selects latest supported target).
 * Returns LT_OK on success or negative lt_res_t on refusal.
 */
static lt_res_t
xlat_raw_sass(uint32_t len, uint32_t ahint)
{
    static lt_slw_t SLW;
    lt_skd_t        kd;
    lt_stgt_t       sm = clamp_sm(ahint);
    lt_res_t        rc;

    memset(&kd, 0, sizeof kd);
    kd.size  = len;
    kd.cbase = LT_NV_PBASE;
    kd.psize = 64u;
    lt_bini(&BLK);
    lt_vini(&VMAP);
    lt_slini(&SLW, &BLK, &VMAP, sm, &kd);
    rc = lt_slkrn(&SLW, IBUF, len);
    if (rc != LT_OK) return rc;
    CUR_ISA = LT_ISA_SASS;
    CUR_TGT = (uint32_t)sm;
    CUR_FN  = 0u;
    (void)snprintf(CUR_NAME, sizeof CUR_NAME, "sass_asm");
    return LT_OK;
}

/*
 * xlat_raw_gcn — decode and lower raw 32-bit AMDGCN words into BLK.
 *
 * @len:   byte length of raw 32-bit AMDGCN instruction words in IBUF.
 * @ahint: lt_gtgt_t ordinal (0 defaults to gfx942).
 * Returns LT_OK on success or negative lt_res_t on refusal.
 */
static lt_res_t
xlat_raw_gcn(uint32_t len, uint32_t ahint)
{
    static lt_glow_t GLW;
    lt_gkd_t         kd;
    lt_gtgt_t        gt = clamp_gt(ahint);
    lt_res_t         rc;

    memset(&kd, 0, sizeof kd);
    kd.size   = len;
    kd.kargsz = 64u;
    lt_bini(&BLK);
    lt_vini(&VMAP);
    lt_glini(&GLW, &BLK, &VMAP, gt);
    rc = lt_gkern(&GLW, IBUF, len, &kd);
    if (rc != LT_OK) return rc;
    CUR_ISA = LT_ISA_GCN;
    CUR_TGT = (uint32_t)gt;
    CUR_FN  = 0u;
    (void)snprintf(CUR_NAME, sizeof CUR_NAME, "gcn_asm");
    return LT_OK;
}

/*
 * ltw_xlat — lower a guest kernel from IBUF[0..@len) into Lingua IR.
 *
 * @len:   byte length in IBUF.
 * @kidx:  kernel index (from ltw_insp) to translate.
 * @ghint: optional lt_isa_t hint (for raw SASS/GCN/Tensix words, 0 for auto).
 * @ahint: optional guest target ordinal hint.
 * Returns LT_OK (0) on success, formatting Lingua IR text into OBUF.
 */
int32_t
ltw_xlat(uint32_t len, uint32_t kidx, uint32_t ghint, uint32_t ahint)
{
    lt_xreq_t q;
    lt_res_t  rc;

    oclr();
    lt_wclr();
    HAS_BLK  = 0;
    HAS_HOST = 0;
    if (len == 0u || len > LTW_ICAP) return (int32_t)LT_EBAD;

    if (ghint == (uint32_t)LT_ISA_TTX) {
        rc = xlat_ttx(len, ahint);
    } else if (ghint == (uint32_t)LT_ISA_SASS
               && !(len >= 4u && IBUF[0] == 0x7Fu && IBUF[1] == 'E')) {
        rc = xlat_raw_sass(len, ahint);
    } else if (ghint == (uint32_t)LT_ISA_GCN
               && !(len >= 4u && IBUF[0] == 0x7Fu && IBUF[1] == 'E')) {
        rc = xlat_raw_gcn(len, ahint);
    } else if (len >= 4u && IBUF[0] == 0x7Fu && IBUF[1] == 'E'
               && IBUF[2] == 'L' && IBUF[3] == 'F') {
        if (lt_load(&IMG, IBUF, len) != LT_OK) return (int32_t)LT_EBAD;
        memset(&q, 0, sizeof q);
        q.isa = IMG.isa;
        q.img = &IMG;
        if (IMG.isa == LT_ISA_SASS) {
            lt_stgt_t   sm;
            const char *kn;
            if (lt_stgt(&IMG, &sm) != LT_OK) return (int32_t)LT_EISA;
            kn = lt_sknm(&IMG, kidx < lt_snkr(&IMG) ? kidx : 0u);
            if (kn == NULL) return (int32_t)LT_EBAD;
            (void)snprintf(CUR_NAME, sizeof CUR_NAME, "%s", kn);
            q.tgt  = (uint32_t)sm;
            q.opt  = LT_NV_PBASE;
            q.name = CUR_NAME;
        } else if (IMG.isa == LT_ISA_GCN) {
            lt_gtgt_t gt = lt_gtgt(IMG.eflags);
            int       found = 0;
            if (gt == LT_G_UNK) return (int32_t)LT_EISA;
            if (kidx < IMG.nsym && gcn_kname(&IMG, kidx, CUR_NAME)) found = 1;
            for (uint32_t s = 0u; !found && s < IMG.nsym; s++)
                if (gcn_kname(&IMG, s, CUR_NAME)) found = 1;
            if (!found) return (int32_t)LT_EBAD;
            q.tgt  = (uint32_t)gt;
            q.name = CUR_NAME;
        } else {
            return (int32_t)LT_EISA;
        }
        CUR_ISA = q.isa;
        CUR_TGT = q.tgt;
        CUR_FN  = 0u;
        rc = lt_xfrsh(&BLK, &q);
    } else if (ghint == (uint32_t)LT_ISA_SASS) {
        rc = xlat_raw_sass(len, ahint);
    } else if (ghint == (uint32_t)LT_ISA_GCN) {
        rc = xlat_raw_gcn(len, ahint);
    } else {
        uint32_t n = (len < LTW_ICAP - 1u) ? len : (LTW_ICAP - 1u);
        uint32_t fn;
        memcpy(TBUF, IBUF, n);
        TBUF[n] = '\0';
        if (lt_pmod(&PMOD, TBUF, n) != LT_OK || PMOD.nfn == 0u)
            return (int32_t)LT_EBAD;
        fn = (kidx < PMOD.nfn) ? kidx : 0u;
        (void)snprintf(CUR_NAME, sizeof CUR_NAME, "%s", PMOD.fns[fn].name);
        memset(&q, 0, sizeof q);
        q.isa   = LT_ISA_PTX;
        q.mod   = &PMOD;
        q.fn    = fn;
        q.name  = CUR_NAME;
        CUR_ISA = LT_ISA_PTX;
        CUR_TGT = 0u;
        CUR_FN  = fn;
        rc = lt_xfrsh(&BLK, &q);
    }

    if (rc != LT_OK) return (int32_t)rc;
    HAS_BLK = 1;
    (void)lt_ivini(&IVM, &BLK);
    mstream_dump_blk(&BLK);
    return 0;
}

/*
 * ltw_ir — serialize structured Lingua IR block metadata, ops & provenance to OBUF.
 *
 * Returns LT_OK (0) on success, or LT_EBAD if no block is currently lowered.
 */
int32_t
ltw_ir(void)
{
    static const char *const cls_nm[] = {
        "misc", "arith", "bit", "move", "cvt", "cmp", "sel",
        "mem", "ctrl", "sync", "lane", "exec", "atom"
    };

    oclr();
    if (!HAS_BLK) return (int32_t)LT_EBAD;
    oputf("{\"name\":");
    ojson_str(CUR_NAME);
    oputf(",\"nins\":%u,\"nval\":%u,\"nlbl\":%u,\"nterm\":%u,\"wave\":%u,\"lmem\":%u,\"smem\":%u,\"gmem\":%u,\"optMask\":%u,\"ops\":[",
          BLK.nins, BLK.nval, BLK.nlbl, BLK.nterm, BLK.wave,
          BLK.lmem, BLK.smem, BLK.gmem, lt_copt());
    for (uint32_t i = 0u; i < BLK.nins; i++) {
        const lt_bin_t *n  = &BLK.ins[i];
        uint32_t        cl = (uint32_t)lt_ir_ops[n->op].cls;
        char            txt[192];

        fmt_ir_ins(txt, sizeof txt, &BLK, i);
        if (i != 0u) oputf(",");
        oputf("{\"idx\":%u,\"op\":", i);
        ojson_str(lt_irnm(n->op));
        oputf(",\"ty\":");
        ojson_str(lt_itnm(n->ty));
        oputf(",\"cls\":");
        ojson_str(cl < (uint32_t)LT_IC_COUNT ? cls_nm[cl] : "misc");
        oputf(",\"flags\":%u,\"line\":%u,\"na\":%u,\"a\":[",
              lt_ir_ops[n->op].flags, n->line, n->na);
        for (uint32_t k = 0u; k < n->na; k++) {
            if (k != 0u) oputf(",");
            oputf("%d", n->a[k]);
        }
        oputf("],\"imm\":%lld,\"text\":", (long long)n->imm);
        ojson_str(txt);
        oputf("}");
    }
    oputf("],\"labels\":[");
    for (uint32_t k = 0u; k < BLK.nlbl; k++) {
        if (k != 0u) oputf(",");
        oputf("{\"id\":%u,\"name\":", k);
        ojson_str(BLK.lbl[k].name);
        oputf(",\"at\":%d}", BLK.lbl[k].at);
    }
    oputf("]}");
    return 0;
}

/*
 * ltw_ir_json — alias of ltw_ir() for structured Lingua IR serialization.
 *
 * Returns LT_OK (0) on success, or LT_EBAD if no block is currently lowered.
 */
int32_t
ltw_ir_json(void)
{
    return ltw_ir();
}

/* ---- Emitting any of the 8 hosts from the lowered Lingua block ---- */

/*
 * spv_dis — format a readable SPIR-V word stream listing into OBUF.
 *
 * @s: emitted SPIR-V module.
 */
static void
spv_dis(const lt_kmod_t *s)
{
    uint32_t at = 5u;

    oputf("; SPIR-V\n; Magic: 0x%08x  Version: 0x%08x  Bound: %u  Words: %u\n",
          s->word[0], s->word[1], s->word[3], s->nword);
    oputf("; Control Flow: %s (%s)  Capabilities: 0x%x\n",
          s->sflow ? "structured" : "state-machine",
          lt_kfnm(s->sfwhy), s->cap);
    while (at < s->nword) {
        uint32_t    hdr  = s->word[at];
        uint32_t    wcnt = hdr >> 16;
        uint32_t    op   = hdr & 0xFFFFu;
        const char *nm   = "OpUnknown";

        if (wcnt == 0u || at + wcnt > s->nword) break;
        for (uint32_t k = 0u; k < lt_spv_opn; k++) {
            if (lt_spv_ops[k].num == op) { nm = lt_spv_ops[k].name; break; }
        }
        oputf("/* %04x */ %-28s", at * 4u, nm);
        if (op == 12u && wcnt >= 5u && s->word[at + 3u] == s->glsl) {
            const char *gnm = "GlslExt";
            for (uint32_t g = 0u; g < lt_spv_gln; g++) {
                if (lt_spv_glsl[g].num == s->word[at + 4u]) {
                    gnm = lt_spv_glsl[g].name;
                    break;
                }
            }
            oputf(" %%%u = %%%u %s", s->word[at + 2u], s->word[at + 1u], gnm);
            for (uint32_t j = 5u; j < wcnt && j <= 9u; j++)
                oputf(" %%%u", s->word[at + j]);
        } else {
            for (uint32_t j = 1u; j < wcnt && j <= 8u; j++)
                oputf(" 0x%x", s->word[at + j]);
            if (wcnt > 9u) oputf(" ...");
        }
        oputf("\n");
        at += wcnt;
    }
}

/*
 * hex_words32 — format 32-bit machine-code words into OBUF and copy to BBUF.
 *
 * @hdr:   header comment banner.
 * @w:     pointer to 32-bit instruction words.
 * @n:     word count.
 * @strd:  per-lane slab stride metric.
 * @frame: stack frame byte size.
 * @slab:  total slab byte size.
 */
static void
hex_words32(const char *hdr, const uint32_t *w, uint32_t n, uint32_t strd,
            int32_t frame, uint32_t slab)
{
    uint32_t bytes = n * 4u;

    if (bytes > LTW_BCAP) bytes = LTW_BCAP;
    memcpy(BBUF, w, bytes);
    BLEN = bytes;
    oputf("// %s — %u instructions (%u bytes), frame %d, stride %u, slab %u\n",
          hdr, n, n * 4u, (int)frame, strd, slab);
    for (uint32_t i = 0u; i < n; i++)
        oputf("/* %04x */ .word 0x%08x\n", i * 4u, w[i]);
}

/*
 * ltw_emit — emit the current lowered Lingua block to one of the 8 hosts.
 *
 * @host: host backend selector (LTW_H_X86 .. LTW_H_SFPU).
 * @sub:  optional subtarget ordinal (e.g., gfx942 vs gfx1100, wormhole vs blackhole).
 * Returns LT_OK (0) on success, with listing in OBUF and binary in BBUF.
 */
int32_t
ltw_emit(uint32_t host, uint32_t sub)
{
    lt_res_t rc;

    oclr();
    BLEN     = 0u;
    HAS_HOST = 0;
    lt_wclr();
    if (!HAS_BLK) return (int32_t)LT_EBAD;

    switch (host) {
    case LTW_H_X86:
        lt_xini(&HM.x86);
        rc = lt_xemit(&HM.x86, &BLK);
        if (rc != LT_OK) return (int32_t)rc;
        BLEN = HM.x86.clen <= LTW_BCAP ? HM.x86.clen : LTW_BCAP;
        memcpy(BBUF, HM.x86.code, BLEN);
        oputf("// x86-64 — %u bytes, frame %d, stride %u, slab %u, barriers %u (fma=%u sse4.1=%u popcnt=%u f16c=%u avx512=%u)\n",
              HM.x86.clen, (int)HM.x86.frame, HM.x86.stride, HM.x86.slabsz,
              HM.x86.nbar, HM.x86.nfma, HM.x86.nsse41, HM.x86.npopc,
              HM.x86.nf16c, HM.x86.nevex);
        for (uint32_t i = 0u; i < HM.x86.clen; i += 16u) {
            oputf("/* %04x */", i);
            for (uint32_t j = 0u; j < 16u && i + j < HM.x86.clen; j++)
                oputf(" %02x", HM.x86.code[i + j]);
            oputf("\n");
        }
        break;

    case LTW_H_SVE:
        lt_sini(&HM.sve);
        rc = lt_semit(&HM.sve, &BLK);
        if (rc != LT_OK) return (int32_t)rc;
        hex_words32("aarch64", HM.sve.code, HM.sve.clen, HM.sve.stride,
                    HM.sve.frame, HM.sve.slabsz);
        break;

    case LTW_H_RV:
        lt_rini(&HM.rv);
        rc = lt_remit(&HM.rv, &BLK);
        if (rc != LT_OK) return (int32_t)rc;
        hex_words32("RV64IMAFD", HM.rv.code, HM.rv.clen, HM.rv.stride,
                    HM.rv.frame, HM.rv.slabsz);
        break;

    case LTW_H_Z: {
        memset(&KPRM, 0, sizeof KPRM);
        if (CUR_ISA == LT_ISA_SASS)
            (void)lt_sshp(&KPRM, &IMG, CUR_NAME, LT_NV_PBASE);
        else if (CUR_ISA == LT_ISA_GCN)
            (void)lt_gprm(&KPRM, &IMG, CUR_NAME);
        else {
            KPRM.n = lt_bnarg(&BLK);
            if (KPRM.n > LT_MAX_KPRM) KPRM.n = LT_MAX_KPRM;
            for (uint32_t i = 0u; i < KPRM.n; i++) {
                KPRM.a[i].off  = i * 8u;
                KPRM.a[i].siz  = 8u;
                KPRM.a[i].kind = LT_KK_PTR;
            }
            KPRM.size = KPRM.n * 8u;
        }
#if defined(__wasm__) && !defined(__wasi__)
        {
            FILE f;
            f.buf = OBUF;
            f.cap = LTW_OCAP;
            f.len = 0u;
            lt_zini(&HM.z, &f, LT_Z_LANES, &KPRM);
            rc = lt_zemit(&HM.z, &BLK, CUR_NAME);
            OLEN = (uint32_t)f.len;
            OBUF[OLEN] = '\0';
        }
#else
        {
            FILE *tf = tmpfile();
            if (tf == NULL) return (int32_t)LT_EBAD;
            lt_zini(&HM.z, tf, LT_Z_LANES, &KPRM);
            rc = lt_zemit(&HM.z, &BLK, CUR_NAME);
            if (rc == LT_OK) {
                rewind(tf);
                OLEN = (uint32_t)fread(OBUF, 1u, LTW_OCAP - 1u, tf);
                OBUF[OLEN] = '\0';
            }
            (void)fclose(tf);
        }
#endif
        if (rc != LT_OK) return (int32_t)rc;
        BLEN = OLEN <= LTW_BCAP ? OLEN : LTW_BCAP;
        memcpy(BBUF, OBUF, BLEN);
        break;
    }

    case LTW_H_SPV: {
        uint32_t lsz[3] = { 64u, 1u, 1u };
        lt_kini(&HM.spv);
        rc = lt_kemit(&HM.spv, &BLK, lsz);
        if (rc != LT_OK) return (int32_t)rc;
        BLEN = HM.spv.nword * 4u <= LTW_BCAP ? HM.spv.nword * 4u : LTW_BCAP;
        memcpy(BBUF, HM.spv.word, BLEN);
        spv_dis(&HM.spv);
        break;
    }

    case LTW_H_AMD: {
        lt_gtgt_t gt = (sub == (uint32_t)LT_G_GFX1100)
                     ? LT_G_GFX1100 : LT_G_GFX942;
        lt_aini(&HM.amd, gt);
        rc = lt_aemit(&HM.amd, &BLK);
        if (rc != LT_OK) return (int32_t)rc;
        rc = lt_ahsa(&HM.amd, CUR_NAME);
        if (rc != LT_OK) return (int32_t)rc;
        BLEN = HM.amd.olen <= LTW_BCAP ? HM.amd.olen : LTW_BCAP;
        memcpy(BBUF, HM.amd.obj, BLEN);
        oputf("// AMDGCN (%s) — %u code bytes, %u VGPRs, %u SGPRs, %u hsaco bytes\n",
              gt == LT_G_GFX1100 ? "gfx1100" : "gfx942",
              HM.amd.clen, HM.amd.nvgpr, HM.amd.nsgpr, HM.amd.olen);
        gdis_bytes(HM.amd.code, HM.amd.clen, gt);
        break;
    }

    case LTW_H_NV: {
        uint32_t  np = lt_bnarg(&BLK);
        lt_stgt_t sm = clamp_sm(0u);
        if (np == 0u) np = 1u;
        lt_nini(&HM.nv, CUR_NAME, np);
        rc = lt_nemit(&HM.nv, &BLK);
        if (rc != LT_OK) return (int32_t)rc;
        rc = lt_nvcub(BBUF, LTW_BCAP, &BLEN, &HM.nv.k, HM.nv.code, HM.nv.clen);
        if (rc != LT_OK) return (int32_t)rc;
        oputf("// NVIDIA SASS — %u code bytes (%u instructions), %u GPRs, %u CF blocks, %u reconvergence regions, %u cubin bytes\n",
              HM.nv.clen, HM.nv.clen / 16u, HM.nv.nreg,
              HM.nv.cf.nbb, HM.nv.cf.nrg, BLEN);
        for (uint32_t o = 0u; o + 16u <= HM.nv.clen; o += 16u) {
            uint64_t   lo, hi;
            lt_sinst_t ins;
            char       txt[LT_MAX_SLINE];
            memcpy(&lo, HM.nv.code + o, 8u);
            memcpy(&hi, HM.nv.code + o + 8u, 8u);
            if (lt_sdec(&ins, lo, hi, sm) == LT_OK
                && lt_sapr(txt, sizeof txt, &ins, sm) == LT_OK)
                oputf("/* %04x */ %s\n", o, txt);
            else
                oputf("/* %04x */ // %016llx %016llx\n",
                      o, (unsigned long long)lo, (unsigned long long)hi);
        }
        break;
    }

    case LTW_H_SFPU: {
        lt_tarch_t ta = (sub == (uint32_t)LT_T_BLACKHOLE)
                      ? LT_T_BLACKHOLE : LT_T_WORMHOLE;
        lt_uini(&HM.sfpu, ta);
        rc = lt_uemit(&HM.sfpu, &BLK);
        if (rc != LT_OK) return (int32_t)rc;
        BLEN = HM.sfpu.n * 4u <= LTW_BCAP ? HM.sfpu.n * 4u : LTW_BCAP;
        memcpy(BBUF, HM.sfpu.code, BLEN);
        oputf("// Tensix SFPU (%s) — %u instructions (%u bytes), %u spills\n",
              ta == LT_T_BLACKHOLE ? "blackhole" : "wormhole",
              HM.sfpu.n, HM.sfpu.n * 4u, HM.sfpu.nspill);
        for (uint32_t i = 0u; i < HM.sfpu.n; i++) {
            lt_tinst_t ti;
            if (lt_tdec(&ti, HM.sfpu.code[i], ta) == LT_OK) {
                oputf("/* %04x */ %-14s", i * 4u, ti.mnem);
                for (uint32_t f = 0u; f < ti.nf; f++)
                    oputf(" %s=%u", ti.fnm[f], ti.fv[f]);
                oputf("  // 0x%08x\n", HM.sfpu.code[i]);
            } else {
                oputf("/* %04x */ .word 0x%08x\n", i * 4u, HM.sfpu.code[i]);
            }
        }
        break;
    }

    default:
        return (int32_t)LT_EISA;
    }

    LAST_HOST = host;
    LAST_SUB  = sub;
    HAS_HOST  = 1;
    return 0;
}

/*
 * ltw_hmeta — serialize structured stats for the most recently emitted host.
 *
 * Returns LT_OK (0) on success, writing JSON metrics into OBUF.
 */
int32_t
ltw_hmeta(void)
{
    oclr();
    if (!HAS_HOST) return (int32_t)LT_EBAD;

    switch (LAST_HOST) {
    case LTW_H_X86:
        oputf("{\"host\":\"x86-64\",\"ext\":\".bin\",\"codeBytes\":%u,\"artefactBytes\":%u,\"frame\":%d,\"slab\":%u,\"stride\":%u,\"barriers\":%u,\"smem\":%u,\"isa\":{\"fma\":%u,\"sse41\":%u,\"popcnt\":%u,\"f16c\":%u,\"avx512\":%u}}",
              HM.x86.clen, BLEN, (int)HM.x86.frame, HM.x86.slabsz,
              HM.x86.stride, HM.x86.nbar, HM.x86.smem,
              HM.x86.nfma, HM.x86.nsse41, HM.x86.npopc,
              HM.x86.nf16c, HM.x86.nevex);
        return 0;
    case LTW_H_SVE:
        oputf("{\"host\":\"aarch64\",\"ext\":\".bin\",\"codeBytes\":%u,\"artefactBytes\":%u,\"frame\":%d,\"slab\":%u,\"stride\":%u,\"barriers\":%u,\"smem\":%u}",
              HM.sve.clen * 4u, BLEN, (int)HM.sve.frame, HM.sve.slabsz,
              HM.sve.stride, HM.sve.nbar, HM.sve.smem);
        return 0;
    case LTW_H_RV:
        oputf("{\"host\":\"rv64\",\"ext\":\".bin\",\"codeBytes\":%u,\"artefactBytes\":%u,\"frame\":%d,\"slab\":%u,\"stride\":%u,\"barriers\":%u,\"smem\":%u}",
              HM.rv.clen * 4u, BLEN, (int)HM.rv.frame, HM.rv.slabsz,
              HM.rv.stride, HM.rv.nbar, HM.rv.smem);
        return 0;
    case LTW_H_Z:
        oputf("{\"host\":\"z\",\"ext\":\".mlc\",\"codeBytes\":%u,\"artefactBytes\":%u,\"lanes\":%u}",
              BLEN, BLEN, (uint32_t)LT_Z_LANES);
        return 0;
    case LTW_H_SPV:
        oputf("{\"host\":\"spv\",\"ext\":\".spv\",\"codeBytes\":%u,\"artefactBytes\":%u,\"words\":%u,\"bound\":%u,\"structuredFlow\":%u,\"fallbackReason\":",
              HM.spv.nword * 4u, BLEN, HM.spv.nword, HM.spv.nid, HM.spv.sflow);
        ojson_str(lt_kfnm(HM.spv.sfwhy));
        oputf(",\"caps\":{\"int8\":%u,\"int16\":%u,\"int64\":%u,\"f16\":%u,\"f64\":%u,\"atom64\":%u,\"subgrp\":%u,\"vote\":%u,\"ballot\":%u,\"shuf\":%u}}",
              (HM.spv.cap & LT_SC_INT8) != 0u, (HM.spv.cap & LT_SC_INT16) != 0u,
              (HM.spv.cap & LT_SC_INT64) != 0u, (HM.spv.cap & LT_SC_F16) != 0u,
              (HM.spv.cap & LT_SC_F64) != 0u, (HM.spv.cap & LT_SC_ATOM64) != 0u,
              (HM.spv.cap & LT_SC_SUBGRP) != 0u, (HM.spv.cap & LT_SC_VOTE) != 0u,
              (HM.spv.cap & LT_SC_BALLOT) != 0u, (HM.spv.cap & LT_SC_SHUF) != 0u);
        return 0;
    case LTW_H_AMD:
        oputf("{\"host\":\"amd\",\"ext\":\".hsaco\",\"subtarget\":");
        ojson_str(LAST_SUB == (uint32_t)LT_G_GFX1100 ? "gfx1100" : "gfx942");
        oputf(",\"codeBytes\":%u,\"artefactBytes\":%u,\"vgprs\":%u,\"sgprs\":%u}",
              HM.amd.clen, BLEN, HM.amd.nvgpr, HM.amd.nsgpr);
        return 0;
    case LTW_H_NV:
        oputf("{\"host\":\"nv\",\"ext\":\".cubin\",\"codeBytes\":%u,\"artefactBytes\":%u,\"instructions\":%u,\"gprs\":%u,\"cfBlocks\":%u,\"cfRegions\":%u,\"cfBreaks\":%u}",
              HM.nv.clen, BLEN, HM.nv.clen / 16u, HM.nv.nreg,
              HM.nv.cf.nbb, HM.nv.cf.nrg, HM.nv.cf.nbk);
        return 0;
    default: {
        uint32_t used_lreg = 0u;
        for (uint32_t i = 0u; i < BLK.nval && i < LT_MAX_BVAL; i++)
            if (HM.sfpu.home[i] >= 0) used_lreg++;
        oputf("{\"host\":\"sfpu\",\"ext\":\".bin\",\"subtarget\":");
        ojson_str(LAST_SUB == (uint32_t)LT_T_BLACKHOLE ? "blackhole" : "wormhole");
        oputf(",\"codeBytes\":%u,\"artefactBytes\":%u,\"instructions\":%u,\"spills\":%u,\"lregValues\":%u}",
              HM.sfpu.n * 4u, BLEN, HM.sfpu.n, HM.sfpu.nspill, used_lreg);
        return 0;
    }
    }
}

/* ---- Refusal records & Booth-compatible abend dump ---- */

/*
 * ltw_why — serialize active lt_why refusal records into JSON in OBUF.
 *
 * Returns number of active refusal records.
 */
uint32_t
ltw_why(void)
{
    uint32_t n = lt_wn();

    oclr();
    oputf("{\"lost\":%u,\"records\":[", lt_wlost());
    for (uint32_t k = 0u; k < n; k++) {
        const lt_wrec_t *r = lt_wat(k);
        uint16_t         ac;
        if (r == NULL) continue;
        ac = lt_abcod(r->code);
        if (k != 0u) oputf(",");
        oputf("{\"code\":%u,\"name\":", r->code);
        ojson_str(lt_wname(r->code));
        oputf(",\"stage\":");
        ojson_str(lt_abstg(ac));
        oputf(",\"abdName\":");
        ojson_str(lt_abnam(ac));
        oputf(",\"text\":");
        ojson_str(lt_wtext(r->code));
        oputf(",\"res\":%d,\"at\":%u,\"a\":%u,\"b\":%u,\"what\":",
              (int)r->res, r->at, r->a, r->b);
        ojson_str(r->what);
        oputf("}");
    }
    oputf("]}");
    return n;
}

/*
 * hname_of — return human host label for @host selector.
 *
 * @host: host selector id.
 * Returns static NUL-terminated host name.
 */
static const char *
hname_of(uint32_t host)
{
    switch (host) {
    case LTW_H_X86:  return "x86-64";
    case LTW_H_SVE:  return "aarch64";
    case LTW_H_RV:   return "rv64";
    case LTW_H_Z:    return "z";
    case LTW_H_SPV:  return "spv";
    case LTW_H_AMD:  return "amd";
    case LTW_H_NV:   return "nv";
    case LTW_H_SFPU: return "sfpu";
    default:         return "lingua-ivm";
    }
}

/*
 * ltw_abd — format a Booth-compatible abend dump into OBUF for current state.
 *
 * @host: host backend selector associated with the refusal/fault.
 * Returns byte length written to OBUF.
 */
uint32_t
ltw_abd(uint32_t host)
{
    const char      *isa = CUR_ISA == LT_ISA_SASS ? "sass"
                         : CUR_ISA == LT_ISA_GCN  ? "gcn"
                         : CUR_ISA == LT_ISA_PTX  ? "ptx"
                         : CUR_ISA == LT_ISA_TTX  ? "ttx" : "unknown";
    char             tgt[16];
    const lt_wrec_t *w0 = lt_wn() > 0u ? lt_wat(0u) : NULL;

    oclr();
    (void)snprintf(tgt, sizeof tgt, "%u", CUR_TGT);
    lt_abini(&ABD);
    lt_abgst(&ABD, isa, tgt, CUR_NAME[0] ? CUR_NAME : "(unnamed)", "workbench");
    lt_abhst(&ABD, hname_of(host));
    lt_absnp(&ABD);
    if (CUR_NAME[0] != '\0') lt_abfn(&ABD, CUR_NAME, w0 != NULL ? w0->at : 0u);
    if (HAS_BLK) lt_abblk(&ABD, &BLK);

#if defined(__wasm__) && !defined(__wasi__)
    {
        FILE f;
        f.buf = OBUF;
        f.cap = LTW_OCAP;
        f.len = 0u;
        (void)lt_abdmp(&ABD, &f);
        OLEN = (uint32_t)f.len;
        OBUF[OLEN] = '\0';
    }
#else
    {
        FILE *tf = tmpfile();
        if (tf != NULL) {
            (void)lt_abdmp(&ABD, tf);
            rewind(tf);
            OLEN = (uint32_t)fread(OBUF, 1u, LTW_OCAP - 1u, tf);
            OBUF[OLEN] = '\0';
            (void)fclose(tf);
        }
    }
#endif
    return OLEN;
}

/* ---- Deterministic execution, stepping, observation & FNV-1a digest ---- */

/*
 * ltw_seed — initialize SEED and SCR according to @mode.
 *
 * @mode: 0 = ltrun deterministic fill (i * 7 + 3),
 *        1 = ltrun --check doctor float ramp (1.0f | mantissa),
 *        2 = zero fill.
 */
void
ltw_seed(uint32_t mode)
{
    if (mode == 1u) {
        for (uint32_t k = 0u; k < LTW_SCAP / 4u; k++) {
            uint32_t w = 0x3F800000u | (k & 0xFFFFu);
            memcpy(SEED + k * 4u, &w, 4u);
        }
    } else if (mode == 2u) {
        memset(SEED, 0, LTW_SCAP);
    } else {
        for (uint32_t i = 0u; i < LTW_SCAP; i++)
            SEED[i] = (uint8_t)(i * 7u + 3u);
    }
    memcpy(SCR, SEED, LTW_SCAP);
}

/*
 * ltw_clra — clear all user-supplied kernel argument overrides.
 */
void
ltw_clra(void)
{
    memset(OV_ARG, 0, sizeof OV_ARG);
    memset(OV_SET, 0, sizeof OV_SET);
}

/*
 * ltw_sarg — set an explicit 64-bit override for kernel argument @idx.
 *
 * @idx: parameter index in [0, LT_MAX_KARG).
 * @lo:  low 32 bits of argument value (or offset from SCR+HEAD if @hi == ~0u).
 * @hi:  high 32 bits of argument value (0xFFFFFFFFu means relative to SCR+HEAD).
 */
void
ltw_sarg(uint32_t idx, uint32_t lo, uint32_t hi)
{
    if (idx >= LT_MAX_KARG) return;
    if (hi == 0xFFFFFFFFu)
        OV_ARG[idx] = (uint64_t)(uintptr_t)(SCR + LTW_HEAD) + (uint64_t)lo;
    else
        OV_ARG[idx] = ((uint64_t)hi << 32) | (uint64_t)lo;
    OV_SET[idx] = 1u;
}

/*
 * prep_kargs — populate LNCH.arg and PBLK identically to ltrun.c.
 *
 * Returns 0 on success or -1 on parameter layout failure.
 */
static int
prep_kargs(void)
{
    uint64_t base = (uint64_t)(uintptr_t)(SCR + LTW_HEAD);
    uint32_t used = 0u;

    memcpy(SCR, SEED, LTW_SCAP);
    memset(&LNCH, 0, sizeof LNCH);
    if (BLK.gmem <= LT_MAX_GDAT) {
        memcpy(GSEG, BLK.gdat, BLK.gmem);
        LNCH.gmem = (uint64_t)(uintptr_t)GSEG;
    }
    NBUF = 0u;
    GAP  = 0u;

    if (CUR_ISA == LT_ISA_PTX && CUR_FN < PMOD.nfn) {
        const lt_pfn_t *f = &PMOD.fns[CUR_FN];
        for (uint32_t i = 0u; i < f->nparam; i++)
            if (f->psz[i] == 8u) NBUF++;
        GAP = (NBUF <= 1u) ? (LTW_SCAP - LTW_HEAD)
                           : ((LTW_SCAP - LTW_HEAD) / NBUF) & ~(LT_K_ALIGN - 1u);
        if (NBUF != 0u && GAP == 0u) return -1;
        for (uint32_t i = 0u, j = 0u; i < f->nparam && i < LT_MAX_KARG; i++)
            LNCH.arg[i] = (f->psz[i] == 8u) ? (base + (uint64_t)j++ * GAP)
                                            : LT_K_VALUE;
    } else if (CUR_ISA == LT_ISA_GCN || CUR_ISA == LT_ISA_SASS) {
        lt_res_t rc = (CUR_ISA == LT_ISA_GCN)
                    ? lt_gprm(&KPRM, &IMG, CUR_NAME)
                    : lt_sshp(&KPRM, &IMG, CUR_NAME, LT_NV_PBASE);
        if (rc != LT_OK) return -1;
        NBUF = lt_kbufs(&KPRM);
        GAP  = lt_kgap(&KPRM, LTW_SCAP - LTW_HEAD);
        if (GAP == 0u) return -1;
        memset(PBLK, 0, sizeof PBLK);
        if (lt_kfill(PBLK, sizeof PBLK, &used, &KPRM, base, GAP) != LT_OK)
            return -1;
        LNCH.arg[0] = (uint64_t)(uintptr_t)PBLK;
    } else {
        NBUF = 1u;
        GAP  = LTW_SCAP - LTW_HEAD;
        LNCH.arg[0] = base;
    }

    for (uint32_t i = 0u; i < LT_MAX_KARG; i++)
        if (OV_SET[i] != 0u) LNCH.arg[i] = OV_ARG[i];
    return 0;
}

/*
 * fnv64_scr — compute 64-bit FNV-1a digest across SCR[0..LTW_SCAP).
 *
 * Returns 64-bit FNV-1a hash matching ltrun.
 */
static uint64_t
fnv64_scr(void)
{
    uint64_t h = 0xCBF29CE484222325ull;

    for (uint32_t i = 0u; i < LTW_SCAP; i++) {
        h ^= SCR[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

/*
 * emit_obs_events — append current lt_obs event ring as JSON array into OBUF.
 */
static void
emit_obs_events(void)
{
    uint32_t em = 0u;

    oputf("[");
    for (uint32_t k = 0u; k < lt_on() && k < 256u; k++) {
        const lt_orec_t *r = lt_oat(k);
        if (r == NULL) continue;
        if (em++ != 0u) oputf(",");
        oputf("{\"ev\":");
        ojson_str(lt_oname(r->ev));
        oputf(",\"lane\":%u,\"at\":%u,\"a\":%llu,\"b\":%llu}",
              r->lane, r->at, (unsigned long long)r->a,
              (unsigned long long)r->b);
    }
    oputf("]");
}

/*
 * ltw_obs — serialize the most recent lt_obs observation stream to JSON in OBUF.
 *
 * Returns number of retained observation events.
 */
uint32_t
ltw_obs(void)
{
    oclr();
    oputf("{\"total\":%llu,\"kept\":%u,\"lost\":%llu,\"events\":",
          (unsigned long long)lt_otot(), lt_on(),
          (unsigned long long)lt_olost());
    emit_obs_events();
    oputf("}");
    return lt_on();
}

/*
 * run_impl — shared execution driver supporting full runs, step budgets, and breakpoints.
 *
 * @blocks:  grid X dimension (clamped to [1, 256]).
 * @lx:      work-group X dimension (clamped to <= LT_MAX_ILAN).
 * @ly:      work-group Y dimension.
 * @lz:      work-group Z dimension.
 * @budget:  step budget (< 0 runs without step cap).
 * @brk_op:  IR instruction index breakpoint (< 0 disables breakpoint).
 * @obs_cls: observation event mask (LT_OC_* flags).
 * Returns LT_OK (0) on success, formatting JSON report into OBUF.
 */
static int32_t
run_impl(uint32_t blocks, uint32_t lx, uint32_t ly, uint32_t lz,
         int32_t budget, int32_t brk_op, uint32_t obs_cls)
{
    lt_res_t rc = LT_OK;
    uint64_t dg, ran_tot = 0u;
    int      hit = 0, wild = 0;
    uint32_t slane = 0u, sop = 0u;

    oclr();
    lt_wclr();
    if (!HAS_BLK) return (int32_t)LT_EBAD;
    if (lt_ivini(&IVM, &BLK) != LT_OK) return (int32_t)LT_EHOLE;
    if (prep_kargs() != 0) return (int32_t)LT_EBAD;

    if (blocks == 0u) blocks = 1u;
    if (blocks > 256u) blocks = 256u;
    LNCH.lsz[0] = lx == 0u ? 64u : lx;
    LNCH.lsz[1] = ly == 0u ? 1u  : ly;
    LNCH.lsz[2] = lz == 0u ? 1u  : lz;
    LNCH.gsz[0] = blocks;
    LNCH.gsz[1] = 1u;
    LNCH.gsz[2] = 1u;

    lt_oclr();
    lt_oarm(obs_cls);
    lt_dbarm(1);
    lt_dbfnc(0u, (uint64_t)(uintptr_t)SCR, (uint64_t)(uintptr_t)SCR + LTW_SCAP);
    lt_dbfnc(1u, (uint64_t)(uintptr_t)PBLK, (uint64_t)(uintptr_t)PBLK + sizeof PBLK);

    if (brk_op >= 0 && (uint32_t)brk_op < BLK.nins) {
        int32_t max_b = budget > 0 ? budget : 65536;
        int32_t b     = 0;

        while (b <= max_b) {
            lt_oclr();
            (void)prep_kargs();
            LNCH.lsz[0] = lx == 0u ? 64u : lx;
            LNCH.lsz[1] = ly == 0u ? 1u  : ly;
            LNCH.lsz[2] = lz == 0u ? 1u  : lz;
            LNCH.gsz[0] = blocks;
            LNCH.gsz[1] = 1u;
            LNCH.gsz[2] = 1u;
            lt_dbbud((int64_t)b);
            rc = lt_ivrun(&IVM, &LNCH);
            ran_tot = lt_dbran();
            hit     = lt_dbhit();
            wild    = lt_dbwld();
            slane   = lt_dblan();
            sop     = lt_dbop() == LT_DB_NOAT ? BLK.nins : lt_dbop();
            if (rc != LT_OK || !hit || sop == (uint32_t)brk_op) break;
            b++;
        }
    } else {
        lt_dbbud(budget < 0 ? 0x7FFFFFFFll : (int64_t)budget);
        for (uint32_t g = 0u; g < blocks; g++) {
            LNCH.gid[0] = g;
            rc = lt_ivrun(&IVM, &LNCH);
            ran_tot += lt_dbran();
            hit   = lt_dbhit();
            wild  = lt_dbwld();
            slane = lt_dblan();
            sop   = lt_dbop() == LT_DB_NOAT ? BLK.nins : lt_dbop();
            if (rc != LT_OK) break;
            if (budget >= 0 && hit) break;
        }
    }

    dg = fnv64_scr();
    oputf("{\"rc\":%d,\"digest\":\"%016llx\",\"ran\":%llu,\"hit\":%d,\"wild\":%d,\"lane\":%u,\"op\":%u,\"nbuf\":%u,\"gap\":%u,\"obsTotal\":%llu,\"obsKept\":%u,\"obsLost\":%llu,\"events\":",
          (int)rc, (unsigned long long)dg, (unsigned long long)ran_tot,
          hit, wild, slane, sop, NBUF, GAP,
          (unsigned long long)lt_otot(), lt_on(),
          (unsigned long long)lt_olost());
    emit_obs_events();
    oputf("}");
    lt_dbarm(0);
    lt_oarm(0u);
    return (int32_t)rc;
}

/*
 * ltw_run — execute the whole lowered kernel over SCR and compute FNV-1a digest.
 *
 * @blocks:  grid X dimension.
 * @lx:      work-group X dimension.
 * @ly:      work-group Y dimension.
 * @lz:      work-group Z dimension.
 * @obs_cls: observation event mask.
 * Returns LT_OK (0) on success or negative lt_res_t on trap/fence refusal.
 */
int32_t
ltw_run(uint32_t blocks, uint32_t lx, uint32_t ly, uint32_t lz, uint32_t obs_cls)
{
    return run_impl(blocks, lx, ly, lz, -1, -1, obs_cls);
}

/*
 * ltw_step — execute up to @budget ops or until hitting IR breakpoint @brk_op.
 *
 * @blocks:  grid X dimension.
 * @lx:      work-group X dimension.
 * @ly:      work-group Y dimension.
 * @lz:      work-group Z dimension.
 * @budget:  maximum operation budget (< 0 uses default cap when @brk_op >= 0).
 * @brk_op:  target IR instruction index (< 0 for pure step budget).
 * @obs_cls: observation event mask.
 * Returns LT_OK (0) on success or negative lt_res_t on trap/fence refusal.
 */
int32_t
ltw_step(uint32_t blocks, uint32_t lx, uint32_t ly, uint32_t lz,
         int32_t budget, int32_t brk_op, uint32_t obs_cls)
{
    return run_impl(blocks, lx, ly, lz, budget, brk_op, obs_cls);
}

/*
 * ltw_exec — execute or step with @budget (alias preserving backwards ABI).
 *
 * @blocks:  grid X dimension.
 * @lx:      work-group X dimension.
 * @ly:      work-group Y dimension.
 * @lz:      work-group Z dimension.
 * @budget:  step budget (< 0 runs whole kernel).
 * @obs_cls: observation event mask.
 * Returns LT_OK (0) on success or negative lt_res_t on trap/fence refusal.
 */
int32_t
ltw_exec(uint32_t blocks, uint32_t lx, uint32_t ly, uint32_t lz,
         int32_t budget, uint32_t obs_cls)
{
    return run_impl(blocks, lx, ly, lz, budget, -1, obs_cls);
}

/*
 * ltw_slot — read 64-bit SSA slot @v for lane @lane after ltw_run / ltw_step.
 *
 * @lane: linear lane index.
 * @v:    SSA value slot index.
 * Returns 64-bit raw bit pattern.
 */
uint64_t
ltw_slot(uint32_t lane, int32_t v)
{
    return lt_ivval(&IVM, &LNCH, lane, v);
}

/*
 * ltw_slot_lo — read low 32 bits of SSA slot @v for lane @lane.
 *
 * @lane: linear lane index.
 * @v:    SSA value slot index.
 * Returns low 32-bit unsigned word.
 */
uint32_t
ltw_slot_lo(uint32_t lane, int32_t v)
{
    return (uint32_t)(lt_ivval(&IVM, &LNCH, lane, v) & 0xFFFFFFFFull);
}

/*
 * ltw_slot_hi — read high 32 bits of SSA slot @v for lane @lane.
 *
 * @lane: linear lane index.
 * @v:    SSA value slot index.
 * Returns high 32-bit unsigned word.
 */
uint32_t
ltw_slot_hi(uint32_t lane, int32_t v)
{
    return (uint32_t)(lt_ivval(&IVM, &LNCH, lane, v) >> 32);
}

/*
 * ltw_msk — read 64-bit active execution mask starting at lane @base.
 *
 * @base: starting linear lane index.
 * Returns 64-bit active execution bitmask.
 */
uint64_t
ltw_msk(uint32_t base)
{
    return lt_ivmsk(&IVM, &LNCH, base);
}

/*
 * ltw_msk_lo — read low 32 bits of active execution mask starting at @base.
 *
 * @base: starting linear lane index.
 * Returns low 32-bit mask word.
 */
uint32_t
ltw_msk_lo(uint32_t base)
{
    return (uint32_t)(lt_ivmsk(&IVM, &LNCH, base) & 0xFFFFFFFFull);
}

/*
 * ltw_msk_hi — read high 32 bits of active execution mask starting at @base.
 *
 * @base: starting linear lane index.
 * Returns high 32-bit mask word.
 */
uint32_t
ltw_msk_hi(uint32_t base)
{
    return (uint32_t)(lt_ivmsk(&IVM, &LNCH, base) >> 32);
}

/*
 * ltw_fnv — compute 64-bit FNV-1a digest of SCR[0..LTW_SCAP).
 *
 * Returns 64-bit FNV-1a hash.
 */
uint64_t
ltw_fnv(void)
{
    return fnv64_scr();
}

/*
 * ltw_fnv_lo — compute low 32 bits of FNV-1a digest of SCR.
 *
 * Returns low 32-bit hash word.
 */
uint32_t
ltw_fnv_lo(void)
{
    return (uint32_t)(fnv64_scr() & 0xFFFFFFFFull);
}

/*
 * ltw_fnv_hi — compute high 32 bits of FNV-1a digest of SCR.
 *
 * Returns high 32-bit hash word.
 */
uint32_t
ltw_fnv_hi(void)
{
    return (uint32_t)(fnv64_scr() >> 32);
}
