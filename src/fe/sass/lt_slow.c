/*
 * lt_slow.c — NVIDIA SASS lowering into Lingua.
 *
 * Registers are 32-bit names in the value map, and a pair is composed on
 * read and split on write. Predication becomes a branch over the
 * instruction rather than a mask, because at width one that is what it
 * means. The constant bank is memory reached through a pointer the launch
 * block carries, which is the shape the kernarg segment already has.
 *
 * A kernel is a call graph, not a code range. Every function it reaches
 * through a relocation gets walked and emitted once, labels are scoped to
 * the function they belong to, a call is a branch and a ret is a comparison
 * chain on the return address the caller wrote. Recursion and calls through
 * a register are refused by name. spec/sass/sm70p.spec has the reasoning
 * and the two decisions in it worth arguing with.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_sass.h"
#include "lt_why.h"
#include <string.h>
#include <stdio.h>
#include <assert.h>

/* ---- Register codes ---- */

#define S_RZ    lt_svsnt[LT_SV_REG]
#define S_RCALL  58u
#define S_RETLO  56u
#define S_RETHI  57u
/* per probe obj/ggml89/ggml-cuda-0023.cubin */
#define S_RABS    2u
/* per probe obj/ggml89/ggml-cuda-0023.cubin */
#define S_RABSW   8u
#define S_SRZ   255u
#define S_URZ   lt_svsnt[LT_SV_UREG]
#define S_PT    lt_svsnt[LT_SV_PRED]
#define S_UPT   lt_svsnt[LT_SV_UPRED]
#define S_ISTEP  16u
#define S_NOBITS 8u
#define S_LMEQ  0x38u
#define S_LMLT  0x39u
#define S_LMGE  0x3cu

/* ---- Values ---- */

static int32_t named(lt_slw_t *s, const char *pfx, uint32_t n)
{
    char nm[LT_MAX_SNAME];
    int  k = snprintf(nm, sizeof nm, "%s%u", pfx, n);

    assert(s != NULL && pfx != NULL);
    assert(k > 0);

    if (k <= 0 || (size_t)k >= sizeof nm) return LT_V_NONE;
    return lt_vget(s->vm, s->b, nm, (uint32_t)k);
}

static int32_t emit(lt_slw_t *s, uint32_t op, lt_itype_t ty, const int32_t *a,
                    uint32_t na, int64_t imm, uint32_t line)
{
    assert(s != NULL);
    assert(na <= LT_MAX_LARG);

    for (uint32_t k = 0; k < na; k++)
        if (a[k] == LT_V_NONE) return LT_V_NONE;
    if (lt_bemit(s->b, op, ty, a, na, imm, line) != LT_OK) return LT_V_NONE;
    return na > 0u ? a[0] : 0;
}

static int32_t konst(lt_slw_t *s, int64_t v, lt_itype_t ty, uint32_t line)
{
    int32_t d = lt_bval(s->b);

    assert(s != NULL);
    assert(ty < LT_IT_COUNT);

    if (d == LT_V_NONE) return LT_V_NONE;
    if (lt_itbits(ty) == 32u) v &= 0xFFFFFFFFll;
    return emit(s, LT_IR_CONST, ty, &d, 1u, v, line);
}

static int32_t un(lt_slw_t *s, uint32_t op, lt_itype_t ty, int32_t x,
                  uint32_t line)
{
    int32_t a[2];

    assert(s != NULL);

    a[0] = lt_bval(s->b); a[1] = x;
    return emit(s, op, ty, a, 2u, 0, line);
}

static int32_t bin(lt_slw_t *s, uint32_t op, lt_itype_t ty, int32_t x,
                   int32_t y, uint32_t line)
{
    int32_t a[3];

    assert(s != NULL);

    a[0] = lt_bval(s->b); a[1] = x; a[2] = y;
    return emit(s, op, ty, a, 3u, 0, line);
}

static int32_t pair(lt_slw_t *s, int32_t lo, int32_t hi, uint32_t line)
{
    int32_t h;

    assert(s != NULL);
    assert(s->b != NULL);

    if (lo == LT_V_NONE || hi == LT_V_NONE) return LT_V_NONE;

    lo = un(s, LT_IR_MOV, LT_IT_U32, lo, line);
    h  = bin(s, LT_IR_BSHL, LT_IT_U64, hi, konst(s, 32, LT_IT_U64, line), line);
    return bin(s, LT_IR_BOR, LT_IT_U64, h, lo, line);
}

static lt_res_t split(lt_slw_t *s, int32_t v, int32_t lo, int32_t hi,
                      uint32_t line)
{
    int32_t a[3];
    int32_t t;

    assert(s != NULL);
    assert(v != LT_V_NONE);

    if (lo == LT_V_NONE || hi == LT_V_NONE) return LT_EHOLE;

    a[0] = lo; a[1] = v;
    if (emit(s, LT_IR_MOV, LT_IT_U32, a, 2u, 0, line) == LT_V_NONE) return LT_EFULL;
    t = bin(s, LT_IR_BSHR, LT_IT_U64, v, konst(s, 32, LT_IT_U64, line), line);
    a[0] = hi; a[1] = t;
    return emit(s, LT_IR_MOV, LT_IT_U32, a, 2u, 0, line) == LT_V_NONE
         ? LT_EFULL : LT_OK;
}

/* ---- Register files ---- */

static int32_t reg(lt_slw_t *s, uint32_t n, lt_itype_t ty, uint32_t line)
{
    assert(s != NULL);
    assert(n < 256u);

    if (n == S_RZ) return konst(s, 0, ty, line);
    if (lt_itbits(ty) == 64u) {
        if (n + 1u >= S_RZ) return LT_V_NONE;
        return pair(s, named(s, "r", n), named(s, "r", n + 1u), line);
    }
    return named(s, "r", n);
}

static int32_t ureg(lt_slw_t *s, uint32_t n, lt_itype_t ty, uint32_t line)
{
    assert(s != NULL);
    assert(n < 64u);

    if (n >= S_URZ) return konst(s, 0, ty, line);
    if (lt_itbits(ty) == 64u)
        return pair(s, named(s, "ur", n), named(s, "ur", n + 1u), line);
    return named(s, "ur", n);
}

static int32_t uprd(lt_slw_t *s, uint32_t n, uint32_t neg, uint32_t line);

static int32_t prd(lt_slw_t *s, uint32_t n, uint32_t neg, uint32_t line)
{
    int32_t v;

    assert(s != NULL);
    assert(n < 8u);

    /* per probe obj/sprobe/ufile.bin */
    if (s->uni != 0u) return uprd(s, n, neg, line);
    v = (n == S_PT) ? konst(s, 1, LT_IT_PRED, line) : named(s, "p", n);
    if (neg == 0u) return v;
    return un(s, LT_IR_BNOT, LT_IT_PRED, v, line);
}

static int32_t uprd(lt_slw_t *s, uint32_t n, uint32_t neg, uint32_t line)
{
    int32_t v;

    assert(s != NULL);
    assert(n < 8u);

    v = (n == S_UPT) ? konst(s, 1, LT_IT_PRED, line) : named(s, "up", n);
    if (neg == 0u) return v;
    return un(s, LT_IR_BNOT, LT_IT_PRED, v, line);
}

/* ---- Constant bank ---- */

static int32_t cbmod(lt_slw_t *s, uint32_t bank, uint32_t off, lt_itype_t ty,
                     uint32_t line);
static lt_res_t do_late(lt_slw_t *s, const lt_sinst_t *i, uint32_t at);
static lt_res_t do_bradv(lt_slw_t *s, const lt_sinst_t *i, uint32_t at);
static int      bradv(const lt_sinst_t *i);
static lt_res_t do_prnt(lt_slw_t *s, uint32_t at);
static int      lateop(const lt_sinst_t *i);

static int hiword(uint32_t off, uint8_t sr)
{
    if (off < 4u) return 0;
    for (uint32_t k = 0; k < lt_sass_cbankn; k++)
        if ((uint32_t)lt_sass_cbank[k].off == off - 4u)
            return lt_sass_cbank[k].sr == sr;
    return 0;
}

static int32_t driver(lt_slw_t *s, uint32_t off, lt_itype_t ty, uint32_t line)
{
    int32_t a[1];

    assert(s != NULL);
    assert(lt_sass_cbankn > 0u);

    for (uint32_t k = 0; k < lt_sass_cbankn; k++) {
        uint8_t sr;
        int     hi;

        if ((uint32_t)lt_sass_cbank[k].off != off) continue;
        sr = lt_sass_cbank[k].sr;
        hi = hiword(off, sr);
        if (sr == LT_SCB_ZERO) return konst(s, 0, ty, line);

        a[0] = lt_bval(s->b);
        a[0] = emit(s, LT_IR_SREG, hi ? LT_IT_U64 : ty, a, 1u, (int64_t)sr,
                    line);
        if (!hi) return a[0];
        return bin(s, LT_IR_BSHR, LT_IT_U64, a[0],
                   konst(s, 32, LT_IT_U64, line), line);
    }
    lt_wput(LT_W_CBRANGE, LT_EHOLE, NULL, line, off, 0u);
    return LT_V_NONE;
}

static int32_t cbnk(lt_slw_t *s, uint32_t bank, uint32_t off, lt_itype_t ty,
                    uint32_t line)
{
    int32_t a[3];

    assert(s != NULL);

    if (s->kd == NULL) {
        lt_wput(LT_W_CBBANK, LT_EHOLE, NULL, line, bank, 0u);
        return LT_V_NONE;
    }
    if (bank != s->kd->cbank) return cbmod(s, bank, off, ty, line);
    if (off < s->kd->cbase) return driver(s, off, ty, line);
    if (off - s->kd->cbase >= s->kd->psize) {
        lt_wput(LT_W_CBRANGE, LT_EHOLE, NULL, line, off, s->kd->cbase);
        return LT_V_NONE;
    }

    a[0] = lt_bval(s->b);
    a[1] = lt_vget(s->vm, s->b, "cb", 2u);
    a[2] = konst(s, (int64_t)(off - s->kd->cbase), LT_IT_U64, line);
    return emit(s, LT_IR_LOAD, ty, a, 3u, 0, line);
}

/* ---- Sources ---- */

static int32_t mods(lt_slw_t *s, const lt_ssrc_t *v, int32_t r, lt_itype_t ty,
                    uint32_t line)
{
    int flt = (lt_itcls(ty) == LT_TC_FLOAT);
    int bit = (lt_itcls(ty) == LT_TC_BITS);

    assert(s != NULL && v != NULL);

    if (v->abs != 0u) {
        if (!flt) return LT_V_NONE;
        r = un(s, LT_IR_FABS, ty, r, line);
    }
    if (v->neg != 0u)
        r = un(s, flt ? LT_IR_FNEG : (bit ? LT_IR_BNOT : LT_IR_INEG), ty, r,
               line);
    return r;
}

static uint32_t xsrc(const lt_sinst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    if ((strcmp(i->mnem, "iadd3") != 0 && strcmp(i->mnem, "uiadd3") != 0)
        || i->form >= 8u) return 3u;
    return (uint32_t)lt_sform[i->form].csrc;
}

static int32_t slotr(lt_slw_t *s, const lt_sinst_t *i, uint32_t k,
                     lt_itype_t ty, uint32_t line)
{
    const lt_ssrc_t *v;
    int32_t r;

    assert(s != NULL && i != NULL);
    assert(k < 3u);

    v = &i->src[k];
    switch (v->kind) {
    case LT_SK_REG:
        if (s->uni == 0u)        r = reg(s, v->reg, ty, line);
        else if (v->reg >= 64u)      return LT_V_NONE;
        else                         r = ureg(s, v->reg, ty, line);
        if (lt_itcls(ty) == LT_TC_SINT) r = un(s, LT_IR_MOV, ty, r, line);
        break;
    case LT_SK_UREG:
        r = ureg(s, v->reg, ty, line);
        if (lt_itcls(ty) == LT_TC_SINT) r = un(s, LT_IR_MOV, ty, r, line);
        break;
    case LT_SK_IMM:
        if (lt_itbits(ty) == 64u && lt_itcls(ty) == LT_TC_FLOAT)
            /* per nak ir.rs:1540 */
            r = konst(s, (int64_t)((uint64_t)v->imm << 32), ty, line);
        else
            r = konst(s, (int64_t)(int32_t)v->imm, ty, line);
        break;
    case LT_SK_CB:
        if (v->cx != 0u) return LT_V_NONE;
        r = cbnk(s, v->cbi, v->cbo, ty, line);
        break;
    case LT_SK_NONE:
    case LT_SK_COUNT:
    default:
        return LT_V_NONE;
    }
    return r;
}

static int32_t slotv(lt_slw_t *s, const lt_sinst_t *i, uint32_t k,
                     lt_itype_t ty, uint32_t line)
{
    const lt_ssrc_t *v = &i->src[k];
    lt_ssrc_t        w;
    int32_t          r = slotr(s, i, k, ty, line);

    assert(s != NULL && i != NULL);
    assert(k < 3u);

    if (r == LT_V_NONE) return LT_V_NONE;
    if (k != xsrc(i)) return mods(s, v, r, ty, line);
    w = *v;
    w.abs = 0u;
    return mods(s, &w, r, ty, line);
}

/* ---- One half of a packed source ---- */

static int32_t phalf(lt_slw_t *s, const lt_sinst_t *i, uint32_t k, int up,
                     lt_itype_t ty, uint32_t line)
{
    const lt_ssrc_t *v = &i->src[k];
    int32_t          r;

    assert(s != NULL && i != NULL);
    assert(k < 3u);

    /* per nak sm70_encode.rs:506 */
    if (v->swz == 1u) return LT_V_NONE;
    if (v->swz == 2u) up = 0;
    if (v->swz == 3u) up = 1;
    r = slotr(s, i, k, LT_IT_B32, line);
    if (r == LT_V_NONE) return LT_V_NONE;
    if (up != 0)
        r = bin(s, LT_IR_BSHR, LT_IT_B32, r, konst(s, 16, LT_IT_U32, line),
                line);
    return mods(s, v, r, ty, line);
}

/* ---- Addresses ---- */

static const uint8_t STRSH[4] = { 0u, 2u, 3u, 4u }; /* per nak ir.rs:6453 */

static int32_t stride(lt_slw_t *s, const lt_sinst_t *i, int32_t v,
                      uint32_t line)
{
    uint32_t k;

    assert(s != NULL && i != NULL);
    assert(LT_SN_STR < LT_SN_COUNT);

    if (i->on[LT_SN_STR] == 0u) return v;
    k = (uint32_t)i->f[LT_SN_STR] & 3u;
    if (k == 0u) return v;
    return bin(s, LT_IR_BSHL, LT_IT_U64, v,
               konst(s, (int64_t)STRSH[k], LT_IT_U64, line), line);
}

static int32_t addr(lt_slw_t *s, const lt_sinst_t *i, int want_off,
                    uint32_t line)
{
    int     e = i->on[LT_SN_E] != 0u && i->f[LT_SN_E] != 0u;
    int32_t v, w;

    assert(s != NULL && i != NULL);

    if (want_off) {
        int64_t o = (int64_t)i->f[LT_SN_OFF];
        uint32_t b = (uint32_t)(i->on[LT_SN_OFF] != 0u ? 24u : 0u);

        if (b != 0u && (o & (1ll << (b - 1u))) != 0) o -= 1ll << b;
        return konst(s, o, LT_IT_U64, line);
    }

    v = reg(s, (uint32_t)i->f[LT_SN_RA], e ? LT_IT_U64 : LT_IT_U32, line);
    if (!e) v = un(s, LT_IR_MOV, LT_IT_U64, v, line);
    v = stride(s, i, v, line);
    if (i->on[LT_SN_UB] != 0u && i->f[LT_SN_UB] == 0u) return v;
    if (i->on[LT_SN_UR] == 0u) return v;
    if (i->f[LT_SN_UR] >= S_URZ) return v;

    /* per probe obj/sprobe/ldsur.bin */
    if (i->on[LT_SN_E] == 0u)
        w = un(s, LT_IR_MOV, LT_IT_U64,
               ureg(s, (uint32_t)i->f[LT_SN_UR], LT_IT_U32, line), line);
    else
        w = ureg(s, (uint32_t)i->f[LT_SN_UR], LT_IT_U64, line);
    if (w == LT_V_NONE) return LT_V_NONE;
    return bin(s, LT_IR_IADD, LT_IT_U64, v, w, line);
}

/* ---- Field modifiers ---- */

static const uint8_t RMAP[4] = {
    LT_RM_RNE, LT_RM_RTN, LT_RM_RTP, LT_RM_RTZ
};

static const char *const FLO[4] = { "u", "s", "u.samt", "s.samt" };

static const char *val(const lt_sinst_t *i, uint32_t f)
{
    assert(i != NULL);
    assert(f < (uint32_t)LT_SN_COUNT);

    return lt_svnm(i->mnem, f, i->f[f]);
}

static const char *cmpm(const lt_sinst_t *i, char k, int x, char *o, uint32_t n)
{
    const char *b = val(i, (uint32_t)LT_SN_CMP);
    int         w;

    assert(i != NULL && o != NULL);

    if (b == NULL) return NULL;
    w = snprintf(o, n, "%c.%s%s", k, b, x ? ".x" : "");
    return (w > 0 && (uint32_t)w < n) ? o : NULL;
}

static int accid(const lt_sinst_t *i)
{
    int      u = (i->on[LT_SN_UACC] != 0u);
    uint32_t a = u ? (uint32_t)LT_SN_UACC : (uint32_t)LT_SN_ACC;
    uint32_t g = u ? (uint32_t)LT_SN_UAN  : (uint32_t)LT_SN_AN;

    assert(i != NULL);

    return i->f[a] == S_PT
        && (i->f[g] != 0u) == (i->f[LT_SN_SETOP] != 0u);
}

static const char *accm(const lt_sinst_t *i, const char *b, char *o, uint32_t n)
{
    int k;

    assert(i != NULL && o != NULL);

    if (b == NULL || accid(i)) return b;
    if (val(i, (uint32_t)LT_SN_SETOP) == NULL) return NULL;
    k = snprintf(o, n, "%s.%s", b, val(i, (uint32_t)LT_SN_SETOP));
    return (k > 0 && (uint32_t)k < n) ? o : NULL;
}

static const char *fsmod(const lt_sinst_t *i, char *o, uint32_t n)
{
    char        b[LT_MAX_SNAME];
    char        c[LT_MAX_SNAME];
    const char *m = accm(i, cmpm(i, 'f', 0, c, sizeof c), b, sizeof b);
    int         k;

    assert(i != NULL && o != NULL);

    if (m == NULL) return NULL;
    k = i->f[LT_SN_FTZ] != 0u ? snprintf(o, n, "%s.ftz", m)
                              : snprintf(o, n, "%s", m);
    return (k > 0 && (uint32_t)k < n) ? o : NULL;
}

static const char *ismod(const lt_sinst_t *i, char *o, uint32_t n)
{
    char        b[LT_MAX_SNAME];
    char        c[LT_MAX_SNAME];
    const char *m = accm(i, cmpm(i, i->f[LT_SN_SGN] != 0u ? 's' : 'u',
                                 i->f[LT_SN_EX] != 0u, c, sizeof c),
                         b, sizeof b);
    int         k;

    assert(i != NULL && o != NULL);

    if (m == NULL) return NULL;
    k = snprintf(o, n, "%s", m);
    return (k > 0 && (uint32_t)k < n) ? o : NULL;
}

static const char *dsmod(const lt_sinst_t *i, char *o, uint32_t n)
{
    char        b[LT_MAX_SNAME];
    char        c[LT_MAX_SNAME];
    const char *m = accm(i, cmpm(i, 'f', 0, c, sizeof c), b, sizeof b);
    int         k;

    assert(i != NULL && o != NULL);

    if (m == NULL) return NULL;
    k = snprintf(o, n, "%s.%s", m, i->form == 1u ? "r" : "k");
    return (k > 0 && (uint32_t)k < n) ? o : NULL;
}

static int rnded(const char *mn)
{
    static const char *const R[5] = { "fmul", "ffma", "dadd", "dmul", "dfma" };

    assert(mn != NULL);

    for (uint32_t k = 0; k < 5u; k++)
        if (strcmp(R[k], mn) == 0) return 1;
    return 0;
}

static const char *famod(const lt_sinst_t *i, char *o, uint32_t n)
{
    int k;

    assert(i != NULL && o != NULL);

    if (i->f[LT_SN_RND] >= 4u) return NULL;
    k = snprintf(o, n, "%s%s%s%s%s", i->form == 1u ? "r" : "k",
                 i->f[LT_SN_FTZ] != 0u ? ".ftz" : "",
                 i->f[LT_SN_RND] == 0u ? "" : ".",
                 i->f[LT_SN_RND] == 0u ? "" : val(i, (uint32_t)LT_SN_RND),
                 i->f[LT_SN_SAT] != 0u ? ".sat" : "");
    return (k > 0 && (uint32_t)k < n) ? o : NULL;
}

static const char *rsmod(const lt_sinst_t *i, char *o, uint32_t n)
{
    uint32_t r = (uint32_t)i->f[LT_SN_RND];
    int      z = i->on[LT_SN_FTZ] != 0u && i->f[LT_SN_FTZ] != 0u;
    int      t = i->on[LT_SN_SAT] != 0u && i->f[LT_SN_SAT] != 0u;
    int      k;

    assert(i != NULL && o != NULL);
    assert(r < 4u);

    if (!z && !t) return (r == 0u) ? NULL : val(i, (uint32_t)LT_SN_RND);
    k = snprintf(o, n, "%s%s%s%s%s", z ? "ftz" : "",
                 (z && r != 0u) ? "." : "",
                 (r == 0u) ? "" : val(i, (uint32_t)LT_SN_RND),
                 (t && (z || r != 0u)) ? "." : "", t ? "sat" : "");
    return (k > 0 && (uint32_t)k < n) ? o : NULL;
}

static int cidle(const lt_sinst_t *i, uint32_t p, uint32_t g)
{
    assert(i != NULL);
    assert(p < (uint32_t)LT_SN_COUNT && g < (uint32_t)LT_SN_COUNT);

    return i->f[p] == S_PT && i->f[g] != 0u;
}

static const char *a3out(const lt_sinst_t *i)
{
    int n0, n1;

    assert(i != NULL);

    if (i->src[2].kind != LT_SK_REG || i->src[2].reg != S_RZ) return NULL;
    if (i->src[2].neg != 0u) return NULL;

    n0 = (i->src[0].neg != 0u);
    n1 = (i->src[1].neg != 0u);
    if (n0 && n1) return NULL;
    if (n0) return "cout.n0";
    if (n1) return "cout.n1";
    return "cout";
}

static const char *a3mod(const lt_sinst_t *i)
{
    uint32_t c = xsrc(i);
    int      c0, c1;

    assert(i != NULL);

    c0 = !cidle(i, (uint32_t)LT_SN_X0, (uint32_t)LT_SN_XN0);
    c1 = !cidle(i, (uint32_t)LT_SN_X1, (uint32_t)LT_SN_XN1);
    if (i->f[LT_SN_POV1] != S_PT) return NULL;

    if (c < 3u && i->src[c].abs != 0u) {
        if (i->f[LT_SN_POV0] != S_PT) return NULL;
        if (c0 && c1) return NULL;
        if (c1) return "x.c1";
        return c0 ? "x.c0" : "x";
    }
    if (c0 || c1) return NULL;
    return i->f[LT_SN_POV0] == S_PT ? "add" : a3out(i);
}

static const char *imdmod(const lt_sinst_t *i)
{
    int n;

    assert(i != NULL);
    assert(i->on[LT_SN_X] != 0u);

    /* per probe obj/sprobe/negb.bin */
    n = i->f[LT_SN_CNEG] != 0u && i->form < 8u && lt_sform[i->form].csrc == 2u;
    if (i->f[LT_SN_X] == 0u) return n ? "neg" : NULL;
    if (cidle(i, (uint32_t)LT_SN_X1, (uint32_t)LT_SN_XN1))
        return n ? "x.neg" : "x";
    return n ? "x.c.neg" : "x.c";
}

static const char *leamod(const lt_sinst_t *i)
{
    assert(i != NULL);
    assert(i->on[LT_SN_X] != 0u);

    if (i->f[LT_SN_X] == 0u) return NULL;
    return cidle(i, (uint32_t)LT_SN_X1, (uint32_t)LT_SN_XN1) ? "x" : "x.c";
}

static const char *rdmod(const lt_sinst_t *i, char *o, uint32_t n)
{
    uint32_t    k = (uint32_t)i->f[LT_SN_ROP];
    const char *b = val(i, (uint32_t)LT_SN_ROP);
    int         s = (i->f[LT_SN_SGN] != 0u);
    int         w;

    assert(i != NULL && o != NULL);
    assert(n != 0u);

    if (b == NULL) return NULL;
    if (k < 3u)  return s ? NULL : b;
    w = snprintf(o, n, "%s.%c", b, s ? 's' : 'u');
    return (w > 0 && (uint32_t)w < n) ? o : NULL;
}

static const char *hamod(const lt_sinst_t *i)
{
    const lt_ssrc_t *v = &i->src[0];

    assert(i != NULL);
    assert(i->mnem != NULL);

    /* per probe obj/sprobe/hadd3.bin */
    if (i->form == 2u || i->form == 3u || i->form == 7u) {
        if (i->f[LT_SN_F32] == 0u || v->kind != LT_SK_REG || v->reg != S_RZ
            || v->neg == 0u)
            return "far";
        return "cvt2";
    }
    if (i->f[LT_SN_F32] == 0u) return NULL;
    if (v->kind != LT_SK_REG || v->reg != S_RZ || v->neg == 0u) return "f32";
    return "cvt";
}

static const char *const MNMX[4] = { "min", "max", "min.ftz", "max.ftz" };

static const char *const IMNMX[4] = { "u.min", "u.max", "s.min", "s.max" };

static const char *bramod(const lt_sinst_t *i)
{
    int any;

    assert(i != NULL);
    assert(i->mnem != NULL);

    any = i->f[LT_SN_PS] == S_PT && i->f[LT_SN_PN] == 0u;
    /* per probe obj/sprobe/brau.bin */
    if (i->f[LT_SN_BS] == 0u) return any ? "any" : "cond";
    if (!any || i->f[LT_SN_PRED] != S_PT || i->f[LT_SN_PNOT] != 0u)
        return "guard";
    return (i->f[LT_SN_BU] != 0u) ? "whole" : "split";
}

static const char *smod(const lt_sinst_t *i, char *o, uint32_t n)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    if (strcmp(i->mnem, "bra") == 0) return bramod(i);
    if (strcmp(i->mnem, "isetp") == 0 || strcmp(i->mnem, "uisetp") == 0)
        return ismod(i, o, n);
    if (strcmp(i->mnem, "fadd") == 0) return famod(i, o, n);
    if (strcmp(i->mnem, "hadd2") == 0) return hamod(i);
    if (rnded(i->mnem)) {
        if (i->f[LT_SN_RND] >= 4u) return NULL;
        return rsmod(i, o, n);
    }
    if (strcmp(i->mnem, "iadd3") == 0 || strcmp(i->mnem, "uiadd3") == 0)
        return a3mod(i);
    if (strcmp(i->mnem, "imad") == 0)   return imdmod(i);
    if (strcmp(i->mnem, "lea") == 0)    return leamod(i);
    if (strcmp(i->mnem, "fsetp") == 0) return fsmod(i, o, n);
    if (strcmp(i->mnem, "dsetp") == 0) return dsmod(i, o, n);
    if (strcmp(i->mnem, "flo") == 0 || strcmp(i->mnem, "uflo") == 0)
        return FLO[(i->f[LT_SN_SGN] != 0u ? 1u : 0u)
                 + (i->f[LT_SN_RSA] != 0u ? 2u : 0u)];
    if (strcmp(i->mnem, "redux") == 0) return rdmod(i, o, n);
    if (strcmp(i->mnem, "membar") == 0)
        return val(i, (uint32_t)LT_SN_SCP);
    if (strcmp(i->mnem, "b2r") == 0)
        return i->f[LT_SN_DST] == S_RZ ? "dead" : NULL;
    if (strcmp(i->mnem, "mufu") == 0)  return val(i, (uint32_t)LT_SN_MOP);
    if (strcmp(i->mnem, "fmnmx") == 0)
        return i->f[LT_SN_PS] != S_PT ? NULL
             : MNMX[(i->f[LT_SN_PN] != 0u ? 1u : 0u)
                  + (i->f[LT_SN_FTZ] != 0u ? 2u : 0u)];
    if (strcmp(i->mnem, "imnmx") == 0)
        return i->f[LT_SN_PS] != S_PT ? NULL
             : IMNMX[(i->f[LT_SN_PN] != 0u ? 1u : 0u)
                   + (i->f[LT_SN_SGN] != 0u ? 2u : 0u)];
    if (i->on[LT_SN_AOP] != 0u) return val(i, (uint32_t)LT_SN_AOP);
    if (i->on[LT_SN_TY] != 0u)  return val(i, (uint32_t)LT_SN_TY);
    return NULL;
}

/* ---- Rule lookup ---- */

static int wtest(const lt_sinst_t *i, const lt_lrule_t *r)
{
    assert(i != NULL && r != NULL);
    assert(r->wfld < (uint8_t)LT_SN_COUNT);

    if (r->wop == LT_LW_NONE) return 1;
    if (i->on[r->wfld] == 0u) return 0;
    return lt_lwtst(r->wop, i->f[r->wfld], r->wval);
}

static const lt_lrule_t *rulof(const lt_sinst_t *i, const char *m)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    for (uint32_t k = 0; k < lt_sass_lrulen; k++) {
        const lt_lrule_t *r = &lt_sass_lrule[k];

        if (strcmp(r->base, i->mnem) != 0) continue;
        if ((r->mod == NULL) != (m == NULL)) continue;
        if (m != NULL && strcmp(r->mod, m) != 0) continue;
        if (wtest(i, r)) return r;
    }
    return NULL;
}

lt_res_t
lt_slrul(const lt_sinst_t *i, lt_lrule_t *out)
{
    const lt_lrule_t *r;
    const char       *m;
    char              mb[LT_MAX_SNAME];

    assert(i != NULL && out != NULL);
    assert(lt_sass_lrulen > 0u);

    memset(out, 0, sizeof *out);
    if (i->mnem == NULL) return LT_EBAD;
    m = smod(i, mb, (uint32_t)sizeof mb);
    r = rulof(i, m);
    if (r == NULL)
        return LT_WHY(LT_W_NORULE, LT_EHOLE, i->mnem, 0u, i->form,
                      m != NULL ? 1u : 0u);
    *out = *r;
    return LT_OK;
}

/* ---- Operand bands ---- */

static uint32_t fidof(int16_t ref)
{
    assert(ref >= LT_LA_FLD);
    assert(!LT_LA_ISNFLD(ref) && !LT_LA_ISSFLD(ref));

    if (LT_LA_ISHFLD(ref)) return (uint32_t)(ref - LT_LA_HFLD);
    return (uint32_t)(ref - LT_LA_FLD);
}

static uint32_t rbias(int16_t ref)
{
    assert(ref >= LT_LA_FLD);
    assert(!LT_LA_ISSFLD(ref));

    return LT_LA_ISHFLD(ref) ? 2u : 0u;
}

static int banded(int16_t ref)
{
    if (LT_LA_ISLSLT(ref) || LT_LA_ISHSLT(ref)) return 0;
    return ref >= LT_LA_FLD && !LT_LA_ISNFLD(ref) && !LT_LA_ISSFLD(ref);
}

/* ---- Well formed ---- */

static const uint8_t FREE[28] = {
    LT_SN_DELAY, LT_SN_YLD, LT_SN_WRB, LT_SN_RDB, LT_SN_WTM, LT_SN_REUSE,
    LT_SN_PRED, LT_SN_PNOT, LT_SN_EV, LT_SN_ORD, LT_SN_SCO, LT_SN_SGN,
    LT_SN_CMP, LT_SN_MOP, LT_SN_AOP, LT_SN_TY, LT_SN_DST, LT_SN_RA,
    LT_SN_RB, LT_SN_UR, LT_SN_E, LT_SN_UE, LT_SN_OFF, LT_SN_EX,
    LT_SN_LCMP, LT_SN_LN, LT_SN_BAR, LT_SN_B76
};

static const uint8_t DF_F[20] = {
    LT_SN_ACC, LT_SN_X0, LT_SN_X1, LT_SN_XN0, LT_SN_XN1, LT_SN_POV,
    LT_SN_POV0, LT_SN_POV1, LT_SN_PD, LT_SN_PD1, LT_SN_PS, LT_SN_ATY,
    LT_SN_DSZ, LT_SN_SSZ, LT_SN_PDIV, LT_SN_QUAD,
    LT_SN_UPD, LT_SN_UPD1, LT_SN_UPS, LT_SN_UACC
};

static const uint8_t DF_V[20] = {
    7u, 7u, 7u, 1u, 1u, 7u, 7u, 7u, 7u, 7u, 7u, 0u, 2u, 2u, 4u, 15u,
    7u, 7u, 7u, 7u
};

static const struct { const char *mn; uint8_t f; uint8_t v; } DFM[2] = {
    { "f2i",  LT_SN_RND, 3u },
    { "f2i",  LT_SN_NTZ, 1u }
};

static const struct { const char *mn; uint8_t f[12]; uint8_t n; } XTRA[72] = {
    { "imadhi", { LT_SN_PD, LT_SN_X, LT_SN_X1, LT_SN_XN1 }, 4u },
    { "p2r", { LT_SN_DSEL }, 1u },
    { "f2fp", { LT_SN_RND, LT_SN_BF16, LT_SN_MERGE, LT_SN_H1, LT_SN_S8,
                LT_SN_D8, LT_SN_K8 }, 7u },
    { "redux", { LT_SN_ROP }, 1u },
    { "ldgsts", { LT_SN_GOFF, LT_SN_SOFF, LT_SN_CA, LT_SN_UB }, 4u },
    { "shfl", { LT_SN_RC, LT_SN_IC, LT_SN_IL, LT_SN_SMOD, LT_SN_PD }, 5u },
    { "hmma", { LT_SN_RC, LT_SN_MSZL, LT_SN_DTY, LT_SN_MSZH, LT_SN_STY }, 5u },
    { "imma", { LT_SN_RC, LT_SN_COL, LT_SN_MSZL, LT_SN_SGNA, LT_SN_SGNB,
                LT_SN_SAT, LT_SN_A4, LT_SN_B4, LT_SN_MSZH }, 9u },
    { "ldsm", { LT_SN_MCNT, LT_SN_MT, LT_SN_UB }, 3u },
    { "movm", { LT_SN_MT }, 1u },
    { "bar", { LT_SN_AL, LT_SN_PS, LT_SN_PN, LT_SN_BMOD, LT_SN_BROP }, 5u },
    { "barred", { LT_SN_PD }, 1u },
    { "r2ur", { LT_SN_PD, LT_SN_UDST }, 2u },
    { "satom", { LT_SN_UB, LT_SN_STR, LT_SN_AOP }, 3u },
    { "satomc", { LT_SN_STR, LT_SN_RC, LT_SN_UB }, 3u },
    { "match", { LT_SN_PD, LT_SN_W64, LT_SN_ANY }, 3u },
    { "uiadd3", { LT_SN_UB, LT_SN_XN0, LT_SN_XN1 }, 3u },
    { "ulea", { LT_SN_UB, LT_SN_X, LT_SN_X1, LT_SN_XN1, LT_SN_SH,
               LT_SN_HI, LT_SN_POV, LT_SN_INEG, LT_SN_SX, LT_SN_UDST }, 10u },
    { "uisetp", { LT_SN_UB, LT_SN_SETOP, LT_SN_UAN }, 3u },
    { "usel", { LT_SN_UB, LT_SN_UPN }, 2u },
    { "ulop3", { LT_SN_UB, LT_SN_LUT, LT_SN_PAND, LT_SN_UPD, LT_SN_UPS,
                 LT_SN_UPN, LT_SN_UDST }, 7u },
    { "uprmt", { LT_SN_UB, LT_SN_UDST }, 2u },
    { "ldc", { LT_SN_CBO, LT_SN_CBI }, 2u },
    { "ushf", { LT_SN_UB, LT_SN_RIGHT, LT_SN_WRAP, LT_SN_HI, LT_SN_UDST }, 5u },
    { "idp4", { LT_SN_SGNA, LT_SN_SGNB }, 2u },
    { "usgxt", { LT_SN_UB }, 1u },
    { "ubmsk", { LT_SN_UB }, 1u },
    { "ubrev", { LT_SN_UB }, 1u },
    { "membar", { LT_SN_SCP }, 1u },
    { "fdivchk", { LT_SN_PD }, 1u },
    { "break", { LT_SN_PS  }, 1u },
    { "uflo",  { LT_SN_RSA   }, 1u },
    { "uimad64", { LT_SN_PD, LT_SN_UDST, LT_SN_X, LT_SN_X1, LT_SN_XN1 }, 5u },
    { "vote",  { LT_SN_PN, LT_SN_VOP, LT_SN_PD, LT_SN_PS }, 4u },
    { "voteu", { LT_SN_PN, LT_SN_VOP, LT_SN_PD, LT_SN_PS, LT_SN_UDST }, 5u },
    { "exit",  { LT_SN_PS, LT_SN_PN }, 2u },
    { "fset",  { LT_SN_FTZ, LT_SN_PS, LT_SN_PN }, 3u },
    { "r2p",   { LT_SN_PRED }, 0u },
    { "b2r",   { LT_SN_CLR  }, 1u },
    { "hadd2", { LT_SN_F32 }, 1u },
    { "fadd",  { LT_SN_FTZ, LT_SN_RND, LT_SN_SAT }, 3u },
    { "fmul",  { LT_SN_FTZ, LT_SN_RND, LT_SN_SAT, LT_SN_PDIV }, 4u },
    { "ffma",  { LT_SN_FTZ, LT_SN_RND, LT_SN_SAT }, 3u },
    { "dadd",  { LT_SN_RND   }, 1u },
    { "dmul",  { LT_SN_RND   }, 1u },
    { "dfma",  { LT_SN_RND   }, 1u },
    { "i2f",   { LT_SN_RND, LT_SN_DSZ, LT_SN_SSZ, LT_SN_SUB }, 4u },
    { "i2fc",  { LT_SN_RND, LT_SN_DSZ, LT_SN_SSZ }, 3u },
    { "iadd3", { LT_SN_XN0, LT_SN_XN1 }, 2u },
    { "flo",   { LT_SN_RSA   }, 1u },
    { "dsetp", { LT_SN_SETOP, LT_SN_AN }, 2u },
    { "f2f",   { LT_SN_DSZ, LT_SN_SSZ, LT_SN_RND }, 3u },
    { "f2i",   { LT_SN_FTZ, LT_SN_RND, LT_SN_DSZ, LT_SN_SSZ, LT_SN_NTZ }, 5u },
    { "imad64", { LT_SN_PD, LT_SN_X, LT_SN_X1, LT_SN_XN1, LT_SN_CNEG }, 5u },
    { "imad",  { LT_SN_X, LT_SN_X1, LT_SN_XN1, LT_SN_CNEG }, 4u },
    { "lea",   { LT_SN_X, LT_SN_X1, LT_SN_XN1, LT_SN_SH, LT_SN_HI,
               LT_SN_POV, LT_SN_INEG, LT_SN_SX }, 8u },
    { "frnd",  { LT_SN_RND, LT_SN_DSZ, LT_SN_SSZ, LT_SN_FTZ }, 4u },
    { "isetp", { LT_SN_SETOP, LT_SN_AN }, 2u },
    { "fsetp", { LT_SN_SETOP, LT_SN_AN, LT_SN_FTZ }, 3u },
    { "uldc",  { LT_SN_CBO, LT_SN_CBI, LT_SN_UDST }, 3u },
    { "s2r",   { LT_SN_IDX   }, 1u },
    { "us2r",  { LT_SN_IDX, LT_SN_UDST }, 2u },
    { "cs2r",  { LT_SN_IDX, LT_SN_W64 }, 2u },
    { "lop3",  { LT_SN_LUT, LT_SN_PD, LT_SN_PAND, LT_SN_PS,
                 LT_SN_PN }, 5u },
    { "shf",   { LT_SN_RIGHT, LT_SN_WRAP, LT_SN_HI }, 3u },
    { "fmnmx", { LT_SN_PN, LT_SN_FTZ }, 2u },
    { "imnmx", { LT_SN_PN }, 1u },
    { "bra",   { LT_SN_PN, LT_SN_BU, LT_SN_BS }, 3u },
    { "sel",   { LT_SN_PN    }, 1u },
    { "fsel",  { LT_SN_PN    }, 1u },
    { "plop3", { LT_SN_PD, LT_SN_PD1, LT_SN_PS, LT_SN_PN, LT_SN_PS1,
                 LT_SN_PN1, LT_SN_PS2, LT_SN_PN2, LT_SN_LUTL, LT_SN_LUTH,
                 LT_SN_LUT1, LT_SN_PU }, 12u },
    { "cctl", { LT_SN_WOFF, LT_SN_COP }, 2u }
};

static int listed(const uint8_t *t, uint32_t n, uint32_t f)
{
    assert(t != NULL);

    for (uint32_t k = 0; k < n; k++)
        if ((uint32_t)t[k] == f) return 1;
    return 0;
}

static uint64_t deflt(const lt_sinst_t *i, uint32_t f)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    for (uint32_t k = 0; k < sizeof DFM / sizeof DFM[0]; k++)
        if ((uint32_t)DFM[k].f == f && strcmp(DFM[k].mn, i->mnem) == 0)
            return DFM[k].v;
    for (uint32_t k = 0; k < sizeof DF_F / sizeof DF_F[0]; k++)
        if ((uint32_t)DF_F[k] == f) return DF_V[k];
    return 0u;
}

static int usedby(const lt_lrule_t *r, uint32_t f)
{
    if (r == NULL) return 0;
    assert(r->nstep <= LT_MAX_LSTEP);

    for (uint32_t k = 0; k < r->nstep; k++) {
        const lt_lstep_t *p = &lt_sass_lstep[r->step + k];

        for (uint32_t j = 0; j < p->na; j++)
            if (banded(p->a[j]) && fidof(p->a[j]) == f) return 1;
    }
    return 0;
}

static int based(const lt_lrule_t *r)
{
    if (r == NULL) return 0;
    assert(r->nstep <= LT_MAX_LSTEP);
    assert(lt_sass_lrulen > 0u);

    for (uint32_t k = 0; k < r->nstep; k++) {
        const lt_lstep_t *p = &lt_sass_lstep[r->step + k];

        for (uint32_t j = 0; j < p->na; j++)
            if (p->a[j] == LT_LA_BASE) return 1;
    }
    return 0;
}

static int extraf(const char *mn, uint32_t f)
{
    assert(mn != NULL);

    for (uint32_t k = 0; k < sizeof XTRA / sizeof XTRA[0]; k++)
        if (strcmp(XTRA[k].mn, mn) == 0)
            return listed(XTRA[k].f, XTRA[k].n, f);
    return 0;
}

static int wellf(const lt_sinst_t *i, const lt_lrule_t *r, uint32_t at)
{
    uint64_t want;

    assert(i != NULL);
    assert(i->mnem != NULL);

    for (uint32_t f = 0; f < (uint32_t)LT_SN_COUNT; f++) {
        if (i->on[f] == 0u) continue;
        if (listed(FREE, (uint32_t)(sizeof FREE / sizeof FREE[0]), f)) continue;
        if (usedby(r, f) || extraf(i->mnem, f)) continue;
        if (f == (uint32_t)LT_SN_UB && based(r)) continue;
        if (f == (uint32_t)LT_SN_STR && based(r)) continue;
        want = deflt(i, f);
        if (i->f[f] != want) {
            lt_wput(LT_W_NOMOD, LT_EHOLE, lt_sfnm[f], at,
                    (uint32_t)i->f[f], (uint32_t)want);
            return 0;
        }
    }
    return 1;
}

static int wellsw(const lt_sinst_t *i, uint32_t at)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    for (uint32_t k = 0; k < 3u; k++) {
        if (i->src[k].swz != 1u) continue;
        lt_wput(LT_W_NOSOURCE, LT_EHOLE, i->mnem, at, 1u, 0u);
        return 0;
    }
    return 1;
}

/* ---- Destinations ---- */

static int32_t dreg(lt_slw_t *s, const lt_sinst_t *i, uint32_t fid,
                    uint32_t bias)
{
    uint32_t n = (uint32_t)i->f[fid] + bias;

    assert(s != NULL && i != NULL);
    assert(bias <= 2u);

    if (fid == (uint32_t)LT_SN_DST)
        return n >= S_RZ ? lt_bval(s->b) : named(s, "r", n);
    if (fid == (uint32_t)LT_SN_UDST)
        return n >= S_URZ ? lt_bval(s->b) : named(s, "ur", n);
    if (fid == (uint32_t)LT_SN_UPD || fid == (uint32_t)LT_SN_UPD1)
        return n == S_UPT ? lt_bval(s->b) : named(s, "up", n);
    if (n == S_PT) return lt_bval(s->b);
    return named(s, s->uni != 0u ? "up" : "p", n);
}

static lt_res_t wback(lt_slw_t *s, const lt_sinst_t *i, uint32_t fid,
                      uint32_t bias, int32_t v, lt_itype_t ty, uint32_t line)
{
    uint32_t n = (uint32_t)i->f[fid] + bias;
    int32_t  a[2];

    assert(s != NULL && i != NULL);
    assert(bias <= 2u);

    if (v == LT_V_NONE) return LT_EFULL;
    if (fid == (uint32_t)LT_SN_DST) {
        if (n >= S_RZ) return LT_OK;
        if (lt_itbits(ty) == 64u) {
            if (n + 1u >= S_RZ) return LT_EBAD;
            return split(s, v, named(s, "r", n), named(s, "r", n + 1u), line);
        }
    } else if (fid == (uint32_t)LT_SN_UDST) {
        if (n >= S_URZ) return LT_OK;
        if (lt_itbits(ty) == 64u) {
            if (n + 1u >= S_URZ) return LT_EBAD;
            return split(s, v, named(s, "ur", n), named(s, "ur", n + 1u), line);
        }
    } else if (n == S_PT) {
        return LT_OK;
    }

    a[0] = dreg(s, i, fid, bias); a[1] = v;
    return emit(s, LT_IR_MOV, LT_IT_U32, a, 2u, 0, line) == LT_V_NONE
         ? LT_EFULL : LT_OK;
}

/* ---- s2r ---- */

static int unisr(uint32_t sr)
{
    switch ((lt_isreg_t)sr) {
    case LT_SR_GID_X: case LT_SR_GID_Y: case LT_SR_GID_Z:
    case LT_SR_GSZ_X: case LT_SR_GSZ_Y: case LT_SR_GSZ_Z:
    case LT_SR_LSZ_X: case LT_SR_LSZ_Y: case LT_SR_LSZ_Z:
        return 1;
    case LT_SR_LID_X: case LT_SR_LID_Y: case LT_SR_LID_Z:
    case LT_SR_LANE: case LT_SR_LMEM: case LT_SR_STACK:
    case LT_SR_ACC: case LT_SR_SMEM: case LT_SR_GMEM: case LT_SR_COUNT:
    default:
        return 0;
    }
}

static int32_t lmask(lt_slw_t *s, uint32_t x, uint32_t at)
{
    int32_t v = lt_bval(s->b), eq, lt;

    assert(s != NULL);
    assert(x >= S_LMEQ && x <= S_LMGE);

    if (emit(s, LT_IR_SREG, LT_IT_U32, &v, 1u, (int64_t)LT_SR_LANE, at)
        == LT_V_NONE) return LT_V_NONE;
    /* per probe obj/sprobe/lmask.bin */
    eq = bin(s, LT_IR_BSHL, LT_IT_U32, konst(s, 1, LT_IT_U32, at), v, at);
    if (x == S_LMEQ) return eq;
    lt = bin(s, LT_IR_ISUB, LT_IT_U32, eq, konst(s, 1, LT_IT_U32, at), at);
    if (x == S_LMLT) return lt;
    if (x == S_LMGE) return un(s, LT_IR_BNOT, LT_IT_U32, lt, at);
    v = bin(s, LT_IR_BOR, LT_IT_U32, eq, lt, at);
    return (x == S_LMLT + 1u) ? v : un(s, LT_IR_BNOT, LT_IT_U32, v, at);
}

static lt_res_t do_s2r(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t x = (uint32_t)i->f[LT_SN_IDX];
    uint32_t d = i->on[LT_SN_UDST] != 0u ? (uint32_t)LT_SN_UDST
                                         : (uint32_t)LT_SN_DST;
    int32_t  a[1];

    assert(s != NULL && i != NULL);
    assert(lt_sass_sregn > 0u);

    if (d == (uint32_t)LT_SN_UDST) {
        for (uint32_t k = 0; k < lt_sass_sregn; k++) {
            if ((uint32_t)lt_sass_sreg[k].idx != x) continue;
            if (!unisr((uint32_t)lt_sass_sreg[k].sr))
                return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_IDX], at, x, 0u);
            a[0] = dreg(s, i, d, 0u);
            return emit(s, LT_IR_SREG, LT_IT_U32, a, 1u,
                        (int64_t)lt_sass_sreg[k].sr, at) == LT_V_NONE
                 ? LT_EFULL : LT_OK;
        }
        if (x >= S_LMEQ && x <= S_LMGE)
            return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_IDX], at, x, 0u);
        return LT_WHY(LT_W_NOSREG, LT_EHOLE, i->mnem, at, x, 0u);
    }

    if (i->on[LT_SN_W64] != 0u && x == S_SRZ) {
        lt_itype_t t = i->f[LT_SN_W64] != 0u ? LT_IT_U64 : LT_IT_U32;

        return wback(s, i, LT_SN_DST, 0u, konst(s, 0, t, at), t, at);
    }
    if (i->f[LT_SN_W64] != 0u)
        return LT_WHY(LT_W_NOMOD, LT_EHOLE, lt_sfnm[LT_SN_W64], at, 1u, 0u);

    if (x >= S_LMEQ && x <= S_LMGE) {
        int32_t v = lmask(s, x, at);

        if (v == LT_V_NONE) return LT_EFULL;
        return wback(s, i, LT_SN_DST, 0u, v, LT_IT_U32, at);
    }

    for (uint32_t k = 0; k < lt_sass_sregn; k++) {
        if ((uint32_t)lt_sass_sreg[k].idx != x) continue;
        a[0] = dreg(s, i, LT_SN_DST, 0u);
        return emit(s, LT_IR_SREG, LT_IT_U32, a, 1u,
                    (int64_t)lt_sass_sreg[k].sr, at) == LT_V_NONE
             ? LT_EFULL : LT_OK;
    }
    return LT_WHY(LT_W_NOSREG, LT_EHOLE, i->mnem, at, x, 0u);
}

/* ---- p2r ---- */

static lt_res_t do_p2r(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t m, b;
    int32_t  v;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (i->src[1].kind != LT_SK_IMM)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    m = (uint32_t)i->src[1].imm & 0xFFu;
    b = 8u * ((uint32_t)i->f[LT_SN_DSEL] & 3u); /* per probe obj/sprobe/p2rb.bin */

    v = slotv(s, i, 0u, LT_IT_U32, at);
    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    v = bin(s, LT_IR_BAND, LT_IT_U32, v,
            konst(s, (int64_t)(uint32_t)~(m << b), LT_IT_U32, at), at);

    for (uint32_t k = 0; k < S_PT; k++) {
        int32_t a[4];

        if ((m & (1u << k)) == 0u) continue;
        a[0] = lt_bval(s->b);
        a[1] = konst(s, (int64_t)1 << (k + b), LT_IT_U32, at);
        a[2] = konst(s, 0, LT_IT_U32, at);
        a[3] = prd(s, k, 0u, at);
        if (emit(s, LT_IR_SEL, LT_IT_U32, a, 4u, 0, at) == LT_V_NONE)
            return LT_EFULL;
        v = bin(s, LT_IR_BOR, LT_IT_U32, v, a[0], at);
    }
    if (v == LT_V_NONE) return LT_EFULL;
    return wback(s, i, LT_SN_DST, 0u, v, LT_IT_U32, at);
}

/* ---- imad wide ---- */

static int hascin(const lt_sinst_t *i)
{
    assert(i != NULL);
    assert(S_PT == 7u);

    return i->f[LT_SN_X] != 0u
        && !cidle(i, (uint32_t)LT_SN_X1, (uint32_t)LT_SN_XN1);
}

static int32_t csel(lt_slw_t *s, const lt_sinst_t *i, lt_itype_t w, uint32_t at)
{
    int32_t a[4];

    assert(s != NULL && i != NULL);
    assert(lt_itbits(w) == 32u || lt_itbits(w) == 64u);

    a[0] = lt_bval(s->b);
    a[1] = konst(s, 1, w, at);
    a[2] = konst(s, 0, w, at);
    a[3] = prd(s, (uint32_t)i->f[LT_SN_X1], (uint32_t)i->f[LT_SN_XN1], at);
    return emit(s, LT_IR_SEL, w, a, 4u, 0, at);
}

static lt_res_t do_wide(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int        sg = (i->f[LT_SN_SGN] != 0u);
    int        xe = (i->f[LT_SN_X] != 0u);
    lt_itype_t t  = sg ? LT_IT_I32 : LT_IT_U32;
    lt_itype_t w  = sg ? LT_IT_I64 : LT_IT_U64;
    uint32_t   d  = i->on[LT_SN_UDST] != 0u ? (uint32_t)LT_SN_UDST
                                            : (uint32_t)LT_SN_DST;
    int32_t    x, y, c, p;

    assert(s != NULL && i != NULL);

    x = slotv(s, i, 0u, t, at);
    y = slotv(s, i, 1u, t, at);
    c = slotv(s, i, 2u, w, at);
    if (x == LT_V_NONE || y == LT_V_NONE || c == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    /* per probe pythia/asm/lt_imadx.sass */
    if (i->f[LT_SN_CNEG] != 0u)
        c = un(s, xe ? LT_IR_BNOT : LT_IR_INEG, xe ? LT_IT_B64 : w, c, at);

    p = pair(s, bin(s, LT_IR_IMUL, t, x, y, at),
                bin(s, LT_IR_IMULH, t, x, y, at), at);
    p = bin(s, LT_IR_IADD, w, p, c, at);
    if (hascin(i)) p = bin(s, LT_IR_IADD, w, p, csel(s, i, w, at), at);
    if (p == LT_V_NONE) return LT_EHOLE;

    if ((uint32_t)i->f[LT_SN_PD] != S_PT) {
        int32_t co;

        if (sg || hascin(i))
            return LT_WHY(LT_W_NOMOD, LT_EHOLE, lt_sfnm[LT_SN_PD], at,
                          (uint32_t)i->f[LT_SN_PD], S_PT);
        {   int32_t a[3];

            a[0] = lt_bval(s->b); a[1] = p; a[2] = c;
            co = emit(s, LT_IR_CMP, w, a, 3u, LT_CM_LT, at);
        }
        if (co == LT_V_NONE) return LT_EHOLE;
        if (wback(s, i, LT_SN_PD, 0u, co, LT_IT_PRED, at) != LT_OK) return LT_EHOLE;
    }
    return wback(s, i, d, 0u, p, w, at);
}

static int32_t ultw(lt_slw_t *s, int32_t x, int32_t y, uint32_t at)
{
    int32_t a[3];

    assert(s != NULL);
    assert(x != LT_V_NONE && y != LT_V_NONE);

    a[0] = lt_bval(s->b); a[1] = x; a[2] = y;
    return emit(s, LT_IR_CMP, LT_IT_U64, a, 3u, LT_CM_LT, at);
}

static lt_res_t do_mhi(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int        sg = (i->f[LT_SN_SGN] != 0u);
    int        po = ((uint32_t)i->f[LT_SN_PD] != S_PT);
    lt_itype_t t  = sg ? LT_IT_I32 : LT_IT_U32;
    int32_t    x, y, c, p, q, co;

    assert(s != NULL && i != NULL);
    assert(i->on[LT_SN_UDST] == 0u);

    x = slotv(s, i, 0u, t, at);
    y = slotv(s, i, 1u, t, at);
    c = slotv(s, i, 2u, LT_IT_U64, at);
    if (x == LT_V_NONE || y == LT_V_NONE || c == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    p = pair(s, bin(s, LT_IR_IMUL, t, x, y, at),
                bin(s, LT_IR_IMULH, t, x, y, at), at);
    p = bin(s, LT_IR_IADD, LT_IT_U64, p, c, at);
    if (p == LT_V_NONE) return LT_EHOLE;

    /* per probe obj/sprobe/mhic.bin */
    co = po ? ultw(s, p, c, at) : LT_V_NONE;
    if (hascin(i)) {
        q = csel(s, i, LT_IT_U64, at);
        p = bin(s, LT_IR_IADD, LT_IT_U64, p, q, at);
        if (q == LT_V_NONE || p == LT_V_NONE) return LT_EHOLE;
        if (po) co = bin(s, LT_IR_BOR, LT_IT_PRED, co, ultw(s, p, q, at), at);
    }
    if (po && (co == LT_V_NONE
               || wback(s, i, LT_SN_PD, 0u, co, LT_IT_PRED, at) != LT_OK))
        return LT_EHOLE;
    p = bin(s, LT_IR_BSHR, LT_IT_U64, p, konst(s, 32, LT_IT_U64, at), at);
    if (p == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, LT_SN_DST, 0u, p, LT_IT_U32, at);
}

/* ---- prmt ---- */

static int32_t spr(lt_slw_t *s, int32_t v, uint32_t at)
{
    int32_t t;

    assert(s != NULL);
    assert(s->b != NULL);

    t = bin(s, LT_IR_BSHR, LT_IT_U32, v, konst(s, 7, LT_IT_U32, at), at);
    t = bin(s, LT_IR_BAND, LT_IT_U32, t, konst(s, 0x01010101, LT_IT_U32, at),
            at);
    return bin(s, LT_IR_IMUL, LT_IT_U32, t, konst(s, 0xFF, LT_IT_U32, at), at);
}

static int32_t prm1(lt_slw_t *s, int32_t a, int32_t b, uint32_t sel,
                    uint32_t at)
{
    int32_t x[4];

    assert(s != NULL);
    assert(s->b != NULL);

    x[0] = lt_bval(s->b);
    x[1] = a;
    x[2] = b;
    x[3] = konst(s, (int64_t)sel, LT_IT_U32, at);
    return emit(s, LT_IR_BPERM, LT_IT_B32, x, 4u, 0, at);
}

static int32_t prmv(lt_slw_t *s, int32_t a, int32_t b, int32_t sel,
                    uint32_t at)
{
    int32_t x[4];

    assert(s != NULL);
    assert(s->b != NULL);

    x[0] = lt_bval(s->b);
    x[1] = a;
    x[2] = b;
    x[3] = sel;
    return emit(s, LT_IR_BPERM, LT_IT_B32, x, 4u, 0, at);
}

static int32_t prnib(lt_slw_t *s, int32_t c, uint32_t at)
{
    int32_t x;

    assert(s != NULL);
    assert(s->b != NULL);

    x = bin(s, LT_IR_BAND, LT_IT_U32, c, konst(s, 0xFFFF, LT_IT_U32, at), at);
    x = bin(s, LT_IR_BOR, LT_IT_U32, x,
            bin(s, LT_IR_BSHL, LT_IT_U32, x, konst(s, 8, LT_IT_U32, at), at),
            at);
    x = bin(s, LT_IR_BAND, LT_IT_U32, x, konst(s, 0x00FF00FF, LT_IT_U32, at),
            at);
    x = bin(s, LT_IR_BOR, LT_IT_U32, x,
            bin(s, LT_IR_BSHL, LT_IT_U32, x, konst(s, 4, LT_IT_U32, at), at),
            at);
    return bin(s, LT_IR_BAND, LT_IT_U32, x,
               konst(s, 0x0F0F0F0F, LT_IT_U32, at), at);
}

static int32_t prmix(lt_slw_t *s, int32_t x, int32_t m, uint32_t at)
{
    int32_t z = konst(s, 0x0C0C0C0C, LT_IT_U32, at);
    int32_t n;

    assert(s != NULL);
    assert(s->b != NULL);

    n = bin(s, LT_IR_BXOR, LT_IT_U32, m,
            konst(s, (int64_t)0xFFFFFFFFu, LT_IT_U32, at), at);
    return bin(s, LT_IR_BOR, LT_IT_U32,
               bin(s, LT_IR_BAND, LT_IT_U32, x, n, at),
               bin(s, LT_IR_BAND, LT_IT_U32, z, m, at), at);
}

static lt_res_t prmtr(lt_slw_t *s, const lt_sinst_t *i, uint32_t d,
                      uint32_t at)
{
    int32_t a, b, c, x, m, n, r, t;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    a = slotv(s, i, 0u, LT_IT_U32, at);
    c = slotv(s, i, 1u, LT_IT_U32, at);
    b = slotv(s, i, 2u, LT_IT_U32, at);
    if (a == LT_V_NONE || b == LT_V_NONE || c == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    /* per ptx-isa-full 9.7.9.7 */
    x = prnib(s, c, at);
    m = bin(s, LT_IR_BSHL, LT_IT_U32, x, konst(s, 4, LT_IT_U32, at), at);
    m = spr(s, m, at);
    n = bin(s, LT_IR_BXOR, LT_IT_U32, m,
            konst(s, (int64_t)0xFFFFFFFFu, LT_IT_U32, at), at);
    r = prmv(s, a, b, prmix(s, x, m, at), at);
    x = bin(s, LT_IR_BAND, LT_IT_U32, x, konst(s, 0x07070707, LT_IT_U32, at),
            at);
    t = prmv(s, spr(s, a, at), spr(s, b, at), prmix(s, x, n, at), at);
    r = bin(s, LT_IR_BOR, LT_IT_B32, r, t, at);
    if (r == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, d, 0u, r, LT_IT_U32, at);
}

static lt_res_t do_prmt(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t d = i->on[LT_SN_UDST] != 0u ? (uint32_t)LT_SN_UDST
                                         : (uint32_t)LT_SN_DST;
    uint32_t c, raw = 0u, sgn = 0u, nr = 0u, ns = 0u;
    int32_t  a, b, r;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (i->src[1].kind != LT_SK_IMM) return prmtr(s, i, d, at);

    /* per ptx-isa-full 9.7.9.7 */
    c = i->src[1].imm;
    for (uint32_t k = 0; k < 4u; k++) {
        uint32_t n = (c >> (4u * k)) & 0xFu;

        raw |= ((n & 8u) != 0u ? 12u : n) << (8u * k);
        sgn |= ((n & 8u) != 0u ? (n & 7u) : 12u) << (8u * k);
        if ((n & 8u) != 0u) ns++; else nr++;
    }

    a = slotv(s, i, 0u, LT_IT_U32, at);
    b = slotv(s, i, 2u, LT_IT_U32, at);
    if (a == LT_V_NONE || b == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    r = (nr != 0u) ? prm1(s, a, b, raw, at) : LT_V_NONE;
    if (ns != 0u) {
        int32_t t = prm1(s, spr(s, a, at), spr(s, b, at), sgn, at);

        r = (nr != 0u) ? bin(s, LT_IR_BOR, LT_IT_B32, r, t, at) : t;
    }
    if (r == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, d, 0u, r, LT_IT_U32, at);
}

/* ---- shfl ---- */

static int32_t lanid(lt_slw_t *s, uint32_t at)
{
    int32_t v = lt_bval(s->b);

    assert(s != NULL);

    return emit(s, LT_IR_SREG, LT_IT_U32, &v, 1u, (int64_t)LT_SR_LANE, at);
}

static int32_t sel4(lt_slw_t *s, int32_t t, int32_t f, int32_t p, uint32_t at)
{
    int32_t a[4];

    assert(s != NULL);

    a[0] = lt_bval(s->b); a[1] = t; a[2] = f; a[3] = p;
    return emit(s, LT_IR_SEL, LT_IT_U32, a, 4u, 0, at);
}

/* per ptx-isa-full 9.7.9.6 */
static int32_t shflj(lt_slw_t *s, uint32_t md, int32_t ln, int32_t b,
                     int32_t seg, int32_t nseg, int32_t mx, int32_t *pv,
                     uint32_t at)
{
    int32_t j, a[3];

    assert(s != NULL && pv != NULL);

    if (md == 1u) {
        j = bin(s, LT_IR_ISUB, LT_IT_I32, ln, b, at);
        a[0] = lt_bval(s->b); a[1] = j; a[2] = mx;
        *pv = emit(s, LT_IR_CMP, LT_IT_I32, a, 3u, (int64_t)LT_CM_GE, at);
        return j;
    }
    if (md == 2u) j = bin(s, LT_IR_IADD, LT_IT_U32, ln, b, at);
    else if (md == 3u) j = bin(s, LT_IR_BXOR, LT_IT_U32, ln, b, at);
    else j = bin(s, LT_IR_BOR, LT_IT_U32,
                 bin(s, LT_IR_BAND, LT_IT_U32, ln, seg, at),
                 bin(s, LT_IR_BAND, LT_IT_U32, b, nseg, at), at);
    a[0] = lt_bval(s->b); a[1] = j; a[2] = mx;
    *pv = emit(s, LT_IR_CMP, LT_IT_U32, a, 3u, (int64_t)LT_CM_LE, at);
    return j;
}

static lt_res_t do_shfl(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t md = (uint32_t)i->f[LT_SN_SMOD];
    int32_t  a, b, c, ln, seg, nseg, mx, j, pv, d, x[3];
    int32_t  f1f;

    assert(s != NULL && i != NULL);
    assert(md < 4u);

    f1f = konst(s, 0x1f, LT_IT_U32, at);
    a  = reg(s, (uint32_t)i->f[LT_SN_RA], LT_IT_B32, at);
    b  = i->on[LT_SN_RB] != 0u ? reg(s, (uint32_t)i->f[LT_SN_RB], LT_IT_U32, at)
                               : konst(s, (int64_t)i->f[LT_SN_IL], LT_IT_U32, at);
    b  = bin(s, LT_IR_BAND, LT_IT_U32, b, f1f, at);
    c  = i->on[LT_SN_RC] != 0u ? reg(s, (uint32_t)i->f[LT_SN_RC], LT_IT_U32, at)
                               : konst(s, (int64_t)i->f[LT_SN_IC], LT_IT_U32, at);
    ln = lanid(s, at);
    if (a == LT_V_NONE || b == LT_V_NONE || c == LT_V_NONE || ln == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    seg  = bin(s, LT_IR_BAND, LT_IT_U32,
               bin(s, LT_IR_BSHR, LT_IT_U32, c, konst(s, 8, LT_IT_U32, at), at),
               f1f, at);
    nseg = bin(s, LT_IR_BXOR, LT_IT_U32, seg, f1f, at);
    mx   = bin(s, LT_IR_BOR, LT_IT_U32,
               bin(s, LT_IR_BAND, LT_IT_U32, ln, seg, at),
               bin(s, LT_IR_BAND, LT_IT_U32,
                   bin(s, LT_IR_BAND, LT_IT_U32, c, f1f, at), nseg, at), at);

    j = shflj(s, md, ln, b, seg, nseg, mx, &pv, at);
    j = sel4(s, j, konst(s, (int64_t)s->b->wave, LT_IT_U32, at), pv, at);
    d = lt_bval(s->b);
    x[0] = d; x[1] = a; x[2] = j;
    if (emit(s, LT_IR_SHFLOWN, LT_IT_B32, x, 3u, 0, at) == LT_V_NONE)
        return LT_EFULL;
    if (wback(s, i, (uint32_t)LT_SN_DST, 0u, d, LT_IT_B32, at) != LT_OK)
        return LT_EFULL;
    if ((uint32_t)i->f[LT_SN_PD] != S_PT)
        return wback(s, i, (uint32_t)LT_SN_PD, 0u, pv, LT_IT_PRED, at);
    return LT_OK;
}

/* ---- hmma, imma: a warp matrix multiply-accumulate ---- */

/* one run of nr consecutive values, each a source register moved in, so the
   reference host reads the lane's fragment off consecutive value slots */
static int32_t mvrun(lt_slw_t *s, uint32_t base, uint32_t nr, uint32_t at)
{
    int32_t v[8], w[2];

    assert(s != NULL);

    if (nr == 0u || nr > 8u || base + nr > (uint32_t)S_RZ) return LT_V_NONE;
    for (uint32_t k = 0; k < nr; k++)
        if ((v[k] = lt_bval(s->b)) == LT_V_NONE) return LT_V_NONE;
    for (uint32_t k = 0; k < nr; k++) {
        w[0] = v[k];
        w[1] = named(s, "r", base + k);
        if (emit(s, LT_IR_MOV, LT_IT_B32, w, 2u, 0, at) == LT_V_NONE)
            return LT_V_NONE;
    }
    return v[0];
}

static lt_res_t do_frag(lt_slw_t *s, const lt_sinst_t *i, uint32_t shp,
                        uint32_t at)
{
    const lt_frag_t *x  = &lt_ir_frag[shp];
    uint32_t ra = (uint32_t)i->f[LT_SN_RA];
    uint32_t rb = (uint32_t)i->f[LT_SN_RB];
    uint32_t rc = (uint32_t)i->f[LT_SN_RC];
    uint32_t rd = (uint32_t)i->f[LT_SN_DST];
    uint32_t nar = (uint32_t)x->na * lt_itbits(x->ta) / 32u;
    uint32_t nbr = (uint32_t)x->nb * lt_itbits(x->tb) / 32u;
    uint32_t ndr = (uint32_t)x->nd * lt_itbits(x->tc) / (uint32_t)x->cw;
    int32_t  arun, brun, a[4];

    assert(s != NULL && i != NULL);
    assert(shp < lt_ir_fragn);

    arun = mvrun(s, ra, nar, at);
    brun = mvrun(s, rb, nbr, at);
    if (arun == LT_V_NONE || brun == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    for (uint32_t e = 0; e < ndr; e++) {
        a[0] = (rd + e >= (uint32_t)S_RZ) ? lt_bval(s->b) : named(s, "r", rd + e);
        a[1] = arun;
        a[2] = brun;
        a[3] = (rc >= (uint32_t)S_RZ) ? konst(s, 0, (lt_itype_t)x->tc, at)
                                      : named(s, "r", rc + e);
        if (emit(s, LT_IR_FRAG, (lt_itype_t)x->tc, a, 4u,
                 LT_MMPACK(shp, e), at) == LT_V_NONE)
            return LT_EFULL;
    }
    return LT_OK;
}

static lt_res_t do_hmma(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    assert(s != NULL && i != NULL);

    /* per ptx-isa-full 9.7.14.5.7 */
    if (i->f[LT_SN_STY] == 2u && i->f[LT_SN_MSZL] == 0u
        && i->f[LT_SN_MSZH] == 0u && i->f[LT_SN_DTY] == 1u)
        return do_frag(s, i, (uint32_t)LT_FG_NV_T1688F, at);
    if (i->f[LT_SN_STY] > 1u || i->f[LT_SN_MSZL] != 1u || i->f[LT_SN_MSZH] != 0u)
        return LT_WA(LT_W_MATFRAG, LT_EHOLE, i->mnem, at);
    /* per ptx-isa-full 9.7.14.5.8 */
    if (i->f[LT_SN_STY] == 1u)
        return do_frag(s, i, i->f[LT_SN_DTY] == 0u ? (uint32_t)LT_FG_NV_H16816BH
                                                   : (uint32_t)LT_FG_NV_H16816BF, at);
    if (i->f[LT_SN_DTY] == 0u)
        return do_frag(s, i, (uint32_t)LT_FG_NV_H16816H, at);
    return do_frag(s, i, (uint32_t)LT_FG_NV_H16816F, at);
}

static lt_res_t do_imma(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    assert(s != NULL && i != NULL);

    if (i->f[LT_SN_A4] != 0u || i->f[LT_SN_B4] != 0u)
        return LT_WA(LT_W_MATTYPE, LT_EHOLE, i->mnem, at);
    if (i->f[LT_SN_SGNA] != 1u || i->f[LT_SN_SGNB] != 1u
        || i->f[LT_SN_COL] != 1u || i->f[LT_SN_SAT] != 0u
        || i->f[LT_SN_MSZH] != 2u)
        return LT_WA(LT_W_MATFRAG, LT_EHOLE, i->mnem, at);
    /* per probe spec/sass/corpus.spec */
    if (i->f[LT_SN_MSZL] == 0u)
        return do_frag(s, i, (uint32_t)LT_FG_NV_I16816S, at);
    if (i->f[LT_SN_MSZL] == 1u)
        return do_frag(s, i, (uint32_t)LT_FG_NV_I16832S, at);
    return LT_WA(LT_W_MATFRAG, LT_EHOLE, i->mnem, at);
}

/* ---- ldsm: ldmatrix scattered into fragment order ---- */

static int32_t shuf(lt_slw_t *s, int32_t v, int32_t ln, uint32_t at)
{
    int32_t a[3];

    a[0] = lt_bval(s->b); a[1] = v; a[2] = ln;
    return emit(s, LT_IR_SHUFFLE, LT_IT_U32, a, 3u, 0, at);
}

static int32_t sld(lt_slw_t *s, lt_itype_t ty, int32_t base, int32_t off,
                   uint32_t at)
{
    int32_t a[3];

    a[0] = lt_bval(s->b); a[1] = base; a[2] = off;
    return emit(s, LT_IR_SLOAD, ty, a, 3u, 0, at);
}

static lt_res_t do_ldsm(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t mcnt = (uint32_t)i->f[LT_SN_MCNT];
    uint32_t mt   = (uint32_t)i->f[LT_SN_MT];
    uint32_t rd   = (uint32_t)i->f[LT_SN_DST];
    int64_t  io   = (int64_t)i->f[LT_SN_OFF];
    int32_t  addr, ln, g, t3, off, row;
    uint32_t nm;

    assert(s != NULL && i != NULL);

    if (i->f[LT_SN_UB] != 0u || mt > 1u || mcnt > 2u)
        return LT_WA(LT_W_MATFRAG, LT_EHOLE, i->mnem, at);
    nm   = 1u << mcnt;
    addr = reg(s, (uint32_t)i->f[LT_SN_RA], LT_IT_U32, at);
    ln   = lanid(s, at);
    if (addr == LT_V_NONE || ln == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    g  = bin(s, LT_IR_BSHR, LT_IT_U32, ln, konst(s, 2, LT_IT_U32, at), at);
    t3 = bin(s, LT_IR_BAND, LT_IT_U32, ln, konst(s, 3, LT_IT_U32, at), at);
    /* the column offset is the same for every matrix in the load */
    off = (mt == 0u)
        ? bin(s, LT_IR_IADD, LT_IT_U32, bin(s, LT_IR_BSHL, LT_IT_U32, t3,
              konst(s, 2, LT_IT_U32, at), at), konst(s, io, LT_IT_U32, at), at)
        : bin(s, LT_IR_IADD, LT_IT_U32, bin(s, LT_IR_BSHL, LT_IT_U32, g,
              konst(s, 1, LT_IT_U32, at), at), konst(s, io, LT_IT_U32, at), at);
    row = (mt == 0u) ? g : bin(s, LT_IR_BSHL, LT_IT_U32, t3,
                             konst(s, 1, LT_IT_U32, at), at);

    for (uint32_t mi = 0; mi < nm; mi++) {
        int32_t v, w[2];
        int32_t p0 = bin(s, LT_IR_IADD, LT_IT_U32, row,
                         konst(s, (int64_t)mi * 8, LT_IT_U32, at), at);

        if (mt == 0u) {
            v = sld(s, LT_IT_B32, shuf(s, addr, p0, at), off, at);
        } else {
            int32_t p1 = bin(s, LT_IR_IADD, LT_IT_U32, p0,
                             konst(s, 1, LT_IT_U32, at), at);
            int32_t h0 = sld(s, LT_IT_U16, shuf(s, addr, p0, at), off, at);
            int32_t h1 = sld(s, LT_IT_U16, shuf(s, addr, p1, at), off, at);
            v = bin(s, LT_IR_BOR, LT_IT_U32,
                    bin(s, LT_IR_BSHL, LT_IT_U32, h1,
                        konst(s, 16, LT_IT_U32, at), at), h0, at);
        }
        if (v == LT_V_NONE) return LT_EFULL;
        if (rd + mi >= (uint32_t)S_RZ) continue;
        w[0] = named(s, "r", rd + mi);
        w[1] = v;
        if (emit(s, LT_IR_MOV, LT_IT_U32, w, 2u, 0, at) == LT_V_NONE)
            return LT_EFULL;
    }
    return LT_OK;
}

/* ---- movm: movmatrix.m8n8.trans.b16, a warp transpose ---- */

static lt_res_t do_movm(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int32_t ra, ln, t3, th, l0, l1, sh, v0, v1, e0, e1, r;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (i->f[LT_SN_MT] != 0u)
        return LT_WA(LT_W_MATFRAG, LT_EHOLE, i->mnem, at);

    ra = reg(s, (uint32_t)i->f[LT_SN_RA], LT_IT_B32, at);
    ln = lanid(s, at);
    if (ra == LT_V_NONE || ln == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    /* per ptx-isa-full 9.7.14.5 */
    t3 = bin(s, LT_IR_BAND, LT_IT_U32, ln, konst(s, 3, LT_IT_U32, at), at);
    th = bin(s, LT_IR_BSHR, LT_IT_U32, ln, konst(s, 3, LT_IT_U32, at), at);
    l0 = bin(s, LT_IR_IADD, LT_IT_U32,
             bin(s, LT_IR_BSHL, LT_IT_U32, t3, konst(s, 3, LT_IT_U32, at), at),
             th, at);
    l1 = bin(s, LT_IR_IADD, LT_IT_U32, l0, konst(s, 4, LT_IT_U32, at), at);
    sh = bin(s, LT_IR_BSHL, LT_IT_U32,
             bin(s, LT_IR_BAND, LT_IT_U32,
                 bin(s, LT_IR_BSHR, LT_IT_U32, ln, konst(s, 2, LT_IT_U32, at), at),
                 konst(s, 1, LT_IT_U32, at), at),
             konst(s, 4, LT_IT_U32, at), at);
    v0 = shuf(s, ra, l0, at);
    v1 = shuf(s, ra, l1, at);
    e0 = bin(s, LT_IR_BAND, LT_IT_U32, bin(s, LT_IR_BSHR, LT_IT_U32, v0, sh, at),
             konst(s, 0xffff, LT_IT_U32, at), at);
    e1 = bin(s, LT_IR_BAND, LT_IT_U32, bin(s, LT_IR_BSHR, LT_IT_U32, v1, sh, at),
             konst(s, 0xffff, LT_IT_U32, at), at);
    r  = bin(s, LT_IR_BOR, LT_IT_U32,
             bin(s, LT_IR_BSHL, LT_IT_U32, e1, konst(s, 16, LT_IT_U32, at), at),
             e0, at);
    if (r == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, LT_SN_DST, 0u, r, LT_IT_U32, at);
}

/* ---- ldgsts: cp.async as a synchronous global-to-shared copy ---- */

static int32_t gld(lt_slw_t *s, lt_itype_t ty, int32_t base, int32_t off,
                   uint32_t at)
{
    int32_t a[3];

    a[0] = lt_bval(s->b); a[1] = base; a[2] = off;
    return emit(s, LT_IR_LOAD, ty, a, 3u, LT_MPACK(LT_MO_WEAK, LT_MS_LANE), at);
}

static lt_res_t sst(lt_slw_t *s, lt_itype_t ty, int32_t base, int32_t off,
                    int32_t v, uint32_t at)
{
    int32_t a[3];

    a[0] = base; a[1] = off; a[2] = v;
    return emit(s, LT_IR_SSTORE, ty, a, 3u,
                LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP), at) == LT_V_NONE
         ? LT_EFULL : LT_OK;
}

static int32_t gbase(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int32_t g = reg(s, (uint32_t)i->f[LT_SN_RA], LT_IT_U64, at);

    if (i->on[LT_SN_UB] != 0u && i->f[LT_SN_UB] == 0u) return g;
    if (i->on[LT_SN_UR] == 0u || i->f[LT_SN_UR] >= S_URZ) return g;
    return bin(s, LT_IR_IADD, LT_IT_U64, g,
               ureg(s, (uint32_t)i->f[LT_SN_UR], LT_IT_U64, at), at);
}

static lt_res_t do_ldsts(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t   ty = (uint32_t)i->f[LT_SN_TY];
    int64_t    go = (int64_t)i->f[LT_SN_GOFF];
    int64_t    so = (int64_t)i->f[LT_SN_SOFF];
    lt_itype_t vt = (ty == 4u) ? LT_IT_B32 : LT_IT_B64;
    int32_t    gb, sb, v;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (ty < 4u || ty > 6u)
        return LT_WHY(LT_W_NOSOURCE, LT_EHOLE, i->mnem, at, ty, 0u);
    if ((go & (1ll << 11)) != 0) go -= 1ll << 12;
    if ((so & (1ll << 19)) != 0) so -= 1ll << 20;

    gb = gbase(s, i, at);
    sb = un(s, LT_IR_MOV, LT_IT_U64,
            reg(s, (uint32_t)i->f[LT_SN_RB], LT_IT_U32, at), at);
    if (gb == LT_V_NONE || sb == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    v = gld(s, vt, gb, konst(s, go, LT_IT_U64, at), at);
    if (sst(s, vt, sb, konst(s, so, LT_IT_U64, at), v, at) != LT_OK)
        return LT_EFULL;
    if (ty != 6u) return LT_OK;

    v = gld(s, vt, gb, konst(s, go + 8, LT_IT_U64, at), at);
    return sst(s, vt, sb, konst(s, so + 8, LT_IT_U64, at), v, at);
}

/* ---- lea ---- */

static int32_t lhi(lt_slw_t *s, const lt_sinst_t *i, int32_t x, uint32_t sh,
                   uint32_t at)
{
    int32_t c, lo, up;

    assert(s != NULL && i != NULL);
    assert(sh < 32u);

    if (i->f[LT_SN_SX] != 0u) /* per probe obj/sprobe/leasx.bin */
        return bin(s, LT_IR_BSHR, LT_IT_I32, x,
                   konst(s, sh == 0u ? 31 : (int64_t)(32u - sh), LT_IT_U32, at),
                   at);
    c = slotv(s, i, 2u, LT_IT_U32, at);
    if (c == LT_V_NONE) return LT_V_NONE;
    if (sh == 0u) return c;

    lo = bin(s, LT_IR_BSHR, LT_IT_U32, x,
             konst(s, (int64_t)(32u - sh), LT_IT_U32, at), at);
    up = bin(s, LT_IR_BSHL, LT_IT_U32, c, konst(s, (int64_t)sh, LT_IT_U32, at),
             at);
    return bin(s, LT_IR_BOR, LT_IT_U32, lo, up, at);
}

static int leac(const lt_sinst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    if (strcmp(i->mnem, "lea") != 0 && strcmp(i->mnem, "ulea") != 0) return 0;
    return i->f[LT_SN_HI] != 0u || (uint32_t)i->f[LT_SN_POV] != S_PT
        || i->f[LT_SN_INEG] != 0u || i->f[LT_SN_X] != 0u
        || i->f[LT_SN_SX] != 0u
        || i->src[1].neg != 0u || i->src[2].neg != 0u;
}

static lt_res_t lcar(lt_slw_t *s, const lt_sinst_t *i, int32_t r, int32_t t,
                     int32_t y, uint32_t at)
{
    int     ng = (i->f[LT_SN_INEG] != 0u), nb = (i->src[1].neg != 0u);
    int32_t a[3], co;

    assert(s != NULL && i != NULL);
    assert(r != LT_V_NONE);

    /* per probe obj/sprobe/negb.bin */
    a[0] = lt_bval(s->b);
    a[1] = ng ? y : (nb ? t : r);
    a[2] = ng ? t : y;
    co = emit(s, LT_IR_CMP, LT_IT_U32, a, 3u, ng || nb ? LT_CM_GE : LT_CM_LT, at);
    if (co == LT_V_NONE) return LT_EFULL;
    return wback(s, i, LT_SN_POV, 0u, co, LT_IT_PRED, at);
}

static int leaok(const lt_sinst_t *i, uint32_t at)
{
    int ng = (i->f[LT_SN_INEG] != 0u), nb = (i->src[1].neg != 0u);
    int hi = (i->f[LT_SN_HI] != 0u), po = ((uint32_t)i->f[LT_SN_POV] != S_PT);

    assert(i != NULL);
    assert(i->f[LT_SN_SH] < 32u);

    if ((ng && nb) || i->src[2].neg != 0u || (i->f[LT_SN_SX] != 0u && !hi)) {
        lt_wput(LT_W_NOMOD, LT_EHOLE, i->mnem, at, (uint32_t)ng, (uint32_t)nb);
        return 0;
    }
    if (po && (i->f[LT_SN_X] != 0u || (hi && (ng || nb)))) {
        lt_wput(LT_W_NOMOD, LT_EHOLE, lt_sfnm[LT_SN_POV], at,
                (uint32_t)i->f[LT_SN_POV], S_PT);
        return 0;
    }
    return 1;
}

static lt_res_t do_lea(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t   sh = (uint32_t)i->f[LT_SN_SH];
    uint32_t   d  = i->on[LT_SN_UDST] != 0u ? (uint32_t)LT_SN_UDST
                                            : (uint32_t)LT_SN_DST;
    int        xe = (i->f[LT_SN_X] != 0u);
    uint32_t   nt = xe ? LT_IR_BNOT : LT_IR_INEG;
    lt_itype_t nw = xe ? LT_IT_B32 : LT_IT_U32;
    lt_sinst_t j  = *i;
    int32_t    x, y, t, r;

    assert(s != NULL && i != NULL);
    assert(sh < 32u);

    if (!leaok(i, at)) return LT_EHOLE;
    j.src[1].neg = 0u;
    x = slotv(s, i, 0u, LT_IT_U32, at);
    y = slotv(s, &j, 1u, LT_IT_U32, at);
    if (x == LT_V_NONE || y == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    /* per nak ir.rs:4239 */
    t = (i->f[LT_SN_HI] != 0u)
        ? lhi(s, i, x, sh, at)
        : bin(s, LT_IR_BSHL, LT_IT_U32, x, konst(s, (int64_t)sh, LT_IT_U32, at),
              at);
    r = bin(s, LT_IR_IADD, LT_IT_U32,
            i->f[LT_SN_INEG] != 0u ? un(s, nt, nw, t, at) : t,
            i->src[1].neg != 0u ? un(s, nt, nw, y, at) : y, at);
    if (hascin(i))
        r = bin(s, LT_IR_IADD, LT_IT_U32, r, csel(s, i, LT_IT_U32, at), at);
    if (r == LT_V_NONE) return LT_EHOLE;

    if ((uint32_t)i->f[LT_SN_POV] != S_PT && lcar(s, i, r, t, y, at) != LT_OK)
        return LT_EHOLE;
    return wback(s, i, d, 0u, r, LT_IT_U32, at);
}

/* ---- lop3 ---- */

static const uint8_t L1_L[15] = {
    0xF0u, 0xCCu, 0xAAu, 0x0Fu, 0x33u, 0x55u, 0xC0u, 0xA0u,
    0x88u, 0xFCu, 0xFAu, 0xEEu, 0x3Cu, 0x5Au, 0x66u
};

static const uint8_t L1_O[15] = {
    LT_IR_MOV,  LT_IR_MOV,  LT_IR_MOV,  LT_IR_BNOT, LT_IR_BNOT,
    LT_IR_BNOT, LT_IR_BAND, LT_IR_BAND, LT_IR_BAND, LT_IR_BOR,
    LT_IR_BOR,  LT_IR_BOR,  LT_IR_BXOR, LT_IR_BXOR, LT_IR_BXOR
};

static const uint8_t L1_X[15] = { 0u, 1u, 2u, 0u, 1u, 2u, 0u, 0u,
                                  1u, 0u, 0u, 1u, 0u, 0u, 1u };
static const uint8_t L1_Y[15] = { 0u, 0u, 0u, 0u, 0u, 0u, 1u, 2u,
                                  2u, 1u, 2u, 2u, 1u, 2u, 2u };

static int32_t lop1(lt_slw_t *s, uint32_t lut, const int32_t *v, lt_itype_t ty,
                    uint32_t at)
{
    assert(s != NULL && v != NULL);

    for (uint32_t k = 0; k < 15u; k++) {
        if ((uint32_t)L1_L[k] != lut) continue;
        if (L1_O[k] == (uint8_t)LT_IR_MOV || L1_O[k] == (uint8_t)LT_IR_BNOT)
            return un(s, L1_O[k], ty, v[L1_X[k]], at);
        return bin(s, L1_O[k], ty, v[L1_X[k]], v[L1_Y[k]], at);
    }
    return LT_V_NONE;
}

static int32_t lopn(lt_slw_t *s, uint32_t lut, const int32_t *v, lt_itype_t ty,
                    uint32_t at)
{
    int32_t nv[3];
    int32_t acc = LT_V_NONE;

    assert(s != NULL && v != NULL);
    assert(lut != 0u && lut != 0xFFu);

    for (uint32_t k = 0; k < 3u; k++)
        nv[k] = un(s, LT_IR_BNOT, ty, v[k], at);

    for (uint32_t k = 0; k < 8u; k++) {
        int32_t t;

        if (((lut >> k) & 1u) == 0u) continue;
        t = bin(s, LT_IR_BAND, ty,
                (k & 4u) != 0u ? v[0] : nv[0],
                (k & 2u) != 0u ? v[1] : nv[1], at);
        t = bin(s, LT_IR_BAND, ty, t,
                (k & 1u) != 0u ? v[2] : nv[2], at);
        acc = (acc == LT_V_NONE) ? t : bin(s, LT_IR_BOR, ty, acc, t, at);
    }
    return acc;
}

static lt_res_t lpout(lt_slw_t *s, const lt_sinst_t *i, int32_t r, uint32_t at)
{
    int      u  = (i->on[LT_SN_UPD] != 0u);
    uint32_t pd = u ? (uint32_t)LT_SN_UPD : (uint32_t)LT_SN_PD;
    uint32_t ps = u ? (uint32_t)LT_SN_UPS : (uint32_t)LT_SN_PS;
    uint32_t pn = u ? (uint32_t)LT_SN_UPN : (uint32_t)LT_SN_PN;
    int32_t  a[3];
    int32_t  z, q;

    assert(s != NULL && i != NULL);
    assert(r != LT_V_NONE);

    if ((uint32_t)i->f[pd] == S_PT) return LT_OK;

    a[0] = lt_bval(s->b);
    a[1] = r;
    a[2] = konst(s, 0, LT_IT_U32, at);
    z = emit(s, LT_IR_CMP, LT_IT_U32, a, 3u, LT_CM_NE, at);
    q = u ? uprd(s, (uint32_t)i->f[ps], (uint32_t)i->f[pn], at)
          : prd(s, (uint32_t)i->f[ps], (uint32_t)i->f[pn], at);
    z = bin(s, i->f[LT_SN_PAND] != 0u ? LT_IR_BAND : LT_IR_BOR,
            LT_IT_PRED, z, q, at);
    if (z == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, pd, 0u, z, LT_IT_PRED, at);
}

static lt_res_t do_lop3(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t lut = (uint32_t)i->f[LT_SN_LUT] & 0xFFu;
    int32_t  v[3];
    int32_t  r;

    assert(s != NULL && i != NULL);

    for (uint32_t k = 0; k < 3u; k++) {
        v[k] = slotv(s, i, k, LT_IT_B32, at);
        if (v[k] == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    }

    if (lut == 0u)          r = konst(s, 0, LT_IT_B32, at);
    else if (lut == 0xFFu)  r = konst(s, -1, LT_IT_B32, at);
    else {
        r = lop1(s, lut, v, LT_IT_B32, at);
        if (r == LT_V_NONE) r = lopn(s, lut, v, LT_IT_B32, at);
    }
    if (r == LT_V_NONE) return LT_EHOLE;
    if (lpout(s, i, r, at) != LT_OK) return LT_EHOLE;
    return wback(s, i, i->on[LT_SN_UDST] != 0u ? (uint32_t)LT_SN_UDST
                                               : (uint32_t)LT_SN_DST,
                 0u, r, LT_IT_B32, at);
}

/* ---- plop3 ---- */

static lt_res_t pdout(lt_slw_t *s, const lt_sinst_t *i, uint32_t fid,
                      uint32_t lut, const int32_t *v, uint32_t at)
{
    int32_t r;

    assert(s != NULL && i != NULL && v != NULL);

    if ((uint32_t)i->f[fid] == S_PT) return LT_OK;

    if (lut == 0u)          r = konst(s, 0, LT_IT_PRED, at);
    else if (lut == 0xFFu)  r = konst(s, 1, LT_IT_PRED, at);
    else {
        r = lop1(s, lut, v, LT_IT_PRED, at);
        if (r == LT_V_NONE) r = lopn(s, lut, v, LT_IT_PRED, at);
    }
    if (r == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, fid, 0u, r, LT_IT_PRED, at);
}

static lt_res_t do_plop3(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t l0 = (uint32_t)((i->f[LT_SN_LUTL] & 7u)
                | ((i->f[LT_SN_LUTH] & 0x1Fu) << 3));
    uint32_t l1 = (uint32_t)i->f[LT_SN_LUT1] & 0xFFu;
    int32_t  v[3];
    lt_res_t rc;

    assert(s != NULL && i != NULL);

    v[0] = prd(s, (uint32_t)i->f[LT_SN_PS],  (uint32_t)i->f[LT_SN_PN],  at);
    v[1] = prd(s, (uint32_t)i->f[LT_SN_PS1], (uint32_t)i->f[LT_SN_PN1], at);
    /* per nak sm70_encode.rs:2672 */
    v[2] = i->f[LT_SN_PU] != 0u
         ? uprd(s, (uint32_t)i->f[LT_SN_PS2], (uint32_t)i->f[LT_SN_PN2], at)
         : prd(s, (uint32_t)i->f[LT_SN_PS2], (uint32_t)i->f[LT_SN_PN2], at);
    for (uint32_t k = 0; k < 3u; k++)
        if (v[k] == LT_V_NONE)
            return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    rc = pdout(s, i, LT_SN_PD, l0, v, at);
    if (rc != LT_OK) return rc;
    return pdout(s, i, LT_SN_PD1, l1, v, at);
}

/* ---- Conversions ---- */

static int32_t cvtr(lt_slw_t *s, lt_itype_t ty, lt_itype_t st, int32_t x,
                    uint32_t rm, uint32_t line)
{
    int32_t a[2];

    assert(s != NULL);
    assert(rm < (uint32_t)LT_RM_COUNT);

    a[0] = lt_bval(s->b); a[1] = x;
    return emit(s, LT_IR_CVT, ty, a, 2u, LT_CPACK(rm, st), line);
}

static const uint8_t INTG[4] = {
    LT_IR_FROUND, LT_IR_FFLOOR, LT_IR_FCEIL, LT_IR_FTRUNC
};

static lt_itype_t szint(uint32_t sz, int sg)
{
    static const uint8_t T[8] = {
        LT_IT_U8, LT_IT_I8, LT_IT_U16, LT_IT_I16,
        LT_IT_U32, LT_IT_I32, LT_IT_U64, LT_IT_I64
    };

    assert(sz < 4u);
    assert(sg == 0 || sg == 1);

    /* per probe obj/nvx/ei_f64_s16.cubin */
    return (lt_itype_t)T[sz * 2u + (uint32_t)sg];
}

static lt_itype_t szflt(uint32_t sz)
{
    assert(sz < 4u);
    assert(LT_IT_F64 != LT_IT_NONE);

    /* per probe obj/nvx/ef_f64_f32.cubin */
    if (sz == 3u) return LT_IT_F64;
    return (sz == 2u) ? LT_IT_F32 : LT_IT_NONE;
}

static lt_res_t cvtok(const lt_sinst_t *i, int fi, uint32_t at)
{
    uint32_t ss = (uint32_t)i->f[LT_SN_SSZ];
    uint32_t ds = (uint32_t)i->f[LT_SN_DSZ];
    uint32_t r  = (uint32_t)i->f[LT_SN_RND];

    assert(i != NULL);
    assert(ss < 4u && ds < 4u);

    if (r >= 4u) return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_RND],
                               at, r, 4u);
    if (strcmp(i->mnem, "i2fc") == 0 && (ss != 2u || ds != 2u))
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_SSZ], at, ss, ds);
    /* per probe obj/nvx/cvtf16s32.cubin */
    if (!fi && ds == 1u && ss == 2u && r == 0u && i->f[LT_SN_SGN] != 0u)
        return LT_OK;
    if (!fi && ds == 1u)
        return LT_WHY(LT_W_NOSOURCE, LT_EHOLE, lt_sfnm[LT_SN_DSZ], at, ds, 2u);
    /* per probe obj/sprobe/f2ih.bin */
    if (szflt(fi ? ss : ds) == LT_IT_NONE && (!fi || ss != 1u))
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE,
                      lt_sfnm[fi ? LT_SN_SSZ : LT_SN_DSZ], at, ss, ds);
    if (!fi) return LT_OK;
    if (ds < 2u)
        return LT_WHY(LT_W_NOSOURCE, LT_EHOLE, lt_sfnm[LT_SN_DSZ], at, ds, 2u);
    /* per probe obj/sprobe/rndz.bin */
    if (i->f[LT_SN_FTZ] != 0u && (r == 1u || r == 2u) && ss != 2u)
        return LT_WHY(LT_W_NOSOURCE, LT_EHOLE, lt_sfnm[LT_SN_FTZ], at, r, 0u);
    return LT_OK;
}

static int32_t f2inan(lt_slw_t *s, lt_itype_t st, lt_itype_t dt, int32_t x,
                      int32_t v, uint32_t at)
{
    int32_t a[4];
    int32_t p;
    int64_t m = (lt_itbits(dt) == 64u) ? INT64_MIN : 0x80000000ll;

    assert(s != NULL);
    assert(lt_itbits(dt) == 32u || lt_itbits(dt) == 64u);

    a[0] = lt_bval(s->b); a[1] = x; a[2] = x;
    p = emit(s, LT_IR_CMP, st, a, 3u, (int64_t)LT_CM_NEU, at);
    a[0] = lt_bval(s->b);
    /* per probe obj/nvx/ntz.jrnl */
    a[1] = konst(s, m, dt, at);
    a[2] = v; a[3] = p;
    return emit(s, LT_IR_SEL, dt, a, 4u, 0, at);
}

static int32_t subw(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t ss = (uint32_t)i->f[LT_SN_SSZ];
    uint32_t k  = (uint32_t)i->f[LT_SN_SUB];
    int32_t  v;

    assert(s != NULL && i != NULL);
    assert(ss < 2u);

    /* per probe obj/sprobe/i2fs.bin */
    if (ss == 1u && k >= 2u) {
        lt_wput(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_SUB], at, k, 2u);
        return LT_V_NONE;
    }
    v = slotv(s, i, 1u, LT_IT_U32, at);
    if (k == 0u) return v;
    return bin(s, LT_IR_BSHR, LT_IT_U32, v,
               konst(s, (int64_t)(k * (8u << ss)), LT_IT_U32, at), at);
}

static lt_res_t do_cvt(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int        fi = (strcmp(i->mnem, "f2i") == 0);
    int        sg = (i->f[LT_SN_SGN] != 0u);
    uint32_t   r  = (uint32_t)i->f[LT_SN_RND];
    uint32_t   ss = (uint32_t)i->f[LT_SN_SSZ];
    uint32_t   ds = (uint32_t)i->f[LT_SN_DSZ];
    lt_itype_t st, dt;
    int32_t    v, x;
    lt_res_t   rc;

    assert(s != NULL && i != NULL);

    rc = cvtok(i, fi, at);
    if (rc != LT_OK) return rc;
    st = fi ? szflt(ss == 1u ? 2u : ss) : szint(ss, sg);
    dt = fi ? szint(ds, sg) : szflt(ds);
    v = (!fi && ss < 2u) ? subw(s, i, at)
      : slotv(s, i, 1u, (fi && ss == 1u) ? LT_IT_F16 : st, at);
    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    v = (fi && ss == 1u)
      ? cvtr(s, st, LT_IT_F16, v, (uint32_t)LT_RM_RNE, at)
      : un(s, LT_IR_MOV, st, v, at);
    x = v;
    if (fi) {
        if (i->f[LT_SN_FTZ] != 0u && (r == 1u || r == 2u))
            v = un(s, LT_IR_FFTZ, st, v, at);
        if (r != 3u) v = un(s, INTG[r], st, v, at);
        v = cvtr(s, dt, st, v, (uint32_t)LT_RM_RNE, at);
        /* per probe obj/nvx/ntz.jrnl */
        if (i->f[LT_SN_NTZ] == 0u) v = f2inan(s, st, dt, x, v, at);
    } else if (ds == 1u) {
        v = cvtr(s, LT_IT_F16, st, v, RMAP[r], at);
        v = un(s, LT_IR_MOV, LT_IT_B32, v, at);
        v = bin(s, LT_IR_BAND, LT_IT_U32, v, konst(s, 0xffff, LT_IT_U32, at), at);
        dt = LT_IT_B32;
    } else {
        v = cvtr(s, dt, st, v, RMAP[r], at);
    }
    if (v == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, LT_SN_DST, 0u, v, dt, at);
}

static lt_res_t do_frnd(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t   ss = (uint32_t)i->f[LT_SN_SSZ];
    uint32_t   ds = (uint32_t)i->f[LT_SN_DSZ];
    lt_itype_t t;
    int32_t    v;

    assert(s != NULL && i != NULL);
    assert(i->f[LT_SN_RND] < 4u);

    t = szflt(ss);
    /* per probe obj/nvx/cfrn_f64_f64.cubin */
    if (t == LT_IT_NONE || ds != ss)
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_SSZ], at, ss, ds);
    /* per probe obj/sprobe/rndz.bin */
    if (i->f[LT_SN_FTZ] != 0u && t != LT_IT_F32)
        return LT_WHY(LT_W_NOSOURCE, LT_EHOLE, lt_sfnm[LT_SN_FTZ], at, ss, 2u);
    v = slotv(s, i, 1u, t, at);
    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    v = un(s, LT_IR_MOV, t, v, at);
    if (i->f[LT_SN_FTZ] != 0u) v = un(s, LT_IR_FFTZ, t, v, at);
    v = un(s, INTG[i->f[LT_SN_RND]], t, v, at);
    if (v == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, LT_SN_DST, 0u, v, t, at);
}

static lt_res_t do_f2f(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t   ss = (uint32_t)i->f[LT_SN_SSZ];
    uint32_t   ds = (uint32_t)i->f[LT_SN_DSZ];
    lt_itype_t st, dt;
    int32_t    v;

    assert(s != NULL && i != NULL);

    if (ss < 2u || ss > 3u || ds < 2u || ds > 3u)
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_SSZ], at, ss, ds);

    st = (ss == 3u) ? LT_IT_F64 : LT_IT_F32;
    dt = (ds == 3u) ? LT_IT_F64 : LT_IT_F32;

    if (i->f[LT_SN_RND] >= 4u)
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_RND], at,
                      (uint32_t)i->f[LT_SN_RND], 4u);
    v = slotv(s, i, 1u, st, at);
    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    v = un(s, LT_IR_MOV, st, v, at);
    v = cvtr(s, dt, st, v, RMAP[i->f[LT_SN_RND]], at);
    if (v == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, LT_SN_DST, 0u, v, dt, at);
}

static int convmn(const char *mn)
{
    static const char *const C[5] = { "f2i", "i2f", "i2fc", "f2f", "frnd" };

    assert(mn != NULL);
    assert(C[0] != NULL);

    for (uint32_t k = 0; k < 5u; k++)
        if (strcmp(C[k], mn) == 0) return 1;
    return 0;
}

static lt_res_t do_conv(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    assert(s != NULL && i != NULL);
    assert(convmn(i->mnem));

    if (!wellf(i, NULL, at)) return LT_EHOLE;
    if (strcmp(i->mnem, "f2f") == 0)  return do_f2f(s, i, at);
    if (strcmp(i->mnem, "frnd") == 0) return do_frnd(s, i, at);
    return do_cvt(s, i, at);
}

/* ---- f2fp ---- */

static int32_t f2h(lt_slw_t *s, const lt_sinst_t *i, uint32_t k, lt_itype_t dt,
                   uint32_t rm, uint32_t at)
{
    int32_t v = slotv(s, i, k, LT_IT_F32, at);

    assert(s != NULL && i != NULL);
    assert(k < 2u);

    if (v == LT_V_NONE) return LT_V_NONE;
    v = un(s, LT_IR_MOV, LT_IT_F32, v, at);
    v = cvtr(s, dt, LT_IT_F32, v, rm, at);
    v = un(s, LT_IR_MOV, LT_IT_B32, v, at);
    return bin(s, LT_IR_BAND, LT_IT_U32, v, konst(s, 0xffff, LT_IT_U32, at), at);
}

static int32_t f2m(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int32_t v = slotv(s, i, 2u, LT_IT_U32, at);

    assert(s != NULL && i != NULL);
    assert(i->f[LT_SN_MERGE] != 0u);

    if (v == LT_V_NONE) return LT_V_NONE;
    if (i->f[LT_SN_H1] != 0u)
        v = bin(s, LT_IR_BSHR, LT_IT_U32, v, konst(s, 16, LT_IT_U32, at), at);
    return bin(s, LT_IR_BAND, LT_IT_U32, v, konst(s, 0xffff, LT_IT_U32, at),
               at);
}

/* per probe obj/sprobe/fp8.bin */
static int32_t e4half(lt_slw_t *s, int32_t w, uint32_t sh, uint32_t at)
{
    int32_t b, a, n, d, f, a3[3];

    assert(s != NULL);
    assert(sh == 0u || sh == 8u);

    b = bin(s, LT_IR_BSHR, LT_IT_U32, w, konst(s, (int64_t)sh, LT_IT_U32, at), at);
    a = bin(s, LT_IR_BAND, LT_IT_U32, b, konst(s, 0x7F, LT_IT_U32, at), at);
    n = bin(s, LT_IR_BSHL, LT_IT_U32, a, konst(s, 20, LT_IT_U32, at), at);
    n = bin(s, LT_IR_IADD, LT_IT_U32, n, konst(s, 0x3C000000, LT_IT_U32, at), at);
    d = cvtr(s, LT_IT_F32, LT_IT_U32, a, LT_RM_RNE, at);
    d = bin(s, LT_IR_FMUL, LT_IT_F32, d, konst(s, 0x3B000000, LT_IT_F32, at), at);
    d = un(s, LT_IR_MOV, LT_IT_U32, d, at);
    a3[0] = lt_bval(s->b); a3[1] = a; a3[2] = konst(s, 8, LT_IT_U32, at);
    f = sel4(s, d, n, emit(s, LT_IR_CMP, LT_IT_U32, a3, 3u, LT_CM_LT, at), at);
    f = cvtr(s, LT_IT_F16, LT_IT_F32, un(s, LT_IR_MOV, LT_IT_F32, f, at),
             LT_RM_RNE, at);
    f = un(s, LT_IR_MOV, LT_IT_B32, f, at);
    f = bin(s, LT_IR_BAND, LT_IT_U32, f, konst(s, 0xFFFF, LT_IT_U32, at), at);
    a3[0] = lt_bval(s->b); a3[1] = a; a3[2] = konst(s, 0x7F, LT_IT_U32, at);
    f = sel4(s, konst(s, 0x7FFF, LT_IT_U32, at), f,
             emit(s, LT_IR_CMP, LT_IT_U32, a3, 3u, LT_CM_EQ, at), at);
    b = bin(s, LT_IR_BAND, LT_IT_U32, b, konst(s, 0x80, LT_IT_U32, at), at);
    b = bin(s, LT_IR_BSHL, LT_IT_U32, b, konst(s, 8, LT_IT_U32, at), at);
    return bin(s, LT_IR_BOR, LT_IT_U32, f, b, at);
}

static int32_t ucmp(lt_slw_t *s, int32_t x, int64_t k, uint32_t cm, uint32_t at)
{
    int32_t a[3];

    assert(s != NULL);
    assert(cm < (uint32_t)LT_CM_COUNT);

    a[0] = lt_bval(s->b); a[1] = x; a[2] = konst(s, k, LT_IT_U32, at);
    return emit(s, LT_IR_CMP, LT_IT_U32, a, 3u, (int64_t)cm, at);
}

/* per probe obj/sprobe/fp8.bin */
static int32_t f32e4(lt_slw_t *s, int32_t w, uint32_t at)
{
    int32_t a, n, d, r;

    assert(s != NULL);
    assert(s->b != NULL);

    a = bin(s, LT_IR_BAND, LT_IT_U32, w, konst(s, 0x7FFFFFFF, LT_IT_U32, at), at);
    n = bin(s, LT_IR_BSHR, LT_IT_U32, a, konst(s, 20, LT_IT_U32, at), at);
    n = bin(s, LT_IR_BAND, LT_IT_U32, n, konst(s, 1, LT_IT_U32, at), at);
    n = bin(s, LT_IR_IADD, LT_IT_U32, n, a, at);
    n = bin(s, LT_IR_IADD, LT_IT_U32, n, konst(s, 0x7FFFF, LT_IT_U32, at), at);
    n = bin(s, LT_IR_BSHR, LT_IT_U32, n, konst(s, 20, LT_IT_U32, at), at);
    n = bin(s, LT_IR_ISUB, LT_IT_U32, n, konst(s, 0x3C0, LT_IT_U32, at), at);
    d = bin(s, LT_IR_FMUL, LT_IT_F32, un(s, LT_IR_MOV, LT_IT_F32, a, at),
            konst(s, 0x44000000, LT_IT_F32, at), at);
    d = bin(s, LT_IR_FADD, LT_IT_F32, d, konst(s, 0x4B000000, LT_IT_F32, at), at);
    d = bin(s, LT_IR_ISUB, LT_IT_U32, un(s, LT_IR_MOV, LT_IT_U32, d, at),
            konst(s, 0x4B000000, LT_IT_U32, at), at);
    r = sel4(s, d, n, ucmp(s, a, 0x3C800000, LT_CM_LT, at), at);
    r = sel4(s, konst(s, 0x7E, LT_IT_U32, at), r,
             ucmp(s, a, 0x43E00000, LT_CM_GE, at), at);
    r = sel4(s, konst(s, 0x7F, LT_IT_U32, at), r,
             ucmp(s, a, 0x7F800000, LT_CM_GT, at), at);
    w = bin(s, LT_IR_BSHR, LT_IT_U32, w, konst(s, 24, LT_IT_U32, at), at);
    w = bin(s, LT_IR_BAND, LT_IT_U32, w, konst(s, 0x80, LT_IT_U32, at), at);
    return bin(s, LT_IR_BOR, LT_IT_U32, r, w, at);
}

static int isrz(const lt_ssrc_t *v)
{
    assert(v != NULL);

    return v->kind == LT_SK_REG && v->reg == S_RZ;
}

static lt_res_t do_fp8(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t c = (uint32_t)(i->f[LT_SN_S8] << 5 | i->f[LT_SN_D8] << 4
                            | i->f[LT_SN_K8]);
    int32_t  v, h;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (i->f[LT_SN_RND] != 0u || !isrz(&i->src[0]) || !isrz(&i->src[2])
        || !((c == 0x64u && i->f[LT_SN_BF16] == 0u && i->f[LT_SN_MERGE] == 0u)
             || (c == 0x19u && i->f[LT_SN_BF16] != 0u
                 && i->f[LT_SN_MERGE] != 0u)))
        return LT_WHY(LT_W_NOMOD, LT_EHOLE, lt_sfnm[LT_SN_K8], at, c, 0u);

    v = slotv(s, i, 1u, LT_IT_U32, at);
    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    if (c == 0x19u) {
        v = f32e4(s, v, at);
    } else {
        h = bin(s, LT_IR_BSHL, LT_IT_U32, e4half(s, v, 8u, at),
                konst(s, 16, LT_IT_U32, at), at);
        v = bin(s, LT_IR_BOR, LT_IT_U32, h, e4half(s, v, 0u, at), at);
    }
    if (v == LT_V_NONE) return LT_EFULL;
    return wback(s, i, LT_SN_DST, 0u, v, LT_IT_B32, at);
}

static lt_res_t do_f2fp(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    lt_itype_t dt = i->f[LT_SN_BF16] != 0u ? LT_IT_BF16 : LT_IT_F16;
    uint32_t   r  = (uint32_t)i->f[LT_SN_RND];
    int32_t    hi, lo;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if ((i->f[LT_SN_S8] | i->f[LT_SN_D8] | i->f[LT_SN_K8]) != 0u)
        return do_fp8(s, i, at);
    if (r >= 4u) return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_RND],
                               at, r, 4u);
    /* per probe obj/sprobe/f2fpm.bin */
    hi = (i->f[LT_SN_MERGE] != 0u) ? f2m(s, i, at)
                                   : f2h(s, i, 0u, dt, RMAP[r], at);
    lo = f2h(s, i, 1u, dt, RMAP[r], at);
    if (hi == LT_V_NONE || lo == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    hi = bin(s, LT_IR_BSHL, LT_IT_U32, hi, konst(s, 16, LT_IT_U32, at), at);
    hi = bin(s, LT_IR_BOR, LT_IT_U32, hi, lo, at);
    if (hi == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, LT_SN_DST, 0u, hi, LT_IT_B32, at);
}

/* ---- uldc ---- */

static const uint8_t CTY[6] = { LT_IT_U8, LT_IT_I8, LT_IT_U16, LT_IT_I16,
                                LT_IT_B32, LT_IT_B64 };

static lt_res_t do_uldc(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    lt_itype_t t;
    int32_t    v;

    assert(s != NULL && i != NULL);

    if (i->f[LT_SN_TY] >= 6u) return LT_WA(LT_W_WIDE128, LT_EHOLE, i->mnem, at);
    t = (lt_itype_t)CTY[i->f[LT_SN_TY]];

    v = cbnk(s, (uint32_t)i->f[LT_SN_CBI], (uint32_t)i->f[LT_SN_CBO], t, at);
    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    return wback(s, i, LT_SN_UDST, 0u, v, t, at);
}

/* ---- shf ---- */

static int32_t shfcnt(lt_slw_t *s, const lt_sinst_t *i, int32_t n, int w64,
                      uint32_t at)
{
    assert(s != NULL && i != NULL);

    if (i->f[LT_SN_WRAP] != 0u)
        return bin(s, LT_IR_BAND, LT_IT_U32, n,
                   konst(s, w64 ? 63 : 31, LT_IT_U32, at), at);
    return bin(s, LT_IR_IMIN, LT_IT_U32, n,
               konst(s, w64 ? 63 : 32, LT_IT_U32, at), at);
}

static int shfsat(const lt_sinst_t *i, int w64, int sgn)
{
    assert(i != NULL);

    if (i->f[LT_SN_WRAP] != 0u || !w64) return 0;
    if (i->f[LT_SN_RIGHT] == 0u) return i->f[LT_SN_HI] != 0u;
    return !sgn && i->f[LT_SN_HI] == 0u;
}

static lt_res_t do_shf(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t t   = (uint32_t)i->f[LT_SN_TY];
    int      w64 = (t <= 1u);
    int      sgn = ((t & 1u) == 0u);
    int32_t  lo, hi, n, c, r;
    uint32_t op;

    assert(s != NULL && i != NULL);

    lo = slotv(s, i, 0u, LT_IT_U32, at);
    n  = slotv(s, i, 1u, LT_IT_U32, at);
    hi = slotv(s, i, 2u, LT_IT_U32, at);
    if (lo == LT_V_NONE || n == LT_V_NONE || hi == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    c  = shfcnt(s, i, n, w64, at);
    op = i->f[LT_SN_RIGHT] != 0u
       ? (sgn ? (uint32_t)LT_IR_BSAR : (uint32_t)LT_IR_BSHR)
       : (uint32_t)LT_IR_BSHL;

    r = bin(s, op, sgn ? LT_IT_I64 : LT_IT_U64, pair(s, lo, hi, at), c, at);
    if (i->f[LT_SN_HI] != 0u)
        r = bin(s, LT_IR_BSHR, LT_IT_U64, r, konst(s, 32, LT_IT_U64, at), at);
    if (shfsat(i, w64, sgn)) {
        int32_t a[4];
        int32_t p;

        a[0] = lt_bval(s->b); a[1] = n; a[2] = konst(s, 64, LT_IT_U32, at);
        p = emit(s, LT_IR_CMP, LT_IT_U32, a, 3u, LT_CM_GE, at);
        a[0] = lt_bval(s->b); a[1] = konst(s, 0, LT_IT_U64, at);
        a[2] = r; a[3] = p;
        r = emit(s, LT_IR_SEL, LT_IT_U64, a, 4u, 0, at);
    }
    if (r == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, i->on[LT_SN_UDST] != 0u ? LT_SN_UDST : LT_SN_DST,
                 0u, r, LT_IT_U32, at);
}

/* ---- idp4 ---- */

static int32_t dpby(lt_slw_t *s, int32_t x, uint32_t k, int sg, uint32_t at)
{
    int32_t r;

    assert(s != NULL);
    assert(k < 4u);

    r = bin(s, LT_IR_BSHR, LT_IT_U32, x, konst(s, (int64_t)(8u * k), LT_IT_U32,
                                               at), at);
    r = bin(s, LT_IR_BAND, LT_IT_U32, r, konst(s, 0xff, LT_IT_U32, at), at);
    if (sg) {
        r = bin(s, LT_IR_BSHL, LT_IT_I32, r, konst(s, 24, LT_IT_U32, at), at);
        r = bin(s, LT_IR_BSAR, LT_IT_I32, r, konst(s, 24, LT_IT_U32, at), at);
    }
    return r;
}

static lt_res_t do_idp4(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int     sa = (i->f[LT_SN_SGNA] != 0u);
    int     sb = (i->f[LT_SN_SGNB] != 0u);
    int32_t x, y, acc, p;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    x   = slotv(s, i, 0u, LT_IT_U32, at);
    y   = slotv(s, i, 1u, LT_IT_U32, at);
    acc = slotv(s, i, 2u, LT_IT_I32, at);
    if (x == LT_V_NONE || y == LT_V_NONE || acc == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    for (uint32_t k = 0; k < 4u; k++) {
        p   = bin(s, LT_IR_IMUL, LT_IT_I32, dpby(s, x, k, sa, at),
                  dpby(s, y, k, sb, at), at);
        acc = bin(s, LT_IR_IADD, LT_IT_I32, acc, p, at);
    }
    if (acc == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, LT_SN_DST, 0u, acc, LT_IT_I32, at);
}

/* ---- fdivchk ---- */

static int32_t fexp(lt_slw_t *s, const lt_sinst_t *i, uint32_t k, uint32_t at)
{
    int32_t v = slotv(s, i, k, LT_IT_B32, at);

    assert(s != NULL && i != NULL);
    assert(k < 2u);

    v = bin(s, LT_IR_BSHR, LT_IT_U32, v, konst(s, 23, LT_IT_U32, at), at);
    return bin(s, LT_IR_BAND, LT_IT_U32, v, konst(s, 255, LT_IT_U32, at), at);
}

static int32_t urng(lt_slw_t *s, int32_t x, int64_t lo, int64_t sz, uint32_t at)
{
    int32_t a[3];

    assert(s != NULL);
    assert(sz >= 0);

    a[0] = lt_bval(s->b);
    a[1] = bin(s, LT_IR_ISUB, LT_IT_U32, x, konst(s, lo, LT_IT_U32, at), at);
    a[2] = konst(s, sz, LT_IT_U32, at);
    return emit(s, LT_IR_CMP, LT_IT_U32, a, 3u, LT_CM_LE, at);
}

static lt_res_t do_fchk(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int32_t ea, eb, r;

    assert(s != NULL && i != NULL);

    ea = fexp(s, i, 0u, at);
    eb = fexp(s, i, 1u, at);
    if (ea == LT_V_NONE || eb == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    r = bin(s, LT_IR_BAND, LT_IT_PRED,
            urng(s, ea, 25, 229, at), urng(s, eb, 2, 249, at), at);
    r = bin(s, LT_IR_BAND, LT_IT_PRED, r,
            urng(s, bin(s, LT_IR_ISUB, LT_IT_U32, ea, eb, at),
                 -124, 250, at), at);
    r = un(s, LT_IR_BNOT, LT_IT_PRED, r, at);
    if (r == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, LT_SN_PD, 0u, r, LT_IT_PRED, at);
}

/* ---- Rule application ---- */

static int64_t btgt(const lt_sinst_t *i, uint32_t at)
{
    assert(i != NULL);

    return (int64_t)at + (int64_t)S_ISTEP + i->rel * 4;
}

static int lname(char *nm, size_t n, char tag, uint32_t sc, uint32_t v)
{
    int k = snprintf(nm, n, "%c%x.%x", tag, sc, v);

    assert(nm != NULL);
    assert(n != 0u);

    return (k > 0 && (size_t)k < n) ? k : -1;
}

static int32_t lget(lt_slw_t *s, char tag, uint32_t sc, uint32_t v)
{
    char nm[LT_MAX_SNAME];
    int  k = lname(nm, sizeof nm, tag, sc, v);

    assert(s != NULL);
    assert(s->b != NULL);

    return k < 0 ? LT_L_NONE : lt_bget(s->b, nm, (uint32_t)k);
}

static lt_res_t lput(lt_slw_t *s, char tag, uint32_t sc, uint32_t v)
{
    char nm[LT_MAX_SNAME];
    int  k = lname(nm, sizeof nm, tag, sc, v);

    assert(s != NULL);
    assert(s->b != NULL);

    return k < 0 ? LT_EBAD : lt_bmark(s->b, nm, (uint32_t)k);
}

static int32_t label(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int64_t t = btgt(i, at);

    assert(s != NULL && i != NULL);
    assert(s->cur < LT_MAX_SFN);

    if (t < 0 || t > (int64_t)LT_MAX_IMG) return LT_L_NONE;
    return lget(s, 'L', s->cur, (uint32_t)t);
}

static int32_t fieldv(lt_slw_t *s, const lt_sinst_t *i, uint32_t fid,
                      uint32_t bias, lt_itype_t ty, uint32_t line)
{
    uint32_t n = (uint32_t)i->f[fid] + bias;

    assert(s != NULL && i != NULL);
    assert(fid < (uint32_t)LT_SN_COUNT);

    if (i->on[fid] == 0u) return LT_V_NONE;

    switch (fid) {
    case LT_SN_DST: case LT_SN_RA: case LT_SN_RB: case LT_SN_RC:
        if ((uint32_t)i->f[fid] == S_RZ) return konst(s, 0, ty, line);
        return n < 256u ? reg(s, n, ty, line) : LT_V_NONE;
    case LT_SN_UDST:
        return n < 64u ? ureg(s, n, ty, line) : LT_V_NONE;
    case LT_SN_UPD: case LT_SN_UPD1:
        return uprd(s, (uint32_t)i->f[fid], 0u, line);
    case LT_SN_UPS:
        return uprd(s, (uint32_t)i->f[LT_SN_UPS], (uint32_t)i->f[LT_SN_UPN],
                    line);
    case LT_SN_UACC:
        return uprd(s, (uint32_t)i->f[LT_SN_UACC], (uint32_t)i->f[LT_SN_UAN],
                    line);
    case LT_SN_PD: case LT_SN_PD1:
        return prd(s, (uint32_t)i->f[fid], 0u, line);
    case LT_SN_PS:
        return prd(s, (uint32_t)i->f[LT_SN_PS], (uint32_t)i->f[LT_SN_PN], line);
    case LT_SN_LCMP:
        return prd(s, (uint32_t)i->f[LT_SN_LCMP], (uint32_t)i->f[LT_SN_LN],
                   line);
    case LT_SN_ACC:
        return prd(s, (uint32_t)i->f[LT_SN_ACC], (uint32_t)i->f[LT_SN_AN],
                   line);
    case LT_SN_X0:
        return prd(s, (uint32_t)i->f[LT_SN_X0], (uint32_t)i->f[LT_SN_XN0],
                   line);
    case LT_SN_X1:
        return prd(s, (uint32_t)i->f[LT_SN_X1], (uint32_t)i->f[LT_SN_XN1],
                   line);
    case LT_SN_SH:
        return konst(s, (int64_t)i->f[fid], ty, line);
    default:
        return LT_V_NONE;
    }
}

static int32_t resolve(lt_slw_t *s, const lt_sinst_t *i, int16_t ref,
                       const int32_t *tmp, lt_itype_t ty, uint32_t line)
{
    assert(s != NULL && i != NULL && tmp != NULL);
    assert(ref >= LT_LA_TMP2 || LT_LA_ISLIT(ref));

    if (LT_LA_ISLIT(ref)) return konst(s, LT_LA_LITV(ref), ty, line);
    if (ref == LT_LA_TEMP) return tmp[0];
    if (ref == LT_LA_TMP2) return tmp[1];
    if (ref == LT_LA_MASK) return konst(s, 1, LT_IT_PRED, line);
    if (ref == LT_LA_BASE) return addr(s, i, 0, line);
    if (ref == LT_LA_OFF)  return addr(s, i, 1, line);
    if (ref >= 0 && ref < 3) return slotv(s, i, (uint32_t)ref, ty, line);
    if (LT_LA_ISLSLT(ref))
        return phalf(s, i, (uint32_t)(ref - LT_LA_LSLOT), 0, ty, line);
    if (LT_LA_ISHSLT(ref))
        return phalf(s, i, (uint32_t)(ref - LT_LA_HSLOT), 1, ty, line);
    if (!banded(ref))      return LT_V_NONE;
    return fieldv(s, i, fidof(ref), rbias(ref), ty, line);
}

static int isreg(int16_t ref)
{
    uint32_t f;

    if (!banded(ref)) return 0;
    f = fidof(ref);
    return f == (uint32_t)LT_SN_DST || f == (uint32_t)LT_SN_UDST
        || f == (uint32_t)LT_SN_PD || f == (uint32_t)LT_SN_PD1
        || f == (uint32_t)LT_SN_UPD || f == (uint32_t)LT_SN_UPD1
        || f == (uint32_t)LT_SN_POV0 || f == (uint32_t)LT_SN_POV1;
}

static int indirect(lt_itype_t ty)
{
    return lt_itbits(ty) == 64u || lt_itcls(ty) == LT_TC_SINT
        || lt_itcls(ty) == LT_TC_PRED;
}

static int64_t mann(const char *md, uint32_t op)
{
    int      f = (op == (uint32_t)LT_IR_FENCE);
    uint32_t o = f ? lt_sass_mfd : (uint32_t)LT_MO_WEAK;
    uint32_t p = f ? lt_sass_mfs : (uint32_t)LT_MS_LANE;

    assert(op < lt_ir_opn);
    assert((lt_ir_ops[op].flags & LT_IF_MEMORD) != 0u);

    if (md == NULL) return LT_MPACK(o, p);
    for (uint32_t k = 0; k < lt_sass_mscpn; k++)
        if (strcmp(md, lt_sass_mscp[k].name) == 0) p = lt_sass_mscp[k].val;
    for (uint32_t k = 0; k < lt_sass_mordn; k++)
        if (strcmp(md, lt_sass_mord[k].name) == 0) o = lt_sass_mord[k].val;
    return LT_MPACK(o, p);
}

static uint32_t aspce(uint32_t op)
{
    assert(op < lt_ir_opn);
    assert((lt_ir_ops[op].flags & LT_IF_MEMORD) != 0u);

    if (op == (uint32_t)LT_IR_SLOAD || op == (uint32_t)LT_IR_SSTORE)
        return (uint32_t)LT_MA_SHARED;
    if (op == (uint32_t)LT_IR_LLOAD || op == (uint32_t)LT_IR_LSTORE)
        return (uint32_t)LT_MA_LOCAL;
    return (uint32_t)LT_MA_GLOBAL;
}

static int64_t aann(const lt_slw_t *s, const lt_sinst_t *i, uint32_t op)
{
    uint32_t sp = aspce(op);
    uint32_t o  = LT_MA_ANY, c = LT_MA_ANY;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (sp == (uint32_t)LT_MA_GLOBAL) {
        if (i->on[LT_SN_ORD] == 0u) return -1;
        o = (uint32_t)i->f[LT_SN_ORD];
        if (i->on[LT_SN_SCO] != 0u) c = (uint32_t)i->f[LT_SN_SCO];
    }
    for (uint32_t k = 0; k < lt_sass_accn; k++) {
        const lt_macc_t *a = &lt_sass_acc[k];

        if (a->space != (uint8_t)sp) continue;
        if ((uint32_t)s->sm < a->lo || (uint32_t)s->sm > a->hi) continue;
        if (a->ord != LT_MA_ANY && (uint32_t)a->ord != o) continue;
        if (a->sco != LT_MA_ANY && (uint32_t)a->sco != c) continue;
        return LT_MPACK(a->o, a->s);
    }
    return -1;
}

typedef struct {
    int32_t  v[LT_MAX_LSTEP];
    uint8_t  t[LT_MAX_LSTEP];
    uint32_t n;
} sdef_t;

static uint32_t dfind(const sdef_t *d, int32_t v)
{
    assert(d != NULL);
    assert(d->n <= LT_MAX_LSTEP);

    for (uint32_t k = d->n; k > 0u; k--)
        if (d->v[k - 1u] == v) return d->t[k - 1u];
    return (uint32_t)LT_IT_NONE;
}

static void dkeep(sdef_t *d, int32_t v, uint32_t t)
{
    assert(d != NULL);
    assert(t < (uint32_t)LT_IT_COUNT);

    if (d->n >= LT_MAX_LSTEP || v == LT_V_NONE) return;
    d->v[d->n] = v;
    d->t[d->n] = (uint8_t)t;
    d->n++;
}

static lt_res_t step(lt_slw_t *s, const lt_sinst_t *i, const lt_lstep_t *p,
                     lt_itype_t rty, const int32_t *tmp, uint32_t at,
                     const char *md, sdef_t *sd)
{
    lt_itype_t ty = p->ty != (uint8_t)LT_IT_NONE ? (lt_itype_t)p->ty : rty;
    int32_t  a[LT_MAX_LARG];
    uint32_t fl  = lt_ir_ops[p->op].flags;
    int      dst = p->na > 0u && (fl & LT_IF_SINK) == 0u && isreg(p->a[0]);
    int      via = dst && indirect(ty);
    uint32_t df  = dst ? fidof(p->a[0]) : 0u;
    uint32_t db  = dst ? rbias(p->a[0]) : 0u;

    assert(s != NULL && i != NULL && p != NULL && tmp != NULL);
    assert(p->na <= LT_MAX_LARG);

    for (uint32_t j = 0; j < p->na; j++) {
        if ((fl & LT_IF_LABEL) != 0u && j + 1u == p->na) a[j] = label(s, i, at);
        else if (j == 0u && via)                         a[j] = lt_bval(s->b);
        else if (j == 0u && dst)                         a[j] = dreg(s, i, df, db);
        else a[j] = resolve(s, i, p->a[j], tmp, ty, at);
        if (a[j] == LT_V_NONE)
            return LT_WHY(LT_W_NOSLOT, LT_EHOLE, i->mnem, at, j, p->na);
    }
    int64_t im;

    if ((fl & LT_IF_MEMORD) == 0u)              im = (int64_t)p->mode;
    else if ((p->mode & LT_MNAMED) != 0u)       im = p->mode & (LT_MNAMED - 1u);
    else if (p->op == (uint8_t)LT_IR_FENCE)     im = mann(md, p->op);
    else                                        im = aann(s, i, p->op);
    if (im < 0)
        return LT_WHY(LT_W_NOSOURCE, LT_EHOLE, i->mnem, at,
                      (uint32_t)i->f[LT_SN_ORD], (uint32_t)i->f[LT_SN_SCO]);
    if ((fl & LT_IF_STY) != 0u) {
        uint32_t sy = dfind(sd, a[1]);

        if (sy == (uint32_t)LT_IT_NONE)
            return LT_WHY(LT_W_NOTYPE, LT_EHOLE, i->mnem, at, p->op, 0u);
        im = LT_CPACK(im, sy);
    }
    if (lt_bemit(s->b, p->op, ty, a, p->na, im, at) != LT_OK) return LT_EFULL;
    if ((fl & LT_IF_SINK) == 0u && p->na > 0u)
        dkeep(sd, a[0], lt_idty(p->op, (uint32_t)ty));
    if (via) return wback(s, i, df, db, a[0], ty, at);
    return LT_OK;
}

static uint32_t tmpuse(const lt_lrule_t *r)
{
    uint32_t u = 0u;

    assert(r != NULL);
    assert(r->nstep <= LT_MAX_LSTEP);

    for (uint32_t k = 0; k < r->nstep; k++) {
        const lt_lstep_t *p = &lt_sass_lstep[r->step + k];

        for (uint32_t j = 0; j < p->na; j++) {
            if (p->a[j] == LT_LA_TEMP) u |= 1u;
            if (p->a[j] == LT_LA_TMP2) u |= 2u;
        }
    }
    return u;
}

/* ---- vprintf ---- */

#define S_PRNT  LT_MAX_SFN
#define S_PRSZ  4096u
#define S_PRARG 32

static lt_res_t prlay(lt_slw_t *s, uint32_t at)
{
    uint32_t o = (s->b->gmem + 7u) & ~7u;

    assert(s != NULL);
    assert(s->b != NULL);

    if (s->b->psz != 0u) return LT_OK;
    if (o > LT_MAX_GDAT - S_PRSZ)
        return LT_WHY(LT_W_NOADDR, LT_EHOLE, "vprintf", at, o, S_PRSZ);
    s->b->pat  = o;
    s->b->psz  = S_PRSZ;
    s->b->gmem = o + S_PRSZ;
    return LT_OK;
}

static lt_res_t prset(lt_slw_t *s, int32_t d, int32_t v, lt_itype_t ty,
                      uint32_t at)
{
    int32_t a[2];

    assert(s != NULL);
    assert(d != LT_V_NONE);

    a[0] = d;
    a[1] = v;
    return emit(s, LT_IR_MOV, ty, a, 2u, 0, at) == LT_V_NONE ? LT_EFULL
                                                              : LT_OK;
}

static lt_res_t prjmp(lt_slw_t *s, int32_t x, int32_t y, uint32_t cm,
                      lt_itype_t ty, char tag, uint32_t at)
{
    int32_t c[3], a[2];

    assert(s != NULL);
    assert(s->cur < s->nfn);

    c[0] = lt_bval(s->b);
    c[1] = x;
    c[2] = y;
    a[0] = emit(s, LT_IR_CMP, ty, c, 3u, (int64_t)cm, at);
    a[1] = lget(s, tag, s->cur, at);
    if (a[0] == LT_V_NONE || a[1] == LT_L_NONE) return LT_EFULL;
    return lt_bemit(s->b, LT_IR_BRC, LT_IT_NONE, a, 2u, 0, at);
}

static int32_t prld(lt_slw_t *s, int32_t base, int64_t off, lt_itype_t ty,
                    uint32_t at)
{
    int32_t a[3];

    assert(s != NULL);
    assert(off >= 0);

    a[0] = lt_bval(s->b);
    a[1] = base;
    a[2] = konst(s, off, LT_IT_U64, at);
    return emit(s, LT_IR_LOAD, ty, a, 3u, 0, at);
}

static lt_res_t prst(lt_slw_t *s, int32_t base, int64_t off, int32_t v,
                     lt_itype_t ty, uint32_t at)
{
    int32_t a[3];

    assert(s != NULL);
    assert(off >= 0);

    a[0] = base;
    a[1] = konst(s, off, LT_IT_U64, at);
    a[2] = v;
    return emit(s, LT_IR_STORE, ty, a, 3u, 0, at) == LT_V_NONE ? LT_EFULL
                                                                : LT_OK;
}

static lt_res_t prcnt(lt_slw_t *s, int32_t p, int32_t n, uint32_t at)
{
    int32_t  c, d;
    lt_res_t rc = LT_OK;

    assert(s != NULL);
    assert(p != LT_V_NONE && n != LT_V_NONE);

    /* per clang-cuda CGGPUBuiltin.cpp:46 */
    if (lput(s, 'p', s->cur, at) != LT_OK) return LT_EFULL;
    c = prld(s, p, 0, LT_IT_U8, at);
    rc |= prjmp(s, c, konst(s, 0, LT_IT_U8, at), LT_CM_EQ, LT_IT_U8, 'r', at);
    rc |= prjmp(s, c, konst(s, '*', LT_IT_U8, at), LT_CM_EQ, LT_IT_U8, 't',
                at);
    rc |= prjmp(s, c, konst(s, '%', LT_IT_U8, at), LT_CM_NE, LT_IT_U8, 'q',
                at);
    d = prld(s, p, 1, LT_IT_U8, at);
    rc |= prjmp(s, d, konst(s, 0, LT_IT_U8, at), LT_CM_EQ, LT_IT_U8, 'r', at);
    rc |= prset(s, p, bin(s, LT_IR_IADD, LT_IT_U64, p,
                          konst(s, 1, LT_IT_U64, at), at), LT_IT_U64, at);
    rc |= prjmp(s, d, konst(s, '%', LT_IT_U8, at), LT_CM_EQ, LT_IT_U8, 'q',
                at);
    rc |= lput(s, 't', s->cur, at);
    rc |= prset(s, n, bin(s, LT_IR_IADD, LT_IT_U32, n,
                          konst(s, 1, LT_IT_U32, at), at), LT_IT_U32, at);
    rc |= lput(s, 'q', s->cur, at);
    rc |= prset(s, p, bin(s, LT_IR_IADD, LT_IT_U64, p,
                          konst(s, 1, LT_IT_U64, at), at), LT_IT_U64, at);
    c = lget(s, 'p', s->cur, at);
    if (rc != LT_OK || c == LT_L_NONE) return LT_EFULL;
    if (lt_bemit(s->b, LT_IR_BR, LT_IT_NONE, &c, 1u, 0, at) != LT_OK)
        return LT_EFULL;
    return lput(s, 'r', s->cur, at);
}

static int32_t prtak(lt_slw_t *s, int32_t n, uint32_t at)
{
    int32_t a[4];
    int32_t g, sz, old;

    assert(s != NULL);
    assert(s->b->psz >= 16u);

    sz = bin(s, LT_IR_BSHL, LT_IT_U32, n, konst(s, 3, LT_IT_U32, at), at);
    sz = bin(s, LT_IR_IADD, LT_IT_U32, sz, konst(s, 16, LT_IT_U32, at), at);
    a[0] = lt_bval(s->b);
    g = emit(s, LT_IR_SREG, LT_IT_U64, a, 1u, (int64_t)LT_SR_GMEM, at);
    g = bin(s, LT_IR_IADD, LT_IT_U64, g,
            konst(s, (int64_t)s->b->pat, LT_IT_U64, at), at);
    a[0] = lt_bval(s->b);
    a[1] = g;
    a[2] = konst(s, 0, LT_IT_U64, at);
    a[3] = sz;
    old = emit(s, LT_IR_ATOMADD, LT_IT_U32, a, 4u, 0, at);
    sz  = bin(s, LT_IR_IADD, LT_IT_U32, old, sz, at);
    if (prjmp(s, sz, konst(s, (int64_t)s->b->psz - 8, LT_IT_U32, at),
              LT_CM_LE, LT_IT_U32, 'k', at) != LT_OK)
        return LT_V_NONE;
    a[0] = lt_bval(s->b);
    a[1] = g;
    a[2] = konst(s, 4, LT_IT_U64, at);
    a[3] = konst(s, 1, LT_IT_U32, at);
    a[1] = (emit(s, LT_IR_ATOMADD, LT_IT_U32, a, 4u, 0, at) == LT_V_NONE)
         ? LT_L_NONE : lget(s, 'u', s->cur, at);
    if (a[1] == LT_L_NONE
        || lt_bemit(s->b, LT_IR_BR, LT_IT_NONE, &a[1], 1u, 0, at) != LT_OK
        || lput(s, 'k', s->cur, at) != LT_OK)
        return LT_V_NONE;
    g = bin(s, LT_IR_IADD, LT_IT_U64, g, un(s, LT_IR_MOV, LT_IT_U64, old, at),
            at);
    return bin(s, LT_IR_IADD, LT_IT_U64, g, konst(s, 8, LT_IT_U64, at), at);
}

static int32_t prend(lt_slw_t *s, int32_t arg, int32_t n, uint32_t at)
{
    int32_t a[1], t;

    assert(s != NULL);
    assert(arg != LT_V_NONE && n != LT_V_NONE);

    t = bin(s, LT_IR_BSHL, LT_IT_U64, un(s, LT_IR_MOV, LT_IT_U64, n, at),
            konst(s, 3, LT_IT_U64, at), at);
    if (s->b->lmem == 0u) return t;
    a[0] = lt_bval(s->b);
    a[0] = emit(s, LT_IR_SREG, LT_IT_U64, a, 1u, (int64_t)LT_SR_LMEM, at);
    a[0] = bin(s, LT_IR_IADD, LT_IT_U64, a[0],
               konst(s, (int64_t)s->b->lmem, LT_IT_U64, at), at);
    a[0] = bin(s, LT_IR_ISUB, LT_IT_U64, a[0], arg, at);
    return bin(s, LT_IR_IMIN, LT_IT_U64, t, a[0], at);
}

static lt_res_t prcpy(lt_slw_t *s, int32_t q, int32_t arg, int32_t n,
                      uint32_t at)
{
    int32_t  k = named(s, "pf", 3u);
    int32_t  e = named(s, "pf", 4u);
    int32_t  v, l;
    lt_res_t rc;

    assert(s != NULL);
    assert(q != LT_V_NONE && arg != LT_V_NONE);

    if (k == LT_V_NONE || e == LT_V_NONE) return LT_EFULL;
    rc = prset(s, e, prend(s, arg, n, at), LT_IT_U64, at);
    rc |= prset(s, k, konst(s, 0, LT_IT_U64, at), LT_IT_U64, at);
    rc |= lput(s, 'v', s->cur, at);
    rc |= prjmp(s, k, e, LT_CM_GE, LT_IT_U64, 'u', at);
    v = prld(s, bin(s, LT_IR_IADD, LT_IT_U64, arg, k, at), 0, LT_IT_U64, at);
    rc |= prst(s, bin(s, LT_IR_IADD, LT_IT_U64, q, k, at), 16, v, LT_IT_U64,
               at);
    rc |= prset(s, k, bin(s, LT_IR_IADD, LT_IT_U64, k,
                          konst(s, 8, LT_IT_U64, at), at), LT_IT_U64, at);
    l = lget(s, 'v', s->cur, at);
    if (rc != LT_OK || l == LT_L_NONE) return LT_EFULL;
    return lt_bemit(s->b, LT_IR_BR, LT_IT_NONE, &l, 1u, 0, at);
}

static lt_res_t do_prnt(lt_slw_t *s, uint32_t at)
{
    int32_t  fmt, arg, p, n, m, q;
    lt_res_t rc;

    assert(s != NULL);
    assert(s->cur < s->nfn);

    rc = prlay(s, at);
    if (rc != LT_OK) return rc;
    /* per cuda-ext Device-Side printf */
    fmt = un(s, LT_IR_MOV, LT_IT_U64, reg(s, 4u, LT_IT_U64, at), at);
    arg = un(s, LT_IR_MOV, LT_IT_U64, reg(s, 6u, LT_IT_U64, at), at);
    p   = named(s, "pf", 0u);
    n   = named(s, "pf", 1u);
    if (fmt == LT_V_NONE || arg == LT_V_NONE || p == LT_V_NONE
        || n == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, "vprintf", at);

    rc  = prset(s, p, fmt, LT_IT_U64, at);
    rc |= prset(s, n, konst(s, 0, LT_IT_U32, at), LT_IT_U32, at);
    rc |= prcnt(s, p, n, at);
    m = bin(s, LT_IR_IMIN, LT_IT_U32, n, konst(s, S_PRARG, LT_IT_U32, at), at);
    rc |= prset(s, named(s, "r", 4u), m, LT_IT_U32, at);
    q = prtak(s, m, at);
    if (rc != LT_OK || q == LT_V_NONE) return LT_EFULL;
    q = un(s, LT_IR_MOV, LT_IT_U64, q, at);
    rc  = prst(s, q, 0, fmt, LT_IT_U64, at);
    rc |= prst(s, q, 8, m, LT_IT_U32, at);
    rc |= prcpy(s, q, arg, m, at);
    if (rc != LT_OK) return LT_EFULL;
    return lput(s, 'u', s->cur, at);
}

/* ---- Calls and returns ---- */

static uint32_t sfind(const lt_slw_t *s, uint32_t caller, uint32_t at)
{
    assert(s != NULL);
    assert(s->nsite <= LT_MAX_SSITE);

    for (uint32_t k = 0; k < s->nsite; k++)
        if (s->site[k].caller == caller && s->site[k].at == at) return k;
    return s->nsite;
}

static uint32_t retat(const lt_slw_t *s, uint32_t k)
{
    assert(s != NULL);
    assert(k < s->nsite);

    return s->fn[s->site[k].caller].base + s->site[k].at + S_ISTEP;
}

static lt_res_t do_call(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t k;
    int32_t  a[1];

    assert(s != NULL && i != NULL);
    assert(s->cur < s->nfn);

    k = sfind(s, s->cur, at);
    if (k >= s->nsite) return LT_WA(LT_W_NOCALLEE, LT_EHOLE, i->mnem, at);
    if (s->site[k].callee == S_PRNT) return do_prnt(s, at);

    a[0] = lget(s, 'F', s->site[k].callee, 0u);
    if (a[0] == LT_L_NONE) return LT_EFULL;
    if (lt_bemit(s->b, LT_IR_BR, LT_IT_NONE, a, 1u, 0, at) != LT_OK)
        return LT_EFULL;
    return lput(s, 'R', s->cur, at);
}

static lt_res_t rarm(lt_slw_t *s, int32_t ra, uint32_t k, int last,
                     uint32_t at)
{
    int32_t a[3];

    assert(s != NULL);
    assert(k < s->nsite);

    a[0] = lget(s, 'R', s->site[k].caller, s->site[k].at);
    if (a[0] == LT_L_NONE) return LT_EFULL;
    if (last)
        return lt_bemit(s->b, LT_IR_BR, LT_IT_NONE, a, 1u, 0, at);

    a[1] = a[0];
    a[0] = lt_bval(s->b);
    a[2] = konst(s, (int64_t)retat(s, k), LT_IT_U32, at);
    if (a[0] == LT_V_NONE || a[2] == LT_V_NONE) return LT_EFULL;
    {
        int32_t c[3] = { a[0], ra, a[2] };

        if (lt_bemit(s->b, LT_IR_CMP, LT_IT_U32, c, 3u, LT_CM_EQ, at) != LT_OK)
            return LT_EFULL;
    }
    return lt_bemit(s->b, LT_IR_BRC, LT_IT_NONE, a, 2u, 0, at);
}

static lt_res_t lanefin(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int64_t t;

    assert(s != NULL && i != NULL);
    assert(s->cur == 0u);

    if (i->src[1].kind != LT_SK_IMM)
        return LT_WHY(LT_W_STRAYRET, LT_EHOLE, i->mnem, at,
                      (uint32_t)i->src[1].kind, (uint32_t)LT_SK_IMM);
    /* per probe obj/ggml89 */
    t = (int64_t)at + (int64_t)S_ISTEP + (int64_t)(int32_t)i->src[1].imm;
    if (t != 0)
        return LT_WHY(LT_W_STRAYRET, LT_EHOLE, i->mnem, at, (uint32_t)t, 0u);
    return lt_bemit(s->b, LT_IR_RET, LT_IT_NONE, NULL, 0u, 0, at);
}

static lt_res_t do_ret(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t seen = 0u, n = 0u;
    int32_t  ra;

    assert(s != NULL && i != NULL);
    assert(s->cur < s->nfn);

    if (i->src[0].kind != LT_SK_REG || i->src[0].reg == S_RZ)
        return LT_WHY(LT_W_STRAYRET, LT_EHOLE, i->mnem, at,
                      (uint32_t)i->src[0].kind, (uint32_t)LT_SK_REG);
    if (s->cur == 0u) return lanefin(s, i, at);

    ra = reg(s, i->src[0].reg, LT_IT_U32, at);
    if (ra == LT_V_NONE) return LT_EHOLE;

    for (uint32_t k = 0; k < s->nsite; k++)
        if (s->site[k].callee == s->cur) seen++;
    if (seen == 0u) return LT_WA(LT_W_STRAYRET, LT_EHOLE, i->mnem, at);

    for (uint32_t k = 0; k < s->nsite; k++) {
        lt_res_t rc;

        if (s->site[k].callee != s->cur) continue;
        n++;
        rc = rarm(s, ra, k, n == seen, at);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}

static lt_res_t genr(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    lt_lrule_t r;
    int32_t    tmp[LT_MAX_LTMP];
    sdef_t     sd;
    uint32_t   use;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    sd.n = 0u;
    if (lt_slrul(i, &r) != LT_OK) return LT_EHOLE;
    if (r.nstep == 0u)
        return r.why != 0u ? LT_WA(r.why, LT_EHOLE, i->mnem, at) : LT_EBAD;
    if (!wellf(i, &r, at)) return LT_EHOLE;
    if (!wellsw(i, at)) return LT_EHOLE;

    use    = tmpuse(&r);
    tmp[0] = (use & 1u) != 0u ? lt_bval(s->b) : LT_V_NONE;
    tmp[1] = (use & 2u) != 0u ? lt_bval(s->b) : LT_V_NONE;

    for (uint32_t k = 0; k < r.nstep; k++) {
        lt_res_t rc = step(s, i, &lt_sass_lstep[r.step + k], (lt_itype_t)r.ity,
                           tmp, at, r.mod, &sd);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}

/* ---- iadd3: the carry-in and carry-out forms a rule cannot reach ---- */

/* per nak ir.rs OpIAdd3::fold */
static int32_t a3con(lt_slw_t *s, const lt_sinst_t *i, uint32_t k, int xf,
                     uint32_t at)
{
    int32_t r  = slotr(s, i, k, LT_IT_B32, at);
    int     ng = (i->src[k].neg != 0u);

    assert(s != NULL && i != NULL);
    assert(k < 3u);

    if (r == LT_V_NONE) return LT_V_NONE;
    if (ng) r = un(s, LT_IR_BNOT, LT_IT_B32, r, at);
    r = un(s, LT_IR_MOV, LT_IT_U64, r, at);
    if (ng && !xf) r = bin(s, LT_IR_IADD, LT_IT_U64, r, konst(s, 1, LT_IT_U64,
                                                              at), at);
    return r;
}

static int32_t a3cin(lt_slw_t *s, const lt_sinst_t *i, uint32_t pf, uint32_t nf,
                     uint32_t at)
{
    int32_t a[4];

    assert(s != NULL && i != NULL);
    assert(pf < (uint32_t)LT_SN_COUNT && nf < (uint32_t)LT_SN_COUNT);

    a[0] = lt_bval(s->b);
    a[1] = konst(s, 1, LT_IT_U64, at);
    a[2] = konst(s, 0, LT_IT_U64, at);
    a[3] = prd(s, (uint32_t)i->f[pf], (uint32_t)i->f[nf], at);
    return emit(s, LT_IR_SEL, LT_IT_U64, a, 4u, 0, at);
}

static lt_res_t a3cout(lt_slw_t *s, const lt_sinst_t *i, uint32_t fid,
                       int32_t sum, int64_t sh, uint32_t at)
{
    int32_t a[3];
    int32_t t;

    assert(s != NULL && i != NULL);
    assert(sh == 32 || sh == 33);

    t = bin(s, LT_IR_BSHR, LT_IT_U64, sum, konst(s, sh, LT_IT_U64, at), at);
    a[0] = lt_bval(s->b); a[1] = t; a[2] = konst(s, 0, LT_IT_U64, at);
    t = emit(s, LT_IR_CMP, LT_IT_U64, a, 3u, LT_CM_NE, at);
    return wback(s, i, fid, 0u, t, LT_IT_PRED, at);
}

static lt_res_t do_iadd3(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    char     mb[LT_MAX_SNAME];
    uint32_t c = xsrc(i);
    int      xf, po0, po1;
    int32_t  sum, d;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (smod(i, mb, (uint32_t)sizeof mb) != NULL) return genr(s, i, at);

    xf  = (c < 3u && i->src[c].abs != 0u);
    po0 = ((uint32_t)i->f[LT_SN_POV0] != S_PT);
    po1 = ((uint32_t)i->f[LT_SN_POV1] != S_PT);

    if (xf && (po0 || po1))
        return LT_WHY(LT_W_NOMOD, LT_EHOLE, lt_sfnm[LT_SN_POV0], at,
                      (uint32_t)i->f[LT_SN_POV0], S_PT);
    for (uint32_t k = 0; k < 3u; k++)
        if (i->src[k].abs != 0u && !(xf && k == c))
            return LT_WA(LT_W_NOSOURCE, LT_EHOLE, i->mnem, at);

    sum = a3con(s, i, 0u, xf, at);
    sum = bin(s, LT_IR_IADD, LT_IT_U64, sum, a3con(s, i, 1u, xf, at), at);
    sum = bin(s, LT_IR_IADD, LT_IT_U64, sum, a3con(s, i, 2u, xf, at), at);
    if (xf && !cidle(i, (uint32_t)LT_SN_X0, (uint32_t)LT_SN_XN0))
        sum = bin(s, LT_IR_IADD, LT_IT_U64, sum,
                  a3cin(s, i, (uint32_t)LT_SN_X0, (uint32_t)LT_SN_XN0, at), at);
    if (xf && !cidle(i, (uint32_t)LT_SN_X1, (uint32_t)LT_SN_XN1))
        sum = bin(s, LT_IR_IADD, LT_IT_U64, sum,
                  a3cin(s, i, (uint32_t)LT_SN_X1, (uint32_t)LT_SN_XN1, at), at);
    if (sum == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    d = un(s, LT_IR_MOV, LT_IT_U32, sum, at);
    if (wback(s, i, i->on[LT_SN_UDST] != 0u ? (uint32_t)LT_SN_UDST
                                            : (uint32_t)LT_SN_DST,
              0u, d, LT_IT_U32, at) != LT_OK) return LT_EHOLE;
    if (po0 && a3cout(s, i, LT_SN_POV0, sum, 32, at) != LT_OK) return LT_EHOLE;
    if (po1 && a3cout(s, i, LT_SN_POV1, sum, 33, at) != LT_OK) return LT_EHOLE;
    return LT_OK;
}

static lt_res_t body(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (i->on[LT_SN_SETOP] != 0u && i->f[LT_SN_SETOP] >= 3u)
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_SETOP], at,
                      (uint32_t)i->f[LT_SN_SETOP], 0u);
    if (strcmp(i->mnem, "s2r") == 0 || strcmp(i->mnem, "cs2r") == 0
        || strcmp(i->mnem, "us2r") == 0)
        return wellf(i, NULL, at) ? do_s2r(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "p2r") == 0)
        return wellf(i, NULL, at) ? do_p2r(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "imad64") == 0 || strcmp(i->mnem, "uimad64") == 0)
        return wellf(i, NULL, at) ? do_wide(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "imadhi") == 0)
        return wellf(i, NULL, at) ? do_mhi(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "prmt") == 0 || strcmp(i->mnem, "uprmt") == 0)
        return wellf(i, NULL, at) ? do_prmt(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "shfl") == 0)
        return wellf(i, NULL, at) ? do_shfl(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "hmma") == 0)
        return wellf(i, NULL, at) ? do_hmma(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "imma") == 0)
        return wellf(i, NULL, at) ? do_imma(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "ldsm") == 0)
        return wellf(i, NULL, at) ? do_ldsm(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "movm") == 0)
        return wellf(i, NULL, at) ? do_movm(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "iadd3") == 0 || strcmp(i->mnem, "uiadd3") == 0)
        return do_iadd3(s, i, at);
    if (strcmp(i->mnem, "ldgsts") == 0)
        return wellf(i, NULL, at) ? do_ldsts(s, i, at) : LT_EHOLE;
    if (leac(i))
        return wellf(i, NULL, at) ? do_lea(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "lop3") == 0 || strcmp(i->mnem, "ulop3") == 0)
        return wellf(i, NULL, at) ? do_lop3(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "plop3") == 0)
        return wellf(i, NULL, at) ? do_plop3(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "shf") == 0 || strcmp(i->mnem, "ushf") == 0)
        return wellf(i, NULL, at) ? do_shf(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "idp4") == 0)
        return wellf(i, NULL, at) ? do_idp4(s, i, at) : LT_EHOLE;
    if (convmn(i->mnem)) return do_conv(s, i, at);
    if (strcmp(i->mnem, "f2fp") == 0)
        return wellf(i, NULL, at) ? do_f2fp(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "uldc") == 0)
        return wellf(i, NULL, at) ? do_uldc(s, i, at) : LT_EHOLE;
    if (lateop(i))
        return wellf(i, NULL, at) ? do_late(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "fdivchk") == 0)
        return wellf(i, NULL, at) ? do_fchk(s, i, at) : LT_EHOLE;
    if (strcmp(i->mnem, "b2r") == 0 && i->f[LT_SN_DST] != S_RZ)
        return LT_WA(LT_W_NONAME, LT_EHOLE, i->mnem, at);
    if (strcmp(i->mnem, "call") == 0) return do_call(s, i, at);
    if (strcmp(i->mnem, "ret") == 0)  return do_ret(s, i, at);

    return genr(s, i, at);
}

/* ---- Entry points ---- */

void
lt_slini(lt_slw_t *s, lt_blk_t *b, lt_vmap_t *vm, lt_stgt_t sm,
         const lt_skd_t *kd)
{
    assert(s != NULL && b != NULL);
    assert(vm != NULL);

    memset(s, 0, sizeof *s);
    s->b   = b;
    s->vm  = vm;
    s->sm  = sm;
    s->kd  = kd;
    s->nfn = 1u;
    b->wave = 32u;
    if (kd != NULL) { b->lmem = kd->lmem; b->smem = kd->smem; }
}

static int isterm(const lt_sinst_t *i)
{
    const lt_lrule_t *r;
    char              mb[LT_MAX_SNAME];

    assert(i != NULL);
    assert(i->mnem != NULL);

    if (strcmp(i->mnem, "call") == 0 || strcmp(i->mnem, "ret") == 0) return 1;
    r = rulof(i, smod(i, mb, (uint32_t)sizeof mb));
    if (r == NULL || r->nstep == 0u) return 1;
    return (lt_ir_ops[lt_sass_lstep[r->step].op].flags & LT_IF_TERM) != 0u;
}

static lt_res_t pskip(lt_slw_t *s, const lt_sinst_t *i, uint32_t p,
                      uint32_t n, uint32_t at, int32_t *lb)
{
    int32_t a[2];

    assert(s != NULL && i != NULL);
    assert(lb != NULL);

    *lb  = lget(s, 'S', s->cur, at);
    a[0] = prd(s, p, n ^ 1u, at);
    a[1] = *lb;
    if (a[0] == LT_V_NONE || *lb == LT_L_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    return lt_bemit(s->b, LT_IR_BRC, LT_IT_PRED, a, 2u, 0, at) != LT_OK
         ? LT_EFULL : LT_OK;
}

static lt_res_t pnarr(lt_slw_t *s, const lt_sinst_t *i, uint32_t p,
                      uint32_t n, uint32_t at)
{
    int32_t g = prd(s, p, n, at);

    assert(s != NULL && i != NULL);
    assert(p < 8u);

    if (g == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    if (lt_bemit(s->b, LT_IR_PUSHEXEC, LT_IT_NONE, NULL, 0u, 0, at) != LT_OK)
        return LT_EFULL;
    return lt_bemit(s->b, LT_IR_ANDEXEC, LT_IT_PRED, &g, 1u, 0, at) != LT_OK
         ? LT_EFULL : LT_OK;
}

lt_res_t
lt_slem(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t p, n;
    int32_t  lb = LT_L_NONE;
    int      nr = 0;
    lt_res_t rc;

    assert(s != NULL && i != NULL);
    assert(s->b != NULL && s->vm != NULL);

    if (i->mnem == NULL) return LT_EBAD;
    p = (uint32_t)i->f[LT_SN_PRED];
    n = (uint32_t)i->f[LT_SN_PNOT];
    if (p >= 8u) return LT_EBAD;
    if (p == S_PT && n != 0u) return LT_OK;
    s->uni = i->mnem[0] == 'u';
    if (bradv(i)) return do_bradv(s, i, at);

    if (p != S_PT) {
        nr = !isterm(i);
        rc = nr ? pnarr(s, i, p, n, at) : pskip(s, i, p, n, at, &lb);
        if (rc != LT_OK) return rc;
    }

    rc = body(s, i, at);
    if (rc != LT_OK) return rc;
    if (nr != 0)
        return lt_bemit(s->b, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, at);
    if (lb == LT_L_NONE) return LT_OK;
    return lput(s, 'S', s->cur, at);
}

lt_res_t
lt_slpre(lt_slw_t *s)
{
    int32_t a[2];

    assert(s != NULL);
    assert(s->b != NULL);

    a[0] = lt_vget(s->vm, s->b, "cb", 2u);
    a[1] = konst(s, 0, LT_IT_U32, 0u);
    return emit(s, LT_IR_ARG, LT_IT_U64, a, 2u, 0, 0u) == LT_V_NONE
         ? LT_EFULL : LT_OK;
}

/* ---- Kernel walk ---- */

static lt_res_t note(lt_slw_t *s, const lt_sinst_t *i, uint32_t at,
                     uint32_t size)
{
    int64_t t = btgt(i, at);

    assert(s != NULL && i != NULL);
    assert(at < size);

    if (lt_xtchk(t, size, (uint32_t)S_ISTEP) != LT_XT_OK)
        return LT_WHY(LT_W_BADBR, LT_EBAD, i->mnem, at, (uint32_t)t, size);
    if (lt_xthas(&s->tg, (uint32_t)t)) return LT_OK;
    if (lt_xtadd(&s->tg, (uint32_t)t) != LT_XT_OK) return LT_EFULL;
    return label(s, i, at) == LT_L_NONE ? LT_EFULL : LT_OK;
}

static lt_res_t place(lt_slw_t *s, uint32_t at)
{
    assert(s != NULL);
    assert(lt_xthas(&s->tg, at));

    return lput(s, 'L', s->cur, at);
}

/* ---- Which functions the kernel reaches ---- */

static uint32_t fnfind(const lt_slw_t *s, uint32_t sym)
{
    assert(s != NULL);
    assert(s->nfn <= LT_MAX_SFN);

    for (uint32_t k = 0; k < s->nfn; k++)
        if (s->fn[k].sym == sym) return k;
    return s->nfn;
}

static lt_res_t fnsym(lt_slw_t *s, uint32_t sym, uint32_t at, uint32_t *out)
{
    lt_sfn_t f;
    lt_res_t rc;

    assert(s != NULL && out != NULL);
    assert(s->img != NULL);

    rc = lt_scal(&f, s->img, sym);
    if (rc != LT_OK) return rc;

    *out = fnfind(s, f.sym);
    if (*out < s->nfn) return LT_OK;
    if (s->nfn >= LT_MAX_SFN)
        return LT_WHY(LT_W_TOOFUNC, LT_EFULL, NULL, at, s->nfn, LT_MAX_SFN);
    s->fn[s->nfn++] = f;
    return LT_OK;
}

static lt_res_t callee(lt_slw_t *s, uint32_t off, uint32_t at, uint32_t *out)
{
    int32_t r;

    assert(s != NULL && out != NULL);
    assert(s->img != NULL);

    r = lt_relat(s->img, s->fn[s->cur].sect, off, 0);
    if (r < 0) return LT_WHY(LT_W_NOCALLEE, LT_EHOLE, NULL, at, off, 0u);
    if (s->img->rels[r].type != S_RCALL)
        return LT_WHY(LT_W_NOCALLEE, LT_EHOLE, NULL, at,
                      s->img->rels[r].type, S_RCALL);
    return fnsym(s, s->img->rels[r].sym, at, out);
}

/* ---- A call through a register the constant bank filled ---- */

static int wordat(const lt_slw_t *s, uint32_t at, lt_sinst_t *i)
{
    const lt_sfn_t *fn = &s->fn[s->cur];
    uint64_t        lo, hi;

    assert(s != NULL && i != NULL);
    assert(at + S_ISTEP <= fn->size);

    memcpy(&lo, fn->p + at, 8u);
    memcpy(&hi, fn->p + at + 8u, 8u);
    return lt_sdec(i, lo, hi, s->sm) == LT_OK && i->mnem != NULL;
}

static int32_t lastw(const lt_slw_t *s, uint32_t reg, uint32_t at,
                     lt_sinst_t *i)
{
    assert(s != NULL && i != NULL);
    assert((at & 15u) == 0u);

    for (uint32_t k = at; k >= S_ISTEP; k -= S_ISTEP) {
        uint64_t d;

        if (!wordat(s, k - S_ISTEP, i)) return -1;
        if (i->on[LT_SN_DST] == 0u) continue;
        d = i->f[LT_SN_DST];
        if (d == reg) return (int32_t)(k - S_ISTEP);
        if (d + 1u == reg || d == (uint64_t)reg + 1u) return -1;
    }
    return -1;
}

static int landed(const lt_slw_t *s, uint32_t lo, uint32_t hi)
{
    const lt_sfn_t *fn = &s->fn[s->cur];
    lt_sinst_t      i;

    assert(s != NULL);
    assert(lo <= hi);

    for (uint32_t at = 0; at < fn->size; at += S_ISTEP) {
        int64_t t;

        if (!wordat(s, at, &i) || (i.flags & LT_SF_REL) == 0u) continue;
        t = btgt(&i, at);
        if (t > (int64_t)lo && t <= (int64_t)hi) return 1;
    }
    return 0;
}

static int32_t banksec(const lt_slw_t *s, uint32_t bank)
{
    const lt_img_t *img = s->img;
    const char     *kn;
    char            nm[24];
    int             n = snprintf(nm, sizeof nm, ".nv.constant%u", bank);

    assert(s != NULL && img != NULL);
    assert(s->fn[0].sym < img->nsym);

    if (n <= 0 || (size_t)n >= sizeof nm) return -1;
    kn = lt_ynam(img, &img->syms[s->fn[0].sym]);
    for (uint32_t k = 0; k < img->nsect && k < LT_MAX_SECT; k++) {
        const char *x = lt_snam(img, &img->sects[k]);

        if (strncmp(x, nm, (size_t)n) != 0) continue;
        if (x[n] == '\0' || (x[n] == '.' && strcmp(x + n + 1, kn) == 0))
            return (int32_t)k;
    }
    return -1;
}

static int64_t implic(const lt_img_t *img, int32_t sec, uint32_t off)
{
    const lt_sect_t *b = &img->sects[sec];
    uint64_t         v = 0u;

    assert(img != NULL);
    assert(sec >= 0);

    if (b->type == 8u) return 0;
    if (b->off > img->size || off > b->size || b->size - off < 8u
        || img->size - b->off < b->size)
        return -1;
    memcpy(&v, img->data + b->off + off, 8u);
    return (int64_t)v;
}

static lt_res_t bankfn(lt_slw_t *s, int32_t sec, uint32_t off, uint32_t at,
                       uint32_t *out)
{
    const lt_img_t *img = s->img;
    const lt_rel_t *e;
    const char     *nm;
    int32_t         r;

    assert(s != NULL && out != NULL);
    assert(img != NULL);

    r = (sec < 0) ? -1 : lt_relat(img, (uint64_t)sec, off, 0);
    if (r < 0) return LT_WHY(LT_W_NOCALLEE, LT_EHOLE, "call", at, off, 0u);
    e = &img->rels[r];
    if (e->type != S_RABS || e->add != 0 || implic(img, sec, off) != 0)
        return LT_WHY(LT_W_NOCALLEE, LT_EHOLE, "call", at, e->type, S_RABS);

    nm = lt_ynam(img, &img->syms[e->sym]);
    if (img->syms[e->sym].sect != 0u) return fnsym(s, e->sym, at, out);
    /* per cuda-ext Device-Side printf */
    if (strcmp(nm, "vprintf") == 0) { *out = S_PRNT; return LT_OK; }
    return LT_WA(LT_W_NOCALLEE, LT_EHOLE, nm, at);
}

static uint32_t konsrc(const lt_sinst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    if (strcmp(i->mnem, "mov") != 0) return 3u;
    for (uint32_t k = 0; k < 3u; k++)
        if (i->src[k].kind == LT_SK_IMM) return k;
    return 3u;
}

static lt_res_t bankcl(lt_slw_t *s, const lt_sinst_t *c, uint32_t at,
                       uint32_t *out)
{
    lt_sinst_t i;
    int32_t    d, m, sec;
    uint32_t   off, ra, k;

    assert(s != NULL && c != NULL && out != NULL);
    assert((at & 15u) == 0u);

    d = (c->src[0].kind == LT_SK_REG) ? lastw(s, c->src[0].reg, at, &i) : -1;
    if (d < 0 || strcmp(i.mnem, "ldc") != 0 || i.on[LT_SN_RA] == 0u
        || i.f[LT_SN_TY] != 5u || landed(s, (uint32_t)d, at))
        return LT_WHY(LT_W_INDCALL, LT_EHOLE, c->mnem, at, c->form,
                      (uint32_t)LT_SK_IMM);

    off = (uint32_t)i.f[LT_SN_CBO];
    sec = banksec(s, (uint32_t)i.f[LT_SN_CBI]);
    ra  = (uint32_t)i.f[LT_SN_RA];
    if (ra == S_RZ) return bankfn(s, sec, off, at, out);

    m = lastw(s, ra, (uint32_t)d, &i);
    k = (m < 0) ? 3u : konsrc(&i);
    if (k >= 3u || landed(s, (uint32_t)m, (uint32_t)d))
        return LT_WHY(LT_W_INDCALL, LT_EHOLE, c->mnem, at, c->form,
                      (uint32_t)LT_SK_IMM);
    return bankfn(s, sec, off + i.src[k].imm, at, out);
}

static lt_res_t site1(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t g = 0u;
    lt_res_t rc;

    assert(s != NULL && i != NULL);
    assert(s->cur < s->nfn);

    if (i->src[1].kind != LT_SK_IMM && s->img == NULL)
        return LT_WHY(LT_W_INDCALL, LT_EHOLE, i->mnem, at, i->form,
                      (uint32_t)LT_SK_IMM);
    if (s->img == NULL) return LT_WA(LT_W_NOIMAGE, LT_EHOLE, i->mnem, at);

    if (i->src[1].kind == LT_SK_IMM)
        rc = callee(s, s->fn[s->cur].base + at, at, &g);
    else
        rc = bankcl(s, i, at, &g);
    if (rc != LT_OK) return rc;
    if (s->nsite >= LT_MAX_SSITE)
        return LT_WHY(LT_W_TOOSITE, LT_EFULL, i->mnem, at, s->nsite,
                      LT_MAX_SSITE);

    s->site[s->nsite].caller = s->cur;
    s->site[s->nsite].callee = g;
    s->site[s->nsite].at     = at;
    s->nsite++;
    return LT_OK;
}

static lt_res_t discov(lt_slw_t *s, uint32_t f)
{
    const lt_sfn_t *fn = &s->fn[f];
    lt_sinst_t      i;

    assert(s != NULL);
    assert(f < s->nfn);

    s->cur = f;
    for (uint32_t at = 0; at < fn->size; at += S_ISTEP) {
        uint64_t lo, hi;
        lt_res_t rc;

        memcpy(&lo, fn->p + at, 8u);
        memcpy(&hi, fn->p + at + 8u, 8u);
        if (lt_sdec(&i, lo, hi, s->sm) != LT_OK) continue;
        if (i.mnem == NULL || strcmp(i.mnem, "call") != 0) continue;

        rc = site1(s, &i, at);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}

static lt_res_t acyclic(const lt_slw_t *s)
{
    uint64_t done = 0u;

    assert(s != NULL);
    assert(s->nfn <= LT_MAX_SFN);

    for (uint32_t pass = 0; pass < LT_MAX_SFN; pass++) {
        uint64_t was = done;

        for (uint32_t f = 0; f < s->nfn; f++) {
            int open = 0;

            if (((done >> f) & 1u) != 0u) continue;
            for (uint32_t k = 0; k < s->nsite; k++)
                if (s->site[k].caller == f && s->site[k].callee < s->nfn
                    && ((done >> s->site[k].callee) & 1u) == 0u) open = 1;
            if (!open) done |= 1ull << f;
        }
        if (done == was) break;
    }
    for (uint32_t f = 0; f < s->nfn; f++)
        if (((done >> f) & 1u) == 0u)
            return LT_WHY(LT_W_RECURSE, LT_EHOLE, NULL, 0u, s->fn[f].sym,
                          s->nfn);
    return LT_OK;
}

/* ---- Module scope data ---- */

static const char GLOB[] = ".nv.global";

static int isgsec(const lt_img_t *img, uint32_t k)
{
    assert(img != NULL);
    assert(k < LT_MAX_SECT);

    return strncmp(lt_snam(img, &img->sects[k]), GLOB, sizeof GLOB - 1u) == 0;
}

static uint64_t goff(const lt_img_t *img, uint32_t sect)
{
    uint64_t at = 0u;

    assert(img != NULL);
    assert(img->nsect <= LT_MAX_SECT);

    for (uint32_t k = 0; k < img->nsect && k < LT_MAX_SECT && k < sect; k++)
        if (isgsec(img, k)) at = (at + img->sects[k].size + 7u) & ~7ull;
    return at;
}

static lt_res_t glay(lt_slw_t *s)
{
    const lt_img_t *img = s->img;

    assert(s != NULL);
    assert(s->b != NULL);

    if (img == NULL) return LT_OK;
    for (uint32_t k = 0; k < img->nsect && k < LT_MAX_SECT; k++) {
        const lt_sect_t *c = &img->sects[k];
        uint64_t         at;

        if (!isgsec(img, k)) continue;
        at = goff(img, k);
        if (c->size > LT_MAX_GDAT || at > (uint64_t)LT_MAX_GDAT - c->size)
            return LT_WHY(LT_W_NOADDR, LT_EHOLE, lt_snam(img, c), 0u,
                          (uint32_t)at, (uint32_t)c->size);
        if (c->type != S_NOBITS) {
            if (c->off > img->size || c->size > img->size - c->off)
                return LT_W0(LT_W_SECTRUNC, LT_ETRUNC);
            memcpy(s->b->gdat + at, img->data + c->off, (size_t)c->size);
        }
        if (at + c->size > s->b->gmem) s->b->gmem = (uint32_t)(at + c->size);
    }
    return LT_OK;
}

/* ---- A constant bank the module lays out ---- */

static const lt_scbk_t *cblay(lt_slw_t *s, uint32_t bank, uint32_t line)
{
    const lt_img_t  *img = s->img;
    const lt_sect_t *c;
    lt_scbk_t       *k = &s->cbk[bank];
    int32_t          sec;
    uint32_t         at;

    assert(s != NULL && img != NULL);
    assert(bank < LT_MAX_SCBK);

    if (k->sect != 0u) return k;
    sec = banksec(s, bank);
    if (sec <= 0) {
        lt_wput(LT_W_CBBANK, LT_EHOLE, NULL, line, bank, s->kd->cbank);
        return NULL;
    }

    c  = &img->sects[sec];
    at = (s->b->gmem + 7u) & ~7u;
    if (c->size > LT_MAX_GDAT || at > LT_MAX_GDAT - (uint32_t)c->size) {
        lt_wput(LT_W_NOADDR, LT_EHOLE, lt_snam(img, c), line, at,
                (uint32_t)c->size);
        return NULL;
    }
    if (c->type != S_NOBITS) {
        if (c->off > img->size || c->size > img->size - c->off) {
            lt_wput(LT_W_SECTRUNC, LT_ETRUNC, lt_snam(img, c), line, 0u, 0u);
            return NULL;
        }
        memcpy(s->b->gdat + at, img->data + c->off, (size_t)c->size);
    }
    if (at + (uint32_t)c->size > s->b->gmem)
        s->b->gmem = at + (uint32_t)c->size;

    k->at   = at;
    k->size = (uint32_t)c->size;
    k->sect = (uint32_t)sec;
    return k;
}

static int32_t cbrat(const lt_img_t *img, uint32_t sec, uint32_t off,
                     uint32_t n)
{
    assert(img != NULL);
    assert(img->nrel <= LT_MAX_REL);

    for (uint32_t k = 0; k < img->nrel; k++) {
        const lt_rel_t *e = &img->rels[k];

        if (e->sect != (uint64_t)sec) continue;
        if (e->off < (uint64_t)off + n && (uint64_t)off < e->off + S_RABSW)
            return (int32_t)k;
    }
    return -1;
}

static int32_t cbsym(lt_slw_t *s, const lt_rel_t *e, uint32_t off,
                     lt_itype_t ty, uint32_t line)
{
    const lt_img_t *img = s->img;
    const lt_sym_t *y;
    uint32_t        w = (lt_itbits(ty) + 7u) / 8u;
    int32_t         a[1];
    int32_t         v;
    int             fits;

    assert(s != NULL && e != NULL);
    assert(img != NULL);

    if (e->type != S_RABS || e->sym >= img->nsym) {
        lt_wput(LT_W_NORELOC, LT_EHOLE, NULL, line, e->type, S_RABS);
        return LT_V_NONE;
    }
    fits = ((uint64_t)off == e->off && (w == 4u || w == S_RABSW))
        || ((uint64_t)off == e->off + 4u && w == 4u);
    if (!fits) {
        lt_wput(LT_W_NORELOC, LT_EHOLE, NULL, line, off, w);
        return LT_V_NONE;
    }

    y = &img->syms[e->sym];
    /* per cuda-ext Device-Side printf */
    if (y->sect == 0u && strcmp(lt_ynam(img, y), "vprintf") == 0)
        return konst(s, 0, ty, line);
    if (y->sect == 0u || y->sect >= img->nsect || y->sect >= LT_MAX_SECT
        || !isgsec(img, y->sect)) {
        lt_wput(LT_W_NOADDR, LT_EHOLE, lt_ynam(img, y), line, e->sym, y->sect);
        return LT_V_NONE;
    }

    a[0] = lt_bval(s->b);
    v = emit(s, LT_IR_SREG, LT_IT_U64, a, 1u, (int64_t)LT_SR_GMEM, line);
    v = bin(s, LT_IR_IADD, LT_IT_U64, v,
            konst(s, (int64_t)(goff(img, y->sect) + y->val + (uint64_t)e->add),
                  LT_IT_U64, line), line);
    if ((uint64_t)off == e->off + 4u)
        v = bin(s, LT_IR_BSHR, LT_IT_U64, v, konst(s, 32, LT_IT_U64, line),
                line);
    return un(s, LT_IR_MOV, ty, v, line);
}

static int32_t cbmod(lt_slw_t *s, uint32_t bank, uint32_t off, lt_itype_t ty,
                     uint32_t line)
{
    const lt_scbk_t *k;
    uint32_t         w = (lt_itbits(ty) + 7u) / 8u;
    int32_t          a[3];
    int32_t          r, v;

    assert(s != NULL && s->kd != NULL);
    assert(w <= S_RABSW);

    if (bank >= LT_MAX_SCBK || s->img == NULL) {
        lt_wput(LT_W_CBBANK, LT_EHOLE, NULL, line, bank, s->kd->cbank);
        return LT_V_NONE;
    }
    k = cblay(s, bank, line);
    if (k == NULL) return LT_V_NONE;
    if (off > k->size || w > k->size - off) {
        lt_wput(LT_W_CBRANGE, LT_EHOLE, NULL, line, off, k->size);
        return LT_V_NONE;
    }

    r = cbrat(s->img, k->sect, off, w);
    if (r >= 0) return cbsym(s, &s->img->rels[r], off, ty, line);

    a[0] = lt_bval(s->b);
    v = emit(s, LT_IR_SREG, LT_IT_U64, a, 1u, (int64_t)LT_SR_GMEM, line);
    a[0] = lt_bval(s->b);
    a[1] = v;
    a[2] = konst(s, (int64_t)(k->at + off), LT_IT_U64, line);
    return emit(s, LT_IR_LOAD, ty, a, 3u, 0, line);
}

/* ---- ldc ---- */

static int32_t cbidx(lt_slw_t *s, const lt_sinst_t *i, lt_itype_t ty,
                     uint32_t at)
{
    const lt_scbk_t *k;
    uint32_t         bank = (uint32_t)i->f[LT_SN_CBI];
    uint32_t         off  = (uint32_t)i->f[LT_SN_CBO];
    int32_t          a[3];
    int32_t          x, g;

    assert(s != NULL && i != NULL);
    assert(i->on[LT_SN_RA] != 0u);

    if (s->kd == NULL || s->img == NULL || bank >= LT_MAX_SCBK
        || bank == s->kd->cbank) {
        lt_wput(LT_W_CBBANK, LT_EHOLE, NULL, at, bank, 0u);
        return LT_V_NONE;
    }
    k = cblay(s, bank, at);
    if (k == NULL) return LT_V_NONE;
    if (off >= k->size) {
        lt_wput(LT_W_CBRANGE, LT_EHOLE, NULL, at, off, k->size);
        return LT_V_NONE;
    }
    if (cbrat(s->img, k->sect, 0u, k->size) >= 0) {
        lt_wput(LT_W_NORELOC, LT_EHOLE, i->mnem, at, bank, 0u);
        return LT_V_NONE;
    }

    /* per nak ir.rs:6527 */
    x = un(s, LT_IR_MOV, LT_IT_U64,
           reg(s, (uint32_t)i->f[LT_SN_RA], LT_IT_U32, at), at);
    x = bin(s, LT_IR_IADD, LT_IT_U64, x,
            konst(s, (int64_t)(k->at + off), LT_IT_U64, at), at);
    a[0] = lt_bval(s->b);
    g = emit(s, LT_IR_SREG, LT_IT_U64, a, 1u, (int64_t)LT_SR_GMEM, at);
    a[0] = lt_bval(s->b);
    a[1] = g;
    a[2] = x;
    return emit(s, LT_IR_LOAD, ty, a, 3u, 0, at);
}

static int kidx(const lt_slw_t *s, uint32_t ra, uint32_t at, uint32_t *out)
{
    lt_sinst_t m;
    int32_t    d;
    uint32_t   k;

    assert(s != NULL && out != NULL);
    assert((at & 15u) == 0u);

    d = lastw(s, ra, at, &m);
    k = (d < 0) ? 3u : konsrc(&m);
    if (k >= 3u || m.f[LT_SN_PRED] != S_PT || m.f[LT_SN_PNOT] != 0u
        || landed(s, (uint32_t)d, at))
        return 0;
    *out = (uint32_t)m.src[k].imm;
    return 1;
}

static lt_res_t do_ldc(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    lt_itype_t t;
    uint32_t   ko = 0u;
    int32_t    v;

    assert(s != NULL && i != NULL);
    assert(i->on[LT_SN_RA] != 0u);

    if (i->f[LT_SN_TY] >= 6u) return LT_WA(LT_W_WIDE128, LT_EHOLE, i->mnem, at);
    t = (lt_itype_t)CTY[i->f[LT_SN_TY]];

    if ((uint32_t)i->f[LT_SN_RA] == S_RZ)
        v = cbnk(s, (uint32_t)i->f[LT_SN_CBI], (uint32_t)i->f[LT_SN_CBO], t,
                 at);
    else if (kidx(s, (uint32_t)i->f[LT_SN_RA], at, &ko))
        v = cbnk(s, (uint32_t)i->f[LT_SN_CBI],
                 (uint32_t)i->f[LT_SN_CBO] + ko, t, at);
    else
        v = cbidx(s, i, t, at);
    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    return wback(s, i, LT_SN_DST, 0u, v, t, at);
}

/* ---- brx ---- */

#define S_MAXJT 64u

static int32_t jtsrc(const lt_slw_t *s, uint32_t ra, uint32_t at,
                     lt_sinst_t *l)
{
    assert(s != NULL && l != NULL);
    assert((at & 15u) == 0u);

    for (uint32_t k = at; k >= S_ISTEP; k -= S_ISTEP) {
        uint64_t d;

        if (!wordat(s, k - S_ISTEP, l)) return -1;
        if (l->on[LT_SN_DST] == 0u) continue;
        d = l->f[LT_SN_DST];
        if (d < ra && ra - d < 4u) return -1;
        if (d != ra) continue;
        /* per probe obj/gnow/ggml-cuda-0045.cubin */
        if (strcmp(l->mnem, "ldc") != 0 || l->on[LT_SN_RA] == 0u
            || l->f[LT_SN_TY] != 4u || l->f[LT_SN_LMOD] != 0u
            || l->f[LT_SN_PRED] != S_PT || l->f[LT_SN_PNOT] != 0u)
            return -1;
        return landed(s, k - S_ISTEP, at) ? -1 : (int32_t)(k - S_ISTEP);
    }
    return -1;
}

static uint32_t jtget(const lt_slw_t *s, const lt_sinst_t *l, uint32_t *tg)
{
    const lt_sfn_t  *fn = &s->fn[s->cur];
    const lt_sect_t *c;
    int32_t          sec;
    uint32_t         n = 0u;

    assert(s != NULL && l != NULL && tg != NULL);
    assert(s->cur < LT_MAX_SFN);

    if (s->img == NULL || s->kd == NULL) return 0u;
    if ((uint32_t)l->f[LT_SN_CBI] == s->kd->cbank) return 0u;
    sec = banksec(s, (uint32_t)l->f[LT_SN_CBI]);
    if (sec <= 0) return 0u;
    c = &s->img->sects[sec];
    if (c->type == S_NOBITS || c->off > s->img->size
        || c->size > s->img->size - c->off || c->size > LT_MAX_GDAT)
        return 0u;
    if (cbrat(s->img, (uint32_t)sec, 0u, (uint32_t)c->size) >= 0) return 0u;

    for (uint64_t o = l->f[LT_SN_CBO]; o + 4u <= c->size; o += 4u) {
        uint32_t v, k;

        memcpy(&v, s->img->data + c->off + o, 4u);
        if (v < fn->base || v - fn->base >= fn->size) continue;
        v -= fn->base;
        if ((v & 15u) != 0u) continue;
        for (k = 0; k < n && tg[k] != v; k++) { }
        if (k < n) continue;
        if (n >= S_MAXJT) return S_MAXJT + 1u;
        tg[n++] = v;
    }
    return n;
}

static lt_res_t jtnote(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t   tg[S_MAXJT];
    lt_sinst_t l;
    uint32_t   n;

    assert(s != NULL && i != NULL);
    assert(s->cur < s->nfn);

    if (jtsrc(s, (uint32_t)i->f[LT_SN_RA], at, &l) < 0) return LT_OK;
    n = jtget(s, &l, tg);
    if (n > S_MAXJT) return LT_OK;
    for (uint32_t k = 0; k < n; k++) {
        if (lt_xthas(&s->tg, tg[k])) continue;
        if (lt_xtadd(&s->tg, tg[k]) != LT_XT_OK) return LT_EFULL;
        if (lget(s, 'L', s->cur, tg[k]) == LT_L_NONE) return LT_EFULL;
    }
    return LT_OK;
}

static lt_res_t jtarm(lt_slw_t *s, int32_t v, uint32_t t, uint32_t at)
{
    int32_t c[3], a[2];

    assert(s != NULL);
    assert(s->cur < s->nfn);

    c[0] = lt_bval(s->b);
    c[1] = v;
    c[2] = konst(s, (int64_t)((uint64_t)t + s->fn[s->cur].base), LT_IT_U64,
                 at);
    a[0] = c[0];
    a[1] = lget(s, 'L', s->cur, t);
    if (c[0] == LT_V_NONE || c[2] == LT_V_NONE || a[1] == LT_L_NONE)
        return LT_EFULL;
    if (lt_bemit(s->b, LT_IR_CMP, LT_IT_U64, c, 3u, LT_CM_EQ, at) != LT_OK)
        return LT_EFULL;
    return lt_bemit(s->b, LT_IR_BRC, LT_IT_NONE, a, 2u, 0, at);
}

static lt_res_t do_brx(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t   tg[S_MAXJT];
    uint32_t   ra = (uint32_t)i->f[LT_SN_RA];
    lt_sinst_t l;
    uint32_t   n;
    int32_t    d, v;

    assert(s != NULL && i != NULL);
    assert(s->cur < s->nfn);

    d = jtsrc(s, ra, at, &l);
    if (d < 0) return LT_WA(LT_W_NOSOURCE, LT_EHOLE, i->mnem, at);
    for (uint32_t k = (uint32_t)d + S_ISTEP; k <= at; k += S_ISTEP)
        if (lt_xthas(&s->tg, k))
            return LT_WA(LT_W_NOSOURCE, LT_EHOLE, i->mnem, at);
    n = jtget(s, &l, tg);
    if (n == 0u || n > S_MAXJT)
        return LT_WHY(LT_W_NOSOURCE, LT_EHOLE, i->mnem, at, n, S_MAXJT);

    v = reg(s, ra, LT_IT_U64, at);
    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    for (uint32_t k = 0; k < n; k++) {
        lt_res_t rc = jtarm(s, v, tg[k], at);

        if (rc != LT_OK) return rc;
    }
    return lt_bemit(s->b, LT_IR_TRAP, LT_IT_NONE, NULL, 0u, 0, at);
}

/* ---- sgxt ---- */

static lt_res_t do_sgxt(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int     sgn = (i->f[LT_SN_SGN] != 0u);
    int32_t a[4];
    int32_t x, n, c, r, z;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    x = slotv(s, i, 0u, LT_IT_U32, at);
    n = slotv(s, i, 1u, LT_IT_U32, at);
    if (x == LT_V_NONE || n == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    /* per nak ir.rs:5210 */
    c = bin(s, LT_IR_IMIN, LT_IT_U32, n, konst(s, 32, LT_IT_U32, at), at);
    c = bin(s, LT_IR_ISUB, LT_IT_U32, konst(s, 32, LT_IT_U32, at), c, at);
    c = bin(s, LT_IR_BAND, LT_IT_U32, c, konst(s, 31, LT_IT_U32, at), at);
    r = bin(s, LT_IR_BSHL, LT_IT_U32, x, c, at);
    r = bin(s, sgn ? LT_IR_BSAR : LT_IR_BSHR, sgn ? LT_IT_I32 : LT_IT_U32, r,
            c, at);

    a[0] = lt_bval(s->b); a[1] = n; a[2] = konst(s, 0, LT_IT_U32, at);
    z = emit(s, LT_IR_CMP, LT_IT_U32, a, 3u, LT_CM_EQ, at);
    a[0] = lt_bval(s->b); a[1] = konst(s, 0, LT_IT_U32, at); a[2] = r;
    a[3] = z;
    r = emit(s, LT_IR_SEL, LT_IT_U32, a, 4u, 0, at);
    return wback(s, i, LT_SN_DST, 0u, r, LT_IT_U32, at);
}

/* ---- vote ---- */

static lt_res_t do_vote(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t vop = (uint32_t)i->f[LT_SN_VOP];
    int      u   = (i->mnem[4] == 'u');
    int32_t  a[2];
    int32_t  p, v;

    assert(s != NULL && i != NULL);
    assert(vop < 4u);

    if (vop == 3u)
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_VOP], at, vop,
                      0u);
    p = prd(s, (uint32_t)i->f[LT_SN_PS], (uint32_t)i->f[LT_SN_PN], at);
    a[0] = lt_bval(s->b); a[1] = p;
    v = emit(s, LT_IR_BALLOT, LT_IT_B32, a, 2u, 0, at);
    if (wback(s, i, u ? LT_SN_UDST : LT_SN_DST, 0u, v, LT_IT_B32, at) != LT_OK)
        return LT_EHOLE;

    /* per nak sm70_encode.rs:4480 */
    a[0] = lt_bval(s->b); a[1] = p;
    v = emit(s, vop == 1u ? LT_IR_VANY : LT_IR_VALL, LT_IT_PRED, a, 2u, 0,
             at);
    if (vop == 2u) {
        int32_t y;

        a[0] = lt_bval(s->b); a[1] = p;
        y = emit(s, LT_IR_VANY, LT_IT_PRED, a, 2u, 0, at);
        v = bin(s, LT_IR_BOR, LT_IT_PRED, v,
                un(s, LT_IR_BNOT, LT_IT_PRED, y, at), at);
    }
    if (!u) return wback(s, i, LT_SN_PD, 0u, v, LT_IT_PRED, at);
    /* per probe obj/sprobe/voteu.bin */
    a[0] = named(s, "up", (uint32_t)i->f[LT_SN_PD]); a[1] = v;
    return emit(s, LT_IR_MOV, LT_IT_U32, a, 2u, 0, at) == LT_V_NONE ? LT_EFULL
                                                                    : LT_OK;
}

/* ---- What the card was asked ---- */

static lt_res_t do_r2p(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t m;
    int32_t  v;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (i->src[1].kind != LT_SK_IMM)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    m = (uint32_t)i->src[1].imm;
    v = slotv(s, i, 0u, LT_IT_U32, at);
    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);

    /* per probe obj/sprobe/r2p.bin */
    for (uint32_t k = 0; k < S_PT; k++) {
        int32_t a[3], d[2];

        if ((m & (1u << k)) == 0u) continue;
        a[0] = lt_bval(s->b);
        a[1] = bin(s, LT_IR_BAND, LT_IT_U32, v,
                   konst(s, (int64_t)1 << k, LT_IT_U32, at), at);
        a[2] = konst(s, 0, LT_IT_U32, at);
        d[1] = emit(s, LT_IR_CMP, LT_IT_U32, a, 3u, LT_CM_NE, at);
        d[0] = named(s, "p", k);
        if (emit(s, LT_IR_MOV, LT_IT_U32, d, 2u, 0, at) == LT_V_NONE)
            return LT_EFULL;
    }
    return LT_OK;
}

static lt_res_t do_fmulp(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t p = (uint32_t)i->f[LT_SN_PDIV];
    uint32_t r = (uint32_t)i->f[LT_SN_RND];
    int      z = (i->f[LT_SN_FTZ] != 0u);
    int32_t  x, y, v;

    assert(s != NULL && i != NULL);
    assert(p != 4u);

    /* per probe obj/sprobe/pdiv.bin */
    if (p == 0u || p >= 8u || r >= 4u || i->f[LT_SN_DNZ] != 0u)
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_PDIV], at, p, 4u);
    x = slotv(s, i, 0u, LT_IT_F32, at);
    y = slotv(s, i, 1u, LT_IT_F32, at);
    if (x == LT_V_NONE || y == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    if (z) x = un(s, LT_IR_FFTZ, LT_IT_F32, x, at);
    if (z) y = un(s, LT_IR_FFTZ, LT_IT_F32, y, at);
    x = cvtr(s, LT_IT_F64, LT_IT_F32, x, (uint32_t)LT_RM_RNE, at);
    y = cvtr(s, LT_IT_F64, LT_IT_F32, y, (uint32_t)LT_RM_RNE, at);
    v = bin(s, LT_IR_FMUL, LT_IT_F64, x, y, at);
    v = bin(s, LT_IR_FMUL, LT_IT_F64, v,
            konst(s, (int64_t)(1019u + p) << 52, LT_IT_F64, at), at);
    v = cvtr(s, LT_IT_F32, LT_IT_F64, v, RMAP[r], at);
    if (z) v = un(s, LT_IR_FFTZ, LT_IT_F32, v, at);
    if (i->f[LT_SN_SAT] != 0u) v = un(s, LT_IR_FSAT, LT_IT_F32, v, at);
    if (v == LT_V_NONE) return LT_EHOLE;
    return wback(s, i, LT_SN_DST, 0u, v, LT_IT_F32, at);
}

static const uint8_t FCM[15] = {
    LT_CM_COUNT, LT_CM_LT, LT_CM_EQ, LT_CM_LE, LT_CM_GT, LT_CM_NE, LT_CM_GE,
    LT_CM_NUM, LT_CM_NAN, LT_CM_LTU, LT_CM_EQU, LT_CM_LEU, LT_CM_GTU,
    LT_CM_NEU, LT_CM_GEU
};

static lt_res_t do_fset(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t c = (uint32_t)i->f[LT_SN_CMP];
    int32_t  a[4];

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (c == 0u || c >= 15u)
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_CMP], at, c, 15u);
    a[1] = slotv(s, i, 0u, LT_IT_F32, at);
    a[2] = slotv(s, i, 1u, LT_IT_F32, at);
    if (a[1] == LT_V_NONE || a[2] == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    if (i->f[LT_SN_FTZ] != 0u) {
        a[1] = un(s, LT_IR_FFTZ, LT_IT_F32, a[1], at);
        a[2] = un(s, LT_IR_FFTZ, LT_IT_F32, a[2], at);
    }
    a[0] = lt_bval(s->b);
    a[3] = emit(s, LT_IR_CMP, LT_IT_F32, a, 3u, (int64_t)FCM[c], at);
    a[3] = bin(s, LT_IR_BAND, LT_IT_PRED, a[3],
               prd(s, (uint32_t)i->f[LT_SN_PS], (uint32_t)i->f[LT_SN_PN], at),
               at);
    /* per probe obj/sprobe/fset.bin */
    a[0] = lt_bval(s->b);
    a[1] = konst(s, 0x3f800000ll, LT_IT_B32, at);
    a[2] = konst(s, 0, LT_IT_B32, at);
    if (emit(s, LT_IR_SEL, LT_IT_B32, a, 4u, 0, at) == LT_V_NONE)
        return LT_EFULL;
    return wback(s, i, LT_SN_DST, 0u, a[0], LT_IT_B32, at);
}

static lt_res_t do_exit(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int32_t a[2];

    assert(s != NULL && i != NULL);
    assert(s->cur < s->nfn);

    /* per probe obj/sprobe/exitp.bin */
    a[0] = prd(s, (uint32_t)i->f[LT_SN_PS], (uint32_t)i->f[LT_SN_PN] ^ 1u, at);
    a[1] = lget(s, 'x', s->cur, at);
    if (a[0] == LT_V_NONE || a[1] == LT_L_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    if (lt_bemit(s->b, LT_IR_BRC, LT_IT_PRED, a, 2u, 0, at) != LT_OK
        || lt_bemit(s->b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, at) != LT_OK)
        return LT_EFULL;
    return lput(s, 'x', s->cur, at);
}

/* ---- Shared memory atomics ---- */

static const uint8_t SAOP[11] = {
    LT_IR_ATOMADD, LT_IR_ATOMMIN, LT_IR_ATOMMAX, LT_IR_NOP, LT_IR_NOP,
    LT_IR_ATOMAND, LT_IR_ATOMOR, LT_IR_ATOMXOR, LT_IR_ATOMXCH, LT_IR_NOP,
    LT_IR_ATOMADD
};

static int32_t smbas(lt_slw_t *s, uint32_t at)
{
    int32_t a[1];

    assert(s != NULL);
    assert(s->b != NULL);

    a[0] = lt_bval(s->b);
    return emit(s, LT_IR_SREG, LT_IT_U64, a, 1u, (int64_t)LT_SR_SMEM, at);
}

static lt_res_t do_satom(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int      cas = (i->mnem[5] == 'c');
    uint32_t op  = cas ? 8u : (uint32_t)i->f[LT_SN_AOP];
    int32_t  a[5];
    uint32_t k;

    assert(s != NULL && i != NULL);
    assert(i->on[LT_SN_ATY] != 0u);

    if (op > 10u || SAOP[op] == (uint8_t)LT_IR_NOP)
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_AOP], at, op, 10u);
    k    = cas ? (uint32_t)LT_IR_ATOMCAS : (uint32_t)SAOP[op];
    a[0] = lt_bval(s->b);
    a[1] = addr(s, i, 0, at);
    a[2] = addr(s, i, 1, at);
    if (a[1] == LT_V_NONE || a[2] == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    a[1] = bin(s, LT_IR_IADD, LT_IT_U64, smbas(s, at), a[1], at);
    /* per probe obj/sprobe/satom.bin */
    a[3] = (op == 10u) ? konst(s, 1, LT_IT_U32, at)
                       : reg(s, (uint32_t)i->f[LT_SN_RB], LT_IT_U32, at);
    a[4] = cas ? reg(s, (uint32_t)i->f[LT_SN_RC], LT_IT_U32, at) : a[3];
    if (a[3] == LT_V_NONE || a[4] == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    if (emit(s, k, LT_IT_U32, a, cas ? 5u : 4u,
             LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP), at) == LT_V_NONE)
        return LT_EFULL;
    return wback(s, i, LT_SN_DST, 0u, a[0], LT_IT_U32, at);
}

/* ---- The barrier that reduces ---- */

static lt_res_t gbar(lt_slw_t *s, uint32_t at)
{
    lt_res_t rc;

    assert(s != NULL);
    assert(s->b != NULL);

    rc  = lt_bemit(s->b, LT_IR_FENCE, LT_IT_NONE, NULL, 0u,
                   LT_MPACK(LT_MO_RELEASE, LT_MS_GROUP), at);
    rc |= lt_bemit(s->b, LT_IR_BAR, LT_IT_NONE, NULL, 0u, 0, at);
    rc |= lt_bemit(s->b, LT_IR_FENCE, LT_IT_NONE, NULL, 0u,
                   LT_MPACK(LT_MO_ACQUIRE, LT_MS_GROUP), at);
    return rc != LT_OK ? LT_EFULL : LT_OK;
}

static int32_t onoff(lt_slw_t *s, int32_t p, int64_t y, int64_t n, uint32_t at)
{
    int32_t a[4];

    assert(s != NULL);
    assert(p != LT_V_NONE);

    a[0] = lt_bval(s->b);
    a[1] = konst(s, y, LT_IT_U32, at);
    a[2] = konst(s, n, LT_IT_U32, at);
    a[3] = p;
    return emit(s, LT_IR_SEL, LT_IT_U32, a, 4u, 0, at);
}

static int32_t cmp0(lt_slw_t *s, int32_t v, uint32_t cm, uint32_t at)
{
    int32_t a[3];

    assert(s != NULL);
    assert(v != LT_V_NONE);

    a[0] = lt_bval(s->b);
    a[1] = v;
    a[2] = konst(s, 0, LT_IT_U32, at);
    return emit(s, LT_IR_CMP, LT_IT_U32, a, 3u, (int64_t)cm, at);
}

static lt_res_t do_bred(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t red = (uint32_t)i->f[LT_SN_BROP];
    int32_t  a[4], o, v, r;
    lt_res_t rc;

    assert(s != NULL && i != NULL);
    assert(i->on[LT_SN_BMOD] != 0u);

    if (i->f[LT_SN_BMOD] != 2u)
        return LT_WHY(LT_W_NOMOD, LT_EHOLE, lt_sfnm[LT_SN_BMOD], at,
                      (uint32_t)i->f[LT_SN_BMOD], 2u);
    /* per probe obj/sprobe/bred.bin */
    if (red > 2u)
        return LT_WHY(LT_W_FIELDVAL, LT_EHOLE, lt_sfnm[LT_SN_BROP], at, red, 2u);
    if (s->b->rsm == 0u) {
        s->b->smem = ((s->b->smem + 3u) & ~3u) + 4u;
        s->b->rsm  = 4u;
    }
    o = konst(s, (int64_t)s->b->smem - 4, LT_IT_U64, at);
    v = onoff(s, prd(s, (uint32_t)i->f[LT_SN_PS],
                     (uint32_t)i->f[LT_SN_PN] ^ (red == 1u ? 1u : 0u), at),
              1, 0, at);
    rc = gbar(s, at);
    a[0] = konst(s, 0, LT_IT_U64, at); a[1] = o;
    a[2] = konst(s, 0, LT_IT_U32, at);
    rc |= lt_bemit(s->b, LT_IR_SSTORE, LT_IT_U32, a, 3u, 0, at);
    rc |= gbar(s, at);
    a[0] = lt_bval(s->b); a[1] = smbas(s, at); a[2] = o; a[3] = v;
    if (emit(s, LT_IR_ATOMADD, LT_IT_U32, a, 4u,
             LT_MPACK(LT_MO_RELAXED, LT_MS_GROUP), at) == LT_V_NONE)
        return LT_EFULL;
    rc |= gbar(s, at);
    r = sld(s, LT_IT_U32, konst(s, 0, LT_IT_U64, at), o, at);
    if (red != 0u)
        r = onoff(s, cmp0(s, r, red == 1u ? LT_CM_EQ : LT_CM_NE, at),
                  0xFFFFFFFFll, 0, at);
    if (rc != LT_OK || r == LT_V_NONE) return LT_EFULL;
    return prset(s, named(s, "br", 0u), r, LT_IT_U32, at);
}

static lt_res_t do_barr(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int32_t v = un(s, LT_IR_MOV, LT_IT_U32, named(s, "br", 0u), at);

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    /* per probe obj/sprobe/bred.bin */
    if (v == LT_V_NONE) return LT_EFULL;
    if (wback(s, i, LT_SN_PD, 0u, cmp0(s, v, LT_CM_NE, at), LT_IT_PRED, at)
        != LT_OK) return LT_EFULL;
    return wback(s, i, LT_SN_DST, 0u, v, LT_IT_U32, at);
}

/* ---- match ---- */

static int32_t ball(lt_slw_t *s, int32_t p, uint32_t at)
{
    int32_t a[2];

    assert(s != NULL);
    assert(p != LT_V_NONE);

    a[0] = lt_bval(s->b);
    a[1] = p;
    return emit(s, LT_IR_BALLOT, LT_IT_B32, a, 2u, 0, at);
}

static int32_t alike(lt_slw_t *s, int32_t v, int32_t m, uint32_t at)
{
    assert(s != NULL);
    assert(v != LT_V_NONE && m != LT_V_NONE);

    for (uint32_t k = 0; k < 32u; k++) {
        int32_t a[4], b;

        b = bin(s, LT_IR_BAND, LT_IT_U32, v,
                konst(s, (int64_t)1 << k, LT_IT_U32, at), at);
        if (b == LT_V_NONE) return LT_V_NONE;
        a[3] = cmp0(s, b, LT_CM_NE, at);
        if (a[3] == LT_V_NONE) return LT_V_NONE;
        a[1] = ball(s, a[3], at);
        a[2] = un(s, LT_IR_BNOT, LT_IT_B32, a[1], at);
        a[0] = lt_bval(s->b);
        b = emit(s, LT_IR_SEL, LT_IT_B32, a, 4u, 0, at);
        m = bin(s, LT_IR_BAND, LT_IT_B32, m, b, at);
        if (m == LT_V_NONE) return LT_V_NONE;
    }
    return m;
}

static lt_res_t do_match(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    uint32_t ra  = (uint32_t)i->f[LT_SN_RA];
    int      any = (i->f[LT_SN_ANY] != 0u);
    int32_t  all, m, p;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    /* per nak sm70_encode.rs:4509 */
    if (any && (uint32_t)i->f[LT_SN_PD] != S_PT)
        return LT_WHY(LT_W_NOMOD, LT_EHOLE, lt_sfnm[LT_SN_PD], at,
                      (uint32_t)i->f[LT_SN_PD], S_PT);
    p = prd(s, S_PT, 0u, at);
    if (p == LT_V_NONE) return LT_EFULL;
    all = m = ball(s, p, at);
    /* per probe obj/sprobe/match.bin */
    for (uint32_t k = 0; k <= (i->f[LT_SN_W64] != 0u ? 1u : 0u); k++) {
        int32_t v = reg(s, (ra >= S_RZ) ? ra : ra + k, LT_IT_U32, at);

        if (v == LT_V_NONE || m == LT_V_NONE)
            return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
        m = alike(s, v, m, at);
    }
    if (m == LT_V_NONE) return LT_EFULL;
    if (any) return wback(s, i, LT_SN_DST, 0u, m, LT_IT_B32, at);
    p = cmp0(s, bin(s, LT_IR_BXOR, LT_IT_U32, m, all, at), LT_CM_EQ, at);
    if (wback(s, i, LT_SN_PD, 0u, p, LT_IT_PRED, at) != LT_OK) return LT_EFULL;
    m = bin(s, LT_IR_BAND, LT_IT_U32, all, onoff(s, p, 0xFFFFFFFFll, 0, at), at);
    return wback(s, i, LT_SN_DST, 0u, m, LT_IT_U32, at);
}

/* ---- Lanes that differ ---- */

static lt_res_t do_r2urp(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int32_t a[3], v, f;

    assert(s != NULL && i != NULL);
    assert(i->mnem != NULL);

    v = reg(s, (uint32_t)i->f[LT_SN_RA], LT_IT_B32, at);
    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    a[0] = lt_bval(s->b);
    a[1] = v;
    f = emit(s, LT_IR_READFRST, LT_IT_B32, a, 2u, 0, at);
    if (f == LT_V_NONE) return LT_EFULL;
    /* per probe obj/sprobe/r2urp.bin */
    a[0] = lt_bval(s->b);
    a[2] = f;
    a[0] = emit(s, LT_IR_CMP, LT_IT_B32, a, 3u, (int64_t)LT_CM_NE, at);
    if (wback(s, i, LT_SN_UDST, 0u, f, LT_IT_B32, at) != LT_OK) return LT_EFULL;
    return wback(s, i, LT_SN_PD, 0u, a[0], LT_IT_PRED, at);
}

static int bradv(const lt_sinst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    if (strcmp(i->mnem, "bra") != 0 || i->on[LT_SN_BS] == 0u
        || i->f[LT_SN_BS] == 0u) return 0;
    return (uint32_t)i->f[LT_SN_PRED] != S_PT || i->f[LT_SN_PNOT] != 0u
        || (uint32_t)i->f[LT_SN_PS] != S_PT || i->f[LT_SN_PN] != 0u;
}

static lt_res_t do_bradv(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int32_t a[2], q;

    assert(s != NULL && i != NULL);
    assert(i->f[LT_SN_BS] != 0u);

    q = bin(s, LT_IR_BAND, LT_IT_PRED,
            prd(s, (uint32_t)i->f[LT_SN_PRED], (uint32_t)i->f[LT_SN_PNOT], at),
            prd(s, (uint32_t)i->f[LT_SN_PS], (uint32_t)i->f[LT_SN_PN], at), at);
    if (q == LT_V_NONE) return LT_EFULL;
    a[0] = lt_bval(s->b);
    a[1] = q;
    a[0] = emit(s, LT_IR_VALL, LT_IT_PRED, a, 2u, 0, at);
    /* per probe obj/sprobe/bradv.bin */
    if (i->f[LT_SN_BU] == 0u)
        a[0] = bin(s, LT_IR_BAND, LT_IT_PRED, q,
                   un(s, LT_IR_BNOT, LT_IT_PRED, a[0], at), at);
    a[1] = label(s, i, at);
    if (a[0] == LT_V_NONE || a[1] == LT_L_NONE) return LT_EFULL;
    return lt_bemit(s->b, LT_IR_BRC, LT_IT_PRED, a, 2u, 0, at);
}

/* ---- The high word of a double's reciprocal ---- */

static int32_t hflsh(lt_slw_t *s, int32_t h, uint32_t at)
{
    int32_t a[4];

    assert(s != NULL);
    assert(h != LT_V_NONE);

    a[3] = cmp0(s, bin(s, LT_IR_BAND, LT_IT_U32, h,
                       konst(s, 0x7ff00000ll, LT_IT_U32, at), at),
                LT_CM_EQ, at);
    a[1] = bin(s, LT_IR_BAND, LT_IT_U32, h,
               konst(s, 0x80000000ll, LT_IT_U32, at), at);
    a[2] = h;
    a[0] = lt_bval(s->b);
    return emit(s, LT_IR_SEL, LT_IT_U32, a, 4u, 0, at);
}

static lt_res_t do_rcp64(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int32_t a[4], h, x, q;

    assert(s != NULL && i != NULL);
    assert(i->f[LT_SN_MOP] == 6u);

    if (i->f[LT_SN_F16] != 0u)
        return LT_WHY(LT_W_NOMOD, LT_EHOLE, lt_sfnm[LT_SN_F16], at, 1u, 0u);
    h = slotv(s, i, 1u, LT_IT_F32, at);
    if (h == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    /* per probe obj/sprobe/rcp64.bin */
    x = un(s, LT_IR_MOV, LT_IT_U64, hflsh(s, h, at), at);
    x = bin(s, LT_IR_BSHL, LT_IT_U64, x, konst(s, 32, LT_IT_U64, at), at);
    q = bin(s, LT_IR_FDIV, LT_IT_F64,
            konst(s, 0x3FF0000000000000ll, LT_IT_F64, at), x, at);
    q = bin(s, LT_IR_BSHR, LT_IT_U64, q, konst(s, 32, LT_IT_U64, at), at);
    q = hflsh(s, un(s, LT_IR_MOV, LT_IT_U32, q, at), at);
    a[0] = lt_bval(s->b); a[1] = x; a[2] = x;
    a[3] = emit(s, LT_IR_CMP, LT_IT_F64, a, 3u, (int64_t)LT_CM_NEU, at);
    a[1] = konst(s, 0x7FFFFFFFll, LT_IT_U32, at);
    a[2] = q;
    a[0] = lt_bval(s->b);
    q = emit(s, LT_IR_SEL, LT_IT_U32, a, 4u, 0, at);
    if (q == LT_V_NONE) return LT_EFULL;
    return wback(s, i, LT_SN_DST, 0u, q, LT_IT_U32, at);
}

/* ---- The opcodes a rule cannot hold ---- */

static int lateop(const lt_sinst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    if (strcmp(i->mnem, "ldc") == 0) return i->on[LT_SN_RA] != 0u;
    if (strcmp(i->mnem, "vote") == 0 || strcmp(i->mnem, "voteu") == 0)
        return (uint32_t)i->f[LT_SN_PD] != S_PT;
    if (strcmp(i->mnem, "fmul") == 0) return i->f[LT_SN_PDIV] != 4u;
    if (strcmp(i->mnem, "mufu") == 0)
        return i->f[LT_SN_MOP] == 6u || i->f[LT_SN_MOP] < 2u;
    if (strcmp(i->mnem, "r2ur") == 0)
        return (uint32_t)i->f[LT_SN_PD] != S_PT;
    if (strcmp(i->mnem, "bar") == 0)
        return i->on[LT_SN_BMOD] != 0u && i->f[LT_SN_BMOD] != 0u;
    if (strncmp(i->mnem, "satom", 5u) == 0 || strcmp(i->mnem, "match") == 0
        || strcmp(i->mnem, "barred") == 0) return 1;
    if (strcmp(i->mnem, "exit") == 0)
        return (uint32_t)i->f[LT_SN_PS] != S_PT || i->f[LT_SN_PN] != 0u;
    return strcmp(i->mnem, "brx") == 0 || strcmp(i->mnem, "sgxt") == 0
        || strcmp(i->mnem, "pcpair") == 0 || strcmp(i->mnem, "r2p") == 0
        || strcmp(i->mnem, "fset") == 0;
}

/* per probe obj/sprobe/trig.bin */
static lt_res_t do_trig(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    int32_t v = slotv(s, i, 1u, LT_IT_F32, at);

    assert(s != NULL && i != NULL);
    assert(i->f[LT_SN_MOP] < 2u);

    if (v == LT_V_NONE) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    v = bin(s, LT_IR_FSUB, LT_IT_F32, v, un(s, LT_IR_FTRUNC, LT_IT_F32, v, at),
            at);
    v = bin(s, LT_IR_FMUL, LT_IT_F32, v, konst(s, 0x40C90FDB, LT_IT_F32, at),
            at);
    v = un(s, i->f[LT_SN_MOP] == 0u ? LT_IR_FCOS : LT_IR_FSIN, LT_IT_F32, v, at);
    if (v == LT_V_NONE) return LT_EFULL;
    return wback(s, i, LT_SN_DST, 0u, v, LT_IT_F32, at);
}

static lt_res_t do_late(lt_slw_t *s, const lt_sinst_t *i, uint32_t at)
{
    assert(s != NULL && i != NULL);
    assert(lateop(i));

    if (strcmp(i->mnem, "ldc") == 0)  return do_ldc(s, i, at);
    if (strcmp(i->mnem, "brx") == 0)  return do_brx(s, i, at);
    if (strcmp(i->mnem, "sgxt") == 0) return do_sgxt(s, i, at);
    if (strcmp(i->mnem, "r2p") == 0)  return do_r2p(s, i, at);
    if (strcmp(i->mnem, "fmul") == 0) return do_fmulp(s, i, at);
    if (strcmp(i->mnem, "fset") == 0) return do_fset(s, i, at);
    if (strcmp(i->mnem, "exit") == 0) return do_exit(s, i, at);
    if (strcmp(i->mnem, "mufu") == 0)
        return i->f[LT_SN_MOP] < 2u ? do_trig(s, i, at) : do_rcp64(s, i, at);
    if (strcmp(i->mnem, "r2ur") == 0) return do_r2urp(s, i, at);
    if (strcmp(i->mnem, "bar") == 0)  return do_bred(s, i, at);
    if (strcmp(i->mnem, "barred") == 0) return do_barr(s, i, at);
    if (strcmp(i->mnem, "match") == 0)  return do_match(s, i, at);
    if (strncmp(i->mnem, "satom", 5u) == 0) return do_satom(s, i, at);
    if (strcmp(i->mnem, "pcpair") == 0)
        /* per probe obj/gnow/ggml-cuda-0119.cubin */
        return wback(s, i, LT_SN_DST, 0u,
                     konst(s, (int64_t)(s->fn[s->cur].base + at), LT_IT_U64,
                           at), LT_IT_U64, at);
    return do_vote(s, i, at);
}

static int plainmv(const lt_sinst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    if (i->f[LT_SN_PRED] != S_PT || i->f[LT_SN_PNOT] != 0u) return 0;
    return strcmp(i->mnem, "mov") == 0 || strcmp(i->mnem, "umov") == 0;
}

static lt_res_t gaddr(lt_slw_t *s, const lt_sinst_t *i, uint64_t off, int hi,
                      uint32_t at)
{
    int32_t a[1];
    int32_t v;

    assert(s != NULL && i != NULL);
    assert(s->b != NULL);

    a[0] = lt_bval(s->b);
    v = emit(s, LT_IR_SREG, LT_IT_U64, a, 1u, (int64_t)LT_SR_GMEM, at);
    v = bin(s, LT_IR_IADD, LT_IT_U64, v, konst(s, (int64_t)off, LT_IT_U64, at),
            at);
    if (hi != 0)
        v = bin(s, LT_IR_BSHR, LT_IT_U64, v, konst(s, 32, LT_IT_U64, at), at);
    if (v == LT_V_NONE) return LT_EFULL;
    return wback(s, i, i->on[LT_SN_UDST] != 0u ? (uint32_t)LT_SN_UDST
                                               : (uint32_t)LT_SN_DST,
                 0u, v, LT_IT_U32, at);
}

/* ---- Relocated immediates ---- */

static lt_res_t reloc(lt_slw_t *s, lt_sinst_t *i, uint32_t at, int *done)
{
    uint32_t off;
    int32_t  r;

    assert(s != NULL && i != NULL);
    assert(s->cur < s->nfn);

    *done = 0;
    if (s->img == NULL || i->mnem == NULL) return LT_OK;
    if (strcmp(i->mnem, "call") == 0) return LT_OK;

    off = s->fn[s->cur].base + at;
    for (r = lt_relat(s->img, s->fn[s->cur].sect, off, 0); r >= 0;
         r = lt_relat(s->img, s->fn[s->cur].sect, off, r + 1)) {
        const lt_rel_t *e = &s->img->rels[r];
        const lt_sym_t *y;
        uint64_t        v;

        if (e->type != S_RETLO && e->type != S_RETHI)
            return LT_WHY(LT_W_NORELOC, LT_EHOLE, i->mnem, at, e->type, 0u);
        if (i->src[1].kind != LT_SK_IMM)
            return LT_WHY(LT_W_NORELOC, LT_EHOLE, i->mnem, at, e->type,
                          (uint32_t)LT_SK_IMM);

        y = &s->img->syms[e->sym];
        if (y->sect != 0u && y->sect < s->img->nsect && y->sect < LT_MAX_SECT
            && isgsec(s->img, y->sect)) {
            lt_res_t rc;

            if (!plainmv(i))
                return LT_WHY(LT_W_NORELOC, LT_EHOLE, i->mnem, at, e->type,
                              y->sect);
            rc = gaddr(s, i, goff(s->img, y->sect) + y->val + (uint64_t)e->add,
                       e->type == S_RETHI, at);
            if (rc != LT_OK) return rc;
            *done = 1;
            continue;
        }

        v = y->val + (uint64_t)e->add;
        i->src[1].imm = e->type == S_RETLO ? (uint32_t)v
                                           : (uint32_t)(v >> 32);
    }
    return LT_OK;
}

/* ---- One function, twice over ---- */

static lt_res_t walk(lt_slw_t *s, int pass)
{
    const lt_sfn_t *fn = &s->fn[s->cur];
    lt_sinst_t      i;
    lt_res_t        rc;

    assert(s != NULL);
    assert((fn->size & 15u) == 0u);

    for (uint32_t at = 0; at < fn->size; at += S_ISTEP) {
        uint64_t lo, hi;
        int      rd = 0;

        memcpy(&lo, fn->p + at, 8u);
        memcpy(&hi, fn->p + at + 8u, 8u);
        rc = lt_sdec(&i, lo, hi, s->sm);
        if (rc != LT_OK)
            return LT_WHY(LT_W_NODECODE, rc, NULL, at,
                          (uint32_t)(lo & 0xFFFu), 0u);

        if (pass == 0 && (i.flags & LT_SF_REL) != 0u) {
            rc = note(s, &i, at, fn->size);
            if (rc != LT_OK) return rc;
        }
        if (pass == 0 && i.mnem != NULL && strcmp(i.mnem, "brx") == 0) {
            rc = jtnote(s, &i, at);
            if (rc != LT_OK) return rc;
        }
        if (pass != 1) continue;
        if (lt_xthas(&s->tg, at)) {
            rc = place(s, at);
            if (rc != LT_OK) return rc;
        }
        rc = reloc(s, &i, at, &rd);
        if (rc == LT_OK && rd == 0) rc = lt_slem(s, &i, at);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}

static lt_res_t one(lt_slw_t *s, uint32_t f)
{
    lt_res_t rc;

    assert(s != NULL);
    assert(f < s->nfn);

    s->cur = f;
    lt_xtclr(&s->tg);
    rc = walk(s, 0);
    if (rc != LT_OK) return rc;
    if (f != 0u) {
        rc = lput(s, 'F', f, 0u);
        if (rc != LT_OK) return rc;
    }
    rc = walk(s, 1);
    if (rc != LT_OK) return rc;
    if (s->nfn == 1u) return LT_OK;
    return lt_bemit(s->b, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static lt_res_t graph(lt_slw_t *s)
{
    assert(s != NULL);
    assert(s->nfn == 1u);

    for (uint32_t f = 0; f < s->nfn; f++) {
        lt_res_t rc = discov(s, f);

        if (rc != LT_OK) return rc;
    }
    return acyclic(s);
}

static lt_res_t run(lt_slw_t *s)
{
    lt_res_t rc = graph(s);

    assert(s != NULL);
    assert(s->nfn >= 1u);

    if (rc != LT_OK) return rc;
    rc = glay(s);
    if (rc != LT_OK) return rc;
    rc = lt_slpre(s);
    if (rc != LT_OK) return rc;
    for (uint32_t f = 0; f < s->nfn; f++) {
        rc = one(s, f);
        if (rc != LT_OK) return rc;
    }
    return lt_bfix(s->b);
}

static lt_res_t seed(lt_slw_t *s, const lt_img_t *img, const char *name)
{
    const lt_sym_t *k;
    lt_res_t        rc;

    assert(s != NULL && img != NULL);
    assert(name != NULL);

    k = lt_symb(img, name, "");
    if (k == NULL) return LT_W1(LT_W_NOKERN, LT_EBAD, name);

    memset(s->fn, 0, sizeof s->fn);
    rc = lt_scal(&s->fn[0], img, (uint32_t)(k - img->syms));
    if (rc != LT_OK) return rc;

    s->img   = img;
    s->nfn   = 1u;
    s->nsite = 0u;
    return LT_OK;
}

lt_res_t
lt_slkrn(lt_slw_t *s, const uint8_t *code, uint32_t size)
{
    assert(s != NULL && code != NULL);

    if (size == 0u || (size & 15u) != 0u || size > LT_MAX_IMG) return LT_EBAD;

    memset(s->fn, 0, sizeof s->fn);
    s->img        = NULL;
    s->nfn        = 1u;
    s->nsite      = 0u;
    s->fn[0].p    = code;
    s->fn[0].size = size;
    return run(s);
}

lt_res_t
lt_slimg(lt_slw_t *s, const lt_img_t *img, const char *name)
{
    lt_res_t rc = seed(s, img, name);

    assert(s != NULL && img != NULL);
    assert(name != NULL);

    return rc == LT_OK ? run(s) : rc;
}

lt_res_t
lt_slgrf(lt_slw_t *s, const lt_img_t *img, const char *name)
{
    lt_res_t rc = seed(s, img, name);

    assert(s != NULL && img != NULL);
    assert(name != NULL);

    return rc == LT_OK ? graph(s) : rc;
}
