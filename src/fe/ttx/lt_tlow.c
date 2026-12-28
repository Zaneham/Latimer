/*
 * lt_tlow.c — Tensix SFPU lowering into Lingua.
 *
 * LReg is the register file. Eight writable entries, four that are read
 * only constants, and a per lane flag stack that is EXEC.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_ttx.h"
#include "lt_why.h"
#include <string.h>
#include <stdio.h>
#include <assert.h>

/* ---- Fields ---- */

static int32_t fidx(const lt_tinst_t *i, const char *n)
{
    assert(i != NULL && n != NULL);
    assert(i->nf <= LT_MAX_TF);

    for (uint32_t k = 0; k < i->nf && k < LT_MAX_TF; k++)
        if (i->fnm[k] != NULL && strcmp(i->fnm[k], n) == 0) return (int32_t)k;
    return -1;
}

static int64_t sext(uint32_t v, uint32_t w)
{
    assert(w > 0u && w <= 32u);
    assert(w != 0u);

    if (w >= 32u) return (int64_t)(int32_t)v;
    if ((v & (1u << (w - 1u))) != 0u) return (int64_t)v - ((int64_t)1 << w);
    return (int64_t)v;
}

/* ---- Values ---- */

static int32_t emit(lt_tlw_t *g, uint32_t op, lt_itype_t ty, const int32_t *a,
                    uint32_t na, int64_t imm, uint32_t line)
{
    assert(g != NULL && a != NULL);
    assert(na <= LT_MAX_LARG);

    for (uint32_t k = 0; k < na; k++)
        if (a[k] == LT_V_NONE) return LT_V_NONE;
    if (lt_bemit(g->b, op, ty, a, na, imm, line) != LT_OK) return LT_V_NONE;
    return na > 0u ? a[0] : 0;
}

static int32_t konst(lt_tlw_t *g, int64_t v, lt_itype_t ty, uint32_t line)
{
    int32_t d = lt_bval(g->b);

    assert(g != NULL);
    assert(ty < LT_IT_COUNT);

    if (d == LT_V_NONE) return LT_V_NONE;
    if (lt_itbits(ty) == 32u) v &= 0xFFFFFFFFll;
    return emit(g, LT_IR_CONST, ty, &d, 1u, v, line);
}

static int64_t fbits(float v)
{
    union { float f; uint32_t u; } c;

    assert(sizeof c.f == sizeof c.u);
    assert(sizeof c.u == 4u);

    c.f = v;
    return (int64_t)c.u;
}

int32_t lt_tlreg(lt_tlw_t *g, uint32_t n)
{
    char nm[LT_MAX_TNAME];
    int  k = snprintf(nm, sizeof nm, "l%u", n);

    assert(g != NULL);
    assert(n < 8u);

    if (k <= 0 || (size_t)k >= sizeof nm) return LT_V_NONE;
    return lt_vget(g->vm, g->b, nm, (uint32_t)k);
}

int32_t lt_tlrd(lt_tlw_t *g, uint32_t n, lt_itype_t ty, uint32_t line)
{
    int32_t a[3];

    assert(g != NULL);
    assert(ty < LT_IT_COUNT);

    if (n < 8u)   return lt_tlreg(g, n);
    if (n == 8u)  return konst(g, fbits(0.8373f), ty, line);
    if (n == 9u)  return konst(g, 0, ty, line);
    if (n == 10u) return konst(g, fbits(1.0f), ty, line);
    if (n != 15u) return LT_V_NONE;

    a[0] = lt_bval(g->b);
    if (emit(g, LT_IR_SREG, LT_IT_U32, a, 1u, LT_SR_LANE, line) == LT_V_NONE)
        return LT_V_NONE;
    a[1] = a[0];
    a[2] = konst(g, 2, LT_IT_U32, line);
    a[0] = lt_bval(g->b);
    return emit(g, LT_IR_IMUL, LT_IT_U32, a, 3u, 0, line);
}

/* ---- Operands ---- */

static int32_t fieldv(lt_tlw_t *g, const lt_tinst_t *i, uint32_t id,
                      lt_itype_t ty, uint32_t line)
{
    int32_t k;

    assert(g != NULL && i != NULL);
    assert(id < (uint32_t)LT_TN_COUNT);

    k = fidx(i, lt_ttx_fnm[id]);
    if (k < 0) return LT_V_NONE;

    switch ((lt_tfid_t)id) {
    case LT_TN_LREG_DEST: case LT_TN_LREG_IND: case LT_TN_LREG_C:
    case LT_TN_LREG_SRC_A: case LT_TN_LREG_SRC_B: case LT_TN_LREG_SRC_C:
        return lt_tlrd(g, i->fv[k], ty, line);
    case LT_TN_IMM12_MATH:
        return konst(g, sext(i->fv[k], 12u), ty, line);
    case LT_TN_IMM16:
        return konst(g, (int64_t)i->fv[k], ty, line);
    case LT_TN_IMM16_MATH:
        return konst(g, (int64_t)i->fv[k] << 16, ty, line);
    case LT_TN_COUNT:
    default:
        return LT_V_NONE;
    }
}

static int32_t mask(lt_tlw_t *g, uint32_t line)
{
    assert(g != NULL);
    assert(g->nmask <= LT_MAX_TMASK);

    if (g->cur == LT_V_NONE) return konst(g, 1, LT_IT_PRED, line);
    return g->cur;
}

static int32_t resolve(lt_tlw_t *g, const lt_tinst_t *i, int16_t ref,
                       const int32_t *tmp, lt_itype_t ty, uint32_t line)
{
    assert(g != NULL && i != NULL && tmp != NULL);
    assert(ref >= LT_LA_TMP2 || LT_LA_ISLIT(ref));

    if (LT_LA_ISLIT(ref)) return konst(g, LT_LA_LITV(ref), ty, line);
    if (ref == LT_LA_TEMP) return tmp[0];
    if (ref == LT_LA_TMP2) return tmp[1];
    if (ref == LT_LA_MASK) return mask(g, line);
    if (ref < LT_LA_FLD)   return LT_V_NONE;
    return fieldv(g, i, (uint32_t)(ref - LT_LA_FLD), ty, line);
}

/* ---- Rule lookup ---- */

lt_res_t
lt_tmod(char *out, uint32_t n, const lt_tinst_t *i)
{
    int32_t k = fidx(i, "instr_mod1");
    int32_t j;
    int      w;

    assert(out != NULL && i != NULL);
    assert(n >= LT_MAX_TMOD);

    if (k < 0) k = fidx(i, "instr_mod0");
    if (k < 0) { out[0] = '\0'; return LT_OK; }

    j = fidx(i, "imm12_math");
    w = snprintf(out, n, "m%u%s", i->fv[k],
                 (j >= 0 && (i->fv[j] & 0x800u) != 0u) ? ".n" : "");
    if (w <= 0 || (uint32_t)w >= n) return LT_EBAD;
    return LT_OK;
}

static int wtest(const lt_tinst_t *i, const lt_lrule_t *r)
{
    int32_t k;

    assert(i != NULL && r != NULL);
    assert(r->wfld < (uint8_t)LT_TN_COUNT);

    if (r->wop == LT_LW_NONE) return 1;
    k = fidx(i, lt_ttx_fnm[r->wfld]);
    if (k < 0) return 0;
    return lt_lwtst(r->wop, (uint64_t)i->fv[k], r->wval);
}

lt_res_t
lt_tlrul(const lt_tinst_t *i, lt_lrule_t *out)
{
    char md[LT_MAX_TMOD];

    assert(i != NULL && out != NULL);
    assert(lt_ttx_lrulen > 0u);

    memset(out, 0, sizeof *out);
    if (i->mnem == NULL) return LT_EBAD;
    if (lt_tmod(md, sizeof md, i) != LT_OK) return LT_EBAD;

    for (uint32_t k = 0; k < lt_ttx_lrulen; k++) {
        const lt_lrule_t *r = &lt_ttx_lrule[k];

        if (strcmp(r->base, i->mnem) != 0) continue;
        if (r->mod == NULL) {
            if (md[0] != '\0') continue;
        } else if (strcmp(r->mod, md) != 0) {
            continue;
        }
        if (!wtest(i, r)) continue;
        *out = *r;
        return LT_OK;
    }
    return LT_EHOLE;
}

/* ---- Lowering ---- */

static int wellf(const lt_tinst_t *i, uint32_t at)
{
    assert(i != NULL);
    assert(i->nf <= LT_MAX_TF);

    for (uint32_t k = 0; k < i->nf && k < LT_MAX_TF; k++) {
        const char *n = i->fnm[k];
        uint32_t    l;

        if (n == NULL || strncmp(n, "lreg_", 5u) != 0) continue;
        l = (strcmp(n, "lreg_dest") == 0 || strcmp(n, "lreg_ind") == 0)
            ? 8u : 16u;
        if (i->fv[k] >= l) {
            lt_wput(LT_W_FIELDVAL, LT_EHOLE, n, at, i->fv[k], l);
            return 0;
        }
    }
    return 1;
}

static uint32_t tmpuse(const lt_lrule_t *r)
{
    uint32_t u = 0u;

    assert(r != NULL);
    assert(r->nstep <= LT_MAX_LSTEP);

    for (uint32_t k = 0; k < r->nstep; k++) {
        const lt_lstep_t *s = &lt_ttx_lstep[r->step + k];

        for (uint32_t j = 0; j < s->na && j < LT_MAX_LARG; j++) {
            if (s->a[j] == LT_LA_TEMP) u |= 1u;
            if (s->a[j] == LT_LA_TMP2) u |= 2u;
        }
    }
    return u;
}

static lt_res_t flip(lt_tlw_t *g, uint32_t at)
{
    int32_t a[3];
    int32_t top, n;

    assert(g != NULL);
    assert(g->nmask <= LT_MAX_TMASK);

    if (g->nmask == 0u)
        return LT_WHY(LT_W_BADEXEC, LT_EHOLE, NULL, at, 0u, 0u);
    top = g->mask[g->nmask - 1u];
    if (g->cur == LT_V_NONE) {
        n = konst(g, 0, LT_IT_PRED, at);
    } else {
        a[0] = lt_bval(g->b);
        a[1] = g->cur;
        n = emit(g, LT_IR_BNOT, LT_IT_PRED, a, 2u, 0, at);
    }
    if (n != LT_V_NONE && top != LT_V_NONE) {
        a[0] = lt_bval(g->b);
        a[1] = top;
        a[2] = n;
        n = emit(g, LT_IR_BAND, LT_IT_PRED, a, 3u, 0, at);
    }
    if (n == LT_V_NONE) return LT_EFULL;
    g->cur = n;
    return LT_OK;
}

static lt_res_t track(lt_tlw_t *g, const lt_lstep_t *s, int32_t v, uint32_t at)
{
    int32_t a[3];

    assert(g != NULL && s != NULL);
    assert(g->nmask <= LT_MAX_TMASK);

    if (s->op == (uint8_t)LT_IR_PUSHEXEC) {
        if (g->nmask >= LT_MAX_TMASK)
            return LT_WHY(LT_W_EXECFULL, LT_EFULL, NULL, at, g->nmask,
                          LT_MAX_TMASK);
        g->mask[g->nmask++] = g->cur;
        return LT_OK;
    }
    if (s->op == (uint8_t)LT_IR_POPEXEC) {
        if (g->nmask == 0u)
            return LT_WHY(LT_W_BADEXEC, LT_EHOLE, NULL, at, 0u, 0u);
        g->cur = g->mask[--g->nmask];
        return LT_OK;
    }
    if (s->op == (uint8_t)LT_IR_ELSEEXEC) return flip(g, at);
    if (s->op == (uint8_t)LT_IR_ALLEXEC) {
        g->cur = LT_V_NONE;
        return LT_OK;
    }
    if (s->op != (uint8_t)LT_IR_ANDEXEC) return LT_OK;
    if (v == LT_V_NONE) return LT_EFULL;

    if (g->cur != LT_V_NONE) {
        a[0] = lt_bval(g->b);
        a[1] = g->cur;
        a[2] = v;
        v = emit(g, LT_IR_BAND, LT_IT_PRED, a, 3u, 0, at);
        if (v == LT_V_NONE) return LT_EFULL;
    }
    g->cur = v;
    return LT_OK;
}

static int32_t regfld(int16_t ref)
{
    int32_t id = (int32_t)ref - LT_LA_FLD;

    assert(ref >= LT_LA_TMP2);
    assert(LT_TN_LREG_C < LT_TN_COUNT);

    if (id < (int32_t)LT_TN_LREG_C || id >= (int32_t)LT_TN_COUNT) return -1;
    return id;
}

static lt_res_t nooprnd(const lt_tinst_t *i, int16_t ref, uint32_t at)
{
    int32_t id = regfld(ref);
    int32_t k;

    assert(i != NULL);
    assert(i->mnem != NULL);

    if (id < 0) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    k = fidx(i, lt_ttx_fnm[id]);
    return LT_WHY(LT_W_NOREG, LT_EHOLE, lt_ttx_fnm[id], at,
                  k >= 0 ? i->fv[k] : 0u, 8u);
}

typedef struct {
    int32_t  v[LT_MAX_LSTEP];
    uint8_t  t[LT_MAX_LSTEP];
    uint32_t n;
} sdef_t;

static uint32_t sfind(const sdef_t *d, int32_t v)
{
    assert(d != NULL);
    assert(d->n <= LT_MAX_LSTEP);

    for (uint32_t k = d->n; k > 0u; k--)
        if (d->v[k - 1u] == v) return d->t[k - 1u];
    return (uint32_t)LT_IT_NONE;
}

static void skeep(sdef_t *d, int32_t v, uint32_t t)
{
    assert(d != NULL);
    assert(t < (uint32_t)LT_IT_COUNT);

    if (d->n >= LT_MAX_LSTEP || v == LT_V_NONE) return;
    d->v[d->n] = v;
    d->t[d->n] = (uint8_t)t;
    d->n++;
}

static lt_res_t step(lt_tlw_t *g, const lt_tinst_t *i, const lt_lstep_t *s,
                     lt_itype_t rty, const int32_t *tmp, uint32_t at,
                     sdef_t *sd)
{
    int32_t    a[LT_MAX_LARG];
    int64_t    im = (int64_t)s->mode;
    lt_itype_t ty = s->ty != (uint8_t)LT_IT_NONE ? (lt_itype_t)s->ty : rty;

    assert(g != NULL && i != NULL && s != NULL);
    assert(s->na <= LT_MAX_LARG);

    for (uint32_t j = 0; j < s->na && j < LT_MAX_LARG; j++) {
        a[j] = resolve(g, i, s->a[j], tmp, ty, at);
        if (a[j] == LT_V_NONE) return nooprnd(i, s->a[j], at);
    }
    if ((lt_ir_ops[s->op].flags & LT_IF_STY) != 0u) {
        uint32_t sy = sfind(sd, a[1]);

        if (sy == (uint32_t)LT_IT_NONE)
            return LT_WHY(LT_W_NOTYPE, LT_EHOLE, i->mnem, at, s->op, 0u);
        im = LT_CPACK(im, sy);
    }
    if (lt_bemit(g->b, s->op, ty, a, s->na, im, at) != LT_OK) return LT_EFULL;
    if ((lt_ir_ops[s->op].flags & LT_IF_SINK) == 0u && s->na > 0u)
        skeep(sd, a[0], lt_idty(s->op, (uint32_t)ty));
    return track(g, s, s->na > 0u ? a[0] : LT_V_NONE, at);
}

/* ---- Lowered in C rather than by a rule ---- */

static const char *const clow[] = { "SFPLOAD", "SFPSTORE", "SFPCONFIG" };

static uint32_t cwhich(const char *m)
{
    uint32_t k;

    assert(m != NULL);
    assert(sizeof clow / sizeof clow[0] == 3u);

    for (k = 0; k < sizeof clow / sizeof clow[0]; k++)
        if (strcmp(m, clow[k]) == 0) return k + 1u;
    return 0u;
}

static lt_res_t lanecfg(lt_tlw_t *g, const lt_tinst_t *i, uint32_t at)
{
    assert(g != NULL && i != NULL);
    assert(i->mnem != NULL);

    /* per tt-isa TensixCoprocessor/SFPSWAP.md */
    if (strcmp(i->mnem, "SFPSWAP") != 0) return LT_OK;
    if (!lt_tcgot(&g->cfg, LT_TS_DESTIDX))
        return LT_WHY(LT_W_NOSTATE, LT_EHOLE, lt_ttx_stnm[LT_TS_DESTIDX],
                      at, 0u, 0u);
    if (lt_tcval(&g->cfg, LT_TS_DESTIDX) != 0u)
        return LT_WHY(LT_W_NOREG, LT_EHOLE, lt_ttx_stnm[LT_TS_DESTIDX],
                      at, 1u, 0u);
    return LT_OK;
}

void
lt_tlini(lt_tlw_t *g, lt_blk_t *b, lt_vmap_t *vm, lt_tarch_t arch)
{
    assert(g != NULL && b != NULL);
    assert(vm != NULL);

    memset(g, 0, sizeof *g);
    g->b    = b;
    g->vm   = vm;
    g->arch = arch;
    g->cur  = LT_V_NONE;
    b->wave = 32u;
    lt_tcini(&g->cfg, arch);
}

lt_res_t
lt_tlem(lt_tlw_t *g, const lt_tinst_t *i, uint32_t at)
{
    int32_t    tmp[LT_MAX_LTMP];
    lt_lrule_t r;
    sdef_t     sd;
    uint32_t   use, c;

    assert(g != NULL && i != NULL);
    assert(g->b != NULL && g->vm != NULL);

    sd.n   = 0u;
    tmp[0] = LT_V_NONE;
    tmp[1] = LT_V_NONE;

    if (i->mnem == NULL) return LT_EBAD;
    if (lt_tccfg(&g->cfg, i) != 0) return LT_OK;
    if (strcmp(i->mnem, "SEMWAIT") == 0) return lt_tcwai(&g->cfg, i, at);
    c = cwhich(i->mnem);
    if (c == 3u) return lt_tscfg(i, at);
    if (c != 0u) return lt_tdlo(g, i, at);
    if (lt_tlrul(i, &r) != LT_OK)
        return LT_WA(LT_W_NORULE, LT_EHOLE, i->mnem, at);
    if (r.nstep == 0u)
        return r.why != 0u ? LT_WA(r.why, LT_EHOLE, i->mnem, at) : LT_EBAD;
    if (r.nstep > LT_MAX_LSTEP) return LT_EBAD;
    if (!wellf(i, at)) return LT_EHOLE;
    if (lanecfg(g, i, at) != LT_OK) return LT_EHOLE;

    use = tmpuse(&r);
    if ((use & 1u) != 0u && (tmp[0] = lt_bval(g->b)) == LT_V_NONE) return LT_EFULL;
    if ((use & 2u) != 0u && (tmp[1] = lt_bval(g->b)) == LT_V_NONE) return LT_EFULL;

    for (uint32_t k = 0; k < r.nstep; k++) {
        lt_res_t rc = step(g, i, &lt_ttx_lstep[r.step + k], (lt_itype_t)r.ity,
                           tmp, at, &sd);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}
