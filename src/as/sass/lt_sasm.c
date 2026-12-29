/*
 * lt_sasm.c — one line of SASS text into the hundred and twenty-eight bits
 * it names.
 *
 * The parser is the printer read backwards, over the same table, and the
 * encoder writes exactly the bits src/fe/sass reads back. Every field the
 * entry names has to be stated and so does the scheduling control, because
 * a bit nobody mentioned is a bit somebody guessed.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_sas.h"
#include "lt_why.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define TOKW  32u

typedef struct {
    char     t[LT_MAX_STOK][TOKW];
    uint32_t n;
} tok_t;

/* ---- Tokens ---- */

static void keep(tok_t *k, const char *s, uint32_t n)
{
    assert(k != NULL && s != NULL);
    assert(n <= TOKW);

    if (n == 0u || n >= TOKW || k->n >= LT_MAX_STOK) return;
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

    k->n = 0u;
    for (uint32_t p = 0; p < LT_MAX_SLINE && ln[p] != '\0'; p++) {
        char c = ln[p];

        if (c == '/' && ln[p + 1u] == '/') break;
        if (c == ' ' || c == '\t' || c == ',' || c == '\r' || c == '\n'
            || c == '{' || c == '}') {
            keep(k, cur, w);
            w = 0u;
            if (c == '{' || c == '}') keep(k, &c, 1u);
            continue;
        }
        if (w < TOKW - 1u) cur[w++] = c;
    }
    keep(k, cur, w);
    return k->n;
}

/* ---- Numbers ---- */

static int isnum(const char *s, uint64_t *v)
{
    uint64_t a = 0u;
    uint32_t p = 0u;
    int      hex = 0;

    assert(s != NULL && v != NULL);
    assert(TOKW > 2u);

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { hex = 1; p = 2u; }
    if (s[p] == '\0') return 0;
    for (; p < TOKW && s[p] != '\0'; p++) {
        char c = s[p];
        uint32_t d;

        if (c >= '0' && c <= '9')      d = (uint32_t)(c - '0');
        else if (hex && c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a') + 10u;
        else if (hex && c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A') + 10u;
        else return 0;
        a = a * (hex ? 16u : 10u) + d;
    }
    *v = a;
    return 1;
}

static int ishex(const char *s, uint64_t *v)
{
    char t[TOKW];
    int  k;

    assert(s != NULL && v != NULL);
    assert(TOKW > 3u);

    k = snprintf(t, sizeof t, "0x%s", s);
    if (k <= 0 || (size_t)k >= sizeof t) return 0;
    return isnum(t, v);
}

static int sfxnum(const char *s, const char *pfx, uint64_t *v)
{
    size_t n = strlen(pfx);

    assert(s != NULL && pfx != NULL && v != NULL);
    assert(n < TOKW);

    if (strncmp(s, pfx, n) != 0) return 0;
    if (s[n] < '0' || s[n] > '9') return 0;
    return isnum(s + n, v);
}

/* ---- A field's value ---- */

static int pfile(lt_svk_t k, const char *pfx, const char *s, uint64_t *v)
{
    assert(pfx != NULL && s != NULL && v != NULL);
    assert(k < LT_SV_COUNT);

    if (lt_svsnm[k] != NULL && strcmp(s, lt_svsnm[k]) == 0) {
        *v = lt_svsnt[k];
        return 1;
    }
    return sfxnum(s, pfx, v);
}

static int pval(const char *mn, uint32_t f, const char *s, uint64_t *v)
{
    lt_svk_t k = lt_svkd(mn, f);

    assert(s != NULL && v != NULL);
    assert(f < (uint32_t)LT_SN_COUNT);

    switch (k) {
    case LT_SV_REG:   if (pfile(k, "R", s, v))  return 1; break;
    case LT_SV_UREG:  if (pfile(k, "UR", s, v)) return 1; break;
    case LT_SV_PRED:  if (pfile(k, "P", s, v))  return 1; break;
    case LT_SV_UPRED: if (pfile(k, "UP", s, v)) return 1; break;
    case LT_SV_NAMED:
        if (lt_svfv(mn, f, s, v)) return 1;
        break;
    case LT_SV_NONE:
    case LT_SV_NUM:
    case LT_SV_UNNAMED:
    case LT_SV_COUNT:
    default:
        break;
    }
    return isnum(s, v);
}

/* ---- A slot ---- */

static int pcb(lt_ssrc_t *o, const char *s)
{
    char     a[TOKW], b[TOKW];
    uint64_t v;
    int      k;

    assert(o != NULL && s != NULL);
    assert(TOKW > 8u);

    k = sscanf(s, "c[%15[^]]][%15[^]]]", a, b);
    if (k != 2) return 0;
    if (!isnum(b, &v)) return 0;
    o->cbo = (uint32_t)v;
    if (sfxnum(a, "UR", &v)) {
        const char *pl = strchr(a, '+');

        if (pl == NULL) return 0;
        o->cx  = 1u;
        o->reg = (uint32_t)v;
        if (!isnum(pl + 1, &v)) return 0;
    } else if (!isnum(a, &v)) {
        return 0;
    }
    o->cbi = (uint32_t)v;
    return 1;
}

static int popnd(lt_ssrc_t *o, const char *s, lt_skind_t want)
{
    char     body[TOKW];
    uint64_t v;
    size_t   n;

    assert(o != NULL && s != NULL);
    assert(want < LT_SK_COUNT);

    memset(o, 0, sizeof *o);
    o->kind = want;
    if (*s == '-') { o->neg = 1u; s++; }
    n = strlen(s);
    if (n >= 2u && s[0] == '|' && s[n - 1u] == '|') {
        o->abs = 1u;
        if (n - 2u >= TOKW) return 0;
        memcpy(body, s + 1, n - 2u);
        body[n - 2u] = '\0';
        s = body;
        n -= 2u;
    }
    if (n > 3u && s[n - 3u] == '.' && s[n - 2u] == 's'
        && s[n - 1u] >= '0' && s[n - 1u] <= '3') {
        o->swz = (uint8_t)(s[n - 1u] - '0');
        if (n - 3u >= TOKW) return 0;
        memmove(body, s, n - 3u);
        body[n - 3u] = '\0';
        s = body;
        n -= 3u;
    }
    if (want == LT_SK_UREG && n > 3u && strcmp(s + n - 3u, ".cx") == 0) {
        if (n - 3u >= TOKW) return 0;
        memmove(body, s, n - 3u);
        body[n - 3u] = '\0';
        s = body;
        o->cx = 1u;
    }
    switch (want) {
    case LT_SK_REG:
        if (!pfile(LT_SV_REG, "R", s, &v)) return 0;
        o->reg = (uint32_t)v;
        return 1;
    case LT_SK_UREG:
        if (!pfile(LT_SV_UREG, "UR", s, &v)) return 0;
        o->reg = (uint32_t)v;
        return 1;
    case LT_SK_IMM:
        if (o->neg != 0u || o->abs != 0u || o->swz != 0u) return 0;
        if (!isnum(s, &v)) return 0;
        o->imm = (uint32_t)v;
        return 1;
    case LT_SK_CB:
        return pcb(o, s);
    case LT_SK_NONE:
    case LT_SK_COUNT:
    default:
        return 0;
    }
}

/* ---- The entry a mnemonic lands on ---- */

typedef struct {
    char     mn[TOKW];
    int      hasf;
    uint32_t form;
    int      haso;
    uint32_t op;
} mkey_t;

static int mkey(mkey_t *k, const char *s)
{
    char     pc[TOKW];
    uint64_t v;
    uint32_t w = 0u, n = 0u;
    int      first = 1;

    assert(k != NULL && s != NULL);
    assert(TOKW > 4u);

    k->hasf = 0; k->haso = 0; k->form = 0u; k->op = 0u;
    for (uint32_t p = 0; p <= TOKW; p++) {
        char c = (p < TOKW) ? s[p] : '\0';

        if (c != '.' && c != '\0') {
            if (n < TOKW - 1u) pc[n++] = c;
            continue;
        }
        pc[n] = '\0';
        if (first) { memcpy(k->mn, pc, (size_t)n + 1u); w = n; first = 0; }
        else if (pc[0] == 'f' && isnum(pc + 1, &v) && v < 8u) {
            k->hasf = 1; k->form = (uint32_t)v;
        } else if (pc[0] == 'o' && ishex(pc + 1, &v) && v < 0x1000u) {
            k->haso = 1; k->op = (uint32_t)v;
        } else {
            return 0;
        }
        n = 0u;
        if (c == '\0') break;
    }
    return w != 0u;
}

static const lt_si_t *find(const mkey_t *k, lt_stgt_t sm, uint32_t *nhit)
{
    const lt_si_t *hit = NULL;

    assert(k != NULL && nhit != NULL);
    assert(lt_sinsn > 0u);

    *nhit = 0u;
    for (uint32_t j = 0; j < lt_sinsn; j++) {
        const lt_si_t *g = &lt_sins[j];

        if (strcmp(g->mnem, k->mn) != 0) continue;
        if ((uint32_t)sm < g->lo || (uint32_t)sm > g->hi) continue;
        if ((g->fixed == 0u) != (k->hasf != 0)) continue;
        if (g->fixed == 0u && ((g->forms >> k->form) & 1u) == 0u) continue;
        if (k->haso && (uint32_t)g->op != k->op) continue;
        if (hit == NULL) hit = g;
        (*nhit)++;
    }
    return hit;
}

/* ---- The slots a form fills ---- */

static uint32_t slots(const lt_si_t *e, uint32_t form, lt_skind_t *kd,
                      uint8_t *si, uint8_t *ph)
{
    lt_sform_t fm = lt_sform[form & 7u];
    uint32_t   n  = 0u;
    lt_skind_t k[3];
    uint8_t    w[3];

    assert(e != NULL && kd != NULL && si != NULL);
    assert(form < 8u && ph != NULL);

    for (uint32_t j = 0; j < 3u; j++) { k[j] = LT_SK_NONE; w[j] = 0u; }
    if ((e->srcs & 1u) != 0u) { k[0] = LT_SK_REG; w[0] = 0u; }
    if (fm.bsrc < 3u && ((e->srcs >> fm.bsrc) & 1u) != 0u) {
        k[fm.bsrc] = fm.bkind; w[fm.bsrc] = 1u;
    }
    if (fm.csrc < 3u && ((e->srcs >> fm.csrc) & 1u) != 0u) {
        k[fm.csrc] = LT_SK_REG; w[fm.csrc] = 2u;
    }
    for (uint32_t j = 0; j < 3u; j++) {
        if (k[j] == LT_SK_NONE) continue;
        kd[n] = k[j]; si[n] = (uint8_t)j; ph[n] = w[j]; n++;
    }
    return n;
}

/* ---- Parse ---- */

static lt_res_t pone(lt_sinst_t *o, const lt_si_t *e, const tok_t *k,
                     uint32_t at, uint8_t *seen)
{
    const char *s = k->t[at];
    const char *eq = strchr(s, '=');
    char        nm[TOKW];
    uint64_t    v;

    assert(o != NULL && e != NULL && k != NULL && seen != NULL);
    assert(at < k->n);

    if (eq == NULL || (size_t)(eq - s) >= TOKW)
        return LT_W1(LT_W_BADSYN, LT_EBAD, e->mnem);
    memcpy(nm, s, (size_t)(eq - s));
    nm[eq - s] = '\0';
    for (uint32_t j = 0; j < e->fcnt; j++) {
        const lt_sfld_t f = lt_sfld[e->fbase + j];

        if (f.id >= LT_SN_COUNT || strcmp(lt_sfnm[f.id], nm) != 0) continue;
        if (!pval(e->mnem, f.id, eq + 1, &v))
            return LT_WHY(LT_W_BADSYN, LT_EBAD, lt_sfnm[f.id], at, 0u, 0u);
        o->f[f.id]  = v;
        o->on[f.id] = 1u;
        seen[f.id]  = 1u;
        return LT_OK;
    }
    return LT_WHY(LT_W_NOFIELD, LT_EBAD, e->mnem, at, 0u, 0u);
}

static lt_res_t pmiss(const lt_si_t *e, const uint8_t *seen, int ctl)
{
    assert(e != NULL && seen != NULL);
    assert(lt_scomn <= e->fcnt);

    for (uint32_t j = 0; j < lt_sctln; j++)
        if (seen[lt_sctlf[j]] == 0u)
            return LT_W1(LT_W_NOCTL, LT_EBAD, lt_sfnm[lt_sctlf[j]]);
    if (ctl == 0) return LT_W1(LT_W_NOCTL, LT_EBAD, e->mnem);
    for (uint32_t j = lt_scomn; j < e->fcnt; j++) {
        const lt_sfld_t f = lt_sfld[e->fbase + j];

        if (f.id < LT_SN_COUNT && seen[f.id] == 0u)
            return LT_W1(LT_W_BADSYN, LT_EBAD, lt_sfnm[f.id]);
    }
    return LT_OK;
}

static lt_res_t phead(lt_sinst_t *o, const lt_si_t **ep, const tok_t *k,
                      lt_stgt_t sm)
{
    const char *s = k->t[0];
    mkey_t      mk;
    uint64_t    v;
    uint32_t    nhit;

    assert(o != NULL && ep != NULL && k != NULL);
    assert(k->n >= 2u);

    if (s[0] != '@') return LT_W0(LT_W_BADSYN, LT_EBAD);
    s++;
    if (*s == '!') { o->f[lt_snotf] = 1u; s++; }
    o->on[lt_snotf] = 1u;
    if (!pval(NULL, lt_sprdf, s, &v)) return LT_W0(LT_W_BADSYN, LT_EBAD);
    o->f[lt_sprdf]  = v;
    o->on[lt_sprdf] = 1u;

    if (!mkey(&mk, k->t[1])) return LT_W0(LT_W_BADSYN, LT_EBAD);
    *ep = find(&mk, sm, &nhit);
    if (*ep == NULL) return LT_W1(LT_W_NOMNEM, LT_EHOLE, k->t[1]);
    if (nhit > 1u) return LT_WHY(LT_W_BADSYN, LT_EBAD, k->t[1], 0u, nhit, 0u);
    o->form = (*ep)->fixed != 0u ? (uint32_t)(((*ep)->op >> 9) & 7u) : mk.form;
    o->op   = (*ep)->fixed != 0u ? (uint32_t)(*ep)->op
                                 : ((uint32_t)(*ep)->op | (o->form << 9));
    o->mnem  = (*ep)->mnem;
    o->flags = (*ep)->flags;
    return LT_OK;
}

int
lt_sabl(const char *ln)
{
    tok_t k;

    assert(ln != NULL);
    assert(LT_MAX_STOK > 0u);

    return split(&k, ln) == 0u;
}

lt_res_t
lt_sapa(lt_sinst_t *o, const char *ln, lt_stgt_t sm)
{
    uint8_t        seen[LT_SN_COUNT];
    lt_skind_t     kd[3];
    uint8_t        sl[3], ph[3];
    tok_t          k;
    const lt_si_t *e = NULL;
    uint32_t       ns = 0u, no = 0u, at;
    int            ctl = 0, fld = 0;
    lt_res_t       rc;

    assert(o != NULL && ln != NULL);
    assert(sm < LT_S_COUNT);

    memset(o, 0, sizeof *o);
    memset(seen, 0, sizeof seen);
    if (sm == LT_S_UNK) return LT_W0(LT_W_BADTGT, LT_EISA);
    if (split(&k, ln) < 2u) return LT_W0(LT_W_BADSYN, LT_EBAD);
    rc = phead(o, &e, &k, sm);
    if (rc != LT_OK) return rc;
    if (e->fixed == 0u) ns = slots(e, o->form, kd, sl, ph);

    for (at = 2u; at < k.n; at++) {
        const char *s = k.t[at];

        if (strcmp(s, "{") == 0) { ctl = 1; continue; }
        if (strcmp(s, "}") == 0) { ctl = 2; continue; }
        if (strchr(s, '=') != NULL) {
            fld = 1;
            rc = pone(o, e, &k, at, seen);
            if (rc != LT_OK) return rc;
            continue;
        }
        if (fld != 0 || ctl != 0 || no >= ns)
            return LT_WHY(LT_W_BADSYN, LT_EBAD, e->mnem, at, 0u, 0u);
        if (!popnd(&o->src[sl[no]], s, kd[no]))
            return LT_WHY(LT_W_BADSYN, LT_EBAD, e->mnem, at, 0u, 0u);
        no++;
    }
    if (no != ns) return LT_WHY(LT_W_BADSYN, LT_EBAD, e->mnem, no, ns, 0u);
    return pmiss(e, seen, ctl == 2);
}

/* ---- Encode ---- */

static void wr(uint64_t *lo, uint64_t *hi, uint32_t h, uint32_t l, uint64_t v)
{
    uint32_t w = h - l + 1u;

    assert(lo != NULL && hi != NULL);
    assert(h < 128u && h >= l && w <= 64u);

    if (w < 64u) v &= (1ull << w) - 1ull;
    if (l >= 64u) { *hi |= v << (l - 64u); return; }
    *lo |= v << l;
    if (h >= 64u) *hi |= v >> (64u - l);
}

static lt_res_t wslot(uint64_t *lo, uint64_t *hi, uint32_t j,
                      const lt_ssrc_t *s, uint32_t mods)
{
    const lt_sslot_t *sc = &lt_sslot[mods == 2u ? 1u : 0u][j];

    assert(lo != NULL && hi != NULL && s != NULL);
    assert(j < 3u);

    switch (s->kind) {
    case LT_SK_REG:
        if ((sc->has & LT_SS_REG) != 0u) wr(lo, hi, sc->reg.hi, sc->reg.lo, s->reg);
        break;
    case LT_SK_IMM:
        if ((sc->has & LT_SS_IMM) != 0u) wr(lo, hi, sc->imm.hi, sc->imm.lo, s->imm);
        break;
    case LT_SK_CB:
        if ((sc->has & LT_SS_CBO) != 0u) wr(lo, hi, sc->cbo.hi, sc->cbo.lo, s->cbo);
        if ((sc->has & LT_SS_CBI) != 0u) wr(lo, hi, sc->cbi.hi, sc->cbi.lo, s->cbi);
        if ((sc->has & LT_SS_CX) != 0u)  wr(lo, hi, sc->cx, sc->cx, s->cx);
        if (s->cx != 0u && (sc->has & LT_SS_UR) != 0u)
            wr(lo, hi, sc->ur.hi, sc->ur.lo, s->reg);
        break;
    case LT_SK_UREG:
        if ((sc->has & LT_SS_UR) != 0u) wr(lo, hi, sc->ur.hi, sc->ur.lo, s->reg);
        if ((sc->has & LT_SS_CX) != 0u) wr(lo, hi, sc->cx, sc->cx, s->cx);
        break;
    case LT_SK_NONE:
    case LT_SK_COUNT:
    default:
        return LT_OK;
    }
    if (mods == 3u) {
        if (j == 1u && s->kind != LT_SK_IMM) wr(lo, hi, sc->neg, sc->neg, s->neg);
        return LT_OK;
    }
    if (mods != 0u && s->kind != LT_SK_IMM) {
        if ((sc->has & LT_SS_NEG) != 0u) wr(lo, hi, sc->neg, sc->neg, s->neg);
        if ((sc->has & LT_SS_ABS) != 0u) wr(lo, hi, sc->abs, sc->abs, s->abs);
        if ((sc->has & LT_SS_SWZ) != 0u)
            wr(lo, hi, sc->swz.hi, sc->swz.lo, s->swz);
    }
    return LT_OK;
}

static lt_res_t pack(uint64_t *lo, uint64_t *hi, const lt_sinst_t *i,
                     lt_stgt_t sm, int cov)
{
    const lt_si_t *e;
    lt_ssrc_t      all;
    lt_skind_t     kd[3];
    uint8_t        sl[3], ph[3];
    uint32_t       ns;

    assert(lo != NULL && hi != NULL && i != NULL);
    assert(sm < LT_S_COUNT);

    *lo = 0u; *hi = 0u;
    e = lt_sent(i->op, sm);
    if (e == NULL) return LT_WHY(LT_W_NODECODE, LT_EHOLE, NULL, 0u, i->op, 0u);
    wr(lo, hi, 11u, 0u, cov ? ~0ull : i->op);

    for (uint32_t j = 0; j < e->fcnt; j++) {
        const lt_sfld_t f = lt_sfld[e->fbase + j];
        uint32_t        w;

        if (f.id >= LT_SN_COUNT || i->on[f.id] == 0u) continue;
        w = (uint32_t)f.hi - f.lo + 1u;
        if (!cov && w < 64u && (i->f[f.id] >> w) != 0u)
            return LT_WHY(LT_W_FLDWIDE, LT_EBAD, lt_sfnm[f.id], 0u, w,
                          (uint32_t)i->f[f.id]);
        wr(lo, hi, f.hi, f.lo, cov ? ~0ull : i->f[f.id]);
    }
    if (e->fixed != 0u) return LT_OK;

    ns = slots(e, i->form, kd, sl, ph);
    for (uint32_t j = 0; j < ns; j++) {
        const lt_ssrc_t *v = &i->src[sl[j]];
        lt_res_t         rc;

        if (cov) {
            memset(&all, 0, sizeof all);
            all.kind = v->kind;
            all.reg = ~0u; all.imm = ~0u; all.cbo = ~0u; all.cbi = ~0u;
            all.neg = 1u; all.abs = 1u; all.swz = 3u; all.cx = v->cx;
            v = &all;
        }
        rc = wslot(lo, hi, ph[j], v, e->mods);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}

lt_res_t
lt_saen(uint64_t *lo, uint64_t *hi, const lt_sinst_t *i, lt_stgt_t sm)
{
    assert(lo != NULL && hi != NULL && i != NULL);
    assert(sm < LT_S_COUNT);

    return pack(lo, hi, i, sm, 0);
}

lt_res_t
lt_sacv(uint64_t *lo, uint64_t *hi, const lt_sinst_t *i, lt_stgt_t sm)
{
    assert(lo != NULL && hi != NULL && i != NULL);
    assert(sm < LT_S_COUNT);

    return pack(lo, hi, i, sm, 1);
}

lt_res_t
lt_sasm(uint64_t *lo, uint64_t *hi, const char *ln, lt_stgt_t sm)
{
    lt_sinst_t i;
    lt_res_t   rc;

    assert(lo != NULL && hi != NULL && ln != NULL);
    assert(sm < LT_S_COUNT);

    rc = lt_sapa(&i, ln, sm);
    if (rc != LT_OK) return rc;
    return lt_saen(lo, hi, &i, sm);
}
