/*
 * lt_gapr.c — one decoded AMDGCN instruction as the text that assembles
 * back into it.
 *
 * The shape is the spec entry's shape: the mnemonic, the format where the
 * mnemonic alone does not pin one, then every field the format names bar
 * the opcode, then the literal dword where the encoding takes one.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_gas.h"
#include "lt_why.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char    *p;
    uint32_t n;
    uint32_t at;
    int      bad;
} buf_t;

/* ---- Appending ---- */

static void put(buf_t *b, const char *s)
{
    assert(b != NULL && s != NULL);
    assert(b->n > 0u);

    for (uint32_t k = 0; k < LT_MAX_GLINE && s[k] != '\0'; k++) {
        if (b->at + 1u >= b->n) { b->bad = 1; return; }
        b->p[b->at++] = s[k];
    }
    b->p[b->at] = '\0';
}

static void putx(buf_t *b, uint32_t v)
{
    char t[16];
    int  k = snprintf(t, sizeof t, "0x%x", v);

    assert(b != NULL);
    assert(k > 0 && (size_t)k < sizeof t);

    if (k > 0) put(b, t);
}

/* ---- The mnemonic and what it takes to pin one entry ---- */

uint32_t
lt_gansm(const char *mnem, lt_gtgt_t t)
{
    uint32_t n = 0u;

    assert(mnem != NULL);
    assert(t < LT_G_COUNT);

    for (uint32_t k = 0; k < lt_gcn_insn; k++) {
        const lt_gi_t *g = &lt_gcn_ins[k];

        if ((uint32_t)t < g->lo || (uint32_t)t > g->hi) continue;
        if (strcmp(g->mnem, mnem) != 0) continue;
        n++;
    }
    return n;
}

const lt_gfmt_t *
lt_gafmt(const char *name, lt_gtgt_t t)
{
    assert(name != NULL);
    assert(t < LT_G_COUNT);

    for (uint32_t k = 0; k < lt_gcn_fmtn; k++) {
        const lt_gfmt_t *f = &lt_gcn_fmt[k];

        if (f->tgt != (uint8_t)t) continue;
        if (strcmp(f->name, name) == 0) return f;
    }
    return NULL;
}

/* ---- Print ---- */

static void pflds(buf_t *b, const lt_gfmt_t *f, const lt_inst_t *i,
                  lt_gtgt_t t)
{
    char v[LT_MAX_GNAME * 2u];

    assert(b != NULL && f != NULL && i != NULL);
    assert(f->nfld <= LT_GF_COUNT);

    for (uint32_t k = 0; k < f->nfld; k++) {
        const lt_gfld_t *x = &lt_gcn_fld[f->fbase + k];

        if (x->id >= LT_GF_COUNT || x->id == (uint8_t)LT_GF_OP) continue;
        put(b, " ");
        put(b, lt_gcn_fnm[x->id]);
        put(b, "=");
        if (lt_gaov(v, (uint32_t)sizeof v, x->id,
                    (uint32_t)(x->hi - x->lo + 1u), i->f[x->id], t) != LT_OK)
            b->bad = 1;
        else
            put(b, v);
    }
}

lt_res_t
lt_gapr(char *out, uint32_t n, const lt_inst_t *i, lt_gtgt_t t)
{
    const lt_gfmt_t *f;
    buf_t            b;

    assert(out != NULL && i != NULL);
    assert(n > 1u && t < LT_G_COUNT);

    out[0] = '\0';
    if (i->mnem == NULL || i->fmt == NULL)
        return LT_W0(LT_W_NODECODE, LT_EHOLE);
    f = lt_gafmt(i->fmt, t);
    if (f == NULL) return LT_W1(LT_W_NOMNEM, LT_EHOLE, i->fmt);

    b.p = out; b.n = n; b.at = 0u; b.bad = 0;
    put(&b, i->mnem);
    if (lt_gansm(i->mnem, t) > 1u) { put(&b, "@"); put(&b, f->name); }
    pflds(&b, f, i, t);
    if (i->len > f->ndw) { put(&b, " lit="); putx(&b, i->lit); }
    return b.bad != 0 ? LT_ETRUNC : LT_OK;
}
