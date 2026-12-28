/*
 * lt_ara.c — which VGPR holds which value, and where the ones that will
 * not fit go instead.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_amd.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Ceilings ---- */

#define D_UNI  0u
#define D_DIV  1u
#define D_PROP 2u

#define SP_REG 0u
#define SP_SGP 1u
#define SP_MEM 2u

#define SP_SLOT 8u
#define SP_MAX  512u

/* ---- Operands ---- */

static uint32_t ubeg(const lt_bin_t *n)
{
    return ((lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u) ? 0u : 1u;
}

static uint32_t uend(const lt_bin_t *n)
{
    uint32_t lb = ((lt_ir_ops[n->op].flags & LT_IF_LABEL) != 0u) ? 1u : 0u;

    return ((uint32_t)n->na > lb) ? (uint32_t)n->na - lb : 0u;
}

static int32_t dval(const lt_bin_t *n)
{
    if (n->na == 0u || (lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u)
        return LT_V_NONE;
    return n->a[0];
}

static int ok(int32_t v)
{
    return v >= 0 && (uint32_t)v < LT_MAX_BVAL;
}

static uint32_t vwid(const lt_amod_t *a, int32_t v)
{
    assert(a != NULL);
    assert(ok(v));

    return (lt_itbits(a->vt[v]) == 64u) ? 2u : 1u;
}

/* ---- A matrix operand names the first value of a run ---- */

static uint32_t nrun(const lt_bin_t *n, uint32_t k)
{
    uint32_t s = LT_MSHP(n->imm);

    assert(n != NULL);
    assert(k < LT_MAX_LARG);

    if (n->op == (uint8_t)LT_IR_FRAG) {
        const lt_frag_t *x = (s < lt_ir_fragn) ? &lt_ir_frag[s] : NULL;

        if (x == NULL || k == 0u || k > 2u) return 1u;
        if (k == 1u) return ((uint32_t)x->na * lt_itbits(x->ta) + 31u) / 32u;
        return ((uint32_t)x->nb * lt_itbits(x->tb) + 31u) / 32u;
    }
    if (n->op != (uint8_t)LT_IR_MATMUL || s >= lt_ir_mtxn) return 1u;
    if (k == 1u) return lt_mrun(lt_ir_mtx[s].na, lt_ir_mtx[s].ta);
    if (k == 2u) return lt_mrun(lt_ir_mtx[s].nb, lt_ir_mtx[s].tb);
    return 1u;
}

/* ---- Live intervals ---- */

static void touch(lt_amod_t *a, int32_t v, uint32_t i)
{
    if (!ok(v)) return;
    if (a->vlo[v] < 0 || (int32_t)i < a->vlo[v]) a->vlo[v] = (int32_t)i;
    if ((int32_t)i > a->vhi[v]) a->vhi[v] = (int32_t)i;
}

static void ivals(lt_amod_t *a, const lt_blk_t *b)
{
    assert(a != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t v = 0; v < LT_MAX_BVAL; v++) {
        a->vlo[v] = -1;
        a->vhi[v] = -1;
        a->vdv[v] = 0u;
        a->vt[v]  = 0u;
    }
    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];
        int32_t         d = dval(n);

        for (uint32_t k = ubeg(n); k < uend(n) && k < LT_MAX_LARG; k++)
            for (uint32_t m = 0; m < nrun(n, k); m++)
                touch(a, n->a[k] + (int32_t)m, i);
        touch(a, d, i);
        if (ok(d)) a->vt[d] = (uint8_t)lt_idty(n->op, n->ty);
    }
    for (uint32_t v = 0; v < LT_MAX_BVAL; v++)
        if (a->vlo[v] >= 0) a->vdv[v] = 1u;
    for (uint32_t i = 0; i < b->nins; i++) {
        int32_t d = dval(&b->ins[i]);

        if (ok(d)) a->vdv[d] = 0u;
    }
}

/* ---- Loops ---- */

static int bakedg(const lt_blk_t *b, uint32_t i, uint32_t *lo)
{
    const lt_bin_t *n = &b->ins[i];
    int32_t         l;

    assert(b != NULL && lo != NULL);
    assert(i < b->nins);

    if (n->op != (uint8_t)LT_IR_BR && n->op != (uint8_t)LT_IR_BRC) return 0;
    l = (n->op == (uint8_t)LT_IR_BRC) ? n->a[1] : n->a[0];
    if (l < 0 || (uint32_t)l >= b->nlbl) return 0;
    if (b->lbl[l].at < 0 || b->lbl[l].at > (int32_t)i) return 0;
    *lo = (uint32_t)b->lbl[l].at;
    return 1;
}

static uint32_t edges(const lt_blk_t *b, uint32_t *lo, uint32_t *hi)
{
    uint32_t n = 0u;

    assert(b != NULL);
    assert(lo != NULL && hi != NULL);

    for (uint32_t i = 0; i < b->nins; i++) {
        uint32_t s;

        if (!bakedg(b, i, &s)) continue;
        if (n < LT_MAX_AEDG) {
            lo[n] = s;
            hi[n] = i;
            n++;
            continue;
        }
        if (s < lo[0]) lo[0] = s;
        if (i > hi[0]) hi[0] = i;
    }
    for (uint32_t p = 1u; p < n; p++)
        for (uint32_t q = p; q > 0u && hi[q] - lo[q] < hi[q - 1u] - lo[q - 1u];
             q--) {
            uint32_t t = lo[q]; lo[q] = lo[q - 1u]; lo[q - 1u] = t;
            t = hi[q]; hi[q] = hi[q - 1u]; hi[q - 1u] = t;
        }
    return n;
}

static int stretch(lt_amod_t *a, uint32_t nv, uint32_t lo, uint32_t hi)
{
    int ch = 0;

    assert(a != NULL);
    assert(lo <= hi);

    for (uint32_t v = 0; v < nv; v++) {
        if (a->vlo[v] < 0) continue;
        if (a->vhi[v] < (int32_t)lo || a->vlo[v] > (int32_t)hi) continue;
        if (a->vlo[v] >= (int32_t)lo && a->vhi[v] <= (int32_t)hi) continue;
        if (a->vlo[v] > (int32_t)lo) { a->vlo[v] = (int32_t)lo; ch = 1; }
        if (a->vhi[v] < (int32_t)hi) { a->vhi[v] = (int32_t)hi; ch = 1; }
    }
    return ch;
}

static void loops(lt_amod_t *a, const lt_blk_t *b)
{
    static uint32_t lo[LT_MAX_AEDG];
    static uint32_t hi[LT_MAX_AEDG];
    uint32_t        ne, nv;
    int             ch = 1;

    assert(a != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    memset(a->dep, 0, sizeof a->dep);
    ne = edges(b, lo, hi);
    nv = (b->nval < LT_MAX_BVAL) ? b->nval : LT_MAX_BVAL;
    for (uint32_t e = 0; e < ne; e++)
        for (uint32_t j = lo[e]; j <= hi[e] && j < LT_MAX_BINS; j++)
            if (a->dep[j] < 8u) a->dep[j]++;
    for (uint32_t g = 0; ch != 0 && g < LT_MAX_AEDG + 2u; g++) {
        ch = 0;
        for (uint32_t e = 0; e < ne; e++)
            if (stretch(a, nv, lo[e], hi[e]) != 0) ch = 1;
    }
}

/* ---- Off lanes ---- */

static uint32_t lbat(const lt_blk_t *b, uint32_t i)
{
    const lt_bin_t *n = &b->ins[i];
    int32_t         l;

    assert(b != NULL);
    assert(i < b->nins);

    if ((lt_ir_ops[n->op].flags & LT_IF_LABEL) == 0u || n->na == 0u)
        return UINT32_MAX;
    l = n->a[n->na - 1u];
    if (l < 0 || (uint32_t)l >= b->nlbl || b->lbl[l].at < 0) return UINT32_MAX;
    return (uint32_t)b->lbl[l].at;
}

static uint32_t first(const lt_blk_t *b, uint32_t i, uint32_t at)
{
    uint32_t lo = i;

    assert(b != NULL);
    assert(i < at && at <= b->nins);

    for (uint32_t g = 0; g <= b->nins; g++) {
        uint32_t was = lo;

        for (uint32_t j = was; j < at; j++) {
            uint32_t t = lbat(b, j);

            if (t < lo) lo = t;
        }
        if (lo == was) break;
    }
    return lo;
}

static uint32_t xdep(const lt_blk_t *b, uint32_t i)
{
    uint32_t d = 0u;

    assert(b != NULL);
    assert(i <= b->nins);

    for (uint32_t j = 0; j < i; j++) {
        if (b->ins[j].op == (uint8_t)LT_IR_PUSHEXEC) d++;
        if (b->ins[j].op == (uint8_t)LT_IR_POPEXEC && d > 0u) d--;
    }
    return d;
}

static int xspan(const lt_blk_t *b, uint32_t i, uint32_t d, uint32_t dp)
{
    uint32_t t = lbat(b, i);
    uint32_t e = i;

    assert(b != NULL);
    assert(i < b->nins);

    if (b->ins[i].op == (uint8_t)LT_IR_BRX || d < dp) return 1;
    if (t == UINT32_MAX) return 1;
    if (t < i) { e = t; t = i; d = xdep(b, e); }
    for (uint32_t j = e; j < t && j < b->nins; j++) {
        if (d < dp) return 0;
        if (b->ins[j].op == (uint8_t)LT_IR_PUSHEXEC) d++;
        if (b->ins[j].op == (uint8_t)LT_IR_POPEXEC && d > 0u) d--;
    }
    return d >= dp;
}

static int xwake(const lt_blk_t *b, uint32_t lo, uint32_t at, uint32_t dp)
{
    uint32_t d = xdep(b, lo), pop = 0u, brk = 0u;

    assert(b != NULL);
    assert(lo < at && at <= b->nins);

    for (uint32_t j = lo; j < at; j++) {
        uint8_t op = b->ins[j].op;
        int     up = (op == (uint8_t)LT_IR_POPEXEC
                      || op == (uint8_t)LT_IR_ELSEEXEC);

        if (d + 1u < dp || op == (uint8_t)LT_IR_ALLEXEC) return LT_AX_NO;
        if (up && d < dp) return LT_AX_NO;
        if (up && d == 0u) return LT_AX_NO;
        if (dp != 0u && (op == (uint8_t)LT_IR_EXIT
                         || op == (uint8_t)LT_IR_RET)) return LT_AX_NO;
        if (up && d == dp) pop = 1u;
        if (d < dp) pop = 1u;
        if (xspan(b, j, d, dp) == 0) brk = 1u;
        if (op == (uint8_t)LT_IR_PUSHEXEC) d++;
        if (op == (uint8_t)LT_IR_POPEXEC) d--;
    }
    if (d != dp || (brk != 0u && pop != 0u)) return LT_AX_NO;
    return (pop != 0u) ? LT_AX_PARK : LT_AX_SKIP;
}

int
lt_axok(const lt_blk_t *b, uint32_t i, uint32_t *lo, uint32_t *hi)
{
    uint32_t at = lbat(b, i);

    assert(b != NULL && lo != NULL && hi != NULL);
    assert(b->ins[i].op == (uint8_t)LT_IR_BRX);

    if (at <= i || at > b->nins) return LT_AX_NO;
    *lo = first(b, i, at);
    *hi = at;
    return xwake(b, *lo, at, xdep(b, i));
}

/* ---- Divergence ---- */

static int srdv(int64_t r)
{
    switch (r) {
    case (int64_t)LT_SR_LSZ_X: case (int64_t)LT_SR_LSZ_Y:
    case (int64_t)LT_SR_LSZ_Z: case (int64_t)LT_SR_GID_X:
    case (int64_t)LT_SR_GID_Y: case (int64_t)LT_SR_GID_Z:
    case (int64_t)LT_SR_GSZ_X: case (int64_t)LT_SR_GSZ_Y:
    case (int64_t)LT_SR_GSZ_Z:
        return 0;
    default:
        return 1;
    }
}

static uint32_t dvcls(const lt_bin_t *n)
{
    assert(n != NULL);
    assert(n->op < lt_ir_opn);

    switch (lt_ir_ops[n->op].cls) {
    case LT_IC_MISC:
        if (n->op == (uint8_t)LT_IR_SREG) return srdv(n->imm) ? D_DIV : D_UNI;
        if (n->op == (uint8_t)LT_IR_CONST) return D_UNI;
        if (n->op == (uint8_t)LT_IR_ARG)   return D_UNI;
        return D_DIV;
    case LT_IC_LANE:
        return (n->op == (uint8_t)LT_IR_SHUFFLE
             || n->op == (uint8_t)LT_IR_SHFLOWN
             || n->op == (uint8_t)LT_IR_LPERM
             || n->op == (uint8_t)LT_IR_MATMUL
             || n->op == (uint8_t)LT_IR_FRAG) ? D_DIV : D_UNI;
    case LT_IC_ARITH: case LT_IC_BIT:  case LT_IC_MOVE:
    case LT_IC_CVT:   case LT_IC_CMP:  case LT_IC_SEL:
        return D_PROP;
    case LT_IC_MEM:   case LT_IC_ATOM: case LT_IC_CTRL:
    case LT_IC_SYNC:  case LT_IC_EXEC: case LT_IC_COUNT:
    default:
        return D_DIV;
    }
}

static void ctldv(lt_amod_t *a, const lt_blk_t *b)
{
    uint8_t  st[LT_MAX_ADEP];
    uint32_t dp = 0u, lo = 0u, hi = 0u;
    uint8_t  cur = 0u;

    memset(a->cdv, 0, sizeof a->cdv);
    memset(st, 0, sizeof st);
    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];

        if (n->op == (uint8_t)LT_IR_BRC && ok(n->a[0]) && a->vdv[n->a[0]] != 0u
            && n->a[1] >= 0 && (uint32_t)n->a[1] < b->nlbl) {
            int32_t t = b->lbl[n->a[1]].at;
            uint32_t x = (t < (int32_t)i) ? (uint32_t)t : i;
            uint32_t y = (t < (int32_t)i) ? i : (uint32_t)t;

            for (uint32_t j = x; j <= y && j < b->nins; j++) a->cdv[j] = 1u;
        }
        if (n->op == (uint8_t)LT_IR_BRX && lt_axok(b, i, &lo, &hi) != LT_AX_NO)
            for (uint32_t j = lo; j < hi; j++) a->cdv[j] = 1u;
        if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
            if (dp < LT_MAX_ADEP) st[dp] = cur;
            dp++;
        } else if (n->op == (uint8_t)LT_IR_ANDEXEC) {
            if (ok(n->a[0]) && a->vdv[n->a[0]] != 0u) cur = 1u;
        } else if (n->op == (uint8_t)LT_IR_POPEXEC) {
            if (dp > 0u) dp--;
            cur = (dp < LT_MAX_ADEP) ? st[dp] : 0u;
        }
        if (cur != 0u) a->cdv[i] = 1u;
    }
}

static int datadv(lt_amod_t *a, const lt_blk_t *b)
{
    int ch = 0;

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];
        int32_t         d = dval(n);
        uint32_t        k;
        uint8_t         dv;

        if (!ok(d) || n->op >= lt_ir_opn) continue;
        k  = dvcls(n);
        dv = (uint8_t)((k == D_DIV) ? 1u : 0u);
        if (k == D_PROP)
            for (uint32_t j = ubeg(n); j < uend(n) && j < LT_MAX_LARG; j++)
                if (ok(n->a[j]) && a->vdv[n->a[j]] != 0u) dv = 1u;
        if (a->cdv[i] != 0u) dv = 1u;
        if (dv != 0u && a->vdv[d] == 0u) { a->vdv[d] = 1u; ch = 1; }
    }
    return ch;
}

static void divrg(lt_amod_t *a, const lt_blk_t *b)
{
    int ch = 1;

    assert(a != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t g = 0; ch != 0 && g < 32u; g++) {
        ctldv(a, b);
        ch = datadv(a, b);
    }
    ctldv(a, b);
}

/* ---- Spill cost ---- */

static uint32_t dwgt(uint32_t d)
{
    static const uint32_t w[9] = {
        1u, 10u, 100u, 1000u, 10000u, 100000u, 1000000u, 10000000u,
        100000000u
    };

    return w[(d > 8u) ? 8u : d];
}

static void bump(lt_amod_t *a, int32_t v, uint32_t add)
{
    if (!ok(v)) return;
    if (a->vcs[v] + add < a->vcs[v]) a->vcs[v] = 0xFFFFFFFFu;
    else                             a->vcs[v] += add;
}

static void costs(lt_amod_t *a, const lt_blk_t *b)
{
    uint32_t wv = (a->wave == 64u) ? 64u : 32u;

    assert(a != NULL && b != NULL);
    assert(wv == 32u || wv == 64u);

    memset(a->vcs, 0, sizeof a->vcs);
    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];
        uint32_t        w = dwgt(a->dep[i]);
        int32_t         d = dval(n);

        for (uint32_t k = ubeg(n); k < uend(n) && k < LT_MAX_LARG; k++)
            for (uint32_t m = 0; m < nrun(n, k); m++) {
                int32_t v = n->a[k] + (int32_t)m;

                if (ok(v)) bump(a, v, w * ((a->vdv[v] != 0u) ? wv : 1u));
            }
        if (ok(d)) bump(a, d, w * ((a->vdv[d] != 0u) ? wv : 1u));
    }
}

/* ---- Homes ---- */

static void spill(lt_amod_t *a, int32_t v)
{
    uint32_t w = vwid(a, v);

    assert(a != NULL);
    assert(ok(v));

    if (a->vsk[v] != SP_REG) return;
    if (a->vdv[v] == 0u && a->sgn + w <= S_NUM) {
        a->vsk[v] = (uint8_t)SP_SGP;
        a->vhm[v] = (int32_t)a->sgn;
        a->sgn   += w;
        a->nspu++;
    } else {
        a->vsk[v] = (uint8_t)SP_MEM;
        a->vhm[v] = (int32_t)a->spb;
        a->spb   += SP_SLOT;
    }
    a->nspl++;
}

static int32_t rfree(const int32_t *use, uint32_t lo, uint32_t hi, uint32_t w)
{
    for (uint32_t r = lo; r + w <= hi; r++) {
        if (w == 2u && (r & 1u) != 0u) continue;
        if (use[r] >= 0) continue;
        if (w == 2u && use[r + 1u] >= 0) continue;
        return (int32_t)r;
    }
    return -1;
}

static int32_t victim(const lt_amod_t *a, const int32_t *use, uint32_t hi)
{
    int32_t  bv = -1;
    uint32_t bc = 0xFFFFFFFFu;

    assert(a != NULL && use != NULL);
    assert(hi <= LT_MAX_AVGPR);

    for (uint32_t r = a->vlow; r < hi; r++) {
        int32_t u = use[r];

        if (u < 0 || a->vsk[u] != SP_REG) continue;
        if (bv >= 0 && a->vcs[u] >= bc) continue;
        bc = a->vcs[u];
        bv = u;
    }
    return bv;
}

static void evict(lt_amod_t *a, int32_t *use, uint32_t hi, int32_t v)
{
    spill(a, v);
    for (uint32_t r = a->vlow; r < hi; r++)
        if (use[r] == v) use[r] = -1;
    a->vreg[v] = -1;
}

static void place(lt_amod_t *a, int32_t *use, uint32_t hi, int32_t v)
{
    uint32_t w = vwid(a, v);
    int32_t  r = -1;

    assert(a != NULL && use != NULL);
    assert(ok(v));

    for (uint32_t t = 0; t < 8u; t++) {
        int32_t k;

        r = rfree(use, a->vlow, hi, w);
        if (r >= 0) break;
        k = victim(a, use, hi);
        if (k < 0 || a->vcs[v] <= a->vcs[k]) { spill(a, v); return; }
        evict(a, use, hi, k);
    }
    if (r < 0) { spill(a, v); return; }
    a->vreg[v] = r;
    use[(uint32_t)r] = v;
    if (w == 2u) use[(uint32_t)r + 1u] = v;
    if ((uint32_t)r + w > a->nvgpr) a->nvgpr = (uint32_t)r + w;
}

/* ---- Linear scan ---- */

static void order(const lt_amod_t *a, const lt_blk_t *b, int32_t *hd,
                  int32_t *nx)
{
    uint32_t nv = (b->nval < LT_MAX_BVAL) ? b->nval : LT_MAX_BVAL;

    for (uint32_t i = 0; i <= b->nins && i < LT_MAX_BINS; i++) hd[i] = -1;
    for (uint32_t k = nv; k > 0u; k--) {
        uint32_t v = k - 1u;

        nx[v] = -1;
        if (a->vlo[v] < 0 || (uint32_t)a->vlo[v] >= LT_MAX_BINS) continue;
        nx[v] = hd[a->vlo[v]];
        hd[a->vlo[v]] = (int32_t)v;
    }
}

static uint32_t sweep(lt_amod_t *a, const lt_blk_t *b, uint32_t hi)
{
    static int32_t use[LT_MAX_AVGPR];
    static int32_t hd[LT_MAX_BINS];
    static int32_t nx[LT_MAX_BVAL];

    assert(a != NULL && b != NULL);
    assert(hi <= LT_MAX_AVGPR);

    for (uint32_t v = 0; v < LT_MAX_BVAL; v++) {
        a->vreg[v] = -1;
        a->vsk[v]  = (uint8_t)SP_REG;
        a->vhm[v]  = -1;
    }
    for (uint32_t r = 0; r < LT_MAX_AVGPR; r++) use[r] = -1;
    a->nvgpr = a->vlow;
    a->nspl  = 0u;
    a->nspu  = 0u;
    a->sgn   = a->sgb;
    a->spb   = (a->lmem + 7u) & ~7u;
    order(a, b, hd, nx);
    for (uint32_t i = 0; i < b->nins; i++) {
        for (uint32_t r = a->vlow; r < hi; r++)
            if (use[r] >= 0 && a->vhi[use[r]] < (int32_t)i) use[r] = -1;
        for (int32_t v = hd[i]; v >= 0; v = nx[v]) place(a, use, hi, v);
    }
    return a->nspl;
}

/* ---- A run has to be nameable as a range ---- */

static lt_res_t mheld(const lt_amod_t *a, const lt_blk_t *b)
{
    assert(a != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];

        if (n->op != (uint8_t)LT_IR_MATMUL
            && n->op != (uint8_t)LT_IR_FRAG) continue;
        for (uint32_t k = 1u; k <= 2u; k++) {
            uint32_t r = nrun(n, k);

            if (r == 1u) continue;
            for (uint32_t m = 0; m < r; m++) {
                int32_t v = n->a[k] + (int32_t)m;

                if (ok(v) && a->vsk[v] == SP_REG && a->vreg[v] >= 0) continue;
                return LT_WHY(LT_W_NOHREG, LT_EFULL, "matrix", n->line, r,
                              a->nspl);
            }
        }
    }
    return LT_OK;
}

/* ---- Label masks ---- */

static int brlbl(const lt_blk_t *b, uint32_t i, int32_t *lbl)
{
    const lt_bin_t *n = &b->ins[i];
    int32_t         l;

    assert(b != NULL && lbl != NULL);
    assert(i < b->nins);

    if (n->op != (uint8_t)LT_IR_BR && n->op != (uint8_t)LT_IR_BRC
        && n->op != (uint8_t)LT_IR_BRCU) return 0;
    l = (n->op == (uint8_t)LT_IR_BR) ? n->a[0] : n->a[1];
    if (l < 0 || (uint32_t)l >= b->nlbl || b->lbl[l].at < 0) return 0;
    *lbl = l;
    return 1;
}

static lt_res_t mspan(lt_amod_t *a, const lt_blk_t *b)
{
    int32_t l = 0;

    assert(a != NULL && b != NULL);
    assert(b->nlbl <= LT_MAX_BLBL);

    a->nmit = b->nlbl;
    a->nedg = 0u;
    for (uint32_t k = 0; k < b->nlbl; k++) {
        a->mlo[k] = (b->lbl[k].at < 0) ? 0u : (uint32_t)b->lbl[k].at;
        a->mhi[k] = a->mlo[k];
    }
    for (uint32_t i = 0; i < b->nins; i++) {
        uint32_t at;

        if (!brlbl(b, i, &l)) continue;
        at = (uint32_t)b->lbl[l].at;
        if (i < a->mlo[l]) a->mlo[l] = i;
        if (i > a->mhi[l]) a->mhi[l] = i;
        if (at > i) continue;
        if (a->nmit >= LT_MAX_AMIT)
            return LT_WHY(LT_W_NOHREG, LT_EFULL, "mask", i, a->nmit,
                          LT_MAX_AMIT);
        a->esrc[a->nedg] = i;
        a->etgt[a->nedg] = at;
        a->nedg++;
        if (b->ins[i].op == (uint8_t)LT_IR_BR) continue;
        a->mins[a->nmit] = i;
        a->mlo[a->nmit]  = at;
        a->mhi[a->nmit]  = i;
        a->nmit++;
    }
    return LT_OK;
}

static lt_res_t xmask(lt_amod_t *a, const lt_blk_t *b)
{
    uint32_t lo = 0u, hi = 0u;

    assert(a != NULL && b != NULL);
    assert(a->nmit <= LT_MAX_AMIT);

    a->xpk = 0u;
    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)LT_IR_BRX
            && lt_axok(b, i, &lo, &hi) == LT_AX_PARK) a->xpk = 1u;
    if (a->xpk == 0u) return LT_OK;
    a->park = 1u;
    for (uint32_t i = 0; i < b->nins; i++) {
        if (b->ins[i].op != (uint8_t)LT_IR_BRX) continue;
        if (lt_axok(b, i, &lo, &hi) == LT_AX_NO) continue;
        if (a->nmit >= LT_MAX_AMIT)
            return LT_WHY(LT_W_NOHREG, LT_EFULL, "mask", i, a->nmit,
                          LT_MAX_AMIT);
        a->mins[a->nmit] = i;
        a->mlo[a->nmit]  = lo;
        a->mhi[a->nmit]  = hi;
        a->nmit++;
    }
    return LT_OK;
}

static void mgrow(lt_amod_t *a)
{
    assert(a != NULL);
    assert(a->nedg <= LT_MAX_AMIT);

    for (uint32_t t = 0; t < a->nmit; t++) {
        for (uint32_t p = 0; p <= a->nedg; p++) {
            uint32_t lo = a->mlo[t];

            for (uint32_t e = 0; e < a->nedg; e++)
                if (a->esrc[e] >= a->mlo[t] && a->esrc[e] <= a->mhi[t]
                    && a->etgt[e] < a->mlo[t]) a->mlo[t] = a->etgt[e];
            if (a->mlo[t] == lo) break;
        }
    }
}

static void msort(lt_amod_t *a)
{
    assert(a != NULL);
    assert(a->nmit <= LT_MAX_AMIT);

    for (uint32_t t = 0; t < a->nmit; t++) {
        uint32_t j = t;

        while (j > 0u && a->mlo[a->mord[j - 1u]] > a->mlo[t]) {
            a->mord[j] = a->mord[j - 1u];
            j--;
        }
        a->mord[j] = (uint16_t)t;
    }
}

static lt_res_t mpaint(lt_amod_t *a, const lt_blk_t *b)
{
    static uint32_t end[LT_MAX_AMIT];
    uint32_t        nr = 0u;

    assert(a != NULL && b != NULL);
    assert(a->nmit <= LT_MAX_AMIT);

    msort(a);
    for (uint32_t k = 0; k < a->nmit; k++) {
        uint32_t t = a->mord[k];
        uint32_t r = 0u;

        while (r < nr && end[r] >= a->mlo[t]) r++;
        if (r == nr) nr++;
        end[r] = a->mhi[t];
        if (t < b->nlbl) a->lreg[t] = (uint16_t)r;
        else             a->creg[a->mins[t]] = (uint16_t)r;
    }
    a->nmask = nr;
    a->nmreg = (nr > LT_MAX_AMSK) ? LT_MAX_AMSK - 2u : nr;
    return LT_OK;
}

lt_res_t
lt_amsk(lt_amod_t *a, const lt_blk_t *b)
{
    lt_res_t r;

    assert(a != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    r = mspan(a, b);
    if (r == LT_OK) r = xmask(a, b);
    if (r != LT_OK) return r;
    mgrow(a);
    return mpaint(a, b);
}

/* ---- Entry ---- */

lt_res_t
lt_aral(lt_amod_t *a, const lt_blk_t *b)
{
    uint32_t hi, ms;

    assert(a != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL && a->nmreg <= a->nmask);

    a->sgb = S_MSK + 2u * ((a->nmask < LT_MAX_AMSK) ? a->nmask : LT_MAX_AMSK);
    ivals(a, b);
    loops(a, b);
    divrg(a, b);
    costs(a, b);

    ms = ((a->w64 != 0u) ? 2u : 1u) * (a->nmask - a->nmreg);
    hi = LT_MAX_AVGPR - (V_BASE - a->vlow) - ((a->hb != 0u) ? 4u : 0u)
       - 2u * a->mn - a->mar - a->mbr;
    if (ms != 0u && ms + a->vlow + LT_MAX_ARLY + 1u >= hi)
        return LT_WHY(LT_W_NOHREG, LT_EFULL, "mask", 0u, ms, hi);
    hi -= ms;
    if (sweep(a, b, hi) == 0u) {
        a->rly = 0u;
        return LT_OK;
    }
    hi -= LT_MAX_ARLY + 1u;
    (void)sweep(a, b, hi);
    a->rly = (a->nvgpr + 1u) & ~1u;
    a->nvgpr = a->rly + LT_MAX_ARLY;
    if (a->spb > a->lmem + SP_SLOT * SP_MAX)
        return LT_WHY(LT_W_NOHREG, LT_EFULL, "spill", 0u, a->nspl, SP_MAX);
    a->lmem = a->spb;
    a->flat = 1u;
    return mheld(a, b);
}
