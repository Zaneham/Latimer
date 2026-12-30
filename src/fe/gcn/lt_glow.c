/*
 * lt_glow.c — AMDGCN lowering into Lingua.
 *
 * Registers are 32-bit names in the value map. A pair is composed on read
 * and split on write, and at width one a mask register holds the lane's
 * own bit, so VCC and a saved EXEC are ordinary pairs.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_gcn.h"
#include "lt_why.h"
#include <string.h>
#include <stdio.h>
#include <assert.h>

/* ---- Operand codes ---- */

#define SG_VCCLO   106u
#define SG_TTMP    108u
#define SG_M0      124u
#define SG_NULL    125u
#define SG_EXECLO  126u
#define OP_LIT     255u
#define OP_VGPR    256u

static uint32_t snull(lt_gtgt_t t)
{
    /* per llvm-mc flat_load_u8 */
    if (t <= LT_G_GFX942) return 127u;
    if (t <= LT_G_GFX1030) return 125u;
    return 124u;
}

static uint32_t snil(lt_gtgt_t t)
{
    /* per llvm-mc s_mov_b32-null */
    return t >= LT_G_GFX1100 ? 124u : 125u;
}

static uint32_t sm0(lt_gtgt_t t)
{
    /* per llvm-mc s_mov_b32-m0 */
    return t >= LT_G_GFX1100 ? 125u : 124u;
}

static int64_t sext(uint32_t v, uint32_t w)
{
    if (w == 0u || w >= 32u) return (int64_t)(int32_t)v;
    if ((v & (1u << (w - 1u))) != 0u) return (int64_t)v - ((int64_t)1 << w);
    return (int64_t)v;
}

/* ---- Values ---- */

static int32_t named(lt_glow_t *g, const char *pfx, uint32_t n)
{
    char nm[LT_MAX_GNAME];
    int  k = snprintf(nm, sizeof nm, "%s%u", pfx, n);

    assert(g != NULL && pfx != NULL);
    assert(k > 0);

    if (k <= 0 || (size_t)k >= sizeof nm) return LT_V_NONE;
    return lt_vget(g->vm, g->b, nm, (uint32_t)k);
}

static int32_t sgpr(lt_glow_t *g, uint32_t code)
{
    assert(g != NULL);
    assert(g->vm != NULL);

    if (code >= OP_VGPR)  return LT_V_NONE;
    if (code < SG_VCCLO)  return named(g, "s", code);
    if (code < SG_TTMP)   return lt_vget(g->vm, g->b,
                                         code == SG_VCCLO ? "vcc_lo" : "vcc_hi", 6u);
    if (code < SG_M0)     return named(g, "ttmp", code - SG_TTMP);
    if (code == sm0(g->tgt)) return lt_vget(g->vm, g->b, "m0", 2u);
    return LT_V_NONE;
}

static int32_t emit(lt_glow_t *g, uint32_t op, lt_itype_t ty, const int32_t *a,
                    uint32_t na, int64_t imm, uint32_t line)
{
    assert(g != NULL);
    assert(na <= LT_MAX_LARG);

    for (uint32_t k = 0; k < na; k++)
        if (a[k] == LT_V_NONE) return LT_V_NONE;
    if (lt_bemit(g->b, op, ty, a, na, imm, line) != LT_OK) return LT_V_NONE;
    return na > 0u ? a[0] : 0;
}

static int32_t konst(lt_glow_t *g, int64_t v, lt_itype_t ty, uint32_t line)
{
    int32_t d = lt_bval(g->b);

    assert(g != NULL);
    assert(ty < LT_IT_COUNT);

    if (d == LT_V_NONE) return LT_V_NONE;
    if (lt_itbits(ty) == 32u) v &= 0xFFFFFFFFll;
    return emit(g, LT_IR_CONST, ty, &d, 1u, v, line);
}

static int32_t mask(lt_glow_t *g, uint32_t line)
{
    assert(g != NULL);
    assert(g->nmask <= LT_MAX_GMASK);

    if (g->nmask == 0u) return konst(g, 1, LT_IT_PRED, line);
    return g->mask[g->nmask - 1u];
}

static int32_t xmask(lt_glow_t *g, uint32_t line)
{
    int32_t a[1];

    assert(g != NULL);
    assert(g->b != NULL);

    a[0] = lt_bval(g->b);
    return emit(g, LT_IR_READEXEC, LT_IT_B64, a, 1u, 0, line);
}

static int32_t pair(lt_glow_t *g, int32_t lo, int32_t hi, uint32_t line)
{
    int32_t a[3];

    assert(g != NULL);
    assert(g->b != NULL);

    if (lo == LT_V_NONE || hi == LT_V_NONE) return LT_V_NONE;

    a[0] = lt_bval(g->b); a[1] = lo;
    if (emit(g, LT_IR_MOV, LT_IT_U32, a, 2u, 0, line) == LT_V_NONE) return LT_V_NONE;
    int32_t l = a[0];

    a[0] = lt_bval(g->b); a[1] = hi; a[2] = konst(g, 32, LT_IT_U64, line);
    if (emit(g, LT_IR_BSHL, LT_IT_U64, a, 3u, 0, line) == LT_V_NONE) return LT_V_NONE;
    int32_t h = a[0];

    a[0] = lt_bval(g->b); a[1] = h; a[2] = l;
    return emit(g, LT_IR_BOR, LT_IT_U64, a, 3u, 0, line);
}

static lt_res_t split(lt_glow_t *g, int32_t v, int32_t lo, int32_t hi,
                      uint32_t line)
{
    int32_t a[3];

    assert(g != NULL);
    assert(v != LT_V_NONE);

    if (lo == LT_V_NONE || hi == LT_V_NONE)
        return LT_WHY(LT_W_NOREG, LT_EHOLE, NULL, line, 0u, 0u);

    a[0] = lo; a[1] = v;
    if (emit(g, LT_IR_MOV, LT_IT_U32, a, 2u, 0, line) == LT_V_NONE) return LT_EFULL;
    a[0] = lt_bval(g->b); a[1] = v; a[2] = konst(g, 32, LT_IT_U64, line);
    if (emit(g, LT_IR_BSHR, LT_IT_U64, a, 3u, 0, line) == LT_V_NONE) return LT_EFULL;
    a[1] = a[0]; a[0] = hi;
    if (emit(g, LT_IR_MOV, LT_IT_U32, a, 2u, 0, line) == LT_V_NONE) return LT_EFULL;
    return LT_OK;
}

/* ---- Inline constants ---- */

static int64_t fbits(uint32_t code, int w64)
{
    static const double v[9] = { 0.5, -0.5, 1.0, -1.0, 2.0, -2.0, 4.0, -4.0,
                                 0.15915494309189535 };
    union { double d; uint64_t u; } d;
    union { float f; uint32_t u; } f;

    assert(code >= 240u && code <= 248u);
    assert(w64 == 0 || w64 == 1);

    if (w64) { d.d = v[code - 240u]; return (int64_t)d.u; }
    f.f = (float)v[code - 240u];
    return (int64_t)f.u;
}

static int32_t inl(lt_glow_t *g, uint32_t code, lt_itype_t ty, uint32_t line)
{
    int w64 = (lt_itbits(ty) == 64u);

    assert(g != NULL);
    assert(code >= 128u && code < OP_LIT);

    if (code == 128u)  return konst(g, 0, ty, line);
    if (code <= 192u)  return konst(g, (int64_t)(code - 128u), ty, line);
    if (code <= 208u)  return konst(g, -(int64_t)(code - 192u), ty, line);
    if (code >= 240u && code <= 248u) return konst(g, fbits(code, w64), ty, line);
    return LT_V_NONE;
}

/* ---- Operands ---- */

static int32_t vreg(lt_glow_t *g, uint32_t n, lt_itype_t ty, uint32_t line)
{
    uint32_t w = (lt_itbits(ty) == 64u) ? 1u : 0u;

    assert(g != NULL);
    assert(lt_itbits(ty) <= 64u);

    /* per llvm-mc gfx900 */
    if (n + w >= OP_VGPR) return LT_V_NONE;
    if (w != 0u) return pair(g, named(g, "v", n), named(g, "v", n + 1u), line);
    return named(g, "v", n);
}

static int32_t source(lt_glow_t *g, const lt_inst_t *i, uint32_t code,
                      lt_itype_t ty, uint32_t line)
{
    int w64 = (lt_itbits(ty) == 64u);

    assert(g != NULL && i != NULL);
    assert(code < 512u);

    if (code >= OP_VGPR) return vreg(g, code - OP_VGPR, ty, line);
    if (code == OP_LIT)  return w64 ? LT_V_NONE : konst(g, (int64_t)i->lit, ty, line);
    if (code >= 128u)    return inl(g, code, ty, line);
    if (code == SG_EXECLO) return mask(g, line);
    if (code == snil(g->tgt)) return konst(g, 0, ty, line);

    int32_t s = sgpr(g, code);
    return w64 ? pair(g, s, sgpr(g, code + 1u), line) : s;
}

static uint32_t ydst(const lt_inst_t *i)
{
    assert(i != NULL);
    assert(lt_ghas(i, LT_GF_VDSTY));

    return ((i->f[LT_GF_VDSTY] << 1) | ((i->f[LT_GF_VDST] & 1u) ^ 1u)) & 0xFFu;
}

static int32_t offs(lt_glow_t *g, const lt_inst_t *i, uint32_t line)
{
    int64_t  o  = sext(i->f[LT_GF_OFFSET], i->fw[LT_GF_OFFSET]);
    uint32_t so = i->f[LT_GF_SOFFSET];
    int      use;

    assert(g != NULL && i != NULL);
    assert(lt_ghas(i, LT_GF_OFFSET));

    if (lt_ghas(i, LT_GF_IMM) && i->f[LT_GF_IMM] == 0u) return LT_V_NONE;
    if (lt_ghas(i, LT_GF_SOE)) use = (i->f[LT_GF_SOE] != 0u);
    else                       use = lt_ghas(i, LT_GF_SOFFSET) && so != snull(g->tgt);

    int32_t k = konst(g, o, LT_IT_U64, line);
    if (!use) return k;

    int32_t a[3];
    a[0] = lt_bval(g->b); a[1] = k; a[2] = sgpr(g, so);
    return emit(g, LT_IR_IADD, LT_IT_U64, a, 3u, 0, line);
}

static int32_t dsad(lt_glow_t *g, const lt_inst_t *i, int want, lt_itype_t ty,
                    uint32_t line)
{
    /* per rdna2-isa 12.13 */
    uint32_t sc = lt_itbits(ty) / 8u;
    uint32_t o0 = i->f[LT_GF_OFFSET0];
    uint32_t o1 = i->f[LT_GF_OFFSET1];

    assert(g != NULL && i != NULL);
    assert(want >= 0 && want < 4);

    if (want == 0) return vreg(g, i->f[LT_GF_ADDR], LT_IT_U32, line);
    if (want == 2) return konst(g, (int64_t)o0 * sc, LT_IT_U32, line);
    if (want == 3) return konst(g, (int64_t)o1 * sc, LT_IT_U32, line);
    return konst(g, (int64_t)(o0 | (o1 << 8)), LT_IT_U32, line);
}

static int32_t scad(lt_glow_t *g, const lt_inst_t *i, int want, uint32_t line)
{
    /* per rdna3-isa 11.2 */
    uint32_t sa = i->f[LT_GF_SADDR];
    int      sv = (sa != snull(g->tgt));
    int      ve = lt_ghas(i, LT_GF_SVE) ? (i->f[LT_GF_SVE] != 0u) : !sv;
    int64_t  o  = sext(i->f[LT_GF_OFFSET], i->fw[LT_GF_OFFSET]);
    int32_t  a[3];

    assert(g != NULL && i != NULL);
    assert(want >= 0 && want < 4);

    if (want == 0)
        return sv ? sgpr(g, sa) : konst(g, 0, LT_IT_U32, line);
    a[2] = konst(g, o, LT_IT_U32, line);
    if (!ve) return a[2];
    a[0] = lt_bval(g->b);
    a[1] = vreg(g, i->f[LT_GF_VADDR], LT_IT_U32, line);
    return emit(g, LT_IR_IADD, LT_IT_U32, a, 3u, 0, line);
}

static int32_t addr(lt_glow_t *g, const lt_inst_t *i, int want, lt_itype_t ty,
                    uint32_t line)
{
    int want_off = (want != 0);

    assert(g != NULL && i != NULL);
    assert(i->fmt != NULL);

    if (strcmp(i->fmt, "ds") == 0) return dsad(g, i, want, ty, line);
    if (strcmp(i->fmt, "scratch") == 0) return scad(g, i, want, line);
    if (strcmp(i->fmt, "smem") == 0) {
        uint32_t sb = i->f[LT_GF_SBASE] * 2u;
        if (want_off) return offs(g, i, line);
        return pair(g, sgpr(g, sb), sgpr(g, sb + 1u), line);
    }
    if (strcmp(i->fmt, "flat") == 0) {
        /* per llvm-mc flat_load_b32-offset */
        int64_t fo = (int64_t)i->f[LT_GF_OFFSET];

        if (want_off) return konst(g, fo, LT_IT_U64, line);
        return vreg(g, i->f[LT_GF_VADDR], LT_IT_U64, line);
    }
    if (strcmp(i->fmt, "global") != 0) return LT_V_NONE;

    uint32_t sa = i->f[LT_GF_SADDR];
    int64_t  o  = sext(i->f[LT_GF_OFFSET], i->fw[LT_GF_OFFSET]);
    int      sv = (sa != snull(g->tgt));

    if (!want_off)
        return sv ? pair(g, sgpr(g, sa), sgpr(g, sa + 1u), line)
                  : vreg(g, i->f[LT_GF_VADDR], LT_IT_U64, line);

    int32_t k = konst(g, o, LT_IT_U64, line);
    if (!sv) return k;

    int32_t a[3];
    a[0] = lt_bval(g->b); a[1] = named(g, "v", i->f[LT_GF_VADDR]); a[2] = k;
    return emit(g, LT_IR_IADD, LT_IT_U64, a, 3u, 0, line);
}

/* ---- Rule lookup ---- */

static int xdst(const lt_inst_t *i)
{
    return lt_ghas(i, LT_GF_SDST) && i->f[LT_GF_SDST] == SG_EXECLO;
}

static int xsrc0(const lt_inst_t *i)
{
    uint32_t c;

    assert(i != NULL);
    assert(i->mnem != NULL);

    if (!lt_ghas(i, LT_GF_SRC0)) return 0;
    c = i->f[LT_GF_SRC0];
    return c == SG_EXECLO || c == SG_EXECLO + 1u;
}

static int to_nil(const lt_inst_t *i, lt_gtgt_t t)
{
    return lt_ghas(i, LT_GF_SDST) && i->f[LT_GF_SDST] == snil(t);
}

static int xall(const lt_inst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    if (!lt_ghas(i, LT_GF_SSRC0)) return 0;
    return xdst(i) && i->f[LT_GF_SSRC0] == 193u;   /* per rdna4-isa 6.2 */
}

static int cnt4(const lt_inst_t *i)
{
    uint32_t c = i->f[LT_GF_SRC1];

    return lt_ghas(i, LT_GF_SRC1) && c >= 128u && c <= 132u;
}

static int aret(const lt_inst_t *i)
{
    assert(i != NULL);
    assert(i->fmt != NULL);

    if (lt_ghas(i, LT_GF_GLC) && i->f[LT_GF_GLC] != 0u) return 1;
    return lt_ghas(i, LT_GF_TH) && (i->f[LT_GF_TH] & 1u) != 0u;
}

static int smhas(const lt_glow_t *g, uint32_t n)
{
    assert(g != NULL);
    assert(LT_GS_WORDS == 4u);

    if (n >= LT_GS_WORDS * 32u) return 0;
    return (g->sm[n >> 5] >> (n & 31u)) & 1u;
}

static int xsave(const lt_glow_t *g, const lt_inst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    if (g == NULL || !xdst(i) || !lt_ghas(i, LT_GF_SSRC0)) return 0;
    return smhas(g, i->f[LT_GF_SSRC0]);
}

static int xpop(const lt_glow_t *g, const lt_inst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    return g != NULL && xdst(i) && g->ndep > 0u;
}

static int has_mod(const lt_glow_t *g, const lt_inst_t *i, const char *m,
                   lt_gtgt_t t)
{
    if (m == NULL) return 1;
    if (strcmp(m, "exec") == 0) return xdst(i);
    if (strcmp(m, "xall") == 0) return xall(i);
    if (strcmp(m, "xsrc") == 0) return xsrc0(i);
    if (strcmp(m, "xpop") == 0) return xpop(g, i);
    if (strcmp(m, "xsave") == 0) return xsave(g, i);
    if (strcmp(m, "nocout") == 0) return to_nil(i, t);
    if (strcmp(m, "cnt4") == 0) return cnt4(i);
    if (strcmp(m, "aret") == 0) return aret(i);
    if (strcmp(m, "ieee") == 0) return g != NULL && g->ieee != 0u;
    if (strcmp(m, "w32") == 0)
        return g != NULL && g->b != NULL && g->b->wave == 32u;
    if (strcmp(m, "w64") == 0)
        return g != NULL && g->b != NULL && g->b->wave == 64u;
    return 0;
}

static int wtest(const lt_inst_t *i, const lt_lrule_t *r)
{
    assert(i != NULL && r != NULL);
    assert(r->wfld < LT_GF_COUNT);

    if (r->wop == LT_LW_NONE) return 1;
    if (!lt_ghas(i, (lt_gfid_t)r->wfld)) return 0;
    return lt_lwtst(r->wop, (uint64_t)i->f[r->wfld], r->wval);
}

static int mods_ok(const lt_inst_t *i, const char *keep)
{
    if (!xdst(i)) return 1;
    if (keep == NULL) return 0;
    return strcmp(keep, "exec") == 0 || strcmp(keep, "xall") == 0
        || strcmp(keep, "xpop") == 0 || strcmp(keep, "xsave") == 0;
}

static lt_res_t pick(const lt_glow_t *g, const lt_inst_t *i, lt_gtgt_t tgt,
                     lt_lrule_t *out)
{
    assert(i != NULL && out != NULL);
    assert(lt_gcn_lrulen > 0u);

    memset(out, 0, sizeof *out);
    if (i->mnem == NULL) return LT_EBAD;

    for (uint32_t k = 0; k < lt_gcn_lrulen; k++) {
        const lt_lrule_t *r = &lt_gcn_lrule[k];

        if (r->onfmt != 0u) {
            if (i->fmt == NULL || strcmp(r->base, i->fmt) != 0) continue;
        } else if (strcmp(r->base, i->mnem) != 0) continue;
        if ((uint32_t)tgt < r->lo || (uint32_t)tgt > r->hi) continue;
        if (!has_mod(g, i, r->mod, tgt)) continue;
        if (!mods_ok(i, r->mod)) continue;
        if (!wtest(i, r)) continue;
        *out = *r;
        return LT_OK;
    }
    return LT_EHOLE;
}

lt_res_t
lt_glow(const lt_inst_t *i, lt_gtgt_t tgt, lt_lrule_t *out)
{
    assert(i != NULL && out != NULL);
    assert(tgt < LT_G_COUNT);

    return pick(NULL, i, tgt, out);
}

lt_res_t
lt_glowx(const lt_glow_t *g, const lt_inst_t *i, lt_lrule_t *out)
{
    assert(g != NULL && i != NULL);
    assert(out != NULL);

    return pick(g, i, g->tgt, out);
}

/* ---- Lowering ---- */

static int plain(const lt_inst_t *i)
{
    static const lt_gfid_t mods[5] = { LT_GF_OMOD, LT_GF_CLAMP, LT_GF_OPSEL,
                                       LT_GF_NEGLO, LT_GF_NEGHI };
    uint32_t s0 = i->f[LT_GF_SRC0];

    assert(i != NULL);
    assert(i->mnem != NULL);

    for (uint32_t k = 0; k < 5u; k++)
        if (lt_ghas(i, mods[k]) && i->f[mods[k]] != 0u) return 0;
    if (!lt_ghas(i, LT_GF_SRC0)) return 1;
    return s0 != 233u && s0 != 234u && s0 != 249u && s0 != 250u;
}

static int32_t label(lt_glow_t *g, const lt_inst_t *i, uint32_t at)
{
    char    nm[LT_MAX_GNAME];
    int64_t tgt = (int64_t)at + (int64_t)i->len * 4 + (int64_t)i->simm * 4;
    int     k;

    assert(g != NULL && i != NULL);
    assert(i->len > 0u);

    if (tgt < 0) return LT_L_NONE;
    k = snprintf(nm, sizeof nm, "L%llx", (unsigned long long)tgt);
    if (k <= 0 || (size_t)k >= sizeof nm) return LT_L_NONE;
    return lt_bget(g->b, nm, (uint32_t)k);
}

static uint32_t fidof(int16_t ref)
{
    if (LT_LA_ISWFLD(ref)) return LT_LA_WFID(ref);
    if (LT_LA_ISUFLD(ref)) return (uint32_t)(ref - LT_LA_UFLD);
    if (LT_LA_ISLFLD(ref)) return (uint32_t)(ref - LT_LA_LFLD);
    if (LT_LA_ISSFLD(ref)) return (uint32_t)(ref - LT_LA_SFLD);
    if (LT_LA_ISHFLD(ref)) return (uint32_t)(ref - LT_LA_HFLD);
    if (LT_LA_ISNFLD(ref)) return (uint32_t)(ref - LT_LA_NFLD);
    return (uint32_t)(ref - LT_LA_FLD);
}

static uint32_t rbias(int16_t ref, lt_itype_t ty)
{
    uint32_t up = LT_LA_ISWFLD(ref) ? LT_LA_WUP(ref) : 1u;

    if (!LT_LA_ISHFLD(ref) && !LT_LA_ISWFLD(ref)) return 0u;
    return up * ((lt_itbits(ty) == 64u) ? 2u : 1u);
}

static int32_t fieldv(lt_glow_t *g, const lt_inst_t *i, uint32_t fid,
                      uint32_t bias, lt_itype_t ty, uint32_t line)
{
    assert(g != NULL && i != NULL);
    assert(fid < LT_GF_COUNT);

    if (!lt_ghas(i, (lt_gfid_t)fid)) return LT_V_NONE;

    uint32_t v = i->f[fid] + bias;

    switch (fid) {
    case LT_GF_VDST: case LT_GF_VDATA: case LT_GF_VSRC0: case LT_GF_VSRC1:
    case LT_GF_VSRC1Y:
    case LT_GF_VADDR: case LT_GF_ADDR: case LT_GF_DATA0: case LT_GF_DATA1:
        return vreg(g, v, ty, line);
    case LT_GF_VDSTY:
        return vreg(g, ydst(i) + bias, ty, line);
    case LT_GF_SRC0: case LT_GF_SRC1: case LT_GF_SRC2:
    case LT_GF_SSRC0: case LT_GF_SSRC1:
        return source(g, i, v, ty, line);
    case LT_GF_SDST: case LT_GF_SDATA:
        if (v == SG_EXECLO || v == SG_EXECLO + 1u) return LT_V_NONE;
        if (lt_itbits(ty) == 64u) return pair(g, sgpr(g, v), sgpr(g, v + 1u), line);
        return sgpr(g, v);
    case LT_GF_SIMM: case LT_GF_OFFSET: case LT_GF_OFFSET0: case LT_GF_OFFSET1:
        return konst(g, sext(v, i->fw[fid]), ty, line);
    case LT_GF_LIT:
        return konst(g, (int64_t)v, ty, line);
    default:
        return LT_V_NONE;
    }
}

static int32_t sfield(lt_glow_t *g, const lt_inst_t *i, uint32_t fid,
                      lt_itype_t ty, uint32_t line)
{
    uint32_t v;

    assert(g != NULL && i != NULL);
    assert(fid < LT_GF_COUNT);

    if (!lt_ghas(i, (lt_gfid_t)fid)) return LT_V_NONE;
    v = i->f[fid];
    if (v == SG_EXECLO || v == SG_EXECLO + 1u) return LT_V_NONE;
    if (lt_itbits(ty) == 64u) return pair(g, sgpr(g, v), sgpr(g, v + 1u), line);
    return sgpr(g, v);
}

static uint32_t sidx(int16_t ref)
{
    uint32_t fid;

    if (ref < LT_LA_FLD || ref >= LT_LA_NFLD) return 3u;
    fid = fidof(ref);
    if (fid == (uint32_t)LT_GF_SRC0) return 0u;
    if (fid == (uint32_t)LT_GF_SRC1) return 1u;
    if (fid == (uint32_t)LT_GF_SRC2) return 2u;
    return 3u;
}

static int32_t smod(lt_glow_t *g, const lt_inst_t *i, int16_t ref, int32_t v,
                    lt_itype_t ty, uint32_t line)
{
    uint32_t s = sidx(ref);
    int32_t  a[2];

    assert(g != NULL && i != NULL);
    assert(s <= 3u);

    if (s >= 3u || v == LT_V_NONE || lt_itcls(ty) != LT_TC_FLOAT) return v;
    if (lt_ghas(i, LT_GF_ABS) && ((i->f[LT_GF_ABS] >> s) & 1u) != 0u) {
        a[0] = lt_bval(g->b); a[1] = v;
        v = emit(g, LT_IR_FABS, ty, a, 2u, 0, line);
    }
    if (lt_ghas(i, LT_GF_NEG) && ((i->f[LT_GF_NEG] >> s) & 1u) != 0u) {
        a[0] = lt_bval(g->b); a[1] = v;
        v = emit(g, LT_IR_FNEG, ty, a, 2u, 0, line);
    }
    return v;
}

/* ---- DPP and SDWA ---- */

#define SD_SEL   0x07u
#define SD_SEXT  0x08u
#define SD_NEG   0x10u
#define SD_ABS   0x20u
#define SD_SGPR  0x80u
#define DU_SHFT  3u
#define DU_MASK  0x03u
#define DU_CLMP  0x20u
#define DU_OMOD  0xC0u

static int isdpp(const lt_inst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    return lt_ghas(i, LT_GF_DPPCTL) || lt_ghas(i, LT_GF_DPPSEL);
}

static int issdwa(const lt_inst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    return lt_ghas(i, LT_GF_S0MOD);
}

static const lt_gdpp_t *dprow(const lt_inst_t *i, lt_gtgt_t t, uint32_t *par)
{
    uint32_t f = lt_ghas(i, LT_GF_DPPCTL) ? (uint32_t)LT_GF_DPPCTL
                                          : (uint32_t)LT_GF_DPPSEL;
    uint32_t c = i->f[f];

    assert(i != NULL && par != NULL);
    assert(lt_gcn_dppn != 0u);

    for (uint32_t k = 0; k < lt_gcn_dppn; k++) {
        const lt_gdpp_t *r = &lt_gcn_dpp[k];

        if (r->fld != f || c < r->lo || c > r->hi) continue;
        if ((uint32_t)t < r->tlo || (uint32_t)t > r->thi) continue;
        *par = c - r->sub;
        return r;
    }
    return NULL;
}

static int32_t dperm(lt_glow_t *g, const lt_inst_t *i, int32_t v, uint32_t line)
{
    uint32_t p = 0u;
    const lt_gdpp_t *r = dprow(i, g->tgt, &p);
    int32_t a[3];

    assert(g != NULL && i != NULL);
    assert(v != LT_V_NONE);

    if (r == NULL) return LT_V_NONE;
    a[0] = lt_bval(g->b);
    a[1] = v;
    a[2] = (lt_ghas(i, LT_GF_BC) && i->f[LT_GF_BC] == 0u)
         ? named(g, "v", i->f[LT_GF_VDST])
         : konst(g, 0, LT_IT_U32, line);
    return emit(g, LT_IR_LPERM, LT_IT_U32, a, 3u,
                LT_LPPACK(r->prm, p), line);
}

static const lt_gsel_t *selof(uint32_t code)
{
    assert(lt_gcn_seln != 0u);
    assert(lt_gcn_seln < 64u);

    for (uint32_t k = 0; k < lt_gcn_seln; k++)
        if (lt_gcn_sel[k].code == code) return &lt_gcn_sel[k];
    return NULL;
}

static int32_t shift(lt_glow_t *g, uint32_t op, lt_itype_t ty, int32_t v,
                     uint32_t n, uint32_t line)
{
    int32_t a[3];

    assert(g != NULL);
    assert(n < 32u);

    if (n == 0u) return v;
    a[0] = lt_bval(g->b); a[1] = v; a[2] = konst(g, (int64_t)n, ty, line);
    return emit(g, op, ty, a, 3u, 0, line);
}

static int32_t subrd(lt_glow_t *g, int32_t v, const lt_gsel_t *s, int sx,
                     uint32_t line)
{
    int32_t a[3];

    assert(g != NULL && s != NULL);
    assert(s->off + s->wid <= 32u);

    if (s->wid == 32u) return v;
    if (sx != 0) {
        v = shift(g, LT_IR_BSHL, LT_IT_I32, v, 32u - s->off - s->wid, line);
        return shift(g, LT_IR_BSAR, LT_IT_I32, v, 32u - s->wid, line);
    }
    v = shift(g, LT_IR_BSHR, LT_IT_U32, v, s->off, line);
    a[0] = lt_bval(g->b); a[1] = v;
    a[2] = konst(g, (int64_t)((1ull << s->wid) - 1ull), LT_IT_U32, line);
    return emit(g, LT_IR_BAND, LT_IT_U32, a, 3u, 0, line);
}

static int32_t ssrc(lt_glow_t *g, const lt_inst_t *i, uint32_t fid, int32_t v,
                    uint32_t line)
{
    uint32_t m = (fid == (uint32_t)LT_GF_VSRC0) ? (uint32_t)LT_GF_S0MOD
                                                : (uint32_t)LT_GF_S1MOD;
    const lt_gsel_t *s;

    assert(g != NULL && i != NULL);
    assert(v != LT_V_NONE);

    if (!lt_ghas(i, (lt_gfid_t)m)) return v;
    s = selof(i->f[m] & SD_SEL);
    if (s == NULL) return LT_V_NONE;
    return subrd(g, v, s, (i->f[m] & SD_SEXT) != 0u, line);
}

static int32_t omod(lt_glow_t *g, const lt_inst_t *i, int16_t ref, int32_t v,
                    lt_itype_t ty, uint32_t line)
{
    uint32_t fid;

    assert(g != NULL && i != NULL);
    assert(g->b != NULL);

    if (v == LT_V_NONE || ref < LT_LA_FLD || LT_LA_ISNFLD(ref)) return v;
    if (LT_LA_ISSFLD(ref)) return v;
    fid = fidof(ref);
    if (fid != (uint32_t)LT_GF_VSRC0 && fid != (uint32_t)LT_GF_VSRC1) return v;
    if (!isdpp(i) && !issdwa(i)) return v;
    if (lt_itbits(ty) != 32u) return LT_V_NONE;
    if (!isdpp(i)) return ssrc(g, i, fid, v, line);
    return (fid == (uint32_t)LT_GF_VSRC0) ? dperm(g, i, v, line) : v;
}

static const lt_gsel_t *dstsel(const lt_inst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    if (!lt_ghas(i, LT_GF_DSTMOD)) return NULL;
    return selof(i->f[LT_GF_DSTMOD] & SD_SEL);
}

static int dstw(const lt_inst_t *i)
{
    const lt_gsel_t *s = dstsel(i);

    assert(i != NULL);
    assert(i->mnem != NULL);

    return s != NULL && s->wid != 32u;
}

static int32_t merge(lt_glow_t *g, int32_t lo, int32_t v, const lt_gsel_t *s,
                     uint32_t line)
{
    uint64_t m = ((1ull << s->wid) - 1ull) << s->off;
    int32_t  a[3];

    assert(g != NULL && s != NULL);
    assert(s->off + s->wid <= 32u);

    a[0] = lt_bval(g->b); a[1] = lo;
    a[2] = konst(g, (int64_t)(~m & 0xFFFFFFFFull), LT_IT_U32, line);
    lo = emit(g, LT_IR_BAND, LT_IT_U32, a, 3u, 0, line);
    a[0] = lt_bval(g->b); a[1] = lo; a[2] = v;
    return emit(g, LT_IR_BOR, LT_IT_U32, a, 3u, 0, line);
}

static int32_t subwr(lt_glow_t *g, const lt_inst_t *i, int32_t lo, int32_t v,
                     uint32_t line)
{
    const lt_gsel_t *s = dstsel(i);
    uint32_t u = ((uint32_t)i->f[LT_GF_DSTMOD] >> DU_SHFT) & DU_MASK;
    int32_t  a[3];

    assert(g != NULL && i != NULL);
    assert(s != NULL && s->wid != 32u);

    if (u == (uint32_t)LT_GD_SEXT) {
        v = shift(g, LT_IR_BSHL, LT_IT_I32, v, 32u - s->wid, line);
        return shift(g, LT_IR_BSAR, LT_IT_I32, v, 32u - s->wid - s->off, line);
    }
    a[0] = lt_bval(g->b); a[1] = v;
    a[2] = konst(g, (int64_t)((1ull << s->wid) - 1ull), LT_IT_U32, line);
    v = emit(g, LT_IR_BAND, LT_IT_U32, a, 3u, 0, line);
    v = shift(g, LT_IR_BSHL, LT_IT_U32, v, s->off, line);
    if (u != (uint32_t)LT_GD_PRESRV) return v;
    return merge(g, lo, v, s, line);
}

static int32_t upper(lt_glow_t *g, const lt_inst_t *i, uint32_t fid,
                    uint32_t line)
{
    int32_t a[3];
    int32_t v = fieldv(g, i, fid, 0u, LT_IT_B32, line);

    assert(g != NULL && i != NULL);
    assert(fid < LT_GF_COUNT);

    if (v == LT_V_NONE) return LT_V_NONE;
    a[0] = lt_bval(g->b);
    a[1] = v;
    a[2] = konst(g, 16, LT_IT_U32, line);
    if (a[0] == LT_V_NONE || a[2] == LT_V_NONE) return LT_V_NONE;
    return emit(g, LT_IR_BSHR, LT_IT_B32, a, 3u, 0, line);
}

static int32_t resolve(lt_glow_t *g, const lt_inst_t *i, int16_t ref,
                       const int32_t *tmp, lt_itype_t rty, lt_itype_t ty,
                       uint32_t line)
{
    assert(g != NULL && i != NULL);
    assert(ref >= LT_LA_OFF1 || LT_LA_ISLIT(ref));

    if (LT_LA_ISLIT(ref)) return konst(g, LT_LA_LITV(ref), ty, line);
    if (ref == LT_LA_TEMP) return tmp[0];
    if (ref == LT_LA_TMP2) return tmp[1];
    if (ref == LT_LA_VCC)  return lt_vget(g->vm, g->b, "vcc_lo", 6u);
    if (ref == LT_LA_SCC)  return lt_vget(g->vm, g->b, "scc", 3u);
    if (ref == LT_LA_MASK) return mask(g, line);
    if (ref == LT_LA_XM)   return xmask(g, line);
    if (ref == LT_LA_BASE) return addr(g, i, 0, ty, line);
    if (ref == LT_LA_OFF)  return addr(g, i, 1, ty, line);
    if (ref == LT_LA_OFF0) return addr(g, i, 2, ty, line);
    if (ref == LT_LA_OFF1) return addr(g, i, 3, ty, line);
    if (LT_LA_ISSFLD(ref)) return sfield(g, i, fidof(ref), ty, line);
    if (LT_LA_ISNFLD(ref))
        return fieldv(g, i, fidof(ref), 0u, LT_IT_B32, line);
    if (LT_LA_ISUFLD(ref)) return upper(g, i, fidof(ref), line);
    if (ref < LT_LA_FLD)   return LT_V_NONE;
    return omod(g, i, ref,
                smod(g, i, ref,
                     fieldv(g, i, fidof(ref), rbias(ref, rty), ty, line),
                     ty, line),
                ty, line);
}

static int isreg(int16_t ref)
{
    uint32_t fid;

    if (ref < LT_LA_FLD || LT_LA_ISNFLD(ref)) return 0;
    if (LT_LA_ISSFLD(ref)) return 1;
    if (LT_LA_ISLFLD(ref)) return 1;
    fid = fidof(ref);
    return fid == (uint32_t)LT_GF_VDST || fid == (uint32_t)LT_GF_SDST
        || fid == (uint32_t)LT_GF_SDATA || fid == (uint32_t)LT_GF_VDSTY;
}

static int indirect(lt_itype_t ty)
{
    return lt_itbits(ty) == 64u || lt_itcls(ty) == LT_TC_SINT
        || lt_itcls(ty) == LT_TC_PRED;
}

static int isvy(uint32_t fid, int16_t ref)
{
    return fid == (uint32_t)LT_GF_VDSTY && !LT_LA_ISSFLD(ref);
}

static int32_t direct(lt_glow_t *g, const lt_inst_t *i, int16_t ref,
                      lt_itype_t rty)
{
    uint32_t fid = fidof(ref);
    uint32_t n   = i->f[fid] + rbias(ref, rty);

    assert(g != NULL && i != NULL);
    assert(isreg(ref));

    if (isvy(fid, ref)) return named(g, "v", ydst(i) + rbias(ref, rty));
    if (fid == (uint32_t)LT_GF_VDST && !LT_LA_ISSFLD(ref))
        return named(g, "v", n);
    if (n == snil(g->tgt)) return lt_bval(g->b);
    if (n == SG_EXECLO || n == SG_EXECLO + 1u) return LT_V_NONE;
    return sgpr(g, n);
}

static lt_res_t wkeep(lt_glow_t *g, int32_t lo, int32_t v, uint32_t line)
{
    int32_t a[3];
    int32_t t = lt_bval(g->b);

    assert(g != NULL);
    assert(lo != LT_V_NONE && v != LT_V_NONE);

    if (t == LT_V_NONE) return LT_EFULL;
    a[0] = t; a[1] = v; a[2] = konst(g, 0xFFFF, LT_IT_U32, line);
    if (a[2] == LT_V_NONE) return LT_EFULL;
    if (emit(g, LT_IR_BAND, LT_IT_U32, a, 3u, 0, line) == LT_V_NONE)
        return LT_EFULL;
    a[0] = lo; a[1] = lo; a[2] = konst(g, 0xFFFF0000, LT_IT_U32, line);
    if (a[2] == LT_V_NONE) return LT_EFULL;
    if (emit(g, LT_IR_BAND, LT_IT_U32, a, 3u, 0, line) == LT_V_NONE)
        return LT_EFULL;
    a[0] = lo; a[1] = lo; a[2] = t;
    return emit(g, LT_IR_BOR, LT_IT_U32, a, 3u, 0, line) == LT_V_NONE
         ? LT_EFULL : LT_OK;
}

static lt_res_t wback(lt_glow_t *g, const lt_inst_t *i, int16_t ref, int32_t v,
                      lt_itype_t rty, lt_itype_t ty, uint32_t line)
{
    uint32_t fid = fidof(ref);
    uint32_t n   = isvy(fid, ref) ? ydst(i) + rbias(ref, rty)
                                  : i->f[fid] + rbias(ref, rty);
    int      sg  = (fid != (uint32_t)LT_GF_VDST) || LT_LA_ISSFLD(ref);
    int32_t  lo, hi;

    assert(g != NULL && i != NULL);
    assert(isreg(ref));

    if (isvy(fid, ref)) sg = 0;
    if (sg && n == snil(g->tgt)) return LT_OK;
    if (sg && (n == SG_EXECLO || n == SG_EXECLO + 1u))
        return LT_WHY(LT_W_NOREG, LT_EHOLE, NULL, line, n, 0u);

    lo = sg ? sgpr(g, n) : named(g, "v", n);
    if (LT_LA_ISLFLD(ref)) {
        if (lo == LT_V_NONE)
            return LT_WHY(LT_W_NOREG, LT_EHOLE, NULL, line, n, 0u);
        return wkeep(g, lo, v, line);
    }
    if (lt_itbits(ty) == 64u) {
        hi = sg ? sgpr(g, n + 1u) : named(g, "v", n + 1u);
        return split(g, v, lo, hi, line);
    }
    if (lo == LT_V_NONE)
        return LT_WHY(LT_W_NOREG, LT_EHOLE, NULL, line, n, 0u);
    if (!sg && dstw(i)) v = subwr(g, i, lo, v, line);
    if (v == LT_V_NONE)
        return LT_WHY(LT_W_SUBDWORD, LT_EHOLE, i->mnem, line, n, 0u);

    int32_t a[2];
    a[0] = lo; a[1] = v;
    return emit(g, LT_IR_MOV, LT_IT_U32, a, 2u, 0, line) == LT_V_NONE
         ? LT_EFULL : LT_OK;
}

static lt_res_t flip(lt_glow_t *g, uint32_t line)
{
    int32_t a[2];

    assert(g != NULL);
    assert(g->nmask <= LT_MAX_GMASK);

    if (g->ndep == 0u || g->nmask == 0u)
        return LT_WHY(LT_W_BADEXEC, LT_EHOLE, NULL, line, 0u, 0u);
    a[0] = lt_bval(g->b);
    a[1] = g->mask[g->nmask - 1u];
    if (emit(g, LT_IR_BNOT, LT_IT_PRED, a, 2u, 0, line) == LT_V_NONE)
        return LT_EFULL;
    g->mask[g->nmask - 1u] = a[0];
    return LT_OK;
}

static lt_res_t track(lt_glow_t *g, const lt_lstep_t *s, int32_t v, uint32_t line)
{
    assert(g != NULL && s != NULL);
    assert(g->nmask <= LT_MAX_GMASK);

    if (s->op == (uint8_t)LT_IR_PUSHEXEC) {
        if (g->ndep >= LT_MAX_GMASK) return LT_EFULL;
        g->pdep[g->ndep++] = (uint8_t)g->nmask;
        return LT_OK;
    }
    if (s->op == (uint8_t)LT_IR_POPEXEC) {
        if (g->ndep == 0u)
            return LT_WHY(LT_W_BADEXEC, LT_EHOLE, NULL, line, 0u, 0u);
        g->nmask = g->pdep[--g->ndep];
        return LT_OK;
    }
    if (s->op == (uint8_t)LT_IR_ALLEXEC) { g->nmask = 0u; return LT_OK; }
    if (s->op == (uint8_t)LT_IR_ELSEEXEC) return flip(g, line);
    if (s->op != (uint8_t)LT_IR_ANDEXEC) return LT_OK;
    if (g->nmask >= LT_MAX_GMASK) return LT_EFULL;

    if (g->nmask > 0u) {
        int32_t a[3];
        a[0] = lt_bval(g->b); a[1] = g->mask[g->nmask - 1u]; a[2] = v;
        v = emit(g, LT_IR_BAND, LT_IT_PRED, a, 3u, 0, line);
        if (v == LT_V_NONE) return LT_EFULL;
    }
    g->mask[g->nmask++] = v;
    return LT_OK;
}

static int ismask(const lt_inst_t *i, int16_t ref)
{
    uint32_t fid;

    assert(i != NULL);
    assert(i->mnem != NULL);

    if (ref == LT_LA_MASK) return 1;
    if (ref < LT_LA_FLD || LT_LA_ISNFLD(ref)) return 0;
    fid = fidof(ref);
    if (fid != (uint32_t)LT_GF_SSRC0 && fid != (uint32_t)LT_GF_SRC0) return 0;
    return lt_ghas(i, (lt_gfid_t)fid) && i->f[fid] == SG_EXECLO;
}

static int sdstn(const lt_inst_t *i, int16_t ref, lt_itype_t ty,
                 uint32_t *out)
{
    uint32_t fid;

    assert(i != NULL && out != NULL);
    assert(isreg(ref));

    fid = fidof(ref);
    if (!LT_LA_ISSFLD(ref) && fid != (uint32_t)LT_GF_SDST
        && fid != (uint32_t)LT_GF_SDATA) return 0;
    if (!lt_ghas(i, (lt_gfid_t)fid)) return 0;
    *out = i->f[fid] + rbias(ref, ty);
    return 1;
}

static void smark(lt_glow_t *g, const lt_inst_t *i, const lt_lstep_t *s,
                  lt_itype_t ty)
{
    uint32_t n = 0u;
    int      set;

    assert(g != NULL && i != NULL);
    assert(s != NULL);

    if (s->na == 0u || !isreg(s->a[0])) return;
    if (!sdstn(i, s->a[0], ty, &n)) return;
    set = s->op == (uint8_t)LT_IR_MOV && s->na == 2u && g->nmask == 0u
       && ismask(i, s->a[1]);
    if (n < LT_GS_WORDS * 32u) {
        if (set) g->sm[n >> 5] |= 1u << (n & 31u);
        else     g->sm[n >> 5] &= ~(1u << (n & 31u));
    }
    if (lt_itbits(ty) == 64u && n + 1u < LT_GS_WORDS * 32u)
        g->sm[(n + 1u) >> 5] &= ~(1u << ((n + 1u) & 31u));
}

/* ---- Matrix ---- */

static int mnotp(const lt_inst_t *i)
{
    static const lt_gfid_t md[3] = { LT_GF_CBSZ, LT_GF_ABID, LT_GF_BLGP };

    assert(i != NULL);
    assert(i->mnem != NULL);

    for (uint32_t k = 0; k < 3u; k++)
        if (lt_ghas(i, md[k]) && i->f[md[k]] != 0u) return 1;
    return 0;
}

static int magpr(const lt_inst_t *i)
{
    assert(i != NULL);
    assert(i->mnem != NULL);

    /* per cdna3-isa 13.3.6.1 */
    if (lt_ghas(i, LT_GF_ACCCD) && i->f[LT_GF_ACCCD] != 0u) return 1;
    return lt_ghas(i, LT_GF_ACC) && i->f[LT_GF_ACC] != 0u;
}

static uint32_t mregs(uint32_t n, uint32_t t)
{
    assert(n != 0u && n <= 64u);
    assert(t < LT_IT_COUNT);

    return (n * lt_itbits(t) + 31u) / 32u;
}

static int mlaps(uint32_t d, uint32_t nd, uint32_t s, uint32_t ns)
{
    assert(nd != 0u && nd <= 32u);
    assert(ns != 0u && ns <= 32u);

    return d < s + ns && s < d + nd;
}

static int32_t mcin(lt_glow_t *g, const lt_inst_t *i, uint32_t e, uint32_t at)
{
    uint32_t c = i->f[LT_GF_SRC2];

    assert(g != NULL && i != NULL);
    assert(e < 32u);

    if (c < OP_VGPR) return source(g, i, c, LT_IT_B32, at);
    return vreg(g, c - OP_VGPR + e, LT_IT_B32, at);
}

static lt_res_t mcsrc(const lt_inst_t *i, const lt_mtx_t *x, uint32_t at)
{
    uint32_t c = i->f[LT_GF_SRC2];
    uint32_t d = i->f[LT_GF_VDST];

    assert(i != NULL && x != NULL);
    assert(x->nd != 0u);

    /* per cdna3-isa 7.1.2 */
    if (c < 128u) return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    if (d + x->nd > OP_VGPR) return LT_WA(LT_W_NOREG, LT_EHOLE, i->mnem, at);
    if (c < OP_VGPR) return LT_OK;
    if (c - OP_VGPR + x->nd > OP_VGPR)
        return LT_WA(LT_W_NOREG, LT_EHOLE, i->mnem, at);
    if (c - OP_VGPR != d && mlaps(d, x->nd, c - OP_VGPR, x->nd))
        return LT_WA(LT_W_NOREG, LT_EHOLE, i->mnem, at);
    return LT_OK;
}

static lt_res_t mchk(lt_glow_t *g, const lt_inst_t *i, const lt_mtx_t *x,
                     uint32_t at)
{
    uint32_t d = i->f[LT_GF_VDST];

    assert(g != NULL && i != NULL);
    assert(x != NULL);

    if (mnotp(i)) return LT_WA(LT_W_MATMOD, LT_EHOLE, i->mnem, at);
    if (magpr(i)) return LT_WA(LT_W_NOREG, LT_EHOLE, i->mnem, at);
    if (g->nmask != 0u) return LT_WA(LT_W_MATEXEC, LT_EHOLE, i->mnem, at);
    if (g->b->wave != (uint32_t)x->w)
        return LT_WHY(LT_W_MATWAVE, LT_EHOLE, i->mnem, at, g->b->wave, x->w);
    if (i->f[LT_GF_SRC0] < OP_VGPR || i->f[LT_GF_SRC1] < OP_VGPR)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    if (mlaps(d, x->nd, i->f[LT_GF_SRC0] - OP_VGPR, mregs(x->na, x->ta))
     || mlaps(d, x->nd, i->f[LT_GF_SRC1] - OP_VGPR, mregs(x->nb, x->tb)))
        return LT_WA(LT_W_NOREG, LT_EHOLE, i->mnem, at);
    return mcsrc(i, x, at);
}

static int32_t mopnd(lt_glow_t *g, const lt_inst_t *i, uint32_t c,
                     uint32_t n, uint32_t t, uint32_t at)
{
    uint32_t r = lt_mrun(n, t);
    int32_t  v[LT_MAX_MRUN], w[2];

    assert(g != NULL && i != NULL);
    assert(r != 0u && r <= LT_MAX_MRUN);

    if (r == 1u)
        return source(g, i, c, mregs(n, t) > 1u ? LT_IT_B64 : LT_IT_B32, at);
    if (c < OP_VGPR) return LT_V_NONE;
    for (uint32_t k = 0; k < r; k++)
        if ((v[k] = lt_bval(g->b)) == LT_V_NONE) return LT_V_NONE;
    for (uint32_t k = 0; k < r; k++) {
        w[0] = v[k];
        w[1] = vreg(g, c - OP_VGPR + 2u * k, LT_IT_B64, at);
        if (emit(g, LT_IR_MOV, LT_IT_B64, w, 2u, 0, at) == LT_V_NONE)
            return LT_V_NONE;
    }
    return v[0];
}

static lt_res_t mfma(lt_glow_t *g, const lt_inst_t *i, const lt_lstep_t *s,
                     uint32_t at)
{
    const lt_mtx_t *x = (s->mode < lt_ir_mtxn) ? &lt_ir_mtx[s->mode] : NULL;
    lt_itype_t      ty;
    int             via;
    int32_t         a[4], w[2];
    lt_res_t        rc;

    assert(g != NULL && i != NULL);
    assert(s != NULL && s->na == 4u);

    if (x == NULL) return LT_WA(LT_W_NOMATRIX, LT_EHOLE, i->mnem, at);
    rc = mchk(g, i, x, at);
    if (rc != LT_OK) return rc;

    ty  = (lt_itype_t)x->tc;
    via = indirect(ty);
    a[1] = mopnd(g, i, i->f[LT_GF_SRC0], x->na, x->ta, at);
    a[2] = mopnd(g, i, i->f[LT_GF_SRC1], x->nb, x->tb, at);

    for (uint32_t e = 0; e < x->nd; e++) {
        w[0] = named(g, "v", i->f[LT_GF_VDST] + e);
        a[0] = via ? lt_bval(g->b) : w[0];
        a[3] = mcin(g, i, e, at);
        if (emit(g, LT_IR_MATMUL, ty, a, 4u, LT_MMPACK(s->mode, e), at)
            == LT_V_NONE)
            return LT_WHY(LT_W_NOSLOT, LT_EHOLE, i->mnem, at, e, x->nd);
        w[1] = a[0];
        if (via && emit(g, LT_IR_MOV, LT_IT_U32, w, 2u, 0, at) == LT_V_NONE)
            return LT_WHY(LT_W_NOSLOT, LT_EHOLE, i->mnem, at, e, x->nd);
    }
    return LT_OK;
}

/* ---- Lane permute ---- */

static int32_t op3(lt_glow_t *g, uint32_t op, lt_itype_t ty, int32_t x,
                   int32_t y, uint32_t at)
{
    int32_t a[3];

    assert(g != NULL);
    assert(ty < LT_IT_COUNT);

    a[0] = lt_bval(g->b); a[1] = x; a[2] = y;
    return emit(g, op, ty, a, 3u, 0, at);
}

static int32_t bpidx(lt_glow_t *g, const lt_inst_t *i, uint32_t at)
{
    int     old = g->tgt < LT_G_GFX1010;
    int32_t x, l;

    assert(g != NULL && i != NULL);
    assert(lt_ghas(i, LT_GF_ADDR) && lt_ghas(i, LT_GF_OFFSET0));

    /* per cdna3-isa 12.12 */
    x = op3(g, LT_IR_IADD, LT_IT_U32, vreg(g, i->f[LT_GF_ADDR], LT_IT_U32, at),
            konst(g, (int64_t)i->f[LT_GF_OFFSET0], LT_IT_U32, at), at);
    x = shift(g, LT_IR_BSHR, LT_IT_U32, x, 2u, at);
    x = op3(g, LT_IR_BAND, LT_IT_U32, x,
            konst(g, old ? 63 : 31, LT_IT_U32, at), at);
    /* per rdna3-isa 12.5.2 */
    if (old || g->b->wave != 64u) return x;
    l = lt_bval(g->b);
    l = emit(g, LT_IR_SREG, LT_IT_U32, &l, 1u, LT_SR_LANE, at);
    l = op3(g, LT_IR_BAND, LT_IT_U32, l, konst(g, 32, LT_IT_U32, at), at);
    return op3(g, LT_IR_BOR, LT_IT_U32, x, l, at);
}

static lt_res_t bperm(lt_glow_t *g, const lt_inst_t *i, uint32_t at)
{
    int32_t a[4], x, v, e;

    assert(g != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (!lt_ghas(i, LT_GF_ADDR) || !lt_ghas(i, LT_GF_OFFSET0)
        || !lt_ghas(i, LT_GF_DATA0) || !lt_ghas(i, LT_GF_VDST))
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    x = bpidx(g, i, at);
    a[0] = lt_bval(g->b);
    a[1] = vreg(g, i->f[LT_GF_DATA0], LT_IT_B32, at);
    a[2] = x;
    v = emit(g, LT_IR_SHUFFLE, LT_IT_B32, a, 3u, 0, at);
    if (g->nmask != 0u) {
        e = op3(g, LT_IR_BSHR, LT_IT_B64, xmask(g, at), x, at);
        e = op3(g, LT_IR_BAND, LT_IT_B64, e, konst(g, 1, LT_IT_B64, at), at);
        a[0] = lt_bval(g->b); a[1] = e; a[2] = konst(g, 0, LT_IT_B64, at);
        a[3] = emit(g, LT_IR_CMP, LT_IT_B64, a, 3u, LT_CM_NE, at);
        a[0] = lt_bval(g->b); a[1] = v; a[2] = konst(g, 0, LT_IT_B32, at);
        v = emit(g, LT_IR_SEL, LT_IT_B32, a, 4u, 0, at);
    }
    a[0] = vreg(g, i->f[LT_GF_VDST], LT_IT_B32, at);
    a[1] = v;
    if (emit(g, LT_IR_MOV, LT_IT_B32, a, 2u, 0, at) == LT_V_NONE)
        return LT_WA(LT_W_NOSLOT, LT_EHOLE, i->mnem, at);
    return LT_OK;
}

static uint32_t cbits(const lt_inst_t *i)
{
    static const uint8_t SC[4] = { LT_GM_NONE, LT_GM_SC0, LT_GM_SC1,
                                   LT_GM_BOTH };
    static const uint8_t GD[4] = { LT_GM_NONE, LT_GM_GLC, LT_GM_DLC,
                                   LT_GM_GD };
    static const uint8_t CS[4] = { LT_GM_CU, LT_GM_SE, LT_GM_DEV, LT_GM_SYS };
    uint32_t b = 0u;

    assert(i != NULL);
    assert(i->mnem != NULL);

    /* per llvm-amdgpu-usage GFX12 - Instruction Scopes */
    if (lt_ghas(i, LT_GF_SCOPE)) return CS[i->f[LT_GF_SCOPE] & 3u];
    if (lt_ghas(i, LT_GF_SC1)) {
        /* per llvm-mc gfx942 global_load_dword sc0 */
        uint32_t z = lt_ghas(i, LT_GF_SC0) ? (uint32_t)LT_GF_SC0
                                           : (uint32_t)LT_GF_GLC;

        if (lt_ghas(i, z) && i->f[z] != 0u) b |= 1u;
        if (i->f[LT_GF_SC1] != 0u) b |= 2u;
        return SC[b];
    }
    if (!lt_ghas(i, LT_GF_GLC) && !lt_ghas(i, LT_GF_DLC)) return LT_GM_ANY;
    if (lt_ghas(i, LT_GF_GLC) && i->f[LT_GF_GLC] != 0u) b |= 1u;
    if (lt_ghas(i, LT_GF_DLC) && i->f[LT_GF_DLC] != 0u) b |= 2u;
    return GD[b];
}

static uint32_t akind(uint32_t op)
{
    assert(op < lt_ir_opn);
    assert((lt_ir_ops[op].flags & LT_IF_MEMORD) != 0u);

    if (op == (uint32_t)LT_IR_STORE || op == (uint32_t)LT_IR_SSTORE
        || op == (uint32_t)LT_IR_LSTORE) return LT_GK_STORE;
    if (op == (uint32_t)LT_IR_LOAD || op == (uint32_t)LT_IR_SLOAD
        || op == (uint32_t)LT_IR_LLOAD) return LT_GK_LOAD;
    return LT_GK_ATOM;
}

static uint32_t aspce(uint32_t op)
{
    assert(op < lt_ir_opn);
    assert((lt_ir_ops[op].flags & LT_IF_MEMORD) != 0u);

    return (op == (uint32_t)LT_IR_SLOAD || op == (uint32_t)LT_IR_SSTORE)
         ? LT_GA_LDS : LT_GA_VMEM;
}

static int64_t aann(const lt_glow_t *g, const lt_inst_t *i, uint32_t op)
{
    uint32_t b = cbits(i), k = akind(op), sp = aspce(op);

    assert(g != NULL && i != NULL);
    assert(i->mnem != NULL);

    for (uint32_t x = 0; x < lt_gcn_accn; x++) {
        const lt_gacc_t *a = &lt_gcn_acc[x];

        if (a->kind != (uint8_t)k || a->space != (uint8_t)sp) continue;
        if ((uint32_t)g->tgt < a->lo || (uint32_t)g->tgt > a->hi) continue;
        if (a->bits != (uint8_t)LT_GM_ANY && a->bits != (uint8_t)b) continue;
        return LT_MPACK(a->ord, a->scp);
    }
    return -1;
}

static int64_t mann(const lt_glow_t *g, const lt_inst_t *i)
{
    uint32_t b = cbits(i);

    assert(g != NULL && i != NULL);
    assert(i->mnem != NULL);

    for (uint32_t k = 0; k < lt_gcn_memn; k++) {
        const lt_gmem_t *m = &lt_gcn_mem[k];

        if (strcmp(m->name, i->mnem) != 0) continue;
        if ((uint32_t)g->tgt < m->lo || (uint32_t)g->tgt > m->hi) continue;
        if (m->bits != (uint8_t)LT_GM_ANY && m->bits != (uint8_t)b) continue;
        return LT_MPACK(m->ord, m->scp);
    }
    return -1;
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

static lt_res_t step(lt_glow_t *g, const lt_inst_t *i, const lt_lstep_t *s,
                     lt_itype_t rty, const int32_t *tmp, uint32_t at,
                     sdef_t *sd)
{
    int32_t  a[LT_MAX_LARG];
    uint32_t fl  = lt_ir_ops[s->op].flags;
    lt_itype_t ty = s->ty != (uint8_t)LT_IT_NONE ? (lt_itype_t)s->ty : rty;
    int      dst = s->na > 0u && (fl & LT_IF_SINK) == 0u && isreg(s->a[0]);
    int      via = dst && (indirect(ty) || dstw(i)
                           || LT_LA_ISLFLD(s->a[0]));
    int64_t  im;

    assert(g != NULL && i != NULL && s != NULL);
    assert(s->na <= LT_MAX_LARG);

    if (s->op == (uint8_t)LT_IR_MATMUL) return mfma(g, i, s, at);
    if (s->op == (uint8_t)LT_IR_SHUFFLE) return bperm(g, i, at);

    for (uint32_t j = 0; j < s->na; j++) {
        if ((fl & LT_IF_LABEL) != 0u && j + 1u == s->na) a[j] = label(g, i, at);
        else if (j == 0u && via)                       a[j] = lt_bval(g->b);
        else if (j == 0u && dst)                  a[j] = direct(g, i, s->a[0], rty);
        else a[j] = resolve(g, i, s->a[j], tmp, rty, ty, at);
        if (a[j] == LT_V_NONE)
            return LT_WHY(LT_W_NOSLOT, LT_EHOLE, i->mnem, at, j, s->na);
    }
    if ((fl & LT_IF_MEMORD) == 0u)             im = (int64_t)s->mode;
    else if ((s->mode & LT_MNAMED) != 0u)      im = s->mode & (LT_MNAMED - 1u);
    else if (s->op == (uint8_t)LT_IR_FENCE)    im = mann(g, i);
    else                                       im = aann(g, i, s->op);
    if (im < 0) return LT_WHY(LT_W_NOORD, LT_EHOLE, i->mnem, at, s->op, 0u);
    if ((fl & LT_IF_STY) != 0u) {
        uint32_t sy = sfind(sd, a[1]);

        if (sy == (uint32_t)LT_IT_NONE)
            return LT_WHY(LT_W_NOTYPE, LT_EHOLE, i->mnem, at, s->op, 0u);
        im = LT_CPACK(im, sy);
    }
    if (lt_bemit(g->b, s->op, ty, a, s->na, im, at) != LT_OK) return LT_EFULL;
    if ((fl & LT_IF_SINK) == 0u && s->na > 0u)
        skeep(sd, a[0], lt_idty(s->op, (uint32_t)ty));

    if (via) {
        lt_res_t rc = wback(g, i, s->a[0], a[0], rty, ty, at);
        if (rc != LT_OK) return rc;
    }
    smark(g, i, s, ty);
    return track(g, s, s->na > 0u ? a[0] : LT_V_NONE, at);
}

void
lt_glini(lt_glow_t *g, lt_blk_t *b, lt_vmap_t *vm, lt_gtgt_t tgt)
{
    assert(g != NULL && b != NULL);
    assert(vm != NULL);

    memset(g, 0, sizeof *g);
    g->b   = b;
    g->vm  = vm;
    g->tgt = tgt;
}

static uint32_t tmpuse(const lt_lrule_t *r)
{
    uint32_t u = 0u;

    assert(r != NULL);
    assert(r->nstep <= LT_MAX_LSTEP);

    for (uint32_t k = 0; k < r->nstep; k++) {
        const lt_lstep_t *s = &lt_gcn_lstep[r->step + k];

        for (uint32_t j = 0; j < s->na && j < LT_MAX_LARG; j++) {
            if (s->a[j] == LT_LA_TEMP) u |= 1u;
            if (s->a[j] == LT_LA_TMP2) u |= 2u;
        }
    }
    return u;
}

static uint32_t fsrcs(const lt_lrule_t *r)
{
    uint32_t m = 0u;

    assert(r != NULL);
    assert(r->nstep <= LT_MAX_LSTEP);

    for (uint32_t k = 0; k < r->nstep && k < LT_MAX_LSTEP; k++) {
        const lt_lstep_t *s = &lt_gcn_lstep[r->step + k];
        lt_itype_t        t = s->ty != (uint8_t)LT_IT_NONE
                            ? (lt_itype_t)s->ty : (lt_itype_t)r->ity;

        if (lt_itcls(t) != LT_TC_FLOAT) continue;
        for (uint32_t j = 0; j < s->na && j < LT_MAX_LARG; j++) {
            uint32_t x = sidx(s->a[j]);

            if (x < 3u) m |= 1u << x;
        }
    }
    return m;
}

/* ---- The divide helpers ----
 *
 * v_div_scale, v_div_fmas and v_div_fixup write two results or walk a
 * ladder of cases, so a rule can't hold them. The ladders come from the
 * pseudocode in cdna3-isa 12.11. An MI300X parts from it in five places
 * and these follow the card. The condition is set on the exponents alone,
 * whether or not an operand is nought. The quotient counts as tiny once
 * the exponents are 96 apart (768 for a double), not when it is denormal.
 * A single's numerator is tiny up to 24. The fmas scales by 2 to the 64
 * or the 128, down unless the exponent of S2 is over the bias, and rounds
 * once. The fixup answers a NaN quotient with an infinity. */

#define DH_CUT 0x0810000000000000ll    /* 2 to the -894, a double's least normal scaled up */

typedef struct {
    lt_glow_t *g;
    lt_itype_t f, i;     /* the operand's float type, and its bits */
    uint32_t   at;
    int32_t    s[3];     /* the sources */
    int32_t    e1, e2;   /* exponents of S1 and S2 */
    int64_t    sgn, inf;
} dh_t;

static int32_t dhk(const dh_t *h, int64_t v)
{
    assert(h != NULL);
    assert(h->g != NULL);

    return konst(h->g, v, h->i, h->at);
}

static int32_t dhk6(const dh_t *h, uint64_t v)
{
    assert(h != NULL);
    assert(h->g != NULL);

    return konst(h->g, (int64_t)v, LT_IT_F64, h->at);
}

static int32_t dh2(const dh_t *h, uint32_t op, lt_itype_t ty, int32_t x,
                   int32_t y)
{
    int32_t a[3];

    assert(h != NULL);
    assert(op < LT_IR_COUNT);

    a[0] = lt_bval(h->g->b); a[1] = x; a[2] = y;
    return emit(h->g, op, ty, a, 3u, 0, h->at);
}

static int32_t dhb(const dh_t *h, uint32_t op, int32_t x, int64_t k)
{
    assert(h != NULL);
    assert(op < LT_IR_COUNT);

    return dh2(h, op, h->i, x, dhk(h, k));
}

static int32_t dhc(const dh_t *h, lt_itype_t ty, int32_t x, int32_t y,
                   int64_t cm)
{
    int32_t a[3];

    assert(h != NULL);
    assert(cm >= 0 && cm < LT_CM_COUNT);

    a[0] = lt_bval(h->g->b); a[1] = x; a[2] = y;
    return emit(h->g, LT_IR_CMP, ty, a, 3u, cm, h->at);
}

static int32_t dhck(const dh_t *h, int32_t x, int64_t k, int64_t cm)
{
    assert(h != NULL);
    assert(cm >= 0 && cm < LT_CM_COUNT);

    return dhc(h, h->i, x, dhk(h, k), cm);
}

static int32_t dhs(const dh_t *h, lt_itype_t ty, int32_t c, int32_t t,
                   int32_t f)
{
    int32_t a[4];

    assert(h != NULL);
    assert(ty < LT_IT_COUNT);

    a[0] = lt_bval(h->g->b); a[1] = t; a[2] = f; a[3] = c;
    return emit(h->g, LT_IR_SEL, ty, a, 4u, 0, h->at);
}

static int32_t dhor(const dh_t *h, int32_t x, int32_t y)
{
    assert(h != NULL);
    assert(h->g != NULL);

    return dh2(h, LT_IR_BOR, LT_IT_PRED, x, y);
}

static int32_t dhfma(const dh_t *h, int32_t x, int32_t y, int32_t z)
{
    int32_t a[4];

    assert(h != NULL);
    assert(h->g != NULL);

    a[0] = lt_bval(h->g->b); a[1] = x; a[2] = y; a[3] = z;
    return emit(h->g, LT_IR_FMA, LT_IT_F64, a, 4u, 0, h->at);
}

static int32_t dhcvt(const dh_t *h, int32_t x, lt_itype_t to, lt_itype_t fr)
{
    int32_t a[2];

    assert(h != NULL);
    assert(to != fr);

    a[0] = lt_bval(h->g->b); a[1] = x;
    return emit(h->g, LT_IR_CVT, to, a, 2u, LT_CPACK(LT_RM_RNE, fr), h->at);
}

/* The sum and what rounding it lost. */
static int32_t dhsum(const dh_t *h, int32_t x, int32_t y, int32_t *er)
{
    int32_t s, b, t;

    assert(h != NULL);
    assert(er != NULL);

    s = dh2(h, LT_IR_FADD, LT_IT_F64, x, y);
    b = dh2(h, LT_IR_FSUB, LT_IT_F64, s, x);
    t = dh2(h, LT_IR_FSUB, LT_IT_F64, s, b);
    t = dh2(h, LT_IR_FSUB, LT_IT_F64, x, t);
    b = dh2(h, LT_IR_FSUB, LT_IT_F64, y, b);
    *er = dh2(h, LT_IR_FADD, LT_IT_F64, t, b);
    return s;
}

/* The sum rounded to odd, so that rounding it again is rounding once. */
static int32_t dhodd(const dh_t *h, int32_t x, int32_t y)
{
    int32_t er, s, z, up, on, k, c;

    assert(h != NULL);
    assert(h->g != NULL);

    s  = dhsum(h, x, y, &er);
    z  = dhk6(h, 0u);
    c  = dhor(h, dhc(h, LT_IT_F64, er, z, LT_CM_LT),
                 dhc(h, LT_IT_F64, er, z, LT_CM_GT));
    up = dhc(h, LT_IT_I64, dh2(h, LT_IR_BXOR, LT_IT_I64, er, s), z, LT_CM_GE);
    on = konst(h->g, 1, LT_IT_I64, h->at);
    k  = dhs(h, LT_IT_I64, up, on, konst(h->g, -1, LT_IT_I64, h->at));
    k  = dhs(h, LT_IT_I64, c, k, z);
    c  = dh2(h, LT_IR_BAND, LT_IT_I64, s, on);
    k  = dhs(h, LT_IT_I64, dhc(h, LT_IT_I64, c, z, LT_CM_EQ), k, z);
    return dh2(h, LT_IR_IADD, LT_IT_I64, s, k);
}

static void dhexp(dh_t *h)
{
    uint32_t w  = lt_itbits(h->f);
    int64_t  mb = w == 64u ? 52 : 23, em = w == 64u ? 2047 : 255;

    assert(h != NULL);
    assert(w == 32u || w == 64u);

    h->i   = w == 64u ? LT_IT_I64 : LT_IT_I32;
    h->sgn = w == 64u ? INT64_MIN : 0x80000000ll;
    h->inf = em << mb;
    h->e1  = dhb(h, LT_IR_BAND, dhb(h, LT_IR_BSHR, h->s[1], mb), em);
    h->e2  = dhb(h, LT_IR_BAND, dhb(h, LT_IR_BSHR, h->s[2], mb), em);
}

static int32_t dhscl(const dh_t *h, int32_t *vc)
{
    int     w = lt_itbits(h->f) == 64u;
    int64_t far = w ? 768 : 96, big = w ? 2045 : 253;
    int32_t no, up, dn, d, k, f, c, z;

    assert(h != NULL);
    assert(vc != NULL);

    no = konst(h->g, fbits(242u, w), h->f, h->at);
    up = konst(h->g, w ? 0x47F0000000000000ll : 0x5F800000ll, h->f, h->at);
    dn = konst(h->g, w ? 0x37F0000000000000ll : 0x1F800000ll, h->f, h->at);
    d  = dh2(h, LT_IR_ISUB, h->i, h->e2, h->e1);

    k = dhs(h, h->f, dhck(h, h->e2, w ? 53 : 24, LT_CM_LE), up, no);
    k = dhs(h, h->f, dhck(h, h->e1, big, LT_CM_GE), dn, k);
    f = dhs(h, h->f, dhc(h, h->i, h->s[0], h->s[2], LT_CM_EQ), up, no);
    c = dhs(h, h->f, dhc(h, h->i, h->s[0], h->s[1], LT_CM_EQ), dn, no);
    f = dhs(h, h->f, dhck(h, h->e1, big, LT_CM_GE), c, f);
    c = dhck(h, d, -far, LT_CM_LE);
    k = dhs(h, h->f, c, f, k);
    k = dhs(h, h->f, dhck(h, h->e1, 0, LT_CM_EQ), up, k);
    f = dhs(h, h->f, dhc(h, h->i, h->s[0], h->s[1], LT_CM_EQ), up, no);
    z = dhck(h, d, far, LT_CM_GE);
    k = dhs(h, h->f, z, f, k);
    *vc = dhor(h, c, z);

    d = dh2(h, LT_IR_FMUL, h->f, h->s[0], k);
    f = dhk(h, 0);
    z = dhor(h, dhc(h, h->i, dhb(h, LT_IR_BAND, h->s[1], ~h->sgn), f, LT_CM_EQ),
                dhc(h, h->i, dhb(h, LT_IR_BAND, h->s[2], ~h->sgn), f, LT_CM_EQ));
    return dhs(h, h->f, z,
               dhk(h, h->sgn | h->inf | (h->inf & -h->inf) >> 1), d);
}

static int32_t dhfix(const dh_t *h)
{
    int64_t qb = (h->inf & -h->inf) >> 1;
    int32_t s, a, b, r, z, f, x, y, w;

    assert(h != NULL);
    assert(h->inf != 0);

    f = dhk(h, h->inf);
    z = dhk(h, 0);
    s = dhb(h, LT_IR_BAND, dh2(h, LT_IR_BXOR, h->i, h->s[1], h->s[2]), h->sgn);
    a = dhb(h, LT_IR_BAND, h->s[1], ~h->sgn);
    b = dhb(h, LT_IR_BAND, h->s[2], ~h->sgn);
    r = dhb(h, LT_IR_BAND, h->s[0], ~h->sgn);

    r = dhs(h, h->i, dhc(h, h->i, r, f, LT_CM_GT), f, r);
    x = dh2(h, LT_IR_ISUB, h->i, h->e2, h->e1);
    r = dhs(h, h->i, dhck(h, x, lt_itbits(h->f) == 64u ? -1075 : -150,
                          LT_CM_LT), z, r);
    x = dhc(h, h->i, a, f, LT_CM_EQ);
    y = dhc(h, h->i, b, z, LT_CM_EQ);
    r = dhs(h, h->i, dhor(h, x, y), z, r);
    w = dhc(h, h->i, b, f, LT_CM_EQ);
    x = dh2(h, LT_IR_BAND, LT_IT_PRED, x, w);
    s = dh2(h, LT_IR_BOR, h->i, dhs(h, h->i, dhor(h, w,
            dhc(h, h->i, a, z, LT_CM_EQ)), f, r), s);
    y = dh2(h, LT_IR_BAND, LT_IT_PRED, y, dhc(h, h->i, a, z, LT_CM_EQ));
    r = dhs(h, h->i, dhor(h, x, y), dhk(h, h->sgn | h->inf | qb), s);
    r = dhs(h, h->i, dhc(h, h->i, a, f, LT_CM_GT),
            dhb(h, LT_IR_BOR, h->s[1], qb), r);
    return dhs(h, h->i, dhc(h, h->i, b, f, LT_CM_GT),
               dhb(h, LT_IR_BOR, h->s[2], qb), r);
}

static int32_t dhm3(const dh_t *h, int32_t vc)
{
    int32_t p, c, k;

    assert(h != NULL);
    assert(h->f == LT_IT_F32);

    p = dh2(h, LT_IR_FMUL, LT_IT_F64, dhcvt(h, h->s[0], LT_IT_F64, LT_IT_F32),
            dhcvt(h, h->s[1], LT_IT_F64, LT_IT_F32));
    c = dhcvt(h, h->s[2], LT_IT_F64, LT_IT_F32);
    k = dhs(h, LT_IT_F64, dhck(h, h->e2, 127, LT_CM_GT),
            dhk6(h, 0x43F0000000000000u), dhk6(h, 0x3BF0000000000000u));
    k = dhs(h, LT_IT_F64, vc, k, dhk6(h, 0x3FF0000000000000u));
    p = dh2(h, LT_IR_FMUL, LT_IT_F64, dhodd(h, p, c), k);
    return dhcvt(h, p, LT_IT_F32, LT_IT_F64);
}

/* A double going down 128 to a denormal. A power of two of the result's
   own sign goes in, so the rounding falls where the denormal's will. */
static int32_t dhlow(const dh_t *h, int32_t r)
{
    int32_t p, pe, s, se, c, l, sg, t;

    assert(h != NULL);
    assert(h->f == LT_IT_F64);

    sg = dhb(h, LT_IR_BAND, r, INT64_MIN);
    c  = dh2(h, LT_IR_BOR, LT_IT_I64, sg, dhk(h, DH_CUT));
    p  = dh2(h, LT_IR_FMUL, LT_IT_F64, h->s[0], h->s[1]);
    pe = dhfma(h, h->s[0], h->s[1], dhb(h, LT_IR_BXOR, p, INT64_MIN));
    s  = dhsum(h, p, h->s[2], &se);
    s  = dhsum(h, c, s, &l);
    t  = dhodd(h, l, dhodd(h, se, pe));
    t  = dh2(h, LT_IR_FADD, LT_IT_F64, s, t);
    t  = dh2(h, LT_IR_FSUB, LT_IT_F64, t, c);
    t  = dh2(h, LT_IR_FMUL, LT_IT_F64, t, dhk6(h, 0x37F0000000000000u));
    return dh2(h, LT_IR_BOR, LT_IT_I64, t, sg);
}

static int32_t dhm6(const dh_t *h, int32_t vc)
{
    int32_t r, dn, a, b, c, m, x, y, up;

    assert(h != NULL);
    assert(h->f == LT_IT_F64);

    dn = dhk6(h, 0x37F0000000000000u);
    r  = dhfma(h, h->s[0], h->s[1], h->s[2]);
    m  = dhb(h, LT_IR_BAND, r, INT64_MAX);
    up = dhck(h, h->e2, 1023, LT_CM_GT);

    /* The wide factor takes the scale first, so a sum past the top comes
       back down inside it. */
    a = h->s[0]; b = h->s[1];
    c = dhc(h, LT_IT_I64, dhb(h, LT_IR_BAND, a, INT64_MAX),
            dhb(h, LT_IR_BAND, b, INT64_MAX), LT_CM_LT);
    x = dhs(h, LT_IT_F64, c, b, a);
    y = dhs(h, LT_IT_F64, c, a, b);
    x = dhfma(h, dh2(h, LT_IR_FMUL, LT_IT_F64, x, dn), y,
              dh2(h, LT_IR_FMUL, LT_IT_F64, h->s[2], dn));

    c = dh2(h, LT_IR_FMUL, LT_IT_F64, r, dn);
    c = dhs(h, LT_IT_F64, dhck(h, m, h->inf, LT_CM_GE), x, c);
    c = dhs(h, LT_IT_F64, dhck(h, m, DH_CUT, LT_CM_LT), dhlow(h, r), c);
    x = dh2(h, LT_IR_FMUL, LT_IT_F64, r, dhk6(h, 0x47F0000000000000u));
    return dhs(h, LT_IT_F64, vc, dhs(h, LT_IT_F64, up, x, c), r);
}

static int dhis(const lt_inst_t *i, const char *what)
{
    size_t n = strlen(what);

    assert(i != NULL && i->mnem != NULL);
    assert(n > 0u);

    if (strncmp(i->mnem, what, n) != 0) return 0;
    return strcmp(i->mnem + n, "_f32") == 0 || strcmp(i->mnem + n, "_f64") == 0;
}

static lt_res_t dhelp(lt_glow_t *g, const lt_inst_t *i, uint32_t at)
{
    static const lt_gfid_t sf[3] = { LT_GF_SRC0, LT_GF_SRC1, LT_GF_SRC2 };
    int32_t  vc = LT_V_NONE, r;
    int      sc = dhis(i, "v_div_scale");
    dh_t     h;

    assert(g != NULL && i != NULL);
    assert(sc || dhis(i, "v_div_fmas") || dhis(i, "v_div_fixup"));

    memset(&h, 0, sizeof h);
    h.g  = g;
    h.at = at;
    h.f  = strstr(i->mnem, "_f64") != NULL ? LT_IT_F64 : LT_IT_F32;
    for (uint32_t k = 0u; k < 3u; k++) {
        h.s[k] = resolve(g, i, (int16_t)(LT_LA_FLD + (int)sf[k]), NULL, h.f,
                         h.f, at);
        if (h.s[k] == LT_V_NONE)
            return LT_WHY(LT_W_NOSLOT, LT_EHOLE, i->mnem, at, k, 3u);
    }
    dhexp(&h);
    if (sc) r = dhscl(&h, &vc);
    else if (dhis(i, "v_div_fixup")) r = dhfix(&h);
    else {
        vc = lt_vget(g->vm, g->b, "vcc_lo", 6u);
        r  = h.f == LT_IT_F64 ? dhm6(&h, vc) : dhm3(&h, vc);
    }
    if (r == LT_V_NONE || (sc && vc == LT_V_NONE)) return LT_EFULL;

    lt_res_t rc = wback(g, i, LT_LA_FLD + LT_GF_VDST, r, h.f, h.f, at);
    if (rc != LT_OK || !sc) return rc;
    return wback(g, i, LT_LA_FLD + LT_GF_SDST, vc, LT_IT_PRED, LT_IT_PRED, at);
}

static uint32_t fmset(const lt_inst_t *i)
{
    uint32_t m = 0u;

    assert(i != NULL);
    assert(i->mnem != NULL);

    if (lt_ghas(i, LT_GF_ABS)) m |= i->f[LT_GF_ABS] & 7u;
    if (lt_ghas(i, LT_GF_NEG)) m |= i->f[LT_GF_NEG] & 7u;
    return m;
}

static int ismov(const lt_lrule_t *r)
{
    assert(r != NULL);
    assert(r->nstep <= LT_MAX_LSTEP);

    return r->nstep == 1u
        && lt_gcn_lstep[r->step].op == (uint8_t)LT_IR_MOV;
}

static lt_res_t dpok(const lt_inst_t *i, lt_gtgt_t tgt, const lt_lrule_t *r,
                     uint32_t at)
{
    uint32_t p = 0u;

    assert(i != NULL && r != NULL);
    assert(i->mnem != NULL);

    /* per cdna3-isa 13.3.9 */
    if (lt_ghas(i, LT_GF_DPPMOD) && i->f[LT_GF_DPPMOD] != 0u)
        return LT_WA(LT_W_NOMOD, LT_EHOLE, i->mnem, at);
    if (lt_ghas(i, LT_GF_FI) && i->f[LT_GF_FI] != 0u)
        return LT_WA(LT_W_DPPFETCH, LT_EHOLE, i->mnem, at);
    if ((lt_ghas(i, LT_GF_ROWMSK) && i->f[LT_GF_ROWMSK] != 0xFu)
     || (lt_ghas(i, LT_GF_BANKMSK) && i->f[LT_GF_BANKMSK] != 0xFu))
        return LT_WA(LT_W_DPPMASK, LT_EHOLE, i->mnem, at);
    if (dprow(i, tgt, &p) == NULL)
        return LT_WHY(LT_W_DPPLANE, LT_EHOLE, i->mnem, at,
                      lt_ghas(i, LT_GF_DPPCTL) ? i->f[LT_GF_DPPCTL] : 0u, 0u);
    if (lt_ghas(i, LT_GF_BC) && i->f[LT_GF_BC] == 0u && !ismov(r))
        return LT_WA(LT_W_DPPBND, LT_EHOLE, i->mnem, at);
    return LT_OK;
}

static lt_res_t sdok(const lt_inst_t *i, uint32_t at)
{
    static const lt_gfid_t md[2] = { LT_GF_S0MOD, LT_GF_S1MOD };
    uint32_t v;

    assert(i != NULL);
    assert(i->mnem != NULL);

    /* per cdna3-isa 13.3.7 */
    for (uint32_t k = 0; k < 2u; k++) {
        if (!lt_ghas(i, md[k])) continue;
        v = i->f[md[k]];
        if ((v & SD_SGPR) != 0u)
            return LT_WA(LT_W_NOREG, LT_EHOLE, i->mnem, at);
        if ((v & (SD_NEG | SD_ABS)) != 0u)
            return LT_WA(LT_W_NOMOD, LT_EHOLE, i->mnem, at);
        if (selof(v & SD_SEL) == NULL)
            return LT_WA(LT_W_SUBDWORD, LT_EHOLE, i->mnem, at);
    }
    if (!lt_ghas(i, LT_GF_DSTMOD)) return LT_OK;
    v = i->f[LT_GF_DSTMOD];
    if ((v & (DU_CLMP | DU_OMOD)) != 0u)
        return LT_WA(LT_W_NOMOD, LT_EHOLE, i->mnem, at);
    if (selof(v & SD_SEL) == NULL
        || ((v >> DU_SHFT) & DU_MASK) >= (uint32_t)LT_GD_COUNT)
        return LT_WA(LT_W_SUBDWORD, LT_EHOLE, i->mnem, at);
    return LT_OK;
}

/* ---- Exec depth at a join ---- */

static lt_res_t fsave(lt_glow_t *g, const lt_inst_t *i, uint32_t at)
{
    int64_t    tgt = (int64_t)at + (int64_t)i->len * 4 + (int64_t)i->simm * 4;
    lt_gfwd_t *f;

    assert(g != NULL && i != NULL);
    assert(g->nfw <= LT_MAX_GFWD);

    for (uint32_t k = 0u; k < g->nfw; k++) {
        if (g->fw[k].at != (uint32_t)tgt) continue;
        return g->fw[k].ndep == g->ndep
             ? LT_OK : LT_WHY(LT_W_BADEXEC, LT_EHOLE, NULL, at, 0u, 0u);
    }
    if (g->nfw >= LT_MAX_GFWD) return LT_EFULL;
    f = &g->fw[g->nfw++];
    f->at    = (uint32_t)tgt;
    f->nmask = g->nmask;
    f->ndep  = g->ndep;
    memcpy(f->mask, g->mask, sizeof f->mask);
    memcpy(f->pdep, g->pdep, sizeof f->pdep);
    return LT_OK;
}

static lt_res_t fjoin(lt_glow_t *g, uint32_t at)
{
    lt_gfwd_t f;
    uint32_t  k = 0u;

    assert(g != NULL);
    assert(g->nfw <= LT_MAX_GFWD);

    while (k < g->nfw && g->fw[k].at != at) k++;
    if (k == g->nfw) return LT_OK;
    f = g->fw[k];
    g->fw[k] = g->fw[--g->nfw];
    if (g->dead == 0u)
        return f.ndep == g->ndep
             ? LT_OK : LT_WHY(LT_W_BADEXEC, LT_EHOLE, NULL, at, 0u, 0u);

    for (uint32_t n = 0u; n < LT_MAX_GMASK && g->ndep != f.ndep; n++) {
        lt_irop_t op = g->ndep < f.ndep ? LT_IR_PUSHEXEC : LT_IR_POPEXEC;

        if (lt_bemit(g->b, op, LT_IT_NONE, NULL, 0u, 0, at) != LT_OK)
            return LT_EFULL;
        g->ndep += g->ndep < f.ndep ? 1u : 0u - 1u;
    }
    g->nmask = f.nmask;
    memcpy(g->mask, f.mask, sizeof g->mask);
    memcpy(g->pdep, f.pdep, sizeof g->pdep);
    return LT_OK;
}

static lt_res_t place(lt_glow_t *g, uint32_t at)
{
    char nm[LT_MAX_GNAME];
    int  k;

    assert(g != NULL);
    assert(lt_xthas(&g->tg, at));

    k = snprintf(nm, sizeof nm, "L%x", at);
    if (k <= 0 || (size_t)k >= sizeof nm) return LT_EBAD;
    memset(g->sm, 0, sizeof g->sm);
    return lt_bmark(g->b, nm, (uint32_t)k);
}

static lt_res_t enter(lt_glow_t *g, uint32_t at)
{
    lt_res_t rc;

    assert(g != NULL);
    assert(g->nfw <= LT_MAX_GFWD);

    rc = fjoin(g, at);
    if (rc != LT_OK || !lt_xthas(&g->tg, at)) return rc;
    return place(g, at);
}

lt_res_t
lt_gemit(lt_glow_t *g, const lt_inst_t *i, uint32_t at)
{
    int32_t    tmp[LT_MAX_LTMP];
    lt_lrule_t r;
    sdef_t     sd;
    uint32_t   use;

    assert(g != NULL && i != NULL);
    assert(g->b != NULL && g->vm != NULL);

    sd.n = 0u;

    tmp[0] = LT_V_NONE;
    tmp[1] = LT_V_NONE;

    {
        lt_res_t rc = enter(g, at);
        if (rc != LT_OK) return rc;
    }
    if (!plain(i)) return LT_WA(LT_W_NOMOD, LT_EHOLE, i->mnem, at);
    if (dhis(i, "v_div_scale") || dhis(i, "v_div_fmas")
        || dhis(i, "v_div_fixup")) return dhelp(g, i, at);
    if (lt_glowx(g, i, &r) != LT_OK)
        return LT_WA(LT_W_NORULE, LT_EHOLE, i->mnem, at);
    if (r.nstep == 0u)
        return r.why != 0u ? LT_WA(r.why, LT_EHOLE, i->mnem, at) : LT_EBAD;
    if ((fmset(i) & ~fsrcs(&r)) != 0u)
        return LT_WA(LT_W_NOMOD, LT_EHOLE, i->mnem, at);
    if (isdpp(i)) {
        lt_res_t rc = dpok(i, g->tgt, &r, at);
        if (rc != LT_OK) return rc;
    }
    if (issdwa(i)) {
        lt_res_t rc = sdok(i, at);
        if (rc != LT_OK) return rc;
    }

    use = tmpuse(&r);
    if ((use & 1u) != 0u && (tmp[0] = lt_bval(g->b)) == LT_V_NONE) return LT_EFULL;
    if ((use & 2u) != 0u && (tmp[1] = lt_bval(g->b)) == LT_V_NONE) return LT_EFULL;

    for (uint32_t k = 0; k < r.nstep; k++) {
        const lt_lstep_t *s = &lt_gcn_lstep[r.step + k];
        lt_res_t rc = step(g, i, s, (lt_itype_t)r.ity, tmp, at, &sd);
        if (rc != LT_OK) return rc;
        g->dead = (uint8_t)(s->op == (uint8_t)LT_IR_BR
                            || s->op == (uint8_t)LT_IR_EXIT);
    }
    if ((i->flags & LT_F_REL) != 0u && i->simm >= 0) return fsave(g, i, at);
    return LT_OK;
}

/* ---- Launch state ---- */

static lt_res_t seed(lt_glow_t *g, uint32_t op, lt_itype_t ty, int64_t imm,
                     uint32_t reg, int isv)
{
    int32_t a[2];
    int32_t lo = isv ? named(g, "v", reg) : sgpr(g, reg);

    assert(g != NULL);
    assert(op == (uint32_t)LT_IR_ARG || op == (uint32_t)LT_IR_SREG);

    if (lt_itbits(ty) == 64u) {
        int32_t hi = isv ? named(g, "v", reg + 1u) : sgpr(g, reg + 1u);
        a[0] = lt_bval(g->b);
        a[1] = konst(g, imm, LT_IT_U32, 0u);
        if (emit(g, op, ty, a, 2u, 0, 0u) == LT_V_NONE) return LT_EFULL;
        return split(g, a[0], lo, hi, 0u);
    }
    a[0] = lo;
    if (op == (uint32_t)LT_IR_ARG) {
        a[1] = konst(g, imm, LT_IT_U32, 0u);
        return emit(g, op, ty, a, 2u, 0, 0u) == LT_V_NONE ? LT_EFULL : LT_OK;
    }
    return emit(g, op, ty, a, 1u, imm, 0u) == LT_V_NONE ? LT_EFULL : LT_OK;
}

static lt_res_t tseed(lt_glow_t *g)
{
    int32_t a[3], y, z, t;

    assert(g != NULL);
    assert(g->b != NULL);

    /* per rdna4-isa 3.5.3.4 */
    a[0] = named(g, "ttmp", 9u);
    if (emit(g, LT_IR_SREG, LT_IT_U32, a, 1u, LT_SR_GID_X, 0u) == LT_V_NONE)
        return LT_EFULL;
    a[0] = y = lt_bval(g->b);
    if (emit(g, LT_IR_SREG, LT_IT_U32, a, 1u, LT_SR_GID_Y, 0u) == LT_V_NONE)
        return LT_EFULL;
    a[0] = z = lt_bval(g->b);
    if (emit(g, LT_IR_SREG, LT_IT_U32, a, 1u, LT_SR_GID_Z, 0u) == LT_V_NONE)
        return LT_EFULL;
    a[0] = t = lt_bval(g->b); a[1] = z; a[2] = konst(g, 16, LT_IT_U32, 0u);
    if (emit(g, LT_IR_BSHL, LT_IT_U32, a, 3u, 0, 0u) == LT_V_NONE)
        return LT_EFULL;
    a[0] = named(g, "ttmp", 7u); a[1] = t; a[2] = y;
    return emit(g, LT_IR_BOR, LT_IT_U32, a, 3u, 0, 0u) == LT_V_NONE
         ? LT_EFULL : LT_OK;
}

static lt_res_t vseed(lt_glow_t *g, uint32_t n)
{
    static const int64_t id[3] = { LT_SR_LID_X, LT_SR_LID_Y, LT_SR_LID_Z };
    int     packed = g->tgt >= LT_G_GFX1100 || g->tgt == LT_G_GFX90A || g->tgt == LT_G_GFX942;
    int32_t acc = LT_V_NONE;
    int32_t a[3];

    assert(g != NULL);
    assert(n >= 1u && n <= 3u);

    if (!packed) {
        for (uint32_t k = 0; k < n; k++) {
            lt_res_t rc = seed(g, LT_IR_SREG, LT_IT_U32, id[k], k, 1);
            if (rc != LT_OK) return rc;
        }
        return LT_OK;
    }

    for (uint32_t k = 0; k < n; k++) {
        a[0] = lt_bval(g->b);
        if (emit(g, LT_IR_SREG, LT_IT_U32, a, 1u, id[k], 0u) == LT_V_NONE)
            return LT_EFULL;
        if (k > 0u) {
            a[1] = a[0]; a[2] = konst(g, (int64_t)(10u * k), LT_IT_U32, 0u);
            a[0] = lt_bval(g->b);
            if (emit(g, LT_IR_BSHL, LT_IT_U32, a, 3u, 0, 0u) == LT_V_NONE) return LT_EFULL;
            a[1] = acc; a[2] = a[0]; a[0] = lt_bval(g->b);
            if (emit(g, LT_IR_BOR, LT_IT_U32, a, 3u, 0, 0u) == LT_V_NONE) return LT_EFULL;
        }
        acc = a[0];
    }
    a[0] = named(g, "v", 0u); a[1] = acc;
    return emit(g, LT_IR_MOV, LT_IT_U32, a, 2u, 0, 0u) == LT_V_NONE ? LT_EFULL : LT_OK;
}

void
lt_gusr(const lt_gkd_t *kd, uint32_t *out)
{
    static const uint32_t usz[7] = { 4u, 2u, 2u, 2u, 2u, 2u, 1u };
    uint32_t k = 0u;

    assert(kd != NULL);
    assert(out != NULL);

    for (uint32_t bit = 0; bit < LT_GU_COUNT; bit++) {
        out[bit] = LT_GU_NONE;
        if ((kd->kprop & (1u << bit)) == 0u) continue;
        out[bit] = k;
        for (uint32_t h = 0; h < usz[bit]; h += 2u) k++;
    }
}

lt_res_t
lt_gpre(lt_glow_t *g, const lt_gkd_t *kd)
{
    static const uint32_t usz[7] = { 4u, 2u, 2u, 2u, 2u, 2u, 1u };
    static const int64_t  gid[3] = { LT_SR_GID_X, LT_SR_GID_Y, LT_SR_GID_Z };
    uint32_t s = 0u, k = 0u, u;
    lt_res_t rc;

    assert(g != NULL && kd != NULL);
    assert(g->b != NULL);

    if ((kd->kprop & 0x0200u) != 0u)
        return LT_WHY(LT_W_NOLANE, LT_EHOLE, NULL, 0u, kd->kprop, 0u);

    /* per llvm-mc amdhsa_ieee_mode */
    g->ieee = (kd->rsrc1 & 0x00800000u) != 0u ? 1u : 0u;

    /* per gfx10-retarget kernel_code_properties */
    g->b->wave = (g->tgt >= LT_G_GFX1010 && (kd->kprop & 0x0400u) != 0u)
               ? 32u : 64u;
    g->b->smem = kd->groupsz;
    g->b->lmem = kd->privsz;

    for (uint32_t bit = 0; bit < 7u; bit++) {
        if ((kd->kprop & (1u << bit)) == 0u) continue;
        for (uint32_t h = 0; h < usz[bit]; h += 2u) {
            lt_itype_t ty = (usz[bit] - h >= 2u) ? LT_IT_U64 : LT_IT_U32;
            rc = seed(g, LT_IR_ARG, ty, (int64_t)k++, s + h, 0);
            if (rc != LT_OK) return rc;
        }
        s += usz[bit];
    }
    u = (kd->rsrc2 >> 1) & 0x1Fu;
    if (u < s) return LT_WHY(LT_W_BADUSGPR, LT_EBAD, NULL, 0u, u, s);
    s = u;

    for (uint32_t bit = 0; bit < 3u; bit++) {
        if ((kd->rsrc2 & (0x80u << bit)) == 0u) continue;
        rc = seed(g, LT_IR_SREG, LT_IT_U32, gid[bit], s++, 0);
        if (rc != LT_OK) return rc;
    }
    if (g->tgt >= LT_G_GFX1200 && (rc = tseed(g)) != LT_OK) return rc;
    return vseed(g, ((kd->rsrc2 >> 11) & 3u) + 1u);
}

/* ---- Kernel walk ---- */

static lt_res_t note(lt_glow_t *g, const lt_inst_t *i, uint32_t at, uint32_t size)
{
    int64_t tgt = (int64_t)at + (int64_t)i->len * 4 + (int64_t)i->simm * 4;

    assert(g != NULL && i != NULL);
    assert(at < size);

    if (lt_xtchk(tgt, size, 4u) != LT_XT_OK) return LT_EBAD;
    if (lt_xthas(&g->tg, (uint32_t)tgt)) return LT_OK;
    if (lt_xtadd(&g->tg, (uint32_t)tgt) != LT_XT_OK) return LT_EFULL;
    return label(g, i, at) == LT_L_NONE ? LT_EFULL : LT_OK;
}

static lt_res_t walk(lt_glow_t *g, const uint8_t *code, uint32_t size, int pass)
{
    uint32_t  at = 0u;
    lt_inst_t i;
    lt_res_t  rc;

    assert(g != NULL && code != NULL);
    assert((size & 3u) == 0u);

    for (uint32_t n = 0; n < size / 4u && at < size; n++) {
        uint32_t w[LT_MAX_GDW + 1u];
        uint32_t avail = (size - at) / 4u;
        uint32_t take  = avail < LT_MAX_GDW + 1u ? avail : LT_MAX_GDW + 1u;

        memcpy(w, code + at, take * 4u);
        rc = lt_gdec(&i, w, take, g->tgt);
        if (rc != LT_OK) return rc;

        if (pass == 0 && (i.flags & LT_F_REL) != 0u) {
            rc = note(g, &i, at, size);
            if (rc != LT_OK) return rc;
        }
        if (pass == 1) {
            rc = lt_gemit(g, &i, at);
            if (rc != LT_OK) return rc;
        }
        at += i.len * 4u;
    }
    return LT_OK;
}

static lt_res_t closex(lt_glow_t *g, uint32_t line)
{
    assert(g != NULL);
    assert(g->ndep <= LT_MAX_GMASK);

    for (uint32_t k = 0u; k < LT_MAX_GMASK && g->ndep > 0u; k++) {
        if (lt_bemit(g->b, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, line) != LT_OK)
            return LT_EFULL;
        g->nmask = g->pdep[--g->ndep];
    }
    return LT_OK;
}

lt_res_t
lt_gkern(lt_glow_t *g, const uint8_t *code, uint32_t size, const lt_gkd_t *kd)
{
    lt_res_t rc;

    assert(g != NULL && code != NULL);
    assert(kd != NULL);

    if (size == 0u || (size & 3u) != 0u || size > LT_MAX_IMG) return LT_EBAD;

    rc = lt_gpre(g, kd);
    if (rc != LT_OK) return rc;
    rc = walk(g, code, size, 0);
    if (rc != LT_OK) return rc;
    rc = walk(g, code, size, 1);
    if (rc != LT_OK) return rc;
    rc = closex(g, size);
    if (rc != LT_OK) return rc;
    return lt_bfix(g->b);
}
