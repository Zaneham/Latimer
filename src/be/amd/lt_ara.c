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

static uint32_t dvcls(const lt_amod_t *a, const lt_bin_t *n)
{
    assert(a != NULL && n != NULL);
    assert(n->op < lt_ir_opn);

    switch (lt_ir_ops[n->op].cls) {
    case LT_IC_MISC:
        if (n->op == (uint8_t)LT_IR_SREG) return srdv(n->imm) ? D_DIV : D_UNI;
        if (n->op == (uint8_t)LT_IR_CONST) return D_UNI;
        if (n->op == (uint8_t)LT_IR_ARG)   return D_UNI;
        return D_DIV;
    case LT_IC_LANE:
        if (a->wave != ((a->w64 != 0u) ? 64u : 32u)) return D_DIV;
        return (n->op == (uint8_t)LT_IR_SHUFFLE
             || n->op == (uint8_t)LT_IR_READLANE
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

/* Lanes a branch parts are apart until everything either arm can jump to is
   behind them, so the stretch grows until no branch in it leaves it. */
static void dvspan(const lt_blk_t *b, uint32_t i, uint32_t *lo, uint32_t *hi)
{
    uint32_t t = lbat(b, i), x = i, y = i, dx = i, dy = i;

    assert(b != NULL && lo != NULL && hi != NULL);
    assert(i < b->nins);

    if (t != UINT32_MAX && t < x) x = t;
    if (t != UINT32_MAX && t > y) y = t;
    for (uint32_t g = 0; g <= b->nins && (dx > x || dy < y); g++) {
        uint32_t j = (dx > x) ? --dx : ++dy;

        if (j >= b->nins) continue;
        t = lbat(b, j);
        if (t == UINT32_MAX) continue;
        if (t < x) x = t;
        if (t > y) y = t;
    }
    *lo = x;
    *hi = y;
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
            && (a->cdv[i] & 2u) == 0u) {
            dvspan(b, i, &lo, &hi);
            for (uint32_t j = lo; j <= hi && j < b->nins; j++) a->cdv[j] |= 2u;
        }
        if (n->op == (uint8_t)LT_IR_BRX && lt_axok(b, i, &lo, &hi) != LT_AX_NO)
            for (uint32_t j = lo; j < hi; j++) a->cdv[j] |= 1u;
        if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
            if (dp < LT_MAX_ADEP) st[dp] = cur;
            dp++;
        } else if (n->op == (uint8_t)LT_IR_ANDEXEC) {
            if (ok(n->a[0]) && a->vdv[n->a[0]] != 0u) cur = 1u;
        } else if (n->op == (uint8_t)LT_IR_POPEXEC) {
            if (dp > 0u) dp--;
            cur = (dp < LT_MAX_ADEP) ? st[dp] : 0u;
        }
        if (cur != 0u) a->cdv[i] |= 1u;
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
        k  = dvcls(a, n);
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

/* ---- Which block goes where ---- */

/* A wave runs straight down and picks parked lanes up at their label, so
   lanes only meet again if a block sits below everything that leads to it
   and a loop sits in one piece. The guest's own order promises neither. */

#define OB_NO 0xFFFFu

typedef struct {
    uint32_t bs[LT_MAX_AOBB + 1u];
    uint16_t s0[LT_MAX_AOBB];
    uint16_t s1[LT_MAX_AOBB];
    uint16_t po[LT_MAX_AOBB + 2u];
    uint16_t pe[2u * LT_MAX_AOBB];
    uint16_t sk[4u * LT_MAX_AOBB];
    uint8_t  ph[LT_MAX_AOBB];
    uint16_t rp[LT_MAX_AOBB];
    uint16_t rv[LT_MAX_AOBB];
    uint16_t lp[LT_MAX_AOBB];
    uint16_t lu[LT_MAX_AOBB];
    uint16_t ls[LT_MAX_AOBB];
    uint16_t nl[LT_MAX_AOBB];
    int32_t  ll[LT_MAX_AOBB];
    uint16_t np[LT_MAX_AOBB];
    uint8_t  dn[LT_MAX_AOBB];
    uint16_t od[LT_MAX_AOBB];
    uint8_t  nw[LT_MAX_BINS + 1u];
    uint32_t nb;
    uint32_t nr;
} ord_t;

static int obrk(const lt_blk_t *b, uint32_t i)
{
    uint8_t op = b->ins[i].op;

    assert(b != NULL);
    assert(i < b->nins);

    return op == (uint8_t)LT_IR_BR || op == (uint8_t)LT_IR_BRC
        || op == (uint8_t)LT_IR_BRCU;
}

static int oend(const lt_blk_t *b, uint32_t i)
{
    uint32_t f = lt_ir_ops[b->ins[i].op].flags;

    assert(b != NULL);
    assert(i < b->nins);

    return (f & LT_IF_TERM) != 0u && (f & LT_IF_LABEL) == 0u;
}

/* A guard is a push and a pop round one operation, which moves with its
   block. Anything holding a mask across a label is a guest that wrote its
   own structure, and that one is left where it is. */
static int omark(ord_t *o, const lt_blk_t *b)
{
    uint32_t d = 0u;

    assert(o != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    memset(o->nw, 0, (size_t)b->nins + 1u);
    for (uint32_t l = 0; l < b->nlbl; l++) {
        if (b->lbl[l].at < 0 || (uint32_t)b->lbl[l].at > b->nins) return 0;
        o->nw[b->lbl[l].at] = 1u;
    }
    o->nw[0] = 1u;
    for (uint32_t i = 0; i < b->nins; i++) {
        uint8_t op = b->ins[i].op;

        if (o->nw[i] != 0u && d != 0u) return 0;
        if (op == (uint8_t)LT_IR_BRX || op == (uint8_t)LT_IR_ALLEXEC
            || op == (uint8_t)LT_IR_CALL) return 0;
        if (op == (uint8_t)LT_IR_PUSHEXEC) d++;
        if (op == (uint8_t)LT_IR_POPEXEC) {
            if (d == 0u) return 0;
            d--;
        }
        if (op == (uint8_t)LT_IR_ANDEXEC && d == 0u) return 0;
        if (obrk(b, i) != 0 && d != 0u) return 0;
        if (d == 0u && (obrk(b, i) != 0 || oend(b, i) != 0))
            o->nw[i + 1u] = 1u;
    }
    return d == 0u;
}

static uint32_t oblk(const ord_t *o, uint32_t at)
{
    uint32_t lo = 0u, hi = o->nb;

    assert(o != NULL);
    assert(o->nb != 0u);

    if (at >= o->bs[o->nb]) return OB_NO;
    for (uint32_t g = 0; g < 32u && lo + 1u < hi; g++) {
        uint32_t mid = (lo + hi) / 2u;

        if (o->bs[mid] <= at) lo = mid;
        else                  hi = mid;
    }
    return lo;
}

static uint32_t osuc(const ord_t *o, uint32_t k, uint32_t e)
{
    assert(o != NULL);
    assert(k < o->nb && e < 2u);

    return (e == 0u) ? o->s0[k] : o->s1[k];
}

static int ocut(ord_t *o, const lt_blk_t *b)
{
    assert(o != NULL && b != NULL);
    assert(b->nins != 0u);

    o->nb = 0u;
    for (uint32_t i = 0; i < b->nins; i++) {
        if (o->nw[i] == 0u) continue;
        if (o->nb >= LT_MAX_AOBB) {
            lt_wput(LT_W_TOOBB, LT_EFULL, "order", i, o->nb, LT_MAX_AOBB);
            return 0;
        }
        o->bs[o->nb++] = i;
    }
    o->bs[o->nb] = b->nins;
    for (uint32_t k = 0; k < o->nb; k++) {
        uint32_t z  = o->bs[k + 1u] - 1u;
        uint32_t nx = (k + 1u < o->nb) ? k + 1u : OB_NO;

        o->s0[k] = (uint16_t)nx;
        o->s1[k] = (uint16_t)OB_NO;
        if (oend(b, z) != 0) o->s0[k] = (uint16_t)OB_NO;
        if (obrk(b, z) == 0) continue;
        o->s1[k] = (uint16_t)oblk(o, lbat(b, z));
        if (b->ins[z].op == (uint8_t)LT_IR_BR) o->s0[k] = (uint16_t)OB_NO;
    }
    return 1;
}

static void opred(ord_t *o)
{
    assert(o != NULL);
    assert(o->nb <= LT_MAX_AOBB);

    memset(o->po, 0, sizeof o->po);
    for (uint32_t k = 0; k < o->nb; k++)
        for (uint32_t e = 0; e < 2u; e++) {
            uint32_t t = osuc(o, k, e);

            if (t != OB_NO) o->po[t + 2u]++;
        }
    for (uint32_t k = 0; k < o->nb; k++)
        o->po[k + 2u] = (uint16_t)(o->po[k + 2u] + o->po[k + 1u]);
    for (uint32_t k = 0; k < o->nb; k++)
        for (uint32_t e = 0; e < 2u; e++) {
            uint32_t t = osuc(o, k, e);

            if (t != OB_NO) o->pe[o->po[t + 1u]++] = (uint16_t)k;
        }
}

static void owalk(ord_t *o)
{
    uint32_t n = 1u, at = o->nb;

    assert(o != NULL);
    assert(o->nb != 0u && o->nb <= LT_MAX_AOBB);

    memset(o->ph, 0, sizeof o->ph);
    memset(o->rp, 0xFF, sizeof o->rp);
    o->sk[0] = 0u;
    o->ph[0] = 1u;
    for (uint32_t g = 0; n != 0u && g < 4u * LT_MAX_AOBB; g++) {
        uint32_t k = o->sk[n - 1u], t;

        if (o->ph[k] > 2u) {
            at--;
            o->rp[k]  = (uint16_t)at;
            o->rv[at] = (uint16_t)k;
            n--;
            continue;
        }
        t = osuc(o, k, 2u - o->ph[k]);
        o->ph[k]++;
        if (t == OB_NO || o->ph[t] != 0u) continue;
        o->ph[t]   = 1u;
        o->sk[n++] = (uint16_t)t;
    }
    o->nr = o->nb - at;
}

/* ---- Its loops ---- */

static uint32_t otop(const ord_t *o, uint32_t k)
{
    uint32_t h = o->lp[k];

    assert(o != NULL);
    assert(k < o->nb);

    for (uint32_t g = 0; g < o->nb && h != OB_NO && o->lu[h] != OB_NO; g++)
        h = o->lu[h];
    return h;
}

static uint32_t opush(ord_t *o, uint32_t k, uint32_t h, uint32_t n)
{
    assert(o != NULL);
    assert(k < o->nb && h < o->nb);

    for (uint32_t i = o->po[k]; i < o->po[k + 1u]; i++) {
        uint32_t p = o->pe[i];

        if (o->rp[p] == OB_NO || o->rp[p] < o->rp[h]) continue;
        if (n < 4u * LT_MAX_AOBB) o->sk[n++] = (uint16_t)p;
    }
    return n;
}

static void oloop(ord_t *o, uint32_t h)
{
    uint32_t n = 0u;

    assert(o != NULL);
    assert(h < o->nb);

    for (uint32_t i = o->po[h]; i < o->po[h + 1u]; i++) {
        uint32_t p = o->pe[i];

        if (o->rp[p] != OB_NO && o->rp[p] >= o->rp[h]) o->nl[h]++;
    }
    if (o->nl[h] == 0u) return;
    n = opush(o, h, h, n);
    if (o->lp[h] == OB_NO) o->lp[h] = (uint16_t)h;
    for (uint32_t g = 0; n != 0u && g < 8u * LT_MAX_AOBB; g++) {
        uint32_t x = o->sk[--n];
        uint32_t t = otop(o, x);

        if (t == h) continue;
        if (t == OB_NO) { o->lp[x] = (uint16_t)h; n = opush(o, x, h, n); }
        else            { o->lu[t] = (uint16_t)h; n = opush(o, t, h, n); }
    }
}

static void onest(ord_t *o)
{
    assert(o != NULL);
    assert(o->nr <= o->nb);

    memset(o->lp, 0xFF, sizeof o->lp);
    memset(o->lu, 0xFF, sizeof o->lu);
    memset(o->ls, 0, sizeof o->ls);
    memset(o->nl, 0, sizeof o->nl);
    for (uint32_t i = o->nb; i > o->nb - o->nr; i--) oloop(o, o->rv[i - 1u]);
    for (uint32_t k = 0; k < o->nb; k++)
        for (uint32_t h = o->lp[k], g = 0; h != OB_NO && g < o->nb;
             h = o->lu[h], g++) o->ls[h]++;
    for (uint32_t h = 0; h < o->nb; h++)
        if (o->ls[h] == 0u) o->nl[h] = 0u;
}

/* ---- Its order ---- */

static int oin(const ord_t *o, uint32_t k, uint32_t top)
{
    uint32_t h = o->lp[k];

    assert(o != NULL);
    assert(k < o->nb);

    if (top == OB_NO) return 1;
    for (uint32_t g = 0; g < o->nb && h != OB_NO; g++) {
        if (h == top) return 1;
        h = o->lu[h];
    }
    return 0;
}

static uint32_t opick(const ord_t *o, uint32_t lo, uint32_t top)
{
    uint32_t any = OB_NO;

    assert(o != NULL);
    assert(lo <= o->nb);

    for (uint32_t k = lo; k < o->nb; k++) {
        if (o->dn[k] != 0u || o->rp[k] == OB_NO || o->np[k] != 0u) continue;
        if (oin(o, k, top) != 0) return k;
        if (any == OB_NO) any = k;
    }
    return any;
}

static int osort(ord_t *o)
{
    uint32_t top = OB_NO, lo = 0u;
    int      mv = (o->nr != o->nb);

    assert(o != NULL);
    assert(o->nr != 0u);

    memset(o->np, 0, sizeof o->np);
    memset(o->dn, 0, sizeof o->dn);
    for (uint32_t k = 0; k < o->nb; k++)
        for (uint32_t i = o->po[k]; i < o->po[k + 1u]; i++)
            if (o->rp[o->pe[i]] < o->rp[k]) o->np[k]++;
    for (uint32_t n = 0; n < o->nr; n++) {
        uint32_t k = opick(o, lo, top);

        if (k == OB_NO) return -1;
        o->od[n] = (uint16_t)k;
        o->dn[k] = 1u;
        while (lo < o->nb && o->dn[lo] != 0u) lo++;
        if (k != n || o->nl[k] > 1u) mv = 1;
        for (uint32_t e = 0; e < 2u; e++) {
            uint32_t t = osuc(o, k, e);

            if (t != OB_NO && o->rp[t] > o->rp[k]) o->np[t]--;
        }
        if (o->nl[k] != 0u) top = k;
        for (uint32_t h = o->lp[k], g = 0; h != OB_NO && g < o->nb;
             h = o->lu[h], g++) o->ls[h]--;
        while (top != OB_NO && o->ls[top] == 0u) top = o->lu[top];
    }
    return mv;
}

/* ---- Writing it out ---- */

static int32_t onewl(lt_blk_t *d)
{
    lt_lbl_t *l;

    assert(d != NULL);
    assert(d->nlbl <= LT_MAX_BLBL);

    if (d->nlbl >= LT_MAX_BLBL) {
        lt_wput(LT_W_LBLFULL, LT_EFULL, "order", 0u, d->nlbl, LT_MAX_BLBL);
        return LT_L_NONE;
    }
    l = &d->lbl[d->nlbl];
    memset(l->name, 0, sizeof l->name);
    l->at = -1;
    return (int32_t)d->nlbl++;
}

static int32_t olbl(const ord_t *o, const lt_blk_t *b, lt_blk_t *d,
                    int32_t *hl, uint32_t k)
{
    assert(o != NULL && b != NULL && d != NULL);
    assert(k < o->nb && hl != NULL);

    if (hl[k] != LT_L_NONE) return hl[k];
    for (uint32_t l = 0; l < b->nlbl; l++)
        if ((uint32_t)b->lbl[l].at == o->bs[k]) {
            hl[k] = (int32_t)l;
            return hl[k];
        }
    hl[k] = onewl(d);
    return hl[k];
}

static lt_res_t obr(lt_blk_t *d, int32_t l, uint32_t line)
{
    assert(d != NULL);
    assert(l < (int32_t)LT_MAX_BLBL);

    if (l < 0) return LT_EFULL;
    return lt_bemit(d, LT_IR_BR, LT_IT_NONE, &l, 1u, 0, line);
}

static int32_t oback(const ord_t *o, uint32_t k, uint32_t t)
{
    assert(o != NULL);
    assert(k < o->nb);

    if (t == OB_NO || o->rp[t] > o->rp[k]) return LT_L_NONE;
    return o->ll[t];
}

static lt_res_t obody(const ord_t *o, const lt_blk_t *b, lt_blk_t *d,
                      uint32_t k)
{
    uint32_t n = o->bs[k + 1u] - o->bs[k];

    assert(o != NULL && b != NULL && d != NULL);
    assert(n != 0u);

    if (d->nins + n > LT_MAX_BINS)
        return LT_WHY(LT_W_BLKFULL, LT_EFULL, "order", 0u, d->nins + n,
                      LT_MAX_BINS);
    memcpy(&d->ins[d->nins], &b->ins[o->bs[k]], n * sizeof d->ins[0]);
    d->nins += n;
    if (obrk(b, o->bs[k + 1u] - 1u) != 0) {
        lt_bin_t *z = &d->ins[d->nins - 1u];
        int32_t   l = oback(o, k, o->s1[k]);

        if (l != LT_L_NONE) z->a[z->na - 1u] = l;
    }
    return LT_OK;
}

static lt_res_t ofall(ord_t *o, const lt_blk_t *b, lt_blk_t *d, int32_t *hl,
                      uint32_t n, int lat)
{
    uint32_t k = o->od[n], z = o->bs[k + 1u] - 1u, t = o->s0[k];
    int32_t  l = oback(o, k, t);

    assert(o != NULL && b != NULL && d != NULL);
    assert(n < o->nr);

    if (l != LT_L_NONE) return obr(d, l, b->ins[z].line);
    if (t != OB_NO) {
        if (lat == 0 && n + 1u < o->nr && o->od[n + 1u] == t) return LT_OK;
        return obr(d, olbl(o, b, d, hl, t), b->ins[z].line);
    }
    if (oend(b, z) != 0 || b->ins[z].op == (uint8_t)LT_IR_BR) return LT_OK;
    if (lat == 0 && n + 1u == o->nr) return LT_OK;
    return lt_bemit(d, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, b->ins[z].line);
}

static lt_res_t owrit(ord_t *o, const lt_blk_t *b, lt_blk_t *d)
{
    static int32_t  hl[LT_MAX_AOBB];
    static uint32_t st[LT_MAX_AOBB];
    lt_res_t        r = LT_OK;

    assert(o != NULL && b != NULL && d != NULL);
    assert(o->nr != 0u);

    for (uint32_t k = 0; k < o->nb; k++) {
        hl[k]    = LT_L_NONE;
        o->ll[k] = (o->nl[k] > 1u) ? onewl(d) : LT_L_NONE;
        if (o->nl[k] > 1u && o->ll[k] < 0) return LT_EFULL;
        for (uint32_t h = o->lp[k], g = 0; h != OB_NO && g < o->nb;
             h = o->lu[h], g++) o->ls[h]++;
    }
    memset(st, 0xFF, sizeof st);
    for (uint32_t n = 0; n < o->nr && r == LT_OK; n++) {
        uint32_t k = o->od[n];
        int      lat = 0;

        st[k] = d->nins;
        for (uint32_t h = o->lp[k], g = 0; h != OB_NO && g < o->nb;
             h = o->lu[h], g++)
            if (--o->ls[h] == 0u && o->nl[h] > 1u) lat = 1;
        r = obody(o, b, d, k);
        if (r == LT_OK) r = ofall(o, b, d, hl, n, lat);
        for (uint32_t h = o->lp[k], g = 0; r == LT_OK && h != OB_NO
             && g < o->nb; h = o->lu[h], g++) {
            if (o->ls[h] != 0u || o->nl[h] < 2u) continue;
            d->lbl[o->ll[h]].at = (int32_t)d->nins;
            r = obr(d, olbl(o, b, d, hl, h), b->ins[o->bs[k + 1u] - 1u].line);
        }
    }
    for (uint32_t k = 0; k < o->nb; k++)
        if (hl[k] >= (int32_t)b->nlbl) d->lbl[hl[k]].at = (int32_t)st[k];
    for (uint32_t l = 0; l < b->nlbl; l++) {
        uint32_t k = oblk(o, (uint32_t)b->lbl[l].at);

        d->lbl[l].at = (int32_t)((k == OB_NO || st[k] == UINT32_MAX)
                                 ? d->nins : st[k]);
    }
    return r;
}

const lt_blk_t *
lt_aord(const lt_blk_t *b)
{
    static ord_t    o;
    static lt_blk_t d;
    int             mv;

    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    if (b->nins == 0u || omark(&o, b) == 0) return b;
    if (ocut(&o, b) == 0) return NULL;
    opred(&o);
    owalk(&o);
    onest(&o);
    mv = osort(&o);
    if (mv < 0) return NULL;
    if (mv == 0) return b;

    lt_bini(&d);
    memcpy(d.lbl, b->lbl, b->nlbl * sizeof d.lbl[0]);
    memcpy(d.gdat, b->gdat, sizeof d.gdat);
    d.nval = b->nval;
    d.nlbl = b->nlbl;
    d.lmem = b->lmem;
    d.smem = b->smem;
    d.gmem = b->gmem;
    d.wave = b->wave;
    d.pat  = b->pat;
    d.psz  = b->psz;
    d.rsm  = b->rsm;
    if (owrit(&o, b, &d) != LT_OK) return NULL;
    return &d;
}

/* ---- Entry ---- */

lt_res_t
lt_aral(lt_amod_t *a, const lt_blk_t *b)
{
    uint32_t hi, ms;

    assert(a != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL && a->nmreg <= a->nmask);

    a->vlow = (a->pack != 0u) ? V_T : a->vtop;
    a->sgb = S_MSK + 2u * ((a->nmask < LT_MAX_AMSK) ? a->nmask : LT_MAX_AMSK);
    ivals(a, b);
    loops(a, b);
    divrg(a, b);
    costs(a, b);

    ms = ((a->w64 != 0u) ? 2u : 1u) * (a->nmask - a->nmreg);
    hi = LT_MAX_AVGPR - (a->vtop - a->vlow) - ((a->hb != 0u) ? 4u : 0u)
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
