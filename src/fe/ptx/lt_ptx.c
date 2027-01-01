/*
 * lt_ptx.c — PTX lexer and module structure.
 *
 * Reads a .ptx text and reports its version, target and the kernels it
 * declares. Every byte of it is untrusted.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_ptx.h"
#include "lt_why.h"
#include <stddef.h>
#include <string.h>
#include <assert.h>

/* ---- Character classes ---- */

static int is_sp(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static int is_dig(char c)
{
    return c >= '0' && c <= '9';
}

static int is_alp(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

/* An identifier may carry dots, because an opcode is ld.global.f32. */
static int is_idc(char c)
{
    return is_alp(c) || is_dig(c) || c == '.' || c == '$';
}

static int is_numc(char c)
{
    return is_dig(c) || is_alp(c) || c == '.' || c == '+' || c == '-';
}

/* ---- Lexer ---- */

void
lt_plini(lt_plex_t *lx, const char *text, uint32_t size)
{
    assert(lx != NULL);
    assert(text != NULL || size == 0);

    lx->text = text;
    lx->size = size;
    lx->pos  = 0;
    lx->line = 1;
}

static void skip(lt_plex_t *lx)
{
    while (lx->pos < lx->size) {
        char c = lx->text[lx->pos];

        if (c == '\n') { lx->line++; lx->pos++; continue; }
        if (is_sp(c))  { lx->pos++; continue; }

        if (c == '/' && lx->pos + 1 < lx->size && lx->text[lx->pos + 1] == '/') {
            while (lx->pos < lx->size && lx->text[lx->pos] != '\n') lx->pos++;
            continue;
        }
        if (c == '/' && lx->pos + 1 < lx->size && lx->text[lx->pos + 1] == '*') {
            lx->pos += 2;
            while (lx->pos + 1 < lx->size &&
                   !(lx->text[lx->pos] == '*' && lx->text[lx->pos + 1] == '/')) {
                if (lx->text[lx->pos] == '\n') lx->line++;
                lx->pos++;
            }
            lx->pos = (lx->pos + 2 <= lx->size) ? lx->pos + 2 : lx->size;
            continue;
        }
        return;
    }
}

typedef enum { CC_IDENT, CC_NUM } lt_ccls_t;

static int in_cls(char c, lt_ccls_t k)
{
    switch (k) {
    case CC_IDENT: return is_idc(c);
    case CC_NUM:   return is_numc(c);
    default:       return 0;
    }
}

static void span(lt_plex_t *lx, lt_ptk_t *t, lt_pkind_t k,
                 uint32_t start, lt_ccls_t cc)
{
    while (lx->pos < lx->size && in_cls(lx->text[lx->pos], cc)) lx->pos++;
    t->kind = k;
    t->s    = lx->text + start;
    t->n    = lx->pos - start;
}

/* A state space in an opcode can carry a sub-qualifier, as in
   cvta.shared::cta.u64. A label has no dot, so its own colon is never taken
   for one. */
/* per ptx-isa-full 9.7.9.20 */
static void quals(lt_plex_t *lx, lt_ptk_t *t)
{
    const char *s = t->s;

    assert(lx != NULL && t != NULL);
    assert(t->kind == LT_P_IDENT);

    if (memchr(s, '.', t->n) == NULL) return;
    for (uint32_t k = 0u; k < LT_MAX_PMOD; k++) {
        if (lx->pos + 2u >= lx->size || lx->text[lx->pos] != ':'
            || lx->text[lx->pos + 1u] != ':' || !is_alp(lx->text[lx->pos + 2u]))
            return;
        lx->pos += 2u;
        span(lx, t, LT_P_IDENT, (uint32_t)(s - lx->text), CC_IDENT);
    }
}

lt_res_t
lt_ptok(lt_plex_t *lx, lt_ptk_t *t)
{
    assert(lx != NULL);
    assert(t != NULL);

    skip(lx);

    t->line = lx->line;
    t->s    = lx->text + lx->pos;
    t->n    = 0;

    if (lx->pos >= lx->size) { t->kind = LT_P_END; return LT_OK; }

    uint32_t start = lx->pos;
    char     c     = lx->text[start];

    if (c == '.' && start + 1 < lx->size && is_alp(lx->text[start + 1])) {
        lx->pos++;
        span(lx, t, LT_P_DIR, start, CC_IDENT);
        return LT_OK;
    }
    if (c == '%') {
        lx->pos++;
        span(lx, t, LT_P_REG, start, CC_IDENT);
        return LT_OK;
    }
    if (c == '$') {
        lx->pos++;
        span(lx, t, LT_P_LABEL, start, CC_IDENT);
        return LT_OK;
    }
    if (is_alp(c)) {
        span(lx, t, LT_P_IDENT, start, CC_IDENT);
        quals(lx, t);
        return LT_OK;
    }
    if (is_dig(c) || (c == '-' && start + 1 < lx->size && is_dig(lx->text[start + 1]))) {
        lx->pos++;
        span(lx, t, LT_P_NUM, start, CC_NUM);
        return LT_OK;
    }
    if (strchr("(){}[],;:<>@=+-!*&|^~/?", c) != NULL) {
        lx->pos++;
        t->kind = LT_P_PUNCT;
        t->n    = 1;
        return LT_OK;
    }

    lx->pos++;
    t->kind = LT_P_BAD;
    t->n    = 1;
    return LT_EBAD;
}

int
lt_peq(const lt_ptk_t *t, const char *lit)
{
    assert(t != NULL);
    assert(lit != NULL);

    size_t n = strlen(lit);
    return t->n == (uint32_t)n && memcmp(t->s, lit, n) == 0;
}

/* ---- Module ---- */

static lt_res_t tok_u64(const lt_ptk_t *t, uint64_t *out);
static lt_res_t litbad(const lt_ptk_t *t);

static lt_res_t tok_u32(const lt_ptk_t *t, uint32_t *out)
{
    uint64_t v;
    lt_res_t r;

    assert(t != NULL);
    assert(out != NULL);

    *out = 0u;
    r = tok_u64(t, &v);
    if (r != LT_OK)      return r;
    if (v > 0xFFFFFFFFu) return litbad(t);
    *out = (uint32_t)v;
    return LT_OK;
}

static void tok_cpy(char *dst, uint32_t cap, const lt_ptk_t *t)
{
    uint32_t n = t->n;
    if (n > cap - 1u) n = cap - 1u;
    memcpy(dst, t->s, n);
    dst[n] = '\0';
}

/* "8.0" arrives as one number token. */
static lt_res_t ver_of(lt_pmod_t *m, const lt_ptk_t *t)
{
    uint32_t i = 0;
    lt_res_t r;

    assert(m != NULL);
    assert(t != NULL);

    r = tok_u32(t, &m->vmaj);
    if (r != LT_OK) return r;
    while (i < t->n && t->s[i] != '.') i++;
    if (i + 1 < t->n) {
        lt_ptk_t f = { LT_P_NUM, t->s + i + 1, t->n - i - 1, t->line };
        return tok_u32(&f, &m->vmin);
    }
    return LT_OK;
}

static uint32_t dir_bits(const lt_ptk_t *t)
{
    uint32_t i = t->n;
    uint32_t v = 0, m = 1;

    while (i > 0u && is_dig(t->s[i - 1u])) {
        v += (uint32_t)(t->s[i - 1u] - '0') * m;
        m *= 10u;
        i--;
    }
    return (i > 1u && (v == 8u || v == 16u || v == 32u || v == 64u)) ? v : 0u;
}

static lt_res_t psyn(uint32_t line)
{
    return LT_WHY(LT_W_BADSYN, LT_EBAD, NULL, line, 0u, 0u);
}

static lt_res_t pgrp(lt_plex_t *lx)
{
    lt_ptk_t t;
    uint32_t d = 1u;

    assert(lx != NULL);
    assert(lx->pos <= lx->size);

    for (uint32_t k = 0; k < LT_MAX_PGTOK; k++) {
        if (lt_ptok(lx, &t) != LT_OK) return psyn(lx->line);
        if (t.kind == LT_P_END)       return psyn(t.line);
        if (t.kind != LT_P_PUNCT)     continue;
        if (t.s[0] == '(') d++;
        if (t.s[0] == ')' && --d == 0u) return LT_OK;
    }
    return psyn(lx->line);
}

/* per ptx-isa-full 11.2.2 */
static lt_res_t pfnnm(lt_plex_t *lx, lt_ptk_t *t, lt_plex_t *ret)
{
    lt_plex_t at;

    assert(lx != NULL && ret != NULL);
    assert(t != NULL);

    ret->text = NULL;

    for (uint32_t k = 0; k < LT_MAX_PLEAD; k++) {
        at = *lx;
        if (lt_ptok(lx, t) != LT_OK) return psyn(lx->line);
        if (t->kind == LT_P_IDENT)   return LT_OK;
        if (t->kind == LT_P_DIR)     continue;
        if (t->kind != LT_P_PUNCT || t->s[0] != '(') break;
        *ret = at;
        if (pgrp(lx) != LT_OK) return psyn(lx->line);
    }
    return psyn(t->line);
}

/* per ptx-isa-full 11.4 */
static const char *const PTUNE[] = {
    ".maxnreg", ".maxntid", ".reqntid", ".minnctapersm", ".maxnctapersm",
    ".noreturn", ".pragma", ".abi_preserve", ".abi_preserve_control",
    ".attribute"
};

static int is_tune(const lt_ptk_t *t)
{
    assert(t != NULL);
    assert(t->kind == LT_P_DIR);

    for (uint32_t i = 0; i < sizeof PTUNE / sizeof PTUNE[0]; i++)
        if (lt_peq(t, PTUNE[i])) return 1;
    return 0;
}

static lt_res_t ptune(lt_plex_t *lx)
{
    lt_ptk_t  t;
    lt_plex_t at;
    uint32_t  seen = 0u;

    assert(lx != NULL);
    assert(lx->pos <= lx->size);

    for (uint32_t k = 0; k < LT_MAX_PGTOK; k++) {
        at = *lx;
        if (lt_ptok(lx, &t) != LT_OK) return psyn(lx->line);
        if (t.kind == LT_P_DIR && is_tune(&t)) { seen = 1u; continue; }
        if (seen != 0u && t.kind == LT_P_NUM) continue;
        if (seen != 0u && t.kind == LT_P_PUNCT && t.s[0] == ',') continue;
        if (seen != 0u && t.kind == LT_P_PUNCT && t.s[0] == '(') {
            if (pgrp(lx) != LT_OK) return psyn(lx->line);
            continue;
        }
        *lx = at;
        return LT_OK;
    }
    return psyn(lx->line);
}

static lt_res_t pone(lt_pfn_t *fn, const lt_ptk_t *t, uint32_t *want)
{
    assert(fn != NULL && t != NULL);
    assert(want != NULL);

    if (t->kind == LT_P_DIR && (lt_peq(t, ".param") || lt_peq(t, ".reg"))) {
        if (fn->nparam >= LT_MAX_PPARM) return LT_EFULL;
        fn->pnm[fn->nparam] = NULL;
        fn->pnn[fn->nparam] = 0u;
        fn->psz[fn->nparam] = 0u;
        fn->preg[fn->nparam] = (uint8_t)lt_peq(t, ".reg");
        fn->nparam++;
        *want = 1u;
        return LT_OK;
    }
    if (*want == 0u) return LT_OK;

    if (t->kind == LT_P_DIR) {
        uint32_t w = dir_bits(t);

        if (w != 0u) fn->psz[fn->nparam - 1u] = w / 8u;
    } else if (t->kind == LT_P_NUM && *want == 2u) {
        uint32_t c;
        lt_res_t r = tok_u32(t, &c);

        if (r != LT_OK) return r;
        if (c > 0u && fn->psz[fn->nparam - 1u] > 0xFFFFFFFFu / c)
            return litbad(t);
        if (c > 0u) fn->psz[fn->nparam - 1u] *= c;
    } else if (t->kind == LT_P_IDENT || t->kind == LT_P_REG) {
        fn->pnm[fn->nparam - 1u] = t->s;
        fn->pnn[fn->nparam - 1u] = t->n;
        *want = 2u;
    } else if (t->kind == LT_P_PUNCT && t->s[0] != '[' && t->s[0] != ']') {
        *want = 0u;
    }
    return LT_OK;
}

static lt_res_t params(lt_plex_t *lx, lt_pfn_t *fn)
{
    lt_ptk_t  t;
    lt_plex_t at;
    uint32_t  depth = 0;
    uint32_t  want  = 0;

    assert(lx != NULL);
    assert(fn != NULL);

    for (uint32_t k = 0; k < LT_MAX_PLEAD; k++) {
        at = *lx;
        if (lt_ptok(lx, &t) != LT_OK) return psyn(lx->line);
        if (t.kind == LT_P_PUNCT && t.s[0] == '(') { depth = 1u; break; }
        if (t.kind == LT_P_END || t.kind == LT_P_DIR) { *lx = at; return LT_OK; }
        if (t.kind == LT_P_PUNCT && (t.s[0] == '{' || t.s[0] == ';')) {
            *lx = at;
            return LT_OK;
        }
    }
    if (depth == 0u) return psyn(lx->line);

    for (uint32_t k = 0; k < LT_MAX_PGTOK; k++) {
        if (lt_ptok(lx, &t) != LT_OK) return psyn(lx->line);
        if (t.kind == LT_P_END) return psyn(t.line);

        if (t.kind == LT_P_PUNCT && t.s[0] == '(') { depth++; continue; }
        if (t.kind == LT_P_PUNCT && t.s[0] == ')') {
            if (--depth == 0u) return LT_OK;
            continue;
        }
        if (pone(fn, &t, &want) != LT_OK)
            return LT_WHY(LT_W_PRMFULL, LT_EFULL, fn->name, t.line,
                          fn->nparam, LT_MAX_PPARM);
    }
    return psyn(lx->line);
}

static lt_res_t body(lt_plex_t *lx, lt_pfn_t *fn)
{
    lt_ptk_t t;
    uint32_t depth = 0;

    assert(lx != NULL);
    assert(fn != NULL);

    for (uint32_t k = 0; k < LT_MAX_PEL; k++) {
        if (lt_ptok(lx, &t) != LT_OK) return psyn(lx->line);
        if (t.kind == LT_P_END) return psyn(t.line);

        if (t.kind == LT_P_PUNCT && t.s[0] == '{') {
            if (depth == 0) { fn->bpos = lx->pos; fn->bline = lx->line; }
            depth++;
            continue;
        }
        if (t.kind == LT_P_PUNCT && t.s[0] == '}') {
            if (depth == 0) return psyn(t.line);
            if (--depth == 0) return LT_OK;
        }
    }
    return psyn(lx->line);
}

static lt_res_t pret(lt_plex_t *lx, lt_pfn_t *fn)
{
    lt_res_t rc;

    assert(lx != NULL && fn != NULL);
    assert(fn->nparam == 0u);

    if (lx->text == NULL) return LT_OK;
    rc = params(lx, fn);
    if (rc != LT_OK) return rc;

    fn->nret = fn->nparam;
    fn->rnm  = fn->pnm[0];
    fn->rnn  = fn->pnn[0];
    fn->rsz  = fn->psz[0];
    fn->rreg = fn->preg[0];
    fn->nparam = 0u;
    return LT_OK;
}

static lt_res_t entfn(lt_pmod_t *m, lt_plex_t *lx, int entry)
{
    lt_ptk_t  t;
    lt_plex_t ret;
    lt_pfn_t *fn;
    lt_res_t  rc;

    assert(m != NULL);
    assert(lx != NULL);

    if (m->nfn >= LT_MAX_PFN)
        return LT_WHY(LT_W_FNFULL, LT_EFULL, NULL, lx->line, m->nfn,
                      LT_MAX_PFN);

    rc = pfnnm(lx, &t, &ret);
    if (rc != LT_OK) return rc;

    fn = &m->fns[m->nfn];
    memset(fn, 0, sizeof *fn);
    fn->entry  = (uint8_t)(entry ? 1 : 0);
    fn->line   = t.line;
    fn->nm     = t.s;
    fn->nmn    = t.n;
    tok_cpy(fn->name, sizeof fn->name, &t);

    rc = pret(&ret, fn);
    if (rc != LT_OK) return rc;
    rc = params(lx, fn);
    if (rc != LT_OK) return rc;
    rc = ptune(lx);
    if (rc != LT_OK) return rc;
    {
        lt_plex_t at = *lx;

        if (lt_ptok(lx, &t) != LT_OK) return psyn(lx->line);
        *lx = at;
        if (t.kind != LT_P_PUNCT || t.s[0] != '{') return LT_OK;
    }
    rc = body(lx, fn);
    if (rc != LT_OK) return rc;

    m->nfn++;
    return LT_OK;
}

static int is_fn(const lt_ptk_t *t)
{
    return lt_peq(t, ".entry") || lt_peq(t, ".func");
}

static int is_hdr(const lt_ptk_t *t)
{
    return is_fn(t) || lt_peq(t, ".version") || lt_peq(t, ".target")
        || lt_peq(t, ".address_size");
}

static lt_res_t mdecl(lt_pmod_t *m, lt_plex_t *lx, const lt_plex_t *at,
                      uint32_t *sol)
{
    lt_plex_t b4;
    lt_ptk_t  t;
    uint32_t  adr = 0u;

    assert(m != NULL && lx != NULL);
    assert(at != NULL && sol != NULL);

    *lx  = *at;
    *sol = 0u;
    for (uint32_t k = 0; k < LT_MAX_PDTOK; k++) {
        b4 = *lx;
        if (lt_ptok(lx, &t) != LT_OK) return psyn(lx->line);
        if (t.kind == LT_P_END || (k != 0u && is_fn(&t))) {
            *lx  = b4;
            *sol = 1u;
            return LT_OK;
        }
        if (lt_peq(&t, ".shared") || lt_peq(&t, ".local")
            || lt_peq(&t, ".global")) adr = 1u;
        if (t.kind == LT_P_PUNCT && t.s[0] == '=') {
            while (lx->pos < lx->size && lx->text[lx->pos] != ';') {
                if (lx->text[lx->pos] == '\n') lx->line++;
                lx->pos++;
            }
            if (lx->pos < lx->size) lx->pos++;
            *sol = 1u;
            if (adr == 0u) return LT_OK;
            if (m->ndcl >= LT_MAX_PDCL)
                return LT_WHY(LT_W_TOOSYM, LT_EFULL, NULL, at->line, m->ndcl,
                              LT_MAX_PDCL);
            m->dpos[m->ndcl] = at->pos;
            m->dln[m->ndcl]  = at->line;
            m->ndcl++;
            return LT_OK;
        }
        if (t.kind != LT_P_PUNCT || t.s[0] != ';') continue;
        *sol = 1u;
        if (adr == 0u) return LT_OK;
        if (m->ndcl >= LT_MAX_PDCL)
            return LT_WHY(LT_W_TOOSYM, LT_EFULL, NULL, at->line, m->ndcl,
                          LT_MAX_PDCL);
        m->dpos[m->ndcl] = at->pos;
        m->dln[m->ndcl]  = at->line;
        m->ndcl++;
        return LT_OK;
    }
    return LT_OK;
}

lt_res_t
lt_pmod(lt_pmod_t *m, const char *text, uint32_t size)
{
    assert(m != NULL);
    assert(text != NULL || size == 0);

    memset(m, 0, offsetof(lt_pmod_t, fns));
    m->text = text;
    m->size = size;

    lt_plex_t lx, at;
    lt_ptk_t  t;
    uint32_t  sol = 1u;

    lt_plini(&lx, text, size);

    for (uint32_t k = 0; k < LT_MAX_PEL; k++) {
        at = lx;
        if (lt_ptok(&lx, &t) != LT_OK) return psyn(lx.line);
        if (t.kind == LT_P_END)  break;
        if (t.kind == LT_P_PUNCT && t.s[0] == ';') sol = 1u;
        if (t.kind != LT_P_DIR)  continue;

        if (sol != 0u && !is_hdr(&t)) {
            lt_res_t r3 = mdecl(m, &lx, &at, &sol);

            if (r3 != LT_OK) return r3;
            continue;
        }

        if (lt_peq(&t, ".version")) {
            if (lt_ptok(&lx, &t) != LT_OK || t.kind != LT_P_NUM)
                return psyn(lx.line);
            if (ver_of(m, &t) != LT_OK) return psyn(t.line);
            continue;
        }
        if (lt_peq(&t, ".target")) {
            if (lt_ptok(&lx, &t) != LT_OK || t.kind != LT_P_IDENT)
                return psyn(lx.line);
            tok_cpy(m->target, sizeof m->target, &t);
            continue;
        }
        if (lt_peq(&t, ".address_size")) {
            if (lt_ptok(&lx, &t) != LT_OK || t.kind != LT_P_NUM)
                return psyn(lx.line);
            if (tok_u32(&t, &m->abits) != LT_OK) return psyn(t.line);
            continue;
        }
        if (lt_peq(&t, ".entry") || lt_peq(&t, ".func")) {
            lt_res_t r2 = entfn(m, &lx, lt_peq(&t, ".entry"));

            if (r2 != LT_OK) return r2;
            sol = 1u;
            continue;
        }
    }

    if (m->vmaj == 0u || m->target[0] == '\0') return psyn(lx.line);
    return LT_OK;
}

/* ---- Names a refusal can keep ---- */

#define NM_SLOT 16u
#define NM_LEN  40u

static char     NMBUF[NM_SLOT][NM_LEN];
static uint32_t NMAT;

static const char *nmof(const char *s, uint32_t n)
{
    char *b = NMBUF[NMAT];

    assert(s != NULL || n == 0u);
    assert(NMAT < NM_SLOT);

    if (n > NM_LEN - 1u) n = NM_LEN - 1u;
    if (n != 0u) memcpy(b, s, n);
    b[n] = '\0';
    NMAT = (NMAT + 1u) % NM_SLOT;
    return b;
}

/* ---- Body elements ---- */

static lt_res_t bad(const lt_pel_t *e, uint32_t line)
{
    assert(e != NULL);
    assert(e->name != NULL || e->namen == 0u);

    return LT_WHY(LT_W_BADSYN, LT_EBAD, nmof(e->name, e->namen), line, 0u, 0u);
}

static lt_res_t litbad(const lt_ptk_t *t)
{
    assert(t != NULL);
    assert(t->s != NULL || t->n == 0u);

    return LT_WHY(LT_W_LITRANGE, LT_EBAD, nmof(t->s, t->n), t->line, 0u, 0u);
}

static int dval(char c, uint32_t r)
{
    uint32_t d;

    assert(r >= 2u && r <= 16u);

    if (is_dig(c))                 d = (uint32_t)(c - '0');
    else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a') + 10u;
    else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A') + 10u;
    else                           return -1;
    return (d < r) ? (int)d : -1;
}

/* 0x is an integer, 0f and 0d are the bit patterns of a float. */
static uint32_t radix(const lt_ptk_t *t, uint32_t *i, uint32_t *w)
{
    char p;

    assert(t != NULL);
    assert(i != NULL && w != NULL);

    if (*i + 1u >= t->n || t->s[*i] != '0') return 10u;
    p = t->s[*i + 1u];
    if (p == 'x' || p == 'X') { *i += 2u; return 16u; }
    if (p == 'b' || p == 'B') { *i += 2u; return 2u; }
    if (p == 'd' || p == 'D') { *i += 2u; return 16u; }
    if (p == 'f' || p == 'F') { *i += 2u; *w = 32u; return 16u; }
    if (dval(p, 8u) >= 0)     { *i += 1u; return 8u; }
    return 10u;
}

static lt_res_t tok_u64(const lt_ptk_t *t, uint64_t *out)
{
    uint64_t v   = 0;
    uint32_t i   = 0;
    uint32_t w   = 64u;
    uint32_t nd  = 0;
    uint32_t r;
    int      neg = 0;

    assert(t != NULL && out != NULL);
    assert(t->s != NULL || t->n == 0u);

    *out = 0;
    if (i < t->n && t->s[i] == '-') { neg = 1; i++; }
    r = radix(t, &i, &w);

    for (; i < t->n; i++) {
        int d = dval(t->s[i], r);

        if (d < 0) break;
        if (v > (UINT64_MAX - (uint64_t)d) / r) return litbad(t);
        v = v * r + (uint64_t)d;
        nd++;
    }
    if (nd == 0u)
        return LT_WHY(LT_W_BADSYN, LT_EBAD, nmof(t->s, t->n), t->line, 0u, 0u);
    if (w < 64u && v > 0xFFFFFFFFu) return litbad(t);
    if (neg != 0) {
        if (v > (uint64_t)INT64_MAX + 1u) return litbad(t);
        v = (uint64_t)0 - v;
    }
    *out = v;
    return LT_OK;
}

static lt_res_t pimm(const lt_ptk_t *t, int neg, int64_t *out)
{
    uint64_t v;
    lt_res_t r;

    assert(t != NULL && out != NULL);

    r = tok_u64(t, &v);
    if (r != LT_OK) return r;
    *out = (int64_t)(neg != 0 ? (uint64_t)0 - v : v);
    return LT_OK;
}

static lt_res_t operand(lt_plex_t *lx, lt_ptk_t *t, lt_pop_t *o)
{
    assert(lx != NULL);
    assert(t != NULL && o != NULL);

    o->kind = LT_PO_NONE;
    o->s    = t->s;
    o->n    = t->n;
    o->imm  = 0;
    o->off  = 0;

    switch (t->kind) {
    case LT_P_REG:   o->kind = LT_PO_REG; return LT_OK;
    case LT_P_NUM:   o->kind = LT_PO_IMM; return pimm(t, 0, &o->imm);
    case LT_P_IDENT:
    case LT_P_LABEL: {
        lt_plex_t back = *lx;
        lt_ptk_t  nx;

        o->kind = LT_PO_SYM;
        if (lt_ptok(lx, &nx) == LT_OK && nx.kind == LT_P_PUNCT
            && (nx.s[0] == '+' || nx.s[0] == '-')) {
            int neg = (nx.s[0] == '-');

            if (lt_ptok(lx, &nx) == LT_OK && nx.kind == LT_P_NUM) {
                if (pimm(&nx, neg, &o->off) != LT_OK) return LT_EBAD;
                return LT_OK;
            }
        }
        *lx = back;
        return LT_OK;
    }
    case LT_P_PUNCT: if (t->s[0] != '[') return LT_EBAD; break;
    case LT_P_END:
    case LT_P_DIR:
    case LT_P_BAD:
    default:         return LT_EBAD;
    }

    if (lt_ptok(lx, t) != LT_OK) return LT_EBAD;
    if (t->kind != LT_P_REG && t->kind != LT_P_IDENT) return LT_EBAD;

    assert(t->n > 0u);

    o->kind = LT_PO_MEM;
    o->s    = t->s;
    o->n    = t->n;

    if (lt_ptok(lx, t) != LT_OK) return LT_EBAD;

    if (t->kind == LT_P_PUNCT && (t->s[0] == '+' || t->s[0] == '-')) {
        int neg = (t->s[0] == '-');

        if (lt_ptok(lx, t) != LT_OK || t->kind != LT_P_NUM) return LT_EBAD;
        if (pimm(t, neg, &o->off) != LT_OK) return LT_EBAD;
        if (lt_ptok(lx, t) != LT_OK) return LT_EBAD;
    }

    if (t->kind != LT_P_PUNCT || t->s[0] != ']') return LT_EBAD;
    return LT_OK;
}

lt_res_t
lt_pseek(const lt_pmod_t *m, uint32_t fn, lt_plex_t *lx)
{
    assert(m != NULL);
    assert(lx != NULL);

    if (fn >= m->nfn)
        return LT_WHY(LT_W_NOFUNC, LT_EBAD, NULL, 0u, fn, m->nfn);

    lt_plini(lx, m->text, m->size);
    lx->pos  = m->fns[fn].bpos;
    lx->line = m->fns[fn].bline;
    return LT_OK;
}

/* ---- Declared space ---- */

typedef struct {
    uint32_t wid;
    uint32_t cnt;
    uint32_t aln;
    uint8_t  brk;
    uint8_t  alg;
    uint8_t  bad;
    uint8_t  dyn;
} lt_dcl_t;

static void dnum(lt_dcl_t *d, const lt_ptk_t *t)
{
    uint32_t v;

    assert(d != NULL);
    assert(t != NULL);

    if (tok_u32(t, &v) != LT_OK) { d->bad = 1u; return; }
    if (d->alg != 0u) { d->aln = v; d->alg = 0u; return; }
    if (d->brk == 0u) { d->bad = 1u; return; }

    d->brk = 0u;
    if (v == 0u || v > LT_MAX_PSPC || d->cnt > LT_MAX_PSPC / v) d->bad = 1u;
    else                                                        d->cnt *= v;
}

static void dtok(lt_pel_t *e, lt_dcl_t *d, const lt_ptk_t *t)
{
    assert(e != NULL && d != NULL);
    assert(t != NULL);

    switch (t->kind) {
    case LT_P_DIR:
        if (lt_peq(t, ".align")) { d->alg = 1u; return; }
        /* per ptx-isa Fundamental Types */
        if (d->wid == 0u && dir_bits(t) != 0u) { d->wid = dir_bits(t) / 8u; return; }
        d->bad = 1u;
        return;
    case LT_P_NUM:
        dnum(d, t);
        return;
    case LT_P_IDENT:
    case LT_P_LABEL:
        if (e->sym != NULL) { d->bad = 1u; return; }
        e->sym  = t->s;
        e->symn = t->n;
        return;
    case LT_P_PUNCT:
        if (t->s[0] == '[')                 { d->brk = 1u; return; }
        if (t->s[0] == ']' && d->brk == 0u) return;
        if (t->s[0] == ']' && d->dyn == 0u) { d->brk = 0u; d->dyn = 1u; return; }
        d->bad = 1u;
        return;
    case LT_P_END:
    case LT_P_REG:
    case LT_P_BAD:
    default:
        d->bad = 1u;
        return;
    }
}

static lt_res_t dfix(lt_pel_t *e, const lt_dcl_t *d)
{
    uint8_t dy = (uint8_t)(d->dyn != 0u && e->ext != 0u && d->cnt == 1u
                           && e->spc == (uint8_t)LT_PS_SHARED);

    assert(e != NULL && d != NULL);
    assert(e->spc != (uint8_t)LT_PS_NONE);

    if (d->bad != 0u || d->wid == 0u || d->cnt == 0u
        || e->sym == NULL || e->symn == 0u
        || (e->symn >= LT_MAX_VNAME && e->spc != (uint8_t)LT_PS_PARAM)
        || d->cnt > LT_MAX_PSPC / d->wid || d->dyn != dy)
        return LT_WHY(LT_W_NOADDR, LT_EHOLE, nmof(e->sym, e->symn), e->line,
                      d->wid, d->cnt);

    e->dyn  = dy;
    e->dsz  = (dy != 0u) ? 0u : d->wid * d->cnt;
    e->dal  = (d->aln != 0u) ? d->aln : d->wid;
    e->iwid = d->wid;
    return LT_OK;
}

static void dspace(lt_pel_t *e, const lt_ptk_t *t)
{
    assert(e != NULL);
    assert(t != NULL);

    if (lt_peq(t, ".extern")) e->ext = 1u;
    if (lt_peq(t, ".local"))  e->spc = (uint8_t)LT_PS_LOCAL;
    if (lt_peq(t, ".shared")) e->spc = (uint8_t)LT_PS_SHARED;
    if (lt_peq(t, ".global")) e->spc = (uint8_t)LT_PS_GLOBAL;
    if (lt_peq(t, ".param"))  e->spc = (uint8_t)LT_PS_PARAM;
}

static lt_res_t el_decl(lt_plex_t *lx, lt_pel_t *e, lt_ptk_t *t)
{
    lt_dcl_t d = { 0u, 1u, 0u, 0u, 0u, 0u, 0u };

    assert(lx != NULL);
    assert(e != NULL && t != NULL);

    e->kind  = LT_PE_DECL;
    e->name  = t->s;
    e->namen = t->n;
    dspace(e, t);

    for (uint32_t k = 0; k < LT_MAX_PDTOK; k++) {
        if (lt_ptok(lx, t) != LT_OK) return bad(e, e->line);
        if (t->kind == LT_P_END)     return bad(e, t->line);
        if (t->kind == LT_P_PUNCT && t->s[0] == '=') {
            e->ipos = lx->pos;
            while (lx->pos < lx->size && lx->text[lx->pos] != ';') {
                if (lx->text[lx->pos] == '\n') lx->line++;
                lx->pos++;
            }
            e->iend = lx->pos;
            if (lx->pos < lx->size) lx->pos++;
            return (e->spc != (uint8_t)LT_PS_NONE) ? dfix(e, &d) : LT_OK;
        }
        if (t->kind == LT_P_PUNCT && t->s[0] == ';')
            return (e->spc != (uint8_t)LT_PS_NONE) ? dfix(e, &d) : LT_OK;
        if (e->spc == (uint8_t)LT_PS_NONE) { dspace(e, t); continue; }
        dtok(e, &d, t);
    }
    return bad(e, e->line);
}

static lt_res_t el_label(lt_plex_t *lx, lt_pel_t *e, lt_ptk_t *t)
{
    assert(lx != NULL);
    assert(e != NULL && t != NULL);

    e->kind  = LT_PE_LABEL;
    e->name  = t->s;
    e->namen = t->n;

    if (lt_ptok(lx, t) != LT_OK) return bad(e, e->line);
    if (t->kind != LT_P_PUNCT || t->s[0] != ':') return bad(e, t->line);
    return LT_OK;
}

static lt_res_t el_pred(lt_plex_t *lx, lt_pel_t *e, lt_ptk_t *t)
{
    assert(lx != NULL);
    assert(e != NULL && t != NULL);

    if (lt_ptok(lx, t) != LT_OK) return bad(e, e->line);

    if (t->kind == LT_P_PUNCT && t->s[0] == '!') {
        e->pneg = 1u;
        if (lt_ptok(lx, t) != LT_OK) return bad(e, e->line);
    }
    if (t->kind != LT_P_REG) return bad(e, t->line);

    e->pred  = t->s;
    e->predn = t->n;
    return lt_ptok(lx, t);
}

static lt_res_t el_insn(lt_plex_t *lx, lt_pel_t *e, lt_ptk_t *t)
{
    uint32_t in = 0u;

    assert(lx != NULL);
    assert(e != NULL && t != NULL);

    if (t->kind != LT_P_IDENT) return bad(e, t->line);

    e->kind  = LT_PE_INSN;
    e->name  = t->s;
    e->namen = t->n;

    for (;;) {
        if (lt_ptok(lx, t) != LT_OK) return bad(e, e->line);
        if (t->kind == LT_P_END) return bad(e, t->line);
        if (t->kind == LT_P_PUNCT && t->s[0] == ';') return LT_OK;
        if (t->kind == LT_P_PUNCT && t->s[0] == ',') continue;
        if (t->kind == LT_P_PUNCT && t->s[0] == '{') {
            if (e->vec == 0u) e->vat = e->nop;
            in = 1u;
            continue;
        }
        if (t->kind == LT_P_PUNCT && t->s[0] == '}') { in = 0u; continue; }

        if (e->nop >= LT_MAX_POPS)
            return LT_WHY(LT_W_OPSFULL, LT_EFULL, nmof(e->name, e->namen),
                          t->line, e->nop, LT_MAX_POPS);
        if (operand(lx, t, &e->ops[e->nop]) != LT_OK) return bad(e, t->line);
        e->nop++;
        e->vec += in;
    }
}

/* ---- The call construct ---- */

static int is_call(const lt_ptk_t *t)
{
    assert(t != NULL);
    assert(t->s != NULL || t->n == 0u);

    return t->n >= 4u && memcmp(t->s, "call", 4u) == 0
        && (t->n == 4u || t->s[4] == '.');
}

/* per ptx-isa-full 7.1 */
static int is_mrsh(const lt_ptk_t *t)
{
    assert(t != NULL);
    assert(t->s != NULL || t->n == 0u);

    return t->n >= 8u
        && (memcmp(t->s, "st.param", 8u) == 0
            || memcmp(t->s, "ld.param", 8u) == 0);
}

static int endlane(const lt_ptk_t *t)
{
    assert(t != NULL);
    assert(t->kind == LT_P_IDENT);

    return lt_peq(t, "trap") || lt_peq(t, "exit") || lt_peq(t, "ret");
}

static lt_res_t csub(uint32_t line)
{
    assert(line != 0u);

    return LT_WHY(LT_W_SUBSCOPE, LT_EHOLE, NULL, line, 0u, 0u);
}

static lt_res_t clist(lt_plex_t *lx, lt_pel_t *e, lt_ptk_t *t)
{
    assert(lx != NULL);
    assert(e != NULL && t != NULL);

    for (uint32_t k = 0; k < LT_MAX_PCTOK; k++) {
        if (lt_ptok(lx, t) != LT_OK) return bad(e, e->line);
        if (t->kind == LT_P_END) return bad(e, t->line);
        if (t->kind == LT_P_PUNCT && t->s[0] == ')') return LT_OK;
        if (t->kind == LT_P_PUNCT && t->s[0] == ',') continue;
        if (e->nop >= LT_MAX_POPS)
            return LT_WHY(LT_W_OPSFULL, LT_EFULL, nmof(e->name, e->namen),
                          t->line, e->nop, LT_MAX_POPS);
        if (operand(lx, t, &e->ops[e->nop]) != LT_OK) return bad(e, t->line);
        e->nop++;
    }
    return bad(e, e->line);
}

/* per ptx-isa-full 9.7.12.5 */
static lt_res_t el_call(lt_plex_t *lx, lt_pel_t *e, lt_ptk_t *t)
{
    assert(lx != NULL);
    assert(e != NULL && t != NULL);

    e->kind  = LT_PE_CALL;
    e->name  = t->s;
    e->namen = t->n;

    if (lt_ptok(lx, t) != LT_OK) return bad(e, e->line);
    if (t->kind == LT_P_PUNCT && t->s[0] == '(') {
        if (clist(lx, e, t) != LT_OK) return bad(e, t->line);
        e->nret = e->nop;
        if (lt_ptok(lx, t) != LT_OK) return bad(e, e->line);
        if (t->kind != LT_P_PUNCT || t->s[0] != ',') return bad(e, t->line);
        if (lt_ptok(lx, t) != LT_OK) return bad(e, e->line);
    }
    if (t->kind != LT_P_IDENT && t->kind != LT_P_REG) return bad(e, t->line);

    e->cal  = t->s;
    e->caln = t->n;
    e->ind  = (uint8_t)(t->kind == LT_P_REG);

    for (uint32_t k = 0; k < LT_MAX_PCTOK; k++) {
        if (lt_ptok(lx, t) != LT_OK) return bad(e, e->line);
        if (t->kind == LT_P_PUNCT && t->s[0] == ';') return LT_OK;
        if (t->kind == LT_P_PUNCT && t->s[0] == ',') continue;
        if (t->kind == LT_P_PUNCT && t->s[0] == '(') {
            if (clist(lx, e, t) != LT_OK) return bad(e, t->line);
            continue;
        }
        if (t->kind != LT_P_IDENT && t->kind != LT_P_LABEL) break;
        e->ind = 1u;
    }
    return bad(e, e->line);
}

static lt_res_t cskip(lt_plex_t *lx, lt_pel_t *e, lt_ptk_t *r)
{
    lt_ptk_t t;

    assert(lx != NULL);
    assert(e != NULL);

    for (uint32_t k = 0; k < LT_MAX_PCTOK; k++) {
        if (lt_ptok(lx, &t) != LT_OK) return bad(e, e->line);
        if (t.kind == LT_P_END) return bad(e, t.line);
        if (t.kind == LT_P_PUNCT && t.s[0] == ';') return LT_OK;
        if (r != NULL && r->n == 0u && t.kind == LT_P_REG) *r = t;
    }
    return bad(e, e->line);
}

static lt_res_t cstmt(lt_plex_t *lx, lt_pel_t *e, lt_ptk_t *t, lt_ptk_t *r)
{
    assert(lx != NULL);
    assert(e != NULL && t != NULL && r != NULL);

    if (t->kind == LT_P_DIR)
        return (lt_peq(t, ".param") || lt_peq(t, ".reg"))
             ? cskip(lx, e, NULL) : csub(t->line);
    if (t->kind != LT_P_IDENT) return csub(t->line);
    if (is_call(t))
        return (e->cal == NULL) ? el_call(lx, e, t) : csub(t->line);
    if (!is_mrsh(t)) return csub(t->line);

    return cskip(lx, e, (e->cal != NULL && memcmp(t->s, "ld", 2u) == 0)
                        ? r : NULL);
}

/* A result nothing goes on to read is a result the refusal need say nothing
   about. A label is a way back in, so anything past one counts as read. */
static uint8_t clive(const lt_plex_t *lx, const lt_ptk_t *r)
{
    lt_plex_t at = *lx;
    lt_ptk_t  t;

    assert(lx != NULL);
    assert(r != NULL);

    if (r->n == 0u) return 0u;

    for (uint32_t k = 0; k < LT_MAX_PCFWD; k++) {
        if (lt_ptok(&at, &t) != LT_OK) return 1u;
        if (t.kind == LT_P_END) return 0u;
        if (t.kind == LT_P_PUNCT && t.s[0] == '}') return 0u;
        if (t.kind == LT_P_LABEL) return 1u;
        if (t.kind == LT_P_REG && t.n == r->n
            && memcmp(t.s, r->s, r->n) == 0) return 1u;
        if (t.kind == LT_P_IDENT && endlane(&t)) return 0u;
    }
    return 1u;
}

/* per ptx-isa-full 7.1 */
static lt_res_t el_scope(lt_plex_t *lx, lt_pel_t *e)
{
    lt_ptk_t t;
    lt_ptk_t r = { LT_P_END, NULL, 0u, 0u };

    assert(lx != NULL);
    assert(e != NULL);

    e->ipos = lx->pos;
    for (uint32_t k = 0; k < LT_MAX_PCTOK; k++) {
        lt_res_t rc;

        if (lt_ptok(lx, &t) != LT_OK) return bad(e, e->line);
        if (t.kind == LT_P_END) return bad(e, t.line);
        if (t.kind == LT_P_PUNCT && t.s[0] == ';') continue;
        if (t.kind == LT_P_PUNCT && t.s[0] == '}') {
            if (e->cal == NULL) return csub(t.line);
            e->live = clive(lx, &r);
            return LT_OK;
        }
        rc = cstmt(lx, e, &t, &r);
        if (rc != LT_OK) return rc;
    }
    return csub(e->line);
}

static int scall(const lt_plex_t *lx)
{
    lt_plex_t at = *lx;
    lt_ptk_t  t;
    uint32_t  d = 1u;

    assert(lx != NULL);
    assert(lx->pos <= lx->size);

    for (uint32_t k = 0; k < LT_MAX_PCTOK; k++) {
        if (lt_ptok(&at, &t) != LT_OK || t.kind == LT_P_END) return 0;
        if (t.kind == LT_P_IDENT && is_call(&t)) return 1;
        if (t.kind != LT_P_PUNCT) continue;
        if (t.s[0] == '{') d++;
        if (t.s[0] == '}' && --d == 0u) return 0;
    }
    return 0;
}

lt_res_t
lt_pel(lt_plex_t *lx, lt_pel_t *e)
{
    assert(lx != NULL);
    assert(e != NULL);

    memset(e, 0, sizeof(*e));

    lt_ptk_t t;
    if (lt_ptok(lx, &t) != LT_OK) return bad(e, lx->line);
    e->line = t.line;

    if (t.kind == LT_P_END) { e->kind = LT_PE_END; return LT_OK; }
    if (t.kind == LT_P_PUNCT && t.s[0] == '}') { e->kind = LT_PE_END; return LT_OK; }
    if (t.kind == LT_P_PUNCT && t.s[0] == '{')
        return scall(lx) ? el_scope(lx, e) : csub(t.line);

    if (t.kind == LT_P_DIR)   return el_decl(lx, e, &t);
    if (t.kind == LT_P_LABEL) return el_label(lx, e, &t);

    if (t.kind == LT_P_PUNCT && t.s[0] == '@') {
        lt_res_t pr = el_pred(lx, e, &t);

        if (pr != LT_OK) return pr;
    }
    if (t.kind == LT_P_IDENT && is_call(&t)) return el_call(lx, e, &t);

    return el_insn(lx, e, &t);
}

/* ---- Opcode decomposition ---- */

static const struct { const char *nm; lt_ptype_t ty; } TYPES[] = {
    { "pred", LT_PT_PRED },
    { "s8",   LT_PT_S8  }, { "s16", LT_PT_S16 }, { "s32", LT_PT_S32 },
    { "s64",  LT_PT_S64 },
    { "u8",   LT_PT_U8  }, { "u16", LT_PT_U16 }, { "u32", LT_PT_U32 },
    { "u64",  LT_PT_U64 },
    { "b8",   LT_PT_B8  }, { "b16", LT_PT_B16 }, { "b32", LT_PT_B32 },
    { "b64",  LT_PT_B64 },
    { "f16",  LT_PT_F16 }, { "f32", LT_PT_F32 }, { "f64", LT_PT_F64 },
    { "bf16", LT_PT_BF16 }
};

#define NTYPES (sizeof TYPES / sizeof TYPES[0])

static lt_ptype_t type_of(const char *s, uint32_t n)
{
    for (uint32_t i = 0; i < NTYPES; i++) {
        uint32_t k = (uint32_t)strlen(TYPES[i].nm);
        if (k == n && memcmp(s, TYPES[i].nm, k) == 0) return TYPES[i].ty;
    }
    return LT_PT_NONE;
}

const char *
lt_ptnm(lt_ptype_t t)
{
    assert(t < LT_PT_COUNT);

    for (uint32_t i = 0; i < NTYPES; i++)
        if (TYPES[i].ty == t) return TYPES[i].nm;
    return "";
}

lt_res_t
lt_pdec(const char *op, uint32_t n, lt_pdec_t *d)
{
    assert(op != NULL || n == 0);
    assert(d != NULL);

    memset(d, 0, sizeof(*d));
    if (n == 0) return LT_EBAD;

    uint32_t i = 0;
    while (i < n && op[i] != '.') i++;

    d->base  = op;
    d->basen = i;
    d->n     = n;
    if (i == 0) return LT_EBAD;

    while (i < n) {
        i++;
        uint32_t start = i;
        while (i < n && op[i] != '.') i++;

        uint32_t len = i - start;
        if (len == 0) return LT_EBAD;

        lt_ptype_t ty = type_of(op + start, len);
        if (ty != LT_PT_NONE) {
            if (d->ntype >= LT_MAX_PTYP) return LT_EFULL;
            d->types[d->ntype++] = ty;
        } else {
            if (d->nmod >= LT_MAX_PMOD) return LT_EFULL;
            d->mods[d->nmod] = op + start;
            d->modn[d->nmod] = len;
            d->nmod++;
        }
    }
    return LT_OK;
}

/* ---- Base opcode lookup ---- */

lt_res_t
lt_plook(const char *base, uint32_t n, lt_pi_t *out)
{
    assert(base != NULL || n == 0);
    assert(out != NULL);

    out->base  = NULL;
    out->cls   = LT_PC_MISC;
    out->flags = 0u;

    if (n == 0) return LT_EBAD;

    uint32_t lo = 0;
    uint32_t hi = lt_ptx_insn;

    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        const lt_pi_t *e = &lt_ptx_ins[mid];
        uint32_t       k = (uint32_t)strlen(e->base);
        uint32_t       m = (k < n) ? k : n;
        int            c = memcmp(base, e->base, m);

        if (c == 0 && n != k) c = (n < k) ? -1 : 1;

        if (c == 0)     { *out = *e; return LT_OK; }
        else if (c < 0) hi = mid;
        else            lo = mid + 1u;
    }
    return LT_W0(LT_W_NODECODE, LT_EHOLE);
}

/* ---- Lowering ---- */

static int seg_in(const char *list, const char *m, uint32_t n)
{
    const char *s = list;

    if (list == NULL) return 0;
    for (uint32_t g = 0; g < LT_MAX_PMOD && *s != '\0'; g++) {
        const char *e = strchr(s, '.');
        uint32_t    k = (e != NULL) ? (uint32_t)(e - s) : (uint32_t)strlen(s);

        if (k == n && memcmp(s, m, n) == 0) return 1;
        if (e == NULL) break;
        s = e + 1;
    }
    return 0;
}

static int has_mod(const lt_pdec_t *d, const char *m)
{
    const char *s = m;

    if (m == NULL) return 1;
    for (uint32_t g = 0; g < LT_MAX_PMOD && *s != '\0'; g++) {
        const char *e = strchr(s, '.');
        uint32_t    k = (e != NULL) ? (uint32_t)(e - s) : (uint32_t)strlen(s);
        uint32_t    i = 0;

        while (i < d->nmod
               && !(d->modn[i] == k && memcmp(d->mods[i], s, k) == 0)) i++;
        if (i >= d->nmod) return 0;
        if (e == NULL) return 1;
        s = e + 1;
    }
    return 0;
}

static int is_ign(const char *s, uint32_t n)
{
    for (uint32_t i = 0; i < lt_ptx_imodn; i++) {
        const char *m = lt_ptx_imod[i];
        if ((uint32_t)strlen(m) == n && memcmp(s, m, n) == 0) return 1;
    }
    return 0;
}

static int mfind(const lt_mmap_t *t, uint32_t n, const char *s, uint32_t k,
                 uint32_t *out)
{
    for (uint32_t i = 0; i < n; i++)
        if ((uint32_t)strlen(t[i].name) == k && memcmp(s, t[i].name, k) == 0) {
            *out = t[i].val;
            return 1;
        }
    return 0;
}

static int is_ann(const char *s, uint32_t n)
{
    uint32_t v;

    return mfind(lt_ptx_mord, lt_ptx_mordn, s, n, &v)
        || mfind(lt_ptx_mscp, lt_ptx_mscpn, s, n, &v);
}

static int64_t mann(const lt_pdec_t *d, uint32_t op)
{
    uint32_t o = (uint32_t)LT_MO_WEAK;
    uint32_t p = (uint32_t)LT_MS_LANE;
    int      f = (op == (uint32_t)LT_IR_FENCE);

    if (f) { o = lt_ptx_mfd; p = lt_ptx_mfs; }
    for (uint32_t i = 0; i < d->nmod; i++) {
        (void)mfind(lt_ptx_mord, lt_ptx_mordn, d->mods[i], d->modn[i], &o);
        (void)mfind(lt_ptx_mscp, lt_ptx_mscpn, d->mods[i], d->modn[i], &p);
    }
    return LT_MPACK(o, p);
}

static int mods_ok(const lt_pdec_t *d, const char *keep)
{
    for (uint32_t i = 0; i < d->nmod; i++) {
        if (seg_in(keep, d->mods[i], d->modn[i])) continue;
        if (is_ann(d->mods[i], d->modn[i])) continue;
        if (!is_ign(d->mods[i], d->modn[i])) return 0;
    }
    return 1;
}

static lt_itype_t it_of(lt_ptype_t t)
{
    switch (t) {
    case LT_PT_PRED: return LT_IT_PRED;
    case LT_PT_S8:   return LT_IT_I8;
    case LT_PT_S16:  return LT_IT_I16;
    case LT_PT_S32:  return LT_IT_I32;
    case LT_PT_S64:  return LT_IT_I64;
    case LT_PT_U8:   return LT_IT_U8;
    case LT_PT_U16:  return LT_IT_U16;
    case LT_PT_U32:  return LT_IT_U32;
    case LT_PT_U64:  return LT_IT_U64;
    case LT_PT_B8:   return LT_IT_B8;
    case LT_PT_B16:  return LT_IT_B16;
    case LT_PT_B32:  return LT_IT_B32;
    case LT_PT_B64:  return LT_IT_B64;
    case LT_PT_F16:  return LT_IT_F16;
    case LT_PT_F32:  return LT_IT_F32;
    case LT_PT_F64:  return LT_IT_F64;
    case LT_PT_BF16: return LT_IT_BF16;
    case LT_PT_NONE:
    case LT_PT_COUNT:
    default:         return LT_IT_NONE;
    }
}

lt_res_t
lt_plow(const lt_pdec_t *d, lt_ltype_t ty, lt_lrule_t *out)
{
    assert(d != NULL);
    assert(out != NULL);

    out->base  = NULL;
    out->mod   = NULL;
    out->ty    = LT_LT_ANY;
    out->step  = 0u;
    out->nstep = 0u;

    if (d->basen == 0u) return LT_EBAD;

    const lt_lrule_t *any = NULL, *cls = NULL;
    lt_itype_t        it  = (d->ntype > 0u) ? it_of(d->types[0]) : LT_IT_NONE;

    for (uint32_t i = 0; i < lt_ptx_lrulen; i++) {
        const lt_lrule_t *r = &lt_ptx_lrule[i];
        uint32_t          k = (uint32_t)strlen(r->base);

        if (k != d->basen || memcmp(d->base, r->base, k) != 0) continue;
        assert(r->wop == LT_LW_NONE);
        if (!has_mod(d, r->mod)) continue;
        if (r->nstep != 0u && !mods_ok(d, r->mod)) continue;

        if (r->ity != (uint8_t)LT_IT_NONE) {
            if ((lt_itype_t)r->ity == it) { *out = *r; return LT_OK; }
            continue;
        }
        if (r->ty == ty && cls == NULL)         cls = r;
        if (r->ty == LT_LT_ANY && any == NULL)  any = r;
    }

    if (cls != NULL) { *out = *cls; return LT_OK; }
    if (any != NULL) { *out = *any; return LT_OK; }
    return LT_W1(LT_W_NORULE, LT_EHOLE, nmof(d->base, d->n));
}

/* ---- Lowering into a block ---- */

typedef struct {
    const char *s;
    uint32_t    n;
    uint32_t    sz;
    int32_t     v;
} lt_pslt_t;

typedef struct {
    lt_plex_t lx;
    lt_pop_t  ret;
    uint32_t  nret;
    uint32_t  fn;
    uint32_t  vb;
    uint32_t  lb;
    uint32_t  sb;
    uint32_t  sm;
    uint32_t  rs;
    uint32_t  line;
    int32_t   join;
    int32_t   skip;
    uint8_t   scp;
} lt_pfrm_t;

typedef struct {
    lt_pslt_t   slt[LT_MAX_PSLT];
    lt_pslt_t   arg[LT_MAX_POPS];
    lt_pfrm_t   frm[LT_MAX_PCDEP];
    const char *shs[LT_MAX_PSHA];
    uint32_t    sha[LT_MAX_PSHA];
    uint32_t    nslt;
    uint32_t    nfrm;
    uint32_t    nsha;
} lt_pcx_t;

static lt_ltype_t lt_of(const lt_pdec_t *d)
{
    if (d->ntype == 0u) return LT_LT_ANY;

    switch (d->types[0]) {
    case LT_PT_F16: case LT_PT_F32: case LT_PT_F64: case LT_PT_BF16:
        return LT_LT_FLOAT;
    case LT_PT_S8:  case LT_PT_S16: case LT_PT_S32: case LT_PT_S64:
    case LT_PT_U8:  case LT_PT_U16: case LT_PT_U32: case LT_PT_U64:
        return LT_LT_INT;
    case LT_PT_B8:  case LT_PT_B16: case LT_PT_B32: case LT_PT_B64:
    case LT_PT_PRED: case LT_PT_NONE: case LT_PT_COUNT:
    default:
        return LT_LT_ANY;
    }
}

static int32_t konst(lt_blk_t *b, int64_t v, lt_itype_t ty, uint32_t line)
{
    int32_t d = lt_bval(b);
    if (d == LT_V_NONE) return LT_V_NONE;
    if (lt_bemit(b, LT_IR_CONST, ty, &d, 1u, v, line) != LT_OK) return LT_V_NONE;
    return d;
}

static int32_t sysreg(lt_blk_t *b, const lt_pop_t *o, lt_itype_t ty,
                      uint32_t line)
{
    assert(b != NULL && o != NULL);

    for (uint32_t i = 0; i < lt_ptx_sregn; i++) {
        const lt_psr_t *p = &lt_ptx_sreg[i];
        uint32_t        k = (uint32_t)strlen(p->name);

        if (k != o->n || memcmp(o->s, p->name, k) != 0) continue;

        int32_t d = lt_bval(b);
        if (d == LT_V_NONE) return LT_V_NONE;
        if (lt_bemit(b, LT_IR_SREG, ty, &d, 1u, (int64_t)p->reg, line) != LT_OK)
            return LT_V_NONE;
        return d;
    }
    return LT_V_NONE;
}

static int32_t argno(lt_blk_t *b, const lt_pfn_t *fn, const lt_pop_t *o,
                     uint32_t line)
{
    assert(b != NULL && o != NULL);

    if (fn == NULL || o->s == NULL || o->n == 0u) return LT_V_NONE;

    for (uint32_t i = 0; i < fn->nparam; i++)
        if (fn->pnn[i] == o->n && memcmp(fn->pnm[i], o->s, o->n) == 0)
            return konst(b, (int64_t)i, LT_IT_U32, line);

    lt_wput(LT_W_NOSLOT, LT_EBAD, nmof(o->s, o->n), line, fn->nparam, 0u);
    return LT_V_NONE;
}

static int32_t addoff(lt_blk_t *b, int32_t base, int64_t off, lt_itype_t ty,
                      uint32_t line)
{
    int32_t k = konst(b, off, ty, line);
    int32_t a[3];

    if (k == LT_V_NONE) return LT_V_NONE;

    a[0] = lt_bval(b);
    a[1] = base;
    a[2] = k;
    if (a[0] == LT_V_NONE) return LT_V_NONE;
    if (lt_bemit(b, LT_IR_IADD, ty, a, 3u, 0, line) != LT_OK) return LT_V_NONE;
    return a[0];
}

static int32_t noslot(const lt_pel_t *e, uint32_t i)
{
    assert(e != NULL);
    assert(i <= LT_MAX_POPS);

    lt_wput(LT_W_NOSLOT, LT_EBAD, nmof(e->name, e->namen), e->line, i, e->nop);
    return LT_V_NONE;
}

static int32_t named(lt_blk_t *b, lt_vmap_t *vm, const lt_pop_t *o,
                     uint32_t line)
{
    int32_t v;

    assert(b != NULL && vm != NULL);
    assert(o != NULL);

    if (o->s == NULL || o->n == 0u || o->s[0] == '%')
        return lt_vget(vm, b, o->s, o->n);
    v = lt_vfind(vm, o->s, o->n);
    if (v == LT_V_NONE)
        lt_wput(LT_W_NOADDR, LT_EHOLE, nmof(o->s, o->n), line, 0u, 0u);
    return v;
}

static int32_t resolve(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                       const lt_pel_t *e, int16_t ref, const int32_t *tmp,
                       lt_itype_t ty)
{
    assert(b != NULL && vm != NULL && e != NULL);
    assert(ref >= LT_LA_TMP2 || (ref >= 0 && ref < 32));

    if (ref == LT_LA_TEMP) return tmp[0];
    if (ref == LT_LA_TMP2) return tmp[1];
    if (ref < 0)           return noslot(e, LT_MAX_POPS);

    uint32_t i = (uint32_t)LT_LA_IDX(ref);
    assert(i < LT_MAX_POPS);

    if (i >= e->nop) return noslot(e, i);

    const lt_pop_t *o = &e->ops[i];

    if (LT_LA_ISARG(ref)) return argno(b, fn, o, e->line);
    if (LT_LA_ISOFF(ref)) {
        if (o->kind != LT_PO_MEM) return noslot(e, i);
        return konst(b, o->off, LT_IT_U64, e->line);
    }
    if (LT_LA_ISBASE(ref)) {
        if (o->kind != LT_PO_MEM) return noslot(e, i);
        return named(b, vm, o, e->line);
    }

    switch (o->kind) {
    case LT_PO_REG:
    case LT_PO_SYM: {
        int32_t r = sysreg(b, o, ty, e->line);

        if (r == LT_V_NONE) r = named(b, vm, o, e->line);
        if (r == LT_V_NONE || o->off == 0) return r;
        return addoff(b, r, o->off, ty, e->line);
    }
    case LT_PO_IMM:  return konst(b, o->imm, ty, e->line);
    case LT_PO_MEM:  return named(b, vm, o, e->line);
    case LT_PO_NONE:
    default:         return noslot(e, i);
    }
}

static int32_t target(lt_blk_t *b, const lt_pel_t *e, int16_t ref)
{
    assert(b != NULL && e != NULL);
    assert(e->nop <= LT_MAX_POPS);

    uint32_t i = (uint32_t)LT_LA_IDX(ref);

    if (ref < 0 || i >= e->nop) {
        lt_wput(LT_W_BADBR, LT_EBAD, nmof(e->name, e->namen), e->line, i,
                e->nop);
        return LT_L_NONE;
    }
    return lt_bget(b, e->ops[i].s, e->ops[i].n);
}

static uint32_t tmpuse(const lt_lrule_t *r)
{
    uint32_t u = 0u;

    assert(r != NULL);
    assert(r->nstep <= LT_MAX_LSTEP);

    for (uint32_t k = 0; k < r->nstep; k++) {
        const lt_lstep_t *s = &lt_ptx_lstep[r->step + k];

        for (uint32_t j = 0; j < s->na && j < LT_MAX_LARG; j++) {
            if (s->a[j] == LT_LA_TEMP) u |= 1u;
            if (s->a[j] == LT_LA_TMP2) u |= 2u;
        }
    }
    return u;
}

static lt_res_t steps(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                      const lt_pel_t *e, const lt_lrule_t *r,
                      lt_itype_t ity, const int32_t *tmp, const lt_pdec_t *d)
{
    for (uint32_t k = 0; k < r->nstep; k++) {
        const lt_lstep_t *s = &lt_ptx_lstep[r->step + k];
        int32_t           args[LT_MAX_LARG];
        int               lb = (lt_ir_ops[s->op].flags & LT_IF_LABEL) != 0u;
        lt_itype_t        st = (s->ty != (uint8_t)LT_IT_NONE)
                             ? (lt_itype_t)s->ty : ity;

        for (uint32_t j = 0; j < s->na; j++) {
            args[j] = (lb && j + 1u == s->na)
                    ? target(b, e, s->a[j])
                    : resolve(b, vm, fn, e, s->a[j], tmp, ity);
            if (args[j] == LT_V_NONE) return LT_EBAD;
        }
        int64_t im = (lt_ir_ops[s->op].flags & LT_IF_MEMORD) == 0u
                   ? (int64_t)s->mode
                   : ((s->mode & LT_MNAMED) != 0u
                      ? (int64_t)(s->mode & (LT_MNAMED - 1u))
                      : mann(d, s->op));

        if ((lt_ir_ops[s->op].flags & LT_IF_STY) != 0u)
            im = LT_CPACK(im, (d->ntype > 1u) ? it_of(d->types[1]) : ity);
        if (lt_bemit(b, s->op, st, args, s->na, im, e->line) != LT_OK)
            return LT_EFULL;
    }
    return LT_OK;
}

static lt_res_t branch(lt_blk_t *b, const lt_pel_t *e, int32_t guard)
{
    int32_t tgt = target(b, e, 0);
    int32_t a[2];

    if (tgt == LT_L_NONE) return LT_EBAD;

    a[0] = guard;
    a[1] = tgt;
    return lt_bemit(b, LT_IR_BRC, LT_IT_PRED, a, 2u, 0, e->line);
}

static lt_res_t skipped(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                        const lt_pel_t *e, const lt_lrule_t *r,
                        lt_itype_t ity, const int32_t *tmp,
                        const lt_pdec_t *d, int32_t g)
{
    char     nm[LT_MAX_VNAME];
    int32_t  a[2];
    int      k;
    lt_res_t rc;

    assert(b != NULL && e != NULL);
    assert(r != NULL && r->nstep != 0u);

    k = snprintf(nm, sizeof nm, "$p%u", b->nlbl);
    if (k <= 0 || (size_t)k >= sizeof nm) return LT_EBAD;

    a[0] = lt_bval(b);
    a[1] = g;
    if (a[0] == LT_V_NONE) return LT_EBAD;
    if (lt_bemit(b, LT_IR_BNOT, LT_IT_PRED, a, 2u, 0, e->line) != LT_OK)
        return LT_EFULL;

    a[1] = lt_bget(b, nm, (uint32_t)k);
    if (a[1] == LT_L_NONE) return LT_EFULL;
    if (lt_bemit(b, LT_IR_BRC, LT_IT_PRED, a, 2u, 0, e->line) != LT_OK)
        return LT_EFULL;

    rc = steps(b, vm, fn, e, r, ity, tmp, d);
    if (rc != LT_OK) return rc;
    return lt_bmark(b, nm, (uint32_t)k);
}

static lt_res_t prule(const lt_pel_t *e, lt_pdec_t *d, lt_lrule_t *r)
{
    assert(e != NULL);
    assert(d != NULL && r != NULL);

    if (e->vec != 0u)
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, e->vec, 0u);
    if (lt_pdec(e->name, e->namen, d) != LT_OK)
        return LT_W1(LT_W_BADSYN, LT_EBAD, nmof(e->name, e->namen));
    if (lt_plow(d, lt_of(d), r) != LT_OK) return LT_EHOLE;
    if (r->nstep != 0u)                   return LT_OK;

    return r->why != 0u
         ? LT_WA(r->why, LT_EHOLE, r->base, e->line)
         : LT_W1(LT_W_NORULE, LT_EHOLE, nmof(e->name, e->namen));
}

static int32_t dsym(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e, uint32_t at)
{
    int32_t v = lt_vget(vm, b, e->sym, e->symn);
    int32_t s, k, a[3];

    assert(b != NULL && vm != NULL);
    assert(e != NULL && e->sym != NULL);

    if (v == LT_V_NONE) return LT_V_NONE;

    if (e->spc == (uint8_t)LT_PS_SHARED)
        return (lt_bemit(b, LT_IR_CONST, LT_IT_U64, &v, 1u, (int64_t)at,
                         e->line) == LT_OK) ? v : LT_V_NONE;

    s = (at == 0u) ? v : lt_bval(b);
    if (s == LT_V_NONE) return LT_V_NONE;

    /* per ptx-isa State Spaces */
    if (lt_bemit(b, LT_IR_SREG, LT_IT_U64, &s, 1u,
                 e->spc == (uint8_t)LT_PS_GLOBAL ? (int64_t)LT_SR_GMEM
                                                 : (int64_t)LT_SR_LMEM,
                 e->line) != LT_OK) return LT_V_NONE;
    if (at == 0u) return v;

    k = konst(b, (int64_t)at, LT_IT_U64, e->line);
    if (k == LT_V_NONE) return LT_V_NONE;

    a[0] = v;
    a[1] = s;
    a[2] = k;
    return (lt_bemit(b, LT_IR_IADD, LT_IT_U64, a, 3u, 0, e->line) == LT_OK)
         ? v : LT_V_NONE;
}

static lt_res_t declar(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e)
{
    uint32_t al = (e->dal != 0u) ? e->dal : 1u;
    uint32_t cu;
    uint32_t at;

    assert(b != NULL && vm != NULL && e != NULL);
    assert(e->spc == (uint8_t)LT_PS_LOCAL || e->spc == (uint8_t)LT_PS_SHARED);

    cu = (e->spc == (uint8_t)LT_PS_SHARED) ? b->smem : b->lmem;

    if (al > LT_MAX_PALN || (al & (al - 1u)) != 0u || e->dsz == 0u
        || cu > LT_MAX_PSPC - al)
        return LT_WHY(LT_W_NOADDR, LT_EHOLE, nmof(e->sym, e->symn), e->line,
                      al, e->dsz);

    at = (cu + al - 1u) & ~(al - 1u);
    if (e->dsz > LT_MAX_PSPC - at || dsym(b, vm, e, at) == LT_V_NONE)
        return LT_WHY(LT_W_NOADDR, LT_EHOLE, nmof(e->sym, e->symn), e->line,
                      at, e->dsz);

    if (e->spc == (uint8_t)LT_PS_SHARED) b->smem = at + e->dsz;
    else                                 b->lmem = at + e->dsz;
    return LT_OK;
}

static lt_res_t gfill(lt_blk_t *b, const lt_pmod_t *m, const lt_pel_t *e,
                      uint32_t at)
{
    lt_plex_t lx;
    lt_ptk_t  t;
    uint32_t  w = (e->iwid != 0u) ? e->iwid : 1u;
    uint32_t  o = at;

    assert(b != NULL && m != NULL && e != NULL);
    assert(e->iend <= m->size && w <= 8u);

    if (e->ipos >= e->iend) return LT_OK;
    lt_plini(&lx, m->text, e->iend);
    lx.pos = e->ipos;
    for (uint32_t k = 0; k < LT_MAX_GDAT; k++) {
        uint64_t v;

        if (lt_ptok(&lx, &t) != LT_OK || t.kind == LT_P_END) break;
        if (t.kind != LT_P_NUM) continue;
        if (tok_u64(&t, &v) != LT_OK) return LT_EBAD;
        for (uint32_t j = 0; j < w; j++) {
            if (o + j >= LT_MAX_GDAT) return LT_EFULL;
            b->gdat[o + j] = (uint8_t)((v >> (8u * j)) & 0xFFu);
        }
        o += w;
    }
    return LT_OK;
}

static lt_res_t gdecl(lt_blk_t *b, lt_vmap_t *vm, const lt_pmod_t *m,
                      const lt_pel_t *e)
{
    uint32_t al = (e->dal != 0u) ? e->dal : 1u;
    uint32_t at;

    assert(b != NULL && vm != NULL);
    assert(m != NULL && e != NULL);

    if (al > LT_MAX_PALN || (al & (al - 1u)) != 0u || e->dsz == 0u
        || b->gmem > LT_MAX_GDAT - al)
        return LT_WHY(LT_W_NOADDR, LT_EHOLE, nmof(e->sym, e->symn), e->line,
                      al, e->dsz);
    at = (b->gmem + al - 1u) & ~(al - 1u);
    if (e->dsz > LT_MAX_GDAT - at || gfill(b, m, e, at) != LT_OK
        || dsym(b, vm, e, at) == LT_V_NONE)
        return LT_WHY(LT_W_NOADDR, LT_EHOLE, nmof(e->sym, e->symn), e->line,
                      at, e->dsz);
    b->gmem = at + e->dsz;
    return LT_OK;
}

/* A locally scoped .param slot is the callee's parameter area and 5.1.6 says
   nothing about where it sits, so the marshalling has no meaning apart from
   the call and refusing the call refuses the whole construct. */

/* per ptx-isa-full 7.1 */
static lt_res_t pcall(const lt_pel_t *e)
{
    uint16_t c = LT_W_CALLFLAT;

    assert(e != NULL);
    assert(e->nret <= e->nop);

    /* per cuda-ext Device-Side printf */
    if (e->caln == 7u && memcmp(e->cal, "vprintf", 7u) == 0) c = LT_W_DEVPRINT;
    else if (e->ind != 0u)                                   c = LT_W_INDCALL;
    else if (e->live != 0u)                                  c = LT_W_CALLLIVE;

    return LT_WHY(c, LT_EHOLE, nmof(e->cal, e->caln), e->line, e->nret, 0u);
}

static lt_res_t pshfl(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                      const lt_pel_t *e);
static lt_res_t pldp(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                     const lt_pel_t *e);
static uint32_t pwide(const lt_pfn_t *fn, const lt_pop_t *o);
static lt_res_t pldo(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                     const lt_pel_t *e);
static uint32_t pmid(const lt_pfn_t *fn, const lt_pop_t *o);
static int pslots(lt_blk_t *b, lt_vmap_t *vm, lt_pcx_t *cx,
                  const lt_pel_t *e, lt_res_t *rc);
static lt_itype_t utyp(uint32_t w);
static int32_t vcvt(lt_blk_t *b, int32_t x, lt_itype_t to, lt_itype_t fr,
                    uint32_t line);
static lt_res_t pback(lt_blk_t *b, lt_vmap_t *vm, const lt_pcx_t *cx,
                      const lt_pel_t *e);
static lt_res_t sltnew(lt_blk_t *b, lt_pcx_t *cx, const char *s, uint32_t n,
                       uint32_t sz, uint32_t line);

static int pspec(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                 lt_pcx_t *cx, const lt_pel_t *e, lt_res_t *rc)
{
    assert(e != NULL && rc != NULL);

    if (cx != NULL && pslots(b, vm, cx, e, rc)) return 1;
    if (cx != NULL && cx->nfrm > 1u && e->namen >= 3u
        && memcmp(e->name, "ret", 3u) == 0
        && (e->namen == 3u || e->name[3] == '.')) {
        *rc = pback(b, vm, cx, e);
        return 1;
    }

    if (e->pred == NULL && e->namen > 5u && memcmp(e->name, "shfl.", 5u) == 0) {
        *rc = pshfl(b, vm, fn, e);
        return 1;
    }
    if (e->namen > 8u && memcmp(e->name, "ld.param", 8u) == 0 && e->nop == 2u
        && fn != NULL && pwide(fn, &e->ops[1]) < fn->nparam) {
        *rc = pldp(b, vm, fn, e);
        return 1;
    }
    if (e->namen > 8u && memcmp(e->name, "ld.param", 8u) == 0 && e->nop == 2u
        && fn != NULL && pmid(fn, &e->ops[1]) < fn->nparam) {
        *rc = pldo(b, vm, fn, e);
        return 1;
    }
    return 0;
}

static lt_res_t pshare(lt_blk_t *b, lt_vmap_t *vm, lt_pcx_t *cx,
                       const lt_pel_t *e)
{
    lt_res_t rc;

    assert(cx != NULL && e != NULL);
    assert(cx->nsha <= LT_MAX_PSHA);

    for (uint32_t i = 0; i < cx->nsha; i++)
        if (cx->shs[i] == e->sym)
            return (dsym(b, vm, e, cx->sha[i]) != LT_V_NONE) ? LT_OK : LT_EFULL;
    if (cx->nsha >= LT_MAX_PSHA)
        return LT_WHY(LT_W_TOOSYM, LT_EFULL, nmof(e->sym, e->symn), e->line,
                      cx->nsha, LT_MAX_PSHA);
    rc = declar(b, vm, e);
    if (rc != LT_OK) return rc;
    cx->shs[cx->nsha] = e->sym;
    cx->sha[cx->nsha] = b->smem - e->dsz;
    cx->nsha++;
    return LT_OK;
}

static lt_res_t pdecl(lt_blk_t *b, lt_vmap_t *vm, lt_pcx_t *cx,
                      const lt_pel_t *e)
{
    assert(b != NULL && vm != NULL);
    assert(e != NULL && e->kind == LT_PE_DECL);

    if (e->spc == (uint8_t)LT_PS_NONE)  return LT_OK;
    if (e->spc == (uint8_t)LT_PS_PARAM)
        return (cx != NULL) ? sltnew(b, cx, e->sym, e->symn, e->dsz, e->line)
                            : LT_OK;
    if (e->spc == (uint8_t)LT_PS_GLOBAL)
        return LT_WHY(LT_W_NOADDR, LT_EHOLE, nmof(e->sym, e->symn), e->line,
                      0u, e->dsz);
    if (e->spc == (uint8_t)LT_PS_SHARED && cx != NULL && cx->nfrm > 1u)
        return pshare(b, vm, cx, e);
    return declar(b, vm, e);
}

static int32_t pguard(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e, uint8_t neg)
{
    int32_t n[2];

    assert(b != NULL && vm != NULL);
    assert(e != NULL && e->pred != NULL);

    n[1] = lt_vget(vm, b, e->pred, e->predn);
    if (n[1] == LT_V_NONE || neg == 0u) return n[1];
    n[0] = lt_bval(b);
    if (n[0] == LT_V_NONE) return LT_V_NONE;
    return (lt_bemit(b, LT_IR_BNOT, LT_IT_PRED, n, 2u, 0, e->line) == LT_OK)
         ? n[0] : LT_V_NONE;
}

static lt_res_t pflat(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                      lt_pcx_t *cx, const lt_pel_t *e)
{
    lt_pdec_t  d;
    lt_lrule_t r;
    lt_res_t   rc;

    assert(b != NULL && vm != NULL && e != NULL);
    assert(lt_ptx_lrulen > 0u);

    b->wave = 32u;
    if (e->kind == LT_PE_CALL)  return pcall(e);
    if (e->kind == LT_PE_LABEL) return lt_bmark(b, e->name, e->namen);
    if (e->kind == LT_PE_DECL)  return pdecl(b, vm, cx, e);
    if (e->kind != LT_PE_INSN) return LT_OK;
    if (pspec(b, vm, fn, cx, e, &rc)) return rc;

    rc = prule(e, &d, &r);
    if (rc != LT_OK) return rc;

    lt_itype_t ity = (d.ntype > 0u) ? it_of(d.types[0]) : LT_IT_NONE;
    int32_t    tmp[LT_MAX_LTMP] = { LT_V_NONE, LT_V_NONE };
    uint32_t   use = tmpuse(&r);

    if ((use & 1u) != 0u && (tmp[0] = lt_bval(b)) == LT_V_NONE) return LT_EFULL;
    if ((use & 2u) != 0u && (tmp[1] = lt_bval(b)) == LT_V_NONE) return LT_EFULL;

    if (e->pred == NULL) return steps(b, vm, fn, e, &r, ity, tmp, &d);

    int32_t g = pguard(b, vm, e, e->pneg);
    if (g == LT_V_NONE) return LT_EBAD;

    uint32_t f0 = lt_ir_ops[lt_ptx_lstep[r.step].op].flags;

    if ((f0 & (LT_IF_TERM | LT_IF_LABEL)) == (LT_IF_TERM | LT_IF_LABEL))
        return branch(b, e, g);
    if ((f0 & LT_IF_TERM) != 0u)
        return skipped(b, vm, fn, e, &r, ity, tmp, &d, g);

    if (lt_bemit(b, LT_IR_PUSHEXEC, LT_IT_NONE, NULL, 0u, 0, e->line) != LT_OK)
        return LT_EFULL;
    if (lt_bemit(b, LT_IR_ANDEXEC, LT_IT_PRED, &g, 1u, 0, e->line) != LT_OK)
        return LT_EFULL;

    rc = steps(b, vm, fn, e, &r, ity, tmp, &d);
    if (rc != LT_OK) return rc;

    return lt_bemit(b, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, e->line);
}

/* ---- wmma, a warp matrix fragment ---- */

typedef struct {
    const lt_fmap_t *map;
    uint32_t         ty;
    uint32_t         ipr;
    uint32_t         nreg;
    uint32_t         dim[2];
} lt_wopd_t;

typedef struct {
    int32_t  base;
    int32_t  bofs;
    int32_t  strd;
    uint64_t kstr;
    uint32_t esz;
    uint8_t  col;
    uint8_t  shr;
} lt_wadr_t;

static const char *const WMOD[] = {
    "load", "store", "mma", "a", "b", "c", "d", "sync", "aligned",
    "row", "col", "global", "shared"
};

#define NWMOD (sizeof WMOD / sizeof WMOD[0])

static int is_wmma(const lt_pel_t *e)
{
    assert(e != NULL);
    assert(e->name != NULL || e->namen == 0u);

    return e->kind == LT_PE_INSN && e->namen > 5u
        && memcmp(e->name, "wmma.", 5u) == 0;
}

static int32_t bop(lt_blk_t *b, uint32_t op, lt_itype_t ty, int32_t x,
                   int32_t y, uint32_t line)
{
    int32_t a[3];

    assert(b != NULL);
    assert(ty < LT_IT_COUNT);

    if (x == LT_V_NONE || y == LT_V_NONE) return LT_V_NONE;
    a[0] = lt_bval(b);
    a[1] = x;
    a[2] = y;
    if (a[0] == LT_V_NONE) return LT_V_NONE;
    return (lt_bemit(b, op, ty, a, 3u, 0, line) == LT_OK) ? a[0] : LT_V_NONE;
}

static int32_t wcvt(lt_blk_t *b, int32_t x, uint32_t line)
{
    int32_t a[2];

    assert(b != NULL);
    assert(x >= LT_V_NONE);

    if (x == LT_V_NONE) return LT_V_NONE;
    a[0] = lt_bval(b);
    a[1] = x;
    if (a[0] == LT_V_NONE) return LT_V_NONE;
    return (lt_bemit(b, LT_IR_CVT, LT_IT_U64, a, 2u,
                     LT_CPACK(LT_RM_RNE, LT_IT_U32), line) == LT_OK)
           ? a[0] : LT_V_NONE;
}

static int wdim(const char *s, uint32_t n, uint32_t *dm)
{
    static const char K[3] = { 'm', 'n', 'k' };
    uint32_t          j = 0u;

    assert(s != NULL && dm != NULL);
    assert(n > 0u);

    for (uint32_t q = 0; q < 3u; q++) {
        uint32_t v = 0u;

        if (j >= n || s[j] != K[q]) return 0;
        for (j++; j < n && is_dig(s[j]) && v < 4096u; j++)
            v = v * 10u + (uint32_t)(s[j] - '0');
        if (v == 0u) return 0;
        dm[q] = v;
    }
    return j == n;
}

static int wshape(const lt_pdec_t *d, uint32_t *dm)
{
    uint32_t got = 0u;

    assert(d != NULL && dm != NULL);
    assert(d->nmod <= LT_MAX_PMOD);

    for (uint32_t i = 0; i < d->nmod; i++) {
        uint32_t k = 0u;

        while (k < NWMOD && !((uint32_t)strlen(WMOD[k]) == d->modn[i]
                              && memcmp(WMOD[k], d->mods[i], d->modn[i]) == 0))
            k++;
        if (k < NWMOD) continue;
        if (got != 0u || !wdim(d->mods[i], d->modn[i], dm)) return 0;
        got = 1u;
    }
    return got != 0u;
}

static uint32_t wrow(const uint32_t *dm, uint32_t ta, uint32_t tb,
                     uint32_t tc)
{
    uint32_t hit = lt_ir_fragn;

    assert(dm != NULL);
    assert(lt_ir_fragn < 256u);

    for (uint32_t i = 0; i < lt_ir_fragn; i++) {
        const lt_frag_t *x = &lt_ir_frag[i];
        const lt_frag_t *h = (hit < lt_ir_fragn) ? &lt_ir_frag[hit] : x;

        if (x->w != 32u || x->rw != 32u || x->m != dm[0] || x->n != dm[1]
            || x->k != dm[2]) continue;
        if ((ta != (uint32_t)LT_IT_NONE && x->ta != ta)
            || (tb != (uint32_t)LT_IT_NONE && x->tb != tb)
            || (tc != (uint32_t)LT_IT_NONE && x->tc != tc)) continue;
        if (memcmp(&x->a, &h->a, sizeof x->a) != 0
            || memcmp(&x->b, &h->b, sizeof x->b) != 0
            || memcmp(&x->d, &h->d, sizeof x->d) != 0) return lt_ir_fragn;
        if (hit == lt_ir_fragn) hit = i;
    }
    return hit;
}

static int wopd(const lt_frag_t *x, char w, lt_wopd_t *o)
{
    uint32_t cnt, wid, bits;

    assert(x != NULL && o != NULL);
    assert(w == 'a' || w == 'b' || w == 'd');

    o->map    = &x->d;
    o->ty     = x->tc;
    o->dim[0] = x->m;
    o->dim[1] = x->n;
    cnt       = x->nd;
    wid       = x->cw;
    if (w == 'a') {
        o->map    = &x->a;
        o->ty     = x->ta;
        o->dim[1] = x->k;
        cnt       = x->na;
        wid       = x->rw;
    } else if (w == 'b') {
        o->map    = &x->b;
        o->ty     = x->tb;
        o->dim[0] = x->k;
        cnt       = x->nb;
        wid       = x->rw;
    }
    bits = lt_itbits(o->ty);
    if (bits != 8u && bits != 16u && bits != 32u) return 0;
    o->ipr  = wid / bits;
    o->nreg = cnt / o->ipr;
    return cnt % o->ipr == 0u && o->nreg != 0u && o->nreg + 2u <= LT_MAX_POPS;
}

static uint32_t wepart(const lt_fmap_t *y, uint32_t it, uint32_t idx)
{
    uint32_t r = 0u;

    assert(y != NULL);
    assert(y->nt <= LT_FRAG_MAXT);

    for (uint32_t j = 0; j < y->nt; j++) {
        const lt_fterm_t *t = &y->t[j];

        if (t->src == LT_FG_ITEM && t->idx == idx && t->sh < 32u)
            r |= ((it >> t->sh) & ((1u << t->w) - 1u)) << t->at;
    }
    return r;
}

static int32_t wlpart(lt_blk_t *b, const lt_fmap_t *y, int32_t ln,
                      uint32_t idx, uint32_t line)
{
    int32_t acc = konst(b, 0, LT_IT_U32, line);

    assert(b != NULL && y != NULL);
    assert(y->nt <= LT_FRAG_MAXT);

    for (uint32_t j = 0; j < y->nt; j++) {
        const lt_fterm_t *t = &y->t[j];
        int32_t           f;

        if (t->src != LT_FG_LANE || t->idx != idx) continue;
        f = bop(b, LT_IR_BSHR, LT_IT_U32, ln,
                konst(b, t->sh, LT_IT_U32, line), line);
        f = bop(b, LT_IR_BAND, LT_IT_U32, f,
                konst(b, (int64_t)((1u << t->w) - 1u), LT_IT_U32, line), line);
        f = bop(b, LT_IR_BSHL, LT_IT_U32, f,
                konst(b, t->at, LT_IT_U32, line), line);
        acc = bop(b, LT_IR_BOR, LT_IT_U32, acc, f, line);
    }
    return acc;
}

static int wregs(const lt_pel_t *e, uint32_t at, uint32_t nr)
{
    assert(e != NULL);
    assert(at + nr <= LT_MAX_POPS);

    for (uint32_t k = 0; k < nr; k++)
        if (e->ops[at + k].kind != LT_PO_REG && e->ops[at + k].kind != LT_PO_SYM)
            return 0;
    return 1;
}

static lt_res_t wbase(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                      const lt_wopd_t *o, uint32_t mi, lt_wadr_t *ad)
{
    const lt_pop_t *q = &e->ops[e->nop - 1u];
    int             sv = (e->nop == o->nreg + 2u);
    int32_t         ln, l0, l1, x;

    assert(b != NULL && vm != NULL && e != NULL && o != NULL && ad != NULL);
    assert(mi < e->nop);

    ad->base = named(b, vm, &e->ops[mi], e->line);
    ad->esz  = lt_itbits(o->ty) / 8u;
    ad->strd = LT_V_NONE;
    /* per ptx-isa-full 9.7.14.4.2 */
    ad->kstr = ad->col ? o->dim[0] : o->dim[1];
    if (sv && q->kind == LT_PO_IMM) ad->kstr = (uint32_t)q->imm;
    else if (sv) ad->strd = wcvt(b, named(b, vm, q, e->line), e->line);
    if (ad->base == LT_V_NONE || (sv && q->kind != LT_PO_IMM
                                  && ad->strd == LT_V_NONE))
        return LT_EHOLE;

    ln = lt_bval(b);
    if (ln == LT_V_NONE || lt_bemit(b, LT_IR_SREG, LT_IT_U32, &ln, 1u,
                                    (int64_t)LT_SR_LANE, e->line) != LT_OK)
        return LT_EFULL;
    l0 = wcvt(b, wlpart(b, o->map, ln, ad->col ? 1u : 0u, e->line), e->line);
    l1 = wcvt(b, wlpart(b, o->map, ln, ad->col ? 0u : 1u, e->line), e->line);
    x  = (ad->strd != LT_V_NONE) ? ad->strd
                                 : konst(b, (int64_t)ad->kstr, LT_IT_U64, e->line);
    x  = bop(b, LT_IR_IMUL, LT_IT_U64, l0, x, e->line);
    x  = bop(b, LT_IR_IADD, LT_IT_U64, x, l1, e->line);
    x  = bop(b, LT_IR_IMUL, LT_IT_U64, x,
             konst(b, ad->esz, LT_IT_U64, e->line), e->line);
    ad->bofs = bop(b, LT_IR_IADD, LT_IT_U64, x,
                   konst(b, e->ops[mi].off, LT_IT_U64, e->line), e->line);
    return (ad->bofs == LT_V_NONE) ? LT_EFULL : LT_OK;
}

static int32_t woff(lt_blk_t *b, const lt_wopd_t *o, const lt_wadr_t *ad,
                    uint32_t it, uint32_t line)
{
    uint64_t e0 = wepart(o->map, it, 0u);
    uint64_t e1 = wepart(o->map, it, 1u);
    uint64_t el = ad->col ? e1 : e0;
    uint64_t eo = ad->col ? e0 : e1;
    int32_t  x  = ad->bofs;

    assert(b != NULL && o != NULL && ad != NULL);
    assert(ad->esz != 0u);

    if (ad->strd == LT_V_NONE)
        return bop(b, LT_IR_IADD, LT_IT_U64, x,
                   konst(b, (int64_t)((el * ad->kstr + eo) * ad->esz),
                         LT_IT_U64, line), line);
    if (el != 0u)
        x = bop(b, LT_IR_IADD, LT_IT_U64, x,
                bop(b, LT_IR_IMUL, LT_IT_U64, ad->strd,
                    konst(b, (int64_t)(el * ad->esz), LT_IT_U64, line), line),
                line);
    return bop(b, LT_IR_IADD, LT_IT_U64, x,
               konst(b, (int64_t)(eo * ad->esz), LT_IT_U64, line), line);
}

static lt_itype_t wraw(uint32_t bits)
{
    assert(bits == 8u || bits == 16u || bits == 32u);
    assert(bits != 0u);

    return (bits == 8u) ? LT_IT_U8 : (bits == 16u) ? LT_IT_U16 : LT_IT_U32;
}

static int32_t wldreg(lt_blk_t *b, const lt_pdec_t *d, const lt_wopd_t *o,
                      const lt_wadr_t *ad, uint32_t r, uint32_t line)
{
    uint32_t bits = lt_itbits(o->ty);
    uint32_t op   = ad->shr ? (uint32_t)LT_IR_SLOAD : (uint32_t)LT_IR_LOAD;
    int32_t  acc  = LT_V_NONE;

    assert(b != NULL && d != NULL && o != NULL && ad != NULL);
    assert(o->ipr != 0u && o->ipr <= 32u);

    for (uint32_t h = 0; h < o->ipr; h++) {
        int32_t a[3];

        a[0] = lt_bval(b);
        a[1] = ad->base;
        a[2] = woff(b, o, ad, r * o->ipr + h, line);
        if (a[0] == LT_V_NONE || a[2] == LT_V_NONE) return LT_V_NONE;
        if (lt_bemit(b, op, wraw(bits), a, 3u, mann(d, op), line) != LT_OK)
            return LT_V_NONE;
        if (h != 0u)
            a[0] = bop(b, LT_IR_BSHL, LT_IT_U32, a[0],
                       konst(b, (int64_t)(h * bits), LT_IT_U32, line), line);
        acc = (h == 0u) ? a[0] : bop(b, LT_IR_BOR, LT_IT_U32, acc, a[0], line);
    }
    return acc;
}

static lt_res_t wstreg(lt_blk_t *b, const lt_pdec_t *d, const lt_wopd_t *o,
                       const lt_wadr_t *ad, int32_t src, uint32_t r,
                       uint32_t line)
{
    uint32_t bits = lt_itbits(o->ty);
    uint32_t op   = ad->shr ? (uint32_t)LT_IR_SSTORE : (uint32_t)LT_IR_STORE;

    assert(b != NULL && d != NULL && o != NULL && ad != NULL);
    assert(o->ipr != 0u && o->ipr <= 32u);

    for (uint32_t h = 0; h < o->ipr; h++) {
        int32_t a[3];

        a[2] = (h == 0u) ? src
             : bop(b, LT_IR_BSHR, LT_IT_U32, src,
                   konst(b, (int64_t)(h * bits), LT_IT_U32, line), line);
        a[0] = ad->base;
        a[1] = woff(b, o, ad, r * o->ipr + h, line);
        if (a[1] == LT_V_NONE || a[2] == LT_V_NONE) return LT_EFULL;
        if (lt_bemit(b, op, wraw(bits), a, 3u, mann(d, op), line) != LT_OK)
            return LT_EFULL;
    }
    return LT_OK;
}

static lt_res_t wload(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                      const lt_pdec_t *d, const uint32_t *dm)
{
    char      w  = has_mod(d, "a") ? 'a' : has_mod(d, "b") ? 'b' : 'd';
    uint32_t  nn = (uint32_t)LT_IT_NONE;
    uint32_t  ty = (d->ntype == 1u) ? (uint32_t)it_of(d->types[0]) : nn;
    uint32_t  rw = (ty == nn) ? lt_ir_fragn
                 : wrow(dm, w == 'a' ? ty : nn, w == 'b' ? ty : nn,
                        w == 'd' ? ty : nn);
    lt_wopd_t o;
    lt_wadr_t ad;
    lt_res_t  rc;

    assert(b != NULL && vm != NULL && e != NULL);
    assert(d != NULL && dm != NULL);

    if (rw >= lt_ir_fragn || !wopd(&lt_ir_frag[rw], w, &o))
        return LT_WA(LT_W_MATFRAG, LT_EHOLE, nmof(e->name, e->namen), e->line);
    if (e->vec != o.nreg || e->nop < o.nreg + 1u || e->nop > o.nreg + 2u
        || e->ops[o.nreg].kind != LT_PO_MEM || !wregs(e, 0u, o.nreg))
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, e->vec, o.nreg);
    ad.col = (uint8_t)has_mod(d, "col");
    ad.shr = (uint8_t)has_mod(d, "shared");
    rc = wbase(b, vm, e, &o, o.nreg, &ad);
    if (rc != LT_OK) return rc;

    for (uint32_t r = 0; r < o.nreg; r++) {
        int32_t a[2];

        a[1] = wldreg(b, d, &o, &ad, r, e->line);
        a[0] = named(b, vm, &e->ops[r], e->line);
        if (a[0] == LT_V_NONE || a[1] == LT_V_NONE) return LT_EFULL;
        if (lt_bemit(b, LT_IR_MOV, LT_IT_B32, a, 2u, 0, e->line) != LT_OK)
            return LT_EFULL;
    }
    return LT_OK;
}

static lt_res_t wstore(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                       const lt_pdec_t *d, const uint32_t *dm)
{
    uint32_t  nn = (uint32_t)LT_IT_NONE;
    uint32_t  ty = (d->ntype == 1u) ? (uint32_t)it_of(d->types[0]) : nn;
    uint32_t  rw = (ty == nn) ? lt_ir_fragn : wrow(dm, nn, nn, ty);
    lt_wopd_t o;
    lt_wadr_t ad;
    lt_res_t  rc;

    assert(b != NULL && vm != NULL && e != NULL);
    assert(d != NULL && dm != NULL);

    if (rw >= lt_ir_fragn || !wopd(&lt_ir_frag[rw], 'd', &o))
        return LT_WA(LT_W_MATFRAG, LT_EHOLE, nmof(e->name, e->namen), e->line);
    if (e->vec != o.nreg || e->nop < o.nreg + 1u || e->nop > o.nreg + 2u
        || e->ops[0].kind != LT_PO_MEM || !wregs(e, 1u, o.nreg))
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, e->vec, o.nreg);
    ad.col = (uint8_t)has_mod(d, "col");
    ad.shr = (uint8_t)has_mod(d, "shared");
    rc = wbase(b, vm, e, &o, 0u, &ad);
    if (rc != LT_OK) return rc;

    for (uint32_t r = 0; r < o.nreg; r++) {
        int32_t s = named(b, vm, &e->ops[1u + r], e->line);

        if (s == LT_V_NONE) return LT_EHOLE;
        rc = wstreg(b, d, &o, &ad, s, r, e->line);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}

static int32_t wrun(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                    uint32_t at, uint32_t nr)
{
    int32_t v[LT_MAX_POPS], w[2];

    assert(b != NULL && vm != NULL && e != NULL);
    assert(nr != 0u && at + nr <= e->nop && e->nop <= LT_MAX_POPS);

    for (uint32_t k = 0; k < nr; k++)
        if ((v[k] = lt_bval(b)) == LT_V_NONE) return LT_V_NONE;
    for (uint32_t k = 0; k < nr; k++) {
        w[0] = v[k];
        w[1] = named(b, vm, &e->ops[at + k], e->line);
        if (w[1] == LT_V_NONE
            || lt_bemit(b, LT_IR_MOV, LT_IT_B32, w, 2u, 0, e->line) != LT_OK)
            return LT_V_NONE;
    }
    return v[0];
}

static lt_res_t wmmul(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                      const uint32_t *dm, const uint32_t *ty)
{
    uint32_t  nn = (uint32_t)LT_IT_NONE;
    uint32_t  tc = ty[2];
    uint32_t  rw = (tc == nn) ? lt_ir_fragn : wrow(dm, ty[0], ty[1], tc);
    lt_wopd_t oa, ob, od;
    int32_t   run[2], a[4];

    assert(b != NULL && vm != NULL && e != NULL);
    assert(dm != NULL && ty != NULL);

    if (rw >= lt_ir_fragn || !wopd(&lt_ir_frag[rw], 'a', &oa)
        || !wopd(&lt_ir_frag[rw], 'b', &ob) || !wopd(&lt_ir_frag[rw], 'd', &od))
        return LT_WA(LT_W_MATFRAG, LT_EHOLE, nmof(e->name, e->namen), e->line);
    if (e->nop != e->vec || e->nop != 2u * od.nreg + oa.nreg + ob.nreg
        || !wregs(e, 0u, e->nop))
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, e->nop, 2u * od.nreg + oa.nreg + ob.nreg);

    run[0] = wrun(b, vm, e, od.nreg, oa.nreg);
    run[1] = wrun(b, vm, e, od.nreg + oa.nreg, ob.nreg);
    if (run[0] == LT_V_NONE || run[1] == LT_V_NONE) return LT_EFULL;

    for (uint32_t r = 0; r < od.nreg; r++) {
        a[0] = named(b, vm, &e->ops[r], e->line);
        a[1] = run[0];
        a[2] = run[1];
        a[3] = named(b, vm, &e->ops[e->nop - od.nreg + r], e->line);
        if (a[0] == LT_V_NONE || a[3] == LT_V_NONE) return LT_EFULL;
        if (lt_bemit(b, LT_IR_FRAG, tc, a, 4u, LT_MMPACK(rw, r), e->line)
            != LT_OK) return LT_EFULL;
    }
    return LT_OK;
}

static lt_res_t pwmma(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e)
{
    lt_pdec_t d;
    uint32_t  dm[3] = { 0u, 0u, 0u };
    int       ld, st, mm, nl;

    assert(b != NULL && vm != NULL);
    assert(e != NULL && is_wmma(e));

    if (lt_pdec(e->name, e->namen, &d) != LT_OK || !wshape(&d, dm))
        return LT_W1(LT_W_NORULE, LT_EHOLE, nmof(e->name, e->namen));
    ld = has_mod(&d, "load");
    st = has_mod(&d, "store");
    mm = has_mod(&d, "mma");
    nl = has_mod(&d, "a") + has_mod(&d, "b") + has_mod(&d, "c");
    if (ld + st + mm != 1 || nl != ld || has_mod(&d, "d") != st
        || (mm == 0 && has_mod(&d, "row") == has_mod(&d, "col")))
        return LT_W1(LT_W_NORULE, LT_EHOLE, nmof(e->name, e->namen));
    if (e->pred != NULL)
        return LT_WA(LT_W_MATEXEC, LT_EHOLE, nmof(e->name, e->namen), e->line);

    b->wave = 32u;
    if (mm != 0) {
        uint32_t ty[3] = { (uint32_t)LT_IT_F16, (uint32_t)LT_IT_F16,
                           (uint32_t)LT_IT_NONE };

        if (d.ntype == 2u && d.types[0] == d.types[1])
            ty[2] = (uint32_t)it_of(d.types[0]);
        return wmmul(b, vm, e, dm, ty);
    }
    return (ld != 0) ? wload(b, vm, e, &d, dm) : wstore(b, vm, e, &d, dm);
}

/* ---- ld.param off a parameter wider than a slot ---- */

static uint32_t pwide(const lt_pfn_t *fn, const lt_pop_t *o)
{
    assert(o != NULL);

    assert(fn != NULL);

    if (o->kind != LT_PO_MEM || o->s == NULL) return fn->nparam;
    for (uint32_t i = 0; i < fn->nparam; i++)
        if (fn->pnn[i] == o->n && memcmp(fn->pnm[i], o->s, o->n) == 0)
            return (fn->psz[i] > 8u) ? i : fn->nparam;
    return fn->nparam;
}

static lt_res_t pldp(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                     const lt_pel_t *e)
{
    lt_pdec_t d;
    uint32_t  i;
    int32_t   a[3];

    assert(b != NULL && vm != NULL && e != NULL);

    i = pwide(fn, &e->ops[1]);
    assert(i < fn->nparam);
    if (e->pred != NULL || e->vec != 0u || e->ops[0].kind != LT_PO_REG)
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, e->nop, 2u);
    if (lt_pdec(e->name, e->namen, &d) != LT_OK || d.ntype != 1u)
        return LT_W1(LT_W_BADSYN, LT_EBAD, nmof(e->name, e->namen));

    a[0] = lt_bval(b);
    a[1] = konst(b, (int64_t)i, LT_IT_U32, e->line);
    if (a[0] == LT_V_NONE || a[1] == LT_V_NONE
        || lt_bemit(b, LT_IR_ARG, LT_IT_U64, a, 2u, 0, e->line) != LT_OK)
        return LT_EFULL;
    a[1] = a[0];
    a[2] = konst(b, e->ops[1].off, LT_IT_U64, e->line);
    a[0] = lt_bval(b);
    if (a[0] == LT_V_NONE || a[2] == LT_V_NONE
        || lt_bemit(b, LT_IR_LOAD, it_of(d.types[0]), a, 3u, 0, e->line)
           != LT_OK)
        return LT_EFULL;
    a[1] = a[0];
    a[0] = named(b, vm, &e->ops[0], e->line);
    if (a[0] == LT_V_NONE
        || lt_bemit(b, LT_IR_MOV, it_of(d.types[0]), a, 2u, 0, e->line)
           != LT_OK)
        return LT_EFULL;
    return LT_OK;
}

/* ---- ld.param into the middle of a parameter a slot holds ---- */

static uint32_t pmid(const lt_pfn_t *fn, const lt_pop_t *o)
{
    assert(o != NULL);
    assert(fn != NULL);

    if (o->kind != LT_PO_MEM || o->s == NULL || o->off <= 0) return fn->nparam;
    for (uint32_t i = 0; i < fn->nparam; i++)
        if (fn->pnn[i] == o->n && memcmp(fn->pnm[i], o->s, o->n) == 0)
            return (fn->psz[i] <= 8u && (uint64_t)o->off < fn->psz[i])
                ? i : fn->nparam;
    return fn->nparam;
}

static lt_res_t pldo(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                     const lt_pel_t *e)
{
    lt_pdec_t d;
    uint32_t  i;
    int32_t   a[2], v;

    assert(b != NULL && vm != NULL && e != NULL);

    i = pmid(fn, &e->ops[1]);
    assert(i < fn->nparam);
    if (e->pred != NULL || e->vec != 0u || e->ops[0].kind != LT_PO_REG)
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, e->nop, 2u);
    if (lt_pdec(e->name, e->namen, &d) != LT_OK || d.ntype != 1u)
        return LT_W1(LT_W_BADSYN, LT_EBAD, nmof(e->name, e->namen));

    a[0] = lt_bval(b);
    a[1] = konst(b, (int64_t)i, LT_IT_U32, e->line);
    if (a[0] == LT_V_NONE || a[1] == LT_V_NONE
        || lt_bemit(b, LT_IR_ARG, LT_IT_U64, a, 2u, 0, e->line) != LT_OK)
        return LT_EFULL;
    v = bop(b, LT_IR_BSHR, LT_IT_U64, a[0],
            konst(b, e->ops[1].off * 8, LT_IT_U64, e->line), e->line);
    if (v == LT_V_NONE) return LT_EFULL;
    a[1] = v;
    a[0] = named(b, vm, &e->ops[0], e->line);
    if (a[0] == LT_V_NONE
        || lt_bemit(b, LT_IR_MOV, it_of(d.types[0]), a, 2u, 0, e->line)
           != LT_OK)
        return LT_EFULL;
    return LT_OK;
}

/* ---- .param slots in a function ---- */

static uint32_t slwrd(uint32_t sz)
{
    assert(sz != 0u);
    assert(sz <= LT_MAX_PSPC);

    return (sz <= 4u) ? 4u : 8u;
}

static const lt_pslt_t *sltget(const lt_pcx_t *cx, const char *s, uint32_t n)
{
    uint32_t sb;

    assert(cx != NULL && cx->nfrm != 0u);
    assert(cx->nslt <= LT_MAX_PSLT);

    sb = cx->frm[cx->nfrm - 1u].sb;
    for (uint32_t i = cx->nslt; i > sb; i--) {
        const lt_pslt_t *k = &cx->slt[i - 1u];

        if (k->n == n && n != 0u && memcmp(k->s, s, n) == 0) return k;
    }
    return NULL;
}

static lt_res_t sltput(lt_pcx_t *cx, const char *s, uint32_t n, uint32_t sz,
                       int32_t v, uint32_t line)
{
    assert(cx != NULL);
    assert(v >= 0);

    if (cx->nslt >= LT_MAX_PSLT)
        return LT_WHY(LT_W_TOOSYM, LT_EFULL, nmof(s, n), line, cx->nslt,
                      LT_MAX_PSLT);
    cx->slt[cx->nslt].s  = s;
    cx->slt[cx->nslt].n  = n;
    cx->slt[cx->nslt].sz = sz;
    cx->slt[cx->nslt].v  = v;
    cx->nslt++;
    return LT_OK;
}

static lt_res_t sltnew(lt_blk_t *b, lt_pcx_t *cx, const char *s, uint32_t n,
                       uint32_t sz, uint32_t line)
{
    uint32_t ws = slwrd(sz);
    uint32_t nw = (sz + ws - 1u) / ws;
    int32_t  v0 = LT_V_NONE;

    assert(b != NULL && cx != NULL);
    assert(nw != 0u);

    for (uint32_t k = 0; k < nw; k++) {
        int32_t v = lt_bval(b);

        if (v == LT_V_NONE) return LT_EFULL;
        if (k == 0u) v0 = v;
    }
    for (uint32_t k = 0; k < nw; k++) {
        int32_t v = v0 + (int32_t)k;

        if (lt_bemit(b, LT_IR_CONST, utyp(ws * 8u), &v, 1u, 0, line) != LT_OK)
            return LT_EFULL;
    }
    return sltput(cx, s, n, sz, v0, line);
}

static lt_res_t pmov(lt_blk_t *b, lt_itype_t ty, int32_t d, int32_t s,
                     uint32_t line)
{
    int32_t a[2];

    assert(b != NULL);
    assert(ty < LT_IT_COUNT);

    a[0] = d;
    a[1] = s;
    if (d == LT_V_NONE || s == LT_V_NONE) return LT_EHOLE;
    return lt_bemit(b, LT_IR_MOV, ty, a, 2u, 0, line);
}

static lt_res_t sltld(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                      int32_t v, uint32_t ws, uint32_t sh, lt_itype_t ty)
{
    lt_itype_t ut = utyp(ws * 8u);
    uint32_t   w  = lt_itbits(ty);
    lt_itype_t nt = (lt_itcls(ty) == LT_TC_FLOAT) ? utyp(w) : ty;

    assert(b != NULL && vm != NULL && e != NULL);
    assert(sh + w <= ws * 8u);

    if (sh != 0u)
        v = bop(b, LT_IR_BSHR, ut, v, konst(b, (int64_t)sh, ut, e->line),
                e->line);
    if (w != ws * 8u) v = vcvt(b, v, nt, ut, e->line);
    return pmov(b, ty, named(b, vm, &e->ops[0], e->line), v, e->line);
}

static lt_res_t sltst(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                      int32_t v, uint32_t ws, uint32_t sh, lt_itype_t ty)
{
    static const int32_t NT[LT_MAX_LTMP] = { LT_V_NONE, LT_V_NONE };
    lt_itype_t ut = utyp(ws * 8u);
    uint32_t   w  = lt_itbits(ty);
    int32_t    x  = resolve(b, vm, NULL, e, 1, NT, ty);
    int32_t    k;
    uint64_t   mk;

    assert(b != NULL && vm != NULL && e != NULL);
    assert(sh + w <= ws * 8u);

    if (w == ws * 8u) return pmov(b, ut, v, x, e->line);

    mk = ((((uint64_t)1 << w) - 1u) << sh);
    mk = ~mk & (UINT64_MAX >> (64u - ws * 8u));
    x  = vcvt(b, x, ut, utyp(w), e->line);
    if (sh != 0u)
        x = bop(b, LT_IR_BSHL, ut, x, konst(b, (int64_t)sh, ut, e->line),
                e->line);
    k = bop(b, LT_IR_BAND, ut, v, konst(b, (int64_t)mk, ut, e->line), e->line);
    x = bop(b, LT_IR_BOR, ut, k, x, e->line);
    return pmov(b, ut, v, x, e->line);
}

static lt_res_t pslot(lt_blk_t *b, lt_vmap_t *vm, const lt_pslt_t *s,
                      const lt_pel_t *e)
{
    int        st = (e->name[0] == 's');
    int64_t    of = e->ops[st ? 0 : 1].off;
    uint32_t   ws = slwrd(s->sz), w, sh;
    lt_pdec_t  d;
    lt_itype_t ty;
    int32_t    v;

    assert(b != NULL && vm != NULL);
    assert(e->nop == 2u);

    if (lt_pdec(e->name, e->namen, &d) != LT_OK)
        return LT_W1(LT_W_BADSYN, LT_EBAD, nmof(e->name, e->namen));
    ty = (d.ntype == 1u) ? it_of(d.types[0]) : LT_IT_NONE;
    w  = (ty == LT_IT_NONE || ty == LT_IT_PRED) ? 0u : lt_itbits(ty) / 8u;
    if (w == 0u || !mods_ok(&d, "param") || (!st && e->ops[0].kind != LT_PO_REG))
        return LT_W1(LT_W_NORULE, LT_EHOLE, nmof(e->name, e->namen));
    if (of < 0 || of > (int64_t)s->sz || (uint32_t)of + w > s->sz
        || (uint32_t)of % w != 0u)
        return LT_WHY(LT_W_PRMOVER, LT_EHOLE, nmof(s->s, s->n), e->line,
                      (uint32_t)of, s->sz);

    v  = s->v + (int32_t)((uint32_t)of / ws);
    sh = ((uint32_t)of % ws) * 8u;
    return st ? sltst(b, vm, e, v, ws, sh, ty) : sltld(b, vm, e, v, ws, sh, ty);
}

/* per ptx-isa-full 5.1.6.4 */
static int pslots(lt_blk_t *b, lt_vmap_t *vm, lt_pcx_t *cx,
                  const lt_pel_t *e, lt_res_t *rc)
{
    const lt_pslt_t *s = NULL;
    lt_ptk_t         t = { LT_P_IDENT, e->name, e->namen, e->line };
    const lt_pop_t  *o;
    int32_t          g;

    assert(cx != NULL && rc != NULL);
    assert(e->kind == LT_PE_INSN);

    if (!is_mrsh(&t)) return 0;
    o = &e->ops[e->name[0] == 's' ? 0 : 1];
    if (e->nop == 2u && o->kind == LT_PO_MEM) s = sltget(cx, o->s, o->n);
    if (s == NULL) {
        if (cx->nfrm <= 1u) return 0;
        *rc = LT_WA(LT_W_NOSLOT, LT_EHOLE, nmof(o->s, o->n), e->line);
        return 1;
    }
    if (e->pred == NULL) { *rc = pslot(b, vm, s, e); return 1; }

    *rc = LT_EFULL;
    g   = pguard(b, vm, e, e->pneg);
    if (g == LT_V_NONE
        || lt_bemit(b, LT_IR_PUSHEXEC, LT_IT_NONE, NULL, 0u, 0, e->line) != LT_OK
        || lt_bemit(b, LT_IR_ANDEXEC, LT_IT_PRED, &g, 1u, 0, e->line) != LT_OK)
        return 1;
    *rc = pslot(b, vm, s, e);
    if (*rc == LT_OK)
        *rc = lt_bemit(b, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, e->line);
    return 1;
}

/* ---- shfl, a lane computed from the mode ---- */

/* per ptx-isa-full 9.7.9.6 */
static int32_t pshflj(lt_blk_t *b, const lt_pdec_t *d, int32_t ln, int32_t bv,
                      int32_t seg, int32_t nseg, int32_t mx, int32_t *pv,
                      uint32_t line)
{
    int32_t j, a[3];

    assert(b != NULL && d != NULL && pv != NULL);

    if (has_mod(d, "up")) {
        j = bop(b, LT_IR_ISUB, LT_IT_I32, ln, bv, line);
        a[0] = lt_bval(b); a[1] = j; a[2] = mx;
        if (j == LT_V_NONE || a[0] == LT_V_NONE
            || lt_bemit(b, LT_IR_CMP, LT_IT_I32, a, 3u, (int64_t)LT_CM_GE, line)
               != LT_OK) return LT_V_NONE;
        *pv = a[0];
        return j;
    }
    if (has_mod(d, "down"))      j = bop(b, LT_IR_IADD, LT_IT_U32, ln, bv, line);
    else if (has_mod(d, "bfly")) j = bop(b, LT_IR_BXOR, LT_IT_U32, ln, bv, line);
    else j = bop(b, LT_IR_BOR, LT_IT_U32, bop(b, LT_IR_BAND, LT_IT_U32, ln, seg, line),
                 bop(b, LT_IR_BAND, LT_IT_U32, bv, nseg, line), line);
    a[0] = lt_bval(b); a[1] = j; a[2] = mx;
    if (j == LT_V_NONE || a[0] == LT_V_NONE
        || lt_bemit(b, LT_IR_CMP, LT_IT_U32, a, 3u, (int64_t)LT_CM_LE, line)
           != LT_OK) return LT_V_NONE;
    *pv = a[0];
    return j;
}

static lt_res_t pshfl(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                      const lt_pel_t *e)
{
    lt_pdec_t d;
    int32_t   tmp[LT_MAX_LTMP] = { LT_V_NONE, LT_V_NONE };
    int32_t   f1f, a, bv, c, ln, seg, nseg, mx, j, pv, x[4];

    assert(b != NULL && vm != NULL && e != NULL);

    if (lt_pdec(e->name, e->namen, &d) != LT_OK)
        return LT_W1(LT_W_BADSYN, LT_EBAD, nmof(e->name, e->namen));
    if (!has_mod(&d, "up") && !has_mod(&d, "down") && !has_mod(&d, "bfly")
        && !has_mod(&d, "idx"))
        return LT_W1(LT_W_NORULE, LT_EHOLE, nmof(e->name, e->namen));
    if (e->nop != 5u || e->ops[0].kind != LT_PO_REG)
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, e->nop, 5u);

    b->wave = 32u;
    f1f = konst(b, 0x1f, LT_IT_U32, e->line);
    a   = resolve(b, vm, fn, e, 1, tmp, LT_IT_B32);
    bv  = resolve(b, vm, fn, e, 2, tmp, LT_IT_U32);
    c   = resolve(b, vm, fn, e, 3, tmp, LT_IT_U32);
    ln  = lt_bval(b);
    if (a == LT_V_NONE || bv == LT_V_NONE || c == LT_V_NONE || ln == LT_V_NONE
        || lt_bemit(b, LT_IR_SREG, LT_IT_U32, &ln, 1u, (int64_t)LT_SR_LANE,
                    e->line) != LT_OK)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, nmof(e->name, e->namen), e->line);

    bv   = bop(b, LT_IR_BAND, LT_IT_U32, bv, f1f, e->line);
    seg  = bop(b, LT_IR_BAND, LT_IT_U32,
               bop(b, LT_IR_BSHR, LT_IT_U32, c, konst(b, 8, LT_IT_U32, e->line),
                   e->line), f1f, e->line);
    nseg = bop(b, LT_IR_BXOR, LT_IT_U32, seg, f1f, e->line);
    mx   = bop(b, LT_IR_BOR, LT_IT_U32,
               bop(b, LT_IR_BAND, LT_IT_U32, ln, seg, e->line),
               bop(b, LT_IR_BAND, LT_IT_U32,
                   bop(b, LT_IR_BAND, LT_IT_U32, c, f1f, e->line), nseg, e->line),
               e->line);
    j = pshflj(b, &d, ln, bv, seg, nseg, mx, &pv, e->line);
    if (j == LT_V_NONE) return LT_EFULL;
    x[0] = lt_bval(b); x[1] = j; x[2] = konst(b, 32, LT_IT_U32, e->line); x[3] = pv;
    if (x[0] == LT_V_NONE
        || lt_bemit(b, LT_IR_SEL, LT_IT_U32, x, 4u, 0, e->line) != LT_OK)
        return LT_EFULL;
    j = x[0];
    x[0] = lt_bval(b); x[1] = a; x[2] = j;
    if (x[0] == LT_V_NONE
        || lt_bemit(b, LT_IR_SHFLOWN, LT_IT_B32, x, 3u, 0, e->line) != LT_OK)
        return LT_EFULL;
    x[1] = x[0];
    x[0] = named(b, vm, &e->ops[0], e->line);
    if (x[0] == LT_V_NONE
        || lt_bemit(b, LT_IR_MOV, LT_IT_B32, x, 2u, 0, e->line) != LT_OK)
        return LT_EFULL;
    return LT_OK;
}

/* ---- mov, the pack and unpack forms ---- */

static lt_itype_t utyp(uint32_t w)
{
    assert(w >= 8u);
    assert(w <= 64u);

    return (w == 8u) ? LT_IT_U8 : (w == 16u) ? LT_IT_U16
         : (w == 32u) ? LT_IT_U32 : LT_IT_U64;
}

static int32_t vcvt(lt_blk_t *b, int32_t x, lt_itype_t to, lt_itype_t fr,
                    uint32_t line)
{
    int32_t a[2];

    assert(b != NULL);
    assert(to < LT_IT_COUNT && fr < LT_IT_COUNT);

    if (x == LT_V_NONE) return LT_V_NONE;
    a[0] = lt_bval(b);
    a[1] = x;
    if (a[0] == LT_V_NONE) return LT_V_NONE;
    return (lt_bemit(b, LT_IR_CVT, to, a, 2u, LT_CPACK(LT_RM_RNE, fr),
                     line) == LT_OK) ? a[0] : LT_V_NONE;
}

/* per ptx-isa-full 9.7.9.4 */
static lt_res_t pack(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                     uint32_t t)
{
    uint32_t   w  = t / e->vec;
    lt_itype_t ut = utyp(t), ue = utyp(w);
    int32_t    m[2] = { LT_V_NONE, LT_V_NONE }, v;

    assert(b != NULL && vm != NULL);
    assert(e->vat == 1u && e->nop == e->vec + 1u);

    for (uint32_t k = 0; k < e->vec; k++) {
        v = vcvt(b, named(b, vm, &e->ops[1u + k], e->line), ut, ue, e->line);
        if (k != 0u)
            v = bop(b, LT_IR_BSHL, ut, v,
                    konst(b, (int64_t)(k * w), ut, e->line), e->line);
        m[1] = (k == 0u) ? v : bop(b, LT_IR_BOR, ut, m[1], v, e->line);
        if (m[1] == LT_V_NONE) return LT_EFULL;
    }
    m[0] = named(b, vm, &e->ops[0], e->line);
    if (m[0] == LT_V_NONE) return LT_EFULL;
    return lt_bemit(b, LT_IR_MOV, ut, m, 2u, 0, e->line);
}

/* per ptx-isa-full 9.7.9.4 */
static lt_res_t unpack(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                       uint32_t t)
{
    uint32_t   w  = t / e->vec;
    lt_itype_t ut = utyp(t), ue = utyp(w);
    int32_t    m[2], s;

    assert(b != NULL && vm != NULL);
    assert(e->vat == 0u && e->nop == e->vec + 1u);

    s = named(b, vm, &e->ops[e->vec], e->line);
    if (s == LT_V_NONE) return LT_EFULL;
    for (uint32_t k = 0; k < e->vec; k++) {
        const lt_pop_t *o = &e->ops[k];

        if (o->n == 1u && o->s[0] == '_') continue;
        m[1] = (k == 0u) ? s
             : bop(b, LT_IR_BSHR, ut, s,
                   konst(b, (int64_t)(k * w), ut, e->line), e->line);
        m[1] = vcvt(b, m[1], ue, ut, e->line);
        m[0] = named(b, vm, o, e->line);
        if (m[0] == LT_V_NONE || m[1] == LT_V_NONE
            || lt_bemit(b, LT_IR_MOV, ue, m, 2u, 0, e->line) != LT_OK)
            return LT_EFULL;
    }
    return LT_OK;
}

static lt_res_t pkmov(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                      const lt_pdec_t *d)
{
    uint32_t t;

    assert(b != NULL && vm != NULL);
    assert(e != NULL && d != NULL);

    t = (d->ntype == 1u && d->types[0] >= LT_PT_B16 && d->types[0] <= LT_PT_B64)
      ? lt_itbits((uint32_t)it_of(d->types[0])) : 0u;
    if (e->pred != NULL || t == 0u || (e->vec != 2u && e->vec != 4u)
        || e->nop != e->vec + 1u || t / e->vec < 8u || e->vat > 1u
        || !wregs(e, 0u, e->nop))
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, e->vec, e->vat);
    return (e->vat == 1u) ? pack(b, vm, e, t) : unpack(b, vm, e, t);
}

/* ---- mma and ldmatrix, the warp forms ---- */

static int is_pfx(const lt_pel_t *e, const char *p)
{
    uint32_t k = (uint32_t)strlen(p);

    assert(e != NULL && p != NULL);
    assert(e->name != NULL || e->namen == 0u);

    return e->kind == LT_PE_INSN && e->namen > k && memcmp(e->name, p, k) == 0;
}

/* per ptx-isa-full 9.7.14.5 */
static lt_res_t pmma(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e)
{
    lt_pdec_t d;
    uint32_t  dm[3] = { 0u, 0u, 0u }, ty[3];

    assert(b != NULL && vm != NULL);
    assert(e != NULL && is_pfx(e, "mma."));

    if (lt_pdec(e->name, e->namen, &d) != LT_OK || !wshape(&d, dm)
        || !has_mod(&d, "row") || !has_mod(&d, "col") || d.ntype != 4u
        || d.types[0] != d.types[3])
        return LT_W1(LT_W_NORULE, LT_EHOLE, nmof(e->name, e->namen));
    if (e->pred != NULL)
        return LT_WA(LT_W_MATEXEC, LT_EHOLE, nmof(e->name, e->namen), e->line);

    ty[0] = (uint32_t)it_of(d.types[1]);
    ty[1] = (uint32_t)it_of(d.types[2]);
    ty[2] = (uint32_t)it_of(d.types[0]);
    b->wave = 32u;
    return wmmul(b, vm, e, dm, ty);
}

static int32_t ldmrow(lt_blk_t *b, int32_t addr, int32_t g, int32_t off,
                      uint32_t mi, uint32_t line)
{
    int32_t a[3], p0;

    assert(b != NULL);
    assert(mi < 4u);

    p0 = bop(b, LT_IR_IADD, LT_IT_U32, g,
             konst(b, (int64_t)mi * 8, LT_IT_U32, line), line);
    a[0] = lt_bval(b); a[1] = addr; a[2] = p0;
    if (a[0] == LT_V_NONE || p0 == LT_V_NONE
        || lt_bemit(b, LT_IR_SHUFFLE, LT_IT_U64, a, 3u, 0, line) != LT_OK)
        return LT_V_NONE;
    a[1] = a[0]; a[0] = lt_bval(b); a[2] = off;
    if (a[0] == LT_V_NONE
        || lt_bemit(b, LT_IR_SLOAD, LT_IT_B32, a, 3u, 0, line) != LT_OK)
        return LT_V_NONE;
    return a[0];
}

/* per ptx-isa-full 9.7.14.5.15 */
static lt_res_t pldm(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e)
{
    lt_pdec_t d;
    uint32_t  nm;
    int32_t   ln, g, off, addr, w[2];

    assert(b != NULL && vm != NULL);
    assert(e != NULL && is_pfx(e, "ldmatrix."));

    if (lt_pdec(e->name, e->namen, &d) != LT_OK)
        return LT_W1(LT_W_BADSYN, LT_EBAD, nmof(e->name, e->namen));
    nm = has_mod(&d, "x1") ? 1u : has_mod(&d, "x2") ? 2u
       : has_mod(&d, "x4") ? 4u : 0u;
    if (nm == 0u || !has_mod(&d, "m8n8") || has_mod(&d, "trans")
        || d.ntype != 1u || d.types[0] != LT_PT_B16)
        return LT_WA(LT_W_MATFRAG, LT_EHOLE, nmof(e->name, e->namen), e->line);
    if (e->pred != NULL)
        return LT_WA(LT_W_MATEXEC, LT_EHOLE, nmof(e->name, e->namen), e->line);
    if (e->vec != nm || e->nop != nm + 1u || e->ops[nm].kind != LT_PO_MEM
        || !wregs(e, 0u, nm))
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, e->vec, nm);

    b->wave = 32u;
    ln   = lt_bval(b);
    addr = named(b, vm, &e->ops[nm], e->line);
    if (ln == LT_V_NONE || addr == LT_V_NONE
        || lt_bemit(b, LT_IR_SREG, LT_IT_U32, &ln, 1u, (int64_t)LT_SR_LANE,
                    e->line) != LT_OK) return LT_EFULL;
    g   = bop(b, LT_IR_BSHR, LT_IT_U32, ln, konst(b, 2, LT_IT_U32, e->line),
              e->line);
    off = bop(b, LT_IR_BSHL, LT_IT_U32,
              bop(b, LT_IR_BAND, LT_IT_U32, ln,
                  konst(b, 3, LT_IT_U32, e->line), e->line),
              konst(b, 2, LT_IT_U32, e->line), e->line);
    off = bop(b, LT_IR_IADD, LT_IT_U64, wcvt(b, off, e->line),
              konst(b, e->ops[nm].off, LT_IT_U64, e->line), e->line);

    for (uint32_t mi = 0; mi < nm; mi++) {
        w[1] = ldmrow(b, addr, g, off, mi, e->line);
        w[0] = named(b, vm, &e->ops[mi], e->line);
        if (w[0] == LT_V_NONE || w[1] == LT_V_NONE
            || lt_bemit(b, LT_IR_MOV, LT_IT_B32, w, 2u, 0, e->line) != LT_OK)
            return LT_EFULL;
    }
    return LT_OK;
}

/* A vector access is one access an element, since no guest here has a value
   wider than 64 bits and the address is the only thing that moves. The
   element size comes from the type, so .v4.f32 steps four and .v2.f64 two. */

static lt_res_t pelem(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn,
                      lt_pcx_t *cx, const lt_pel_t *e)
{
    lt_lrule_t r;
    lt_pdec_t  d;
    lt_pel_t   ev;
    uint32_t   k, mi, w;

    assert(b != NULL && vm != NULL && e != NULL);
    assert(e->vec <= LT_MAX_POPS);

    if (e->vec == 0u || e->kind != LT_PE_INSN) return pflat(b, vm, fn, cx, e);
    if (is_wmma(e)) return pwmma(b, vm, e);
    if (is_pfx(e, "mma.")) return pmma(b, vm, e);
    if (is_pfx(e, "ldmatrix.")) return pldm(b, vm, e);

    if (lt_pdec(e->name, e->namen, &d) != LT_OK)
        return LT_W1(LT_W_BADSYN, LT_EBAD, nmof(e->name, e->namen));
    if (lt_plow(&d, lt_of(&d), &r) == LT_OK && r.nstep == 0u && r.why != 0u)
        return LT_WA(r.why, LT_EHOLE, r.base, e->line);
    if (d.basen == 3u && memcmp(d.base, "mov", 3u) == 0)
        return pkmov(b, vm, e, &d);

    if (e->nop != e->vec + 1u || e->vec < 2u)
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, e->nop, e->vec + 1u);

    mi = LT_MAX_POPS;
    for (k = 0; k < e->nop; k++)
        if (e->ops[k].kind == LT_PO_MEM) { if (mi != LT_MAX_POPS) mi = 0u; else mi = k; }
    if (mi != 0u && mi != e->vec)
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, mi, e->vec);

    w = (d.ntype > 0u) ? lt_itbits((uint32_t)it_of(d.types[0])) / 8u : 0u;
    if (w == 0u)
        return LT_WHY(LT_W_VECOPND, LT_EHOLE, nmof(e->name, e->namen),
                      e->line, 0u, e->vec);

    for (k = 0; k < e->vec; k++) {
        lt_res_t rc;
        ev = *e;
        ev.vec = 0u;
        ev.nop = 2u;
        ev.ops[mi == 0u ? 0u : 1u] = e->ops[mi];
        ev.ops[mi == 0u ? 0u : 1u].off += (int64_t)(k * w);
        ev.ops[mi == 0u ? 1u : 0u] = e->ops[mi == 0u ? 1u + k : k];
        rc = pflat(b, vm, fn, cx, &ev);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}

lt_res_t
lt_pemit(lt_blk_t *b, lt_vmap_t *vm, const lt_pfn_t *fn, const lt_pel_t *e)
{
    assert(b != NULL && vm != NULL);
    assert(e != NULL);

    return pelem(b, vm, fn, NULL, e);
}

/* ---- A call lowered in place ---- */

#define HIDE 0x80

static uint32_t cfind(const lt_pmod_t *m, const lt_pel_t *e)
{
    assert(m != NULL && e != NULL);
    assert(m->nfn <= LT_MAX_PFN);

    if (e->ind != 0u || e->cal == NULL) return m->nfn;
    for (uint32_t i = 0; i < m->nfn; i++)
        if (m->fns[i].entry == 0u && m->fns[i].nmn == e->caln
            && memcmp(m->fns[i].nm, e->cal, e->caln) == 0) return i;
    return m->nfn;
}

static void chide(lt_blk_t *b, lt_vmap_t *vm, const lt_pfrm_t *f, uint32_t vn,
                  uint32_t ln)
{
    assert(b != NULL && vm != NULL && f != NULL);
    assert(vn <= vm->n && ln <= b->nlbl);

    for (uint32_t i = f->vb; i < vn; i++)
        vm->e[i].name[0] = (char)(vm->e[i].name[0] ^ HIDE);
    for (uint32_t i = f->lb; i < ln; i++)
        b->lbl[i].name[0] = (char)(b->lbl[i].name[0] ^ HIDE);
}

static int32_t clbl(lt_blk_t *b)
{
    char nm[LT_MAX_VNAME];
    int  k;

    assert(b != NULL);
    assert(b->nlbl <= LT_MAX_BLBL);

    k = snprintf(nm, sizeof nm, "@%u", b->nlbl);
    return (k > 0 && (size_t)k < sizeof nm) ? lt_bget(b, nm, (uint32_t)k)
                                            : LT_L_NONE;
}

static lt_res_t cbad(const lt_pel_t *e, uint32_t got, uint32_t want)
{
    assert(e != NULL);
    assert(e->cal != NULL);

    return LT_WHY(LT_W_CALLARGS, LT_EHOLE, nmof(e->cal, e->caln), e->line,
                  got, want);
}

static int cfits(const lt_pslt_t *s, uint32_t sz)
{
    assert(s == NULL || s->sz != 0u);
    assert(s == NULL || s->sz <= LT_MAX_PSPC);

    if (s != NULL) return s->sz == sz;
    return sz == 1u || sz == 2u || sz == 4u || sz == 8u;
}

/* per ptx-isa-full 7.1 */
static int cimm(const lt_pop_t *o, uint32_t sz)
{
    assert(o != NULL);
    assert(sz <= 8u);

    if (o->kind != LT_PO_IMM) return 1;
    for (uint32_t i = 0; i < o->n; i++)
        if (o->s[i] == '.') return 0;
    if (o->n < 2u || o->s[0] != '0') return 1;
    if (o->s[1] == 'd' || o->s[1] == 'D') return sz == 8u;
    if (o->s[1] == 'f' || o->s[1] == 'F') return sz == 4u;
    return 1;
}

static lt_res_t cparg(lt_blk_t *b, lt_vmap_t *vm, lt_pcx_t *cx,
                      const lt_pel_t *e, uint32_t i, uint32_t sz)
{
    static const int32_t NT[LT_MAX_LTMP] = { LT_V_NONE, LT_V_NONE };
    static lt_pel_t      one;
    const lt_pop_t      *o = &e->ops[e->nret + i];
    const lt_pslt_t     *s = NULL;
    int32_t              x, v;

    assert(b != NULL && vm != NULL && cx != NULL);
    assert(e->nret + i < e->nop);

    if (o->kind == LT_PO_SYM && o->off == 0) s = sltget(cx, o->s, o->n);
    if (!cfits(s, sz) || (s == NULL && !cimm(o, sz)))
        return cbad(e, (s != NULL) ? s->sz : 0u, sz);
    cx->arg[i].sz = sz;
    if (s != NULL) { cx->arg[i].v = s->v; return LT_OK; }

    one.name   = e->name;
    one.namen  = e->namen;
    one.line   = e->line;
    one.nop    = 1u;
    one.ops[0] = *o;
    x = resolve(b, vm, NULL, &one, 0, NT, utyp(sz * 8u));
    if (sz < 4u) x = vcvt(b, x, LT_IT_U32, utyp(sz * 8u), e->line);
    v = lt_bval(b);
    cx->arg[i].v = v;
    return pmov(b, utyp(slwrd(sz) * 8u), v, x, e->line);
}

static lt_res_t cchek(const lt_pmod_t *m, const lt_pcx_t *cx, const lt_pel_t *e,
                      uint32_t c)
{
    const lt_pfn_t  *p = &m->fns[c];
    const lt_pslt_t *s = NULL;

    assert(m != NULL && cx != NULL && e != NULL);
    assert(c < m->nfn && e->nret <= e->nop);

    for (uint32_t i = 0; i < cx->nfrm; i++)
        if (cx->frm[i].fn == c)
            return LT_WA(LT_W_RECURSE, LT_EHOLE, p->name, e->line);
    if (cx->nfrm >= LT_MAX_PCDEP)
        return LT_WHY(LT_W_TOOFUNC, LT_EFULL, p->name, e->line, cx->nfrm,
                      LT_MAX_PCDEP);
    if (e->nop - e->nret != p->nparam) return cbad(e, e->nop - e->nret, p->nparam);
    if (e->nret != p->nret || p->nret > 1u) return cbad(e, e->nret, p->nret);
    if (e->nret == 0u) return LT_OK;

    if (e->ops[0].kind == LT_PO_SYM && e->ops[0].off == 0)
        s = sltget(cx, e->ops[0].s, e->ops[0].n);
    if ((s == NULL && e->ops[0].kind != LT_PO_REG) || !cfits(s, p->rsz))
        return cbad(e, (s != NULL) ? s->sz : 0u, p->rsz);
    return LT_OK;
}

static lt_res_t cbind(lt_blk_t *b, lt_vmap_t *vm, lt_pcx_t *cx,
                      const lt_pfn_t *p, uint32_t line)
{
    lt_res_t rc = LT_OK;

    assert(b != NULL && vm != NULL && cx != NULL);
    assert(p != NULL && p->nparam <= LT_MAX_POPS);

    for (uint32_t i = 0; i < p->nparam && rc == LT_OK; i++) {
        const lt_pslt_t *a = &cx->arg[i];

        if (a->sz > 8u && p->preg[i] != 0u) return LT_EHOLE;
        rc = (p->preg[i] == 0u)
           ? sltput(cx, p->pnm[i], p->pnn[i], a->sz, a->v, line)
           : pmov(b, utyp(slwrd(a->sz) * 8u),
                  lt_vget(vm, b, p->pnm[i], p->pnn[i]), a->v, line);
    }
    if (rc != LT_OK || p->nret == 0u) return rc;

    cx->frm[cx->nfrm - 1u].rs = cx->nslt;
    rc = sltnew(b, cx, p->rnm, p->rnn, p->rsz, line);
    if (rc != LT_OK || p->rreg == 0u) return rc;
    return pmov(b, utyp(slwrd(p->rsz) * 8u),
                lt_vget(vm, b, p->rnm, p->rnn), cx->slt[cx->nslt - 1u].v, line);
}

static lt_res_t cskpd(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                      int32_t *skip)
{
    int32_t a[2];

    assert(b != NULL && vm != NULL);
    assert(e != NULL && skip != NULL);

    *skip = LT_L_NONE;
    if (e->pred == NULL) return LT_OK;
    a[0]  = pguard(b, vm, e, (uint8_t)(e->pneg == 0u));
    a[1]  = clbl(b);
    *skip = a[1];
    if (a[0] == LT_V_NONE || a[1] == LT_L_NONE) return LT_EFULL;
    return lt_bemit(b, LT_IR_BRC, LT_IT_PRED, a, 2u, 0, e->line);
}

/* per ptx-isa-full 9.7.12.5 */
static lt_res_t centr(lt_blk_t *b, lt_vmap_t *vm, const lt_pmod_t *m,
                      lt_pcx_t *cx, const lt_pel_t *e, uint32_t c)
{
    lt_pfrm_t *f  = &cx->frm[cx->nfrm];
    lt_res_t   rc = cchek(m, cx, e, c);

    assert(b != NULL && vm != NULL && e != NULL);
    assert(cx->nfrm != 0u);

    if (rc != LT_OK) return rc;
    memset(f, 0, sizeof *f);
    rc = cskpd(b, vm, e, &f->skip);
    for (uint32_t i = 0; i < m->fns[c].nparam && rc == LT_OK; i++)
        rc = cparg(b, vm, cx, e, i, m->fns[c].psz[i]);
    if (rc != LT_OK) return rc;

    f->join = clbl(b);
    if (f->join == LT_L_NONE) return LT_EFULL;
    rc = lt_pseek(m, c, &f->lx);
    if (rc != LT_OK) return rc;

    f->fn   = c;
    f->line = e->line;
    f->nret = e->nret;
    f->ret  = e->ops[0];
    f->vb   = vm->n;
    f->lb   = b->nlbl;
    f->sb   = cx->nslt;
    chide(b, vm, &cx->frm[cx->nfrm - 1u], f->vb, f->lb);
    cx->nfrm++;
    return cbind(b, vm, cx, &m->fns[c], e->line);
}

static lt_res_t cshut(lt_blk_t *b, const lt_pfrm_t *f)
{
    assert(b != NULL && f != NULL);
    assert(f->join >= 0 && (uint32_t)f->join < f->lb);

    for (uint32_t i = f->lb; i < b->nlbl; i++) {
        if (b->lbl[i].at < 0)
            return LT_W1(LT_W_LBLOPEN, LT_EHOLE,
                         nmof(b->lbl[i].name,
                              (uint32_t)strlen(b->lbl[i].name)));
        memset(b->lbl[i].name, 0, sizeof b->lbl[i].name);
        if (snprintf(b->lbl[i].name, sizeof b->lbl[i].name, "@%u", i) <= 0)
            return LT_EBAD;
    }
    b->lbl[f->join].at = (int32_t)b->nins;
    return LT_OK;
}

/* per ptx-isa-full 9.7.12.6 */
static lt_res_t cleav(lt_blk_t *b, lt_vmap_t *vm, const lt_pmod_t *m,
                      lt_pcx_t *cx)
{
    const lt_pfrm_t *f = &cx->frm[cx->nfrm - 1u];
    const lt_pfn_t  *p = &m->fns[f->fn];
    const lt_pslt_t *s;
    lt_itype_t       ut = LT_IT_U32;
    int32_t          v = LT_V_NONE;
    uint32_t         nw = 0u;
    lt_res_t         rc = cshut(b, f);

    assert(vm != NULL && cx->nfrm > 1u);
    assert(f->nret <= 1u && f->nret == p->nret);

    if (rc != LT_OK) return rc;
    if (f->nret != 0u) {
        ut = utyp(slwrd(p->rsz) * 8u);
        nw = (p->rsz + slwrd(p->rsz) - 1u) / slwrd(p->rsz);
        v  = (p->rreg != 0u) ? lt_vfind(vm, p->rnm, p->rnn) : cx->slt[f->rs].v;
    }
    vm->n    = f->vb;
    cx->nslt = f->sb;
    cx->nfrm--;
    chide(b, vm, &cx->frm[cx->nfrm - 1u], f->vb, f->lb);

    s = (f->nret != 0u && f->ret.kind == LT_PO_SYM)
      ? sltget(cx, f->ret.s, f->ret.n) : NULL;
    for (uint32_t k = 0; k < nw && rc == LT_OK; k++)
        rc = pmov(b, ut, (s != NULL) ? s->v + (int32_t)k
                                     : named(b, vm, &f->ret, f->line),
                  v + (int32_t)k, f->line);
    if (rc == LT_OK && f->skip != LT_L_NONE)
        b->lbl[f->skip].at = (int32_t)b->nins;
    return rc;
}

/* per ptx-isa-full 9.7.12.6 */
static lt_res_t pback(lt_blk_t *b, lt_vmap_t *vm, const lt_pcx_t *cx,
                      const lt_pel_t *e)
{
    int32_t a[2];

    assert(b != NULL && vm != NULL && e != NULL);
    assert(cx != NULL && cx->nfrm > 1u);

    a[1] = cx->frm[cx->nfrm - 1u].join;
    if (e->pred == NULL)
        return lt_bemit(b, LT_IR_BR, LT_IT_NONE, &a[1], 1u, 0, e->line);
    a[0] = pguard(b, vm, e, e->pneg);
    if (a[0] == LT_V_NONE) return LT_EFULL;
    return lt_bemit(b, LT_IR_BRC, LT_IT_PRED, a, 2u, 0, e->line);
}

/* ---- Kernel walk ---- */

static lt_res_t dynsh(lt_blk_t *b, lt_vmap_t *vm, const lt_pel_t *e,
                      int32_t *di, uint32_t *dal)
{
    int32_t a[2];

    assert(b != NULL && vm != NULL && e != NULL);
    assert(di != NULL && dal != NULL && e->dyn != 0u);

    if (e->dal == 0u || e->dal > LT_MAX_PALN || (e->dal & (e->dal - 1u)) != 0u)
        return LT_WHY(LT_W_NOADDR, LT_EHOLE, nmof(e->sym, e->symn), e->line,
                      e->dal, 0u);
    if (e->dal > *dal) *dal = e->dal;
    if (lt_vfind(vm, e->sym, e->symn) != LT_V_NONE) return LT_OK;

    a[0] = lt_vget(vm, b, e->sym, e->symn);
    if (a[0] == LT_V_NONE) return LT_EFULL;
    if (*di < 0) {
        *di = (int32_t)b->nins;
        return lt_bemit(b, LT_IR_CONST, LT_IT_U64, a, 1u, 0, e->line);
    }
    a[1] = b->ins[*di].a[0];
    return lt_bemit(b, LT_IR_MOV, LT_IT_U64, a, 2u, 0, e->line);
}

static lt_res_t mdefs(lt_blk_t *b, lt_vmap_t *vm, const lt_pmod_t *m,
                      lt_pel_t *e, int32_t *di, uint32_t *dal)
{
    lt_plex_t lx;
    lt_res_t  rc;

    assert(b != NULL && vm != NULL && m != NULL);
    assert(e != NULL && di != NULL && dal != NULL);

    for (uint32_t k = 0; k < m->ndcl && k < LT_MAX_PDCL; k++) {
        lt_plini(&lx, m->text, m->size);
        lx.pos  = m->dpos[k];
        lx.line = m->dln[k];
        rc = lt_pel(&lx, e);
        if (rc != LT_OK) return rc;
        if (e->kind != LT_PE_DECL || e->spc == (uint8_t)LT_PS_NONE) continue;
        if (e->spc == (uint8_t)LT_PS_GLOBAL)      rc = gdecl(b, vm, m, e);
        else if (e->dyn != 0u)                    rc = dynsh(b, vm, e, di, dal);
        else                                      rc = declar(b, vm, e);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}

static lt_res_t dynfix(lt_blk_t *b, int32_t di, uint32_t dal)
{
    uint32_t at;

    assert(b != NULL);
    assert(dal <= LT_MAX_PALN);

    if (di >= 0 && (uint32_t)di < b->nins && dal != 0u) {
        at = (b->smem + 15u) & ~15u;   /* per probe obj/nvx/dynshb.cubin */
        b->ins[di].imm = (int64_t)at;
        b->smem        = at;
    }
    return lt_bfix(b);
}

static lt_res_t pstep(lt_blk_t *b, lt_vmap_t *vm, const lt_pmod_t *m,
                      lt_pcx_t *cx, const lt_pel_t *e)
{
    lt_pfrm_t *f = &cx->frm[cx->nfrm - 1u];
    uint32_t   c = (e->kind == LT_PE_CALL) ? cfind(m, e) : m->nfn;

    assert(b != NULL && vm != NULL && e != NULL);
    assert(cx->nfrm != 0u && f->fn < m->nfn);

    if (e->kind == LT_PE_END && f->scp == 0u) return cleav(b, vm, m, cx);
    if (e->kind == LT_PE_END) {
        f->scp   = 0u;
        cx->nslt = f->sm;
        return LT_OK;
    }
    if (c >= m->nfn)   return pelem(b, vm, &m->fns[f->fn], cx, e);
    if (e->ipos == 0u) return centr(b, vm, m, cx, e, c);

    assert(f->scp == 0u);
    f->lx.pos  = e->ipos;
    f->lx.line = e->line;
    f->scp     = 1u;
    f->sm      = cx->nslt;
    return LT_OK;
}

lt_res_t
lt_pkern(lt_blk_t *b, lt_vmap_t *vm, const lt_pmod_t *m, uint32_t fn)
{
    static lt_pcx_t cx;
    lt_pel_t        e;
    lt_res_t        rc;
    int32_t         di  = -1;
    uint32_t        dal = 0u;

    assert(b != NULL && vm != NULL);
    assert(m != NULL);

    if (fn >= m->nfn || fn >= LT_MAX_PFN)
        return LT_WHY(LT_W_NOFUNC, LT_EBAD, NULL, 0u, fn, m->nfn);

    memset(&cx, 0, sizeof cx);
    rc = lt_pseek(m, fn, &cx.frm[0].lx);
    if (rc != LT_OK) return rc;

    lt_bini(b);
    lt_vini(vm);

    rc = mdefs(b, vm, m, &e, &di, &dal);
    if (rc != LT_OK) return rc;
    cx.nfrm      = 1u;
    cx.frm[0].fn = fn;
    cx.frm[0].vb = vm->n;

    for (uint32_t k = 0; k < LT_MAX_PEL; k++) {
        rc = lt_pel(&cx.frm[cx.nfrm - 1u].lx, &e);
        if (rc != LT_OK) return rc;
        if (e.kind == LT_PE_END && cx.nfrm == 1u && cx.frm[0].scp == 0u)
            return dynfix(b, di, dal);
        rc = pstep(b, vm, m, &cx, &e);
        if (rc != LT_OK) return rc;
    }
    return LT_WHY(LT_W_TOOELEM, LT_EFULL, m->fns[fn].name, 0u, LT_MAX_PEL,
                  LT_MAX_PEL);
}
