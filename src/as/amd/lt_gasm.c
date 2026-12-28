/*
 * lt_gasm.c — one line of AMDGCN text into the words it names.
 *
 * The parser is the printer read backwards over the same table, and what
 * comes out is checked by decoding it again: bytes that would read back as
 * another instruction are refused rather than written. Every field the
 * format names has to be stated, because a bit nobody mentioned is a bit
 * somebody guessed.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_gas.h"
#include "lt_why.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define TOKW LT_MAX_GTOKW

typedef struct {
    char     t[LT_MAX_GTOK][TOKW];
    uint32_t n;
    int      big;
} tok_t;

static char LAST[TOKW];

static const char *hold(const char *s)
{
    uint32_t k = 0u;

    assert(s != NULL);
    assert(TOKW > 1u);

    for (; k < TOKW - 1u && s[k] != 0; k++) LAST[k] = s[k];
    LAST[k] = 0;
    return LAST;
}

/* ---- Tokens ---- */

static void keep(tok_t *k, const char *s, uint32_t n)
{
    assert(k != NULL && s != NULL);
    assert(n <= TOKW);

    if (n == 0u || n >= TOKW || k->n >= LT_MAX_GTOK) return;
    memcpy(k->t[k->n], s, n);
    k->t[k->n][n] = '\0';
    k->n++;
}

static uint32_t split(tok_t *k, const char *ln)
{
    char     cur[TOKW];
    uint32_t w = 0u;

    assert(k != NULL && ln != NULL);
    assert(TOKW > 1u);

    k->n   = 0u;
    k->big = 0;
    for (uint32_t p = 0; p < LT_MAX_GLINE && ln[p] != '\0'; p++) {
        char c = ln[p];

        if (c == '/' && ln[p + 1u] == '/') break;
        if (c == ' ' || c == '\t' || c == ',' || c == '\r' || c == '\n') {
            keep(k, cur, w);
            w = 0u;
            continue;
        }
        if (w < TOKW - 1u) cur[w++] = c;
        else k->big = 1;
    }
    keep(k, cur, w);
    return k->n;
}

static int litnum(const char *s, uint32_t *v)
{
    uint64_t a = 0u;
    uint32_t p = 0u;
    int      hex = 0;

    assert(s != NULL && v != NULL);
    assert(TOKW > 2u);

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { hex = 1; p = 2u; }
    if (s[p] == '\0') return 0;
    for (; p < TOKW && s[p] != '\0'; p++) {
        char     c = s[p];
        uint32_t d;

        if (c >= '0' && c <= '9')              d = (uint32_t)(c - '0');
        else if (hex && c >= 'a' && c <= 'f')  d = (uint32_t)(c - 'a') + 10u;
        else if (hex && c >= 'A' && c <= 'F')  d = (uint32_t)(c - 'A') + 10u;
        else return 0;
        a = a * (hex ? 16u : 10u) + d;
        if (a > 0xFFFFFFFFull) return 0;
    }
    *v = (uint32_t)a;
    return 1;
}

/* ---- The entry a mnemonic lands on ---- */

static const lt_gi_t *find(const char *mn, const char *fm, lt_gtgt_t t,
                           uint32_t *nhit)
{
    const lt_gi_t *hit = NULL;

    assert(mn != NULL && nhit != NULL);
    assert(t < LT_G_COUNT);

    *nhit = 0u;
    for (uint32_t k = 0; k < lt_gcn_insn; k++) {
        const lt_gi_t *g = &lt_gcn_ins[k];

        if ((uint32_t)t < g->lo || (uint32_t)t > g->hi) continue;
        if (strcmp(g->mnem, mn) != 0) continue;
        if (fm != NULL && strcmp(g->fmt, fm) != 0) continue;
        if (hit == NULL) hit = g;
        (*nhit)++;
    }
    return hit;
}

static lt_res_t phead(lt_inst_t *o, const lt_gfmt_t **fp, const char *s,
                      lt_gtgt_t t)
{
    char           mn[TOKW];
    const char    *fm = NULL;
    const char    *at = strchr(s, '@');
    const lt_gi_t *e;
    uint32_t       nhit = 0u;

    assert(o != NULL && fp != NULL && s != NULL);
    assert(t < LT_G_COUNT);

    if (at != NULL) {
        if ((size_t)(at - s) >= TOKW) return LT_W0(LT_W_BADSYN, LT_EBAD);
        memcpy(mn, s, (size_t)(at - s));
        mn[at - s] = '\0';
        fm = at + 1;
        s  = mn;
    }
    e = find(s, fm, t, &nhit);
    if (e == NULL) return LT_W1(LT_W_NOMNEM, LT_EHOLE, hold(s));
    if (nhit > 1u)
        return LT_WHY(LT_W_BADSYN, LT_EBAD, hold(s), 0u, nhit, 0u);
    *fp = lt_gafmt(e->fmt, t);
    if (*fp == NULL) return LT_W1(LT_W_NOMNEM, LT_EHOLE, e->fmt);

    o->mnem  = e->mnem;
    o->fmt   = (*fp)->name;
    o->op    = e->op;
    o->flags = e->flags;
    o->len   = (*fp)->ndw;
    return LT_OK;
}

/* ---- One name=value ---- */

static lt_res_t pone(lt_inst_t *o, const lt_gfmt_t *f, const char *s,
                     uint32_t *hlit, lt_gtgt_t t)
{
    const char *eq = strchr(s, '=');
    char        nm[TOKW];
    uint32_t    v = 0u;

    assert(o != NULL && f != NULL && s != NULL);
    assert(hlit != NULL && t < LT_G_COUNT);

    if (eq == NULL || (size_t)(eq - s) >= TOKW)
        return LT_W1(LT_W_BADSYN, LT_EBAD, f->name);
    memcpy(nm, s, (size_t)(eq - s));
    nm[eq - s] = '\0';

    for (uint32_t k = 0; k < f->nfld; k++) {
        const lt_gfld_t *x = &lt_gcn_fld[f->fbase + k];
        uint32_t         w = (uint32_t)(x->hi - x->lo + 1u);

        if (x->id >= LT_GF_COUNT || strcmp(lt_gcn_fnm[x->id], nm) != 0) continue;
        if (x->id == (uint8_t)LT_GF_OP)
            return LT_W1(LT_W_BADSYN, LT_EBAD, hold(nm));
        if (lt_gaop(&v, x->id, w, eq + 1, t) != LT_OK)
            return LT_W1(LT_W_BADSYN, LT_EBAD, lt_gcn_fnm[x->id]);
        if (w < 32u && (v >> w) != 0u)
            return LT_WHY(LT_W_FLDWIDE, LT_EBAD, lt_gcn_fnm[x->id], 0u, w, v);
        o->f[x->id] = v;
        lt_gset(o, x->id);
        return LT_OK;
    }
    if (strcmp(nm, "lit") == 0 && litnum(eq + 1, &v)) {
        o->lit = v;
        *hlit  = 1u;
        return LT_OK;
    }
    return LT_W1(LT_W_NOFIELD, LT_EBAD, hold(nm));
}

static lt_res_t pmiss(lt_inst_t *o, const lt_gfmt_t *f, uint32_t hlit)
{
    uint32_t want;

    assert(o != NULL && f != NULL);
    assert(f->nfld <= LT_GF_COUNT);

    for (uint32_t k = 0; k < f->nfld; k++) {
        const lt_gfld_t *x = &lt_gcn_fld[f->fbase + k];

        if (x->id >= LT_GF_COUNT || x->id == (uint8_t)LT_GF_OP) continue;
        if (!lt_ghas(o, (lt_gfid_t)x->id))
            return LT_W1(LT_W_BADSYN, LT_EBAD, lt_gcn_fnm[x->id]);
    }
    o->f[LT_GF_OP] = o->op;
    lt_gset(o, (uint32_t)LT_GF_OP);
    if ((o->flags & LT_F_REL) != 0u)
        o->simm = (int32_t)(int16_t)(o->f[LT_GF_SIMM] & 0xFFFFu);

    want = lt_gxlit(f, o);
    if (want != hlit) return LT_W1(LT_W_BADSYN, LT_EBAD, "lit");
    o->len = f->ndw + want;
    return LT_OK;
}

int
lt_gabl(const char *ln)
{
    tok_t k;

    assert(ln != NULL);
    assert(LT_MAX_GTOK > 0u);

    return split(&k, ln) == 0u;
}

lt_res_t
lt_gapa(lt_inst_t *o, const char *ln, lt_gtgt_t t)
{
    const lt_gfmt_t *f = NULL;
    tok_t            k;
    uint32_t         hlit = 0u;
    lt_res_t         rc;

    assert(o != NULL && ln != NULL);
    assert(t < LT_G_COUNT);

    memset(o, 0, sizeof *o);
    if (t == LT_G_UNK) return LT_W0(LT_W_BADTGT, LT_EISA);
    if (split(&k, ln) == 0u || k.big != 0) return LT_W0(LT_W_BADSYN, LT_EBAD);
    rc = phead(o, &f, k.t[0], t);
    if (rc != LT_OK) return rc;

    for (uint32_t at = 1u; at < k.n; at++) {
        rc = pone(o, f, k.t[at], &hlit, t);
        if (rc != LT_OK) return rc;
    }
    return pmiss(o, f, hlit);
}

/* ---- Encode ---- */

static void wr(uint32_t *w, uint32_t hi, uint32_t lo, uint32_t v)
{
    assert(w != NULL);
    assert(hi >= lo && hi < LT_MAX_GWORD * 32u);

    for (uint32_t b = lo; b <= hi; b++)
        w[b / 32u] |= ((v >> (b - lo)) & 1u) << (b % 32u);
}

static lt_res_t pack(uint32_t *w, uint32_t *n, const lt_inst_t *i,
                     lt_gtgt_t t, int cov)
{
    const lt_gfmt_t *f = lt_gafmt(i->fmt, t);

    assert(w != NULL && n != NULL && i != NULL);
    assert(t < LT_G_COUNT);

    if (f == NULL) return LT_W1(LT_W_NOMNEM, LT_EHOLE, i->mnem);
    for (uint32_t k = 0; k < LT_MAX_GWORD; k++) w[k] = 0u;
    w[0] = cov ? f->mask : f->sig;

    for (uint32_t k = 0; k < f->nfld; k++) {
        const lt_gfld_t *x = &lt_gcn_fld[f->fbase + k];
        uint32_t         b = (uint32_t)(x->hi - x->lo + 1u);

        if (x->id >= LT_GF_COUNT) continue;
        if (!lt_ghas(i, (lt_gfid_t)x->id)) continue;
        if (!cov && b < 32u && (i->f[x->id] >> b) != 0u)
            return LT_WHY(LT_W_FLDWIDE, LT_EBAD, lt_gcn_fnm[x->id], 0u, b,
                          i->f[x->id]);
        wr(w, x->hi, x->lo, cov ? 0xFFFFFFFFu : i->f[x->id]);
    }
    *n = f->ndw;
    if (lt_gxlit(f, i) != 0u) {
        w[f->ndw] = cov ? 0xFFFFFFFFu : i->lit;
        *n = f->ndw + 1u;
    }
    return LT_OK;
}

/* ---- What the bytes say they are ---- */

static lt_res_t recheck(const uint32_t *w, uint32_t n, const lt_inst_t *i,
                        lt_gtgt_t t)
{
    lt_inst_t back;

    assert(w != NULL && i != NULL);
    assert(n > 0u && t < LT_G_COUNT);

    if (lt_gdec(&back, w, n, t) != LT_OK)
        return LT_W1(LT_W_NODECODE, LT_EHOLE, i->mnem);
    if (strcmp(back.mnem, i->mnem) != 0)
        return LT_WHY(LT_W_BADSYN, LT_EBAD, i->mnem, 0u, back.op, i->op);
    if (back.len != n)
        return LT_WHY(LT_W_BADLEN, LT_EBAD, i->mnem, 0u, back.len, n);
    if (back.lit != i->lit)
        return LT_WHY(LT_W_BADSYN, LT_EBAD, "lit", 0u, back.lit, i->lit);
    for (uint32_t k = 0; k < (uint32_t)LT_GF_COUNT; k++) {
        if (!lt_ghas(i, (lt_gfid_t)k)) continue;
        if (back.f[k] == i->f[k]) continue;
        return LT_WHY(LT_W_BADSYN, LT_EBAD, lt_gcn_fnm[k], 0u, back.f[k],
                      i->f[k]);
    }
    return LT_OK;
}

lt_res_t
lt_gaen(uint32_t *w, uint32_t *n, const lt_inst_t *i, lt_gtgt_t t)
{
    lt_res_t rc;

    assert(w != NULL && n != NULL && i != NULL);
    assert(t < LT_G_COUNT);

    rc = pack(w, n, i, t, 0);
    if (rc != LT_OK) return rc;
    return recheck(w, *n, i, t);
}

lt_res_t
lt_gacv(uint32_t *w, uint32_t *n, const lt_inst_t *i, lt_gtgt_t t)
{
    assert(w != NULL && n != NULL && i != NULL);
    assert(t < LT_G_COUNT);

    return pack(w, n, i, t, 1);
}

lt_res_t
lt_gasm(uint32_t *w, uint32_t *n, const char *ln, lt_gtgt_t t)
{
    lt_inst_t i;
    lt_res_t  rc;

    assert(w != NULL && n != NULL && ln != NULL);
    assert(t < LT_G_COUNT);

    rc = lt_gapa(&i, ln, t);
    if (rc != LT_OK) return rc;
    return lt_gaen(w, n, &i, t);
}
