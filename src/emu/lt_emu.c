/*
 * lt_emu.c — the emulator.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_emu.h"
#include "lt_ir.h"
#include "lt_why.h"
#include <string.h>
#include <stdio.h>
#include <assert.h>

/* ---- State ---- */

typedef struct {
    uint8_t  live;
    uint8_t  done;
    uint8_t  rd;
    uint8_t  wave;
    uint8_t  nc;
    uint8_t  ooo;
    uint8_t  wgt;
    uint8_t  nr;
    uint8_t  ctr[2];
    uint32_t at;
    uint32_t seq;
    int32_t  slot[LT_MAX_EDST];
    uint8_t  in[LT_MAX_ELAN];
    uint64_t val[LT_MAX_ELAN][LT_MAX_EDST];
} pend_t;

typedef struct {
    uint32_t pc;
    uint32_t end;
    uint32_t at;
    uint8_t  on;
    uint8_t  nc;
    uint8_t  ooo;
    uint8_t  wgt;
    uint8_t  nd;
    uint8_t  ctr[2];
    uint8_t  rc;
    uint8_t  ns;
    uint8_t  bar;
    int32_t  dst[LT_MAX_EDST];
    int32_t  src[LT_MAX_EDST];
    uint8_t  in[LT_MAX_ELAN];
} wstep_t;

#define SB_NONE  7u
#define SB_NEVER 6u
#define NO_CTR   255u

static lt_isa_t       ISA;
static lt_vmap_t      VMAP;
static lt_glow_t      GLW;
static lt_gkd_t       GKD;
static lt_slw_t       SLW;
static lt_skd_t       SKD;
static lt_stgt_t      STGT;
static lt_tlw_t       TLW;
static lt_tarch_t     TARCH;
static uint32_t       STEP0;

typedef struct {
    uint64_t key;
    uint32_t lane;
    uint32_t epo;
    uint32_t at;
} shad_t;

static shad_t         SHD[LT_MAX_ESHD];
static uint32_t       EPO[LT_MAX_EWAV];
static const uint8_t *CODE;
static uint32_t       CSZ;
static lt_gtgt_t      TGT;
static uint16_t       NMIX[LT_MAX_BVAL];
typedef struct {
    uint8_t  live;
    uint8_t  wave;
    uint8_t  nb;
    uint8_t  shr;
    uint16_t pend;
    uint32_t seq;
    uint32_t at;
    uint64_t ad;
} sreg_t;

static pend_t         PND[LT_MAX_EPND];
static sreg_t         STR[LT_MAX_ESTR];
static wstep_t        WS[LT_MAX_EWAV];
static uint64_t       OLD[LT_MAX_EWAV][LT_MAX_ELAN][LT_MAX_EDST];
static uint32_t       SEQ;
static uint32_t       NSTR;
static uint32_t       NWAV;
static uint32_t       WID;
static uint32_t       NLAN;

/* ---- Lowering ---- */

static void
bind(lt_emu_t *e, const uint8_t *code, uint32_t n)
{
    uint64_t sd = e->seed;

    assert(e != NULL && code != NULL);
    assert(n != 0u);

    CODE = code;
    CSZ  = n;
    memset(NMIX, 0, sizeof NMIX);
    for (uint32_t i = 0u; i < VMAP.n && i < LT_MAX_VMAP; i++) {
        int32_t v = VMAP.e[i].val;

        if (v >= 0 && (uint32_t)v < LT_MAX_BVAL) NMIX[v] = (uint16_t)(i + 1u);
    }
    memset(e, 0, sizeof *e);
    e->seed = sd;
}

static lt_res_t gcnin(lt_emu_t *e, lt_blk_t *b, const lt_img_t *img,
                      const uint8_t *code, uint32_t n, const lt_gkd_t *kd,
                      lt_gtgt_t tgt);

lt_res_t
lt_emlow(lt_emu_t *e, lt_blk_t *b, const lt_img_t *img, const char *name,
         lt_gtgt_t tgt)
{
    lt_gkd_t kd;
    lt_res_t rc;

    assert(e != NULL && b != NULL);
    assert(img != NULL && name != NULL);

    rc = lt_gkd(&kd, img, name);
    if (rc != LT_OK) return rc;
    if (kd.size == 0u || kd.code > img->size || kd.size > img->size - kd.code)
        return LT_WHY(LT_W_BADBODY, LT_EBAD, name, kd.code, kd.size,
                      img->size);
    return gcnin(e, b, img, img->data + kd.code, img->size - kd.code, &kd, tgt);
}

lt_res_t
lt_emkd(lt_emu_t *e, lt_blk_t *b, const uint8_t *code, uint32_t n,
        const lt_gkd_t *kd, lt_gtgt_t tgt)
{
    return gcnin(e, b, NULL, code, n, kd, tgt);
}

static lt_res_t
gcnin(lt_emu_t *e, lt_blk_t *b, const lt_img_t *img, const uint8_t *code,
      uint32_t n, const lt_gkd_t *kd, lt_gtgt_t tgt)
{
    lt_res_t rc;

    assert(e != NULL && b != NULL);
    assert(code != NULL && kd != NULL);

    if (n == 0u || n < kd->size)
        return LT_WHY(LT_W_BADBODY, LT_EBAD, "emulator", 0u, n, kd->size);
    GKD      = *kd;
    GKD.code = 0u;
    lt_bini(b);
    lt_vini(&VMAP);
    lt_glini(&GLW, b, &VMAP, tgt);
    if (img != NULL) lt_glvw(&GLW, img, img->data, img->size, kd->code);
    else             lt_glvw(&GLW, NULL, code, n, 0u);
    rc = lt_gkern(&GLW, code, kd->size, &GKD);
    if (rc != LT_OK) return rc;
    ISA = LT_ISA_GCN;
    TGT = tgt;
    bind(e, code, n);
    return LT_OK;
}

lt_res_t
lt_emsas(lt_emu_t *e, lt_blk_t *b, const lt_img_t *img, const char *name,
         lt_stgt_t sm, uint32_t opt)
{
    lt_res_t rc;

    assert(e != NULL && b != NULL);
    assert(img != NULL && name != NULL);

    rc = lt_skd(&SKD, img, name, opt);
    if (rc != LT_OK) return rc;
    lt_bini(b);
    lt_vini(&VMAP);
    lt_slini(&SLW, b, &VMAP, sm, &SKD);
    rc = lt_slimg(&SLW, img, name);
    if (rc != LT_OK) return rc;
    if (SLW.nfn != 1u)
        return LT_WHY(LT_W_EMFN, LT_EHOLE, name, 0u, SLW.nfn, 1u);
    ISA  = LT_ISA_SASS;
    STGT = sm;
    bind(e, SLW.fn[0].p, SLW.fn[0].size);
    return LT_OK;
}

lt_res_t
lt_emptx(lt_emu_t *e, lt_blk_t *b, const lt_pmod_t *mod, uint32_t fn)
{
    lt_res_t rc;

    assert(e != NULL && b != NULL);
    assert(mod != NULL);

    rc = lt_pkern(b, &VMAP, mod, fn);
    if (rc != LT_OK) return rc;
    ISA = LT_ISA_PTX;
    bind(e, (const uint8_t *)mod, 1u);
    return LT_OK;
}

lt_res_t
lt_emttx(lt_emu_t *e, lt_blk_t *b, const uint32_t *code, uint32_t n,
         lt_tarch_t arch, const lt_tcfg_t *cfg)
{
    lt_tinst_t i;

    assert(e != NULL && b != NULL);
    assert(code != NULL);

    if (n == 0u || n > LT_MAX_IMG / 4u) return LT_EBAD;
    lt_bini(b);
    lt_vini(&VMAP);
    lt_tlini(&TLW, b, &VMAP, arch);
    if (cfg != NULL) TLW.cfg = *cfg;
    for (uint32_t k = 0u; k < n; k++) {
        lt_res_t rc = lt_tdec(&i, code[k], arch);

        if (rc != LT_OK) return rc;
        rc = lt_tlem(&TLW, &i, k);
        if (rc != LT_OK) return rc;
    }
    ISA   = LT_ISA_TTX;
    TARCH = arch;
    bind(e, (const uint8_t *)code, n * 4u);
    return LT_OK;
}

/* ---- Names and lines ---- */

static const char *
named(int32_t v)
{
    assert(LT_MAX_VMAP < 65536u);
    assert(sizeof NMIX / sizeof NMIX[0] == LT_MAX_BVAL);

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL || NMIX[v] == 0u) return NULL;
    return VMAP.e[NMIX[v] - 1u].name;
}

static uint32_t
lend(const lt_blk_t *b, uint32_t pc)
{
    uint32_t k = pc;

    assert(b != NULL);
    assert(pc < b->nins);

    while (k < b->nins && b->ins[k].line == b->ins[pc].line) k++;
    return k;
}

static void
oprng(const lt_bin_t *n, uint32_t *lo, uint32_t *hi)
{
    uint32_t fl = lt_ir_ops[n->op].flags;

    assert(n != NULL && lo != NULL && hi != NULL);
    assert(n->na <= LT_MAX_LARG);

    *lo = ((fl & LT_IF_SINK) != 0u) ? 0u : 1u;
    *hi = n->na;
    if ((fl & LT_IF_LABEL) != 0u && *hi > 0u) (*hi)--;
    if (*lo > *hi) *lo = *hi;
}

static int
wrote(const lt_blk_t *b, uint32_t from, uint32_t to, int32_t v)
{
    assert(b != NULL);
    assert(to <= b->nins);

    for (uint32_t k = from; k < to; k++) {
        const lt_bin_t *n = &b->ins[k];

        if ((lt_ir_ops[n->op].flags & LT_IF_SINK) == 0u && n->na > 0u
            && n->a[0] == v) return 1;
    }
    return 0;
}

static lt_res_t
gdec(lt_inst_t *i, uint32_t at)
{
    uint32_t w[LT_MAX_GDW + 1u];
    uint32_t n;

    assert(i != NULL);
    assert(CODE != NULL);

    if (at >= CSZ || (at & 3u) != 0u) return LT_EBAD;
    n = (CSZ - at) / 4u;
    if (n > LT_MAX_GDW + 1u) n = LT_MAX_GDW + 1u;
    memcpy(w, CODE + at, n * 4u);
    return lt_gdec(i, w, n, TGT);
}

static lt_res_t
sdec(lt_sinst_t *i, uint32_t at)
{
    uint64_t lo, hi;

    assert(i != NULL);
    assert(CODE != NULL);

    if (at + 16u > CSZ || (at & 15u) != 0u) return LT_EBAD;
    memcpy(&lo, CODE + at, 8u);
    memcpy(&hi, CODE + at + 8u, 8u);
    return lt_sdec(i, lo, hi, STGT);
}

/* ---- Findings ---- */

static void
note(lt_emu_t *e, uint16_t why, uint32_t at, uint32_t w, int32_t v,
     uint32_t src)
{
    const char *r = named(v);

    assert(e != NULL);
    assert(e->nfnd <= LT_MAX_EFND);

    for (uint32_t k = 0u; k < e->nfnd; k++)
        if (e->fnd[k].why == why && e->fnd[k].at == at && e->fnd[k].reg == r)
            return;
    if (e->nfnd >= LT_MAX_EFND) { e->lost++; return; }
    if (e->nfnd == 0u) (void)LT_WHY(why, LT_EBAD, r, at, w, src);
    e->fnd[e->nfnd].why  = why;
    e->fnd[e->nfnd].at   = at;
    e->fnd[e->nfnd].wave = w;
    e->fnd[e->nfnd].src  = src;
    e->fnd[e->nfnd].reg  = r;
    e->nfnd++;
}

static uint64_t
rng(lt_emu_t *e)
{
    uint64_t z;

    assert(e != NULL);
    assert(sizeof z == 8u);

    z = (e->seed += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

/* ---- In flight ---- */

static int
held(uint32_t w, int32_t v, uint32_t rd)
{
    assert(w < LT_MAX_EWAV);
    assert(rd <= 1u);

    for (uint32_t p = 0u; p < LT_MAX_EPND; p++) {
        if (PND[p].live == 0u || PND[p].wave != w || PND[p].rd != rd) continue;
        for (uint32_t j = 0u; j < PND[p].nr; j++)
            if (PND[p].slot[j] == v) return (int)p;
    }
    return -1;
}

static int
oncnt(const pend_t *p, uint32_t c)
{
    assert(p != NULL);
    assert(p->nc <= 2u);

    for (uint32_t k = 0u; k < p->nc; k++) if (p->ctr[k] == c) return 1;
    return 0;
}

static uint32_t
count(uint32_t w, uint32_t c)
{
    uint32_t n = 0u;

    assert(w < LT_MAX_EWAV);
    assert(c < LT_MAX_ECTR);

    for (uint32_t p = 0u; p < LT_MAX_EPND; p++) {
        if (PND[p].live == 0u || PND[p].wave != w || !oncnt(&PND[p], c))
            continue;
        n += (PND[p].wgt != 0u && PND[p].nr > 1u) ? 2u : 1u;
    }
    return n;
}

static int
oldest(uint32_t w, int on, uint32_t c, int fresh)
{
    int      best = -1;
    uint32_t bs = UINT32_MAX;

    assert(w < LT_MAX_EWAV);
    assert(c < LT_MAX_ECTR);

    for (uint32_t p = 0u; p < LT_MAX_EPND; p++) {
        if (PND[p].live == 0u || PND[p].wave != w) continue;
        if (on && !oncnt(&PND[p], c)) continue;
        if (fresh && PND[p].done != 0u) continue;
        if (PND[p].seq < bs) { bs = PND[p].seq; best = (int)p; }
    }
    return best;
}

static int
pick(lt_emu_t *e, uint32_t w, uint32_t c, uint32_t at, uint32_t want)
{
    uint32_t n = 0u, k;
    int      any = 0;

    assert(e != NULL);
    assert(w < LT_MAX_EWAV);

    for (uint32_t p = 0u; p < LT_MAX_EPND; p++)
        if (PND[p].live != 0u && PND[p].wave == w && oncnt(&PND[p], c)) {
            n++;
            if (PND[p].ooo != 0u) any = 1;
        }
    if (n == 0u) return -1;
    if (!any) return oldest(w, 1, c, 0);
    if (want != 0u) note(e, LT_W_EMOOO, at, w, -1, want);
    k = (uint32_t)(rng(e) % n);
    for (uint32_t p = 0u; p < LT_MAX_EPND; p++)
        if (PND[p].live != 0u && PND[p].wave == w && oncnt(&PND[p], c)) {
            if (k == 0u) return (int)p;
            k--;
        }
    return -1;
}

static void
land(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, int p)
{
    pend_t  *q = &PND[p];
    uint32_t base = (uint32_t)q->wave * WID;

    assert(e != NULL && m != NULL && l != NULL);
    assert(p >= 0 && (uint32_t)p < LT_MAX_EPND);

    if (q->done != 0u) return;
    for (uint32_t li = 0u; li < WID && base + li < NLAN && q->rd == 0u; li++)
        for (uint32_t j = 0u; j < q->nr && q->in[li] != 0u; j++)
            lt_ivput(m, l, base + li, q->slot[j], q->val[li][j]);
    q->done = 1u;
    e->nland++;
}

static void
evict(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w, int skip)
{
    int      best = -1;
    uint32_t bs = UINT32_MAX;

    assert(e != NULL && m != NULL);
    assert(w < LT_MAX_EWAV);

    for (uint32_t pass = 0u; pass < 2u && best < 0; pass++)
        for (uint32_t p = 0u; p < LT_MAX_EPND; p++) {
            if (PND[p].live == 0u || (int)p == skip) continue;
            if (pass == 0u && PND[p].wave != w) continue;
            if (PND[p].seq < bs) { bs = PND[p].seq; best = (int)p; }
        }
    if (best < 0) return;
    land(e, m, l, best);
    PND[best].live = 0u;
}

static uint32_t
cap(uint32_t c)
{
    uint32_t most = 0u;

    assert(c < LT_MAX_ECTR);
    assert(lt_gcn_waitn < 256u);

    if (ISA != LT_ISA_GCN) return UINT32_MAX;
    for (uint32_t k = 0u; k < lt_gcn_waitn; k++) {
        const lt_gwait_t *r = &lt_gcn_wait[k];
        uint32_t          bits = (uint32_t)r->ahi - r->alo + 1u;

        if (r->ctr != c || (uint32_t)TGT < r->lo || (uint32_t)TGT > r->hi)
            continue;
        if (r->blo != (uint8_t)LT_GW_NONE) bits += (uint32_t)r->bhi - r->blo + 1u;
        if (bits < 32u && (1u << bits) - 1u > most) most = (1u << bits) - 1u;
    }
    return most != 0u ? most : UINT32_MAX;
}

static void
satur(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w,
      const pend_t *q)
{
    assert(e != NULL && q != NULL);
    assert(q->nc <= 2u);

    for (uint32_t k = 0u; k < q->nc; k++) {
        uint32_t c = q->ctr[k], most = cap(c);

        for (uint32_t g = 0u; g < LT_MAX_EPND && count(w, c) > most; g++) {
            int p = pick(e, w, c, 0u, 0u);

            if (p < 0) break;
            land(e, m, l, p);
            PND[p].live = 0u;
        }
    }
}

/* ---- Stores ---- */

static int
sheld(const sreg_t *r)
{
    assert(r != NULL);
    assert(r->pend < LT_MAX_EPND);

    return r->live != 0u && PND[r->pend].live != 0u
        && PND[r->pend].seq == r->seq;
}

static void
stale(lt_emu_t *e)
{
    uint32_t n = lt_ivjn();

    assert(e != NULL && WID != 0u);
    assert(NSTR <= LT_MAX_ESTR);

    for (uint32_t k = 0u; k < n; k++) {
        const lt_ivjr_t *j = lt_ivjr(k);
        uint32_t         w;

        if (j == NULL || j->wr == 1u) continue;
        w = j->lane / WID;
        for (uint32_t r = 0u; r < NSTR; r++) {
            const sreg_t *s = &STR[r];

            if (!sheld(s) || s->wave == w || s->shr != j->shr) continue;
            if (j->ad + j->nb <= s->ad || s->ad + s->nb <= j->ad) continue;
            note(e, LT_W_EMSTALE, WS[w].at, w, -1, s->at);
        }
    }
}

static void
stores(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w, int p)
{
    uint32_t n = lt_ivjn(), r = 0u;

    assert(e != NULL);
    assert(p >= 0 && (uint32_t)p < LT_MAX_EPND);

    for (uint32_t k = 0u; k < n; k++) {
        const lt_ivjr_t *j = lt_ivjr(k);

        if (j == NULL || j->wr != 1u || j->lane / WID != w) continue;
        for (uint32_t g = 0u; g < LT_MAX_EPND; g++) {
            while (r < LT_MAX_ESTR && sheld(&STR[r])) r++;
            if (r < LT_MAX_ESTR) break;
            evict(e, m, l, w, p);
            r = 0u;
        }
        if (r >= LT_MAX_ESTR) return;
        STR[r].live = 1u;
        STR[r].wave = (uint8_t)w;
        STR[r].nb   = j->nb;
        STR[r].shr  = j->shr;
        STR[r].pend = (uint16_t)p;
        STR[r].seq  = PND[p].seq;
        STR[r].at   = WS[w].at;
        STR[r].ad   = j->ad;
        if (r >= NSTR) NSTR = r + 1u;
    }
}

/* ---- Waits ---- */

static uint32_t
sgval(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t w, const lt_inst_t *i)
{
    uint32_t c = i->f[LT_GF_SDST];
    char     nm[16];
    int      k;

    assert(m != NULL && l != NULL);
    assert(i != NULL);

    if (!lt_ghas(i, LT_GF_SDST)) return 0u;
    for (uint32_t r = 0u; r < lt_gcn_onmn; r++)
        if (lt_gcn_onm[r].v == c && (uint32_t)TGT >= lt_gcn_onm[r].lo
            && (uint32_t)TGT <= lt_gcn_onm[r].hi
            && strcmp(lt_gcn_onm[r].nm, "null") == 0) return 0u;
    if (c >= 106u) return 0u;
    k = snprintf(nm, sizeof nm, "s%u", c);
    if (k <= 0 || (size_t)k >= sizeof nm) return 0u;
    return (uint32_t)lt_ivval(m, l, w * WID,
                              lt_vfind(&VMAP, nm, (uint32_t)k));
}

static void
drain(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w, uint32_t c,
      uint32_t n, uint32_t at)
{
    assert(e != NULL && m != NULL);
    assert(c < LT_MAX_ECTR);

    for (uint32_t g = 0u; g < LT_MAX_EPND; g++) {
        int p;

        if (count(w, c) <= n) return;
        p = pick(e, w, c, at, n);
        if (p < 0) return;
        land(e, m, l, p);
        PND[p].live = 0u;
    }
}

static void
wait1(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w,
      const lt_inst_t *i, uint32_t at)
{
    uint32_t x = (uint32_t)i->simm & 0xFFFFu;

    assert(e != NULL && i != NULL);
    assert(i->mnem != NULL);

    for (uint32_t k = 0u; k < lt_gcn_waitn; k++) {
        const lt_gwait_t *r = &lt_gcn_wait[k];
        uint32_t aw = (uint32_t)r->ahi - r->alo + 1u, n;

        if (strcmp(r->name, i->mnem) != 0) continue;
        if ((uint32_t)TGT < r->lo || (uint32_t)TGT > r->hi) continue;
        n = (x >> r->alo) & ((1u << aw) - 1u);
        if (r->blo != (uint8_t)LT_GW_NONE)
            n |= ((x >> r->blo) & ((1u << (r->bhi - r->blo + 1u)) - 1u)) << aw;
        if (r->sgpr != 0u) n = (n + sgval(m, l, w, i)) & ((1u << aw) - 1u);
        drain(e, m, l, w, r->ctr, n, at);
    }
}

/* ---- One instruction ---- */

static uint32_t
mkind(const lt_blk_t *b, uint32_t pc, uint32_t end)
{
    int ld = 0, st = 0, at = 0, wr = 0;

    assert(b != NULL);
    assert(end <= b->nins);

    for (uint32_t k = pc; k < end; k++) {
        const lt_bin_t *n  = &b->ins[k];
        uint32_t        fl = lt_ir_ops[n->op].flags;

        if (lt_ir_ops[n->op].cls == LT_IC_MEM) {
            if ((fl & LT_IF_SINK) != 0u) st = 1; else ld = 1;
        } else if (lt_ir_ops[n->op].cls == LT_IC_ATOM) {
            at = 1;
        }
        if ((fl & LT_IF_SINK) == 0u && n->na > 0u && named(n->a[0]) != NULL)
            wr = 1;
    }
    if (ld || (at && wr)) return LT_GW_RET;
    if (st || at) return LT_GW_NORET;
    return LT_GW_NONE;
}

static uint32_t
feeds(wstep_t *s, const char *fmt, uint32_t kind)
{
    assert(s != NULL && fmt != NULL);
    assert(kind == LT_GW_RET || kind == LT_GW_NORET);

    s->nc = 0u;
    for (uint32_t k = 0u; k < lt_gcn_feedn; k++) {
        const lt_gfeed_t *f = &lt_gcn_feed[k];

        if (strcmp(f->fmt, fmt) != 0) continue;
        if ((uint32_t)TGT < f->lo || (uint32_t)TGT > f->hi) continue;
        if (f->kind != (uint8_t)LT_GW_ANY && f->kind != (uint8_t)kind) continue;
        if (s->nc >= 2u) break;
        s->ctr[s->nc++] = f->ctr;
        s->ooo |= f->ord;
        s->wgt |= f->wgt;
    }
    return s->nc;
}

static void
hazard(lt_emu_t *e, const lt_ivm_t *m, uint32_t w)
{
    const lt_blk_t *b = m->blk;
    const wstep_t  *s = &WS[w];

    assert(e != NULL && m != NULL);
    assert(w < LT_MAX_EWAV);

    for (uint32_t k = s->pc; k < s->end; k++) {
        const lt_bin_t *n = &b->ins[k];
        uint32_t        lo, hi;
        int             p;

        oprng(n, &lo, &hi);
        for (uint32_t j = lo; j < hi; j++) {
            if (named(n->a[j]) == NULL || wrote(b, s->pc, k, n->a[j])) continue;
            p = held(w, n->a[j], 0u);
            if (p >= 0) note(e, LT_W_EMREAD, s->at, w, n->a[j], PND[p].at);
        }
        if (lo != 1u || named(n->a[0]) == NULL) continue;
        p = held(w, n->a[0], 0u);
        if (p >= 0) note(e, LT_W_EMWAW, s->at, w, n->a[0], PND[p].at);
        p = held(w, n->a[0], 1u);
        if (p >= 0) note(e, LT_W_EMWAR, s->at, w, n->a[0], PND[p].at);
    }
}

static void
dests(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t w, wstep_t *s)
{
    const lt_blk_t *b = m->blk;
    uint32_t        k = s->pc, base = w * WID;

    assert(m != NULL && l != NULL);
    assert(s != NULL);

    while (k < s->end && lt_ir_ops[b->ins[k].op].cls != LT_IC_MEM
           && lt_ir_ops[b->ins[k].op].cls != LT_IC_ATOM) k++;
    if (k >= s->end) k = s->pc;
    for (; k < s->end && s->nd < LT_MAX_EDST; k++) {
        const lt_bin_t *n = &b->ins[k];

        if ((lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u || n->na == 0u) continue;
        if (named(n->a[0]) == NULL || wrote(b, s->pc, k, n->a[0])) continue;
        s->dst[s->nd++] = n->a[0];
    }
    for (uint32_t li = 0u; li < WID && base + li < NLAN; li++)
        for (uint32_t j = 0u; j < s->nd; j++)
            OLD[w][li][j] = lt_ivval(m, l, base + li, s->dst[j]);
}

static void
srcs(const lt_ivm_t *m, wstep_t *s)
{
    const lt_blk_t *b = m->blk;

    assert(m != NULL);
    assert(s != NULL);

    for (uint32_t k = s->pc; k < s->end; k++) {
        const lt_bin_t *n = &b->ins[k];
        uint32_t        lo, hi;

        oprng(n, &lo, &hi);
        for (uint32_t j = lo; j < hi && s->ns < LT_MAX_EDST; j++) {
            int seen = 0;

            if (named(n->a[j]) == NULL || wrote(b, s->pc, k, n->a[j])) continue;
            for (uint32_t q = 0u; q < s->ns; q++) if (s->src[q] == n->a[j]) seen = 1;
            if (!seen) s->src[s->ns++] = n->a[j];
        }
    }
}

static uint32_t
wpc(const lt_ivm_t *m, uint32_t w)
{
    uint32_t base = w * WID;

    assert(m != NULL);
    assert(w < LT_MAX_EWAV);

    for (uint32_t li = 0u; li < WID && base + li < NLAN; li++) {
        uint32_t pc = lt_ivat(m, base + li);

        if (pc != UINT32_MAX) return pc;
    }
    return UINT32_MAX;
}

static void
gpre(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w)
{
    wstep_t  *s = &WS[w];
    lt_inst_t i;
    uint32_t  kind;

    assert(e != NULL && m != NULL);
    assert(ISA == LT_ISA_GCN);

    if (gdec(&i, s->at) != LT_OK) return;
    wait1(e, m, l, w, &i, s->at);
    hazard(e, m, w);
    kind = mkind(m->blk, s->pc, s->end);
    if (kind == LT_GW_NONE) return;
    if (feeds(s, i.fmt, kind) == 0u) {
        note(e, LT_W_EMNOROW, s->at, w, -1, 0u);
        return;
    }
    if (kind == LT_GW_RET) dests(m, l, w, s);
}

static uint32_t
sfld(const lt_sinst_t *i, uint32_t f, uint32_t none)
{
    assert(i != NULL);
    assert(f < (uint32_t)LT_SN_COUNT);

    return (i->on[f] != 0u) ? (uint32_t)i->f[f] : none;
}

static void
spre(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w)
{
    wstep_t   *s = &WS[w];
    lt_sinst_t i;
    uint32_t   wtm, wrb, rdb;

    assert(e != NULL && m != NULL);
    assert(ISA == LT_ISA_SASS);

    if (sdec(&i, s->at) != LT_OK) return;
    wtm = sfld(&i, LT_SN_WTM, 0u);
    wrb = sfld(&i, LT_SN_WRB, SB_NONE);
    rdb = sfld(&i, LT_SN_RDB, SB_NONE);
    for (uint32_t k = 0u; k < SB_NEVER; k++)
        if ((wtm >> k) & 1u) drain(e, m, l, w, k, 0u, s->at);
    hazard(e, m, w);
    if (wrb < SB_NEVER) {
        dests(m, l, w, s);
        s->nc     = (s->nd != 0u) ? 1u : 0u;
        s->ctr[0] = (uint8_t)wrb;
    }
    if (rdb < SB_NEVER) {
        srcs(m, s);
        if (s->ns != 0u) s->rc = (uint8_t)rdb;
    }
}

static int
onarch(uint8_t lo, uint8_t hi)
{
    assert(lo <= hi);
    assert((uint32_t)TARCH < (uint32_t)LT_T_COUNT);

    return (uint32_t)TARCH >= lo && (uint32_t)TARCH <= hi;
}

static uint32_t
tmod(const lt_tinst_t *i)
{
    assert(i != NULL);
    assert(i->nf <= LT_MAX_TF);

    for (uint32_t k = 0u; k < i->nf; k++)
        if (i->fnm[k] != NULL && strcmp(i->fnm[k], "instr_mod1") == 0)
            return i->fv[k];
    return 0u;
}

static int
islate(const lt_tinst_t *i, uint32_t mod)
{
    assert(i != NULL && i->mnem != NULL);
    assert(mod < 16u);

    for (uint32_t k = 0u; k < lt_ttx_laten; k++) {
        const lt_tlate_t *r = &lt_ttx_late[k];

        if (strcmp(r->mnem, i->mnem) != 0 || !onarch(r->lo, r->hi)) continue;
        if (r->mods == 0u || ((r->mods >> mod) & 1u) != 0u) return 1;
    }
    return 0;
}

static int
tstall(void)
{
    assert(ISA == LT_ISA_TTX);
    assert(lt_ttx_stalln < 256u);

    for (uint32_t k = 0u; k < lt_ttx_stalln; k++)
        if (onarch(lt_ttx_stall[k].lo, lt_ttx_stall[k].hi)) return 1;
    return 0;
}

static int32_t
tblind(const lt_tinst_t *i, uint32_t word, uint32_t mod)
{
    char nm[8];

    assert(i != NULL && i->mnem != NULL);
    assert(mod < 16u);

    for (uint32_t k = 0u; k < lt_ttx_blindn; k++) {
        const lt_tblind_t *r = &lt_ttx_blind[k];
        uint32_t           v;
        int                n;

        if (strcmp(r->mnem, i->mnem) != 0 || !onarch(r->lo, r->hi)) continue;
        if (r->mask != 0u && (mod & r->mask) == 0u) continue;
        v = (word >> r->blo) & ((1u << (r->bhi - r->blo + 1u)) - 1u);
        n = snprintf(nm, sizeof nm, "l%u", v);
        if (n <= 0 || (size_t)n >= sizeof nm) return -1;
        return lt_vfind(&VMAP, nm, (uint32_t)n);
    }
    return -1;
}

static void
retire(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w, uint32_t lim)
{
    assert(e != NULL && m != NULL);
    assert(w < LT_MAX_EWAV);

    for (uint32_t p = 0u; p < LT_MAX_EPND; p++) {
        if (PND[p].live == 0u || PND[p].wave != w || PND[p].seq >= lim) continue;
        land(e, m, l, (int)p);
        PND[p].live = 0u;
    }
}

static void
newer(const lt_ivm_t *m, lt_lnch_t *l, uint32_t w)
{
    const wstep_t *s = &WS[w];
    uint32_t       base = w * WID;

    assert(m != NULL && l != NULL);
    assert(w < LT_MAX_EWAV);

    if (s->on == 0u) return;
    for (uint32_t p = 0u; p < LT_MAX_EPND; p++) {
        pend_t *q = &PND[p];

        if (q->live == 0u || q->wave != w || q->rd != 0u || q->seq >= STEP0)
            continue;
        for (uint32_t j = 0u; j < q->nr; j++) {
            if (!wrote(m->blk, s->pc, s->end, q->slot[j])) continue;
            for (uint32_t li = 0u; li < WID && base + li < NLAN; li++)
                q->val[li][j] = lt_ivval(m, l, base + li, q->slot[j]);
        }
    }
}

static void
tpre(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w)
{
    wstep_t   *s = &WS[w];
    lt_tinst_t i;
    uint32_t   word, mod;
    int32_t    bv;
    int        seen = 0, blind = -1, p;

    assert(e != NULL && m != NULL);
    assert(ISA == LT_ISA_TTX);

    if (s->at >= CSZ / 4u) return;
    memcpy(&word, CODE + s->at * 4u, 4u);
    if (lt_tdec(&i, word, TARCH) != LT_OK || i.mnem == NULL) return;
    mod = tmod(&i) & 15u;
    bv  = tblind(&i, word, mod);
    srcs(m, s);
    for (uint32_t q = 0u; q < s->ns; q++) {
        p = held(w, s->src[q], 0u);
        if (p < 0) continue;
        if (!tstall()) note(e, LT_W_EMLATE, s->at, w, s->src[q], PND[p].at);
        else if (s->src[q] == bv) blind = p;
        else seen = 1;
    }
    s->ns = 0u;
    if (tstall() && seen) retire(e, m, l, w, UINT32_MAX);
    else if (tstall() && blind >= 0)
        note(e, LT_W_EMLATE, s->at, w, bv, PND[blind].at);
    if (!islate(&i, mod)) return;
    dests(m, l, w, s);
    s->nc     = (s->nd != 0u) ? 1u : 0u;
    s->ctr[0] = 0u;
}

static shad_t *
shget(uint64_t key, int make)
{
    uint32_t h = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 40) % LT_MAX_ESHD;

    assert(key != 0u);
    assert(LT_MAX_ESHD > 64u);

    for (uint32_t k = 0u; k < 64u; k++) {
        shad_t *s = &SHD[(h + k) % LT_MAX_ESHD];

        if (s->key == key) return s;
        if (s->key == 0u) {
            if (!make) return NULL;
            s->key = key;
            return s;
        }
    }
    return NULL;
}

static void
race1(lt_emu_t *e, const lt_ivjr_t *j)
{
    uint32_t w = j->lane / WID;
    uint64_t g0 = j->ad >> 2, g1 = (j->ad + j->nb - 1u) >> 2;

    assert(e != NULL && j != NULL);
    assert(w < LT_MAX_EWAV);

    for (uint64_t g = g0; g <= g1 && g < g0 + 4u; g++) {
        uint64_t key = (g << 1) | 1u | ((uint64_t)j->shr << 63);
        shad_t  *s = shget(key, j->wr == 1u);

        if (s == NULL) continue;
        if (s->at != 0u && s->lane != j->lane && s->epo == EPO[w])
            note(e, (j->wr == 1u) ? LT_W_EMWWR : LT_W_EMRACE, WS[w].at, w,
                 -1, s->at - 1u);
        if (j->wr != 1u) continue;
        s->lane = j->lane;
        s->epo  = EPO[w];
        s->at   = WS[w].at + 1u;
    }
}

static void
races(lt_emu_t *e)
{
    uint32_t n = lt_ivjn();

    assert(e != NULL);
    assert(ISA == LT_ISA_PTX);

    for (uint32_t k = 0u; k < n; k++) {
        const lt_ivjr_t *j = lt_ivjr(k);

        if (j != NULL && j->wr != 2u) race1(e, j);
    }
}

static void
ppre(const lt_ivm_t *m, uint32_t w)
{
    wstep_t *s = &WS[w];

    assert(m != NULL);
    assert(ISA == LT_ISA_PTX);

    for (uint32_t k = s->pc; k < s->end; k++)
        if (m->blk->ins[k].op == (uint8_t)LT_IR_BAR) s->bar = 1u;
}

static void
ppost(const lt_ivm_t *m, uint32_t w)
{
    const wstep_t *s = &WS[w];
    uint32_t       pc = wpc(m, w);

    assert(m != NULL);
    assert(w < LT_MAX_EWAV);

    if (s->on == 0u || s->bar == 0u) return;
    if (pc == UINT32_MAX || pc >= m->blk->nins || m->blk->ins[pc].line != s->at)
        EPO[w]++;
}

static void
pre(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w)
{
    wstep_t *s = &WS[w];
    uint32_t pc = wpc(m, w);

    assert(e != NULL && m != NULL);
    assert(w < LT_MAX_EWAV);

    memset(s, 0, sizeof *s);
    s->rc = NO_CTR;
    if (pc == UINT32_MAX || pc >= m->blk->nins) return;
    s->pc  = pc;
    s->end = lend(m->blk, pc);
    s->at  = m->blk->ins[pc].line;
    s->on  = 1u;
    for (uint32_t li = 0u; li < WID && w * WID + li < NLAN; li++) {
        uint32_t at = lt_ivat(m, w * WID + li);

        s->in[li] = (uint8_t)(at < m->blk->nins && m->blk->ins[at].line == s->at);
    }
    if (ISA == LT_ISA_SASS)     spre(e, m, l, w);
    else if (ISA == LT_ISA_TTX) tpre(e, m, l, w);
    else if (ISA == LT_ISA_PTX) ppre(m, w);
    else                        gpre(e, m, l, w);
}

static int
freep(void)
{
    assert(LT_MAX_EPND > 0u);
    assert(LT_MAX_EPND < 256u * 256u);

    for (uint32_t p = 0u; p < LT_MAX_EPND; p++)
        if (PND[p].live == 0u) return (int)p;
    return -1;
}

static pend_t *
mkent(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w, uint32_t rd,
      int *pp)
{
    const wstep_t *s = &WS[w];
    pend_t        *q;
    int            p = freep();

    assert(e != NULL && pp != NULL);
    assert(rd <= 1u);

    if (p < 0) { evict(e, m, l, w, -1); p = freep(); }
    *pp = p;
    if (p < 0) return NULL;
    q = &PND[p];
    memset(q, 0, sizeof *q);
    q->live = 1u;
    q->rd   = (uint8_t)rd;
    q->wave = (uint8_t)w;
    q->at   = s->at;
    q->seq  = SEQ++;
    if (rd) {
        q->nc     = 1u;
        q->ctr[0] = s->rc;
        q->nr     = s->ns;
        memcpy(q->slot, s->src, sizeof q->slot);
        return q;
    }
    q->nc  = s->nc;
    q->ooo = s->ooo;
    q->wgt = s->wgt;
    q->nr  = s->nd;
    memcpy(q->ctr, s->ctr, sizeof q->ctr);
    memcpy(q->slot, s->dst, sizeof q->slot);
    memcpy(q->in, s->in, sizeof q->in);
    return q;
}

static void
post(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l, uint32_t w)
{
    const wstep_t *s = &WS[w];
    uint32_t       base = w * WID;
    pend_t        *q;
    int            p;

    assert(e != NULL && m != NULL);
    assert(w < LT_MAX_EWAV);

    if (ISA == LT_ISA_TTX) { newer(m, l, w); retire(e, m, l, w, STEP0); }
    if (s->on == 0u) return;
    if (s->rc != NO_CTR) (void)mkent(e, m, l, w, 1u, &p);
    if (s->nc == 0u) return;
    q = mkent(e, m, l, w, 0u, &p);
    if (q == NULL) return;
    for (uint32_t li = 0u; li < WID && base + li < NLAN; li++)
        for (uint32_t j = 0u; j < s->nd && s->in[li] != 0u; j++) {
            q->val[li][j] = lt_ivval(m, l, base + li, s->dst[j]);
            lt_ivput(m, l, base + li, s->dst[j], OLD[w][li][j]);
        }
    stores(e, m, l, w, p);
    satur(e, m, l, w, q);
}

static void
early(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l)
{
    assert(e != NULL && m != NULL);
    assert(NWAV <= LT_MAX_EWAV);

    if (ISA == LT_ISA_TTX) return;
    for (uint32_t w = 0u; w < NWAV; w++) {
        int p = oldest(w, 0, 0u, 1);

        if (p >= 0 && (rng(e) & 3u) == 0u) land(e, m, l, p);
    }
}

/* ---- Running ---- */

static lt_res_t
shape(const lt_ivm_t *m, const lt_lnch_t *l)
{
    assert(m != NULL && l != NULL);
    assert(m->blk != NULL);

    NLAN = l->lsz[0] * l->lsz[1] * l->lsz[2];
    WID  = (m->wave != 0u) ? m->wave : NLAN;
    if (WID == 0u || WID > LT_MAX_ELAN)
        return LT_WHY(LT_W_EMFULL, LT_EFULL, "wave", 0u, WID, LT_MAX_ELAN);
    NWAV = (NLAN + WID - 1u) / WID;
    if (NWAV > LT_MAX_EWAV)
        return LT_WHY(LT_W_EMFULL, LT_EFULL, "waves", 0u, NWAV, LT_MAX_EWAV);
    return LT_OK;
}

lt_res_t
lt_emrun(lt_emu_t *e, const lt_ivm_t *m, lt_lnch_t *l)
{
    lt_res_t rc;
    int      more = 1;

    assert(e != NULL && m != NULL && l != NULL);
    assert(CODE != NULL);

    memset(PND, 0, sizeof PND);
    memset(STR, 0, sizeof STR);
    NSTR = 0u;
    memset(SHD, 0, sizeof SHD);
    memset(EPO, 0, sizeof EPO);
    SEQ = 0u;
    e->nstep = e->nland = e->nfnd = e->lost = 0u;
    rc = lt_ivbeg(m, l);
    if (rc != LT_OK) return rc;
    rc = shape(m, l);
    if (rc != LT_OK) return rc;
    lt_ivjon(1);

    while (more && e->nstep < LT_MAX_ESTP) {
        for (uint32_t w = 0u; w < NWAV; w++) pre(e, m, l, w);
        STEP0 = SEQ;
        rc = lt_ivstp(m, l, &more);
        stale(e);
        if (ISA == LT_ISA_PTX) races(e);
        for (uint32_t w = 0u; w < NWAV; w++) post(e, m, l, w);
        for (uint32_t w = 0u; w < NWAV && ISA == LT_ISA_PTX; w++) ppost(m, w);
        e->nstep++;
        if (rc != LT_OK) break;
        if (more) early(e, m, l);
    }
    lt_ivjon(0);
    if (rc != LT_OK) return rc;
    if (more)
        return LT_WHY(LT_W_EMFULL, LT_EFULL, "steps", 0u, e->nstep,
                      LT_MAX_ESTP);
    return (e->nfnd != 0u) ? LT_EBAD : LT_OK;
}
