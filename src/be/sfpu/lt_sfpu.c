/*
 * lt_sfpu.c — Lingua to Tensix SFPU.
 *
 * Eight general purpose LRegs and nowhere to spill to, so a block that
 * needs a ninth live value is refused rather than half emitted.
 *
 * Nothing cross-lane runs here either, so the whole lane class refuses on
 * nowave. The SFPU has two pieces of cross-lane hardware and neither one
 * reaches; spec/ttx/lower.spec says why, since that is where this back
 * end's reasoning lives.
 *
 * Every rounding mode but nearest-even refuses, and the ISA document is
 * why rather than an untested guess. SFPMAD rounds once, always to
 * nearest with ties to even, and neither Mod1 nor any LaneConfig field
 * selects otherwise; SFPADD and SFPMUL defer to it. Toward an infinity
 * appears nowhere in the coprocessor at all. Toward zero exists only as
 * an SFPSTOCHRND conversion mode, only on Blackhole, and the same
 * document records it rounding away from zero for some inputs.
 *
 * This one exists because Tenstorrent were kind enough to send me a
 * Blackhole. Quite a lot of it comes from bits I've dabbled with in other
 * compilers, extended slightly to live within eight registers. It grows
 * whenever I get curious about the card again.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_sfpu.h"
#include "lt_ir.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Registers ---- */

#define R_ZERO 9u
#define R_ONE  10u
#define R_NONE 0xFFu

/* ---- Instructions ---- */

typedef enum {
    I_NOP, I_MOV, I_ABS, I_NOT, I_AND, I_OR, I_XOR, I_LZ, I_IADD,
    I_MAD, I_FADD, I_FMUL, I_SETCC, I_PUSHC, I_POPC, I_COMPC, I_ENCC,
    I_LOADI,
    I_RECIP, I_SHFT, I_CAST, I_ADDI, I_EXEXP, I_EXMAN,
    I_LD, I_ST,
    I_COUNT
} ins_t;

#define M_ALL 10u

typedef struct {
    const char *mn;
    uint8_t     op;
    uint8_t     bh;
    uint8_t     two;
} ui_t;

/* per tt-isa TensixCoprocessor/VectorUnit.md */
static const ui_t ins[I_COUNT] = {
    [I_NOP]   = { "SFPNOP",    0x8Fu, 0u, 0u },
    [I_MOV]   = { "SFPMOV",    0x7Cu, 0u, 0u },
    [I_ABS]   = { "SFPABS",    0x7Du, 0u, 0u },
    [I_NOT]   = { "SFPNOT",    0x80u, 0u, 0u },
    [I_AND]   = { "SFPAND",    0x7Eu, 0u, 0u },
    [I_OR]    = { "SFPOR",     0x7Fu, 0u, 0u },
    [I_XOR]   = { "SFPXOR",    0x8Du, 0u, 0u },
    [I_LZ]    = { "SFPLZ",     0x81u, 0u, 0u },
    [I_IADD]  = { "SFPIADD",   0x79u, 0u, 0u },
    [I_MAD]   = { "SFPMAD",    0x84u, 0u, 1u },
    [I_FADD]  = { "SFPADD",    0x85u, 0u, 1u },
    [I_FMUL]  = { "SFPMUL",    0x86u, 0u, 1u },
    [I_SETCC] = { "SFPSETCC",  0x7Bu, 0u, 0u },
    [I_PUSHC] = { "SFPPUSHC",  0x87u, 0u, 0u },
    [I_POPC]  = { "SFPPOPC",   0x88u, 0u, 0u },
    [I_COMPC] = { "SFPCOMPC",  0x8Bu, 0u, 0u },
    [I_ENCC]  = { "SFPENCC",   0x8Au, 0u, 0u },
    [I_LOADI] = { "SFPLOADI",  0x71u, 0u, 0u },
    [I_RECIP] = { "SFPARECIP", 0x99u, 1u, 0u },
    [I_SHFT]  = { "SFPSHFT",   0x7Au, 0u, 0u },
    [I_CAST]  = { "SFPCAST",   0x90u, 1u, 0u },
    [I_ADDI]  = { "SFPADDI",   0x75u, 0u, 1u },
    [I_EXEXP] = { "SFPEXEXP",  0x77u, 0u, 0u },
    [I_EXMAN] = { "SFPEXMAN",  0x78u, 0u, 0u },
    [I_LD]    = { "SFPLOAD",   0x70u, 0u, 0u },
    [I_ST]    = { "SFPSTORE",  0x72u, 0u, 0u }
};

/* ---- Words ---- */

static uint32_t w4(uint32_t k, uint32_t im, uint32_t c, uint32_t d, uint32_t m)
{
    return ((uint32_t)ins[k].op << 24) | ((im & 0xFFFu) << 12)
         | ((c & 0xFu) << 8) | ((d & 0xFu) << 4) | (m & 0xFu);
}

static uint32_t wmad(uint32_t k, uint32_t a, uint32_t b, uint32_t c,
                     uint32_t d, uint32_t m)
{
    return ((uint32_t)ins[k].op << 24) | ((a & 0xFFu) << 16)
         | ((b & 0xFu) << 12) | ((c & 0xFu) << 8)
         | ((d & 0xFu) << 4) | (m & 0xFu);
}

static uint32_t wmem(const lt_umod_t *u, uint32_t k, uint32_t r, uint32_t am,
                     uint32_t im)
{
    /* per tt-isa TensixCoprocessor/SFPLOAD.md */
    uint32_t sh = (u->tgt == LT_T_BLACKHOLE) ? 13u : 14u;

    return ((uint32_t)ins[k].op << 24) | ((r & 0xFu) << 20)
         | (M_ALL << 16) | ((am & 7u) << sh) | (im & ((1u << sh) - 1u));
}

static uint32_t waddi(uint32_t im, uint32_t d, uint32_t m)
{
    /* per tt-isa TensixCoprocessor/SFPADDI.md */
    return ((uint32_t)ins[I_ADDI].op << 24) | ((im & 0xFFFFu) << 8)
         | ((d & 0xFu) << 4) | (m & 0xFu);
}

static uint32_t wldi(uint32_t d, uint32_t m, uint32_t im)
{
    return ((uint32_t)ins[I_LOADI].op << 24) | ((d & 0xFu) << 20)
         | ((m & 0xFu) << 16) | (im & 0xFFFFu);
}

/* ---- Refusals ---- */

static void nope(lt_umod_t *u, uint16_t c, lt_res_t r, const char *w,
                 uint32_t at, uint32_t a)
{
    lt_wput(c, r, w, at, a, 0u);
    u->nerr++;
}

static int blind(uint32_t k, uint32_t w, uint32_t r)
{
    assert(k < (uint32_t)I_COUNT);
    assert(r < 16u);

    /* per tt-isa BlackholeA0/TensixCoprocessor/SFPMAD.md */
    if (k == (uint32_t)I_IADD) return ((w >> 4) & 0xFu) == r;
    if (k == (uint32_t)I_AND || k == (uint32_t)I_OR)
        return (w & 1u) != 0u && ((w >> 12) & 0xFu) == r;
    return 0;
}

static int reads(const lt_umod_t *u, uint32_t k, uint32_t w, uint32_t r)
{
    assert(u != NULL);
    assert(k < (uint32_t)I_COUNT);

    if (u->tgt == LT_T_BLACKHOLE) return blind(k, w, r);
    switch ((ins_t)k) {
    case I_NOP: case I_LOADI: case I_LD:
        return 0;
    case I_ST:
        /* per tt-llk tt_llk_wormhole_b0/common/inc/ckernel_ops.h */
        return ((w >> 20) & 0xFu) == r;
    case I_MAD: case I_FADD: case I_FMUL:
        /* per tt-llk tt_llk_wormhole_b0/common/inc/ckernel_ops.h */
        return ((w >> 16) & 0xFFu) == r || ((w >> 12) & 0xFu) == r
            || ((w >> 8) & 0xFu) == r;
    case I_ADDI:
        /* per tt-llk tt_llk_wormhole_b0/common/inc/ckernel_ops.h */
        return ((w >> 4) & 0xFu) == r;
    case I_MOV: case I_ABS: case I_NOT: case I_AND: case I_OR: case I_XOR:
    case I_LZ: case I_IADD: case I_SETCC: case I_PUSHC: case I_POPC:
    case I_COMPC: case I_ENCC: case I_RECIP: case I_SHFT: case I_CAST:
    case I_EXEXP: case I_EXMAN: case I_COUNT:
    default:
        /* per tt-llk tt_llk_wormhole_b0/common/inc/ckernel_ops.h */
        return ((w >> 8) & 0xFu) == r || ((w >> 4) & 0xFu) == r;
    }
}

static void put(lt_umod_t *u, uint32_t k, uint32_t w, uint32_t at)
{
    int gap = (u->late != R_NONE && reads(u, k, w, u->late));

    if (u->n + (gap ? 1u : 0u) >= LT_MAX_UINS) {
        nope(u, LT_W_CODEFULL, LT_EFULL, ins[k].mn, at, LT_MAX_UINS);
        return;
    }
    if (ins[k].bh != 0u && u->tgt != LT_T_BLACKHOLE) {
        nope(u, LT_W_NOOP, LT_EISA, ins[k].mn, at, 0u);
        return;
    }
    if (gap) u->code[u->n++] = w4(I_NOP, 0u, 0u, 0u, 0u);
    u->code[u->n++] = w;
    u->late = (ins[k].two != 0u) ? (uint8_t)((w >> 4) & 0xFu) : (uint8_t)R_NONE;
}

/* ---- Types ---- */

static int is32(uint8_t t)
{
    return t == (uint8_t)LT_IT_B32 || t == (uint8_t)LT_IT_U32
        || t == (uint8_t)LT_IT_I32 || t == (uint8_t)LT_IT_F32;
}

static int isf(uint8_t t) { return t == (uint8_t)LT_IT_F32; }

static int isi(uint8_t t)
{
    return t == (uint8_t)LT_IT_I32 || t == (uint8_t)LT_IT_U32;
}

/* ---- Allocation ---- */

static uint32_t rof(const lt_umod_t *u, int32_t v)
{
    if (v < 0 || v >= (int32_t)LT_MAX_BVAL || u->home[v] < 0) return R_NONE;
    return (uint32_t)u->home[v];
}

static int32_t fslot(const lt_umod_t *u)
{
    uint32_t s;

    for (s = 0; s < u->win.n && s < LT_MAX_USLOT; s++)
        if (u->held[s] == 0u) return (int32_t)s;
    return -1;
}

static uint32_t evict(lt_umod_t *u, uint32_t avoid, uint32_t at)
{
    uint32_t r, best = R_NONE, bl = 0u;
    int32_t  s, v;

    if (u->spill == 0u) return R_NONE;
    for (r = 0; r < LT_U_LREG; r++) {
        v = u->reg[r];
        if ((avoid & (1u << r)) != 0u || v == LT_V_NONE) continue;
        if (best == R_NONE || u->last[v] >= bl) { best = r; bl = u->last[v]; }
    }
    s = fslot(u);
    if (best == R_NONE || s < 0) return R_NONE;
    v = u->reg[best];
    put(u, I_ST, wmem(u, I_ST, best, u->win.amod,
                      u->win.imm + 2u * (uint32_t)s), at);
    u->held[s] = 1u;
    u->slot[v] = (int16_t)s;
    u->reg[best] = LT_V_NONE;
    u->home[v] = -1;
    u->nspill++;
    return best;
}

static uint32_t alloc(lt_umod_t *u, int32_t v, uint32_t avoid, uint32_t at)
{
    uint32_t r;

    if (v < 0 || v >= (int32_t)LT_MAX_BVAL) return R_NONE;
    if (u->home[v] >= 0) return (uint32_t)u->home[v];
    for (r = 0; r < LT_U_LREG; r++) {
        if (u->reg[r] != LT_V_NONE) continue;
        if ((avoid & (1u << r)) != 0u) continue;
        u->reg[r] = v;
        u->home[v] = (int8_t)r;
        return r;
    }
    r = evict(u, avoid, at);
    if (r == R_NONE) return R_NONE;
    u->reg[r] = v;
    u->home[v] = (int8_t)r;
    return r;
}

static uint32_t use(lt_umod_t *u, int32_t v, uint32_t avoid, uint32_t at)
{
    uint32_t r = rof(u, v);
    int32_t  s;

    if (r != R_NONE) return r;
    if (v < 0 || v >= (int32_t)LT_MAX_BVAL || u->slot[v] < 0) return R_NONE;
    s = u->slot[v];
    u->slot[v] = -1;
    r = alloc(u, v, avoid, at);
    if (r == R_NONE) { u->slot[v] = (int16_t)s; return R_NONE; }
    put(u, I_LD, wmem(u, I_LD, r, u->win.amod,
                      u->win.imm + 2u * (uint32_t)s), at);
    u->held[s] = 0u;
    return r;
}

static void drop(lt_umod_t *u, int32_t v)
{
    assert(u != NULL);
    assert(LT_MAX_BVAL > 0u);

    if (v < 0 || v >= (int32_t)LT_MAX_BVAL) return;
    if (u->slot[v] >= 0) { u->held[u->slot[v]] = 0u; u->slot[v] = -1; }
    if (u->home[v] < 0) return;
    u->reg[u->home[v]] = LT_V_NONE;
    u->home[v] = -1;
}

static void kill(lt_umod_t *u, const lt_bin_t *n, uint32_t i, uint32_t st)
{
    uint32_t k;
    int32_t v;

    for (k = st; k < n->na; k++) {
        v = n->a[k];
        if (v >= 0 && v < (int32_t)LT_MAX_BVAL && u->last[v] == i) drop(u, v);
    }
}

/* ---- Planning ---- */

static void plan(lt_umod_t *u, const lt_blk_t *b)
{
    uint32_t i, k, st;
    const lt_bin_t *n;
    int32_t v;

    for (i = 0; i < LT_U_LREG; i++) u->reg[i] = LT_V_NONE;
    memset(u->home, -1, sizeof u->home);
    memset(u->last, 0, sizeof u->last);
    memset(u->nuse, 0, sizeof u->nuse);
    memset(u->zuse, 0, sizeof u->zuse);
    memset(u->kz, 0, sizeof u->kz);
    memset(u->kgot, 0, sizeof u->kgot);
    memset(u->kval, 0, sizeof u->kval);
    memset(u->skip, 0, sizeof u->skip);
    memset(u->uop, 0, sizeof u->uop);
    memset(u->held, 0, sizeof u->held);
    for (i = 0; i < LT_MAX_BVAL; i++) u->slot[i] = -1;
    for (i = 0; i < b->nval; i++) { u->csrc[i] = LT_V_NONE; u->def[i] = 0u; }

    for (i = 0; i < b->nins; i++) {
        n = &b->ins[i];
        if (n->op >= lt_ir_opn) continue;
        if ((lt_ir_ops[n->op].flags & LT_IF_LABEL) != 0u) continue;
        st = ((lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u) ? 0u : 1u;
        if (st == 1u && n->na > 0u) {
            v = n->a[0];
            if (v >= 0 && v < (int32_t)b->nval) u->def[v] = i;
            if (v >= 0 && v < (int32_t)b->nval
                && n->op == (uint8_t)LT_IR_CONST && n->imm == 0 && is32(n->ty))
                u->kz[v] = 1u;
        }
        for (k = st; k < n->na; k++) {
            v = n->a[k];
            if (v < 0 || v >= (int32_t)b->nval) continue;
            u->last[v] = i;
            u->uop[v] = n->op;
            if (u->nuse[v] < 0xFFFFu) u->nuse[v]++;
        }
    }
}

static uint32_t ccmod(int64_t m)
{
    if (m == (int64_t)LT_CM_LT) return 0u;
    if (m == (int64_t)LT_CM_NE) return 2u;
    if (m == (int64_t)LT_CM_GE) return 4u;
    if (m == (int64_t)LT_CM_EQ) return 6u;
    return R_NONE;
}

static int fusbl(const lt_umod_t *u, const lt_blk_t *b, uint32_t i)
{
    const lt_bin_t *n = &b->ins[i];
    int32_t d = n->a[0];
    int32_t z = n->a[2];

    if (n->op != (uint8_t)LT_IR_CMP || n->na != 3u) return 0;
    if (!isi(n->ty) && n->ty != (uint8_t)LT_IT_B32) return 0;
    if (ccmod(n->imm) == R_NONE) return 0;
    if (d < 0 || d >= (int32_t)b->nval || z < 0 || z >= (int32_t)b->nval) return 0;
    if (u->kz[z] == 0u) return 0;
    if (u->nuse[d] != 1u || u->uop[d] != (uint8_t)LT_IR_ANDEXEC) return 0;
    return n->a[1] >= 0 && n->a[1] < (int32_t)b->nval;
}

static void fuse(lt_umod_t *u, const lt_blk_t *b)
{
    uint32_t i;
    int32_t d, z;

    for (i = 0; i < b->nins; i++) {
        if (!fusbl(u, b, i)) continue;
        d = b->ins[i].a[0];
        z = b->ins[i].a[2];
        u->skip[i] = 1u;
        u->csrc[d] = b->ins[i].a[1];
        u->cmod[d] = (uint8_t)ccmod(b->ins[i].imm);
        if (u->zuse[z] < 0xFFFFu) u->zuse[z]++;
    }
    for (i = 0; i < b->nval; i++)
        if (u->kz[i] != 0u && u->nuse[i] > 0u && u->nuse[i] == u->zuse[i])
            u->skip[u->def[i]] = 1u;
}

/* ---- Constants the block already settled ---- */

static int kof(const lt_umod_t *u, int32_t v, uint32_t *out)
{
    assert(u != NULL && out != NULL);
    assert(LT_MAX_BVAL > 0u);

    if (v < 0 || v >= (int32_t)LT_MAX_BVAL || u->kgot[v] == 0u) return 0;
    *out = u->kval[v];
    return 1;
}

static uint32_t kdo(uint32_t op, uint32_t p, uint32_t q, int *ok)
{
    assert(ok != NULL);
    assert(*ok == 1);

    if (op == (uint8_t)LT_IR_MOV)  return p;
    if (op == (uint8_t)LT_IR_BAND) return p & q;
    if (op == (uint8_t)LT_IR_BOR)  return p | q;
    if (op == (uint8_t)LT_IR_BXOR) return p ^ q;
    if (op == (uint8_t)LT_IR_BNOT) return ~p;
    if (op == (uint8_t)LT_IR_IADD) return p + q;
    if (op == (uint8_t)LT_IR_ISUB) return p - q;
    if (op == (uint8_t)LT_IR_INEG) return (uint32_t)(-(int32_t)p);
    *ok = 0;
    return 0u;
}

static void kfold(lt_umod_t *u, const lt_bin_t *n)
{
    uint32_t p = 0u, q = 0u;
    int32_t  d;
    int      ok = 1;

    assert(u != NULL && n != NULL);
    assert(n->na <= LT_MAX_LARG);

    if (n->na == 0u || n->op >= lt_ir_opn) return;
    if ((lt_ir_ops[n->op].flags & (LT_IF_SINK | LT_IF_LABEL)) != 0u) return;
    d = n->a[0];
    if (d < 0 || d >= (int32_t)LT_MAX_BVAL) return;
    u->kgot[d] = 0u;
    if (!is32(n->ty)) return;
    if (n->op == (uint8_t)LT_IR_CONST) {
        u->kval[d] = (uint32_t)(n->imm & 0xFFFFFFFFll);
        u->kgot[d] = 1u;
        return;
    }
    if (n->na < 2u || !kof(u, n->a[1], &p)) return;
    if (n->na > 3u) return;
    if (n->na == 3u && !kof(u, n->a[2], &q)) return;
    p = kdo(n->op, p, q, &ok);
    if (!ok) return;
    u->kval[d] = p;
    u->kgot[d] = 1u;
}

/* ---- One source ---- */

static void un(lt_umod_t *u, const lt_bin_t *n, uint32_t i)
{
    uint32_t k = I_MOV, m = 0u, s, d;

    if (n->op == (uint8_t)LT_IR_MOV && !is32(n->ty)) { k = I_COUNT; }
    else if (n->op == (uint8_t)LT_IR_FNEG) { m = 1u; k = isf(n->ty) ? I_MOV : I_COUNT; }
    else if (n->op == (uint8_t)LT_IR_FABS) { m = 1u; k = isf(n->ty) ? I_ABS : I_COUNT; }
    else if (n->op == (uint8_t)LT_IR_BNOT) { k = is32(n->ty) ? I_NOT : I_COUNT; }
    else if (n->op == (uint8_t)LT_IR_BCLZ) { k = is32(n->ty) ? I_LZ : I_COUNT; }
    else if (n->op == (uint8_t)LT_IR_FRCP) { k = isf(n->ty) ? I_RECIP : I_COUNT; }

    if (k == I_COUNT) {
        nope(u, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line, n->op);
        return;
    }
    s = use(u, n->a[1], 0u, n->line);
    if (s == R_NONE) { nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, 1u); return; }
    kill(u, n, i, 1u);
    d = alloc(u, n->a[0], 0u, n->line);
    if (d == R_NONE) { nope(u, LT_W_NOHREG, LT_EFULL, lt_irnm(n->op), n->line, LT_U_LREG); return; }
    put(u, k, w4(k, 0u, s, d, m), n->line);
}

/* ---- Two address ---- */

static void two(lt_umod_t *u, const lt_bin_t *n, uint32_t i)
{
    uint32_t k = I_COUNT, m = 0u, a, c, d, keep;

    if (n->op == (uint8_t)LT_IR_BAND && is32(n->ty)) k = I_AND;
    if (n->op == (uint8_t)LT_IR_BOR  && is32(n->ty)) k = I_OR;
    if (n->op == (uint8_t)LT_IR_BXOR && is32(n->ty)) k = I_XOR;
    if (n->op == (uint8_t)LT_IR_IADD && isi(n->ty))  { k = I_IADD; m = 4u; }
    if (n->op == (uint8_t)LT_IR_ISUB && isi(n->ty))  { k = I_IADD; m = 6u; }
    if (k == I_COUNT) {
        nope(u, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line, n->op);
        return;
    }
    a = use(u, n->a[(m == 6u) ? 2 : 1], 0u, n->line);
    c = (a == R_NONE) ? R_NONE
        : use(u, n->a[(m == 6u) ? 1 : 2], 1u << a, n->line);
    if (a == R_NONE || c == R_NONE) {
        nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, 1u);
        return;
    }
    kill(u, n, i, 1u);
    keep = 1u << c;
    d = alloc(u, n->a[0], keep, n->line);
    if (d == R_NONE || (d == c && d != a)) {
        nope(u, LT_W_NOHREG, LT_EFULL, lt_irnm(n->op), n->line, LT_U_LREG);
        return;
    }
    if (d != a) put(u, I_MOV, w4(I_MOV, 0u, a, d, 0u), n->line);
    put(u, k, w4(k, 0u, c, d, m), n->line);
}

/* ---- Shift, negate, absolute value ---- */

static void shf(lt_umod_t *u, const lt_bin_t *n, uint32_t i)
{
    uint32_t m = 1u, im, a, d, c = 0u;

    if (!is32(n->ty)) {
        nope(u, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line, n->op);
        return;
    }
    if (n->na != 3u || !kof(u, n->a[2], &c)) {
        nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, 2u);
        return;
    }
    c &= 31u;
    im = (n->op == (uint8_t)LT_IR_BSHL) ? c : ((0u - c) & 0xFFFu);
    if (n->op == (uint8_t)LT_IR_BSAR) {
        if (u->tgt != LT_T_BLACKHOLE) {
            nope(u, LT_W_NOOP, LT_EISA, lt_irnm(n->op), n->line, 2u);
            return;
        }
        m = 3u;
    }
    a = use(u, n->a[1], 0u, n->line);
    if (a == R_NONE) { nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, 1u); return; }
    kill(u, n, i, 1u);
    d = alloc(u, n->a[0], 0u, n->line);
    if (d == R_NONE) { nope(u, LT_W_NOHREG, LT_EFULL, lt_irnm(n->op), n->line, LT_U_LREG); return; }
    if (d != a) put(u, I_MOV, w4(I_MOV, 0u, a, d, 0u), n->line);
    put(u, I_SHFT, w4(I_SHFT, im, 0u, d, m), n->line);
}

/* ---- Bitfield extract ---- */

static uint32_t shk(const lt_umod_t *u, const lt_blk_t *b, int32_t v)
{
    const lt_bin_t *n;

    assert(u != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    if (v < 0 || v >= (int32_t)b->nval || u->def[v] >= b->nins) return 32u;
    n = &b->ins[u->def[v]];
    if (n->op != (uint8_t)LT_IR_CONST || n->na == 0u || n->a[0] != v) return 32u;
    if (n->imm < 0 || n->imm > 31) return 32u;
    return (uint32_t)n->imm;
}

static uint32_t bfxof(const lt_umod_t *u, const lt_blk_t *b, uint32_t i,
                      uint32_t *at)
{
    const lt_bin_t *n = &b->ins[i];
    const lt_bin_t *m;
    uint32_t        ka, kb;
    int32_t         v;

    assert(u != NULL && b != NULL && at != NULL);
    assert(i < b->nins);

    if (n->op != (uint8_t)LT_IR_BSHR || n->na != 3u || !is32(n->ty)) return I_COUNT;
    v = n->a[1];
    if (v < 0 || v >= (int32_t)b->nval || u->nuse[v] != 1u) return I_COUNT;
    if (u->def[v] >= i) return I_COUNT;
    m = &b->ins[u->def[v]];
    if (m->op != (uint8_t)LT_IR_BSHL || m->na != 3u || m->a[0] != v) return I_COUNT;
    if (!is32(m->ty)) return I_COUNT;
    ka = shk(u, b, m->a[2]);
    kb = shk(u, b, n->a[2]);
    *at = u->def[v];
    /* per tt-isa TensixCoprocessor/SFPEXEXP.md */
    if (ka == 1u && kb == 24u) return I_EXEXP;
    /* per tt-isa TensixCoprocessor/SFPEXMAN.md */
    if (ka == 9u && kb == 9u)  return I_EXMAN;
    return I_COUNT;
}

static void bfxp(lt_umod_t *u, const lt_blk_t *b)
{
    uint32_t i, at;

    assert(u != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (i = 0; i < b->nins; i++) {
        at = 0u;
        if (bfxof(u, b, i, &at) != I_COUNT) u->skip[at] = 1u;
    }
}

static void bfx(lt_umod_t *u, const lt_blk_t *b, uint32_t i, uint32_t k,
                uint32_t at)
{
    const lt_bin_t *n = &b->ins[i];
    int32_t         sv = b->ins[at].a[1];
    uint32_t        a, d;

    a = use(u, sv, 0u, n->line);
    if (a == R_NONE) { nope(u, LT_W_NOOP, LT_EHOLE, ins[k].mn, n->line, 1u); return; }
    kill(u, n, i, 1u);
    if (u->last[sv] == at) drop(u, sv);
    d = alloc(u, n->a[0], 0u, n->line);
    if (d == R_NONE) { nope(u, LT_W_NOHREG, LT_EFULL, ins[k].mn, n->line, LT_U_LREG); return; }
    put(u, k, w4(k, 0u, a, d, 1u), n->line);
}

static void neg(lt_umod_t *u, const lt_bin_t *n, uint32_t i)
{
    uint32_t a, d;

    if (!isi(n->ty)) {
        nope(u, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line, n->op);
        return;
    }
    a = use(u, n->a[1], 0u, n->line);
    if (a == R_NONE) { nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, 1u); return; }
    kill(u, n, i, 1u);
    d = alloc(u, n->a[0], 0u, n->line);
    if (d == R_NONE) { nope(u, LT_W_NOHREG, LT_EFULL, lt_irnm(n->op), n->line, LT_U_LREG); return; }
    if (d != a) put(u, I_MOV, w4(I_MOV, 0u, a, d, 0u), n->line);
    put(u, I_IADD, w4(I_IADD, 0u, R_ZERO, d, 6u), n->line);
}

static int32_t negof(const lt_umod_t *u, const lt_blk_t *b, uint32_t i,
                     uint32_t *at)
{
    const lt_bin_t *n = &b->ins[i];
    const lt_bin_t *m;
    int32_t         g, sv;
    uint32_t        k;

    if (n->op != (uint8_t)LT_IR_IMAX || n->na != 3u || !isi(n->ty))
        return LT_V_NONE;
    for (k = 1u; k < 3u; k++) {
        g  = n->a[k];
        sv = n->a[3u - k];
        if (g < 0 || g >= (int32_t)b->nval || sv < 0) continue;
        if (u->nuse[g] != 1u || u->def[g] >= i) continue;
        m = &b->ins[u->def[g]];
        if (m->op != (uint8_t)LT_IR_INEG || m->na != 2u) continue;
        if (m->ty != n->ty || m->a[1] != sv) continue;
        *at = u->def[g];
        return sv;
    }
    return LT_V_NONE;
}

static void fabsp(lt_umod_t *u, const lt_blk_t *b)
{
    uint32_t i, at;

    assert(u != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    if (u->tgt != LT_T_BLACKHOLE) return;
    for (i = 0; i < b->nins; i++) {
        at = 0u;
        if (negof(u, b, i, &at) != LT_V_NONE) u->skip[at] = 1u;
    }
}

static void iabs(lt_umod_t *u, const lt_bin_t *n, uint32_t i, int32_t sv)
{
    uint32_t a, d;

    a = use(u, sv, 0u, n->line);
    if (a == R_NONE) { nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, 1u); return; }
    kill(u, n, i, 1u);
    d = alloc(u, n->a[0], 0u, n->line);
    if (d == R_NONE) { nope(u, LT_W_NOHREG, LT_EFULL, lt_irnm(n->op), n->line, LT_U_LREG); return; }
    put(u, I_CAST, w4(I_CAST, 0u, a, d, 2u), n->line);
}

static void lanei(lt_umod_t *u, const lt_bin_t *n)
{
    uint32_t d;

    if (n->imm != (int64_t)LT_SR_LANE || !is32(n->ty)) {
        nope(u, LT_W_NOOP, LT_EHOLE, lt_srnm((uint32_t)n->imm), n->line,
             (uint32_t)n->imm);
        return;
    }
    d = alloc(u, n->a[0], 0u, n->line);
    if (d == R_NONE) { nope(u, LT_W_NOHREG, LT_EFULL, lt_irnm(n->op), n->line, LT_U_LREG); return; }
    put(u, I_MOV, w4(I_MOV, 0u, 15u, d, 0u), n->line);
    put(u, I_SHFT, w4(I_SHFT, 0xFFFu, 0u, d, 1u), n->line);
}

/* ---- Three source ---- */

static uint32_t msk(uint32_t r)
{
    return (r < LT_U_LREG) ? (1u << r) : 0u;
}

static void mad(lt_umod_t *u, const lt_bin_t *n, uint32_t i)
{
    uint32_t k, a, b, c, d;

    if (!isf(n->ty)) {
        nope(u, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line, n->op);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FMA) {
        k = I_MAD;
        a = use(u, n->a[1], 0u, n->line);
        b = use(u, n->a[2], msk(a), n->line);
        c = use(u, n->a[3], msk(a) | msk(b), n->line);
    } else if (n->op == (uint8_t)LT_IR_FADD) {
        k = I_FADD;
        a = R_ONE;
        b = use(u, n->a[1], 0u, n->line);
        c = use(u, n->a[2], msk(b), n->line);
    } else {
        k = I_FMUL;
        a = use(u, n->a[1], 0u, n->line);
        b = use(u, n->a[2], msk(a), n->line);
        c = R_ZERO;
    }
    if (a == R_NONE || b == R_NONE || c == R_NONE) {
        nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, 1u);
        return;
    }
    kill(u, n, i, 1u);
    d = alloc(u, n->a[0], 0u, n->line);
    if (d == R_NONE) { nope(u, LT_W_NOHREG, LT_EFULL, lt_irnm(n->op), n->line, LT_U_LREG); return; }
    put(u, k, wmad(k, a, b, c, d, 0u), n->line);
}

/* ---- Float add against a bfloat16 literal ---- */

static int addiv(const lt_umod_t *u, const lt_bin_t *n, uint32_t *im,
                 int32_t *sv)
{
    uint32_t k = 0u;

    assert(u != NULL && n != NULL);
    assert(im != NULL && sv != NULL);

    if (n->op != (uint8_t)LT_IR_FADD || n->na != 3u || !isf(n->ty)) return 0;
    if (kof(u, n->a[2], &k) && (k & 0xFFFFu) == 0u) { *sv = n->a[1]; }
    else if (kof(u, n->a[1], &k) && (k & 0xFFFFu) == 0u) { *sv = n->a[2]; }
    else return 0;
    *im = k >> 16;
    return 1;
}

static void addi(lt_umod_t *u, const lt_bin_t *n, uint32_t i, uint32_t im,
                 int32_t sv)
{
    uint32_t a, d;

    a = use(u, sv, 0u, n->line);
    if (a == R_NONE) { nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, 1u); return; }
    kill(u, n, i, 1u);
    d = alloc(u, n->a[0], 0u, n->line);
    if (d == R_NONE) { nope(u, LT_W_NOHREG, LT_EFULL, lt_irnm(n->op), n->line, LT_U_LREG); return; }
    if (d != a) put(u, I_MOV, w4(I_MOV, 0u, a, d, 0u), n->line);
    put(u, I_ADDI, waddi(im, d, 0u), n->line);
}

/* ---- Constants ---- */

static void kon(lt_umod_t *u, const lt_bin_t *n, uint32_t i)
{
    uint32_t v, d;

    (void)i;
    if (!is32(n->ty)) {
        nope(u, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line, n->op);
        return;
    }
    if (n->imm < -2147483648LL || n->imm > 4294967295LL) {
        nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, 32u);
        return;
    }
    v = (uint32_t)(n->imm & 0xFFFFFFFFLL);
    d = alloc(u, n->a[0], 0u, n->line);
    if (d == R_NONE) { nope(u, LT_W_NOHREG, LT_EFULL, lt_irnm(n->op), n->line, LT_U_LREG); return; }
    if (v <= 0xFFFFu) { put(u, I_LOADI, wldi(d, 2u, v), n->line); return; }
    if (v >= 0xFFFF8000u) { put(u, I_LOADI, wldi(d, 4u, v & 0xFFFFu), n->line); return; }
    put(u, I_LOADI, wldi(d, 0u, v >> 16), n->line);
    put(u, I_LOADI, wldi(d, 10u, v & 0xFFFFu), n->line);
}

/* ---- Exec ---- */

static void xec(lt_umod_t *u, const lt_bin_t *n, uint32_t i)
{
    uint32_t c, m;
    int32_t p;

    if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
        if (u->depth >= LT_MAX_UDEP) {
            nope(u, LT_W_EXECBAL, LT_EFULL, lt_irnm(n->op), n->line, LT_MAX_UDEP);
            return;
        }
        u->depth++;
        put(u, I_PUSHC, w4(I_PUSHC, 0u, 0u, 0u, 0u), n->line);
        return;
    }
    if (n->op == (uint8_t)LT_IR_POPEXEC) {
        if (u->depth == 0u) {
            nope(u, LT_W_EXECBAL, LT_EBAD, lt_irnm(n->op), n->line, 0u);
            return;
        }
        u->depth--;
        put(u, I_POPC, w4(I_POPC, 0u, 0u, 0u, 0u), n->line);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ELSEEXEC) {
        if (u->depth == 0u) {
            nope(u, LT_W_EXECBAL, LT_EBAD, lt_irnm(n->op), n->line, 0u);
            return;
        }
        put(u, I_COMPC, w4(I_COMPC, 0u, 0u, 0u, 0u), n->line);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ALLEXEC) {
        /* per tt-isa TensixCoprocessor/SFPENCC.md */
        put(u, I_ENCC, w4(I_ENCC, 3u, 0u, 0u, 10u), n->line);
        return;
    }
    p = n->a[0];
    if (p >= 0 && p < (int32_t)LT_MAX_BVAL && u->csrc[p] != LT_V_NONE) {
        c = use(u, u->csrc[p], 0u, n->line);
        m = u->cmod[p];
    } else {
        c = use(u, p, 0u, n->line);
        m = 2u;
    }
    if (c == R_NONE) { nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, 0u); return; }
    kill(u, n, i, 0u);
    put(u, I_SETCC, w4(I_SETCC, 0u, c, 0u, m), n->line);
}

/* ---- Dispatch ---- */

static int rndok(lt_umod_t *u, const lt_bin_t *n)
{
    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return 1;
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) return 1;
    nope(u, LT_W_NORND, LT_EHOLE, lt_rmnm(LT_CRND(n->imm)), n->line,
         LT_CRND(n->imm));
    return 0;
}

static void maxi(lt_umod_t *u, const lt_blk_t *b, const lt_bin_t *n, uint32_t i)
{
    uint32_t at = 0u;
    int32_t  sv = negof(u, b, i, &at);

    if (sv == LT_V_NONE) {
        nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, n->op);
        return;
    }
    iabs(u, n, i, sv);
}

static void one(lt_umod_t *u, const lt_blk_t *b, uint32_t i)
{
    const lt_bin_t *n = &b->ins[i];
    uint32_t        k, at = 0u;
    int32_t         sv = LT_V_NONE;

    if (n->op >= lt_ir_opn) {
        nope(u, LT_W_NOOP, LT_EBAD, NULL, n->line, n->op);
        return;
    }
    if (!rndok(u, n)) return;
    if (lt_ir_ops[n->op].cls == LT_IC_LANE) {
        nope(u, LT_W_NOWAVE, LT_EHOLE, lt_irnm(n->op), n->line, n->op);
        return;
    }
    switch (n->op) {
    case (uint8_t)LT_IR_NOP:
        put(u, I_NOP, w4(I_NOP, 0u, 0u, 0u, 0u), n->line); return;
    case (uint8_t)LT_IR_CONST:  kon(u, n, i); return;
    case (uint8_t)LT_IR_MOV:
    case (uint8_t)LT_IR_FNEG:
    case (uint8_t)LT_IR_FABS:
    case (uint8_t)LT_IR_BNOT:
    case (uint8_t)LT_IR_BCLZ:
    case (uint8_t)LT_IR_FRCP:   un(u, n, i); return;
    case (uint8_t)LT_IR_SREG:   lanei(u, n); return;
    case (uint8_t)LT_IR_INEG:   neg(u, n, i); return;
    case (uint8_t)LT_IR_BSHR:
        k = bfxof(u, b, i, &at);
        if (k != I_COUNT) { bfx(u, b, i, k, at); return; }
        shf(u, n, i); return;
    case (uint8_t)LT_IR_BSHL:
    case (uint8_t)LT_IR_BSAR:   shf(u, n, i); return;
    case (uint8_t)LT_IR_IMAX:   maxi(u, b, n, i); return;
    case (uint8_t)LT_IR_BAND:
    case (uint8_t)LT_IR_BOR:
    case (uint8_t)LT_IR_BXOR:
    case (uint8_t)LT_IR_IADD:
    case (uint8_t)LT_IR_ISUB:   two(u, n, i); return;
    case (uint8_t)LT_IR_FADD:
        if (addiv(u, n, &at, &sv)) { addi(u, n, i, at, sv); return; }
        mad(u, n, i); return;
    case (uint8_t)LT_IR_FMA:
    case (uint8_t)LT_IR_FMUL:   mad(u, n, i); return;
    case (uint8_t)LT_IR_PUSHEXEC:
    case (uint8_t)LT_IR_POPEXEC:
    case (uint8_t)LT_IR_ANDEXEC:
    case (uint8_t)LT_IR_ALLEXEC:
    case (uint8_t)LT_IR_ELSEEXEC: xec(u, n, i); return;
    case (uint8_t)LT_IR_EXIT:
    case (uint8_t)LT_IR_RET:
        if (i + 1u != b->nins)
            nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, i);
        return;
    default:
        nope(u, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, n->op);
        return;
    }
}

/* ---- Emit ---- */

void lt_uini(lt_umod_t *u, lt_tarch_t t)
{
    assert(u != NULL);
    assert((uint32_t)t < (uint32_t)LT_T_COUNT);

    memset(u, 0, sizeof *u);
    u->tgt  = t;
    u->late = (uint8_t)R_NONE;
}

lt_res_t lt_uspil(lt_umod_t *u, const lt_uwin_t *w)
{
    assert(u != NULL);
    assert(w != NULL);

    if (w->n == 0u || w->n > LT_MAX_USLOT) return LT_EBAD;
    if (w->amod > 7u) return LT_EBAD;
    if (u->tgt == LT_T_BLACKHOLE && w->zinc == 0u)
        return LT_W1(LT_W_NOSTATE, LT_EHOLE, "spincr");
    u->win = *w;
    u->spill = 1u;
    return LT_OK;
}

lt_res_t lt_uemit(lt_umod_t *u, const lt_blk_t *b)
{
    uint32_t i;

    assert(u != NULL);
    assert(b != NULL);

    if (u->tgt != LT_T_WORMHOLE && u->tgt != LT_T_BLACKHOLE) return LT_EISA;
    if (b->nval > LT_MAX_BVAL || b->nins > LT_MAX_BINS) return LT_EFULL;
    if (lt_bfix(b) != LT_OK) return LT_EHOLE;
    if (lt_bdef(b) != LT_OK) return LT_EHOLE;

    u->n = 0u;
    u->nerr = 0u;
    u->depth = 0u;
    u->nspill = 0u;
    plan(u, b);
    fuse(u, b);
    fabsp(u, b);
    bfxp(u, b);

    for (i = 0; i < b->nins; i++) {
        if (u->skip[i] == 0u) one(u, b, i);
        kfold(u, &b->ins[i]);
    }
    if (u->depth != 0u) {
        nope(u, LT_W_EXECBAL, LT_EBAD, NULL, 0u, u->depth);
    }
    return (u->nerr == 0u) ? LT_OK : LT_EHOLE;
}
