/*
 * lt_blk.c — block construction.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_blk.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Block ---- */

void
lt_bini(lt_blk_t *b)
{
    assert(b != NULL);
    assert(lt_ir_opn == (uint32_t)LT_IR_COUNT);

    b->nins  = 0u;
    b->nval  = 0u;
    b->nlbl  = 0u;
    b->nterm = 0u;
    b->lmem  = 0u;
    b->smem  = 0u;
    b->gmem  = 0u;
    b->wave  = 0u;
    b->pat   = 0u;
    b->psz   = 0u;
    b->rsm   = 0u;
    memset(b->gdat, 0, sizeof b->gdat);
}

int32_t
lt_bval(lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    if (b->nval >= LT_MAX_BVAL) {
        lt_wput(LT_W_VALFULL, LT_EFULL, NULL, 0u, b->nval, LT_MAX_BVAL);
        return LT_V_NONE;
    }
    return (int32_t)b->nval++;
}

lt_res_t
lt_bemit(lt_blk_t *b, uint32_t op, uint32_t ty, const int32_t *a,
         uint32_t na, int64_t imm, uint32_t line)
{
    assert(b != NULL);
    assert(a != NULL || na == 0);

    if (op >= lt_ir_opn)
        return LT_WHY(LT_W_BADARITY, LT_EBAD, NULL, line, op, lt_ir_opn);
    if (ty >= (uint32_t)LT_IT_COUNT) return LT_EBAD;
    if (na > LT_MAX_LARG)      return LT_EBAD;
    if (na != lt_ir_ops[op].arity)
        return LT_WHY(LT_W_BADARITY, LT_EBAD, lt_ir_ops[op].name, line, na,
                      lt_ir_ops[op].arity);
    if ((lt_ir_ops[op].flags & LT_IF_MODE) != 0u
        && (imm < 0 || imm >= (int64_t)LT_CM_COUNT)) return LT_EBAD;
    if ((lt_ir_ops[op].flags & LT_IF_RND) != 0u
        && (imm < 0 || LT_CRND(imm) >= (uint32_t)LT_RM_COUNT
            || (lt_itcls(ty) != LT_TC_FLOAT
                && LT_CRND(imm) != (uint32_t)LT_RM_RNE)))
        return LT_EBAD;
    if ((lt_ir_ops[op].flags & (LT_IF_RND | LT_IF_STY)) == LT_IF_RND
        && (imm >> 8) != 0) return LT_EBAD;
    if ((lt_ir_ops[op].flags & LT_IF_STY) != 0u
        && (LT_CSTY(imm) == (uint32_t)LT_IT_NONE
            || LT_CSTY(imm) >= (uint32_t)LT_IT_COUNT
            || (imm >> 16) != 0)) return LT_EBAD;
    if ((lt_ir_ops[op].flags & LT_IF_MEMORD) != 0u
        && (LT_MORD(imm) >= (uint32_t)LT_MO_COUNT
            || LT_MSCP(imm) >= (uint32_t)LT_MS_COUNT
            || (imm >> 16) != 0)) return LT_EBAD;
    if ((lt_ir_ops[op].flags & LT_IF_LABEL) != 0u
        && (a[na - 1u] < 0 || (uint32_t)a[na - 1u] >= b->nlbl)) return LT_EBAD;
    if ((lt_ir_ops[op].flags & LT_IF_SYSREG) != 0u
        && (imm < 0 || imm >= (int64_t)LT_SR_COUNT)) return LT_EBAD;
    if (b->nins >= LT_MAX_BINS)
        return LT_WHY(LT_W_BLKFULL, LT_EFULL, NULL, line, b->nins,
                      LT_MAX_BINS);

    lt_bin_t *i = &b->ins[b->nins];

    i->op   = (uint8_t)op;
    i->ty   = (uint8_t)ty;
    i->na   = (uint8_t)na;
    i->imm  = imm;
    i->line = line;

    for (uint32_t k = 0; k < LT_MAX_LARG; k++)
        i->a[k] = (k < na) ? a[k] : LT_V_NONE;

    if ((lt_ir_ops[op].flags & LT_IF_TERM) != 0u) b->nterm++;

    b->nins++;
    return LT_OK;
}

void
lt_bdump(FILE *f, const lt_blk_t *b)
{
    assert(f != NULL);
    assert(b != NULL);

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];

        uint32_t fl = lt_ir_ops[n->op].flags;

        (void)fprintf(f, "%4u  %-9s%-5s", i, lt_irnm(n->op), lt_itnm(n->ty));

        for (uint32_t k = 0; k < n->na; k++)
            (void)fprintf(f, "%s %s%d", k ? "," : "",
                          ((fl & LT_IF_LABEL) != 0u && k + 1u == n->na)
                          ? "L" : "v", n->a[k]);

        if ((fl & LT_IF_MEMORD) != 0u)
            (void)fprintf(f, ", %s %s", lt_monm(LT_MORD(n->imm)),
                          lt_msnm(LT_MSCP(n->imm)));
        else if ((fl & LT_IF_MODE) != 0u)
            (void)fprintf(f, ", %s", lt_cmnm((uint32_t)n->imm));
        else if ((fl & LT_IF_STY) != 0u)
            (void)fprintf(f, ", %s %s", lt_rmnm(LT_CRND(n->imm)),
                          lt_itnm(LT_CSTY(n->imm)));
        else if ((fl & LT_IF_RND) != 0u)
            (void)fprintf(f, ", %s", lt_rmnm((uint32_t)n->imm));
        else if ((fl & LT_IF_SYSREG) != 0u)
            (void)fprintf(f, ", %s", lt_srnm((uint32_t)n->imm));
        else if ((fl & LT_IF_IMM) != 0u)
            (void)fprintf(f, ", %lld", (long long)n->imm);

        (void)fprintf(f, "\n");
    }
}

/* ---- Labels ---- */

int32_t
lt_bget(lt_blk_t *b, const char *s, uint32_t n)
{
    assert(b != NULL);
    assert(b->nlbl <= LT_MAX_BLBL);

    if (s == NULL || n == 0u || n >= LT_MAX_VNAME) return LT_L_NONE;

    for (uint32_t i = 0; i < b->nlbl; i++)
        if (strncmp(b->lbl[i].name, s, n) == 0 && b->lbl[i].name[n] == '\0')
            return (int32_t)i;

    if (b->nlbl >= LT_MAX_BLBL) {
        lt_wput(LT_W_LBLFULL, LT_EFULL, NULL, 0u, b->nlbl, LT_MAX_BLBL);
        return LT_L_NONE;
    }

    memset(b->lbl[b->nlbl].name, 0, LT_MAX_VNAME);
    memcpy(b->lbl[b->nlbl].name, s, n);
    b->lbl[b->nlbl].at = -1;
    return (int32_t)b->nlbl++;
}

lt_res_t
lt_bmark(lt_blk_t *b, const char *s, uint32_t n)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    int32_t i = lt_bget(b, s, n);

    if (i == LT_L_NONE) return LT_EFULL;
    if (b->lbl[i].at >= 0) return LT_EBAD;

    b->lbl[i].at = (int32_t)b->nins;
    return LT_OK;
}

lt_res_t
lt_bfix(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->nlbl <= LT_MAX_BLBL);

    for (uint32_t i = 0; i < b->nlbl; i++)
        if (b->lbl[i].at < 0)
            return LT_W1(LT_W_LBLOPEN, LT_EHOLE, b->lbl[i].name);
    return LT_OK;
}

/* ---- Definitions ---- */

static void
marks(const lt_blk_t *b, uint32_t *m, uint32_t n)
{
    assert(b != NULL);
    assert(m != NULL && n == LT_MAX_BVAL / 32u);

    for (uint32_t i = 0; i < n; i++) m[i] = 0u;

    for (uint32_t i = 0; i < b->nins && i < LT_MAX_BINS; i++) {
        const lt_bin_t *x = &b->ins[i];
        int32_t         v;

        if (x->na == 0u || x->op >= lt_ir_opn) continue;
        if ((lt_ir_ops[x->op].flags & LT_IF_SINK) != 0u) continue;
        v = x->a[0];
        if (v < 0 || (uint32_t)v >= b->nval) continue;
        m[(uint32_t)v >> 5] |= 1u << ((uint32_t)v & 31u);
    }
}

static lt_res_t
uses(const lt_blk_t *b, const uint32_t *m)
{
    assert(b != NULL);
    assert(m != NULL);

    for (uint32_t i = 0; i < b->nins && i < LT_MAX_BINS; i++) {
        const lt_bin_t *x = &b->ins[i];
        uint32_t        f, k0, kn;

        if (x->op >= lt_ir_opn) continue;
        f  = lt_ir_ops[x->op].flags;
        k0 = ((f & LT_IF_SINK) != 0u) ? 0u : 1u;
        kn = x->na;
        if ((f & LT_IF_LABEL) != 0u && kn > 0u) kn--;

        for (uint32_t k = k0; k < kn && k < LT_MAX_LARG; k++) {
            int32_t v = x->a[k];

            if (v >= 0 && (uint32_t)v < b->nval
                && (m[(uint32_t)v >> 5] & (1u << ((uint32_t)v & 31u))) != 0u)
                continue;
            return LT_WHY(LT_W_NOSLOT, LT_EHOLE, lt_irnm(x->op), x->line,
                          (v < 0) ? 0u : (uint32_t)v, b->nval);
        }
    }
    return LT_OK;
}

lt_res_t
lt_bdef(const lt_blk_t *b)
{
    static uint32_t m[LT_MAX_BVAL / 32u];

    assert(b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    marks(b, m, (uint32_t)(sizeof m / sizeof m[0]));
    return uses(b, m);
}

/* ---- Guest name to value ---- */

void
lt_vini(lt_vmap_t *m)
{
    assert(m != NULL);
    m->n = 0u;
}

int32_t
lt_vfind(const lt_vmap_t *m, const char *s, uint32_t n)
{
    assert(m != NULL);
    assert(m->n <= LT_MAX_VMAP);

    if (s == NULL || n == 0u || n >= LT_MAX_VNAME) return LT_V_NONE;

    for (uint32_t i = 0; i < m->n && i < LT_MAX_VMAP; i++)
        if (strncmp(m->e[i].name, s, n) == 0 && m->e[i].name[n] == '\0')
            return m->e[i].val;
    return LT_V_NONE;
}

int32_t
lt_vget(lt_vmap_t *m, lt_blk_t *b, const char *s, uint32_t n)
{
    assert(m != NULL);
    assert(b != NULL);

    if (s == NULL || n == 0u || n >= LT_MAX_VNAME) return LT_V_NONE;

    int32_t f = lt_vfind(m, s, n);
    if (f != LT_V_NONE) return f;

    if (m->n >= LT_MAX_VMAP) {
        lt_wput(LT_W_VALFULL, LT_EFULL, s, 0u, m->n, LT_MAX_VMAP);
        return LT_V_NONE;
    }

    int32_t v = lt_bval(b);
    if (v == LT_V_NONE) return LT_V_NONE;

    memcpy(m->e[m->n].name, s, n);
    m->e[m->n].name[n] = '\0';
    m->e[m->n].val     = v;
    m->n++;
    return v;
}

/* ---- How many arguments the block reads ---- */

uint32_t
lt_bnarg(const lt_blk_t *b)
{
    uint32_t hi = 0u;

    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0u; i < b->nins && i < LT_MAX_BINS; i++) {
        int64_t k = -1;

        if (b->ins[i].op != (uint8_t)LT_IR_ARG) continue;
        for (uint32_t j = 0u; j < b->nins && j < LT_MAX_BINS; j++)
            if (b->ins[j].op == (uint8_t)LT_IR_CONST
                && b->ins[j].a[0] == b->ins[i].a[1]) k = b->ins[j].imm;
        if (k >= 0 && k + 1 > (int64_t)hi) hi = (uint32_t)k + 1u;
    }
    return hi;
}

/* ---- Whether a branch can part the lanes at a fold ---- */

int
lt_blsk(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0u; i < b->nins && i < LT_MAX_BINS; i++) {
        const lt_bin_t *n = &b->ins[i];
        uint32_t        lo, hi;
        int32_t         l, t;

        if (n->op >= lt_ir_opn) continue;
        if ((lt_ir_ops[n->op].flags & LT_IF_LABEL) == 0u || n->na == 0u)
            continue;
        l = n->a[n->na - 1u];
        if (l < 0 || (uint32_t)l >= b->nlbl) continue;
        t = b->lbl[l].at;
        if (t < 0) continue;
        lo = ((uint32_t)t < i) ? (uint32_t)t : i + 1u;
        hi = ((uint32_t)t < i) ? i : (uint32_t)t;
        for (uint32_t k = lo; k < hi && k < b->nins; k++)
            if (b->ins[k].op < lt_ir_opn
                && lt_ir_ops[b->ins[k].op].cls == LT_IC_LANE) return 1;
    }
    return 0;
}

/* A lane may stop at a shared access or a cross-lane operation as well as at
   a barrier. Once a branch has parted them, one can be at the barrier while
   another still has a store to make in front of it. */
int
lt_bbsk(const lt_blk_t *b)
{
    int bar = 0, oth = 0, br = 0, gone = 0;

    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0u; i < b->nins && i < LT_MAX_BINS; i++) {
        uint32_t op = b->ins[i].op;

        if (op >= lt_ir_opn) continue;
        if (gone && br && lt_ir_ops[op].cls == LT_IC_LANE) return 1;
        if (op == (uint32_t)LT_IR_EXIT) gone = 1;
        if (op == (uint32_t)LT_IR_BAR) bar = 1;
        if (op == (uint32_t)LT_IR_SLOAD || op == (uint32_t)LT_IR_SSTORE
            || lt_ir_ops[op].cls == LT_IC_LANE) oth = 1;
        if (op == (uint32_t)LT_IR_BRC || op == (uint32_t)LT_IR_BRX) br = 1;
    }
    return bar != 0 && oth != 0 && br != 0;
}

/* ---- The printf ring ---- */

#define B_PSPEC 32u
#define B_PFMT  1024u
#define B_PSTR  256u
#define B_PARG  32u

typedef struct {
    const uint8_t *p;
    uint32_t       len;
    uint32_t       off;
    uint32_t       k;
    const lt_prng_t *rg;
    uint32_t       nrg;
} parg_t;

/* per clang-cuda CGGPUBuiltin.cpp:64 */
static int ptake(parg_t *a, uint32_t w, uint64_t *v)
{
    uint32_t o;

    assert(a != NULL && v != NULL);
    assert(w == 4u || w == 8u);

    o = (a->off + w - 1u) & ~(w - 1u);
    if (a->k >= B_PARG || o + w > a->len) return 0;
    *v = 0u;
    memcpy(v, a->p + o, w);
    a->off = o + w;
    a->k++;
    return 1;
}

static uint32_t pstr(const parg_t *g, uint64_t at, char *d, uint32_t max)
{
    const uint8_t *p = NULL;
    uint64_t       n = 0u;
    uint32_t       k = 0u;

    assert(g != NULL && d != NULL);
    assert(max != 0u);

    for (uint32_t i = 0u; i < g->nrg && p == NULL; i++) {
        const lt_prng_t *r = &g->rg[i];

        if (at < r->at || at - r->at >= r->len) continue;
        p = r->p + (at - r->at);
        n = r->len - (at - r->at);
    }
    for (; p != NULL && k < n && k + 1u < max && p[k] != 0u; k++)
        d[k] = (char)p[k];
    d[k] = '\0';
    return (p != NULL) ? k : 0u;
}

static uint32_t pnum(const char *f, uint32_t i, parg_t *a, char *sp,
                     uint32_t *n)
{
    uint64_t v;

    assert(f != NULL && a != NULL && sp != NULL && n != NULL);
    assert(*n < B_PSPEC);

    if (f[i] == '*') {
        int k;

        if (!ptake(a, 4u, &v)) return 0u;
        k = snprintf(sp + *n, B_PSPEC - *n, "%d", (int)(int32_t)v);
        if (k < 0 || (uint32_t)k >= B_PSPEC - *n) return 0u;
        *n += (uint32_t)k;
        return i + 1u;
    }
    while (f[i] >= '0' && f[i] <= '9' && *n + 8u < B_PSPEC) sp[(*n)++] = f[i++];
    return i;
}

static uint32_t pspec(const char *f, parg_t *a, char *sp, uint32_t *wide)
{
    uint32_t i = 1u, n = 1u;

    assert(f != NULL && a != NULL && sp != NULL && wide != NULL);
    assert(f[0] == '%');

    sp[0] = '%';
    *wide = 0u;
    while (f[i] != '\0' && strchr("-+ #0", f[i]) != NULL && n + 8u < B_PSPEC)
        sp[n++] = f[i++];
    i = pnum(f, i, a, sp, &n);
    if (i != 0u && f[i] == '.') {
        sp[n++] = '.';
        i = pnum(f, i + 1u, a, sp, &n);
    }
    if (i == 0u) return 0u;
    while (f[i] != '\0' && strchr("hlLjzt", f[i]) != NULL) {
        if (f[i] != 'h') *wide = 1u;
        i++;
    }
    if (f[i] == '\0' || strchr("diouxXcfFeEgGaAsp", f[i]) == NULL) return 0u;
    if (strchr("diouxX", f[i]) != NULL) { sp[n++] = 'l'; sp[n++] = 'l'; }
    sp[n++] = f[i];
    sp[n]   = '\0';
    return i + 1u;
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"

static int pone(const char *sp, char c, uint32_t wide, parg_t *a, char *out,
                uint32_t max)
{
    char     str[B_PSTR];
    uint64_t v = 0u;
    double   d;

    assert(sp != NULL && a != NULL && out != NULL);
    assert(max != 0u);

    if (strchr("fFeEgGaA", c) != NULL) {
        if (!ptake(a, 8u, &v)) return -1;
        memcpy(&d, &v, 8u);
        return snprintf(out, max, sp, d);
    }
    if (c == 's' || c == 'p') {
        if (!ptake(a, 8u, &v)) return -1;
        if (c == 'p') return snprintf(out, max, "0x%llx", (unsigned long long)v);
        if (pstr(a, v, str, B_PSTR) == 0u && v != 0u) return -1;
        return snprintf(out, max, sp, (v != 0u) ? str : "(null)");
    }
    if (!ptake(a, (wide != 0u && c != 'c') ? 8u : 4u, &v)) return -1;
    if (c == 'c') return snprintf(out, max, sp, (int)v);
    if (wide == 0u && (c == 'd' || c == 'i')) v = (uint64_t)(int64_t)(int32_t)v;
    return snprintf(out, max, sp, (unsigned long long)v);
}

#pragma GCC diagnostic pop

static uint32_t pline(const char *f, parg_t *a, char *out, uint32_t max)
{
    uint32_t o = 0u;

    assert(f != NULL && a != NULL && out != NULL);
    assert(max != 0u);

    for (uint32_t i = 0u; f[i] != '\0' && o + 1u < max; ) {
        char     sp[B_PSPEC];
        uint32_t wide, n;
        int      k;

        if (f[i] != '%') { out[o++] = f[i++]; continue; }
        if (f[i + 1u] == '%') { out[o++] = '%'; i += 2u; continue; }
        n = pspec(f + i, a, sp, &wide);
        k = (n != 0u) ? pone(sp, f[i + n - 1u], wide, a, out + o, max - o)
                      : -1;
        if (k < 0) { out[o++] = f[i++]; continue; }
        o += ((uint32_t)k < max - o) ? (uint32_t)k : max - o - 1u;
        i += n;
    }
    return o;
}

/* per cuda-ext Device-Side printf */
uint32_t
lt_bprn(uint8_t *ring, uint32_t size, const lt_prng_t *rg, uint32_t nrg,
        char *out, uint32_t max, uint32_t *lost)
{
    char     f[B_PFMT];
    uint32_t used = 0u, at = 0u, o = 0u;

    assert(ring != NULL && rg != NULL && out != NULL);
    assert(max != 0u && lost != NULL);

    *lost = 0u;
    if (size < 24u) return 0u;
    memcpy(&used, ring, 4u);
    memcpy(lost, ring + 4u, 4u);
    if (used > size - 8u) used = size - 8u;
    while (at + 16u <= used) {
        const uint8_t *r = ring + 8u + at;
        parg_t         a;
        uint64_t       fp;
        uint32_t       n;

        memcpy(&fp, r, 8u);
        memcpy(&n, r + 8u, 4u);
        if (fp == 0u || n > B_PARG || at + 16u + 8u * n > used) break;
        a.p = r + 16u; a.len = 8u * n; a.off = 0u; a.k = 0u;
        a.rg = rg; a.nrg = nrg;
        if (pstr(&a, fp, f, B_PFMT) != 0u)
            o += pline(f, &a, out + o, max - o);
        at += 16u + 8u * n;
    }
    memset(ring, 0, size);
    out[o < max ? o : max - 1u] = '\0';
    return o;
}
