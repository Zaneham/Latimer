/*
 * lt_sve.c — Lingua to AArch64.
 *
 * Every value gets a slab slot, every operation loads its operands into
 * x0 and x1 and writes the answer back. Scalar for now; the directory
 * names where this host lives, not what it uses yet.
 *
 * Quite a lot of this comes from bits I've dabbled with in other compilers,
 * extended slightly so it runs on cfarm's aarch64 machines. It's still
 * scalar, and SVE proper will come when I feel interested.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_sve.h"
#include "lt_cfg.h"
#include "lt_lane.h"
#include "lt_soft.h"
#include "lt_obs.h"
#include "lt_dbg.h"
#include "lt_why.h"
#include <math.h>
#include <string.h>
#include <stddef.h>
#include <assert.h>

/* ---- Registers ---- */

#define R_0   0
#define R_1   1
#define R_2   2
#define R_3   3
#define R_4   4
#define R_5   5
#define R_16  16
#define R_19  19
#define R_20  20
#define R_FP  29
#define R_ZR  31

#define CC_EQ  0
#define CC_NE  1
#define CC_HS  2
#define CC_LO  3
#define CC_MI  4
#define CC_VS  6
#define CC_VC  7
#define CC_HI  8
#define CC_LS  9
#define CC_GE  10
#define CC_LT  11
#define CC_GT  12
#define CC_LE  13

#define S_SLOT  8u
#define S_PAD   64u
#define S_TAIL  (-2)
#define S_STOP  (-3)
#define LT_PAGE 4096

/* ---- Words ---- */

static void nope(lt_smod_t *s, uint16_t c, lt_res_t r, const char *w,
                 uint32_t at)
{
    lt_wput(c, r, w, at, 0u, 0u);
    s->nerr++;
}

static void ew(lt_smod_t *s, uint32_t w)
{
    if (s->clen < LT_MAX_SCODE) s->code[s->clen++] = w;
    else {
        lt_wput(LT_W_CODEFULL, LT_EFULL, NULL, 0u, s->clen, LT_MAX_SCODE);
        s->nerr++;
    }
}

static uint32_t rr(int d, int n, int m)
{
    return (uint32_t)(d & 31) | ((uint32_t)(n & 31) << 5)
         | ((uint32_t)(m & 31) << 16);
}

static uint32_t sf(int w64)
{
    return w64 ? 0x80000000u : 0u;
}

static uint32_t fty(int w64)
{
    return w64 ? 0x00400000u : 0u;
}

static void movi(lt_smod_t *s, int r, int64_t v)
{
    uint64_t u   = (uint64_t)v;
    uint64_t inv = ~u;
    uint32_t nz  = 0u, ni = 0u;
    int      first = 1;

    for (int i = 0; i < 4; i++) {
        if (((u   >> (i * 16)) & 0xFFFFu) != 0u) nz++;
        if (((inv >> (i * 16)) & 0xFFFFu) != 0u) ni++;
    }
    if (nz == 0u) { ew(s, 0xD2800000u | rr(r, 0, 0)); return; }
    if (ni == 0u) { ew(s, 0x92800000u | rr(r, 0, 0)); return; }

    for (int i = 0; i < 4; i++) {
        uint32_t k = (uint32_t)((u   >> (i * 16)) & 0xFFFFu);
        uint32_t c = (uint32_t)((inv >> (i * 16)) & 0xFFFFu);
        uint32_t hw = (uint32_t)i << 21;

        if (ni < nz) {
            if (c == 0u) continue;
            if (first) ew(s, 0x92800000u | hw | (c << 5) | rr(r, 0, 0));
            else       ew(s, 0xF2800000u | hw | (k << 5) | rr(r, 0, 0));
        } else {
            if (k == 0u) continue;
            if (first) ew(s, 0xD2800000u | hw | (k << 5) | rr(r, 0, 0));
            else       ew(s, 0xF2800000u | hw | (k << 5) | rr(r, 0, 0));
        }
        first = 0;
    }
}

/* ---- Memory ---- */

static void ldm(lt_smod_t *s, int r, int base, int32_t off)
{
    if (off >= 0 && (off & 7) == 0 && off < 32768) {
        ew(s, 0xF9400000u | (((uint32_t)off >> 3) << 10) | rr(r, base, 0));
        return;
    }
    movi(s, R_16, off);
    ew(s, 0xF8606800u | rr(r, base, R_16));
}

static void stm(lt_smod_t *s, int r, int base, int32_t off)
{
    if (off >= 0 && (off & 7) == 0 && off < 32768) {
        ew(s, 0xF9000000u | (((uint32_t)off >> 3) << 10) | rr(r, base, 0));
        return;
    }
    movi(s, R_16, off);
    ew(s, 0xF8206800u | rr(r, base, R_16));
}

static int32_t sslt(const lt_smod_t *s, uint32_t k)
{
    assert(s != NULL);
    assert(s->wlan != 0u && s->wlan <= 64u);

    return (int32_t)(s->pitc * k);
}

/* ---- EXEC ---- */

static uint32_t guard(lt_smod_t *s)
{
    uint32_t at;

    if (s->nexec == 0u) return 0u;
    ldm(s, R_16, R_19, s->execo);
    ew(s, 0xF100001Fu | rr(0, R_16, 0));
    at = s->clen;
    ew(s, 0x54000000u | (uint32_t)CC_EQ);
    return at;
}

static void unguard(lt_smod_t *s, uint32_t j)
{
    if (j == 0u || j >= s->clen) return;
    s->code[j] |= ((uint32_t)((int32_t)s->clen - (int32_t)j) & 0x7FFFFu) << 5;
}

static void ldw(lt_smod_t *s, int r, int base, int32_t off)
{
    if (off < 0 || (off & 3) != 0 || off >= 16384) {
        nope(s, LT_W_NOOP, LT_EHOLE, "ldw", 0u);
        return;
    }
    ew(s, 0xB9400000u | (((uint32_t)off >> 2) << 10) | rr(r, base, 0));
}

static void stw(lt_smod_t *s, int r, int base, int32_t off)
{
    if (off < 0 || (off & 3) != 0 || off >= 16384) {
        nope(s, LT_W_NOOP, LT_EHOLE, "stw", 0u);
        return;
    }
    ew(s, 0xB9000000u | (((uint32_t)off >> 2) << 10) | rr(r, base, 0));
}

static void ldv(lt_smod_t *s, int r, int32_t v)
{
    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(s, LT_W_NOSLOT, LT_EHOLE, "ldv", 0u);
        return;
    }
    ldm(s, r, R_19, s->slot[v]);
}

static void stv(lt_smod_t *s, int r, int32_t v)
{
    uint32_t j;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(s, LT_W_NOSLOT, LT_EHOLE, "stv", 0u);
        return;
    }
    j = guard(s);
    stm(s, r, R_19, s->slot[v]);
    unguard(s, j);
}

static void addi(lt_smod_t *s, int d, int n, int32_t v)
{
    if (v >= 0 && v < 4096) {
        ew(s, 0x91000000u | ((uint32_t)v << 10) | rr(d, n, 0));
        return;
    }
    movi(s, R_16, v);
    ew(s, 0x8B000000u | rr(d, n, R_16));
}

/* ---- Widths ---- */

static void xtend(lt_smod_t *s, int r, uint32_t w, int sg)
{
    if (w == 0u || w >= 64u) return;

    if (w == 1u)  { ew(s, 0x92400000u | rr(r, r, 0)); return; }
    if (w == 32u) {
        if (sg) ew(s, 0x93407C00u | rr(r, r, 0));
        else    ew(s, 0x2A0003E0u | rr(r, 0, r));
        return;
    }
    if (w == 8u) { ew(s, (sg ? 0x93401C00u : 0x53001C00u) | rr(r, r, 0)); return; }
    ew(s, (sg ? 0x93403C00u : 0x53003C00u) | rr(r, r, 0));
}

static void narrow(lt_smod_t *s, int r, uint32_t ty)
{
    xtend(s, r, lt_itbits(ty), lt_itcls(ty) == LT_TC_SINT);
}

/* ---- Fixups ---- */

static void putb(lt_smod_t *s, uint32_t at, uint32_t dst)
{
    int32_t  rel = (int32_t)dst - (int32_t)at;
    uint32_t w;

    if (at >= s->clen) { nope(s, LT_W_BADBR, LT_EHOLE, "putb", 0u); return; }
    w = s->code[at];
    if ((w & 0xFC000000u) == 0x14000000u) w |= (uint32_t)rel & 0x03FFFFFFu;
    else                                  w |= ((uint32_t)rel & 0x7FFFFu) << 5;
    s->code[at] = w;
}

static void jfix(lt_smod_t *s, uint32_t w, int32_t lbl)
{
    if (s->nfix >= LT_MAX_SFIX) {
        lt_wput(LT_W_FIXFULL, LT_EFULL, NULL, 0u, s->nfix, LT_MAX_SFIX);
        s->nerr++;
        ew(s, w);
        return;
    }
    s->fix[s->nfix].at  = s->clen;
    s->fix[s->nfix].lbl = (uint32_t)lbl;
    s->nfix++;
    ew(s, w);
}

static uint32_t jrel(lt_smod_t *s, int cc)
{
    uint32_t at = s->clen;

    if (cc < 0) ew(s, 0x14000000u);
    else        ew(s, 0x54000000u | (uint32_t)cc);
    return at;
}

static void jmp(lt_smod_t *s, int32_t lbl)
{
    jfix(s, 0x14000000u, lbl);
}

static void jcc(lt_smod_t *s, int cc, int32_t lbl)
{
    jfix(s, 0x54000000u | (uint32_t)cc, lbl);
}

static void cmpi(lt_smod_t *s, int r, uint32_t v)
{
    ew(s, 0xF100001Fu | (v << 10) | rr(0, r, 0));
}

static void cset(lt_smod_t *s, int r, int cc)
{
    ew(s, 0x9A9F07E0u | ((uint32_t)(cc ^ 1) << 12) | rr(r, 0, 0));
}

/* ---- Float ---- */

static void ldf(lt_smod_t *s, int fr, int32_t v, int w64)
{
    int32_t off;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(s, LT_W_NOSLOT, LT_EHOLE, "ldf", 0u);
        return;
    }
    off = s->slot[v];
    if (w64 && off < 32768) {
        ew(s, 0xFD400000u | (((uint32_t)off >> 3) << 10) | rr(fr, R_19, 0));
    } else if (!w64 && off < 16384) {
        ew(s, 0xBD400000u | (((uint32_t)off >> 2) << 10) | rr(fr, R_19, 0));
    } else {
        movi(s, R_16, off);
        ew(s, (w64 ? 0xFC606800u : 0xBC606800u) | rr(fr, R_19, R_16));
    }
}

static void stf(lt_smod_t *s, int fr, int32_t v, int w64)
{
    int32_t  off;
    uint32_t j;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(s, LT_W_NOSLOT, LT_EHOLE, "stf", 0u);
        return;
    }
    off = s->slot[v];
    j   = guard(s);
    if (w64 && off < 32768) {
        ew(s, 0xFD000000u | (((uint32_t)off >> 3) << 10) | rr(fr, R_19, 0));
    } else if (!w64 && off < 16384) {
        ew(s, 0xBD000000u | (((uint32_t)off >> 2) << 10) | rr(fr, R_19, 0));
    } else {
        movi(s, R_16, off);
        ew(s, (w64 ? 0xFC206800u : 0xBC206800u) | rr(fr, R_19, R_16));
    }
    unguard(s, j);
}

static int half(uint32_t ty)
{
    if (lt_itcls(ty) != LT_TC_FLOAT || lt_itbits(ty) != 16u) return 0;
    return (ty == (uint32_t)LT_IT_BF16) ? 2 : 1;
}

static void sfld(lt_smod_t *s, int fr, int32_t v, int w64, int k)
{
    if (k == 0) { ldf(s, fr, v, w64); return; }
    ldv(s, R_0, v);
    if (k == 2) ew(s, 0x53103C00u | rr(R_0, R_0, 0));
    ew(s, 0x1E270000u | rr(fr, R_0, 0));
    if (k == 1) ew(s, 0x1EE24000u | rr(fr, fr, 0));
}

static void sfst(lt_smod_t *s, int fr, int32_t v, int w64, int k)
{
    if (k == 0) { stf(s, fr, v, w64); return; }
    if (k == 1) {
        ew(s, 0x1E23C000u | rr(fr, fr, 0));
        ew(s, 0x1E260000u | rr(R_0, fr, 0));
        ew(s, 0x53003C00u | rr(R_0, R_0, 0));
    } else {
        ew(s, 0x1E260000u | rr(R_0, fr, 0));
        ew(s, 0x53104000u | rr(R_1, R_0, 0));
        movi(s, R_2, 0x7FFF);
        ew(s, 0x0B000000u | rr(R_0, R_0, R_2));
        ew(s, 0x0B000000u | rr(R_0, R_0, R_1));
        ew(s, 0x53107C00u | rr(R_0, R_0, 0));
    }
    stv(s, R_0, v);
}

static void shbit(lt_smod_t *s, const lt_bin_t *n, int k)
{
    ldv(s, R_0, n->a[1]);
    if (n->op == (uint8_t)LT_IR_FNEG) {
        ew(s, 0x52110000u | rr(R_0, R_0, 0));
    } else if (n->op == (uint8_t)LT_IR_FABS) {
        ew(s, 0x12003800u | rr(R_0, R_0, 0));
    } else {
        ew(s, 0x12110000u | rr(R_1, R_0, 0));
        ew(s, 0x12003800u | rr(R_2, R_0, 0));
        cmpi(s, R_2, (k == 2) ? 0x80u : 0x400u);
        ew(s, 0x1A800000u | ((uint32_t)CC_LO << 12) | rr(R_0, R_1, R_0));
    }
    stv(s, R_0, n->a[0]);
}

static void qnan(lt_smod_t *s, int w64)
{
    ew(s, 0x1E202000u | fty(w64) | rr(0, 0, 0));
    movi(s, R_1, w64 ? (int64_t)0x7FF8000000000000LL : (int64_t)0x7FC00000L);
    ew(s, (w64 ? 0x9E670000u : 0x1E270000u) | rr(1, 1, 0));
    ew(s, 0x1E200C00u | fty(w64) | rr(0, 1, 0) | ((uint32_t)CC_VS << 12));
}

static int hfidx(uint32_t op)
{
    switch (op) {
    case LT_IR_FLOG2: return 0;
    case LT_IR_FEXP2: return 1;
    case LT_IR_FSIN:  return 2;
    case LT_IR_FCOS:  return 3;
    case LT_IR_FTANH: return 10;
    default:          return -1;
    }
}

void
lt_shfn(lt_lnch_t *l)
{
    union { lt_sf32_t f; uint64_t u; } a;
    union { lt_sf64_t d; uint64_t u; } b;
    union { lt_slfn_t n; uint64_t u; } c;

    assert(l != NULL);
    assert(LT_MAX_HFN >= 12u);

    a.f = log2f; b.d = log2; l->fn[0] = a.u; l->fn[4] = b.u;
    a.f = exp2f; b.d = exp2; l->fn[1] = a.u; l->fn[5] = b.u;
    a.f = sinf;  b.d = sin;  l->fn[2] = a.u; l->fn[6] = b.u;
    a.f = cosf;  b.d = cos;  l->fn[3] = a.u; l->fn[7] = b.u;
    c.n = lt_lane; l->fn[8] = c.u;
    c.n = lt_soft; l->fn[9] = c.u;
    a.f = tanhf; b.d = tanh; l->fn[10] = a.u; l->fn[11] = b.u;
}

static void trace(lt_smod_t *s, const lt_bin_t *n, uint32_t i)
{
    int32_t  oc = (int32_t)offsetof(lt_lnch_t, ocur);
    int32_t  oe = (int32_t)offsetof(lt_lnch_t, oend);
    uint32_t j;

    ldm(s, R_0, R_20, oc);
    ew(s, 0x91000000u | (8u << 10) | rr(1, 0, 0));
    stm(s, R_1, R_20, oc);
    ldm(s, R_1, R_20, oe);
    ew(s, 0xEB00001Fu | rr(0, 0, 1));
    j = jrel(s, CC_HS);

    movi(s, R_2, (int64_t)((i & 0xFFFFu) | ((uint32_t)n->op << 16)
                           | ((uint32_t)n->ty << 24)));
    ew(s, 0xB9000000u | rr(2, 0, 0));
    ldw(s, R_2, R_FP, s->tido);
    ew(s, 0xB9000000u | (1u << 10) | rr(2, 0, 0));

    putb(s, j, s->clen);
    s->otrc++;
}

static void stopck(lt_smod_t *s)
{
    int32_t ob = (int32_t)offsetof(lt_lnch_t, obud);

    ldm(s, R_16, R_20, ob);
    ew(s, 0xF1000000u | (1u << 10) | rr(R_16, R_16, 0));
    stm(s, R_16, R_20, ob);
    jcc(s, CC_MI, S_STOP);
}

static uint32_t stopst(lt_smod_t *s, int dbg)
{
    uint32_t over = dbg ? jrel(s, -1) : 0u;
    uint32_t stp  = s->clen;

    assert(s != NULL);
    assert(over < LT_MAX_SCODE);

    if (dbg) {
        ldm(s, R_0, R_FP, s->tido);
        stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, olane));
        putb(s, over, s->clen);
    }
    return stp;
}

static void hcall(lt_smod_t *s, const lt_bin_t *n)
{
    int w64 = (lt_itbits(n->ty) == 64u);
    int h   = half(n->ty);
    int k   = hfidx(n->op);

    if (k < 0) {
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (w64) k += (k < 4) ? 4 : 1;

    sfld(s, 0, n->a[1], w64, h);
    ldm(s, R_16, R_20,
        (int32_t)(offsetof(lt_lnch_t, fn) + (size_t)k * 8u));
    ew(s, 0xD63F0000u | rr(0, R_16, 0));
    qnan(s, w64);
    sfst(s, 0, n->a[0], w64, h);
}

static void ftz(lt_smod_t *s, const lt_bin_t *n, int w64)
{
    uint32_t m = sf(w64) | fty(w64);

    assert(s != NULL && n != NULL);

    ldf(s, 0, n->a[1], w64);
    ew(s, 0x1E260000u | m | rr(R_0, 0, 0));
    movi(s, R_1, w64 ? 0x7FFFFFFFFFFFFFFFll : 0x7FFFFFFFll);
    ew(s, 0x8A000000u | rr(R_2, R_0, R_1));
    movi(s, R_3, w64 ? 0x0010000000000000ll : 0x00800000ll);
    ew(s, 0xEB000000u | rr(R_ZR, R_2, R_3));
    movi(s, R_1, w64 ? (int64_t)0x8000000000000000ull : 0x80000000ll);
    ew(s, 0x8A000000u | rr(R_1, R_0, R_1));
    ew(s, 0x9A800000u | ((uint32_t)CC_LO << 12) | rr(R_0, R_1, R_0));
    ew(s, 0x1E270000u | m | rr(0, R_0, 0));
    stf(s, 0, n->a[0], w64);
}

static void fbin2(lt_smod_t *s, const lt_bin_t *n, int w64, int k)
{
    uint32_t t = fty(w64);
    int      cc;

    sfld(s, 1, n->a[2], w64, k);
    switch (n->op) {
    case LT_IR_FADD: ew(s, 0x1E202800u | t | rr(0, 0, 1)); return;
    case LT_IR_FSUB: ew(s, 0x1E203800u | t | rr(0, 0, 1)); return;
    case LT_IR_FMUL: ew(s, 0x1E200800u | t | rr(0, 0, 1)); return;
    case LT_IR_FDIV: ew(s, 0x1E201800u | t | rr(0, 0, 1)); return;
    case LT_IR_FMIN: case LT_IR_FMAX: break;
    default:
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    cc = (n->op == (uint8_t)LT_IR_FMIN) ? CC_MI : CC_GT;
    ew(s, 0x1E202000u | t | rr(0, 0, 1));
    ew(s, 0x1E200C00u | t | rr(2, 0, 1) | ((uint32_t)cc << 12));
    movi(s, R_1, w64 ? (int64_t)0x7FF8000000000000LL : (int64_t)0x7FC00000L);
    ew(s, (w64 ? 0x9E670000u : 0x1E270000u) | rr(1, 1, 0));
    ew(s, 0x1E200C00u | t | rr(0, 1, 2) | ((uint32_t)CC_VS << 12));
}

static void fpset(lt_smod_t *s, int64_t rm)
{
    static const int64_t RC[LT_RM_COUNT] = { 0, 2, 1, 3 };

    assert(rm > 0 && rm < (int64_t)LT_RM_COUNT);

    ew(s, 0xD53B4403u);
    stm(s, R_3, R_FP, s->fpo);
    movi(s, R_4, ~(3ll << 22));
    ew(s, 0x8A000000u | rr(R_3, R_3, R_4));
    movi(s, R_4, RC[rm] << 22);
    ew(s, 0xAA000000u | rr(R_3, R_3, R_4));
    ew(s, 0xD51B4403u);
}

static void fprst(lt_smod_t *s)
{
    assert(s != NULL);

    ldm(s, R_3, R_FP, s->fpo);
    ew(s, 0xD51B4403u);
}

static void flt1(lt_smod_t *s, const lt_bin_t *n)
{
    int      k   = half(n->ty);
    int      w64 = (lt_itbits(n->ty) == 64u);
    uint32_t t   = fty(w64);
    int      cn  = 1;

    if (n->op == (uint8_t)LT_IR_FMA) {
        if (k != 0) {
            nope(s, LT_W_DBLRND, LT_EHOLE, lt_itnm(n->ty), n->line);
            return;
        }
        ldf(s, 0, n->a[1], w64);
        ldf(s, 1, n->a[2], w64);
        ldf(s, 2, n->a[3], w64);
        ew(s, 0x1F000000u | t | rr(0, 0, 1) | ((uint32_t)2 << 10));
        qnan(s, w64);
        stf(s, 0, n->a[0], w64);
        return;
    }
    if (k != 0 && (n->op == (uint8_t)LT_IR_FFTZ
                   || n->op == (uint8_t)LT_IR_FNEG
                   || n->op == (uint8_t)LT_IR_FABS)) {
        shbit(s, n, k);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FFTZ) { ftz(s, n, w64); return; }
    if (n->op == (uint8_t)LT_IR_FRCP) {
        ew(s, 0x1E2E1000u | t | rr(0, 0, 0));
        sfld(s, 1, n->a[1], w64, k);
        ew(s, 0x1E201800u | t | rr(0, 0, 1));
        qnan(s, w64);
        sfst(s, 0, n->a[0], w64, k);
        return;
    }

    sfld(s, 0, n->a[1], w64, k);
    switch (n->op) {
    case LT_IR_FSQRT:  ew(s, 0x1E21C000u | t | rr(0, 0, 0)); break;
    case LT_IR_FNEG:   ew(s, 0x1E214000u | t | rr(0, 0, 0)); cn = 0; break;
    case LT_IR_FABS:   ew(s, 0x1E20C000u | t | rr(0, 0, 0)); cn = 0; break;
    case LT_IR_FFLOOR: ew(s, 0x1E254000u | t | rr(0, 0, 0)); break;
    case LT_IR_FCEIL:  ew(s, 0x1E24C000u | t | rr(0, 0, 0)); break;
    case LT_IR_FROUND: ew(s, 0x1E244000u | t | rr(0, 0, 0)); break;
    case LT_IR_FTRUNC: ew(s, 0x1E25C000u | t | rr(0, 0, 0)); break;
    default: fbin2(s, n, w64, k); break;
    }
    if (cn) qnan(s, w64);
    sfst(s, 0, n->a[0], w64, k);
}

static void flt(lt_smod_t *s, const lt_bin_t *n)
{
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE
        || (lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) {
        flt1(s, n);
        return;
    }
    fpset(s, (int64_t)LT_CRND(n->imm));
    flt1(s, n);
    fprst(s);
}

static void fcmp(lt_smod_t *s, const lt_bin_t *n)
{
    int w64 = (lt_itbits(n->ty) == 64u);
    int k   = half(n->ty);

    sfld(s, 0, n->a[1], w64, k);
    sfld(s, 1, n->a[2], w64, k);
    ew(s, 0x1E202000u | fty(w64) | rr(0, 0, 1));

    switch (n->imm) {
    case LT_CM_EQ:  cset(s, R_0, CC_EQ); break;
    case LT_CM_NE:
        cset(s, R_0, CC_NE); cset(s, R_1, CC_VC);
        ew(s, 0x8A000000u | rr(0, 0, 1));
        break;
    case LT_CM_LT:  cset(s, R_0, CC_MI); break;
    case LT_CM_LE:  cset(s, R_0, CC_LS); break;
    case LT_CM_GT:  cset(s, R_0, CC_GT); break;
    case LT_CM_GE:  cset(s, R_0, CC_GE); break;
    case LT_CM_EQU:
        cset(s, R_0, CC_EQ); cset(s, R_1, CC_VS);
        ew(s, 0xAA000000u | rr(0, 0, 1));
        break;
    case LT_CM_NEU: cset(s, R_0, CC_NE); break;
    case LT_CM_LTU: cset(s, R_0, CC_LT); break;
    case LT_CM_LEU: cset(s, R_0, CC_LE); break;
    case LT_CM_GTU: cset(s, R_0, CC_HI); break;
    case LT_CM_GEU: cset(s, R_0, CC_HS); break;
    case LT_CM_NUM: cset(s, R_0, CC_VC); break;
    case LT_CM_NAN: cset(s, R_0, CC_VS); break;
    default:
        lt_wput(LT_W_NOCMP, LT_EHOLE, lt_cmnm((uint32_t)n->imm), n->line,
                0u, 0u);
        s->nerr++;
        return;
    }
    stv(s, R_0, n->a[0]);
}

/* ---- Integer operations ---- */

static void alu(lt_smod_t *s, const lt_bin_t *n)
{
    ldv(s, R_0, n->a[1]);
    ldv(s, R_1, n->a[2]);

    switch (n->op) {
    case LT_IR_IADD: ew(s, 0x8B000000u | rr(0, 0, 1)); break;
    case LT_IR_ISUB: ew(s, 0xCB000000u | rr(0, 0, 1)); break;
    case LT_IR_IMUL: ew(s, 0x9B007C00u | rr(0, 0, 1)); break;
    case LT_IR_BAND: ew(s, 0x8A000000u | rr(0, 0, 1)); break;
    case LT_IR_BOR:  ew(s, 0xAA000000u | rr(0, 0, 1)); break;
    case LT_IR_BXOR: ew(s, 0xCA000000u | rr(0, 0, 1)); break;
    default:
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static void shift(lt_smod_t *s, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);

    ldv(s, R_0, n->a[1]);
    ldv(s, R_1, n->a[2]);
    if (w < 64u) {
        movi(s, R_2, (int64_t)w - 1);
        ew(s, 0x8A000000u | rr(1, 1, 2));
        if (n->op == (uint8_t)LT_IR_BSHR) xtend(s, R_0, w, 0);
        if (n->op == (uint8_t)LT_IR_BSAR) xtend(s, R_0, w, 1);
    }
    if (n->op == (uint8_t)LT_IR_BSHL)      ew(s, 0x9AC02000u | rr(0, 0, 1));
    else if (n->op == (uint8_t)LT_IR_BSHR) ew(s, 0x9AC02400u | rr(0, 0, 1));
    else                                   ew(s, 0x9AC02800u | rr(0, 0, 1));
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static void unop(lt_smod_t *s, const lt_bin_t *n)
{
    ldv(s, R_0, n->a[1]);

    switch (n->op) {
    case LT_IR_INEG: ew(s, 0xCB0003E0u | rr(0, 0, 0)); break;
    case LT_IR_BNOT: ew(s, 0xAA2003E0u | rr(0, 0, 0)); break;
    case LT_IR_MOV: break;
    default:
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static void mulh(lt_smod_t *s, const lt_bin_t *n)
{
    int w64 = (lt_itbits(n->ty) == 64u);
    int sg  = (lt_itcls(n->ty) == LT_TC_SINT);

    if (lt_itbits(n->ty) < 32u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }

    ldv(s, R_0, n->a[1]);
    ldv(s, R_1, n->a[2]);
    if (w64) {
        ew(s, (sg ? 0x9B407C00u : 0x9BC07C00u) | rr(0, 0, 1));
    } else {
        ew(s, 0x9B007C00u | rr(0, 0, 1));
        ew(s, (sg ? 0x9360FC00u : 0xD360FC00u) | rr(0, 0, 0));
    }
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static void divmod(lt_smod_t *s, const lt_bin_t *n)
{
    int      sg  = (lt_itcls(n->ty) == LT_TC_SINT);
    int      rem = (n->op == (uint8_t)LT_IR_IREM);
    uint32_t op  = sg ? 0x9AC00C00u : 0x9AC00800u;

    ldv(s, R_0, n->a[1]);
    ldv(s, R_1, n->a[2]);
    narrow(s, R_0, n->ty);
    narrow(s, R_1, n->ty);
    if (!rem) {
        ew(s, op | rr(0, 0, 1));
    } else {
        ew(s, op | rr(2, 0, 1));
        ew(s, 0x9B008000u | rr(2, 2, 1) | ((uint32_t)R_0 << 10));
        cmpi(s, R_1, 0u);
        ew(s, 0x9A800000u | rr(0, R_ZR, 2) | ((uint32_t)CC_EQ << 12));
    }
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static void minmax(lt_smod_t *s, const lt_bin_t *n)
{
    int sg = (lt_itcls(n->ty) == LT_TC_SINT);
    int mn = (n->op == (uint8_t)LT_IR_IMIN);
    int cc = mn ? (sg ? CC_LT : CC_LO) : (sg ? CC_GT : CC_HI);

    ldv(s, R_0, n->a[1]);
    ldv(s, R_1, n->a[2]);
    narrow(s, R_0, n->ty);
    narrow(s, R_1, n->ty);
    ew(s, 0xEB00001Fu | rr(0, 0, 1));
    ew(s, 0x9A800000u | rr(0, 0, 1) | ((uint32_t)cc << 12));
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static void pick(lt_smod_t *s, const lt_bin_t *n)
{
    ldv(s, R_2, n->a[3]);
    ldv(s, R_0, n->a[1]);
    ldv(s, R_1, n->a[2]);
    cmpi(s, R_2, 0u);
    ew(s, 0x9A800000u | rr(0, 1, 0) | ((uint32_t)CC_EQ << 12));
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static void bits(lt_smod_t *s, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);

    if (w == 0u) w = 64u;
    ldv(s, R_0, n->a[1]);
    xtend(s, R_0, w, 0);
    if (n->op == (uint8_t)LT_IR_BPOPC) {
        ew(s, 0x9E670000u | rr(0, 0, 0));
        ew(s, 0x0E205800u | rr(0, 0, 0));
        ew(s, 0x0E31B800u | rr(0, 0, 0));
        ew(s, 0x1E260000u | rr(0, 0, 0));
    } else if (n->op == (uint8_t)LT_IR_BCLZ) {
        ew(s, 0xDAC01000u | rr(0, 0, 0));
        if (w < 64u) {
            movi(s, R_1, (int64_t)(64u - w));
            ew(s, 0xCB000000u | rr(0, 0, 1));
        }
    } else {
        ew(s, 0xDAC00000u | rr(0, 0, 0));
        if (w < 64u) {
            movi(s, R_1, (int64_t)(64u - w));
            ew(s, 0x9AC02400u | rr(0, 0, 1));
        }
    }
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static int cc_of(int64_t mode, lt_itcls_t c)
{
    int sg = (c == LT_TC_SINT);

    switch (mode) {
    case LT_CM_EQ: return CC_EQ;
    case LT_CM_NE: return CC_NE;
    case LT_CM_LT: return sg ? CC_LT : CC_LO;
    case LT_CM_LE: return sg ? CC_LE : CC_LS;
    case LT_CM_GT: return sg ? CC_GT : CC_HI;
    case LT_CM_GE: return sg ? CC_GE : CC_HS;
    default:       return -1;
    }
}

static void cmp(lt_smod_t *s, const lt_bin_t *n)
{
    int cc;

    if (lt_itcls(n->ty) == LT_TC_FLOAT) { fcmp(s, n); return; }
    cc = cc_of(n->imm, lt_itcls(n->ty));
    if (cc < 0) {
        lt_wput(LT_W_NOCMP, LT_EHOLE, lt_cmnm((uint32_t)n->imm), n->line,
                (uint32_t)n->imm, n->ty);
        s->nerr++;
        return;
    }

    ldv(s, R_0, n->a[1]);
    ldv(s, R_1, n->a[2]);
    narrow(s, R_0, n->ty);
    narrow(s, R_1, n->ty);
    ew(s, 0xEB00001Fu | rr(0, 0, 1));
    cset(s, R_0, cc);
    stv(s, R_0, n->a[0]);
}

/* ---- Memory operations ---- */

static void addr(lt_smod_t *s, int32_t base, int32_t off)
{
    ldv(s, R_1, base);
    ldv(s, R_2, off);
    ew(s, 0x8B000000u | rr(1, 1, 2));
}

static void smbase(lt_smod_t *s)
{
    ldm(s, R_2, R_FP, (s->vmaj != 0u) ? s->ntro : s->ntdo);
    movi(s, R_3, (int64_t)s->stride);
    ew(s, 0x9B007C00u | rr(2, 2, 3));
    ldm(s, R_3, R_20, (int32_t)offsetof(lt_lnch_t, slab));
    ew(s, 0x8B000000u | rr(2, 2, 3));
    ew(s, 0x8B000000u | rr(1, 1, 2));
}

static void lmaddr(lt_smod_t *s, int r)
{
    assert(s != NULL);
    assert(r != R_19);

    if (s->vmaj != 0u) { ldm(s, r, R_FP, s->lmbo); return; }
    addi(s, r, R_19, s->lmo);
}

static void lmbase(lt_smod_t *s)
{
    lmaddr(s, R_2);
    ew(s, 0x8B000000u | rr(1, 1, 2));
}

static void smaddr(lt_smod_t *s, int r)
{
    assert(s != NULL);
    assert(r == R_0 || r == R_2);

    ldm(s, r, R_FP, (s->vmaj != 0u) ? s->ntro : s->ntdo);
    movi(s, R_3, (int64_t)s->stride);
    ew(s, 0x9B007C00u | rr(r, r, 3));
    ldm(s, R_3, R_20, (int32_t)offsetof(lt_lnch_t, slab));
    ew(s, 0x8B000000u | rr(r, r, 3));
}

static void mem(lt_smod_t *s, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);
    uint32_t g;

    if (n->op == (uint8_t)LT_IR_LOAD || n->op == (uint8_t)LT_IR_SLOAD
        || n->op == (uint8_t)LT_IR_LLOAD || n->op == (uint8_t)LT_IR_GLOAD) {
        addr(s, n->a[1], n->a[2]);
        if (n->op == (uint8_t)LT_IR_SLOAD) smbase(s);
        if (n->op == (uint8_t)LT_IR_LLOAD) lmbase(s);
        g = guard(s);
        if      (w <= 8u)  ew(s, 0x39400000u | rr(0, 1, 0));
        else if (w <= 16u) ew(s, 0x79400000u | rr(0, 1, 0));
        else if (w <= 32u) ew(s, 0xB9400000u | rr(0, 1, 0));
        else               ew(s, 0xF9400000u | rr(0, 1, 0));
        unguard(s, g);
        narrow(s, R_0, n->ty);
        stv(s, R_0, n->a[0]);
        return;
    }

    addr(s, n->a[0], n->a[1]);
    if (n->op == (uint8_t)LT_IR_SSTORE) smbase(s);
    if (n->op == (uint8_t)LT_IR_LSTORE) lmbase(s);
    ldv(s, R_0, n->a[2]);
    g = guard(s);
    if      (w <= 8u)  ew(s, 0x39000000u | rr(0, 1, 0));
    else if (w <= 16u) ew(s, 0x79000000u | rr(0, 1, 0));
    else if (w <= 32u) ew(s, 0xB9000000u | rr(0, 1, 0));
    else               ew(s, 0xF9000000u | rr(0, 1, 0));
    unguard(s, g);
}

static void rmw(lt_smod_t *s, const lt_bin_t *n, int w64)
{
    uint32_t z = sf(w64);

    switch (n->op) {
    case LT_IR_ATOMADD: ew(s, z | 0x0B000000u | rr(R_4, R_0, R_2)); break;
    case LT_IR_ATOMAND: ew(s, z | 0x0A000000u | rr(R_4, R_0, R_2)); break;
    case LT_IR_ATOMOR:  ew(s, z | 0x2A000000u | rr(R_4, R_0, R_2)); break;
    case LT_IR_ATOMXOR: ew(s, z | 0x4A000000u | rr(R_4, R_0, R_2)); break;
    case LT_IR_ATOMXCH: ew(s, z | 0x2A0003E0u | rr(R_4, R_0, R_2)); break;
    case LT_IR_ATOMMIN: case LT_IR_ATOMMAX: {
        int sg = (lt_itcls(n->ty) == LT_TC_SINT);
        int mn = (n->op == (uint8_t)LT_IR_ATOMMIN);
        int cc = mn ? (sg ? CC_LT : CC_LO) : (sg ? CC_GT : CC_HI);

        ew(s, z | 0x6B00001Fu | rr(0, 0, 2));
        ew(s, z | 0x1A800000u | rr(R_4, R_0, R_2) | ((uint32_t)cc << 12));
        break;
    }
    case LT_IR_ATOMCAS:
        ew(s, z | 0x6B00001Fu | rr(0, 0, 2));
        ew(s, z | 0x1A800000u | rr(R_4, R_3, R_0) | ((uint32_t)CC_EQ << 12));
        break;
    default:
        nope(s, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
}

static void atom(lt_smod_t *s, const lt_bin_t *n)
{
    uint32_t w   = lt_itbits(n->ty);
    int      w64 = (w == 64u);
    uint32_t top, g;

    if (lt_itcls(n->ty) == LT_TC_FLOAT || w < 32u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    if (n->a[3] < 0 || (uint32_t)n->a[3] >= LT_MAX_BVAL) {
        nope(s, LT_W_NOSLOT, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }

    addr(s, n->a[1], n->a[2]);
    ldv(s, R_2, n->a[3]);
    if (n->op == (uint8_t)LT_IR_ATOMCAS) ldv(s, R_3, n->a[4]);
    g = guard(s);

    top = s->clen;
    ew(s, (w64 ? 0xC85FFC00u : 0x885FFC00u) | rr(0, 1, 0));
    rmw(s, n, w64);
    ew(s, (w64 ? 0xC800FC00u : 0x8800FC00u) | rr(R_4, R_1, R_5));
    ew(s, 0x35000000u
          | ((((uint32_t)top - s->clen) & 0x7FFFFu) << 5) | rr(R_5, 0, 0));
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
    unguard(s, g);
}

/* ---- Conversion ---- */

static void f2i(lt_smod_t *s, const lt_bin_t *n, int sw, int k)
{
    uint32_t w  = lt_itbits(n->ty);
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    uint64_t sb = 1ull << (w - 1u);

    sfld(s, 0, n->a[1], sw, k);
    ew(s, 0x1E380000u | sf(1) | (sg ? 0u : 0x00010000u) | fty(sw)
          | rr(0, 0, 0));
    if (w < 64u) {
        movi(s, R_1, sg ? (int64_t)(sb - 1ull)
                        : (int64_t)((1ull << w) - 1ull));
        ew(s, 0xEB00001Fu | rr(0, 0, 1));
        ew(s, 0x9A800000u | rr(0, 0, 1)
              | ((uint32_t)(sg ? CC_LT : CC_LO) << 12));
        if (sg) {
            movi(s, R_1, (int64_t)~(sb - 1ull));
            ew(s, 0xEB00001Fu | rr(0, 0, 1));
            ew(s, 0x9A800000u | rr(0, 0, 1) | ((uint32_t)CC_GT << 12));
        }
    }
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static void cvt1(lt_smod_t *s, const lt_bin_t *n)
{
    uint32_t st = LT_CSTY(n->imm);
    int      sfl = (lt_itcls(st) == LT_TC_FLOAT);
    int      dfl = (lt_itcls(n->ty) == LT_TC_FLOAT);
    int      sk = half(st), dk = half(n->ty);
    int      sw = (lt_itbits(st) == 64u);
    int      dw = (lt_itbits(n->ty) == 64u);

    if (!sfl && !dfl) {
        ldv(s, R_0, n->a[1]);
        if (st != n->ty) narrow(s, R_0, st);
        narrow(s, R_0, n->ty);
        stv(s, R_0, n->a[0]);
        return;
    }
    if (dk != 0 && ((sfl && sw)
                    || (!sfl && dk == 2 && lt_itbits(st) > 16u))) {
        nope(s, LT_W_DBLRND, LT_EHOLE, lt_itnm(st), n->line);
        return;
    }
    if (sfl && dfl) {
        if (sk != 0 || dk != 0) {
            sfld(s, 0, n->a[1], sw, sk);
            if (dw) ew(s, 0x1E22C000u | rr(0, 0, 0));
            qnan(s, dw);
            sfst(s, 0, n->a[0], dw, dk);
            return;
        }
        ldf(s, 0, n->a[1], sw);
        if (sw != dw) {
            ew(s, (sw ? 0x1E624000u : 0x1E22C000u) | rr(0, 0, 0));
            qnan(s, dw);
        }
        stf(s, 0, n->a[0], dw);
        return;
    }
    if (dfl) {
        uint32_t op = (lt_itcls(st) == LT_TC_SINT) ? 0x9E220000u : 0x9E230000u;

        ldv(s, R_0, n->a[1]);
        narrow(s, R_0, st);
        ew(s, op | fty(dw) | rr(0, 0, 0));
        sfst(s, 0, n->a[0], dw, dk);
        return;
    }
    if (lt_itbits(n->ty) == 0u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    f2i(s, n, sw, sk);
}

/* ---- Launch state ---- */

static int32_t sroff(int64_t r)
{
    switch (r) {
    case LT_SR_LSZ_X: return (int32_t)offsetof(lt_lnch_t, lsz[0]);
    case LT_SR_LSZ_Y: return (int32_t)offsetof(lt_lnch_t, lsz[1]);
    case LT_SR_LSZ_Z: return (int32_t)offsetof(lt_lnch_t, lsz[2]);
    case LT_SR_GSZ_X: return (int32_t)offsetof(lt_lnch_t, gsz[0]);
    case LT_SR_GSZ_Y: return (int32_t)offsetof(lt_lnch_t, gsz[1]);
    case LT_SR_GSZ_Z: return (int32_t)offsetof(lt_lnch_t, gsz[2]);
    case LT_SR_GID_X: return (int32_t)offsetof(lt_lnch_t, gid[0]);
    case LT_SR_GID_Y: return (int32_t)offsetof(lt_lnch_t, gid[1]);
    case LT_SR_GID_Z: return (int32_t)offsetof(lt_lnch_t, gid[2]);
    case LT_SR_LID_X: return (int32_t)offsetof(lt_lnch_t, lid[0]);
    case LT_SR_LID_Y: return (int32_t)offsetof(lt_lnch_t, lid[1]);
    case LT_SR_LID_Z: return (int32_t)offsetof(lt_lnch_t, lid[2]);
    default:          return -1;
    }
}

static int32_t lido(uint32_t k)
{
    assert(k < 3u);
    return (int32_t)(offsetof(lt_lnch_t, lid) + (size_t)k * 4u);
}

static int32_t lszo(uint32_t k)
{
    assert(k < 3u);
    return (int32_t)(offsetof(lt_lnch_t, lsz) + (size_t)k * 4u);
}

static void cvt(lt_smod_t *s, const lt_bin_t *n)
{
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) { cvt1(s, n); return; }
    fpset(s, (int64_t)LT_CRND(n->imm));
    cvt1(s, n);
    fprst(s);
}

static uint32_t wid(lt_smod_t *s, const lt_bin_t *n)
{
    uint32_t w = s->wave;

    assert(s != NULL && n != NULL);

    if (w == 0u) {
        nope(s, LT_W_NOWIDTH, LT_EHOLE, lt_irnm(n->op), n->line);
        return 0u;
    }
    if (w > 64u || (w & (w - 1u)) != 0u) {
        nope(s, LT_W_BADWIDTH, LT_EHOLE, lt_irnm(n->op), n->line);
        return 0u;
    }
    return w;
}

static void sreg(lt_smod_t *s, const lt_blk_t *b, const lt_bin_t *n)
{
    if (n->imm == (int64_t)LT_SR_ACC) {
        ldm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, acc));
    } else if (n->imm == (int64_t)LT_SR_GMEM) {
        ldm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, gmem));
    } else if (n->imm == (int64_t)LT_SR_LMEM) {
        lmaddr(s, R_0);
    } else if (n->imm == (int64_t)LT_SR_SMEM) {
        smaddr(s, R_0);
    } else if (n->imm == (int64_t)LT_SR_STACK) {
        movi(s, R_0, (int64_t)b->lmem);
    } else if (n->imm == (int64_t)LT_SR_LANE) {
        uint32_t w = wid(s, n);

        if (w == 0u) return;
        ldm(s, R_0, R_FP, s->tido);
        if (w < 64u) {
            movi(s, R_1, (int64_t)w - 1);
            ew(s, 0x8A000000u | rr(R_0, R_0, R_1));
        }
    } else {
        int32_t o = sroff(n->imm);

        if (o < 0) {
            lt_wput(LT_W_NOOP, LT_EHOLE, lt_srnm((uint32_t)n->imm), n->line,
                    0u, 0u);
            s->nerr++;
            return;
        }
        ldw(s, R_0, R_20, o);
    }
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static int64_t kidx(const lt_blk_t *b, int32_t v)
{
    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)LT_IR_CONST && b->ins[i].a[0] == v)
            return b->ins[i].imm;
    return -1;
}

static void karg(lt_smod_t *s, const lt_blk_t *b, const lt_bin_t *n)
{
    int64_t i = kidx(b, n->a[1]);

    if (i < 0 || i >= (int64_t)LT_MAX_KARG) {
        lt_wput(i < 0 ? LT_W_NOSLOT : LT_W_NOARGS, LT_EHOLE, "arg", n->line,
                0u, 0u);
        s->nerr++;
        return;
    }

    ldm(s, R_0, R_20, (int32_t)(offsetof(lt_lnch_t, arg) + (size_t)i * 8u));
    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static void execi(lt_smod_t *s)
{
    if (s->nexec == 0u) return;
    movi(s, R_0, 1);
    stm(s, R_0, R_19, s->execo);
}

static void emask(lt_smod_t *s, const lt_bin_t *n)
{
    int32_t o;

    if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
        if (s->edep >= LT_MAX_SDEP) {
            nope(s, LT_W_BADEXEC, LT_EBAD, "push", n->line);
            return;
        }
        o = s->execo + sslt(s, 1u + s->edep);
        ldm(s, R_0, R_19, s->execo);
        stm(s, R_0, R_19, o);
        s->edep++;
        return;
    }
    if (n->op == (uint8_t)LT_IR_POPEXEC) {
        if (s->edep == 0u) {
            nope(s, LT_W_BADEXEC, LT_EBAD, "pop", n->line);
            return;
        }
        s->edep--;
        o = s->execo + sslt(s, 1u + s->edep);
        ldm(s, R_0, R_19, o);
        stm(s, R_0, R_19, s->execo);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ELSEEXEC) {
        if (s->edep == 0u) {
            nope(s, LT_W_BADEXEC, LT_EBAD, "else", n->line);
            return;
        }
        o = s->execo + sslt(s, s->edep);
        ldm(s, R_0, R_19, o);
        ldm(s, R_1, R_19, s->execo);
        ew(s, 0x8A200000u | rr(0, 0, 1));
        stm(s, R_0, R_19, s->execo);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ALLEXEC) {
        execi(s);
        return;
    }
    ldv(s, R_0, n->a[0]);
    cmpi(s, R_0, 0u);
    cset(s, R_0, CC_NE);
    ldm(s, R_1, R_19, s->execo);
    ew(s, 0x8A000000u | rr(0, 0, 1));
    stm(s, R_0, R_19, s->execo);
}

/* ---- Frame ---- */

static int islane(uint32_t op)
{
    return op < lt_ir_opn && lt_ir_ops[op].cls == LT_IC_LANE;
}

static void stack(lt_smod_t *s, const lt_blk_t *b)
{
    int32_t  o  = 32;
    uint32_t hi = 0;

    assert(s != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    s->fpo   = o; o += 8;
    s->tido  = o; o += 8;
    s->ntdo  = o; o += 8;
    s->liveo = o; o += 8;
    if (s->vmaj != 0u) { s->ntro = o; o += 8; s->lmbo = o; o += 8; }
    if (s->rdv != 0u)
        { s->survo = o; o += 8; s->mino = o; o += 8; s->rnco = o; o += 8; }

    for (uint32_t i = 0; i < b->nins; i++) {
        int64_t k;

        if (b->ins[i].op != (uint8_t)LT_IR_ARG) continue;
        k = kidx(b, b->ins[i].a[1]);
        if (k >= 0 && k + 1 > (int64_t)hi) hi = (uint32_t)k + 1u;
    }
    s->narg  = hi;
    s->frame = (o + 15) & ~15;
}

static uint32_t vmajok(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->wave <= 64u);

    if ((lt_copt() & LT_OF_VALMAJ) == 0u) return 0u;
    if (b->wave < 2u || b->wave > 64u)    return 0u;
    return ((b->wave & (b->wave - 1u)) == 0u) ? 1u : 0u;
}

static void frame(lt_smod_t *s, const lt_blk_t *b)
{
    uint32_t z  = 0;
    uint32_t w, lm, pr, lk;

    assert(s != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    s->vmaj = vmajok(b);
    w = (s->vmaj != 0u) ? b->wave : 1u;
    s->wlan = w;
    s->pitc = (s->vmaj != 0u) ? S_SLOT * w + S_PAD : S_SLOT;
    pr = s->pitc / w;
    lm = (b->lmem + 15u) & ~15u;
    lk = (s->vmaj != 0u) ? 0u : lm / S_SLOT;
    s->lmsz = lm;
    s->lmbo = 0;
    s->ntro = 0;

    for (uint32_t i = 0; i < b->nval; i++)
        { s->slot[i] = (int32_t)(z * s->pitc); z++; }
    s->nval = b->nval;
    if (s->vmaj == 0u) { s->lmo = (int32_t)(z * S_SLOT); z += lk; }
    s->slabsz = z * S_SLOT;

    s->nbar  = 0u;
    s->nbr   = 0u;
    s->nexec = 0u;
    s->nlan  = 0u;
    s->nbcu  = 0u;
    s->wave  = b->wave;
    for (uint32_t i = 0; i < b->nins; i++) {
        if (b->ins[i].op == (uint8_t)LT_IR_BAR) { s->nbar++; s->nbr++; }
        if (b->ins[i].op == (uint8_t)LT_IR_SSTORE
            || b->ins[i].op == (uint8_t)LT_IR_SLOAD) s->nbar++;
        if (islane(b->ins[i].op)) s->nbar += 2u;
        if (lt_ir_ops[b->ins[i].op].cls == LT_IC_EXEC) s->nexec++;
        if (islane(b->ins[i].op)) s->nlan++;
        if (s->gath != 0u && b->ins[i].op == (uint8_t)LT_IR_BRCU)
            { s->nbar += 2u; s->nlan++; s->nbcu++; }
    }

    s->reso = (int32_t)(z * s->pitc);
    if (s->nbar != 0u) z++;
    s->execo = (int32_t)(z * s->pitc);
    if (s->nexec != 0u) z += 1u + LT_MAX_SDEP;
    s->xexo = (int32_t)(z * s->pitc);
    if (s->nlan != 0u && s->nexec != 0u) z++;
    s->xsno = (int32_t)(z * s->pitc);
    if (s->nlan != 0u) z++;
    s->rndo = (int32_t)(z * s->pitc);
    if (s->rdv != 0u) z++;
    s->bcuo = (int32_t)(z * s->pitc);
    if (s->nbcu != 0u) z++;
    if (s->vmaj != 0u) s->lmo = (int32_t)(z * s->pitc);
    s->stride = (z * pr + lm - lk * S_SLOT + 15u) & ~15u;
    s->lstp   = (s->vmaj != 0u) ? S_SLOT : s->stride;
    s->smem   = b->smem;

    stack(s, b);
}

/* ---- Prologue and epilogue ---- */

static void head(lt_smod_t *s)
{
    uint32_t f = (uint32_t)s->frame >> 3;

    assert(s->frame > 0 && s->frame < LT_PAGE);
    assert((s->frame & 15) == 0);

    ew(s, 0xA9807BFDu | (((0u - f) & 0x7Fu) << 15));
    ew(s, 0x910003FDu);
    ew(s, 0xA90153F3u);
    ew(s, 0xAA0003F4u);
    ldw(s, R_0, R_20, lszo(0u));
    for (uint32_t k = 1u; k < 3u; k++) {
        ldw(s, R_1, R_20, lszo(k));
        ew(s, 0x9B007C00u | rr(R_0, R_0, R_1));
    }
    stm(s, R_0, R_FP, s->ntdo);
    stm(s, R_0, R_FP, s->liveo);
    if (s->vmaj != 0u) {
        addi(s, R_1, R_0, (int32_t)s->wlan - 1);
        movi(s, R_2, (int64_t)s->wlan - 1);
        ew(s, 0x8A200000u | rr(R_1, R_1, R_2));
        stm(s, R_1, R_FP, s->ntro);
    }
    movi(s, R_0, 0);
    stm(s, R_0, R_FP, s->tido);
    if (s->rdv != 0u) stm(s, R_0, R_FP, s->rnco);
}

static void resst(lt_smod_t *s, int32_t v)
{
    movi(s, R_0, v);
    stm(s, R_0, R_19, s->reso);
}

static void seat(lt_smod_t *s)
{
    assert(s != NULL);
    assert(s->wlan > 1u);

    if (s->lmsz != 0u) {
        movi(s, R_1, (int64_t)s->lmsz);
        ew(s, 0x9B007C00u | rr(R_1, R_3, R_1));
        ew(s, 0x8B000000u | rr(R_1, R_19, R_1));
        addi(s, R_1, R_1, s->lmo);
        stm(s, R_1, R_FP, s->lmbo);
    }
    ew(s, 0x8B000000u | (3u << 10) | rr(R_19, R_19, R_3));
}

static void catchup(lt_smod_t *s)
{
    uint32_t ex;

    assert(s != NULL);
    assert(s->rdv != 0u);

    ldm(s, R_1, R_FP, s->survo);
    cmpi(s, R_1, 0u);
    ex = jrel(s, CC_EQ);
    ew(s, 0xB100001Fu | (1u << 10) | rr(0, 0, 0));
    jcc(s, CC_EQ, S_TAIL);
    ldm(s, R_1, R_FP, s->mino);
    ew(s, 0xEB00001Fu | rr(0, R_0, R_1));
    jcc(s, CC_GE, S_TAIL);
    stm(s, R_0, R_FP, s->mino);
    jmp(s, S_TAIL);
    putb(s, ex, s->clen);
    ldm(s, R_1, R_FP, s->mino);
    ew(s, 0xEB00001Fu | rr(0, R_0, R_1));
    jcc(s, CC_NE, S_TAIL);
}

static uint32_t laneh(lt_smod_t *s, uint32_t *jge)
{
    uint32_t bh;

    ldm(s, R_0, R_FP, s->tido);
    ldm(s, R_1, R_FP, s->ntdo);
    ew(s, 0xEB00001Fu | rr(0, 0, 1));
    *jge = jrel(s, CC_GE);

    ldm(s, R_19, R_20, (int32_t)offsetof(lt_lnch_t, slab));
    if (s->vmaj != 0u) {
        movi(s, R_2, (int64_t)s->wlan - 1);
        ew(s, 0x8A000000u | rr(R_3, R_0, R_2));
        ew(s, 0x8A200000u | rr(R_0, R_0, R_2));
    }
    movi(s, R_1, (int64_t)s->stride);
    ew(s, 0x9B007C00u | rr(0, 0, 1));
    ew(s, 0x8B000000u | rr(R_19, R_19, 0));
    if (s->vmaj != 0u) seat(s);

    if (s->nbar == 0u) return 0u;

    ldm(s, R_0, R_19, s->reso);
    if (s->rdv != 0u) catchup(s);
    cmpi(s, R_0, 0u);
    bh = jrel(s, CC_EQ);
    ew(s, 0xB100001Fu | (1u << 10) | rr(0, 0, 0));
    jcc(s, CC_EQ, S_TAIL);
    for (uint32_t k = 1; k <= s->nbar; k++) {
        cmpi(s, R_0, k);
        s->bfx[k] = jrel(s, CC_EQ);
    }
    jmp(s, S_TAIL);
    return bh;
}

static void tail(lt_smod_t *s)
{
    uint32_t f = (uint32_t)s->frame >> 3;

    ew(s, 0xA94153F3u);
    ew(s, 0xA8C07BFDu | ((f & 0x7Fu) << 15));
    ew(s, 0xD65F03C0u);
}

/* ---- Body ---- */

static void lexit(lt_smod_t *s)
{
    if (s->nbar != 0u) {
        resst(s, -1);
        ldm(s, R_0, R_FP, s->liveo);
        ew(s, 0xD1000000u | (1u << 10) | rr(0, 0, 0));
        stm(s, R_0, R_FP, s->liveo);
    }
}

static void dmb(lt_smod_t *s, const lt_bin_t *n)
{
    uint32_t o = LT_MORD(n->imm);

    assert(s != NULL && n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT);

    if (o == (uint32_t)LT_MO_WEAK || o == (uint32_t)LT_MO_RELAXED) return;
    if (LT_MSCP(n->imm) == (uint32_t)LT_MS_SYSTEM) {
        ew(s, 0xD5033FBFu);                          /* per llvm-mc dmb-sy */
        return;
    }
    if (o == (uint32_t)LT_MO_ACQUIRE) {
        ew(s, 0xD50339BFu);                          /* per llvm-mc dmb-ishld */
        return;
    }
    ew(s, 0xD5033BBFu);                              /* per llvm-mc dmb-ish */
}

static void halt(lt_smod_t *s, uint32_t k)
{
    assert(s != NULL);
    assert(k > 0u);

    if (k > s->nbar || k > LT_MAX_SBAR) {
        lt_wput(LT_W_TOOBAR, LT_EFULL, NULL, 0u, k, s->nbar);
        s->nerr++;
        return;
    }
    resst(s, (int32_t)k);
    if (s->rdv != 0u) {
        ldm(s, R_0, R_FP, s->rnco);
        stm(s, R_0, R_19, s->rndo);
    }
    jmp(s, S_TAIL);
    s->bat[k] = s->clen;
}

static void sync(lt_smod_t *s)
{
    assert(s != NULL);
    assert(s->kbar <= LT_MAX_SBAR);

    halt(s, ++s->kbar);
}

/* The lowest number goes first, so the barriers are numbered above every
   other stop and wait for all of them. */
static void barr(lt_smod_t *s)
{
    assert(s != NULL);
    assert(s->nbr <= s->nbar);

    s->kbr++;
    halt(s, s->nbar - s->nbr + s->kbr);
}

static void trap(lt_smod_t *s, const lt_bin_t *n)
{
    assert(s != NULL && n != NULL);
    assert(n->na == 0u);

    movi(s, R_0, (int64_t)n->line);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, trap));
    jmp(s, S_STOP);
}

static int32_t slotof(const lt_smod_t *s, int32_t v)
{
    assert(s != NULL);
    assert(s->stride != 0u);

    return (v >= 0 && (uint32_t)v < s->nval) ? s->slot[v] : 0;
}


static void mset(lt_smod_t *s, int64_t v, size_t off)
{
    assert(s != NULL);
    assert(off < sizeof(lt_lnch_t));

    movi(s, R_0, v);
    stm(s, R_0, R_20, (int32_t)off);
}

static void mlane(lt_smod_t *s, const lt_bin_t *n)
{
    assert(s != NULL && n != NULL);
    assert(n->na == 4u);

    mset(s, slotof(s, n->a[1]), offsetof(lt_lnch_t, xa));
    mset(s, slotof(s, n->a[2]), offsetof(lt_lnch_t, xb));
    mset(s, slotof(s, n->a[3]), offsetof(lt_lnch_t, xc));
    mset(s, (int64_t)sslt(s, 1u), offsetof(lt_lnch_t, xstp));
    mset(s, (int64_t)LT_MSHP(n->imm), offsetof(lt_lnch_t, xsrc));
    mset(s, (int64_t)LT_MIDX(n->imm), offsetof(lt_lnch_t, xlan));
}

static void lgo(lt_smod_t *s, uint32_t ty, int64_t xe, uint32_t w)
{
    assert(s != NULL);
    assert(s->rdv == 0u || s->reso != 0);

    movi(s, R_0, (int64_t)s->stride);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xstr));
    movi(s, R_0, (int64_t)s->lstp);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xlst));
    ldm(s, R_0, R_FP, s->tido);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xcur));
    movi(s, R_0, (int64_t)ty);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xty));
    movi(s, R_0, xe);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xexe));
    movi(s, R_0, (int64_t)w);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xwid));
    if (s->rdv != 0u) {
        mset(s, s->reso, offsetof(lt_lnch_t, xres));
        mset(s, s->rndo, offsetof(lt_lnch_t, xrnd));
        mset(s, (int64_t)s->kbar, offsetof(lt_lnch_t, xbar));
        ldm(s, R_0, R_FP, s->rnco);
        stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xnow));
    }

    ldm(s, R_16, R_20, (int32_t)(offsetof(lt_lnch_t, fn) + 64u));
    ew(s, 0xAA000000u | rr(R_0, R_ZR, R_20));
    ew(s, 0xD63F0000u | rr(0, R_16, 0));
}

static void xlane(lt_smod_t *s, const lt_bin_t *n)
{
    int      mm = (n->op == (uint8_t)LT_IR_MATMUL
                   || n->op == (uint8_t)LT_IR_FRAG);
    int32_t  ll = (n->na > 2u) ? slotof(s, n->a[2]) : 0;
    int64_t  xe = (int64_t)LT_X_ALL;
    uint32_t w  = wid(s, n);

    assert(s != NULL && n != NULL);
    assert(s->stride != 0u);

    if (w == 0u) return;
    if (s->nexec != 0u) {
        xe = (int64_t)s->xexo;
        ldm(s, R_0, R_19, s->execo);
        stm(s, R_0, R_19, s->xexo);
    }
    if (!mm && n->na > 1u) {
        ldv(s, R_0, n->a[1]);
        stm(s, R_0, R_19, s->xsno);
    }
    sync(s);

    movi(s, R_0, (int64_t)n->op);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xop));
    if (mm) mlane(s, n);
    else {
        mset(s, s->xsno, offsetof(lt_lnch_t, xsrc));
        mset(s, ll, offsetof(lt_lnch_t, xlan));
        mset(s, n->imm, offsetof(lt_lnch_t, xa));
    }
    lgo(s, n->ty, xe, w);

    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
    sync(s);
}

static void ubr(lt_smod_t *s, const lt_bin_t *n)
{
    int64_t  xe = (int64_t)LT_X_ALL;
    uint32_t w  = wid(s, n);

    assert(s != NULL && n != NULL);
    assert(n->na >= 2u);

    if (w == 0u) return;
    if (s->nexec != 0u) {
        xe = (int64_t)s->xexo;
        ldm(s, R_0, R_19, s->execo);
        stm(s, R_0, R_19, s->xexo);
    }
    ldv(s, R_0, n->a[0]);
    stm(s, R_0, R_19, s->xsno);
    sync(s);

    movi(s, R_0, (int64_t)LT_IR_READFRST);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xop));
    mset(s, s->xsno, offsetof(lt_lnch_t, xsrc));
    mset(s, 0, offsetof(lt_lnch_t, xlan));
    mset(s, 0, offsetof(lt_lnch_t, xa));
    lgo(s, LT_IT_U64, xe, w);
    stm(s, R_0, R_19, s->bcuo);
    sync(s);

    ldm(s, R_0, R_19, s->bcuo);
    jfix(s, 0xB5000000u | rr(0, 0, 0), n->a[1]);
}

static void hfarg(lt_smod_t *s, int32_t v, int k, uint32_t ty, int32_t off)
{
    assert(s != NULL);
    assert(off >= 0);

    if (k != 0) {
        sfld(s, 0, v, 0, k);
        ew(s, 0x1E260000u | rr(R_0, 0, 0));
    } else {
        ldv(s, R_0, v);
        narrow(s, R_0, ty);
    }
    stm(s, R_0, R_20, off);
}

static int hnum(uint32_t op)
{
    return op == (uint32_t)LT_IR_FMINNUM || op == (uint32_t)LT_IR_FMAXNUM
        || op == (uint32_t)LT_IR_FCLASS;
}

static void fmth(lt_smod_t *s, const lt_bin_t *n)
{
    int     k = hnum(n->op) ? 0 : half(n->ty);
    int64_t wt;

    assert(s != NULL && n != NULL);
    assert(n->na >= 2u);

    if (lt_itcls(n->ty) != LT_TC_FLOAT) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    wt = (k != 0) ? (int64_t)LT_IT_F32 : (int64_t)n->ty;

    hfarg(s, n->a[1], k, n->ty, (int32_t)offsetof(lt_lnch_t, xa));
    if (hnum(n->op)) {
        hfarg(s, n->a[2], k, n->ty, (int32_t)offsetof(lt_lnch_t, xb));
    } else {
        if (n->op == (uint8_t)LT_IR_FLDEXP) ldv(s, R_0, n->a[2]);
        else                                movi(s, R_0, 0);
        stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xb));
    }
    movi(s, R_0, (int64_t)n->op);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xop));
    movi(s, R_0, wt);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xty));

    ldm(s, R_16, R_20, (int32_t)(offsetof(lt_lnch_t, fn) + 72u));
    ew(s, 0xAA000000u | rr(R_0, R_ZR, R_20));
    ew(s, 0xD63F0000u | rr(0, R_16, 0));

    if (n->op == (uint8_t)LT_IR_FFREXPE || k == 0) {
        stv(s, R_0, n->a[0]);
        return;
    }
    ew(s, 0x1E270000u | rr(0, R_0, 0));
    sfst(s, 0, n->a[0], 0, k);
}

static void bperm(lt_smod_t *s, const lt_bin_t *n)
{
    static const size_t OF[3] = {
        offsetof(lt_lnch_t, xa), offsetof(lt_lnch_t, xb),
        offsetof(lt_lnch_t, xc)
    };

    assert(s != NULL && n != NULL);
    assert(n->na == 4u);

    if (lt_itbits(n->ty) != 32u) {
        nope(s, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    for (uint32_t k = 0; k < 3u; k++) {
        ldv(s, R_0, n->a[k + 1u]);
        xtend(s, R_0, 32u, 0);
        stm(s, R_0, R_20, (int32_t)OF[k]);
    }
    movi(s, R_0, (int64_t)n->op);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xop));
    movi(s, R_0, (int64_t)n->ty);
    stm(s, R_0, R_20, (int32_t)offsetof(lt_lnch_t, xty));

    ldm(s, R_16, R_20, (int32_t)(offsetof(lt_lnch_t, fn) + 72u));
    ew(s, 0xAA000000u | rr(R_0, R_ZR, R_20));
    ew(s, 0xD63F0000u | rr(0, R_16, 0));

    narrow(s, R_0, n->ty);
    stv(s, R_0, n->a[0]);
}

static int rndok(lt_smod_t *s, const lt_bin_t *n)
{
    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return 1;
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) return 1;
    if (half(n->ty) != 2) return 1;
    nope(s, LT_W_NORND, LT_EHOLE, lt_rmnm(LT_CRND(n->imm)), n->line);
    return 0;
}

static void facc(lt_smod_t *s, const lt_bin_t *n, int pre)
{
    uint32_t o = LT_MORD(n->imm);

    assert(s != NULL && n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT);

    if (o == (uint32_t)LT_MO_WEAK || o == (uint32_t)LT_MO_RELAXED) return;
    if (pre != 0 && o == (uint32_t)LT_MO_ACQUIRE) return;
    if (pre == 0 && o == (uint32_t)LT_MO_RELEASE) return;
    dmb(s, n);
}

static void memo(lt_smod_t *s, const lt_bin_t *n, int at)
{
    assert(s != NULL && n != NULL);
    assert(at == 0 || at == 1);

    facc(s, n, 1);
    if (at != 0) atom(s, n); else mem(s, n);
    facc(s, n, 0);
}

static void brctl(lt_smod_t *s, const lt_bin_t *n)
{
    assert(s != NULL && n != NULL);
    assert(n->op < LT_IR_COUNT);

    switch (n->op) {
    case LT_IR_BR: jmp(s, n->a[0]); break;
    case LT_IR_RET: case LT_IR_EXIT: lexit(s); jmp(s, S_TAIL); break;
    case LT_IR_TRAP: trap(s, n); break;
    case LT_IR_BRX:
        if (s->nexec == 0u) break;
        ldm(s, R_0, R_19, s->execo);
        jfix(s, 0xB4000000u | rr(0, 0, 0), n->a[0]);
        break;
    default:
        if (n->op == LT_IR_BRCU && s->gath != 0u) { ubr(s, n); break; }
        ldv(s, R_0, n->a[0]);
        jfix(s, 0xB5000000u | rr(0, 0, 0), n->a[1]);
        break;
    }
}

static void step(lt_smod_t *s, const lt_blk_t *b, const lt_bin_t *n)
{
    if (!rndok(s, n)) return;
    if (islane(n->op)) { xlane(s, n); return; }
    switch (n->op) {
    case LT_IR_NOP: case LT_IR_WAIT: break;
    case LT_IR_FENCE: dmb(s, n); break;
    case LT_IR_PUSHEXEC: case LT_IR_POPEXEC: case LT_IR_ANDEXEC:
    case LT_IR_ELSEEXEC: case LT_IR_ALLEXEC:
        emask(s, n); break;
    case LT_IR_CONST:
        movi(s, R_0, n->imm); narrow(s, R_0, n->ty); stv(s, R_0, n->a[0]);
        break;
    case LT_IR_SREG:  sreg(s, b, n); break;
    case LT_IR_ARG:   karg(s, b, n); break;
    case LT_IR_CMP:   cmp(s, n); break;
    case LT_IR_SLOAD: case LT_IR_SSTORE: sync(s); memo(s, n, 0); break;
    case LT_IR_LOAD: case LT_IR_STORE:
    case LT_IR_LLOAD: case LT_IR_LSTORE:
    case LT_IR_GLOAD: case LT_IR_GSTORE: memo(s, n, 0); break;
    case LT_IR_BAR:   barr(s); break;
    case LT_IR_INEG: case LT_IR_BNOT: case LT_IR_MOV: unop(s, n); break;
    case LT_IR_CVT:   cvt(s, n); break;
    case LT_IR_FADD: case LT_IR_FSUB: case LT_IR_FMUL: case LT_IR_FDIV:
    case LT_IR_FMA:  case LT_IR_FNEG: case LT_IR_FABS: case LT_IR_FMIN:
    case LT_IR_FMAX: case LT_IR_FSQRT: case LT_IR_FRCP:
    case LT_IR_FFLOOR: case LT_IR_FCEIL: case LT_IR_FROUND:
    case LT_IR_FTRUNC: case LT_IR_FFTZ:
        flt(s, n); break;
    case LT_IR_FLOG2: case LT_IR_FEXP2: case LT_IR_FSIN: case LT_IR_FCOS:
    case LT_IR_FTANH: hcall(s, n); break;
    case LT_IR_FLDEXP: case LT_IR_FFREXPM: case LT_IR_FFREXPE:
    case LT_IR_FSAT: case LT_IR_FMINNUM: case LT_IR_FMAXNUM:
    case LT_IR_FCLASS: fmth(s, n); break;
    case LT_IR_ATOMADD: case LT_IR_ATOMAND: case LT_IR_ATOMOR:
    case LT_IR_ATOMXOR: case LT_IR_ATOMMIN: case LT_IR_ATOMMAX:
    case LT_IR_ATOMXCH: case LT_IR_ATOMCAS:
        memo(s, n, 1); break;
    case LT_IR_BPOPC: case LT_IR_BCLZ: case LT_IR_BBREV: bits(s, n); break;
    case LT_IR_BPERM: bperm(s, n); break;
    case LT_IR_IMULH: mulh(s, n); break;
    case LT_IR_IDIV: case LT_IR_IREM: divmod(s, n); break;
    case LT_IR_IMIN: case LT_IR_IMAX: minmax(s, n); break;
    case LT_IR_SEL:  pick(s, n); break;
    case LT_IR_IADD: case LT_IR_ISUB: case LT_IR_IMUL:
    case LT_IR_BAND: case LT_IR_BOR:  case LT_IR_BXOR:
        alu(s, n); break;
    case LT_IR_BSHL: case LT_IR_BSHR: case LT_IR_BSAR:
        shift(s, n); break;
    case LT_IR_BR: case LT_IR_BRC: case LT_IR_BRCU: case LT_IR_BRX:
    case LT_IR_RET: case LT_IR_EXIT: case LT_IR_TRAP: brctl(s, n); break;
    default:
        lt_wput(LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, n->op, n->ty);
        s->nerr++;
        break;
    }
}

static void patch(lt_smod_t *s, const lt_blk_t *b, uint32_t cont, uint32_t stp)
{
    for (uint32_t i = 0; i < s->nfix; i++) {
        uint32_t at  = s->fix[i].at;
        uint32_t lbl = s->fix[i].lbl;
        uint32_t dst;

        if (lbl == (uint32_t)S_STOP)      dst = stp;
        else if (lbl == (uint32_t)S_TAIL) dst = cont;
        else if (lbl < b->nlbl)      dst = s->lat[lbl];
        else {
            nope(s, LT_W_BADBR, LT_EHOLE, NULL, 0u);
            continue;
        }

        putb(s, at, dst);
    }
}

static void marks(lt_smod_t *s, const lt_blk_t *b, uint32_t i)
{
    for (uint32_t k = 0; k < b->nlbl; k++)
        if (b->lbl[k].at == (int32_t)i) s->lat[k] = s->clen;
}

/* ---- Entry ---- */

void
lt_sini(lt_smod_t *s)
{
    uint32_t g;

    assert(s != NULL);
    g = s->gen;
    memset(s, 0, sizeof(*s));
    s->gen = g + 1u;
}

uint64_t
lt_sval(const lt_smod_t *s, const lt_lnch_t *l, int32_t v)
{
    uint64_t r = 0;
    size_t   o;

    assert(s != NULL && l != NULL);
    assert(s->stride != 0u);

    if (v < 0 || (uint32_t)v >= s->nval) return 0u;
    if (l->slab == 0u) return 0u;

    o = (size_t)(l->olane / s->wlan) * s->wlan * s->stride
      + (size_t)(l->olane % s->wlan) * s->lstp + (size_t)s->slot[v];
    memcpy(&r, (const void *)(uintptr_t)(l->slab + o), sizeof r);
    return r;
}

static void lsto(lt_smod_t *s, uint32_t k)
{
    stw(s, R_0, R_20, lido(k));
}

static void lbump(lt_smod_t *s, uint32_t k)
{
    ldw(s, R_0, R_20, lido(k));
    addi(s, R_0, R_0, 1);
    ldw(s, R_1, R_20, lszo(k));
    ew(s, 0xEB00001Fu | rr(0, R_0, R_1));
}

static void lzed(lt_smod_t *s)
{
    assert(s != NULL);
    assert(s->clen < LT_MAX_SCODE);

    movi(s, R_0, 0);
    for (uint32_t k = 0; k < 3u; k++) lsto(s, k);
}

static void lstep(lt_smod_t *s)
{
    uint32_t c0, c1, e0, e1;

    assert(s != NULL);
    assert(s->clen < LT_MAX_SCODE);

    lbump(s, 0u);
    c0 = jrel(s, CC_LO);
    movi(s, R_0, 0);
    lsto(s, 0u);
    lbump(s, 1u);
    c1 = jrel(s, CC_LO);
    movi(s, R_0, 0);
    lsto(s, 1u);
    ldw(s, R_0, R_20, lido(2u));
    addi(s, R_0, R_0, 1);
    lsto(s, 2u);
    e0 = jrel(s, -1);
    putb(s, c1, s->clen);
    lsto(s, 1u);
    e1 = jrel(s, -1);
    putb(s, c0, s->clen);
    lsto(s, 0u);
    putb(s, e0, s->clen);
    putb(s, e1, s->clen);
}

static uint32_t looph(lt_smod_t *s, uint32_t *done)
{
    uint32_t lane, bh;

    movi(s, R_0, 0);
    stm(s, R_0, R_FP, s->tido);
    lzed(s);
    lane = s->clen;
    bh   = laneh(s, done);
    if (s->nbar != 0u) putb(s, bh, s->clen);
    execi(s);
    return lane;
}

static void rndin(lt_smod_t *s)
{
    assert(s != NULL);
    assert(s->rdv != 0u);

    movi(s, R_0, 1);
    stm(s, R_0, R_FP, s->survo);
    movi(s, R_0, 0x7FFFFFFF);
    stm(s, R_0, R_FP, s->mino);
}

static void rndbk(lt_smod_t *s, uint32_t top, uint32_t etop)
{
    assert(s != NULL);
    assert(etop >= top);

    if (s->rdv != 0u) {
        uint32_t sk;

        ldm(s, R_0, R_FP, s->survo);
        sk = s->clen;
        ew(s, 0xB4000000u | rr(0, 0, 0));
        movi(s, R_0, 0);
        stm(s, R_0, R_FP, s->survo);
        ldm(s, R_0, R_FP, s->rnco);
        addi(s, R_0, R_0, 1);
        stm(s, R_0, R_FP, s->rnco);
        ew(s, 0x14000000u | ((etop - s->clen) & 0x03FFFFFFu));
        putb(s, sk, s->clen);
    }
    if (s->nbar != 0u) {
        ldm(s, R_0, R_FP, s->liveo);
        ew(s, 0xB5000000u | (((top - s->clen) & 0x7FFFFu) << 5) | rr(0, 0, 0));
    }
}

lt_res_t
lt_semit(lt_smod_t *s, const lt_blk_t *b)
{
    assert(s != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    uint32_t top, etop, lane, cont, done, stp;
    int      trc = lt_oon(LT_O_STEP);
    int      dbg = lt_dbon();

    if (b->nval > LT_MAX_BVAL || b->nlbl > LT_MAX_BLBL) return LT_EFULL;
    if (lt_bfix(b) != LT_OK) return LT_EHOLE;
    if (lt_bdef(b) != LT_OK) return LT_EHOLE;

    s->gath = (uint32_t)lt_blsk(b);
    s->rdv  = s->gath | (uint32_t)lt_bbsk(b);
    frame(s, b);
    if (s->nbar > LT_MAX_SBAR) return LT_EFULL;
    if (s->stride > LT_MAX_SSLAB) return LT_EFULL;
    s->kbar = 0u;
    s->kbr  = 0u;
    s->edep = 0u;
    head(s);

    top  = s->clen;
    if (s->rdv != 0u) rndin(s);
    etop = s->clen;
    lane = looph(s, &done);

    for (uint32_t i = 0; i < b->nins; i++) {
        marks(s, b, i);
        if (dbg) stopck(s);
        if (trc) trace(s, &b->ins[i], i);
        step(s, b, &b->ins[i]);
    }
    marks(s, b, b->nins);

    lexit(s);
    cont = s->clen;
    ldm(s, R_0, R_FP, s->tido);
    ew(s, 0x91000000u | (1u << 10) | rr(0, 0, 0));
    stm(s, R_0, R_FP, s->tido);
    lstep(s);
    ew(s, 0x14000000u | ((lane - s->clen) & 0x03FFFFFFu));

    putb(s, done, s->clen);
    rndbk(s, top, etop);

    for (uint32_t k = 1; k <= s->nbar; k++) putb(s, s->bfx[k], s->bat[k]);
    stp = stopst(s, dbg);
    patch(s, b, cont, stp);
    tail(s);
    s->gen++;

    if (s->kbar + s->kbr != s->nbar || s->edep != 0u) return LT_EBAD;
    if (s->clen >= LT_MAX_SCODE) return LT_EFULL;
    return (s->nerr == 0u) ? LT_OK : LT_EBAD;
}
