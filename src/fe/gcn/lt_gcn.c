/*
 * lt_gcn.c — AMDGCN front end.
 *
 * Vendor knowledge lives here rather than in the container part, the
 * machine ID buried in e_flags, which encoding a target uses, and the
 * kernel descriptor that says where a kernel starts and what it expects.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_gcn.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Target ---- */

lt_gtgt_t
lt_gtgt(uint32_t eflags)
{
    lt_gtgt_t t;

    /* per gfx10-retarget EF_AMDGPU_MACH */
    /* per probe tests/kernels/tri_vadd.hsaco */
    /* per llvm-amdgpu-usage EF_AMDGPU_MACH */
    switch (eflags & 0xFFu) {
    case 0x2Cu: t = LT_G_GFX900;  break;
    case 0x3Fu: t = LT_G_GFX90A;  break;
    case 0x4Cu: t = LT_G_GFX942;  break;
    case 0x33u: t = LT_G_GFX1010; break;
    case 0x34u: t = LT_G_GFX1011; break;
    case 0x35u: t = LT_G_GFX1012; break;
    case 0x42u: t = LT_G_GFX1013; break;
    case 0x36u: t = LT_G_GFX1030; break;
    case 0x41u: t = LT_G_GFX1100; break;
    case 0x43u: t = LT_G_GFX1150; break;
    case 0x4Au: t = LT_G_GFX1151; break;
    case 0x48u: t = LT_G_GFX1200; break;
    default:    t = LT_G_UNK;     break;
    }

    assert(t < LT_G_COUNT);
    assert(t == LT_G_UNK || lt_gcn_fmtn > 0u);
    return t;
}

/* ---- Decode ---- */

static uint32_t bitsof(const uint32_t *w, uint32_t hi, uint32_t lo)
{
    uint32_t v = 0u;

    for (uint32_t i = 0; i <= hi - lo; i++) {
        uint32_t k = lo + i;
        v |= ((w[k / 32u] >> (k % 32u)) & 1u) << i;
    }
    return v;
}

int
lt_gxsrc(uint32_t id)
{
    assert(id < (uint32_t)LT_GF_COUNT);
    assert(LT_GF_COUNT > 0);

    return id == (uint32_t)LT_GF_SRC0 || id == (uint32_t)LT_GF_SRC1
        || id == (uint32_t)LT_GF_SRC2 || id == (uint32_t)LT_GF_SSRC0
        || id == (uint32_t)LT_GF_SSRC1;
}

static int is_vop(const lt_gfmt_t *f)
{
    return strcmp(f->name, "vop1") == 0 || strcmp(f->name, "vop2") == 0
        || strcmp(f->name, "vopc") == 0;
}

uint32_t
lt_gxlit(const lt_gfmt_t *f, const lt_inst_t *o)
{
    assert(f != NULL && o != NULL);
    assert(f->nfld <= LT_GF_COUNT);

    /* per llvm-mc v_fmamk_f32 */
    for (uint32_t i = 0; i < f->nfld; i++)
        if (lt_gcn_fld[f->fbase + i].id == (uint8_t)LT_GF_LIT) return 0u;

    for (uint32_t i = 0; i < f->nfld; i++) {
        const lt_gfld_t *x = &lt_gcn_fld[f->fbase + i];
        uint32_t         v = o->f[x->id];

        if (!lt_gxsrc(x->id)) continue;
        /* per llvm-mc s_mov_b32 */
        if (v == 255u) return 1u;
        /* per llvm-mc v_mov_b32_dpp */
        if (x->id == (uint32_t)LT_GF_SRC0 && is_vop(f)
            && (v == 233u || v == 234u || v == 249u || v == 250u)) return 1u;
    }
    return 0u;
}

static lt_res_t fill(lt_inst_t *out, const lt_gfmt_t *f, const uint32_t *w,
                     uint32_t n, const lt_gi_t *e)
{
    assert(f->nfld <= LT_GF_COUNT);
    assert(f->ndw <= LT_MAX_GDW);

    if (n < f->ndw) return LT_ETRUNC;

    out->mnem  = e->mnem;
    out->fmt   = f->name;
    out->flags = e->flags;
    out->len   = f->ndw;

    for (uint32_t i = 0; i < f->nfld; i++) {
        const lt_gfld_t *x = &lt_gcn_fld[f->fbase + i];

        if (x->id >= LT_GF_COUNT) return LT_EBAD;
        out->f[x->id]  = bitsof(w, x->hi, x->lo);
        out->fw[x->id] = (uint8_t)(x->hi - x->lo + 1u);
        lt_gset(out, x->id);
    }
    if ((e->flags & LT_F_REL) != 0u)
        out->simm = (int32_t)(int16_t)(out->f[LT_GF_SIMM] & 0xFFFFu);

    if (lt_gxlit(f, out) != 0u) {
        if (n < f->ndw + 1u) return LT_ETRUNC;
        out->lit = w[f->ndw];
        out->len = f->ndw + 1u;
    }
    return LT_OK;
}

lt_res_t
lt_gdec(lt_inst_t *out, const uint32_t *w, uint32_t n, lt_gtgt_t tgt)
{
    int hit = 0;

    assert(out != NULL && w != NULL);
    assert(tgt < LT_G_COUNT);

    memset(out, 0, sizeof *out);

    if (n == 0u) return LT_ETRUNC;
    if (tgt == LT_G_UNK) return LT_EISA;

    for (uint32_t i = 0; i < lt_gcn_fmtn; i++) {
        const lt_gfmt_t *f = &lt_gcn_fmt[i];

        if (f->tgt != (uint8_t)tgt) continue;
        if ((w[0] & f->mask) != f->sig) continue;

        hit = 1;

        uint32_t op = (w[0] >> f->oplo) & (f->opn - 1u);
        int16_t  k  = lt_gcn_idx[f->xbase + (uint32_t)tgt * f->stride + op];

        if (k < 0) continue;
        if ((uint32_t)k >= lt_gcn_insn) return LT_EBAD;
        if ((w[0] & lt_gcn_ins[k].pmask) != lt_gcn_ins[k].pval) continue;

        out->op = op;
        return fill(out, f, w, n, &lt_gcn_ins[k]);
    }

    return hit ? LT_WHY(LT_W_NODECODE, LT_EHOLE, NULL, 0u, w[0], 0u)
               : LT_WHY(LT_W_BADLEN, LT_EBAD, NULL, 0u, w[0], 0u);
}

int
lt_ghas(const lt_inst_t *i, lt_gfid_t f)
{
    assert(i != NULL);
    assert(f < LT_GF_COUNT);

    return (int)((i->has[(uint32_t)f / 64u] >> ((uint32_t)f % 64u)) & 1u);
}

void
lt_gset(lt_inst_t *i, uint32_t f)
{
    assert(i != NULL);
    assert(f < (uint32_t)LT_GF_COUNT);

    i->has[f / 64u] |= (uint64_t)1u << (f % 64u);
}

/* ---- Kernel descriptor ---- */

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

lt_res_t
lt_gkd(lt_gkd_t *kd, const lt_img_t *img, const char *name)
{
    assert(kd != NULL && img != NULL);
    assert(name != NULL);

    memset(kd, 0, sizeof *kd);

    const lt_sym_t *d = lt_symb(img, name, ".kd");
    const lt_sym_t *k = lt_symb(img, name, "");

    if (d == NULL || k == NULL) return LT_W1(LT_W_NOKERN, LT_EBAD, name);
    if (d->size != 64u)
        return LT_WHY(LT_W_NOKDESC, LT_EBAD, name, 0u, (uint32_t)d->size, 64u);

    int64_t doff = lt_foff(img, d, d->val, 64u);
    if (doff < 0) return LT_ETRUNC;

    const uint8_t *p = img->data + doff;

    kd->groupsz = rd32(p + 0x00);
    kd->privsz  = rd32(p + 0x04);
    kd->kargsz  = rd32(p + 0x08);
    kd->rsrc1   = rd32(p + 0x30);
    kd->rsrc2   = rd32(p + 0x34);
    kd->kprop   = (uint32_t)p[0x38] | ((uint32_t)p[0x39] << 8);

    uint64_t entry = rd32(p + 0x10) | ((uint64_t)rd32(p + 0x14) << 32);

    if (k->val != d->val + entry) return LT_EBAD;
    if (k->size == 0u || k->size > LT_MAX_IMG || (k->size & 3u) != 0u)
        return LT_EBAD;

    int64_t coff = lt_foff(img, k, k->val, k->size);
    if (coff < 0) return LT_ETRUNC;

    kd->code = (uint32_t)coff;
    kd->size = (uint32_t)k->size;
    return LT_OK;
}
