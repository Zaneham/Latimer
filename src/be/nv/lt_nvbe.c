/*
 * lt_nvbe.c — a block of Lingua becomes SASS.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_nv.h"
#include "lt_cfg.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Emission ---- */

#define NV_DW  1u
#define NV_DR  2u
#define NV_BW  1u
#define NV_BR  2u

typedef struct {
    lt_nrm_t rd;
    lt_nrm_t wr;
} lt_nrw_t;

static void put(lt_nmod_t *m, const uint64_t *w)
{
    assert(m != NULL && w != NULL);
    assert(m->clen <= LT_MAX_NVCODE);

    if (m->clen + 16u > LT_MAX_NVCODE) {
        lt_wput(LT_W_CODEFULL, LT_EFULL, NULL, 0u, m->clen, LT_MAX_NVCODE);
        m->nerr++;
        return;
    }
    memcpy(m->code + m->clen, w, 16u);
    m->clen += 16u;
}

/* ---- Scratch ---- */

static uint32_t sct(lt_nmod_t *m, uint32_t k)
{
    assert(m != NULL);
    assert(k < LT_NV_D0);

    if (k + 1u > m->smax) m->smax = k + 1u;
    return m->sbas + k;
}

static uint32_t scd(lt_nmod_t *m, uint32_t k)
{
    uint32_t r = LT_NV_D0 + 2u * k;

    assert(m != NULL);
    assert(r + 2u <= LT_NV_NSCR);

    if (r + 2u > m->smax) m->smax = r + 2u;
    return m->sbas + r;
}

static uint32_t scw(lt_nmod_t *m, uint32_t k)
{
    assert(m != NULL);
    assert(k < LT_NV_NW);

    return m->wbas + k;
}

/* ---- Register sets ---- */

static void msr(lt_nrm_t *s, uint32_t r, uint32_t n)
{
    assert(s != NULL);
    assert(n <= 2u);

    for (uint32_t k = 0; k < n; k++) {
        uint32_t x = r + k;

        if (x >= LT_MAX_NVREG) continue;
        s->w[x >> 6] |= 1ull << (x & 63u);
    }
}

static int mshit(const lt_nrm_t *a, const lt_nrm_t *b)
{
    assert(a != NULL && b != NULL);

    for (uint32_t k = 0; k < 4u; k++)
        if ((a->w[k] & b->w[k]) != 0ull) return 1;
    return 0;
}

/* ---- Scoreboards ---- */

static uint32_t live(const lt_nmod_t *m)
{
    uint32_t msk = 0u;

    assert(m != NULL);

    for (uint32_t k = 0; k < LT_NV_NBAR; k++)
        if (m->bkd[k] != 0u) msk |= 1u << k;
    return msk;
}

static void drain(lt_nmod_t *m)
{
    assert(m != NULL);
    assert(m->pend < 64u);

    m->pend |= live(m);
    memset(m->bkd, 0, sizeof m->bkd);
}

static uint32_t hazard(const lt_nmod_t *m, const lt_nrw_t *x)
{
    uint32_t msk = 0u;

    assert(m != NULL && x != NULL);

    for (uint32_t k = 0; k < LT_NV_NBAR; k++) {
        if (m->bkd[k] == NV_BW
            && (mshit(&m->brs[k], &x->rd) || mshit(&m->brs[k], &x->wr)))
            msk |= 1u << k;
        else if (m->bkd[k] == NV_BR && mshit(&m->brs[k], &x->wr))
            msk |= 1u << k;
    }
    return msk;
}

static uint32_t nfree(const lt_nmod_t *m, uint32_t msk)
{
    uint32_t n = 0u;

    assert(m != NULL);
    assert(msk < 64u);

    for (uint32_t k = 0; k < LT_NV_NBAR; k++)
        if (m->bkd[k] == 0u || (msk & (1u << k)) != 0u) n++;
    return n;
}

static uint32_t take(lt_nmod_t *m, const lt_nrm_t *s, uint32_t kind)
{
    uint32_t k = 0u;

    assert(m != NULL && s != NULL);
    assert(kind == NV_BW || kind == NV_BR);

    while (k < LT_NV_NBAR && m->bkd[k] != 0u) k++;
    if (k >= LT_NV_NBAR) k = 0u;
    m->bkd[k] = (uint8_t)kind;
    m->brs[k] = *s;
    return k;
}

static void fire(lt_nmod_t *m, uint64_t *w, const lt_nrw_t *x, uint32_t dec)
{
    uint32_t msk, need;

    assert(m != NULL && w != NULL && x != NULL);
    assert(dec < 4u);

    msk  = m->pend | hazard(m, x);
    need = ((dec & NV_DW) != 0u ? 1u : 0u) + ((dec & NV_DR) != 0u ? 1u : 0u);
    m->pend = 0u;
    if (nfree(m, msk) < need) msk |= live(m);
    assert(nfree(m, msk) >= need);
    for (uint32_t k = 0; k < LT_NV_NBAR; k++)
        if ((msk & (1u << k)) != 0u) m->bkd[k] = 0u;

    if ((dec & NV_DR) != 0u) lt_nvrb(w, take(m, &x->rd, NV_BR));
    if ((dec & NV_DW) != 0u) lt_nvbar(w, take(m, &x->wr, NV_BW));
    if (msk != 0u) lt_nvwait(w, msk);
    lt_nvput(w, 14u, 12u, m->gate);
    put(m, w);
}

/* ---- Values ---- */

static const lt_bin_t *defn(const lt_blk_t *b, int32_t v)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = b->nins; i > 0u; i--) {
        const lt_bin_t *n = &b->ins[i - 1u];

        if (n->na == 0u) continue;
        if ((lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u) continue;
        if (n->a[0] == v) return n;
    }
    return NULL;
}

static uint32_t dwide(const lt_bin_t *n)
{
    assert(n != NULL);
    assert(n->na > 0u);

    return lt_itbits(lt_idty(n->op, n->ty)) == 64u ? 1u : 0u;
}

static uint32_t wide(const lt_blk_t *b, int32_t v)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];

        if (n->na == 0u || n->a[0] != v) continue;
        if ((lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u) continue;
        if (dwide(n) != 0u) return 1u;
    }
    return 0u;
}

static uint32_t reg(lt_nmod_t *m, int32_t v)
{
    assert(m != NULL);

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) { m->nerr++; return LT_NV_RZ; }
    return m->reg[v];
}

static uint32_t hreg(lt_nmod_t *m, const lt_blk_t *b, int32_t v)
{
    assert(m != NULL && b != NULL);

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) { m->nerr++; return LT_NV_RZ; }
    return wide(b, v) != 0u ? (uint32_t)m->reg[v] + 1u : LT_NV_RZ;
}

static void addv(lt_nmod_t *m, const lt_blk_t *b, lt_nrm_t *s, int32_t v)
{
    assert(m != NULL && b != NULL && s != NULL);

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) return;
    msr(s, m->reg[v], wide(b, v) + 1u);
}

static void rwof(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 lt_nrw_t *x)
{
    uint32_t fl = lt_ir_ops[n->op].flags;
    uint32_t k0 = ((fl & LT_IF_SINK) != 0u) ? 0u : 1u;
    uint32_t ke = n->na;

    assert(m != NULL && b != NULL && n != NULL && x != NULL);
    assert(n->na <= LT_MAX_LARG);

    memset(x, 0, sizeof *x);
    if ((fl & LT_IF_LABEL) != 0u && ke > 0u) ke--;
    if (k0 == 1u && n->na > 0u) addv(m, b, &x->wr, n->a[0]);
    for (uint32_t k = k0; k < ke; k++) addv(m, b, &x->rd, n->a[k]);
}

/* ---- Live ranges ---- */

static uint32_t vargs(const lt_bin_t *n)
{
    uint32_t ke = n->na;

    assert(n != NULL);
    assert(n->na <= LT_MAX_LARG);

    if ((lt_ir_ops[n->op].flags & LT_IF_LABEL) != 0u && ke > 0u) ke--;
    return ke;
}

static int isnew(const lt_blk_t *b, uint32_t i)
{
    assert(b != NULL);
    assert(b->nlbl <= LT_MAX_BLBL);

    if (i == 0u) return 1;
    if ((lt_ir_ops[b->ins[i - 1u].op].flags
         & (LT_IF_TERM | LT_IF_LABEL)) != 0u) return 1;
    for (uint32_t l = 0; l < b->nlbl; l++)
        if (b->lbl[l].at >= 0 && (uint32_t)b->lbl[l].at == i) return 1;
    return 0;
}

static void bedge(lt_nmod_t *m, const lt_blk_t *b, uint32_t i)
{
    const lt_bin_t *n = &b->ins[i];
    int32_t         lb;

    assert(m != NULL && b != NULL);
    assert(i < b->nins);

    if ((lt_ir_ops[n->op].flags & LT_IF_LABEL) == 0u || n->na == 0u) return;
    lb = n->a[n->na - 1u];
    if (lb < 0 || (uint32_t)lb >= b->nlbl) return;
    if (b->lbl[lb].at < 0 || (uint32_t)b->lbl[lb].at > i) return;
    if (m->lv.nlp >= LT_MAX_NVLP) { m->lv.lpof = 1u; return; }
    m->lv.lpt[m->lv.nlp] = (uint16_t)b->lbl[lb].at;
    m->lv.lpi[m->lv.nlp] = (uint16_t)i;
    m->lv.nlp++;
}

static int rdtoo(const lt_bin_t *n, int32_t v, uint32_t ke)
{
    assert(n != NULL);
    assert(ke <= LT_MAX_LARG);

    for (uint32_t k = 1; k < ke; k++)
        if (n->a[k] == v) return 1;
    return 0;
}

/* ---- A fragment names the first value of a run ---- */

static const lt_frag_t *fshp(const lt_bin_t *n)
{
    uint32_t s = LT_MSHP(n->imm);

    assert(n != NULL);

    return (n->op == (uint8_t)LT_IR_FRAG && s < lt_ir_fragn) ? &lt_ir_frag[s]
                                                             : NULL;
}

static uint32_t frun(const lt_frag_t *x, uint32_t k)
{
    assert(x != NULL);
    assert(k == 1u || k == 2u);

    if (k == 1u) return (uint32_t)x->na * lt_itbits(x->ta) / 32u;
    return (uint32_t)x->nb * lt_itbits(x->tb) / 32u;
}

/* A run past its first value is read by no op, so keep it live to the frag,
   the way the AMD host's lt_ara keeps a matmul run whole. */
static void fkeep(lt_nmod_t *m, uint32_t i, uint32_t cb, const lt_bin_t *n)
{
    const lt_frag_t *x = fshp(n);

    assert(m != NULL && n != NULL);

    if (x == NULL) return;
    for (uint32_t k = 1u; k <= 2u; k++) {
        uint32_t r = frun(x, k);

        for (uint32_t d = 1u; d < r; d++) {
            int32_t v = n->a[k] + (int32_t)d;

            if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) continue;
            if (m->lv.lo[v] == LT_NV_NOIX) {
                m->lv.lo[v] = (uint16_t)i;
                m->lv.bk[v] = (uint16_t)cb;
                m->lv.lc[v] = 0u;
            }
            m->lv.hi[v] = (uint16_t)i;
        }
    }
}

static void vscan(lt_nmod_t *m, const lt_blk_t *b)
{
    uint32_t cb = 0u;

    assert(m != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n  = &b->ins[i];
        uint32_t        k0 = ((lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u)
                             ? 0u : 1u;
        uint32_t        ke = vargs(n);

        if (isnew(b, i) != 0) cb++;
        bedge(m, b, i);
        for (uint32_t k = 0; k < ke; k++) {
            int32_t v = n->a[k];

            if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) continue;
            if (m->lv.lo[v] != LT_NV_NOIX) {
                if (m->lv.bk[v] != (uint16_t)cb) m->lv.lc[v] = 0u;
            } else {
                m->lv.lo[v] = (uint16_t)i;
                m->lv.bk[v] = (uint16_t)cb;
                m->lv.lc[v] = (k == 0u && k0 == 1u
                               && rdtoo(n, v, ke) == 0) ? 1u : 0u;
            }
            m->lv.hi[v] = (uint16_t)i;
        }
        fkeep(m, i, cb, n);
    }
}

static void merge(lt_nmod_t *m)
{
    assert(m != NULL);
    assert(m->lv.nlp <= LT_MAX_NVLP);

    for (uint32_t r = 0; r <= m->lv.nlp; r++) {
        uint32_t ch = 0u;

        for (uint32_t a = 0; a < m->lv.nlp; a++)
            for (uint32_t c = 0; c < m->lv.nlp; c++) {
                uint16_t t = m->lv.lpt[c], e = m->lv.lpi[c];

                if (a == c || m->lv.lpt[a] > e || m->lv.lpi[a] < t) continue;
                if (t < m->lv.lpt[a]) { m->lv.lpt[a] = t; ch = 1u; }
                if (e > m->lv.lpi[a]) { m->lv.lpi[a] = e; ch = 1u; }
            }
        if (ch == 0u) break;
    }
}

static void strch(lt_nmod_t *m, const lt_blk_t *b)
{
    assert(m != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    if (m->lv.lpof != 0u) {
        m->lv.lpt[0] = 0u;
        m->lv.lpi[0] = (uint16_t)(b->nins > 0u ? b->nins - 1u : 0u);
        m->lv.nlp    = 1u;
    } else {
        merge(m);
    }
    for (uint32_t v = 0; v < b->nval; v++) {
        /* A value mentioned only in the block that defines it is dead
           everywhere else, so no loop can lengthen it. */
        if (m->lv.lo[v] == LT_NV_NOIX || m->lv.lc[v] != 0u) continue;
        for (uint32_t a = 0; a < m->lv.nlp; a++) {
            if (m->lv.hi[v] < m->lv.lpt[a] || m->lv.lo[v] > m->lv.lpi[a])
                continue;
            if (m->lv.lpt[a] < m->lv.lo[v]) m->lv.lo[v] = m->lv.lpt[a];
            if (m->lv.lpi[a] > m->lv.hi[v]) m->lv.hi[v] = m->lv.lpi[a];
        }
    }
}

/* ---- Allocation ---- */

static uint32_t pick(const lt_nmod_t *m, uint32_t w, uint32_t lo)
{
    assert(m != NULL);
    assert(w == 1u || w == 2u);

    /* Stepping by the width from an even base keeps a pair even, which
       LDG.E.64 needs of both its address and its destination. */
    for (uint32_t r = m->rbas; r + w <= m->rtop; r += w) {
        /* >= and not >, so a destination cannot take the register of an
           operand dying here: a lowering may read it a few words on. */
        if (m->lv.ru[r] != LT_NV_NOIX && m->lv.ru[r] >= lo) continue;
        if (w == 2u && m->lv.ru[r + 1u] != LT_NV_NOIX
            && m->lv.ru[r + 1u] >= lo) continue;
        return r;
    }
    return m->rtop;
}

static void clean(lt_nmod_t *m)
{
    assert(m != NULL);
    assert(sizeof m->lv.lo == sizeof m->lv.hi);

    memset(&m->lv, 0, sizeof m->lv);
    memset(m->lv.lo, 0xFF, sizeof m->lv.lo);
    memset(m->lv.ru, 0xFF, sizeof m->lv.ru);
    memset(m->reg, 0xFF, sizeof m->reg);
}

static lt_res_t plan(lt_nmod_t *m, const lt_blk_t *b)
{
    uint32_t top = m->rbas;

    assert(m != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    clean(m);
    vscan(m, b);
    strch(m, b);

    for (uint32_t i = 0; i < b->nins; i++) {
        uint32_t ke = vargs(&b->ins[i]);

        for (uint32_t k = 0; k < ke; k++) {
            int32_t  v = b->ins[i].a[k];
            uint32_t w, r;

            if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) continue;
            if (m->lv.lo[v] == LT_NV_NOIX || m->reg[v] != LT_NV_RZ) continue;
            w = wide(b, v) + 1u;
            r = pick(m, w, m->lv.lo[v]);
            if (r >= m->rtop)
                return LT_WHY(LT_W_NOREG, LT_EFULL, NULL, 0u, top + w,
                              m->rtop);
            m->reg[v] = (uint8_t)r;
            m->lv.ru[r] = m->lv.hi[v];
            if (w == 2u) m->lv.ru[r + 1u] = m->lv.hi[v];
            if (r + w > top) top = r + w;
        }
    }
    m->nreg = top;
    if (m->pack != 0u) {
        m->wbas = (top + 1u) & ~1u;
        m->sbas = m->wbas + (m->w64 != 0u ? LT_NV_NW : 0u);
    }
    return LT_OK;
}

/* ---- Refusal ---- */

static void hole(lt_nmod_t *m, uint16_t code, const lt_bin_t *n)
{
    assert(m != NULL && n != NULL);

    lt_wput(code, LT_EHOLE, lt_irnm(n->op), n->line, n->op, n->ty);
    m->nerr++;
}

static int width(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n)
{
    assert(m != NULL && b != NULL && n != NULL);

    if (b->wave == 32u || b->wave == 64u) return 1;
    if (b->wave == 0u) {
        lt_wput(LT_W_NOWIDTH, LT_EBAD, lt_irnm(n->op), n->line, 0u, 32u);
        m->nbad++;
        return 0;
    }
    lt_wput(LT_W_BADWIDTH, LT_EHOLE, lt_irnm(n->op), n->line, b->wave, 32u);
    m->nerr++;
    return 0;
}

static int intw(uint32_t ty)
{
    uint32_t w = lt_itbits(ty);

    if (lt_itcls(ty) == LT_TC_NONE) return 0;
    return (w == 32u || w == 64u) ? 1 : 0;
}

static int bitw(uint32_t ty)
{
    return ty == (uint32_t)LT_IT_PRED ? 1 : intw(ty);
}

static int regw(uint32_t ty)
{
    if (lt_itcls(ty) == LT_TC_NONE) return 0;
    return lt_itbits(ty) <= 64u ? 1 : 0;
}

static int f32w(uint32_t ty)
{
    return (lt_itcls(ty) == LT_TC_FLOAT && lt_itbits(ty) == 32u) ? 1 : 0;
}

static int f64w(uint32_t ty)
{
    return (lt_itcls(ty) == LT_TC_FLOAT && lt_itbits(ty) == 64u) ? 1 : 0;
}

static uint32_t sgnof(uint32_t ty)
{
    return (lt_itcls(ty) == LT_TC_SINT) ? 1u : 0u;
}

/* ---- Constants and arguments ---- */

static void konst(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x)
{
    uint64_t w[2];
    uint32_t d = reg(m, n->a[0]);

    assert(m != NULL && b != NULL && n != NULL);

    lt_nvmovi(w, d, (uint32_t)((uint64_t)n->imm & 0xFFFFFFFFu));
    fire(m, w, x, 0u);
    if (dwide(n) == 0u) return;

    lt_nvmovi(w, d + 1u, (uint32_t)((uint64_t)n->imm >> 32));
    fire(m, w, x, 0u);
}

static void karg(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    const lt_bin_t *k = defn(b, n->a[1]);
    uint64_t        w[2];
    uint32_t        d = reg(m, n->a[0]);
    uint32_t        o;

    assert(m != NULL && b != NULL && n != NULL);

    if (k == NULL || k->op != (uint8_t)LT_IR_CONST || k->imm < 0
        || k->imm >= (int64_t)LT_MAX_NVPRM) {
        hole(m, LT_W_NOSLOT, n);
        return;
    }
    o = LT_NV_PBASE + (uint32_t)k->imm * 8u;

    lt_nvmovc(w, d, 0u, o);
    fire(m, w, x, 0u);
    if (dwide(n) == 0u) return;

    lt_nvmovc(w, d + 1u, 0u, o + 4u);
    fire(m, w, x, 0u);
}

/* ---- Special registers ---- */

static const uint8_t SRQ[LT_SR_COUNT] = {
    2u, 2u, 2u, 1u, 1u, 1u, 2u, 2u, 2u, 1u, 1u, 1u, 2u, 1u, 1u,
    [LT_SR_SMEM] = 1u
};

static const uint8_t SRO[LT_SR_COUNT] = {
    0x21u, 0x22u, 0x23u, 0x00u, 0x04u, 0x08u, 0x25u, 0x26u, 0x27u,
    0x0Cu, 0x10u, 0x14u, 0x00u, 0x20u, 0x28u,
    [LT_SR_SMEM] = 0x18u
};

static void ksreg(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x)
{
    uint64_t w[2];
    uint32_t r = (uint32_t)n->imm;

    assert(m != NULL && b != NULL && n != NULL);

    if (r >= (uint32_t)LT_SR_COUNT || SRQ[r] == 0u) {
        lt_wput(LT_W_NOSREG, LT_EHOLE, lt_srnm(r), n->line, r, 0u);
        m->nerr++;
        return;
    }
    if (r == (uint32_t)LT_SR_LANE && !width(m, b, n)) return;
    if (dwide(n) != 0u && r != (uint32_t)LT_SR_LMEM
        && r != (uint32_t)LT_SR_SMEM) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    if (r == (uint32_t)LT_SR_LANE && m->w64 != 0u) {
        lt_nvmov(w, reg(m, n->a[0]), scw(m, 6u));
        fire(m, w, x, 0u);
        return;
    }
    if (SRQ[r] == 1u) {
        lt_nvmovc(w, reg(m, n->a[0]), 0u, SRO[r]);
        fire(m, w, x, 0u);
        if (dwide(n) == 0u) return;
        lt_nvmovc(w, reg(m, n->a[0]) + 1u, 0u, SRO[r] + 4u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvs2r(w, reg(m, n->a[0]), SRO[r]);
    fire(m, w, x, NV_DW);
}

/* ---- Memory ---- */

static int folded(const lt_blk_t *b, int32_t v, uint32_t *o)
{
    const lt_bin_t *n = defn(b, v);

    assert(b != NULL && o != NULL);

    if (n == NULL || n->op != (uint8_t)LT_IR_CONST) return 0;
    if (n->imm < -0x800000 || n->imm > 0x7FFFFF) return 0;
    *o = (uint32_t)(n->imm & 0xFFFFFF);
    return 1;
}

static uint32_t mty(uint32_t ty)
{
    uint32_t w = lt_itbits(ty);
    uint32_t s = (lt_itcls(ty) == LT_TC_SINT) ? 1u : 0u;

    if (w == 8u)  return s;
    if (w == 16u) return 2u + s;
    if (w == 32u) return 4u;
    if (w == 64u) return 5u;
    return 8u;
}

static uint32_t space(uint32_t op)
{
    if (op == (uint32_t)LT_IR_SLOAD || op == (uint32_t)LT_IR_SSTORE) return 1u;
    if (op == (uint32_t)LT_IR_LLOAD || op == (uint32_t)LT_IR_LSTORE) return 2u;
    return 0u;
}

static int isst(uint32_t op)
{
    return (op == (uint32_t)LT_IR_STORE || op == (uint32_t)LT_IR_SSTORE
            || op == (uint32_t)LT_IR_LSTORE
            || op == (uint32_t)LT_IR_GSTORE) ? 1 : 0;
}

static int isgen(uint32_t op)
{
    return (op == (uint32_t)LT_IR_GLOAD || op == (uint32_t)LT_IR_GSTORE) ? 1 : 0;
}

static int mbord(const lt_bin_t *n)
{
    uint32_t o = LT_MORD(n->imm);

    assert(n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT);

    return o != (uint32_t)LT_MO_WEAK && o != (uint32_t)LT_MO_RELAXED;
}

static int mbscp(lt_nmod_t *m, const lt_bin_t *n, uint32_t *out)
{
    uint32_t s = LT_MSCP(n->imm);

    switch ((lt_iscp_t)s) {
    case LT_MS_LANE:
    case LT_MS_WAVE:
    case LT_MS_GROUP:   *out = 0u; return 1;   /* per nak sm70_encode.rs:4075 */
    case LT_MS_CLUSTER:
    case LT_MS_AGENT:   *out = 2u; return 1;   /* per nak sm70_encode.rs:4077 */
    case LT_MS_SYSTEM:  *out = 3u; return 1;   /* per nak sm70_encode.rs:4078 */
    case LT_MS_COUNT:
    default:            break;
    }
    lt_wput(LT_W_NOSCOPE, LT_EHOLE, lt_msnm(s), n->line, n->op, s);
    m->nerr++;
    return 0;
}

/* per nak from_nir.rs OpMemBar */

static void mbrz(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x, int pre)
{
    uint32_t o = LT_MORD(n->imm), sc = 0u;
    uint8_t  g;
    uint64_t w[2];

    assert(m != NULL && n != NULL);
    assert(x != NULL);

    if (!mbord(n)) return;
    if (pre != 0 && o == (uint32_t)LT_MO_ACQUIRE) return;
    if (pre == 0 && o == (uint32_t)LT_MO_RELEASE) return;
    if (!mbscp(m, n, &sc)) return;
    g = m->gate;
    m->gate = (uint8_t)LT_NV_PT;
    lt_nvmbr(w, sc);
    drain(m);
    fire(m, w, x, 0u);
    m->gate = g;
}

static int macc(lt_nmod_t *m, const lt_bin_t *n, int rmw, uint32_t *out)
{
    uint32_t o = LT_MORD(n->imm), p = LT_MSCP(n->imm);
    int      seen = 0;

    assert(m != NULL && n != NULL);
    assert(out != NULL);

    if (mbord(n)) o = (uint32_t)LT_MO_RELAXED;
    if (rmw != 0 && o == (uint32_t)LT_MO_WEAK) {
        o = lt_nv_adfo;
        p = lt_nv_adfs;
    }
    for (uint32_t k = 0; k < lt_nv_accn; k++) {
        if (lt_nv_acc[k].ord != (uint8_t)o) continue;
        seen = 1;
        if (lt_nv_acc[k].scp != LT_NV_ANYSCP
            && lt_nv_acc[k].scp != (uint8_t)p) continue;
        *out = lt_nv_acc[k].val;
        return 1;
    }
    if (seen != 0)
        lt_wput(LT_W_NOSCOPE, LT_EHOLE, lt_msnm(p), n->line, n->op, p);
    else
        lt_wput(LT_W_NOORD, LT_EHOLE, lt_monm(o), n->line, n->op, o);
    m->nerr++;
    return 0;
}

static void mkadr(lt_nmod_t *m, const lt_blk_t *b, const lt_nrw_t *x,
                  int32_t ba, int32_t ov, uint32_t sp)
{
    uint64_t w[2];

    assert(m != NULL && b != NULL && x != NULL);
    assert(sp < 3u);

    if (sp != 0u) {
        lt_nvadd(w, sct(m, 0u), reg(m, ba), reg(m, ov), 0u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvadc(w, sct(m, 0u), reg(m, ba), reg(m, ov), 0u);
    fire(m, w, x, 0u);
    lt_nvadx(w, sct(m, 1u), hreg(m, b, ba), hreg(m, b, ov), 0u);
    fire(m, w, x, 0u);
}

static void scrat(lt_nmod_t *m, lt_nrw_t *y, uint32_t n)
{
    assert(y != NULL);
    assert(n == 1u || n == 2u);

    msr(&y->rd, sct(m, 0u), n);
    msr(&y->wr, sct(m, 0u), n);
}

static void mem(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                const lt_nrw_t *x)
{
    uint32_t sp = space(n->op);
    int      st = isst(n->op);
    int      gn = isgen(n->op);
    int32_t  ba = st ? n->a[0] : n->a[1];
    int32_t  ov = st ? n->a[1] : n->a[2];
    int32_t  dv = st ? n->a[2] : n->a[0];
    lt_nrw_t y  = *x;
    uint64_t w[2];
    uint32_t ra, o = 0u, t = mty(n->ty), md = 0u;

    assert(m != NULL && b != NULL && n != NULL);

    if (t > 5u || (t == 5u && wide(b, dv) == 0u)
        || (sp == 0u && wide(b, ba) == 0u)) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    if (sp == 0u && macc(m, n, 0, &md) == 0) return;
    mbrz(m, n, x, 1);
    ra = reg(m, ba);
    if (folded(b, ov, &o) == 0) {
        scrat(m, &y, sp == 0u ? 2u : 1u);
        mkadr(m, b, &y, ba, ov, sp);
        ra = sct(m, 0u);
        o  = 0u;
    }
    if (sp == 1u) {
        if (st) lt_nvsts(w, ra, reg(m, dv), o, t);
        else    lt_nvlds(w, reg(m, dv), ra, o, t);
    } else if (sp == 2u) {
        if (st) lt_nvstl(w, ra, reg(m, dv), o, t);
        else    lt_nvldl(w, reg(m, dv), ra, o, t);
    } else if (st) {
        /* nv alone skips the resolve, the address is already an NVIDIA generic address */
        if (gn) lt_ngst(w, ra, reg(m, dv), o, t, md);
        else    lt_nvstg(w, ra, reg(m, dv), o, t, md);
    } else {
        /* nv alone skips the resolve, the address is already an NVIDIA generic address */
        if (gn) lt_ngld(w, reg(m, dv), ra, o, t, md);
        else    lt_nvldg(w, reg(m, dv), ra, o, t, md);
    }
    fire(m, w, &y, st ? NV_DR : (NV_DW | NV_DR));
    mbrz(m, n, x, 0);
}

/* ---- Moves ---- */

static void kmov(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    uint64_t w[2];
    uint32_t d = reg(m, n->a[0]);

    assert(m != NULL && b != NULL && n != NULL);

    if (regw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }

    lt_nvmov(w, d, reg(m, n->a[1]));
    fire(m, w, x, 0u);
    if (dwide(n) == 0u) return;

    lt_nvmov(w, d + 1u, hreg(m, b, n->a[1]));
    fire(m, w, x, 0u);
}

/* ---- Integer arithmetic ---- */

static void dsub(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    int      neg = (n->op == (uint8_t)LT_IR_INEG);
    int32_t  rv  = neg ? n->a[1] : n->a[2];
    uint32_t al  = neg ? LT_NV_RZ : reg(m, n->a[1]);
    uint32_t ah  = neg ? LT_NV_RZ : hreg(m, b, n->a[1]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);
    assert(x != NULL);

    lt_nvadd(w, sct(m, 1u), LT_NV_RZ, reg(m, rv), 1u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, reg(m, rv), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 2u), hreg(m, b, rv), LT_NV_RZ, LT_NV_RZ, 0x0Fu);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 3u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvadd(w, sct(m, 2u), sct(m, 2u), sct(m, 3u), 0u);
    fire(m, w, x, 0u);
    lt_nvadc(w, reg(m, n->a[0]), al, sct(m, 1u), 0u);
    fire(m, w, x, 0u);
    lt_nvadx(w, reg(m, n->a[0]) + 1u, ah, sct(m, 2u), 0u);
    fire(m, w, x, 0u);
}

static void arith(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x)
{
    int      sub = (n->op == (uint8_t)LT_IR_ISUB);
    int      neg = (n->op == (uint8_t)LT_IR_INEG);
    uint32_t d   = reg(m, n->a[0]);
    uint32_t s0  = neg ? LT_NV_RZ : reg(m, n->a[1]);
    uint32_t s1  = neg ? reg(m, n->a[1]) : reg(m, n->a[2]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (intw(n->ty) == 0) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    if (dwide(n) == 0u) {
        lt_nvadd(w, d, s0, s1, (sub || neg) ? 1u : 0u);
        fire(m, w, x, 0u);
        return;
    }
    if (sub || neg) { dsub(m, b, n, x); return; }

    lt_nvadc(w, d, s0, s1, 0u);
    fire(m, w, x, 0u);
    lt_nvadx(w, d + 1u, hreg(m, b, n->a[1]), hreg(m, b, n->a[2]), 0u);
    fire(m, w, x, 0u);
}

static void mul64(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x)
{
    uint32_t d  = reg(m, n->a[0]);
    uint32_t a0 = reg(m, n->a[1]);
    uint32_t a1 = hreg(m, b, n->a[1]);
    uint32_t b0 = reg(m, n->a[2]);
    uint32_t b1 = hreg(m, b, n->a[2]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    lt_nvmad(w, d, a0, b0, LT_NV_RZ, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvmad(w, d + 1u, a0, b0, LT_NV_RZ, 1u, 0u);
    fire(m, w, x, 0u);
    lt_nvmad(w, d + 1u, a0, b1, d + 1u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvmad(w, d + 1u, a1, b0, d + 1u, 0u, 0u);
    fire(m, w, x, 0u);
}

static void mul(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                const lt_nrw_t *x)
{
    uint32_t hi = (n->op == (uint8_t)LT_IR_IMULH) ? 1u : 0u;
    uint32_t sg = sgnof(n->ty);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (intw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }
    if (dwide(n) != 0u) {
        if (hi != 0u) { hole(m, LT_W_NOTYPE, n); return; }
        mul64(m, b, n, x);
        return;
    }
    lt_nvmad(w, reg(m, n->a[0]), reg(m, n->a[1]), reg(m, n->a[2]), LT_NV_RZ,
             hi, sg);
    fire(m, w, x, 0u);
}

static void sall(lt_nmod_t *m, lt_nrw_t *y);
static void bperm(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x);
static void mufu32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s,
                   uint32_t op);
static void fdiv64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t a,
                   uint32_t b, int one);
static void fsqrt64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s);
static void flog64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s);
static void q64div(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                   const lt_nrw_t *x);

/* ---- Bitwise ---- */

static uint32_t lutof(uint32_t op)
{
    if (op == (uint32_t)LT_IR_BAND) return 0xC0u;
    if (op == (uint32_t)LT_IR_BOR)  return 0xFCu;
    if (op == (uint32_t)LT_IR_BXOR) return 0x3Cu;
    return 0x0Fu;
}

static void bits(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    int      un = (n->op == (uint8_t)LT_IR_BNOT);
    uint32_t l  = lutof(n->op);
    uint32_t d  = reg(m, n->a[0]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (n->op == (uint8_t)LT_IR_BPERM) { bperm(m, b, n, x); return; }
    if (bitw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }
    if (un && n->ty == (uint8_t)LT_IT_PRED) {
        lt_nvlpi(w, d, reg(m, n->a[1]), 1u, 0x3Cu);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvlop(w, d, reg(m, n->a[1]), un ? LT_NV_RZ : reg(m, n->a[2]),
             LT_NV_RZ, l);
    fire(m, w, x, 0u);
    if (dwide(n) == 0u) return;

    lt_nvlop(w, d + 1u, hreg(m, b, n->a[1]),
             un ? LT_NV_RZ : hreg(m, b, n->a[2]), LT_NV_RZ, l);
    fire(m, w, x, 0u);
}

static void shift(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x)
{
    uint32_t rt = (n->op == (uint8_t)LT_IR_BSHL) ? 0u : 1u;
    uint32_t sg = (n->op == (uint8_t)LT_IR_BSAR) ? 1u : 0u;
    uint32_t d  = reg(m, n->a[0]);
    uint32_t lo = reg(m, n->a[1]);
    uint32_t sh = reg(m, n->a[2]);
    uint32_t hi = hreg(m, b, n->a[1]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (intw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }
    if (dwide(n) == 0u) {
        if (rt != 0u) lt_nvshf(w, d, LT_NV_RZ, sh, lo, 3u - sg, 1u, 1u);
        else          lt_nvshf(w, d, lo, sh, LT_NV_RZ, 3u, 0u, 0u);
        fire(m, w, x, 0u);
        return;
    }
    if (rt != 0u) lt_nvshf(w, d, lo, sh, hi, 1u - sg, 1u, 0u);
    else          lt_nvshf(w, d, lo, sh, LT_NV_RZ, 1u, 0u, 0u);
    fire(m, w, x, 0u);

    if (rt != 0u) lt_nvshf(w, d + 1u, LT_NV_RZ, sh, hi, 1u - sg, 1u, 1u);
    else          lt_nvshf(w, d + 1u, lo, sh, hi, 1u, 0u, 1u);
    fire(m, w, x, 0u);
}

static void clz32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvflo(w, d, s);
    fire(m, w, x, NV_DW);
    lt_nvadi(w, d, d, 31u, 1u);
    fire(m, w, x, 0u);
}

static void wbits(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x)
{
    uint32_t d  = reg(m, n->a[0]);
    uint32_t lo = reg(m, n->a[1]);
    uint32_t hi = hreg(m, b, n->a[1]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (n->op == (uint8_t)LT_IR_BBREV) {
        lt_nvbrv(w, sct(m, 0u), hi);
        fire(m, w, x, NV_DW);
        lt_nvbrv(w, d + 1u, lo);
        fire(m, w, x, NV_DW);
        lt_nvmov(w, d, sct(m, 0u));
        fire(m, w, x, 0u);
        return;
    }
    if (n->op == (uint8_t)LT_IR_BPOPC) {
        lt_nvpop(w, sct(m, 0u), lo);
        fire(m, w, x, NV_DW);
        lt_nvpop(w, sct(m, 1u), hi);
        fire(m, w, x, NV_DW);
        lt_nvadd(w, d, sct(m, 0u), sct(m, 1u), 0u);
        fire(m, w, x, 0u);
    } else {
        clz32(m, x, sct(m, 0u), hi);
        clz32(m, x, sct(m, 1u), lo);
        lt_nvadi(w, sct(m, 1u), sct(m, 1u), 32u, 0u);
        fire(m, w, x, 0u);
        lt_nvstp(w, LT_NV_P0, hi, LT_NV_RZ, 5u, 0u);
        fire(m, w, x, 0u);
        lt_nvsel(w, d, sct(m, 0u), sct(m, 1u), LT_NV_P0, 0u);
        fire(m, w, x, 0u);
    }
    lt_nvmov(w, d + 1u, LT_NV_RZ);
    fire(m, w, x, 0u);
}

static void bitun(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x)
{
    uint32_t d = reg(m, n->a[0]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (intw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }
    if (wide(b, n->a[1]) != 0u) { wbits(m, b, n, x); return; }

    switch (n->op) {
    case LT_IR_BPOPC:
        lt_nvpop(w, d, reg(m, n->a[1]));
        fire(m, w, x, NV_DW);
        return;
    case LT_IR_BBREV:
        lt_nvbrv(w, d, reg(m, n->a[1]));
        fire(m, w, x, NV_DW);
        return;
    default:
        clz32(m, x, d, reg(m, n->a[1]));
        return;
    }
}

/* ---- Float ---- */

static void qn32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvftp(w, LT_NV_P0, d, d, 8u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, d, 0x7FC00000u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static void qn64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvdtp(w, LT_NV_P0, d, d, 8u);
    fire(m, w, x, NV_DW);
    lt_nvsei(w, d, d, 0u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d + 1u, d + 1u, 0x7FF80000u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static uint32_t srm(int64_t rm)
{
    static const uint32_t R[LT_RM_COUNT] = { 0u, 1u, 2u, 3u };

    assert(rm >= 0 && rm < (int64_t)LT_RM_COUNT);

    return R[rm];
}

static int rndop(uint32_t op)
{
    return op == (uint32_t)LT_IR_FADD || op == (uint32_t)LT_IR_FSUB
        || op == (uint32_t)LT_IR_FMUL || op == (uint32_t)LT_IR_FMA
        || op == (uint32_t)LT_IR_CVT;
}

static void flt(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                const lt_nrw_t *x)
{
    uint32_t d = reg(m, n->a[0]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    switch (n->op) {
    case LT_IR_FADD:
    case LT_IR_FSUB:
        lt_nvfad(w, d, reg(m, n->a[1]), reg(m, n->a[2]),
                 n->op == (uint8_t)LT_IR_FSUB ? 1u : 0u);
        break;
    case LT_IR_FMUL: lt_nvfmu(w, d, reg(m, n->a[1]), reg(m, n->a[2])); break;
    case LT_IR_FMA:
        lt_nvffm(w, d, reg(m, n->a[1]), reg(m, n->a[2]), reg(m, n->a[3]));
        break;
    case LT_IR_FNEG:
        lt_nvlpi(w, d, reg(m, n->a[1]), 0x80000000u, 0x3Cu);
        break;
    default: lt_nvlpi(w, d, reg(m, n->a[1]), 0x7FFFFFFFu, 0xC0u); break;
    }
    if (rndop(n->op)) lt_nvsrm(w, srm(n->imm));
    fire(m, w, x, 0u);
    if (rndop(n->op)) qn32(m, x, d);
}

static void dbl(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                const lt_nrw_t *x)
{
    uint32_t d  = reg(m, n->a[0]);
    uint32_t s1 = reg(m, n->a[1]);
    uint32_t h1 = hreg(m, b, n->a[1]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (n->op == (uint8_t)LT_IR_FNEG || n->op == (uint8_t)LT_IR_FABS) {
        lt_nvmov(w, d, s1);
        fire(m, w, x, 0u);
        if (n->op == (uint8_t)LT_IR_FNEG)
            lt_nvlpi(w, d + 1u, h1, 0x80000000u, 0x3Cu);
        else
            lt_nvlpi(w, d + 1u, h1, 0x7FFFFFFFu, 0xC0u);
        fire(m, w, x, 0u);
        return;
    }
    switch (n->op) {
    case LT_IR_FADD:
    case LT_IR_FSUB:
        lt_nvdad(w, d, s1, reg(m, n->a[2]),
                 n->op == (uint8_t)LT_IR_FSUB ? 1u : 0u);
        break;
    case LT_IR_FMUL: lt_nvdmu(w, d, s1, reg(m, n->a[2])); break;
    default:
        lt_nvdfm(w, d, s1, reg(m, n->a[2]), reg(m, n->a[3]), 0u);
        break;
    }
    if (rndop(n->op)) lt_nvsrm(w, srm(n->imm));
    fire(m, w, x, NV_DW);
    qn64(m, x, d);
}

static void fftz(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x)
{
    uint32_t d = reg(m, n->a[0]);
    uint32_t s = reg(m, n->a[1]);
    uint64_t w[2];

    assert(m != NULL && n != NULL);

    lt_nvlpi(w, sct(m, 0u), s, 0x7F800000u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), s, 0x80000000u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, s, sct(m, 1u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static uint32_t mufop(uint32_t op)
{
    if (op == (uint32_t)LT_IR_FCOS)  return 0u;
    if (op == (uint32_t)LT_IR_FSIN)  return 1u;
    if (op == (uint32_t)LT_IR_FEXP2) return 2u;
    if (op == (uint32_t)LT_IR_FLOG2) return 3u;
    if (op == (uint32_t)LT_IR_FRCP)  return 4u;
    if (op == (uint32_t)LT_IR_FTANH) return 9u;
    return 8u;
}

static uint32_t rndof(uint32_t op)
{
    if (op == (uint32_t)LT_IR_FFLOOR) return 1u;
    if (op == (uint32_t)LT_IR_FCEIL)  return 2u;
    if (op == (uint32_t)LT_IR_FTRUNC) return 3u;
    return 0u;
}

static void mufu(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    uint32_t d = reg(m, n->a[0]);
    uint32_t s = reg(m, n->a[1]);
    lt_nrw_t y = *x;

    assert(m != NULL && b != NULL && n != NULL);

    if (f64w(n->ty) != 0 && dwide(n) != 0u) {
        sall(m, &y);
        if (n->op == (uint8_t)LT_IR_FSQRT)      fsqrt64(m, &y, d, s);
        else if (n->op == (uint8_t)LT_IR_FRCP)  fdiv64(m, &y, d, LT_NV_RZ, s, 1);
        else if (n->op == (uint8_t)LT_IR_FLOG2) flog64(m, &y, d, s);
        else                                     hole(m, LT_W_NOTYPE, n);
        return;
    }
    if (f32w(n->ty) == 0 || dwide(n) != 0u) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    sall(m, &y);
    mufu32(m, &y, d, s, n->op);
}

static void frnd(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (f32w(n->ty) == 0 || dwide(n) != 0u) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    lt_nvfrn(w, reg(m, n->a[0]), reg(m, n->a[1]), rndof(n->op));
    fire(m, w, x, NV_DW);
    qn32(m, x, reg(m, n->a[0]));
}

/* ---- Half precision ---- */

static int half(uint32_t ty)
{
    if (lt_itcls(ty) != LT_TC_FLOAT || lt_itbits(ty) != 16u) return 0;
    return (ty == (uint32_t)LT_IT_BF16) ? 2 : 1;
}

static void sall(lt_nmod_t *m, lt_nrw_t *y)
{
    assert(m != NULL && y != NULL);
    assert(m->sbas + LT_NV_NSCR <= LT_MAX_NVREG);

    for (uint32_t r = 0; r < LT_NV_NSCR; r++) msr(&y->rd, m->sbas + r, 1u);
    for (uint32_t r = 0; r < LT_NV_NSCR; r++) msr(&y->wr, m->sbas + r, 1u);
}

static void hwide(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s,
                  int k)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(k == 1 || k == 2);

    if (k == 2) {
        lt_nvshi(w, d, s, 16u, LT_NV_RZ, 3u, 0u, 0u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvf2f(w, d, s, 2u, 1u, 0u);
    fire(m, w, x, NV_DW);
}

static void hnarr(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s,
                  int k, uint32_t rnd)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(k == 1 || k == 2);

    if (k == 1) {
        lt_nvf2f(w, d, s, 1u, 2u, rnd);
        fire(m, w, x, NV_DW);
        lt_nvlpi(w, d, d, 0xFFFFu, 0xC0u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvftp(w, LT_NV_P0, s, s, 8u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 3u), LT_NV_RZ, 16u, s, 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 3u), sct(m, 3u), 1u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvadi(w, sct(m, 2u), s, 0x7FFFu, 0u);
    fire(m, w, x, 0u);
    lt_nvadd(w, sct(m, 2u), sct(m, 2u), sct(m, 3u), 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 2u), sct(m, 2u), 0x7FC00000u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvshi(w, d, LT_NV_RZ, 16u, sct(m, 2u), 3u, 1u, 1u);
    fire(m, w, x, 0u);
}

static void hqnan(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, int k)
{
    uint32_t hi = (k == 2) ? 0x7F80u : 0x7C00u;
    uint32_t qn = (k == 2) ? 0x7FC0u : 0x7E00u;
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(k == 1 || k == 2);

    lt_nvlpi(w, sct(m, 3u), d, 0x7FFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 3u), hi, 4u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, d, qn, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static void hbit(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x, int k)
{
    uint32_t d  = reg(m, n->a[0]);
    uint32_t s  = reg(m, n->a[1]);
    uint32_t mn = (k == 2) ? 0x0080u : 0x0400u;
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);
    assert(k == 1 || k == 2);

    if (n->op == (uint8_t)LT_IR_FNEG) {
        lt_nvlpi(w, d, s, 0x8000u, 0x3Cu);
        fire(m, w, x, 0u);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FABS) {
        lt_nvlpi(w, d, s, 0x7FFFu, 0xC0u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvlpi(w, sct(m, 3u), s, 0x7FFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 3u), mn, 1u, 0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 2u), s, 0x8000u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, sct(m, 2u), s, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static void hfma(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x)
{
    uint32_t d = reg(m, n->a[0]);
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);

    lt_nvhfm(w, d, reg(m, n->a[1]), reg(m, n->a[2]), reg(m, n->a[3]));
    fire(m, w, x, 0u);
    lt_nvlpi(w, d, d, 0xFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    hqnan(m, x, d, 1);
}

/* ---- Division ---- */

static void dcon(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t hi)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmovi(w, d, 0u);
    fire(m, w, x, 0u);
    lt_nvmovi(w, d + 1u, hi);
    fire(m, w, x, 0u);
}

static void dnewt(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    dcon(m, x, scd(m, 2u), 0x3FE80000u);
    dcon(m, x, scd(m, 4u), 0x3FF00000u);
    for (uint32_t k = 0; k < 6u; k++) {
        lt_nvdfm(w, scd(m, 3u), scd(m, 1u), scd(m, 2u), scd(m, 4u), 1u);
        fire(m, w, x, NV_DW);
        lt_nvdfm(w, scd(m, 2u), scd(m, 2u), scd(m, 3u), scd(m, 2u), 0u);
        fire(m, w, x, NV_DW);
    }
}

static void dquo(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvshi(w, sct(m, 0u), LT_NV_RZ, 20u, scd(m, 1u) + 1u, 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 0u), sct(m, 0u), 0x7FFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, scd(m, 1u) + 1u, scd(m, 1u) + 1u, 0x000FFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, scd(m, 1u) + 1u, scd(m, 1u) + 1u, 0x3FF00000u, 0xFCu);
    fire(m, w, x, 0u);
    dnewt(m, x);
    lt_nvdmu(w, scd(m, 0u), scd(m, 0u), scd(m, 2u));
    fire(m, w, x, NV_DW);
    lt_nvadi(w, sct(m, 0u), sct(m, 0u), 2046u, 1u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 0u), sct(m, 0u), 20u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvmovi(w, scd(m, 3u), 0u);
    fire(m, w, x, 0u);
    lt_nvmov(w, scd(m, 3u) + 1u, sct(m, 0u));
    fire(m, w, x, 0u);
    lt_nvdmu(w, scd(m, 0u), scd(m, 0u), scd(m, 3u));
    fire(m, w, x, NV_DW);
}

static void fdivs(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t aa,
                  uint32_t bb)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvlpi(w, sct(m, 2u), aa, 0x7FFFFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 3u), bb, 0x7FFFFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 3u), 0x7F800000u, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 0u), aa, bb, LT_NV_RZ, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 0u), sct(m, 0u), 0x80000000u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, sct(m, 0u), d, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P1, sct(m, 2u), sct(m, 3u), 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvstc(w, LT_NV_P0, sct(m, 2u), LT_NV_RZ, 2u, LT_NV_P1, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, d, 0x7FC00000u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvmovi(w, sct(m, 0u), 0x7F800000u);
    fire(m, w, x, 0u);
    lt_nvstc(w, LT_NV_P0, sct(m, 2u), sct(m, 0u), 2u, LT_NV_P1, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, d, 0x7FC00000u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvftp(w, LT_NV_P0, aa, bb, 8u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, d, 0x7FC00000u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static void fdiv32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t a,
                   uint32_t b)
{
    uint32_t aa = scd(m, 5u), bb = scd(m, 5u) + 1u;
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmov(w, aa, a);
    fire(m, w, x, 0u);
    lt_nvmov(w, bb, b);
    fire(m, w, x, 0u);
    lt_nvf2f(w, scd(m, 0u), aa, 3u, 2u, 0u);
    fire(m, w, x, NV_DW);
    lt_nvf2f(w, scd(m, 1u), bb, 3u, 2u, 0u);
    fire(m, w, x, NV_DW);
    dquo(m, x);
    lt_nvlpi(w, sct(m, 1u), bb, 0x80000000u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, scd(m, 0u) + 1u, scd(m, 0u) + 1u, sct(m, 1u), LT_NV_RZ, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvf2f(w, sct(m, 1u), scd(m, 0u), 2u, 3u, 0u);
    fire(m, w, x, NV_DW);
    fdivs(m, x, sct(m, 1u), aa, bb);
    lt_nvmov(w, d, sct(m, 1u));
    fire(m, w, x, 0u);
}

static void udivc(lt_nmod_t *m, const lt_nrw_t *x, uint32_t xr, uint32_t yr)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmad(w, sct(m, 2u), sct(m, 1u), yr, LT_NV_RZ, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvmad(w, sct(m, 3u), sct(m, 1u), yr, LT_NV_RZ, 1u, 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P1, sct(m, 2u), xr, 4u, 0u);
    fire(m, w, x, 0u);
    lt_nvstx(w, LT_NV_P0, sct(m, 3u), LT_NV_RZ, 4u, 0u, LT_NV_P1);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 0u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvadd(w, sct(m, 1u), sct(m, 1u), sct(m, 0u), 1u);
    fire(m, w, x, 0u);
    lt_nvmad(w, sct(m, 2u), sct(m, 1u), yr, LT_NV_RZ, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvadd(w, sct(m, 2u), xr, sct(m, 2u), 1u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 2u), yr, 6u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 0u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvadd(w, sct(m, 1u), sct(m, 1u), sct(m, 0u), 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 0u), yr, LT_NV_RZ, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvadd(w, sct(m, 2u), sct(m, 2u), sct(m, 0u), 1u);
    fire(m, w, x, 0u);
}

static void udiv32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t xr, uint32_t yr)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvi2f(w, scd(m, 0u), xr, 0u, 3u, 2u);
    fire(m, w, x, NV_DW);
    lt_nvi2f(w, scd(m, 1u), yr, 0u, 3u, 2u);
    fire(m, w, x, NV_DW);
    dquo(m, x);
    lt_nvf2i(w, sct(m, 1u), scd(m, 0u), 0u, 2u, 3u);
    fire(m, w, x, NV_DW);
    udivc(m, x, xr, yr);
}

static void sgnfix(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t r,
                   uint32_t sx, uint32_t sy)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvshi(w, sct(m, 0u), LT_NV_RZ, 31u, sx, 2u, 1u, 1u);
    fire(m, w, x, 0u);
    if (sy != LT_NV_RZ) {
        lt_nvshi(w, scd(m, 0u), LT_NV_RZ, 31u, sy, 2u, 1u, 1u);
        fire(m, w, x, 0u);
        lt_nvlop(w, sct(m, 0u), sct(m, 0u), scd(m, 0u), LT_NV_RZ, 0x3Cu);
        fire(m, w, x, 0u);
    }
    lt_nvlop(w, d, r, sct(m, 0u), LT_NV_RZ, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvadd(w, d, d, sct(m, 0u), 1u);
    fire(m, w, x, 0u);
}

static void divmod(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                   const lt_nrw_t *x)
{
    int      sg  = (lt_itcls(n->ty) == LT_TC_SINT);
    int      rem = (n->op == (uint8_t)LT_IR_IREM);
    uint32_t xr  = scd(m, 5u), yr = scd(m, 5u) + 1u;
    uint32_t d, sx, sy;
    lt_nrw_t y = *x;
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (intw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }
    sall(m, &y);
    if (dwide(n) != 0u) { q64div(m, b, n, &y); return; }
    d  = reg(m, n->a[0]);
    sx = reg(m, n->a[1]);
    sy = reg(m, n->a[2]);
    if (sg != 0) {
        sgnfix(m, &y, xr, sx, sx, LT_NV_RZ);
        sgnfix(m, &y, yr, sy, sy, LT_NV_RZ);
    } else {
        lt_nvmov(w, xr, sx);
        fire(m, w, &y, 0u);
        lt_nvmov(w, yr, sy);
        fire(m, w, &y, 0u);
    }
    udiv32(m, &y, xr, yr);
    lt_nvmov(w, sct(m, 3u), rem ? sct(m, 2u) : sct(m, 1u));
    fire(m, w, &y, 0u);
    if (sg != 0)
        sgnfix(m, &y, sct(m, 3u), sct(m, 3u), sx, rem ? LT_NV_RZ : sy);
    lt_nvstp(w, LT_NV_P0, sy, LT_NV_RZ, 2u, 0u);
    fire(m, w, &y, 0u);
    lt_nvsei(w, d, sct(m, 3u), 0u, LT_NV_P0, 1u);
    fire(m, w, &y, 0u);
}

/* ---- Scale and split ---- */

static void fldex(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s,
                  uint32_t e)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvsti(w, LT_NV_P0, e, 400u, 4u, 1u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 0u), e, 400u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 0u), 0xFFFFFE70u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 0u), sct(m, 0u), 0xFFFFFE70u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvadi(w, sct(m, 0u), sct(m, 0u), 1023u, 0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 0u), sct(m, 0u), 20u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvmovi(w, scd(m, 1u), 0u);
    fire(m, w, x, 0u);
    lt_nvmov(w, scd(m, 1u) + 1u, sct(m, 0u));
    fire(m, w, x, 0u);
    lt_nvf2f(w, scd(m, 0u), s, 3u, 2u, 0u);
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 0u), scd(m, 0u), scd(m, 1u));
    fire(m, w, x, NV_DW);
    lt_nvf2f(w, d, scd(m, 0u), 2u, 3u, 0u);
    fire(m, w, x, NV_DW);
    lt_nvftp(w, LT_NV_P0, d, d, 8u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, d, 0x7FC00000u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static void fsplit(lt_nmod_t *m, const lt_nrw_t *x, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvshi(w, sct(m, 0u), LT_NV_RZ, 23u, s, 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 0u), sct(m, 0u), 0xFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), s, 0x7FFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    clz32(m, x, scd(m, 1u), sct(m, 1u));
}

static void ffrxm(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    fsplit(m, x, s);
    lt_nvlpi(w, sct(m, 2u), s, 0x80000000u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 3u), s, 0x807FFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 3u), sct(m, 3u), 0x3F000000u, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvadi(w, scd(m, 1u), scd(m, 1u), 0xFFFFFFF8u, 0u);
    fire(m, w, x, 0u);
    lt_nvshf(w, scd(m, 0u), sct(m, 1u), scd(m, 1u), LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, scd(m, 0u), scd(m, 0u), 0x7FFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, scd(m, 0u), scd(m, 0u), sct(m, 2u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvlpi(w, scd(m, 0u), scd(m, 0u), 0x3F000000u, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, scd(m, 0u), sct(m, 3u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P1, sct(m, 1u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvstc(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 2u, LT_NV_P1, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, s, d, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P1, sct(m, 1u), 0u, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, scd(m, 1u), s, 0x7FC00000u, LT_NV_P1, 1u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 0u), 0xFFu, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, scd(m, 1u), d, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static void ffrxe(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    fsplit(m, x, s);
    lt_nvadi(w, sct(m, 3u), sct(m, 0u), 0xFFFFFF82u, 0u);
    fire(m, w, x, 0u);
    lt_nvadi(w, scd(m, 0u), scd(m, 1u), 0xFFFFFF8Bu, 1u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, scd(m, 0u), sct(m, 3u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P1, sct(m, 1u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvstc(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 2u, LT_NV_P1, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, d, 0u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 0u), 0xFFu, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, d, 0u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static void fsat32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvftp(w, LT_NV_P0, s, LT_NV_RZ, 4u);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 0u), s, LT_NV_RZ, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvfti(w, LT_NV_P0, sct(m, 0u), 0x3F800000u, 1u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, sct(m, 0u), 0x3F800000u, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

/* ---- Double precision ---- */

static void dfull(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t lo,
                  uint32_t hi)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmovi(w, d, lo);
    fire(m, w, x, 0u);
    lt_nvmovi(w, d + 1u, hi);
    fire(m, w, x, 0u);
}

static void dpick(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t a,
                  uint32_t b, uint32_t p, uint32_t nt)
{
    uint32_t ah = (a == LT_NV_RZ) ? LT_NV_RZ : a + 1u;
    uint32_t bh = (b == LT_NV_RZ) ? LT_NV_RZ : b + 1u;
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvsel(w, d, a, b, p, nt);
    fire(m, w, x, 0u);
    lt_nvsel(w, d + 1u, ah, bh, p, nt);
    fire(m, w, x, 0u);
}

static void dexpo(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t hi)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvshi(w, d, LT_NV_RZ, 20u, hi, 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, d, d, 0x7FFu, 0xC0u);
    fire(m, w, x, 0u);
}

static void dnorm(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s,
                  uint32_t e)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    dexpo(m, x, sct(m, 0u), s + 1u);
    lt_nvstp(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvdmu(w, d, s, scd(m, 4u));
    fire(m, w, x, NV_DW);
    dpick(m, x, d, d, s, LT_NV_P0, 0u);
    lt_nvsei(w, sct(m, 1u), LT_NV_RZ, 54u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    dexpo(m, x, sct(m, 0u), d + 1u);
    lt_nvadi(w, e, sct(m, 0u), 0xFFFFFC01u, 0u);
    fire(m, w, x, 0u);
    lt_nvadd(w, e, e, sct(m, 1u), 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, d + 1u, d + 1u, 0x000FFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, d + 1u, d + 1u, 0x3FF00000u, 0xFCu);
    fire(m, w, x, 0u);
}

static void ddfast(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmovi(w, scd(m, 2u), 1u);
    fire(m, w, x, 0u);
    lt_nvmuf(w, scd(m, 2u) + 1u, scd(m, 1u) + 1u, 6u);
    fire(m, w, x, NV_DW);
    dcon(m, x, scd(m, 3u), 0x3FF00000u);
    lt_nvdfm(w, scd(m, 4u), scd(m, 1u), scd(m, 2u), scd(m, 3u), 1u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, scd(m, 4u), scd(m, 4u), scd(m, 4u), scd(m, 4u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, scd(m, 2u), scd(m, 2u), scd(m, 4u), scd(m, 2u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, scd(m, 4u), scd(m, 1u), scd(m, 2u), scd(m, 3u), 1u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, scd(m, 2u), scd(m, 2u), scd(m, 4u), scd(m, 2u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 4u), scd(m, 0u), scd(m, 2u));
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, scd(m, 5u), scd(m, 1u), scd(m, 4u), scd(m, 0u), 1u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, scd(m, 3u), scd(m, 2u), scd(m, 5u), scd(m, 4u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, scd(m, 5u), scd(m, 1u), scd(m, 3u), scd(m, 0u), 1u);
    fire(m, w, x, NV_DW);
}

static void ddtrnc(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmovi(w, sct(m, 0u), 1u);
    fire(m, w, x, 0u);
    lt_nvmovi(w, sct(m, 1u), 0xFFFFFFFFu);
    fire(m, w, x, 0u);
    lt_nvadc(w, scd(m, 1u), scd(m, 3u), sct(m, 0u), 1u);
    fire(m, w, x, 0u);
    lt_nvadx(w, scd(m, 1u) + 1u, scd(m, 3u) + 1u, sct(m, 1u), 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P1, scd(m, 5u) + 1u, LT_NV_RZ, 1u, 1u);
    fire(m, w, x, 0u);
    dpick(m, x, scd(m, 2u), scd(m, 1u), scd(m, 3u), LT_NV_P1, 0u);
    lt_nvlpi(w, sct(m, 2u), scd(m, 5u) + 1u, 0x7FFFFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 2u), sct(m, 2u), scd(m, 5u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvlpi(w, scd(m, 2u) + 1u, scd(m, 2u) + 1u, 0x000FFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, scd(m, 2u) + 1u, scd(m, 2u) + 1u, 0x00100000u, 0xFCu);
    fire(m, w, x, 0u);
}

static void ddsub(lt_nmod_t *m, const lt_nrw_t *x, uint32_t eb)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    ddtrnc(m, x);
    lt_nvadi(w, sct(m, 3u), eb, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 3u), 54u, 4u, 1u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 3u), sct(m, 3u), 54u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvshf(w, scd(m, 0u), scd(m, 2u), sct(m, 3u), scd(m, 2u) + 1u, 1u, 1u, 0u);
    fire(m, w, x, 0u);
    lt_nvshf(w, scd(m, 0u) + 1u, scd(m, 2u), sct(m, 3u), scd(m, 2u) + 1u, 1u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvadi(w, sct(m, 0u), sct(m, 3u), 64u, 1u);
    fire(m, w, x, 0u);
    lt_nvshf(w, scd(m, 1u), scd(m, 2u), sct(m, 0u), scd(m, 2u) + 1u, 1u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvshf(w, scd(m, 1u) + 1u, scd(m, 2u), sct(m, 0u), scd(m, 2u) + 1u, 1u, 0u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), scd(m, 1u) + 1u, 0x7FFFFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 1u), scd(m, 1u), sct(m, 2u), 0xFEu);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 0u), scd(m, 0u), 1u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 1u), sct(m, 0u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 1u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 1u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 0u), LT_NV_RZ, 31u, scd(m, 1u) + 1u, 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 1u), sct(m, 0u), LT_NV_RZ, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvadc(w, scd(m, 0u), scd(m, 0u), sct(m, 1u), 0u);
    fire(m, w, x, 0u);
    lt_nvadx(w, scd(m, 0u) + 1u, scd(m, 0u) + 1u, LT_NV_RZ, 0u);
    fire(m, w, x, 0u);
}

static void ddscal(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    dexpo(m, x, sct(m, 0u), scd(m, 3u) + 1u);
    lt_nvadd(w, d, sct(m, 0u), sct(m, 2u), 0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 3u), sct(m, 2u), 20u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvmov(w, scd(m, 4u), scd(m, 3u));
    fire(m, w, x, 0u);
    lt_nvadd(w, scd(m, 4u) + 1u, scd(m, 3u) + 1u, sct(m, 3u), 0u);
    fire(m, w, x, 0u);
    ddsub(m, x, d);
    lt_nvstp(w, LT_NV_P0, d, LT_NV_RZ, 3u, 1u);
    fire(m, w, x, 0u);
    dpick(m, x, scd(m, 4u), scd(m, 0u), scd(m, 4u), LT_NV_P0, 0u);
    lt_nvsti(w, LT_NV_P0, d, 2046u, 4u, 1u);
    fire(m, w, x, 0u);
    dcon(m, x, scd(m, 5u), 0x7FF00000u);
    dpick(m, x, scd(m, 4u), scd(m, 5u), scd(m, 4u), LT_NV_P0, 0u);
}

static void dflag(lt_nmod_t *m, const lt_nrw_t *x, uint32_t s, uint32_t z,
                  uint32_t i, uint32_t n)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvlpi(w, sct(m, 0u), s + 1u, 0x7FFFFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 0u), s, LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 1u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, z, LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), sct(m, 0u), 0x7FF00000u, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 1u), s, LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 1u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, i, LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvmovi(w, sct(m, 1u), 0x7FF00000u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P1, s, LT_NV_RZ, 4u, 0u);
    fire(m, w, x, 0u);
    lt_nvstx(w, LT_NV_P0, sct(m, 0u), sct(m, 1u), 4u, 0u, LT_NV_P1);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 0u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvlop(w, n, n, sct(m, 0u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
}

static void ddspec(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t a,
                   uint32_t b, int one)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmovi(w, scd(m, 2u), 0u);
    fire(m, w, x, 0u);
    if (one) {
        dfull(m, x, scd(m, 0u), 0u, 0u);
        lt_nvlpi(w, scd(m, 2u) + 1u, b + 1u, 0x80000000u, 0xC0u);
        fire(m, w, x, 0u);
    } else {
        dflag(m, x, a, scd(m, 0u), scd(m, 0u) + 1u, scd(m, 2u));
        lt_nvlop(w, scd(m, 2u) + 1u, a + 1u, b + 1u, LT_NV_RZ, 0x3Cu);
        fire(m, w, x, 0u);
        lt_nvlpi(w, scd(m, 2u) + 1u, scd(m, 2u) + 1u, 0x80000000u, 0xC0u);
        fire(m, w, x, 0u);
    }
    dflag(m, x, b, scd(m, 1u), scd(m, 1u) + 1u, scd(m, 2u));
    lt_nvlop(w, sct(m, 0u), scd(m, 0u), scd(m, 1u), LT_NV_RZ, 0x30u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), scd(m, 1u) + 1u, scd(m, 0u) + 1u, LT_NV_RZ, 0x30u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 0u), sct(m, 0u), sct(m, 1u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    dpick(m, x, scd(m, 4u), LT_NV_RZ, scd(m, 4u), LT_NV_P0, 0u);
    lt_nvlop(w, sct(m, 0u), scd(m, 1u), scd(m, 0u), LT_NV_RZ, 0x30u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), scd(m, 0u) + 1u, scd(m, 1u) + 1u, LT_NV_RZ, 0x30u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 0u), sct(m, 0u), sct(m, 1u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    dcon(m, x, scd(m, 5u), 0x7FF00000u);
    dpick(m, x, scd(m, 4u), scd(m, 5u), scd(m, 4u), LT_NV_P0, 0u);
    lt_nvlop(w, scd(m, 4u) + 1u, scd(m, 4u) + 1u, scd(m, 2u) + 1u, LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 0u), scd(m, 0u), scd(m, 1u), LT_NV_RZ, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), scd(m, 0u) + 1u, scd(m, 1u) + 1u, LT_NV_RZ, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 0u), sct(m, 0u), sct(m, 1u), scd(m, 2u), 0xFEu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    dcon(m, x, scd(m, 5u), 0x7FF80000u);
    dpick(m, x, d, scd(m, 5u), scd(m, 4u), LT_NV_P0, 0u);
}

static void fdiv64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t a,
                   uint32_t b, int one)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    dcon(m, x, scd(m, 4u), 0x43500000u);
    if (one) {
        dcon(m, x, scd(m, 0u), 0x3FF00000u);
        lt_nvmovi(w, sct(m, 2u), 0u);
        fire(m, w, x, 0u);
    } else {
        dnorm(m, x, scd(m, 0u), a, sct(m, 2u));
    }
    dnorm(m, x, scd(m, 1u), b, sct(m, 3u));
    lt_nvadd(w, sct(m, 2u), sct(m, 2u), sct(m, 3u), 1u);
    fire(m, w, x, 0u);
    ddfast(m, x);
    ddscal(m, x, d);
    ddspec(m, x, d, a, b, one);
}

static void dqcore(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvadi(w, scd(m, 1u), scd(m, 0u) + 1u, 0xFCB00000u, 0u);
    fire(m, w, x, 0u);
    lt_nvmuf(w, scd(m, 1u) + 1u, scd(m, 0u) + 1u, 7u);
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 2u), scd(m, 1u), scd(m, 1u));
    fire(m, w, x, NV_DW);
    dcon(m, x, scd(m, 3u), 0x3FF00000u);
    lt_nvdfm(w, scd(m, 2u), scd(m, 0u), scd(m, 2u), scd(m, 3u), 1u);
    fire(m, w, x, NV_DW);
    dcon(m, x, scd(m, 3u), 0x3FD80000u);
    dcon(m, x, scd(m, 4u), 0x3FE00000u);
    lt_nvdfm(w, scd(m, 3u), scd(m, 2u), scd(m, 3u), scd(m, 4u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 2u), scd(m, 1u), scd(m, 2u));
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, scd(m, 3u), scd(m, 3u), scd(m, 2u), scd(m, 1u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 4u), scd(m, 0u), scd(m, 3u));
    fire(m, w, x, NV_DW);
    lt_nvmov(w, scd(m, 5u), scd(m, 3u));
    fire(m, w, x, 0u);
    lt_nvadi(w, scd(m, 5u) + 1u, scd(m, 3u) + 1u, 0xFFF00000u, 0u);
    fire(m, w, x, 0u);
    lt_nvdfm(w, scd(m, 2u), scd(m, 4u), scd(m, 4u), scd(m, 0u), 1u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, scd(m, 1u), scd(m, 2u), scd(m, 5u), scd(m, 4u), 0u);
    fire(m, w, x, NV_DW);
}

static void dqspec(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvlpi(w, sct(m, 0u), s + 1u, 0x7FFFFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 0u), s, LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 1u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    dpick(m, x, scd(m, 1u), s, scd(m, 1u), LT_NV_P0, 0u);
    lt_nvsei(w, sct(m, 2u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), sct(m, 0u), 0x7FF00000u, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 1u), s, LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 1u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    dcon(m, x, scd(m, 2u), 0x7FF00000u);
    dpick(m, x, scd(m, 1u), scd(m, 2u), scd(m, 1u), LT_NV_P0, 0u);
    lt_nvstp(w, LT_NV_P1, s, LT_NV_RZ, 4u, 0u);
    fire(m, w, x, 0u);
    lt_nvstx(w, LT_NV_P0, sct(m, 0u), scd(m, 2u) + 1u, 4u, 0u, LT_NV_P1);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 1u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, s + 1u, LT_NV_RZ, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 3u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 3u), sct(m, 2u), sct(m, 1u), 0xBAu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 1u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    dcon(m, x, scd(m, 2u), 0x7FF80000u);
    dpick(m, x, d, scd(m, 2u), scd(m, 1u), LT_NV_P0, 0u);
}

static void fsqrt64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    dexpo(m, x, sct(m, 0u), s + 1u);
    lt_nvsti(w, LT_NV_P0, sct(m, 0u), 53u, 1u, 0u);
    fire(m, w, x, 0u);
    dcon(m, x, scd(m, 4u), 0x46B00000u);
    lt_nvdmu(w, scd(m, 0u), s, scd(m, 4u));
    fire(m, w, x, NV_DW);
    dpick(m, x, scd(m, 0u), scd(m, 0u), s, LT_NV_P0, 0u);
    lt_nvsei(w, sct(m, 3u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    dqcore(m, x);
    dcon(m, x, scd(m, 4u), 0x3C900000u);
    lt_nvdmu(w, scd(m, 2u), scd(m, 1u), scd(m, 4u));
    fire(m, w, x, NV_DW);
    lt_nvstp(w, LT_NV_P0, sct(m, 3u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    dpick(m, x, scd(m, 1u), scd(m, 2u), scd(m, 1u), LT_NV_P0, 0u);
    dqspec(m, x, d, s);
}

/* ---- Single precision ---- */

static void fexp32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvfti(w, LT_NV_P0, s, 0xC2FC0000u, 0xEu);
    fire(m, w, x, 0u);
    lt_nvmovi(w, sct(m, 0u), 0x3F000000u);
    fire(m, w, x, 0u);
    lt_nvfmu(w, sct(m, 0u), s, sct(m, 0u));
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 0u), s, sct(m, 0u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvmuf(w, sct(m, 1u), sct(m, 0u), 2u);
    fire(m, w, x, NV_DW);
    lt_nvfmu(w, sct(m, 2u), sct(m, 1u), sct(m, 1u));
    fire(m, w, x, 0u);
    lt_nvsel(w, d, sct(m, 1u), sct(m, 2u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static void flog32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvlpi(w, sct(m, 0u), s, 0x7FFFFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvfti(w, LT_NV_P0, sct(m, 0u), 0x00800000u, 0xEu);
    fire(m, w, x, 0u);
    lt_nvmovi(w, sct(m, 1u), 0x4B800000u);
    fire(m, w, x, 0u);
    lt_nvfmu(w, sct(m, 1u), s, sct(m, 1u));
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 1u), s, sct(m, 1u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvmuf(w, sct(m, 2u), sct(m, 1u), 3u);
    fire(m, w, x, NV_DW);
    lt_nvmovi(w, sct(m, 3u), 0xC1C00000u);
    fire(m, w, x, 0u);
    lt_nvfad(w, sct(m, 3u), sct(m, 2u), sct(m, 3u), 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, sct(m, 2u), sct(m, 3u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static void mufu32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s,
                   uint32_t op)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    switch (op) {
    case LT_IR_FEXP2: fexp32(m, x, d, s); return;
    case LT_IR_FLOG2: flog32(m, x, d, s); return;
    default: break;
    }
    lt_nvmuf(w, d, s, mufop(op));
    fire(m, w, x, NV_DW);
}

/* ---- Byte permute ---- */

static void bpmsel(lt_nmod_t *m, const lt_nrw_t *x, uint32_t c, uint32_t k)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(k < 4u);

    lt_nvshi(w, sct(m, 0u), LT_NV_RZ, k * 8u, c, 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 0u), sct(m, 0u), 0xFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 1u), sct(m, 0u), 1u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), sct(m, 1u), 6u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), sct(m, 1u), 9u, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 0u), 8u, 1u, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 1u), sct(m, 0u), sct(m, 1u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 1u), sct(m, 1u), k * 4u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, scd(m, 0u), scd(m, 0u), sct(m, 1u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 0u), 12u, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 1u), LT_NV_RZ, 0xFFu << (k * 8u), LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvlop(w, scd(m, 0u) + 1u, scd(m, 0u) + 1u, sct(m, 1u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 0u), 12u, 4u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 1u), LT_NV_RZ, 0xFFu << (k * 8u), LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvlop(w, scd(m, 1u), scd(m, 1u), sct(m, 1u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
}

static void bperm(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x)
{
    uint32_t d = reg(m, n->a[0]);
    lt_nrw_t y = *x;
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (lt_itcls(n->ty) == LT_TC_NONE || lt_itbits(n->ty) != 32u
        || dwide(n) != 0u) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    sall(m, &y);
    lt_nvmovi(w, scd(m, 0u), 0u);
    fire(m, w, &y, 0u);
    lt_nvmovi(w, scd(m, 0u) + 1u, 0u);
    fire(m, w, &y, 0u);
    lt_nvmovi(w, scd(m, 1u), 0u);
    fire(m, w, &y, 0u);
    for (uint32_t k = 0; k < 4u; k++) bpmsel(m, &y, reg(m, n->a[3]), k);
    lt_nvprm(w, d, reg(m, n->a[1]), scd(m, 0u), reg(m, n->a[2]));
    fire(m, w, &y, 0u);
    lt_nvlop(w, d, d, scd(m, 0u) + 1u, scd(m, 1u), 0xBAu);
    fire(m, w, &y, 0u);
}

/* ---- Long division ---- */

static void q64abs(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s,
                   uint32_t sh)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvadc(w, sct(m, 0u), LT_NV_RZ, s, 1u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sh, LT_NV_RZ, LT_NV_RZ, 0x0Fu);
    fire(m, w, x, 0u);
    lt_nvadx(w, sct(m, 1u), LT_NV_RZ, sct(m, 1u), 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sh, LT_NV_RZ, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, sct(m, 0u), s, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d + 1u, sct(m, 1u), sh, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static void q64step(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvshi(w, sct(m, 0u), LT_NV_RZ, 31u, scd(m, 0u) + 1u, 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvshi(w, scd(m, 0u) + 1u, scd(m, 0u), 1u, scd(m, 0u) + 1u, 1u, 0u, 1u);
    fire(m, w, x, 0u);
    lt_nvshi(w, scd(m, 0u), scd(m, 1u) + 1u, 1u, scd(m, 0u), 1u, 0u, 1u);
    fire(m, w, x, 0u);
    lt_nvshi(w, scd(m, 1u) + 1u, scd(m, 1u), 1u, scd(m, 1u) + 1u, 1u, 0u, 1u);
    fire(m, w, x, 0u);
    lt_nvshi(w, scd(m, 1u), scd(m, 1u), 1u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P1, scd(m, 0u), scd(m, 5u), 6u, 0u);
    fire(m, w, x, 0u);
    lt_nvstx(w, LT_NV_P0, scd(m, 0u) + 1u, scd(m, 5u) + 1u, 6u, 0u, LT_NV_P1);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 1u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 1u), sct(m, 0u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 1u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, scd(m, 1u), scd(m, 1u), sct(m, 1u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 0u), scd(m, 5u), LT_NV_RZ, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 1u), scd(m, 5u) + 1u, LT_NV_RZ, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 1u), LT_NV_RZ, LT_NV_RZ, 0x0Fu);
    fire(m, w, x, 0u);
    lt_nvadc(w, scd(m, 0u), scd(m, 0u), sct(m, 0u), 1u);
    fire(m, w, x, 0u);
    lt_nvadx(w, scd(m, 0u) + 1u, scd(m, 0u) + 1u, sct(m, 1u), 0u);
    fire(m, w, x, 0u);
}

static void q64loop(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint8_t  g = m->gate;
    uint32_t hd;
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmovi(w, sct(m, 3u), 64u);
    fire(m, w, x, 0u);
    drain(m);
    hd = m->clen;
    q64step(m, x);
    m->gate = (uint8_t)LT_NV_PT;
    lt_nvadi(w, sct(m, 3u), sct(m, 3u), 0xFFFFFFFFu, 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P1, sct(m, 3u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    drain(m);
    lt_nvbrp(w, ((int32_t)hd - (int32_t)m->clen - 16) / 4, LT_NV_P1, 0u);
    fire(m, w, x, 0u);
    m->gate = g;
}

static void q64sign(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s,
                    uint32_t sa, uint32_t sb)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvadc(w, sct(m, 0u), LT_NV_RZ, s, 1u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), s + 1u, LT_NV_RZ, LT_NV_RZ, 0x0Fu);
    fire(m, w, x, 0u);
    lt_nvadx(w, sct(m, 1u), LT_NV_RZ, sct(m, 1u), 0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 2u), sa, sb, LT_NV_RZ, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 2u), LT_NV_RZ, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, sct(m, 0u), s, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d + 1u, sct(m, 1u), s + 1u, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static void q64div(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                   const lt_nrw_t *x)
{
    int      sg  = (lt_itcls(n->ty) == LT_TC_SINT);
    int      rem = (n->op == (uint8_t)LT_IR_IREM);
    uint32_t d   = reg(m, n->a[0]);
    uint32_t a0  = reg(m, n->a[1]), a1 = hreg(m, b, n->a[1]);
    uint32_t b0  = reg(m, n->a[2]), b1 = hreg(m, b, n->a[2]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (sg != 0) {
        q64abs(m, x, scd(m, 1u), a0, a1);
        q64abs(m, x, scd(m, 5u), b0, b1);
    } else {
        lt_nvmov(w, scd(m, 1u), a0);
        fire(m, w, x, 0u);
        lt_nvmov(w, scd(m, 1u) + 1u, a1);
        fire(m, w, x, 0u);
        lt_nvmov(w, scd(m, 5u), b0);
        fire(m, w, x, 0u);
        lt_nvmov(w, scd(m, 5u) + 1u, b1);
        fire(m, w, x, 0u);
    }
    lt_nvmovi(w, scd(m, 0u), 0u);
    fire(m, w, x, 0u);
    lt_nvmovi(w, scd(m, 0u) + 1u, 0u);
    fire(m, w, x, 0u);
    q64loop(m, x);
    if (sg != 0)
        q64sign(m, x, scd(m, 2u), rem ? scd(m, 0u) : scd(m, 1u), a1,
                rem ? LT_NV_RZ : b1);
    else
        dpick(m, x, scd(m, 2u), rem ? scd(m, 0u) : scd(m, 1u), LT_NV_RZ,
              LT_NV_PT, 0u);
    lt_nvlop(w, sct(m, 0u), b0, b1, LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    dpick(m, x, d, scd(m, 2u), LT_NV_RZ, LT_NV_P0, 0u);
}

/* ---- Logarithm ---- */

static void lgnorm(lt_nmod_t *m, const lt_nrw_t *x, uint32_t s, uint32_t k)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    dcon(m, x, scd(m, 4u), 0x43500000u);
    dnorm(m, x, scd(m, 0u), s, k);
    lt_nvlpi(w, sct(m, 0u), scd(m, 0u) + 1u, 0x000FFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvadi(w, sct(m, 1u), sct(m, 0u), 0x95F64u, 0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), sct(m, 1u), 0x100000u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), sct(m, 1u), 0x3FF00000u, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvlop(w, scd(m, 0u) + 1u, sct(m, 0u), sct(m, 1u), LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 1u), 0x3FF00000u, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 0u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvadd(w, k, k, sct(m, 0u), 0u);
    fire(m, w, x, 0u);
}

static void lgrcp(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmovi(w, d, 0u);
    fire(m, w, x, 0u);
    lt_nvmuf(w, d + 1u, s + 1u, 6u);
    fire(m, w, x, NV_DW);
    dcon(m, x, sct(m, 2u), 0x3FF00000u);
    lt_nvdfm(w, sct(m, 0u), s, d, sct(m, 2u), 1u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, sct(m, 0u), sct(m, 0u), sct(m, 0u), sct(m, 0u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, d, d, sct(m, 0u), d, 0u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, sct(m, 0u), s, d, sct(m, 2u), 1u);
    fire(m, w, x, NV_DW);
    lt_nvdfm(w, d, d, sct(m, 0u), d, 0u);
    fire(m, w, x, NV_DW);
}

static void lgpoly(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    dfull(m, x, scd(m, 0u), 0xD078C69Fu, 0x3FC39A09u);
    dfull(m, x, sct(m, 2u), 0x1D8E78AFu, 0x3FCC71C5u);
    lt_nvdfm(w, scd(m, 0u), scd(m, 5u), scd(m, 0u), sct(m, 2u), 0u);
    fire(m, w, x, NV_DW);
    dfull(m, x, sct(m, 2u), 0x9997FA04u, 0x3FD99999u);
    lt_nvdfm(w, scd(m, 0u), scd(m, 5u), scd(m, 0u), sct(m, 2u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 0u), scd(m, 5u), scd(m, 0u));
    fire(m, w, x, NV_DW);
    dfull(m, x, sct(m, 0u), 0xDF3E5244u, 0x3FC2F112u);
    dfull(m, x, sct(m, 2u), 0x96CB03DEu, 0x3FC74664u);
    lt_nvdfm(w, sct(m, 0u), scd(m, 5u), sct(m, 0u), sct(m, 2u), 0u);
    fire(m, w, x, NV_DW);
    dfull(m, x, sct(m, 2u), 0x94229359u, 0x3FD24924u);
    lt_nvdfm(w, sct(m, 0u), scd(m, 5u), sct(m, 0u), sct(m, 2u), 0u);
    fire(m, w, x, NV_DW);
    dfull(m, x, sct(m, 2u), 0x55555593u, 0x3FE55555u);
    lt_nvdfm(w, sct(m, 0u), scd(m, 5u), sct(m, 0u), sct(m, 2u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, sct(m, 0u), scd(m, 4u), sct(m, 0u));
    fire(m, w, x, NV_DW);
    lt_nvdad(w, scd(m, 0u), sct(m, 0u), scd(m, 0u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdad(w, scd(m, 0u), scd(m, 2u), scd(m, 0u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 0u), scd(m, 3u), scd(m, 0u));
    fire(m, w, x, NV_DW);
}

static void lgtail(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t k)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvdad(w, scd(m, 3u), scd(m, 1u), scd(m, 2u), 1u);
    fire(m, w, x, NV_DW);
    lt_nvmov(w, scd(m, 3u), LT_NV_RZ);
    fire(m, w, x, 0u);
    lt_nvdad(w, scd(m, 4u), scd(m, 1u), scd(m, 3u), 1u);
    fire(m, w, x, NV_DW);
    lt_nvdad(w, scd(m, 4u), scd(m, 4u), scd(m, 2u), 1u);
    fire(m, w, x, NV_DW);
    lt_nvdad(w, scd(m, 4u), scd(m, 4u), scd(m, 0u), 0u);
    fire(m, w, x, NV_DW);
    dfull(m, x, sct(m, 2u), 0x65200000u, 0x3FF71547u);
    lt_nvdmu(w, scd(m, 5u), scd(m, 3u), sct(m, 2u));
    fire(m, w, x, NV_DW);
    lt_nvdad(w, scd(m, 0u), scd(m, 4u), scd(m, 3u), 0u);
    fire(m, w, x, NV_DW);
    dfull(m, x, sct(m, 0u), 0x2EEFA200u, 0x3DE705FCu);
    lt_nvdmu(w, scd(m, 0u), scd(m, 0u), sct(m, 0u));
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 2u), scd(m, 4u), sct(m, 2u));
    fire(m, w, x, NV_DW);
    lt_nvdad(w, scd(m, 0u), scd(m, 0u), scd(m, 2u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvi2f(w, scd(m, 1u), k, 1u, 3u, 2u);
    fire(m, w, x, NV_DW);
    lt_nvdad(w, scd(m, 2u), scd(m, 1u), scd(m, 5u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdad(w, scd(m, 4u), scd(m, 1u), scd(m, 2u), 1u);
    fire(m, w, x, NV_DW);
    lt_nvdad(w, scd(m, 4u), scd(m, 4u), scd(m, 5u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdad(w, scd(m, 0u), scd(m, 0u), scd(m, 4u), 0u);
    fire(m, w, x, NV_DW);
    lt_nvdad(w, d, scd(m, 0u), scd(m, 2u), 0u);
    fire(m, w, x, NV_DW);
}

static void lgspec(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvlpi(w, sct(m, 0u), s + 1u, 0x7FFFFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 0u), s, LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 1u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    dcon(m, x, scd(m, 2u), 0xFFF00000u);
    dpick(m, x, d, scd(m, 2u), d, LT_NV_P0, 0u);
    lt_nvsei(w, sct(m, 2u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), sct(m, 0u), 0x7FF00000u, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 1u), s, LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 1u), LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    dcon(m, x, scd(m, 2u), 0x7FF00000u);
    dpick(m, x, d, scd(m, 2u), d, LT_NV_P0, 0u);
    lt_nvstp(w, LT_NV_P1, s, LT_NV_RZ, 4u, 0u);
    fire(m, w, x, 0u);
    lt_nvstx(w, LT_NV_P0, sct(m, 0u), scd(m, 2u) + 1u, 4u, 0u, LT_NV_P1);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 1u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, s + 1u, LT_NV_RZ, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 3u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 1u), sct(m, 3u), sct(m, 2u), sct(m, 1u), 0xBAu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 1u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    dcon(m, x, scd(m, 2u), 0x7FF80000u);
    dpick(m, x, d, scd(m, 2u), d, LT_NV_P0, 0u);
}

static void flog64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lgnorm(m, x, s, d);
    dcon(m, x, sct(m, 2u), 0x3FF00000u);
    lt_nvdad(w, scd(m, 1u), scd(m, 0u), sct(m, 2u), 1u);
    fire(m, w, x, NV_DW);
    dcon(m, x, sct(m, 2u), 0x3FE00000u);
    lt_nvdmu(w, scd(m, 2u), scd(m, 1u), scd(m, 1u));
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 2u), scd(m, 2u), sct(m, 2u));
    fire(m, w, x, NV_DW);
    dcon(m, x, scd(m, 3u), 0x40000000u);
    lt_nvdad(w, scd(m, 3u), scd(m, 1u), scd(m, 3u), 0u);
    fire(m, w, x, NV_DW);
    lgrcp(m, x, scd(m, 4u), scd(m, 3u));
    lt_nvdmu(w, scd(m, 3u), scd(m, 1u), scd(m, 4u));
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 4u), scd(m, 3u), scd(m, 3u));
    fire(m, w, x, NV_DW);
    lt_nvdmu(w, scd(m, 5u), scd(m, 4u), scd(m, 4u));
    fire(m, w, x, NV_DW);
    lgpoly(m, x);
    lgtail(m, x, d, d);
    lgspec(m, x, d, s);
}

static void fmth(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    int      k = half(n->ty);
    uint32_t d = reg(m, n->a[0]);
    uint32_t s;
    lt_nrw_t y = *x;

    assert(m != NULL && b != NULL && n != NULL);

    if (lt_itcls(n->ty) != LT_TC_FLOAT || lt_itbits(n->ty) == 64u
        || wide(b, n->a[1]) != 0u) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    sall(m, &y);
    s = reg(m, n->a[1]);
    if (k != 0) {
        hwide(m, &y, scd(m, 2u), s, k);
        s = scd(m, 2u);
    }
    if (n->op == (uint8_t)LT_IR_FFREXPE) {
        ffrxe(m, &y, d, s);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FLDEXP)
        fldex(m, &y, (k != 0) ? scd(m, 3u) : d, s, reg(m, n->a[2]));
    else
        ffrxm(m, &y, (k != 0) ? scd(m, 3u) : d, s);
    if (k == 0) return;

    hnarr(m, &y, d, scd(m, 3u), k, 0u);
    hqnan(m, &y, d, k);
}

static void fnsnan(lt_nmod_t *m, const lt_nrw_t *x, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(s < 256u);

    lt_nvlpi(w, sct(m, 0u), s, 0x00400000u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvftp(w, LT_NV_P0, s, s, 8u);
    fire(m, w, x, 0u);
    lt_nvstc(w, LT_NV_P0, sct(m, 0u), LT_NV_RZ, 2u, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 3u), sct(m, 3u), 0x7FC00000u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static void fnum32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t a,
                   uint32_t bb, int mn)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(d < 256u && a < 256u && bb < 256u);

    lt_nvstp(w, LT_NV_P0, a, LT_NV_RZ, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 0u), a, 0u, 0x0Fu);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), a, 0x80000000u, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 0u), sct(m, 0u), sct(m, 1u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, bb, LT_NV_RZ, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), bb, 0u, 0x0Fu);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 2u), bb, 0x80000000u, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 1u), sct(m, 1u), sct(m, 2u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, sct(m, 0u), sct(m, 1u), mn ? 1u : 4u, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 3u), a, bb, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvftp(w, LT_NV_P0, a, a, 8u);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 3u), bb, sct(m, 3u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvftp(w, LT_NV_P0, bb, bb, 8u);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 3u), a, sct(m, 3u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    fnsnan(m, x, a);
    fnsnan(m, x, bb);
    lt_nvftp(w, LT_NV_P0, sct(m, 3u), sct(m, 3u), 8u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 3u), sct(m, 3u), 0x7FC00000u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvmov(w, d, sct(m, 3u));
    fire(m, w, x, 0u);
}

static void hf32(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x,
                 uint32_t d, uint32_t a, uint32_t bb)
{
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);

    switch (n->op) {
    case LT_IR_FADD: case LT_IR_FSUB:
        lt_nvfad(w, d, a, bb, (n->op == (uint8_t)LT_IR_FSUB) ? 1u : 0u);
        break;
    case LT_IR_FMUL:
        lt_nvfmu(w, d, a, bb);
        break;
    case LT_IR_FMINNUM: case LT_IR_FMAXNUM:
        fnum32(m, x, d, a, bb, n->op == (uint8_t)LT_IR_FMINNUM);
        return;
    case LT_IR_FMIN: case LT_IR_FMAX:
        lt_nvftp(w, LT_NV_P0, a, bb,
                 (n->op == (uint8_t)LT_IR_FMAX) ? 4u : 1u);
        fire(m, w, x, 0u);
        lt_nvsel(w, d, a, bb, LT_NV_P0, 0u);
        fire(m, w, x, 0u);
        lt_nvftp(w, LT_NV_P0, a, bb, 8u);
        fire(m, w, x, 0u);
        lt_nvsei(w, d, d, 0x7FC00000u, LT_NV_P0, 1u);
        break;
    case LT_IR_FFLOOR: case LT_IR_FCEIL:
    case LT_IR_FROUND: case LT_IR_FTRUNC:
        lt_nvfrn(w, d, a, rndof(n->op));
        fire(m, w, x, NV_DW);
        return;
    case LT_IR_FDIV:
        fdiv32(m, x, d, a, bb);
        return;
    case LT_IR_FSAT:
        fsat32(m, x, d, a);
        return;
    default:
        mufu32(m, x, d, a, n->op);
        return;
    }
    fire(m, w, x, 0u);
}

static void hstep(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x, int k)
{
    uint32_t na = lt_ir_ops[n->op].arity - 1u;
    uint32_t rn = 0u;
    lt_nrw_t y  = *x;

    assert(m != NULL && b != NULL && n != NULL);
    assert(k == 1 || k == 2);

    if (dwide(n) != 0u || na > 3u) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    sall(m, &y);
    if (n->op == (uint8_t)LT_IR_FNEG || n->op == (uint8_t)LT_IR_FABS
        || n->op == (uint8_t)LT_IR_FFTZ) {
        hbit(m, n, &y, k);
        return;
    }
    if ((lt_ir_ops[n->op].flags & LT_IF_RND) != 0u) {
        if (k == 2 && LT_CRND(n->imm) != (uint32_t)LT_RM_RNE) {
            lt_wput(LT_W_NORND, LT_EHOLE, lt_rmnm(LT_CRND(n->imm)), n->line,
                    n->op, n->ty);
            m->nerr++;
            return;
        }
        rn = srm((int64_t)LT_CRND(n->imm));
    }
    if (n->op == (uint8_t)LT_IR_FMA) {
        if (k == 2) {
            lt_wput(LT_W_DBLRND, LT_EBAD, lt_itnm(n->ty), n->line, 16u, 32u);
            m->nbad++;
            return;
        }
        hfma(m, n, &y);
        return;
    }
    hwide(m, &y, scd(m, 5u), reg(m, n->a[1]), k);
    if (na > 1u) hwide(m, &y, scd(m, 5u) + 1u, reg(m, n->a[2]), k);
    hf32(m, n, &y, scd(m, 4u), scd(m, 5u), scd(m, 5u) + 1u);
    hnarr(m, &y, reg(m, n->a[0]), scd(m, 4u), k, rn);
    hqnan(m, &y, reg(m, n->a[0]), k);
}

static void hcvti(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x, int sk)
{
    uint32_t d  = reg(m, n->a[0]);
    uint32_t dw = lt_itbits(n->ty);
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);

    hwide(m, x, sct(m, 0u), reg(m, n->a[1]), sk);
    if (lt_itcls(n->ty) == LT_TC_FLOAT) {
        if (dw == 32u) {
            lt_nvmov(w, d, sct(m, 0u));
            fire(m, w, x, 0u);
            qn32(m, x, d);
        } else if (dw == 64u) {
            lt_nvf2f(w, d, sct(m, 0u), 3u, 2u, 0u);
            fire(m, w, x, NV_DW);
            qn64(m, x, d);
        } else {
            hole(m, LT_W_NOTYPE, n);
        }
        return;
    }
    if (dw != 32u) { hole(m, LT_W_NOTYPE, n); return; }

    lt_nvf2i(w, d, sct(m, 0u), sgnof(n->ty), 2u, 2u);
    fire(m, w, x, NV_DW);
    lt_nvftp(w, LT_NV_P0, sct(m, 0u), sct(m, 0u), 8u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, d, 0u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static void hcvt(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x,
                 uint32_t st, int sk, int dk)
{
    uint32_t d  = reg(m, n->a[0]);
    uint32_t s  = reg(m, n->a[1]);
    uint32_t sw = lt_itbits(st);
    int      sf = (lt_itcls(st) == LT_TC_FLOAT);
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);

    if (dk == 0) { hcvti(m, n, x, sk); return; }
    if (dk == 1 && sf != 0 && sw == 64u) {
        lt_nvf2f(w, d, s, 1u, 3u, srm((int64_t)LT_CRND(n->imm)));
        fire(m, w, x, NV_DW);
        lt_nvlpi(w, d, d, 0xFFFFu, 0xC0u);
        fire(m, w, x, 0u);
        hqnan(m, x, d, dk);
        return;
    }
    if (sw > 32u || (dk == 2 && sf == 0 && sw > 16u)
        || (dk == 2 && LT_CRND(n->imm) != (uint32_t)LT_RM_RNE)) {
        lt_wput(LT_W_DBLRND, LT_EBAD, lt_itnm(st), n->line, sw,
                lt_itbits(n->ty));
        m->nbad++;
        return;
    }
    if (sk != 0) {
        hwide(m, x, sct(m, 0u), s, sk);
    } else if (sf != 0) {
        lt_nvmov(w, sct(m, 0u), s);
        fire(m, w, x, 0u);
    } else {
        lt_nvi2f(w, sct(m, 0u), s, sgnof(st), 2u, 2u);
        fire(m, w, x, NV_DW);
    }
    hnarr(m, x, d, sct(m, 0u), dk,
          (dk == 1) ? srm((int64_t)LT_CRND(n->imm)) : 0u);
    hqnan(m, x, d, dk);
}

static int isflt(uint32_t op)
{
    switch (op) {
    case LT_IR_FADD: case LT_IR_FSUB: case LT_IR_FMUL: case LT_IR_FDIV:
    case LT_IR_FMA:  case LT_IR_FNEG: case LT_IR_FABS: case LT_IR_FMIN:
    case LT_IR_FMAX: case LT_IR_FMINNUM: case LT_IR_FMAXNUM:
    case LT_IR_FSQRT: case LT_IR_FRCP: case LT_IR_FLOG2:
    case LT_IR_FEXP2: case LT_IR_FSIN: case LT_IR_FCOS: case LT_IR_FTANH:
    case LT_IR_FFLOOR:
    case LT_IR_FCEIL: case LT_IR_FROUND: case LT_IR_FTRUNC:
    case LT_IR_FFTZ: case LT_IR_FSAT:
        return 1;
    default:
        return 0;
    }
}

static void pair(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t lo)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmov(w, d, lo);
    fire(m, w, x, 0u);
    lt_nvmov(w, d + 1u, LT_NV_RZ);
    fire(m, w, x, 0u);
}

static void sub64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvadd(w, sct(m, 1u), LT_NV_RZ, s, 1u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, s, LT_NV_RZ, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, sct(m, 2u), s + 1u, LT_NV_RZ, LT_NV_RZ, 0x0Fu);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 3u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvadd(w, sct(m, 2u), sct(m, 2u), sct(m, 3u), 0u);
    fire(m, w, x, 0u);
    lt_nvadc(w, d, d, sct(m, 1u), 0u);
    fire(m, w, x, 0u);
    lt_nvadx(w, d + 1u, d + 1u, sct(m, 2u), 0u);
    fire(m, w, x, 0u);
}

static void msk64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t lo,
                  uint32_t hi, uint32_t sh)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvshi(w, sct(m, 0u), LT_NV_RZ, 31u, sh, 2u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlop(w, d, lo, sct(m, 0u), LT_NV_RZ, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlop(w, d + 1u, hi, sct(m, 0u), LT_NV_RZ, 0xC0u);
    fire(m, w, x, 0u);
}

static void mulhu(lt_nmod_t *m, const lt_nrw_t *x, uint32_t a0, uint32_t a1,
                  uint32_t b0, uint32_t b1)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvmad(w, sct(m, 0u), a0, b0, LT_NV_RZ, 1u, 0u);
    fire(m, w, x, 0u);
    pair(m, x, scd(m, 0u), sct(m, 0u));
    lt_nvmad(w, sct(m, 1u), a0, b1, scd(m, 0u), 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvmad(w, sct(m, 2u), a0, b1, scd(m, 0u), 1u, 0u);
    fire(m, w, x, 0u);
    pair(m, x, scd(m, 1u), sct(m, 1u));
    lt_nvmad(w, sct(m, 3u), a1, b0, scd(m, 1u), 1u, 0u);
    fire(m, w, x, 0u);
    pair(m, x, scd(m, 2u), sct(m, 3u));
    lt_nvmad(w, scd(m, 3u), a1, b1, scd(m, 2u), 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvmad(w, scd(m, 3u) + 1u, a1, b1, scd(m, 2u), 1u, 0u);
    fire(m, w, x, 0u);
    lt_nvadc(w, scd(m, 3u), scd(m, 3u), sct(m, 2u), 0u);
    fire(m, w, x, 0u);
    lt_nvadx(w, scd(m, 3u) + 1u, scd(m, 3u) + 1u, LT_NV_RZ, 0u);
    fire(m, w, x, 0u);
}

static void mulh64(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                   const lt_nrw_t *x)
{
    uint32_t a0 = reg(m, n->a[1]), a1 = hreg(m, b, n->a[1]);
    uint32_t b0 = reg(m, n->a[2]), b1 = hreg(m, b, n->a[2]);
    uint32_t d  = reg(m, n->a[0]);
    lt_nrw_t y  = *x;
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    sall(m, &y);
    mulhu(m, &y, a0, a1, b0, b1);
    if (sgnof(n->ty) != 0u) {
        msk64(m, &y, scd(m, 0u), b0, b1, a1);
        sub64(m, &y, scd(m, 3u), scd(m, 0u));
        msk64(m, &y, scd(m, 1u), a0, a1, b1);
        sub64(m, &y, scd(m, 3u), scd(m, 1u));
    }
    lt_nvmov(w, d, scd(m, 3u));
    fire(m, w, &y, 0u);
    lt_nvmov(w, d + 1u, scd(m, 3u) + 1u);
    fire(m, w, &y, 0u);
}

static void kmul(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    assert(m != NULL && b != NULL && n != NULL);

    if (n->op == (uint8_t)LT_IR_IMULH && intw(n->ty) != 0
        && dwide(n) != 0u) {
        mulh64(m, b, n, x);
        return;
    }
    mul(m, b, n, x);
}

static void kdiv(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    lt_nrw_t y = *x;

    assert(m != NULL && b != NULL && n != NULL);

    if (f64w(n->ty) != 0 && dwide(n) != 0u) {
        sall(m, &y);
        fdiv64(m, &y, reg(m, n->a[0]), reg(m, n->a[1]), reg(m, n->a[2]), 0);
        return;
    }
    if (f32w(n->ty) == 0 || dwide(n) != 0u) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    sall(m, &y);
    fdiv32(m, &y, reg(m, n->a[0]), reg(m, n->a[1]), reg(m, n->a[2]));
}

static int icvw(uint32_t ty)
{
    uint32_t c = (uint32_t)lt_itcls(ty);
    uint32_t w = lt_itbits(ty);

    if (c != (uint32_t)LT_TC_SINT && c != (uint32_t)LT_TC_UINT
        && c != (uint32_t)LT_TC_BITS) return 0;
    return (w == 8u || w == 16u || w == 32u || w == 64u) ? 1 : 0;
}

static void narrw(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x,
                  uint32_t d, uint32_t s)
{
    uint32_t dw = lt_itbits(n->ty);
    uint32_t sb = 1u << (dw - 1u);
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);
    assert(dw == 8u || dw == 16u || dw == 32u);

    if (dw == 32u) {
        lt_nvmov(w, d, s);
        fire(m, w, x, 0u);
        return;
    }
    if (lt_itcls(n->ty) != LT_TC_SINT) {
        lt_nvlpi(w, d, s, sb + sb - 1u, 0xC0u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvlpi(w, sct(m, 0u), s, sb + sb - 1u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 0u), sct(m, 0u), sb, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvadi(w, d, sct(m, 0u), 0u - sb, 0u);
    fire(m, w, x, 0u);
}

static void icvt(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x, uint32_t st)
{
    uint32_t d = reg(m, n->a[0]);
    uint32_t s = reg(m, n->a[1]);
    lt_nrw_t y = *x;
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (icvw(st) == 0 || icvw(n->ty) == 0) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    if (lt_itbits(n->ty) != 64u) {
        scrat(m, &y, 1u);
        narrw(m, n, &y, d, s);
        return;
    }
    lt_nvmov(w, d, s);
    fire(m, w, x, 0u);
    if (lt_itbits(st) == 64u) {
        lt_nvmov(w, d + 1u, hreg(m, b, n->a[1]));
        fire(m, w, x, 0u);
        return;
    }
    if (lt_itcls(st) != LT_TC_SINT) {
        lt_nvmov(w, d + 1u, LT_NV_RZ);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvstp(w, LT_NV_P0, s, LT_NV_RZ, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d + 1u, LT_NV_RZ, 0xFFFFFFFFu, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static void kcvt(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    uint32_t st = LT_CSTY(n->imm);
    int      sf = (lt_itcls(st) == LT_TC_FLOAT);
    int      df = (lt_itcls(n->ty) == LT_TC_FLOAT);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (df == 0 && LT_CRND(n->imm) != (uint32_t)LT_RM_RNE) {
        lt_wput(LT_W_NORND, LT_EHOLE, lt_rmnm(LT_CRND(n->imm)), n->line,
                n->op, n->ty);
        m->nerr++;
        return;
    }
    if (half(st) != 0 || half(n->ty) != 0) {
        lt_nrw_t y = *x;

        sall(m, &y);
        hcvt(m, n, &y, st, half(st), half(n->ty));
        return;
    }
    if (sf == 0 && df == 0) { icvt(m, b, n, x, st); return; }
    if (sf == df || lt_itbits(st) != 32u || lt_itbits(n->ty) != 32u) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    if (df != 0) {
        lt_nvi2f(w, reg(m, n->a[0]), reg(m, n->a[1]), sgnof(st), 2u, 2u);
        lt_nvsrm(w, srm((int64_t)LT_CRND(n->imm)));
    } else {
        lt_nvf2i(w, reg(m, n->a[0]), reg(m, n->a[1]), sgnof(n->ty), 2u,
                 2u);
    }
    fire(m, w, x, NV_DW);
    if (df != 0) return;
    lt_nvftp(w, LT_NV_P0, reg(m, n->a[1]), reg(m, n->a[1]), 8u);
    fire(m, w, x, 0u);
    lt_nvsei(w, reg(m, n->a[0]), reg(m, n->a[0]), 0u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

/* ---- Compare and select ---- */

static uint32_t icmap(int64_t md)
{
    if (md == (int64_t)LT_CM_EQ) return 2u;
    if (md == (int64_t)LT_CM_NE) return 5u;
    if (md == (int64_t)LT_CM_LT) return 1u;
    if (md == (int64_t)LT_CM_LE) return 3u;
    if (md == (int64_t)LT_CM_GT) return 4u;
    if (md == (int64_t)LT_CM_GE) return 6u;
    return 8u;
}

static uint32_t fcmap(int64_t md)
{
    static const uint8_t T[LT_CM_COUNT] = {
        2u, 5u, 1u, 3u, 4u, 6u, 0x0Au, 0x0Du, 9u, 0x0Bu, 0x0Cu, 0x0Eu,
        7u, 8u
    };

    if (md < 0 || md >= (int64_t)LT_CM_COUNT) return 16u;
    return T[md];
}

static void cmpi(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x, uint32_t c, uint32_t sg)
{
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (wide(b, n->a[1]) == 0u) {
        lt_nvstp(w, LT_NV_P0, reg(m, n->a[1]), reg(m, n->a[2]), c, sg);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvstp(w, LT_NV_P1, reg(m, n->a[1]), reg(m, n->a[2]), c, 0u);
    fire(m, w, x, 0u);
    lt_nvstx(w, LT_NV_P0, hreg(m, b, n->a[1]), hreg(m, b, n->a[2]), c, sg,
             LT_NV_P1);
    fire(m, w, x, 0u);
}

static void kcond(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *x, uint32_t c, int fp)
{
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (fp == 0) { cmpi(m, b, n, x, c, sgnof(n->ty)); return; }
    if (lt_itbits(n->ty) == 64u) {
        lt_nvdtp(w, LT_NV_P0, reg(m, n->a[1]), reg(m, n->a[2]), c);
        fire(m, w, x, NV_DW);
        return;
    }
    lt_nvftp(w, LT_NV_P0, reg(m, n->a[1]), reg(m, n->a[2]), c);
    fire(m, w, x, 0u);
}

static void kcmp(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    int      fp = (lt_itcls(n->ty) == LT_TC_FLOAT);
    uint32_t c  = fp != 0 ? fcmap(n->imm) : icmap(n->imm);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (fp != 0 && half(n->ty) != 0) {
        lt_nrw_t y = *x;

        if (c > 14u) { hole(m, LT_W_NOCMP, n); return; }
        sall(m, &y);
        hwide(m, &y, sct(m, 0u), reg(m, n->a[1]), half(n->ty));
        hwide(m, &y, sct(m, 1u), reg(m, n->a[2]), half(n->ty));
        lt_nvftp(w, LT_NV_P0, sct(m, 0u), sct(m, 1u), c);
        fire(m, w, &y, 0u);
        lt_nvsei(w, reg(m, n->a[0]), LT_NV_RZ, 1u, LT_NV_P0, 1u);
        fire(m, w, &y, 0u);
        return;
    }
    if (fp != 0 ? (f32w(n->ty) == 0 && f64w(n->ty) == 0) : bitw(n->ty) == 0) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    if (c > (fp != 0 ? 14u : 7u)) { hole(m, LT_W_NOCMP, n); return; }

    kcond(m, b, n, x, c, fp);
    lt_nvsei(w, reg(m, n->a[0]), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static void fnan(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x, uint32_t d)
{
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (lt_itbits(n->ty) == 64u) {
        lt_nvdtp(w, LT_NV_P0, reg(m, n->a[1]), reg(m, n->a[2]), 8u);
        fire(m, w, x, NV_DW);
        lt_nvsei(w, d, d, 0u, LT_NV_P0, 1u);
        fire(m, w, x, 0u);
        lt_nvsei(w, d + 1u, d + 1u, 0x7FF80000u, LT_NV_P0, 1u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvftp(w, LT_NV_P0, reg(m, n->a[1]), reg(m, n->a[2]), 8u);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, d, 0x7FC00000u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
}

static void mnmx(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    int      fp = (n->op == (uint8_t)LT_IR_FMIN
                   || n->op == (uint8_t)LT_IR_FMAX);
    int      mx = (n->op == (uint8_t)LT_IR_IMAX
                   || n->op == (uint8_t)LT_IR_FMAX);
    uint32_t d  = reg(m, n->a[0]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (intw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }
    kcond(m, b, n, x, mx ? 4u : 1u, fp);
    lt_nvsel(w, d, reg(m, n->a[1]), reg(m, n->a[2]), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    if (dwide(n) == 0u) {
        if (fp) fnan(m, b, n, x, d);
        return;
    }
    lt_nvsel(w, d + 1u, hreg(m, b, n->a[1]), hreg(m, b, n->a[2]),
             LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    if (fp) fnan(m, b, n, x, d);
}

static void ksel(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    uint32_t d = reg(m, n->a[0]);
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (regw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }

    lt_nvstp(w, LT_NV_P0, reg(m, n->a[3]), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, d, reg(m, n->a[1]), reg(m, n->a[2]), 0u, 0u);
    fire(m, w, x, 0u);
    if (dwide(n) == 0u) return;

    lt_nvsel(w, d + 1u, hreg(m, b, n->a[1]), hreg(m, b, n->a[2]), 0u, 0u);
    fire(m, w, x, 0u);
}

static void fpu(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                const lt_nrw_t *x)
{
    int one = (n->op == (uint8_t)LT_IR_FSAT || n->op == (uint8_t)LT_IR_FFTZ);

    assert(m != NULL && b != NULL && n != NULL);

    if (intw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }
    if (lt_itbits(n->ty) == 64u) {
        if (one) hole(m, LT_W_NOTYPE, n);
        else     dbl(m, b, n, x);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FSAT)
        fsat32(m, x, reg(m, n->a[0]), reg(m, n->a[1]));
    else if (n->op == (uint8_t)LT_IR_FFTZ) fftz(m, n, x);
    else                                   flt(m, b, n, x);
}

/* ---- Atomics ---- */

static uint32_t aopof(uint32_t op)
{
    if (op == (uint32_t)LT_IR_ATOMADD) return 0u;
    if (op == (uint32_t)LT_IR_ATOMMIN) return 1u;
    if (op == (uint32_t)LT_IR_ATOMMAX) return 2u;
    if (op == (uint32_t)LT_IR_ATOMAND) return 5u;
    if (op == (uint32_t)LT_IR_ATOMOR)  return 6u;
    if (op == (uint32_t)LT_IR_ATOMXOR) return 7u;
    if (op == (uint32_t)LT_IR_ATOMXCH) return 8u;
    return 16u;
}

static void atom(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    int      cas = (n->op == (uint8_t)LT_IR_ATOMCAS);
    uint32_t a = cas ? 0u : aopof(n->op);
    uint32_t t = sgnof(n->ty);
    lt_nrw_t y = *x;
    uint32_t ra, o = 0u, md = 0u;
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (a > 15u) { hole(m, LT_W_NOOP, n); return; }
    if (lt_itbits(n->ty) != 32u || wide(b, n->a[1]) == 0u) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    if (macc(m, n, 1, &md) == 0) return;
    mbrz(m, n, x, 1);
    ra = reg(m, n->a[1]);
    if (folded(b, n->a[2], &o) == 0) {
        scrat(m, &y, 2u);
        mkadr(m, b, &y, n->a[1], n->a[2], 0u);
        ra = sct(m, 0u);
        o  = 0u;
    }
    if (cas)
        lt_nvatc(w, reg(m, n->a[0]), ra, reg(m, n->a[3]),
                 reg(m, n->a[4]), o, t, md);
    else
        lt_nvatg(w, reg(m, n->a[0]), ra, reg(m, n->a[3]), o, a, t, md);
    fire(m, w, &y, NV_DW | NV_DR);
    mbrz(m, n, x, 0);
}


/* ---- A wave of sixty-four is two warps ---- */

static void wvid(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(m->w64 != 0u);

    lt_nvs2r(w, sct(m, 0u), SRO[LT_SR_LID_X]);
    fire(m, w, x, NV_DW);
    lt_nvs2r(w, sct(m, 1u), SRO[LT_SR_LID_Y]);
    fire(m, w, x, NV_DW);
    lt_nvs2r(w, sct(m, 2u), SRO[LT_SR_LID_Z]);
    fire(m, w, x, NV_DW);
    lt_nvmovc(w, sct(m, 3u), 0u, SRO[LT_SR_LSZ_X]);
    fire(m, w, x, 0u);
    lt_nvmad(w, sct(m, 1u), sct(m, 1u), sct(m, 3u), sct(m, 0u), 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvmovc(w, scd(m, 0u), 0u, SRO[LT_SR_LSZ_Y]);
    fire(m, w, x, 0u);
    lt_nvmad(w, sct(m, 3u), sct(m, 3u), scd(m, 0u), LT_NV_RZ, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvmad(w, sct(m, 0u), sct(m, 2u), sct(m, 3u), sct(m, 1u), 0u, 0u);
    fire(m, w, x, 0u);
}

static void wvpro(lt_nmod_t *m)
{
    lt_nrw_t x;
    uint64_t w[2];
    uint8_t  g = m->gate;

    assert(m != NULL);
    assert(m->scb <= 0xFFFFu);

    memset(&x, 0, sizeof x);
    sall(m, &x);
    msr(&x.wr, scw(m, 0u), 2u);
    msr(&x.wr, scw(m, 2u), 2u);
    msr(&x.wr, scw(m, 6u), 1u);
    m->gate = (uint8_t)LT_NV_PT;
    wvid(m, &x);
    lt_nvshi(w, sct(m, 1u), LT_NV_RZ, 6u, sct(m, 0u), 3u, 1u, 1u);
    fire(m, w, &x, 0u);
    lt_nvlpi(w, scw(m, 6u), sct(m, 0u), 63u, 0xC0u);
    fire(m, w, &x, 0u);
    lt_nvadi(w, scw(m, 3u), sct(m, 1u), m->bofs, 0u);
    fire(m, w, &x, 0u);
    lt_nvshi(w, sct(m, 2u), sct(m, 1u), 9u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, &x, 0u);
    lt_nvadi(w, scw(m, 0u), sct(m, 2u), m->scb, 0u);
    fire(m, w, &x, 0u);
    lt_nvlpi(w, sct(m, 3u), scw(m, 6u), 32u, 0xC0u);
    fire(m, w, &x, 0u);
    lt_nvshi(w, sct(m, 3u), LT_NV_RZ, 2u, sct(m, 3u), 3u, 1u, 1u);
    fire(m, w, &x, 0u);
    lt_nvadd(w, scw(m, 1u), scw(m, 0u), sct(m, 3u), 0u);
    fire(m, w, &x, 0u);
    lt_nvshi(w, sct(m, 2u), scw(m, 6u), 3u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, &x, 0u);
    lt_nvadd(w, scw(m, 2u), scw(m, 0u), sct(m, 2u), 0u);
    fire(m, w, &x, 0u);
    m->gate = g;
    drain(m);
}

static void wxbar(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(m->w64 != 0u);

    lt_nvmbr(w, 0u);   /* per nak sm70_encode.rs:4075 */
    fire(m, w, x, 0u);
    lt_nvbrs(w, scw(m, 3u), 64u);
    fire(m, w, x, 0u);
}

static void wxwarp(lt_nmod_t *m, const lt_nrw_t *x, uint32_t s, uint32_t d)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(d >= m->sbas && d + 1u < m->sbas + LT_NV_NSCR);

    lt_nvsts(w, scw(m, 1u), s, 0u, 4u);
    fire(m, w, x, NV_DR);
    wxbar(m, x);
    lt_nvlds(w, d, scw(m, 0u), 0u, 4u);
    fire(m, w, x, NV_DW | NV_DR);
    lt_nvlds(w, d + 1u, scw(m, 0u), 8u, 4u);
    fire(m, w, x, NV_DW | NV_DR);
    wxbar(m, x);
}

static void w64bal(lt_nmod_t *m, const lt_nrw_t *x, uint32_t p)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(p < 8u);

    lt_nvvot(w, sct(m, 0u), LT_NV_PT, p, 0u, 1u);
    fire(m, w, x, 0u);
    wxwarp(m, x, sct(m, 0u), scd(m, 0u));
}

/* ---- Lanes ---- */

static uint32_t ropof(uint32_t op)
{
    if (op == (uint32_t)LT_IR_REDAND) return 0u;
    if (op == (uint32_t)LT_IR_REDOR)  return 1u;
    if (op == (uint32_t)LT_IR_REDXOR) return 2u;
    if (op == (uint32_t)LT_IR_REDADD) return 3u;
    if (op == (uint32_t)LT_IR_REDMIN) return 4u;
    return 5u;
}

static void rdx1(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s,
                 uint32_t rop, uint32_t sgn)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvrdx(w, LT_NV_U0, s, rop, sgn);
    fire(m, w, x, NV_DW);
    lt_nvmovu(w, d, LT_NV_U0);
    fire(m, w, x, 0u);
}

/* ---- Wide folds ---- */

static void rdxadd(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t lo,
                   uint32_t hi)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvlpi(w, sct(m, 0u), lo, 0xFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 1u), LT_NV_RZ, 16u, lo, 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 2u), hi, 0xFFFFu, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 3u), LT_NV_RZ, 16u, hi, 3u, 1u, 1u);
    fire(m, w, x, 0u);
    rdx1(m, x, sct(m, 0u), sct(m, 0u), 3u, 0u);
    rdx1(m, x, sct(m, 1u), sct(m, 1u), 3u, 0u);
    rdx1(m, x, sct(m, 2u), sct(m, 2u), 3u, 0u);
    rdx1(m, x, sct(m, 3u), sct(m, 3u), 3u, 0u);
    lt_nvshi(w, scd(m, 0u), sct(m, 1u), 16u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, scd(m, 0u) + 1u, LT_NV_RZ, 16u, sct(m, 1u), 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvadc(w, d, sct(m, 0u), scd(m, 0u), 0u);
    fire(m, w, x, 0u);
    lt_nvadx(w, d + 1u, scd(m, 0u) + 1u, sct(m, 2u), 0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 3u), sct(m, 3u), 16u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvadd(w, d + 1u, d + 1u, sct(m, 3u), 0u);
    fire(m, w, x, 0u);
}

static void rdxmm(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t lo,
                  uint32_t hi, uint32_t rop, uint32_t sg)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(rop == 4u || rop == 5u);

    rdx1(m, x, sct(m, 0u), hi, rop, sg);
    lt_nvstp(w, LT_NV_P0, hi, sct(m, 0u), 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 1u), lo, (rop == 4u) ? 0xFFFFFFFFu : 0u, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    rdx1(m, x, sct(m, 1u), sct(m, 1u), rop, 0u);
    lt_nvmov(w, d, sct(m, 1u));
    fire(m, w, x, 0u);
    lt_nvmov(w, d + 1u, sct(m, 0u));
    fire(m, w, x, 0u);
}

static int fldw(uint32_t bw)
{
    return (bw == 8u || bw == 16u || bw == 32u || bw == 64u) ? 1 : 0;
}

static void fold64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t lo,
                   uint32_t hi, uint32_t rp, uint32_t sg)
{
    assert(m != NULL && x != NULL);
    assert(rp < 6u && sg < 2u);

    if (rp == 3u) { rdxadd(m, x, d, lo, hi); return; }
    if (rp >= 4u) { rdxmm(m, x, d, lo, hi, rp, sg); return; }
    rdx1(m, x, d, lo, rp, 0u);
    rdx1(m, x, d + 1u, hi, rp, 0u);
}

static uint32_t idlo(uint32_t rp)
{
    return (rp == 0u || rp == 4u) ? 0xFFFFFFFFu : 0u;
}

static uint32_t idhi(uint32_t rp, uint32_t sg)
{
    if (rp == 0u) return 0xFFFFFFFFu;
    if (rp == 4u) return sg != 0u ? 0x7FFFFFFFu : 0xFFFFFFFFu;
    if (rp == 5u) return sg != 0u ? 0x80000000u : 0u;
    return 0u;
}

static void w64c32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t rp, uint32_t sg,
                   uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(rp < 6u && sg < 2u);

    if (rp == 3u) {
        lt_nvadd(w, d, d, s, 0u);
        fire(m, w, x, 0u);
        return;
    }
    if (rp >= 4u) {
        lt_nvstp(w, LT_NV_P0, d, s, rp == 4u ? 1u : 4u, sg);
        fire(m, w, x, 0u);
        lt_nvsel(w, d, d, s, LT_NV_P0, 0u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvlop(w, d, d, s, LT_NV_RZ,
             rp == 0u ? 0xC0u : (rp == 1u ? 0xFCu : 0x3Cu));
    fire(m, w, x, 0u);
}

static void w64c64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t rp, uint32_t sg,
                   uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(rp < 6u && sg < 2u);

    if (rp == 3u) {
        lt_nvadc(w, d, d, s, 0u);
        fire(m, w, x, 0u);
        lt_nvadx(w, d + 1u, d + 1u, s + 1u, 0u);
        fire(m, w, x, 0u);
        return;
    }
    if (rp >= 4u) {
        lt_nvstp(w, LT_NV_P1, d, s, rp == 4u ? 1u : 4u, 0u);
        fire(m, w, x, 0u);
        lt_nvstx(w, LT_NV_P0, d + 1u, s + 1u, rp == 4u ? 1u : 4u, sg,
                 LT_NV_P1);
        fire(m, w, x, 0u);
        lt_nvsel(w, d, d, s, LT_NV_P0, 0u);
        fire(m, w, x, 0u);
        lt_nvsel(w, d + 1u, d + 1u, s + 1u, LT_NV_P0, 0u);
        fire(m, w, x, 0u);
        return;
    }
    w64c32(m, x, rp, sg, d, s);
    w64c32(m, x, rp, sg, d + 1u, s + 1u);
}

static void w64src(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x,
                   uint32_t g)
{
    uint32_t bw = lt_itbits(n->ty);
    uint32_t rp = ropof(n->op);
    uint32_t sg = sgnof(n->ty);
    uint32_t s  = scw(m, 4u);
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);
    assert(m->w64 != 0u);

    if (bw == 64u) {
        lt_nvsei(w, s, s, idlo(rp), g, 0u);
        fire(m, w, x, 0u);
        lt_nvsei(w, s + 1u, s + 1u, idhi(rp, sg), g, 0u);
        fire(m, w, x, 0u);
        return;
    }
    if (bw != 32u) narrw(m, n, x, s, s);
    lt_nvsei(w, s, s, idhi(rp, sg), g, 0u);
    fire(m, w, x, 0u);
}

static void w64pr(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x)
{
    uint32_t bw = lt_itbits(n->ty);
    uint32_t rp = ropof(n->op);
    uint32_t sg = sgnof(n->ty);
    uint32_t t  = (bw == 64u) ? 5u : 4u;
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);
    assert(m->w64 != 0u);

    lt_nvsts(w, scw(m, 2u), scw(m, 4u), 0u, t);
    fire(m, w, x, NV_DR);
    wxbar(m, x);
    lt_nvlpi(w, sct(m, 1u), scw(m, 2u), 256u, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvlds(w, scd(m, 2u), sct(m, 1u), 0u, t);
    fire(m, w, x, NV_DW | NV_DR);
    wxbar(m, x);
    if (bw == 64u) w64c64(m, x, rp, sg, scw(m, 4u), scd(m, 2u));
    else           w64c32(m, x, rp, sg, scw(m, 4u), scd(m, 2u));
}

static void w64fld(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                   const lt_nrw_t *x, uint32_t d)
{
    uint32_t bw = lt_itbits(n->ty);
    uint32_t rp = ropof(n->op);
    uint32_t sg = sgnof(n->ty);
    uint32_t v  = scw(m, 4u);
    uint8_t  g  = m->gate;
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);
    assert(m->w64 != 0u);

    lt_nvmov(w, v, reg(m, n->a[1]));
    fire(m, w, x, 0u);
    if (bw == 64u) {
        lt_nvmov(w, v + 1u, hreg(m, b, n->a[1]));
        fire(m, w, x, 0u);
    }
    m->gate = (uint8_t)LT_NV_PT;
    w64src(m, n, x, g);
    w64pr(m, n, x);
    if (bw == 64u)      fold64(m, x, v, v, v + 1u, rp, sg);
    else if (bw == 32u) rdx1(m, x, v, v, rp, sg);
    else {
        narrw(m, n, x, sct(m, 1u), v);
        rdx1(m, x, sct(m, 1u), sct(m, 1u), rp, sg);
        narrw(m, n, x, v, sct(m, 1u));
    }
    m->gate = g;
    lt_nvmov(w, d, v);
    fire(m, w, x, 0u);
    if (bw != 64u) return;
    lt_nvmov(w, d + 1u, v + 1u);
    fire(m, w, x, 0u);
}

static void fold(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    uint32_t bw = lt_itbits(n->ty);
    uint32_t rp = ropof(n->op);
    uint32_t sg = sgnof(n->ty);
    uint32_t d  = reg(m, n->a[0]);
    lt_nrw_t y  = *x;

    assert(m != NULL && b != NULL && n != NULL);

    if (!width(m, b, n)) return;
    if (lt_itcls(n->ty) == LT_TC_NONE) { hole(m, LT_W_NOTYPE, n); return; }
    if (fldw(bw) == 0) {
        lt_wput(LT_W_NOFOLD, LT_EHOLE, lt_irnm(n->op), n->line, bw, 32u);
        m->nerr++;
        return;
    }
    sall(m, &y);
    msr(&y.rd, scw(m, 4u), 2u);
    msr(&y.wr, scw(m, 4u), 2u);
    if (m->w64 != 0u) { w64fld(m, b, n, &y, d); return; }
    if (bw == 64u) {
        fold64(m, &y, d, reg(m, n->a[1]), hreg(m, b, n->a[1]), rp, sg);
        return;
    }
    if (bw == 32u) { rdx1(m, &y, d, reg(m, n->a[1]), rp, sg); return; }

    narrw(m, n, &y, sct(m, 1u), reg(m, n->a[1]));
    rdx1(m, &y, sct(m, 1u), sct(m, 1u), rp, sg);
    narrw(m, n, &y, d, sct(m, 1u));
}

static void vote(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x,
                 uint32_t d, uint32_t s)
{
    uint32_t vop = (n->op == (uint8_t)LT_IR_VALL) ? 0u : 1u;
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);

    lt_nvstp(w, LT_NV_P0, s, LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvvot(w, LT_NV_RZ, LT_NV_P1, LT_NV_P0, 0u, vop);
    fire(m, w, x, 0u);
    lt_nvsei(w, d, LT_NV_RZ, 1u, LT_NV_P1, 1u);
    fire(m, w, x, 0u);
}

static void shuf(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x, uint32_t d)
{
    uint32_t l  = reg(m, n->a[2]);
    uint32_t fb = (n->op == (uint8_t)LT_IR_SHFLOWN) ? reg(m, n->a[1])
                                                    : LT_NV_RZ;
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);
    assert(b->wave == 32u);

    lt_nvsti(w, LT_NV_P0, l, b->wave, 6u, 0u);
    fire(m, w, x, 0u);
    lt_nvsfl(w, d, LT_NV_PT, reg(m, n->a[1]), l, 0x1Fu, 0u);
    fire(m, w, x, NV_DW);
    lt_nvsel(w, d, fb, d, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static void w64any(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x,
                   uint32_t s, uint32_t g)
{
    uint32_t c = (n->op == (uint8_t)LT_IR_VALL) ? 2u : 5u;
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);
    assert(m->w64 != 0u);

    lt_nvstc(w, LT_NV_P0, s, LT_NV_RZ, c, g, 0u);
    fire(m, w, x, 0u);
    w64bal(m, x, LT_NV_P0);
    lt_nvlop(w, sct(m, 1u), scd(m, 0u), scd(m, 0u) + 1u, LT_NV_RZ, 0xFCu);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P1, sct(m, 1u), LT_NV_RZ, c, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 0u), LT_NV_RZ, 1u, LT_NV_P1, 1u);
    fire(m, w, x, 0u);
}

static void w64shf(lt_nmod_t *m, const lt_nrw_t *x, uint32_t s, uint32_t l,
                   uint32_t fb)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(m->w64 != 0u);

    lt_nvsti(w, LT_NV_P0, l, 64u, 6u, 0u);
    fire(m, w, x, 0u);
    lt_nvsts(w, scw(m, 2u), s, 0u, 4u);
    fire(m, w, x, NV_DR);
    wxbar(m, x);
    lt_nvlpi(w, sct(m, 1u), l, 63u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 1u), sct(m, 1u), 3u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvadd(w, sct(m, 1u), scw(m, 0u), sct(m, 1u), 0u);
    fire(m, w, x, 0u);
    lt_nvlds(w, sct(m, 0u), sct(m, 1u), 0u, 4u);
    fire(m, w, x, NV_DW | NV_DR);
    wxbar(m, x);
    lt_nvsel(w, sct(m, 0u), fb, sct(m, 0u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static void ctz(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(d < 256u && s < 256u);

    lt_nvbrv(w, d, s);
    fire(m, w, x, 0u);
    lt_nvflo(w, d, d);
    fire(m, w, x, NV_DW);
    lt_nvadi(w, d, d, 31u, 1u);
    fire(m, w, x, 0u);
}

static void frst32(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(d < 256u && s < 256u);

    lt_nvvot(w, sct(m, 0u), LT_NV_PT, LT_NV_PT, 0u, 1u);
    fire(m, w, x, 0u);
    ctz(m, x, sct(m, 0u), sct(m, 0u));
    lt_nvsfl(w, d, LT_NV_PT, s, sct(m, 0u), 0x1Fu, 0u);
    fire(m, w, x, NV_DW);
}

static void frst64(lt_nmod_t *m, const lt_nrw_t *x, uint32_t s, uint32_t g)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(m->w64 != 0u);

    w64bal(m, x, g);
    ctz(m, x, sct(m, 0u), scd(m, 0u));
    ctz(m, x, sct(m, 1u), scd(m, 0u) + 1u);
    lt_nvadi(w, sct(m, 1u), sct(m, 1u), 32u, 0u);
    fire(m, w, x, 0u);
    lt_nvstp(w, LT_NV_P0, scd(m, 0u), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 1u), sct(m, 0u), sct(m, 1u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    w64shf(m, x, s, sct(m, 1u), LT_NV_RZ);
}

static void w64bts(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x,
                   uint32_t g)
{
    uint32_t p = g;
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);
    assert(m->w64 != 0u);

    if (n->op == (uint8_t)LT_IR_BALLOT) {
        lt_nvstc(w, LT_NV_P0, reg(m, n->a[1]), LT_NV_RZ, 5u, g, 0u);
        fire(m, w, x, 0u);
        p = LT_NV_P0;
    }
    w64bal(m, x, p);
}

static int w64bad(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n)
{
    int bits = (n->op == (uint8_t)LT_IR_READEXEC
                || n->op == (uint8_t)LT_IR_BALLOT);

    assert(m != NULL && b != NULL && n != NULL);
    assert(n->na > 0u);

    if (bits != 0) return dwide(n) == 0u;
    return dwide(n) != 0u;
}

static void w64lan(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                   const lt_nrw_t *x, uint32_t d)
{
    uint8_t  g = m->gate;
    uint64_t w[2];
    uint32_t r = sct(m, 0u);

    assert(m != NULL && b != NULL && n != NULL);
    assert(m->w64 != 0u);

    if (w64bad(m, b, n)) { hole(m, LT_W_NOTYPE, n); return; }
    m->gate = (uint8_t)LT_NV_PT;
    if (n->op == (uint8_t)LT_IR_VANY || n->op == (uint8_t)LT_IR_VALL) {
        w64any(m, n, x, reg(m, n->a[1]), g);
    } else if (n->op == (uint8_t)LT_IR_READFRST) {
        frst64(m, x, reg(m, n->a[1]), g);
    } else if (n->op == (uint8_t)LT_IR_SHUFFLE
               || n->op == (uint8_t)LT_IR_READLANE
               || n->op == (uint8_t)LT_IR_SHFLOWN) {
        w64shf(m, x, reg(m, n->a[1]), reg(m, n->a[2]),
               n->op == (uint8_t)LT_IR_SHFLOWN ? reg(m, n->a[1]) : LT_NV_RZ);
    } else {
        w64bts(m, n, x, g);
        r = scd(m, 0u);
    }
    m->gate = g;
    lt_nvmov(w, d, r);
    fire(m, w, x, 0u);
    if (r != scd(m, 0u)) return;
    lt_nvmov(w, d + 1u, r + 1u);
    fire(m, w, x, 0u);
}

static void fcbits(uint32_t ty, uint32_t *sb, uint32_t *ex, uint32_t *mm,
                   uint32_t *qb)
{
    uint32_t bw = lt_itbits(ty);
    uint32_t mb = (ty == (uint32_t)LT_IT_BF16) ? 7u : ((bw == 16u) ? 10u : 23u);

    assert(sb != NULL && ex != NULL);
    assert(bw == 16u || bw == 32u);

    *sb = 1u << (bw - 1u);
    *mm = (1u << mb) - 1u;
    *ex = (*sb - 1u) & ~*mm;
    *qb = 1u << (mb - 1u);
}

static void fcix(lt_nmod_t *m, const lt_nrw_t *x, uint32_t s, uint32_t ty)
{
    uint32_t sb, ex, mm, qb;
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(s < 256u);

    fcbits(ty, &sb, &ex, &mm, &qb);
    lt_nvlpi(w, sct(m, 1u), s, ex, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 2u), s, mm, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P1, sct(m, 2u), 0u, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvmovi(w, sct(m, 3u), 5u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 3u), sct(m, 3u), 4u, LT_NV_P1, 1u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P1, sct(m, 1u), 0u, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 3u), sct(m, 3u), 3u, LT_NV_P1, 1u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P1, sct(m, 1u), ex, 2u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 3u), sct(m, 3u), 2u, LT_NV_P1, 1u);
    fire(m, w, x, 0u);
    lt_nvadi(w, sct(m, 0u), sct(m, 3u), 11u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), s, sb, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 1u), 0u, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 3u), sct(m, 3u), sct(m, 0u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 0u), s, qb, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 0u), 0u, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 0u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 2u), 0u, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 1u), s, ex, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvmovi(w, sct(m, 2u), ex);
    fire(m, w, x, 0u);
    lt_nvstc(w, LT_NV_P0, sct(m, 1u), sct(m, 2u), 2u, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
    lt_nvsel(w, sct(m, 3u), sct(m, 0u), sct(m, 3u), LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static void fcls(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x)
{
    lt_nrw_t y = *x;
    uint32_t d, s, k;
    uint64_t w[2];

    assert(m != NULL && n != NULL);
    assert(n->na == 3u);

    if (lt_itcls(n->ty) != LT_TC_FLOAT || lt_itbits(n->ty) > 32u) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    sall(m, &y);
    d = reg(m, n->a[0]);
    s = reg(m, n->a[1]);
    k = reg(m, n->a[2]);
    fcix(m, &y, s, n->ty);
    lt_nvshf(w, sct(m, 3u), LT_NV_RZ, sct(m, 3u), k, 3u, 1u, 1u);
    fire(m, w, &y, 0u);
    lt_nvlpi(w, sct(m, 3u), sct(m, 3u), 1u, 0xC0u);
    fire(m, w, &y, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 3u), 0u, 5u, 0u);
    fire(m, w, &y, 0u);
    lt_nvsei(w, d, LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, &y, 0u);
}

static void fnum(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x)
{
    lt_nrw_t y = *x;

    assert(m != NULL && n != NULL);
    assert(n->na == 3u);

    if (lt_itcls(n->ty) != LT_TC_FLOAT || lt_itbits(n->ty) != 32u) {
        hole(m, LT_W_NOTYPE, n);
        return;
    }
    sall(m, &y);
    fnum32(m, &y, reg(m, n->a[0]), reg(m, n->a[1]), reg(m, n->a[2]),
           n->op == (uint8_t)LT_IR_FMINNUM);
}

static void lpq(lt_nmod_t *m, const lt_nrw_t *x, const lt_lprm_t *px,
                uint32_t p)
{
    uint64_t w[2];
    int32_t  c;

    assert(m != NULL && x != NULL && px != NULL);
    assert(px->g != 0u && px->w <= 3u);

    if (px->w != 0u) {
        lt_nvmovi(w, sct(m, 3u), px->w);
        fire(m, w, x, 0u);
        lt_nvmad(w, sct(m, 1u), sct(m, 1u), sct(m, 3u), LT_NV_RZ, 0u, 0u);
        fire(m, w, x, 0u);
        lt_nvmovi(w, sct(m, 3u), p);
        fire(m, w, x, 0u);
        lt_nvshf(w, sct(m, 1u), LT_NV_RZ, sct(m, 1u), sct(m, 3u), 3u, 1u, 1u);
        fire(m, w, x, 0u);
        lt_nvlpi(w, sct(m, 1u), sct(m, 1u), (1u << px->w) - 1u, 0xC0u);
        fire(m, w, x, 0u);
        return;
    }
    c = (int32_t)px->k + (int32_t)px->kp * (int32_t)p;
    if (px->s > 0) {
        if (c != 0) {
            lt_nvadi(w, sct(m, 1u), sct(m, 1u), (uint32_t)c, 0u);
            fire(m, w, x, 0u);
        }
    } else if (px->s < 0) {
        lt_nvadi(w, sct(m, 1u), sct(m, 1u), (uint32_t)c, 1u);
        fire(m, w, x, 0u);
    } else {
        lt_nvmovi(w, sct(m, 1u), (uint32_t)c);
        fire(m, w, x, 0u);
    }
    if (px->xp != 0u) {
        lt_nvlpi(w, sct(m, 1u), sct(m, 1u), p, 0x3Cu);
        fire(m, w, x, 0u);
    }
    if (px->bnd == LT_LB_WRAP) {
        lt_nvlpi(w, sct(m, 1u), sct(m, 1u), (uint32_t)px->g - 1u, 0xC0u);
        fire(m, w, x, 0u);
    }
}

static void lpon(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(m->w64 == 0u);

    lt_nvvot(w, sct(m, 3u), LT_NV_PT, LT_NV_PT, 0u, 1u);
    fire(m, w, x, 0u);
    lt_nvshf(w, sct(m, 3u), LT_NV_RZ, sct(m, 0u), sct(m, 3u), 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvlpi(w, sct(m, 3u), sct(m, 3u), 1u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvstc(w, LT_NV_P0, sct(m, 3u), LT_NV_RZ, 5u, LT_NV_P0, 0u);
    fire(m, w, x, 0u);
}

static void lprm(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *xp)
{
    uint32_t         id = LT_LPRM((uint64_t)n->imm);
    uint32_t         p  = LT_LPAR((uint64_t)n->imm);
    const lt_lprm_t *px;
    lt_nrw_t         y  = *xp;
    uint32_t         d, s, fb, g;
    uint64_t         w[2];

    assert(m != NULL && b != NULL && n != NULL);
    assert(n->na == 3u);

    if (!width(m, b, n)) return;
    if (id >= lt_ir_lprmn || lt_ir_lprm[id].g == 0u) {
        lt_wput(LT_W_NOPERM, LT_EBAD, lt_irnm(n->op), n->line, n->op, n->ty);
        m->nbad++;
        return;
    }
    if (m->w64 != 0u) {
        lt_wput(LT_W_BADWIDTH, LT_EHOLE, lt_irnm(n->op), n->line, b->wave,
                32u);
        m->nerr++;
        return;
    }
    if (dwide(n) != 0u || intw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }
    sall(m, &y);
    px = &lt_ir_lprm[id];
    g  = (uint32_t)px->g;
    d  = reg(m, n->a[0]);
    s  = reg(m, n->a[1]);
    fb = reg(m, n->a[2]);

    lt_nvs2r(w, sct(m, 0u), SRO[LT_SR_LANE]);
    fire(m, w, &y, NV_DW);
    lt_nvlpi(w, sct(m, 1u), sct(m, 0u), g - 1u, 0xC0u);
    fire(m, w, &y, 0u);
    lt_nvlpi(w, sct(m, 2u), sct(m, 0u), ~(g - 1u), 0xC0u);
    fire(m, w, &y, 0u);
    lpq(m, &y, px, p);
    lt_nvadd(w, sct(m, 0u), sct(m, 2u), sct(m, 1u), 0u);
    fire(m, w, &y, 0u);
    lt_nvsti(w, LT_NV_P0, sct(m, 0u), b->wave, 1u, 0u);
    fire(m, w, &y, 0u);
    if (px->bnd == LT_LB_GRP) {
        lt_nvmovi(w, sct(m, 3u), g);
        fire(m, w, &y, 0u);
        lt_nvstc(w, LT_NV_P0, sct(m, 1u), sct(m, 3u), 1u, LT_NV_P0, 0u);
        fire(m, w, &y, 0u);
    }
    lpon(m, &y);
    lt_nvsfl(w, sct(m, 3u), LT_NV_PT, s, sct(m, 0u), 0x1Fu, 0u);
    fire(m, w, &y, NV_DW);
    lt_nvsel(w, d, sct(m, 3u), fb, LT_NV_P0, 0u);
    fire(m, w, &y, 0u);
}

static void lane(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *xp)
{
    uint32_t d = reg(m, n->a[0]);
    lt_nrw_t y = *xp;
    const lt_nrw_t *x = &y;
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (!width(m, b, n)) return;
    if (n->op == (uint8_t)LT_IR_VANY || n->op == (uint8_t)LT_IR_VALL) {
        if (bitw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }
    } else if (intw(n->ty) == 0) { hole(m, LT_W_NOTYPE, n); return; }
    if (m->w64 != 0u) { sall(m, &y); w64lan(m, b, n, x, d); return; }
    if (dwide(n) != 0u) { hole(m, LT_W_NOTYPE, n); return; }
    if (n->op == (uint8_t)LT_IR_VANY || n->op == (uint8_t)LT_IR_VALL) {
        vote(m, n, x, d, reg(m, n->a[1]));
        return;
    }
    if (n->op == (uint8_t)LT_IR_SHUFFLE
        || n->op == (uint8_t)LT_IR_READLANE
        || n->op == (uint8_t)LT_IR_SHFLOWN) {
        shuf(m, b, n, x, d);
        return;
    }
    if (n->op == (uint8_t)LT_IR_READFRST) {
        frst32(m, x, d, reg(m, n->a[1]));
        return;
    }
    if (n->op == (uint8_t)LT_IR_READEXEC) {
        lt_nvvot(w, d, LT_NV_PT, LT_NV_PT, 0u, 1u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvstp(w, LT_NV_P0, reg(m, n->a[1]), LT_NV_RZ, 5u, 0u);
    fire(m, w, x, 0u);
    lt_nvvot(w, d, LT_NV_PT, LT_NV_P0, 0u, 1u);
    fire(m, w, x, 0u);
}

/* ---- A matrix product across the wave ---- */

#define MM_B  (LT_NV_MAXWV * LT_NV_WSLOT)

static int hasmm(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)LT_IR_MATMUL) return 1;
    return 0;
}

/* ---- The tensor bank a fragment needs at the top of the file ---- */

/* Least power-of-two boundary a w-register run must sit on. */
static uint32_t falg(uint32_t w)
{
    uint32_t a = 1u;

    while (a < w) a <<= 1;
    return a;
}

/* Bases within the bank: acc at base, then A, then B, each rounded onto a
   boundary of its own width so the SM accepts the run. */
static void flay(uint32_t base, uint32_t nd, uint32_t nar, uint32_t nbr,
                 uint32_t *ab, uint32_t *bb)
{
    uint32_t aa = falg(nar), ba = falg(nbr);

    assert(ab != NULL && bb != NULL);

    *ab = (base + nd + aa - 1u) & ~(aa - 1u);
    *bb = (*ab + nar + ba - 1u) & ~(ba - 1u);
}

static uint32_t fbank(const lt_blk_t *b)
{
    uint32_t mx = 0u;

    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_frag_t *x = fshp(&b->ins[i]);
        uint32_t         nar, nbr, ab, bb, n;

        if (x == NULL) continue;
        nar = frun(x, 1u);
        nbr = frun(x, 2u);
        flay(0u, (uint32_t)x->nd, nar, nbr, &ab, &bb);
        n = bb + nbr;
        if (n > mx) mx = n;
    }
    return mx;
}

/* Boundary the whole bank sits on: the widest alignment any run wants, so
   every run base lands aligned once the bank base does. */
static uint32_t fbalg(const lt_blk_t *b)
{
    uint32_t a = 1u;

    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_frag_t *x = fshp(&b->ins[i]);
        uint32_t         t;

        if (x == NULL) continue;
        t = falg((uint32_t)x->nd);
        if (falg(frun(x, 1u)) > t) t = falg(frun(x, 1u));
        if (falg(frun(x, 2u)) > t) t = falg(frun(x, 2u));
        if (t > a) a = t;
    }
    return a;
}

static uint32_t mlg2(uint32_t v)
{
    uint32_t k = 0u;

    assert(v < 0x10000u);

    while (k < 9u && (1u << k) != v) k++;
    assert(k <= 9u);
    return k;
}

static uint32_t mrw(uint32_t n, uint32_t t)
{
    assert(n != 0u && n <= 64u);
    assert(t < LT_IT_COUNT);

    return (n * lt_itbits(t) + 31u) / 32u;
}

static uint32_t msec(const lt_mlay_t *y, uint32_t l, uint32_t e)
{
    assert(y != NULL);
    assert(y->eb != 0u && y->dl != 0u);

    return y->cb * (e / y->eb) + y->cg * (l / y->dl) + (e % y->eb);
}

static const lt_mtx_t *mshp(const lt_bin_t *n)
{
    uint32_t s = LT_MSHP(n->imm);

    assert(n != NULL);
    assert(n->na == 4u);

    return (s < lt_ir_mtxn) ? &lt_ir_mtx[s] : NULL;
}

static int mtok(uint32_t t, uint32_t c)
{
    uint32_t b = lt_itbits(t);

    assert(t < LT_IT_COUNT);
    assert(c < LT_IT_COUNT);

    if (lt_itcls(c) == LT_TC_FLOAT)
        return (lt_itcls(t) == LT_TC_FLOAT && (b == 32u || b == 16u)) ? 1 : 0;
    if (lt_itcls(t) != LT_TC_SINT && lt_itcls(t) != LT_TC_UINT) return 0;
    return (b == 8u || b == 16u || b == 32u) ? 1 : 0;
}

static int mshok(const lt_mtx_t *y)
{
    uint32_t c = (uint32_t)lt_itcls(y->tc);

    assert(y != NULL);
    assert(y->k != 0u && y->nd != 0u);

    if (y->w != 64u || lt_itbits(y->tc) != 32u) return 0;
    if (c != (uint32_t)LT_TC_FLOAT && c != (uint32_t)LT_TC_SINT) return 0;
    if (mlg2(y->ld.dl) > 8u || mlg2(y->ld.cg) > 8u) return 0;
    if (mrw(y->na, y->ta) > 2u || mrw(y->nb, y->tb) > 2u) return 0;
    return mtok(y->ta, y->tc) && mtok(y->tb, y->tc);
}

static int mfits(const lt_mtx_t *y, uint32_t e)
{
    assert(y != NULL);
    assert(y->w != 0u && y->w <= 64u);

    for (uint32_t l = 0; l < y->w; l++) {
        uint32_t i = msec(&y->ld, l, e);
        uint32_t j = l % y->ld.dl;

        if (i >= y->m || j >= y->n) return 0;
        for (uint32_t k = 0; k < y->k; k++)
            if (i + (uint32_t)y->la.dl * (k / y->la.eb) >= y->w
             || j + (uint32_t)y->lb.dl * (k / y->lb.eb) >= y->w) return 0;
    }
    return 1;
}

static void mvec(lt_nmod_t *m, const lt_nrw_t *x, const lt_mtx_t *y,
                 uint32_t a, uint32_t c)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(y != NULL);

    lt_nvsts(w, scw(m, 2u), a, 0u, (mrw(y->na, y->ta) > 1u) ? 5u : 4u);
    fire(m, w, x, NV_DR);
    lt_nvsts(w, scw(m, 2u), c, MM_B, (mrw(y->nb, y->tb) > 1u) ? 5u : 4u);
    fire(m, w, x, NV_DR);
    wxbar(m, x);
}

static void mrc(lt_nmod_t *m, const lt_nrw_t *x, const lt_mtx_t *y,
                uint32_t e)
{
    uint32_t kc = y->ld.cb * (e / y->ld.eb) + (e % y->ld.eb);
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(y != NULL && y->ld.eb != 0u);

    /* per cdna3-isa 7.1.4.2 */
    lt_nvlpi(w, sct(m, 3u), scw(m, 6u), y->ld.dl - 1u, 0xC0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 2u), LT_NV_RZ, mlg2(y->ld.dl), scw(m, 6u), 3u, 1u, 1u);
    fire(m, w, x, 0u);
    lt_nvshi(w, sct(m, 2u), sct(m, 2u), mlg2(y->ld.cg), LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvadi(w, sct(m, 2u), sct(m, 2u), kc, 0u);
    fire(m, w, x, 0u);
}

static void mladr(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t s,
                  uint32_t add)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(d >= m->sbas && s >= m->sbas);

    lt_nvadi(w, d, s, add, 0u);
    fire(m, w, x, 0u);
    lt_nvshi(w, d, d, 3u, LT_NV_RZ, 3u, 0u, 0u);
    fire(m, w, x, 0u);
    lt_nvadd(w, d, scw(m, 0u), d, 0u);
    fire(m, w, x, 0u);
}

static void mwide(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t t)
{
    uint32_t b = lt_itbits(t);
    uint32_t s = 1u << (b - 1u);
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(b == 8u || b == 16u || b == 32u);

    if (b == 32u) return;
    if (half(t) == 2) {
        lt_nvshi(w, d, d, 16u, LT_NV_RZ, 3u, 0u, 0u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvlpi(w, d, d, s + s - 1u, 0xC0u);
    fire(m, w, x, 0u);
    if (half(t) == 1) {
        lt_nvf2f(w, d, d, 2u, 1u, 0u);
        fire(m, w, x, NV_DW);
        return;
    }
    if (lt_itcls(t) != LT_TC_SINT) return;
    lt_nvlpi(w, d, d, s, 0x3Cu);
    fire(m, w, x, 0u);
    lt_nvadi(w, d, d, 0u - s, 0u);
    fire(m, w, x, 0u);
}

static void mitem(lt_nmod_t *m, const lt_nrw_t *x, uint32_t d, uint32_t t,
                  uint32_t q, uint32_t off)
{
    uint32_t b = lt_itbits(t);
    uint32_t s = (q * b) % 32u;
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(q < 8u && b <= 32u);

    /* per cdna3-isa 7.1.4 */
    lt_nvlds(w, d, d, off + (q * b) / 32u * 4u, 4u);
    fire(m, w, x, NV_DW | NV_DR);
    if (s != 0u) {
        lt_nvshi(w, d, LT_NV_RZ, s, d, 3u, 1u, 1u);
        fire(m, w, x, 0u);
    }
    mwide(m, x, d, t);
}

static void mstep(lt_nmod_t *m, const lt_nrw_t *x, const lt_mtx_t *y,
                  uint32_t k)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);
    assert(y != NULL && k < y->k);

    /* per cdna3-isa 7.1.4.1 */
    mladr(m, x, sct(m, 0u), sct(m, 2u), (uint32_t)y->la.dl * (k / y->la.eb));
    mitem(m, x, sct(m, 0u), y->ta, k % y->la.eb, 0u);
    mladr(m, x, sct(m, 1u), sct(m, 3u), (uint32_t)y->lb.dl * (k / y->lb.eb));
    mitem(m, x, sct(m, 1u), y->tb, k % y->lb.eb, MM_B);
    if (lt_itcls(y->tc) != LT_TC_FLOAT) {
        lt_nvmad(w, scd(m, 0u), sct(m, 0u), sct(m, 1u), scd(m, 0u), 0u, 0u);
        fire(m, w, x, 0u);
        return;
    }
    lt_nvfmu(w, sct(m, 0u), sct(m, 0u), sct(m, 1u));
    fire(m, w, x, 0u);
    lt_nvfad(w, scd(m, 0u), scd(m, 0u), sct(m, 0u), 0u);
    fire(m, w, x, 0u);
}

static void mmul(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *xp)
{
    const lt_mtx_t *y = mshp(n);
    uint32_t        e = LT_MIDX(n->imm);
    uint8_t         g = m->gate;
    lt_nrw_t        v = *xp;
    uint64_t        w[2];

    assert(m != NULL && b != NULL);
    assert(n != NULL && xp != NULL);

    if (!width(m, b, n)) return;
    if (y != NULL && (m->w64 == 0u || b->wave != (uint32_t)y->w)) {
        hole(m, LT_W_MATWAVE, n);
        return;
    }
    if (y == NULL || e >= y->nd || !mshok(y) || !mfits(y, e)) {
        hole(m, LT_W_NOMATRIX, n);
        return;
    }
    sall(m, &v);
    m->gate = (uint8_t)LT_NV_PT;
    mvec(m, &v, y, reg(m, n->a[1]), reg(m, n->a[2]));
    mrc(m, &v, y, e);
    lt_nvmov(w, scd(m, 0u), LT_NV_RZ);
    fire(m, w, &v, 0u);
    for (uint32_t k = 0; k < y->k; k++) mstep(m, &v, y, k);
    wxbar(m, &v);
    m->gate = g;
    if (lt_itcls(y->tc) == LT_TC_FLOAT)
        lt_nvfad(w, reg(m, n->a[0]), reg(m, n->a[3]), scd(m, 0u), 0u);
    else
        lt_nvadd(w, reg(m, n->a[0]), reg(m, n->a[3]), scd(m, 0u), 0u);
    fire(m, w, &v, 0u);
}

/* ---- A fragment as the card's own tensor instruction ---- */

static void msrun(lt_nrm_t *s, uint32_t base, uint32_t n)
{
    assert(s != NULL);

    for (uint32_t k = 0; k < n; k++) {
        uint32_t x = base + k;

        if (x < LT_MAX_NVREG) s->w[x >> 6] |= 1ull << (x & 63u);
    }
}

static void fmov(lt_nmod_t *m, uint32_t d, uint32_t s)
{
    lt_nrw_t x;
    uint64_t w[2];

    assert(m != NULL);

    memset(&x, 0, sizeof x);
    msr(&x.rd, s, 1u);
    msr(&x.wr, d, 1u);
    lt_nvmov(w, d, s);
    fire(m, w, &x, 0u);
}

static int fsupp(uint32_t shp)
{
    return shp == (uint32_t)LT_FG_NV_H16816F
        || shp == (uint32_t)LT_FG_NV_T1688F;
}

/* The card proved HMMA and rejected IMMA k32 as illegal, and k16 was never
   verified, so the int8 shapes refuse by name rather than emit. */
static int fint8(uint32_t shp)
{
    return shp == (uint32_t)LT_FG_NV_I16816S
        || shp == (uint32_t)LT_FG_NV_I16832S;
}

/* The f16 accumulator packs two elements to a register, and that HMMA form
   wants on-card validation nothing has given it yet, so it refuses by name. */
static int ff16(uint32_t shp)
{
    return shp == (uint32_t)LT_FG_NV_H16816H;
}

/* Whether i begins a whole accumulator's worth of frags, consecutive and
   sharing A and B, so one instruction writes the run. */
static uint32_t fgrp(const lt_blk_t *b, uint32_t i, const lt_frag_t *x,
                     uint32_t shp)
{
    const lt_bin_t *h = &b->ins[i];

    assert(b != NULL && x != NULL);

    if (LT_MIDX(h->imm) != 0u || x->nd == 0u) return 0u;
    if (i + (uint32_t)x->nd > b->nins) return 0u;
    for (uint32_t e = 1u; e < (uint32_t)x->nd; e++) {
        const lt_bin_t *g = &b->ins[i + e];

        if (g->op != (uint8_t)LT_IR_FRAG) return 0u;
        if (LT_MSHP(g->imm) != shp || LT_MIDX(g->imm) != e) return 0u;
        if (g->a[1] != h->a[1] || g->a[2] != h->a[2]) return 0u;
    }
    return (uint32_t)x->nd;
}

static void femit(lt_nmod_t *m, uint32_t shp, uint32_t acc, uint32_t ab,
                  uint32_t bb, uint32_t nd, uint32_t nar, uint32_t nbr,
                  uint32_t dst)
{
    lt_nrw_t x;
    uint64_t w[2];

    assert(m != NULL);
    assert(fsupp(shp));

    memset(&x, 0, sizeof x);
    msrun(&x.rd, ab, nar);
    msrun(&x.rd, bb, nbr);
    msrun(&x.rd, acc, nd);
    msrun(&x.wr, dst, nd);
    if (shp == (uint32_t)LT_FG_NV_T1688F)
        lt_nvhm(w, acc, ab, bb, acc, 0u, 1u, 0u, 2u);
    else
        lt_nvhm(w, acc, ab, bb, acc, 1u, 1u, 0u, 0u);
    /* A tensor op is fixed latency, so it carries no scoreboard: the driver
       never does, and the SM faults one that does. Its result is bridged by
       stall alone, and one head stall falls short of the latency HMMA needs,
       so a dead mov adds a second. */
    fire(m, w, &x, 0u);
    fmov(m, LT_NV_RZ, LT_NV_RZ);
}

static void fgath(lt_nmod_t *m, const lt_bin_t *n, uint32_t ab, uint32_t bb,
                  uint32_t nar, uint32_t nbr)
{
    assert(m != NULL && n != NULL);

    for (uint32_t k = 0; k < nar; k++)
        fmov(m, ab + k, reg(m, n->a[1] + (int32_t)k));
    for (uint32_t k = 0; k < nbr; k++)
        fmov(m, bb + k, reg(m, n->a[2] + (int32_t)k));
}

static void frag(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n)
{
    const lt_frag_t *x   = fshp(n);
    uint32_t         shp = LT_MSHP(n->imm);
    uint32_t         e   = LT_MIDX(n->imm);
    uint32_t         i   = (uint32_t)(n - b->ins);
    uint32_t         nd, nar, nbr, acc, ab, bb, dst;

    assert(m != NULL && b != NULL && n != NULL);

    if (!width(m, b, n)) return;
    if (x == NULL || e >= (uint32_t)x->nd) { hole(m, LT_W_NOMATRIX, n); return; }
    if ((uint32_t)x->w != b->wave) { hole(m, LT_W_MATWAVE, n); return; }
    if (fint8(shp)) { hole(m, LT_W_MATI8, n); return; }
    if (ff16(shp)) { hole(m, LT_W_MATF16, n); return; }
    if (!fsupp(shp)) { hole(m, LT_W_MATLAY, n); return; }

    nd  = (uint32_t)x->nd;
    nar = frun(x, 1u);
    nbr = frun(x, 2u);
    acc = m->mbas;
    flay(acc, nd, nar, nbr, &ab, &bb);
    dst = acc;

    if (m->mlive != 0u && m->msh == (uint8_t)shp && m->mnx == (uint8_t)e) {
        fmov(m, reg(m, n->a[0]), dst + e);
        m->mnx++;
        if (m->mnx >= (uint8_t)nd) m->mlive = 0u;
        return;
    }
    if (e == 0u && fgrp(b, i, x, shp) == nd) {
        fgath(m, n, ab, bb, nar, nbr);
        for (uint32_t g = 0; g < nd; g++)
            fmov(m, acc + g, reg(m, b->ins[i + g].a[3]));
        femit(m, shp, acc, ab, bb, nd, nar, nbr, dst);
        m->mlive = 1u;
        m->msh   = (uint8_t)shp;
        m->mnx   = 1u;
        fmov(m, reg(m, n->a[0]), dst);
        return;
    }
    fgath(m, n, ab, bb, nar, nbr);
    for (uint32_t g = 0; g < nd; g++)
        fmov(m, acc + g, (g == e) ? reg(m, n->a[3]) : LT_NV_RZ);
    femit(m, shp, acc, ab, bb, nd, nar, nbr, dst);
    fmov(m, reg(m, n->a[0]), dst + e);
    m->mlive = 0u;
}

/* ---- Exec ---- */

static void bad(lt_nmod_t *m, uint16_t code, const lt_bin_t *n)
{
    assert(m != NULL && n != NULL);

    lt_wput(code, LT_EBAD, lt_irnm(n->op), n->line, m->xd, LT_MAX_NVXD);
    m->nbad++;
}

static void xpush(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && n != NULL);

    if (m->xd >= LT_MAX_NVXD) { bad(m, LT_W_NOHREG, n); return; }
    lt_nvstc(w, 2u + m->xd, LT_NV_RZ, LT_NV_RZ, 2u, LT_NV_PE, 0u);
    fire(m, w, x, 0u);
    m->xd++;
}

static void xelse(lt_nmod_t *m, const lt_nrw_t *x)
{
    uint64_t w[2];

    assert(m != NULL && x != NULL);

    lt_nvstc(w, LT_NV_P0, LT_NV_RZ, LT_NV_RZ, 2u, LT_NV_PE, 1u);
    fire(m, w, x, 0u);
    lt_nvsei(w, sct(m, 0u), LT_NV_RZ, 1u, LT_NV_P0, 1u);
    fire(m, w, x, 0u);
    lt_nvstc(w, LT_NV_PE, sct(m, 0u), LT_NV_RZ, 5u, 1u + m->xd, 0u);
    fire(m, w, x, 0u);
}

static void xec(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x)
{
    uint8_t  g = m->gate;
    uint64_t w[2];

    assert(m != NULL && n != NULL);

    m->gate = (uint8_t)LT_NV_PT;
    if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
        xpush(m, n, x);
    } else if (n->op == (uint8_t)LT_IR_ALLEXEC) {
        lt_nvstp(w, LT_NV_PE, LT_NV_RZ, LT_NV_RZ, 2u, 0u);
        fire(m, w, x, 0u);
    } else if (n->op == (uint8_t)LT_IR_ANDEXEC) {
        lt_nvstc(w, LT_NV_PE, reg(m, n->a[0]), LT_NV_RZ, 5u, LT_NV_PE, 0u);
        fire(m, w, x, 0u);
    } else if (m->xd == 0u) {
        bad(m, LT_W_EXECBAL, n);
    } else if (n->op == (uint8_t)LT_IR_ELSEEXEC) {
        xelse(m, x);
    } else {
        m->xd--;
        lt_nvstc(w, LT_NV_PE, LT_NV_RZ, LT_NV_RZ, 2u, 2u + m->xd, 0u);
        fire(m, w, x, 0u);
    }
    m->gate = g;
}

/* ---- Control ---- */

static void fixup(lt_nmod_t *m, uint32_t kind, int32_t ref)
{
    assert(m != NULL);
    assert(m->nfx <= LT_MAX_NVFIX && kind <= LT_NV_FBLA);

    if (m->nfx >= LT_MAX_NVFIX) {
        lt_wput(LT_W_FIXFULL, LT_EFULL, NULL, 0u, m->nfx, LT_MAX_NVFIX);
        m->nerr++;
        return;
    }
    m->fx[m->nfx].at   = m->clen;
    m->fx[m->nfx].lb   = ref;
    m->fx[m->nfx].kind = (uint8_t)kind;
    m->nfx++;
}

/* ---- Convergence ---- */

static void cfput(lt_nmod_t *m, uint64_t *w)
{
    lt_nrw_t x;
    uint8_t  g = m->gate;

    assert(m != NULL && w != NULL);

    memset(&x, 0, sizeof x);
    m->gate = (uint8_t)LT_NV_PT;
    fire(m, w, &x, 0u);
    m->gate = g;
}

static void bssy(lt_nmod_t *m, uint32_t r)
{
    uint64_t w[2];

    assert(m != NULL);
    assert(r < m->cf.nrg);

    fixup(m, LT_NV_FRG, (int32_t)r);
    lt_nvbsy(w, m->cf.rg[r].slot, 0);
    cfput(m, w);
}

static void bsync(lt_nmod_t *m, uint32_t r)
{
    uint64_t w[2];

    assert(m != NULL);
    assert(r < m->cf.nrg);

    m->cf.jat[r] = m->clen;
    lt_nvbsn(w, m->cf.rg[r].slot);
    cfput(m, w);
}

static void brk(lt_nmod_t *m, uint32_t via, uint32_t taken, uint32_t p)
{
    uint64_t w[2];

    assert(m != NULL);
    assert(via < m->cf.nbb && p < 8u);

    for (uint32_t i = 0; i < m->cf.nbk; i++) {
        if (m->cf.bk[i].via != via || m->cf.bk[i].taken != taken) continue;
        lt_nvbrk(w, m->cf.rg[m->cf.bk[i].rg].slot, p, 0u);
        cfput(m, w);
    }
}

static uint32_t cfat(lt_nmod_t *m, uint32_t i)
{
    lt_ncf_t *c  = &m->cf;
    uint32_t  nx = (c->cur == LT_NV_NOIX) ? 0u : c->cur + 1u;

    assert(m != NULL);
    assert(c->nbb <= LT_MAX_NVBB);

    if (nx >= c->nbb || c->bs[nx] != i) return LT_NV_NOIX;
    c->cur = nx;
    if (nx != 0u) brk(m, nx - 1u, 0u, LT_NV_PT);
    return nx;
}

static void cfhead(lt_nmod_t *m, uint32_t k)
{
    lt_ncf_t *c = &m->cf;

    assert(m != NULL);
    assert(k < c->nbb);

    c->bat[k] = m->clen;
    for (uint32_t r = 0; r < c->nrg; r++)
        if (c->rg[r].j == k) bsync(m, r);
    c->bla[k] = m->clen;
    for (uint32_t kind = 0; kind <= LT_NV_KCONT; kind++) {
        for (uint32_t r = 0; r < c->nrg; r++) {
            if (c->rg[r].at != k || c->rg[r].kind != kind) continue;
            bssy(m, r);
        }
        if (kind == LT_NV_KLOOP) c->bla[k] = m->clen;
    }
}

static void cfstub(lt_nmod_t *m)
{
    lt_ncf_t *c = &m->cf;
    uint64_t  w[2];

    assert(m != NULL);
    assert(c->nst <= LT_MAX_NVST);

    for (uint32_t s = 0; s < c->nst; s++) {
        c->sat[s] = m->clen;
        bsync(m, c->st[s].rg);
        fixup(m, LT_NV_FBLA, (int32_t)c->st[s].to);
        lt_nvbrp(w, 0, LT_NV_PT, 0u);
        cfput(m, w);
    }
}

static void cfjump(lt_nmod_t *m, int32_t lb)
{
    lt_ncf_t *c = &m->cf;

    assert(m != NULL);
    assert(c->cur < c->nbb);

    if (c->rd[c->cur] != LT_NV_NOIX)
        fixup(m, LT_NV_FST, (int32_t)c->rd[c->cur]);
    else if (c->back[c->cur] != 0u)
        fixup(m, LT_NV_FBLA, (int32_t)c->tgt[c->cur]);
    else
        fixup(m, LT_NV_FLBL, lb);
}

static void ctrl(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                 const lt_nrw_t *x)
{
    int      cx = (n->op == (uint8_t)LT_IR_BRX);
    int      cc = (n->op != (uint8_t)LT_IR_BR);
    int32_t  lb = (cc && !cx) ? n->a[1] : n->a[0];
    uint8_t  g  = m->gate;
    uint64_t w[2];

    assert(m != NULL && b != NULL && n != NULL);

    if (lb < 0 || (uint32_t)lb >= b->nlbl) { hole(m, LT_W_NOSLOT, n); return; }

    m->gate = (uint8_t)LT_NV_PT;
    if (cx) {
        lt_nvstc(w, LT_NV_P0, LT_NV_RZ, LT_NV_RZ, 2u, LT_NV_PE, 1u);
        fire(m, w, x, 0u);
    } else if (cc) {
        lt_nvstp(w, 0u, reg(m, n->a[0]), LT_NV_RZ, 5u, 0u);
        fire(m, w, x, 0u);
    }
    brk(m, m->cf.cur, 1u, cc ? LT_NV_P0 : LT_NV_PT);
    drain(m);
    cfjump(m, lb);
    lt_nvbrp(w, 0, cc ? LT_NV_P0 : LT_NV_PT, 0u);
    fire(m, w, x, 0u);
    m->gate = g;
}

static int rndok(lt_nmod_t *m, const lt_bin_t *n)
{
    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return 1;
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) return 1;
    if (rndop(n->op)) return 1;
    lt_wput(LT_W_NORND, LT_EHOLE, lt_rmnm(LT_CRND(n->imm)), n->line,
            n->op, n->ty);
    m->nerr++;
    return 0;
}

static void tail(lt_nmod_t *m, const lt_bin_t *n, const lt_nrw_t *x)
{
    uint8_t  g = m->gate;
    uint64_t w[2];

    assert(m != NULL && n != NULL && x != NULL);

    m->gate = (uint8_t)LT_NV_PT;
    switch (n->op) {
    case LT_IR_NOP:  break;
    case LT_IR_WAIT: drain(m); break;
    case LT_IR_BAR:
        lt_nvsyn(w);
        drain(m);
        fire(m, w, x, 0u);
        break;
    case LT_IR_FENCE: {
        uint32_t sc = 0u;

        if (!mbord(n)) break;
        if (!mbscp(m, n, &sc)) break;
        lt_nvmbr(w, sc);
        drain(m);
        fire(m, w, x, 0u);
        break;
    }
    case LT_IR_EXIT:
    case LT_IR_RET:
        drain(m);
        lt_nvexit(w);
        fire(m, w, x, 0u);
        break;
    case LT_IR_TRAP:
        drain(m);
        lt_nvbpt(w);
        fire(m, w, x, 0u);
        break;
    case LT_IR_CALL:
        lt_wput(LT_W_NOCALL, LT_EBAD, lt_irnm(n->op), n->line, n->op,
                n->ty);
        m->nbad++;
        break;
    default:
        hole(m, LT_W_NOOP, n);
        break;
    }
    m->gate = g;
}

static void stepy(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *xp)
{
    lt_nrw_t x = *xp;

    assert(m != NULL && b != NULL && n != NULL);
    assert(xp != NULL);

    switch (n->op) {
    case LT_IR_BR:
    case LT_IR_BRC:
    case LT_IR_BRCU:
    case LT_IR_BRX:   ctrl(m, b, n, &x);  break;
    case LT_IR_PUSHEXEC: case LT_IR_POPEXEC: case LT_IR_ANDEXEC:
    case LT_IR_ELSEEXEC: case LT_IR_ALLEXEC: xec(m, n, &x); break;
    default:          tail(m, n, &x);     break;
    }
}

static void stepx(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n,
                  const lt_nrw_t *xp)
{
    lt_nrw_t x = *xp;

    assert(m != NULL && b != NULL && n != NULL);

    switch (n->op) {
    case LT_IR_CONST: konst(m, b, n, &x); break;
    case LT_IR_ARG:   karg(m, b, n, &x);  break;
    case LT_IR_SREG:  ksreg(m, b, n, &x); break;
    case LT_IR_MOV:   kmov(m, b, n, &x);  break;
    case LT_IR_LOAD:  case LT_IR_STORE: case LT_IR_SLOAD:
    case LT_IR_SSTORE: case LT_IR_LLOAD: case LT_IR_LSTORE:
    case LT_IR_GLOAD: case LT_IR_GSTORE: mem(m, b, n, &x); break;
    case LT_IR_IADD: case LT_IR_ISUB:
    case LT_IR_INEG:  arith(m, b, n, &x); break;
    case LT_IR_IMUL:
    case LT_IR_IMULH: kmul(m, b, n, &x);  break;
    case LT_IR_IDIV: case LT_IR_IREM: divmod(m, b, n, &x); break;
    case LT_IR_FDIV:  kdiv(m, b, n, &x);  break;
    case LT_IR_FLDEXP: case LT_IR_FFREXPM: case LT_IR_FFREXPE:
        fmth(m, b, n, &x); break;
    case LT_IR_BAND: case LT_IR_BOR: case LT_IR_BXOR:
    case LT_IR_BNOT: case LT_IR_BPERM: bits(m, b, n, &x); break;
    case LT_IR_BSHL: case LT_IR_BSHR:
    case LT_IR_BSAR:  shift(m, b, n, &x); break;
    case LT_IR_BPOPC: case LT_IR_BCLZ:
    case LT_IR_BBREV: bitun(m, b, n, &x); break;
    case LT_IR_IMIN: case LT_IR_IMAX:
    case LT_IR_FMIN: case LT_IR_FMAX: mnmx(m, b, n, &x); break;
    case LT_IR_CMP:   kcmp(m, b, n, &x);  break;
    case LT_IR_CVT:   kcvt(m, b, n, &x);  break;
    case LT_IR_FSAT: case LT_IR_FFTZ:
    case LT_IR_FADD: case LT_IR_FSUB: case LT_IR_FMUL: case LT_IR_FMA:
    case LT_IR_FNEG: case LT_IR_FABS: fpu(m, b, n, &x); break;
    case LT_IR_READEXEC:
    case LT_IR_BALLOT:
    case LT_IR_VANY: case LT_IR_VALL:
    case LT_IR_SHUFFLE: case LT_IR_READLANE:
    case LT_IR_SHFLOWN:
    case LT_IR_READFRST: lane(m, b, n, &x); break;
    case LT_IR_LPERM:  lprm(m, b, n, &x); break;
    case LT_IR_FCLASS: fcls(m, n, &x); break;
    case LT_IR_FMINNUM: case LT_IR_FMAXNUM: fnum(m, n, &x); break;
    case LT_IR_REDADD: case LT_IR_REDAND: case LT_IR_REDOR:
    case LT_IR_REDXOR: case LT_IR_REDMIN:
    case LT_IR_REDMAX: fold(m, b, n, &x); break;
    case LT_IR_ATOMADD: case LT_IR_ATOMAND: case LT_IR_ATOMOR:
    case LT_IR_ATOMXOR: case LT_IR_ATOMMIN: case LT_IR_ATOMMAX:
    case LT_IR_ATOMXCH: case LT_IR_ATOMCAS: atom(m, b, n, &x); break;
    case LT_IR_FRCP: case LT_IR_FSQRT: case LT_IR_FLOG2:
    case LT_IR_FEXP2: case LT_IR_FSIN:
    case LT_IR_FCOS:  case LT_IR_FTANH: mufu(m, b, n, &x); break;
    case LT_IR_FFLOOR: case LT_IR_FCEIL: case LT_IR_FROUND:
    case LT_IR_FTRUNC: frnd(m, b, n, &x); break;
    case LT_IR_SEL:   ksel(m, b, n, &x);  break;
    case LT_IR_MATMUL: mmul(m, b, n, &x); break;
    case LT_IR_FRAG:  frag(m, b, n); break;
    default:          stepy(m, b, n, &x); break;
    }
}

static void step(lt_nmod_t *m, const lt_blk_t *b, const lt_bin_t *n)
{
    lt_nrw_t x;

    assert(m != NULL && b != NULL && n != NULL);

    if (!rndok(m, n)) return;
    rwof(m, b, n, &x);
    if (half(n->ty) != 0 && isflt(n->op) != 0)
        hstep(m, b, n, &x, half(n->ty));
    else
        stepx(m, b, n, &x);
}

/* ---- Labels ---- */

static void mark(lt_nmod_t *m, const lt_blk_t *b, uint32_t at)
{
    assert(m != NULL && b != NULL);
    assert(b->nlbl <= LT_MAX_BLBL);

    for (uint32_t l = 0; l < b->nlbl; l++) {
        if (b->lbl[l].at < 0 || (uint32_t)b->lbl[l].at != at) continue;
        m->lat[l] = m->clen;
        drain(m);
    }
}

static int64_t dest(const lt_nmod_t *m, const lt_nfx_t *f)
{
    uint32_t r = (f->lb < 0) ? LT_MAX_NVRG : (uint32_t)f->lb;

    assert(m != NULL && f != NULL);

    switch (f->kind) {
    case LT_NV_FLBL: return r < LT_MAX_BLBL ? (int64_t)m->lat[r] : -1;
    case LT_NV_FRG:  return r < m->cf.nrg ? (int64_t)m->cf.jat[r] + 16 : -1;
    case LT_NV_FST:  return r < m->cf.nst ? (int64_t)m->cf.sat[r] : -1;
    case LT_NV_FBLA: return r < m->cf.nbb ? (int64_t)m->cf.bla[r] : -1;
    default:         return -1;
    }
}

static void patch(lt_nmod_t *m)
{
    uint64_t w[2];

    assert(m != NULL);
    assert(m->nfx <= LT_MAX_NVFIX);

    for (uint32_t k = 0; k < m->nfx; k++) {
        uint32_t at = m->fx[k].at;
        int64_t  to = dest(m, &m->fx[k]);
        int64_t  rl;

        if (at + 16u > m->clen || to < 0) continue;
        rl = (to - (int64_t)at - 16) / 4;
        memcpy(w, m->code + at, 16u);
        if (m->fx[k].kind == (uint8_t)LT_NV_FRG)
            lt_nvput(w, 63u, 34u, (uint64_t)rl & (uint64_t)0x3FFFFFFF);
        else
            lt_nvput(w, 81u, 34u, (uint64_t)rl & (uint64_t)0xFFFFFFFFFFFF);
        memcpy(m->code + at, w, 16u);
    }
}

/* ---- Lanes a branch could skip ---- */

static int islane(uint32_t op)
{
    return op < lt_ir_opn && lt_ir_ops[op].cls == LT_IC_LANE;
}

static int span(const lt_blk_t *b, uint32_t i, uint32_t *lo, uint32_t *hi)
{
    const lt_bin_t *n = &b->ins[i];
    int32_t         l, t;

    assert(b != NULL && lo != NULL && hi != NULL);
    assert(b->nlbl <= LT_MAX_BLBL);

    if ((lt_ir_ops[n->op].flags & LT_IF_LABEL) == 0u || n->na == 0u) return 0;
    l = n->a[n->na - 1u];
    if (l < 0 || (uint32_t)l >= b->nlbl) return 0;
    t = b->lbl[l].at;
    if (t < 0) return 0;
    *lo = ((uint32_t)t < i) ? (uint32_t)t : i + 1u;
    *hi = ((uint32_t)t < i) ? i : (uint32_t)t;
    return 1;
}

static int leaves(const lt_blk_t *b, uint32_t lo, uint32_t hi)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t k = lo; k < hi && k < b->nins; k++) {
        uint32_t a, z;

        if (!span(b, k, &a, &z)) continue;
        if (a < lo || z > hi) return 1;
    }
    return 0;
}

static int quits(const lt_blk_t *b, uint32_t lo, uint32_t hi)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t k = lo; k < hi && k < b->nins; k++) {
        uint32_t op = b->ins[k].op;

        if (op == (uint32_t)LT_IR_EXIT || op == (uint32_t)LT_IR_RET) return 1;
    }
    return 0;
}

static int wleak(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++) {
        uint32_t lo, hi;

        if ((lt_ir_ops[b->ins[i].op].flags & LT_IF_UNIF) != 0u) continue;
        if (!span(b, i, &lo, &hi)) continue;
        if (quits(b, lo, hi)) return 1;
    }
    return 0;
}

static int lanesk(const lt_blk_t *b)
{
    int any = 0;

    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++)
        if (islane(b->ins[i].op)) any = 1;
    if (!any) return 0;

    for (uint32_t i = 0; i < b->nins; i++) {
        uint32_t lo, hi;

        if (!span(b, i, &lo, &hi)) continue;
        if ((lt_ir_ops[b->ins[i].op].flags & LT_IF_UNIF) != 0u) continue;
        for (uint32_t k = lo; k < hi && k < b->nins; k++)
            if (islane(b->ins[k].op)) return 1;
        if (leaves(b, lo, hi)) return 1;
    }
    return 0;
}

/* ---- What a wave of sixty-four costs the block ---- */

static int wants(const lt_blk_t *b, int folds)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];

        if (islane(n->op)) return 1;
        if (folds != 0) continue;
        if (n->op == (uint8_t)LT_IR_SREG
            && n->imm == (int64_t)LT_SR_LANE) return 1;
    }
    return 0;
}

static int hasbar(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)LT_IR_BAR) return 1;
    return 0;
}

static void wvset(lt_nmod_t *m, const lt_blk_t *b)
{
    assert(m != NULL && b != NULL);
    assert(b->smem <= LT_MAX_NVCODE);

    m->pack = ((lt_copt() & LT_OF_REGPACK) != 0u && fbank(b) == 0u) ? 1u : 0u;
    m->smax = 0u;
    m->sbas = 0u;
    m->wbas = LT_NV_W0;
    m->rbas = LT_NV_NSCR;
    m->rtop = LT_MAX_NVREG;
    m->mreg = 0u;
    m->mbas = 0u;
    m->mlive = 0u;
    m->w64  = 0u;
    m->bofs = 0u;
    m->scb  = 0u;
    m->k.wave = b->wave;
    m->k.mthr = 1024u;
    m->k.smem = b->smem;
    if (m->pack != 0u) { m->rbas = 0u; m->rtop = LT_MAX_NVREG - LT_NV_NSCR; }
    m->mreg = fbank(b);
    if (m->mreg != 0u) {
        uint32_t a = fbalg(b);

        m->mbas = (m->rtop - m->mreg) & ~(a - 1u);
        m->rtop = m->mbas;
    }
    if (b->wave != 64u || !wants(b, 0)) return;

    m->w64  = 1u;
    m->rbas = LT_NV_NSCR + LT_NV_NW;
    if (m->pack != 0u) { m->rbas = 0u; m->rtop -= LT_NV_NW; }
    if (!wants(b, 1)) return;

    m->bofs = (uint8_t)(hasbar(b) ? 1u : 0u);
    m->scb  = (b->smem + 15u) & ~15u;
    m->k.smem = m->scb + (hasmm(b) ? 2u : 1u) * MM_B;
    m->k.mthr = (LT_NV_NBARH - m->bofs) * 64u;
}

/* ---- Entry ---- */

void
lt_nini(lt_nmod_t *m, const char *name, uint32_t np)
{
    assert(m != NULL && name != NULL);
    assert(np <= LT_MAX_NVPRM);

    memset(m, 0, sizeof *m);
    m->k.name = name;
    m->k.np   = np;
    for (uint32_t i = 0; i < np; i++) m->k.psz[i] = 8u;
}

static lt_res_t
nchk(const lt_nmod_t *m, const lt_blk_t *b)
{
    assert(m != NULL);
    assert(b != NULL);

    if (b->nins >= LT_NV_NOIX || b->nval >= LT_NV_NOIX)
        return LT_WHY(LT_W_TOOIDX, LT_EHOLE, NULL, 0u,
                      (b->nins > b->nval) ? b->nins : b->nval, LT_NV_NOIX);
    if (lt_bdef(b) != LT_OK) return LT_EHOLE;
    if (lanesk(b)) return LT_WHY(LT_W_LANEDIV, LT_EHOLE, NULL, 0u, 0u, 0u);
    if (m->w64 != 0u && wleak(b))
        return LT_WHY(LT_W_WAVEQUIT, LT_EHOLE, NULL, 0u, b->wave, 0u);
    return LT_OK;
}

static void nregs(lt_nmod_t *m)
{
    assert(m != NULL);

    if (m->pack != 0u) m->nreg = m->sbas + m->smax;
    if (m->mreg != 0u && m->mbas + m->mreg > m->nreg) m->nreg = m->mbas + m->mreg;
    m->k.nreg = m->nreg + 2u;
}

lt_res_t
lt_nemit(lt_nmod_t *m, const lt_blk_t *b)
{
    uint64_t w[2];
    lt_res_t rc;

    assert(m != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    m->clen   = 0u;
    m->nerr   = 0u;
    m->nbad   = 0u;
    m->nfx    = 0u;
    m->xd     = 0u;
    m->gate   = (uint8_t)LT_NV_PT;
    m->hasx   = 0u;
    m->k.lmem = b->lmem;
    m->pend = 0u;
    wvset(m, b);
    memset(m->bkd, 0, sizeof m->bkd);
    memset(m->lat, 0, sizeof m->lat);
    rc = nchk(m, b);
    if (rc != LT_OK) return rc;
    if (plan(m, b) != LT_OK) return LT_EFULL;
    rc = lt_nvcf(&m->cf, b);
    if (rc != LT_OK) return rc;

    for (uint32_t i = 0; i < b->nins; i++)
        if (lt_ir_ops[b->ins[i].op].cls == LT_IC_EXEC
            || b->ins[i].op == (uint8_t)LT_IR_BRX) m->hasx = 1u;
    if (m->hasx != 0u) {
        lt_nvstp(w, LT_NV_PE, LT_NV_RZ, LT_NV_RZ, 2u, 0u);
        put(m, w);
        m->gate = (uint8_t)LT_NV_PE;
    }
    if (m->w64 != 0u) wvpro(m);

    for (uint32_t i = 0; i < b->nins; i++) {
        uint32_t k = cfat(m, i);

        mark(m, b, i);
        if (k != LT_NV_NOIX) cfhead(m, k);
        step(m, b, &b->ins[i]);
    }
    mark(m, b, b->nins);
    if (m->xd != 0u) {
        lt_wput(LT_W_EXECBAL, LT_EBAD, NULL, 0u, m->xd, 0u);
        m->nbad++;
    }

    lt_nvexit(w);
    put(m, w);
    lt_nvbra(w, -4);
    put(m, w);
    cfstub(m);
    while (m->clen < 128u) { lt_nvnop(w); put(m, w); }
    patch(m);

    nregs(m);
    if (m->nbad != 0u) return LT_EBAD;
    return m->nerr != 0u ? LT_EHOLE : LT_OK;
}
