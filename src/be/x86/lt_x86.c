/*
 * lt_x86.c — Lingua to x86-64.
 *
 * Every value gets a frame slot, every operation loads its operands into
 * RAX and RCX and writes the answer back. The launch block arrives as one
 * pointer, which is the only place the two host ABIs differ.
 *
 * Every id gets a slot whether anything ever writes it or not. That is tidy,
 * and it means reading a value nothing defined hands you whatever the slot
 * happened to hold, which nobody noticed until SPIR-V started refusing them.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_x86.h"
#include "lt_evex.h"
#include "lt_cfg.h"
#include "lt_obs.h"
#include "lt_dbg.h"
#include "lt_lane.h"
#include "lt_soft.h"
#include "lt_why.h"
#include <math.h>
#include <string.h>
#include <stddef.h>
#include <assert.h>

/* ---- Registers ---- */

#define R_AX  0
#define R_CX  1
#define R_DX  2
#define R_BX  3
#define R_SP  4
#define R_BP  5
#define R_DI  7
#define R_12  12
#define R_13  13
#define R_14  14
#define R_15  15

/* ---- Wide: vector scratch and the two mask registers ---- */

#define Z_A   0
#define Z_B   1
#define Z_D   2
#define Z_E   3
#define K_M   1
#define K_T   2

#define CC_E   0x04
#define CC_NE  0x05
#define CC_B   0x02
#define CC_AE  0x03
#define CC_BE  0x06
#define CC_A   0x07
#define CC_L   0x0C
#define CC_GE  0x0D
#define CC_LE  0x0E
#define CC_G   0x0F
#define CC_P   0x0A
#define CC_NP  0x0B
#define CC_S   0x08
#define CC_NS  0x09

#define X_SLOT  8u
#define X_PAD   64u
#define X_TAIL  (-2)
#define X_STOP  (-3)
#define X_ROOM  65536u
#define LT_PAGE 4096

/* ---- Bytes ---- */

static void nope(lt_xmod_t *x, uint16_t c, lt_res_t r, const char *w,
                 uint32_t at)
{
    lt_wput(c, r, w, at, 0u, 0u);
    x->nerr++;
}

static void eb(lt_xmod_t *x, uint8_t v)
{
    if (x->clen < LT_MAX_CODE) x->code[x->clen++] = v;
    else nope(x, LT_W_CODEFULL, LT_EFULL, NULL, 0u);
}

static void e32(lt_xmod_t *x, int32_t v)
{
    eb(x, (uint8_t)v);
    eb(x, (uint8_t)((uint32_t)v >> 8));
    eb(x, (uint8_t)((uint32_t)v >> 16));
    eb(x, (uint8_t)((uint32_t)v >> 24));
}

static void put32(lt_xmod_t *x, uint32_t at, int32_t v)
{
    if (at + 4u > x->clen) {
        nope(x, LT_W_CODEFULL, LT_EFULL, "patch", 0u);
        return;
    }
    x->code[at]      = (uint8_t)v;
    x->code[at + 1u] = (uint8_t)((uint32_t)v >> 8);
    x->code[at + 2u] = (uint8_t)((uint32_t)v >> 16);
    x->code[at + 3u] = (uint8_t)((uint32_t)v >> 24);
}

static void rexw(lt_xmod_t *x, int r, int rm)
{
    uint8_t v = 0x48u;
    if (r  >= 8) v |= 4u;
    if (rm >= 8) v |= 1u;
    eb(x, v);
}

static void rexn(lt_xmod_t *x, int w, int r, int rm)
{
    uint8_t v = (uint8_t)(w ? 0x48u : 0x40u);
    if (r  >= 8) v |= 4u;
    if (rm >= 8) v |= 1u;
    if (v != 0x40u) eb(x, v);
}

static void mrm(lt_xmod_t *x, int mod, int r, int rm)
{
    eb(x, (uint8_t)((mod << 6) | ((r & 7) << 3) | (rm & 7)));
}

/* ---- EXEC ---- */

static uint32_t guard(lt_xmod_t *x)
{
    uint32_t j;

    if (x->nexec == 0u) return 0u;
    rexw(x, 0, R_14); eb(x, 0x83u); mrm(x, 2, 7, R_14);
    e32(x, x->execo); eb(x, 0u);
    eb(x, 0x0Fu); eb(x, (uint8_t)(0x80u + (unsigned)CC_E));
    j = x->clen;
    e32(x, 0);
    return j;
}

static void unguard(lt_xmod_t *x, uint32_t j)
{
    if (j != 0u) put32(x, j, (int32_t)x->clen - (int32_t)(j + 4u));
}

/* ---- Memory ---- */

static void ldm(lt_xmod_t *x, int r, int base, int32_t off)
{
    rexw(x, r, base); eb(x, 0x8Bu); mrm(x, 2, r, base); e32(x, off);
}

static void stm(lt_xmod_t *x, int r, int base, int32_t off)
{
    rexw(x, r, base); eb(x, 0x89u); mrm(x, 2, r, base); e32(x, off);
}

static int32_t xslt(const lt_xmod_t *x, uint32_t k)
{
    assert(x != NULL);
    assert(x->wlan != 0u && x->wlan <= 64u);

    return (int32_t)(x->pitc * k);
}

/* ---- Registers held ---- */

static const int XR[LT_MAX_XREG] = { 8, 9, 10, 11 };

static void rmov(lt_xmod_t *x, int d, int s)
{
    assert(x != NULL);
    assert(d != s);

    rexw(x, s, d); eb(x, 0x89u); mrm(x, 3, s, d);
}

static void rclr(lt_xmod_t *x)
{
    assert(x != NULL);
    assert(LT_MAX_XREG > 0u);

    for (uint32_t i = 0; i < LT_MAX_XREG; i++) {
        x->rval[i] = LT_V_NONE;
        x->rdrt[i] = 0u;
        x->rw32[i] = 0u;
        x->rage[i] = 0u;
    }
    x->rclk = 0u;
    x->rkep = 0u;
}

static void rspil(lt_xmod_t *x, uint32_t i)
{
    assert(x != NULL);
    assert(i < LT_MAX_XREG);

    if (x->rval[i] != LT_V_NONE && x->rdrt[i] != 0u) {
        int32_t o = x->slot[x->rval[i]];

        if (x->rw32[i] != 0u) {
            rexn(x, 0, XR[i], R_14); eb(x, 0x89u);
            mrm(x, 2, XR[i], R_14); e32(x, o);
        } else {
            stm(x, XR[i], R_14, o);
        }
        x->nsst++;
    }
    x->rval[i] = LT_V_NONE;
    x->rdrt[i] = 0u;
    x->rw32[i] = 0u;
}

static void rflsh(lt_xmod_t *x)
{
    assert(x != NULL);
    assert(x->nval <= LT_MAX_BVAL);

    for (uint32_t i = 0; i < LT_MAX_XREG; i++) rspil(x, i);
}

static int rfind(const lt_xmod_t *x, int32_t v)
{
    assert(x != NULL);
    assert(v >= 0);

    for (uint32_t i = 0; i < LT_MAX_XREG; i++)
        if (x->rval[i] == v) return (int)i;
    return -1;
}

static void rout(lt_xmod_t *x, int32_t v)
{
    int i;

    assert(x != NULL);
    assert(v >= 0);

    i = rfind(x, v);
    if (i >= 0) rspil(x, (uint32_t)i);
}

static int rpick(lt_xmod_t *x, int32_t v, int w32)
{
    uint32_t lo = 0xFFFFFFFFu;
    uint32_t b  = 0u;

    assert(x != NULL);
    assert(v >= 0);

    for (uint32_t i = 0; i < LT_MAX_XREG; i++) {
        uint32_t a = (x->rval[i] == LT_V_NONE) ? 0u : x->rage[i];

        if (a < lo) { lo = a; b = i; }
    }
    rspil(x, b);
    x->rval[b] = v;
    x->rw32[b] = (uint8_t)(w32 != 0);
    x->rage[b] = ++x->rclk;
    return (int)b;
}

static int rsrc(lt_xmod_t *x, int32_t v)
{
    int i;

    assert(x != NULL);
    assert(LT_MAX_XREG > 0u);

    if (x->rgon == 0u || v < 0 || (uint32_t)v >= LT_MAX_BVAL) return -1;
    i = rfind(x, v);
    if (i < 0 || x->rw32[i] != 0u) return -1;
    x->rage[i] = ++x->rclk;
    return XR[i];
}

static void rput(lt_xmod_t *x, int r, int32_t v)
{
    int i = rfind(x, v);
    int nw;

    assert(x != NULL);
    assert(v >= 0);

    if (i >= 0 && x->rw32[i] != 0u) { rspil(x, (uint32_t)i); i = -1; }
    nw = (i < 0);
    if (nw) i = rpick(x, v, 0);
    if (x->nexec == 0u) {
        rmov(x, XR[i], r);
    } else {
        rexw(x, 0, R_14); eb(x, 0x83u); mrm(x, 2, 7, R_14);
        e32(x, x->execo); eb(x, 0u);
        if (nw) {
            x->nsld++;
            rexw(x, r, R_14); eb(x, 0x0Fu); eb(x, (uint8_t)(0x40u + CC_E));
            mrm(x, 2, r, R_14); e32(x, x->slot[v]);
            rmov(x, XR[i], r);
        } else {
            rexw(x, XR[i], r); eb(x, 0x0Fu);
            eb(x, (uint8_t)(0x40u + CC_NE)); mrm(x, 3, XR[i], r);
        }
    }
    x->rdrt[i] = 1u;
    x->rage[i] = ++x->rclk;
}

/* ---- Values ---- */

static void ldv(lt_xmod_t *x, int r, int32_t v)
{
    int i;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(x, LT_W_NOSLOT, LT_EHOLE, "src", 0u);
        return;
    }
    i = (x->rgon != 0u) ? rfind(x, v) : -1;
    if (i >= 0 && x->rw32[i] != 0u) { rspil(x, (uint32_t)i); i = -1; }
    if (i >= 0) {
        x->rage[i] = ++x->rclk;
        rmov(x, r, XR[i]);
        return;
    }
    x->nsld++;
    ldm(x, r, R_14, x->slot[v]);
}

static void stv(lt_xmod_t *x, int r, int32_t v)
{
    uint32_t j;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(x, LT_W_NOSLOT, LT_EHOLE, "dst", 0u);
        return;
    }
    if (x->rgon != 0u && x->rkep > ((x->nexec != 0u) ? 1u : 0u)) {
        rput(x, r, v);
        return;
    }
    if (x->rgon != 0u) rout(x, v);
    x->nsst++;
    j = guard(x);
    stm(x, r, R_14, x->slot[v]);
    unguard(x, j);
}

static void stvm(lt_xmod_t *x, int r, int32_t v)
{
    uint32_t j;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(x, LT_W_NOSLOT, LT_EHOLE, "dst", 0u);
        return;
    }
    if (x->rgon != 0u) rout(x, v);
    x->nsst++;
    j = guard(x);
    stm(x, r, R_14, x->slot[v]);
    unguard(x, j);
}

static void movi(lt_xmod_t *x, int r, int64_t v)
{
    if (v >= (int64_t)INT32_MIN && v <= (int64_t)INT32_MAX) {
        rexw(x, 0, r); eb(x, 0xC7u); mrm(x, 3, 0, r); e32(x, (int32_t)v);
        return;
    }
    rexw(x, 0, r);
    eb(x, (uint8_t)(0xB8u + (unsigned)(r & 7)));
    for (int i = 0; i < 8; i++) eb(x, (uint8_t)((uint64_t)v >> (i * 8)));
}

/* ---- Widths ---- */

static void xtend(lt_xmod_t *x, int r, uint32_t w, int s)
{
    if (w == 0u || w >= 64u) return;

    if (w == 1u) { rexw(x, 0, r); eb(x, 0x83u); mrm(x, 3, 4, r); eb(x, 1u); return; }
    if (w == 32u && s) { rexw(x, r, r); eb(x, 0x63u); mrm(x, 3, r, r); return; }
    if (w == 32u)      { eb(x, 0x89u); mrm(x, 3, r, r); return; }

    rexw(x, r, r);
    eb(x, 0x0Fu);
    if (w == 8u) eb(x, (uint8_t)(s ? 0xBEu : 0xB6u));
    else         eb(x, (uint8_t)(s ? 0xBFu : 0xB7u));
    mrm(x, 3, r, r);
}

static void narrow(lt_xmod_t *x, int r, uint32_t ty)
{
    xtend(x, r, lt_itbits(ty), lt_itcls(ty) == LT_TC_SINT);
}

/* ---- Fixups ---- */

static void jfix(lt_xmod_t *x, int32_t lbl)
{
    if (x->nfix >= LT_MAX_XFIX) {
        nope(x, LT_W_FIXFULL, LT_EFULL, NULL, 0u);
        e32(x, 0);
        return;
    }
    x->fix[x->nfix].at  = x->clen;
    x->fix[x->nfix].lbl = (uint32_t)lbl;
    x->nfix++;
    e32(x, 0);
}

static uint32_t jrel(lt_xmod_t *x, int cc)
{
    uint32_t at;

    if (cc < 0) eb(x, 0xE9u);
    else { eb(x, 0x0Fu); eb(x, (uint8_t)(0x80u + (unsigned)cc)); }
    at = x->clen;
    e32(x, 0);
    return at;
}

static void here(lt_xmod_t *x, uint32_t at)
{
    put32(x, at, (int32_t)x->clen - (int32_t)(at + 4u));
}

static void jmp(lt_xmod_t *x, int32_t lbl)
{
    eb(x, 0xE9u); jfix(x, lbl);
}

static void jcc(lt_xmod_t *x, int cc, int32_t lbl)
{
    eb(x, 0x0Fu); eb(x, (uint8_t)(0x80u + (unsigned)cc)); jfix(x, lbl);
}

/* ---- SSE ---- */

static void ldx(lt_xmod_t *x, int xr, int32_t v, int w64)
{
    int i;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(x, LT_W_NOSLOT, LT_EHOLE, "src", 0u);
        return;
    }
    i = (x->rgon != 0u) ? rfind(x, v) : -1;
    if (i >= 0 && x->rw32[i] != 0u && w64) { rspil(x, (uint32_t)i); i = -1; }
    if (i >= 0) {
        x->rage[i] = ++x->rclk;
        eb(x, 0x66u);
        if (w64) rexw(x, xr, XR[i]);
        else     rexn(x, 0, xr, XR[i]);
        eb(x, 0x0Fu); eb(x, 0x6Eu); mrm(x, 3, xr, XR[i]);
        return;
    }
    x->nsld++;
    eb(x, (uint8_t)(w64 ? 0xF2u : 0xF3u));
    eb(x, 0x41u);
    eb(x, 0x0Fu); eb(x, 0x10u); mrm(x, 2, xr, R_14); e32(x, x->slot[v]);
}

static void stx(lt_xmod_t *x, int xr, int32_t v, int w64)
{
    uint32_t j;
    int      i;

    if (v < 0 || (uint32_t)v >= LT_MAX_BVAL) {
        nope(x, LT_W_NOSLOT, LT_EHOLE, "dst", 0u);
        return;
    }
    if (x->rgon != 0u && x->nexec == 0u && x->rkep != 0u) {
        i = rfind(x, v);
        if (i >= 0 && (x->rw32[i] != 0u) != (w64 == 0)) {
            rspil(x, (uint32_t)i);
            i = -1;
        }
        if (i < 0) i = rpick(x, v, w64 == 0);
        eb(x, 0x66u);
        if (w64) rexw(x, xr, XR[i]);
        else     rexn(x, 0, xr, XR[i]);
        eb(x, 0x0Fu); eb(x, 0x7Eu); mrm(x, 3, xr, XR[i]);
        x->rdrt[i] = 1u;
        x->rage[i] = ++x->rclk;
        return;
    }
    if (x->rgon != 0u) rout(x, v);
    x->nsst++;
    j = guard(x);
    eb(x, (uint8_t)(w64 ? 0xF2u : 0xF3u));
    eb(x, 0x41u);
    eb(x, 0x0Fu); eb(x, 0x11u); mrm(x, 2, xr, R_14); e32(x, x->slot[v]);
    unguard(x, j);
}

static void sse(lt_xmod_t *x, uint8_t pfx, uint8_t op, int d, int s)
{
    if (pfx != 0u) eb(x, pfx);
    eb(x, 0x0Fu); eb(x, op); mrm(x, 3, d, s);
}

static void mask(lt_xmod_t *x, int xr, int64_t m)
{
    movi(x, R_AX, m);
    eb(x, 0x66u); rexw(x, xr, R_AX); eb(x, 0x0Fu); eb(x, 0x6Eu);
    mrm(x, 3, xr, R_AX);
}

static void one(lt_xmod_t *x, int xr, int w64)
{
    mask(x, xr, w64 ? (int64_t)0x3FF0000000000000LL : (int64_t)0x3F800000L);
}

static int half(uint32_t ty)
{
    if (lt_itcls(ty) != LT_TC_FLOAT || lt_itbits(ty) != 16u) return 0;
    return (ty == (uint32_t)LT_IT_BF16) ? 2 : 1;
}

static void movdx(lt_xmod_t *x, int xr, int gr)
{
    eb(x, 0x66u); eb(x, 0x0Fu); eb(x, 0x6Eu); mrm(x, 3, xr, gr);
}

static void movxd(lt_xmod_t *x, int gr, int xr)
{
    eb(x, 0x66u); eb(x, 0x0Fu); eb(x, 0x7Eu); mrm(x, 3, xr, gr);
}

static void fld(lt_xmod_t *x, int xr, int32_t v, int w64, int k)
{
    if (k == 0) { ldx(x, xr, v, w64); return; }
    ldv(x, R_AX, v);
    if (k == 2) { eb(x, 0xC1u); mrm(x, 3, 4, R_AX); eb(x, 16u); }
    movdx(x, xr, R_AX);
    if (k == 1) {
        eb(x, 0xC4u); eb(x, 0xE2u); eb(x, 0x79u); eb(x, 0x13u);
        mrm(x, 3, xr, xr);
        x->nf16c++;
    }
}

static void fst(lt_xmod_t *x, int xr, int32_t v, int w64, int k)
{
    if (k == 0) { stx(x, xr, v, w64); return; }
    if (k == 1) {
        eb(x, 0xC4u); eb(x, 0xE3u); eb(x, 0x79u); eb(x, 0x1Du);
        mrm(x, 3, xr, xr); eb(x, (uint8_t)(x->mxon != 0u ? 4u : 0u));
        x->nf16c++;
    }
    movxd(x, R_AX, xr);
    if (k == 2) {
        eb(x, 0x89u); mrm(x, 3, R_AX, R_CX);
        eb(x, 0xC1u); mrm(x, 3, 5, R_CX); eb(x, 16u);
        eb(x, 0x83u); mrm(x, 3, 4, R_CX); eb(x, 1u);
        eb(x, 0x05u); e32(x, 0x7FFF);
        eb(x, 0x01u); mrm(x, 3, R_CX, R_AX);
        eb(x, 0xC1u); mrm(x, 3, 5, R_AX); eb(x, 16u);
    } else {
        eb(x, 0x0Fu); eb(x, 0xB7u); mrm(x, 3, R_AX, R_AX);
    }
    stv(x, R_AX, v);
}

static void hbit(lt_xmod_t *x, const lt_bin_t *n, int k)
{
    ldv(x, R_AX, n->a[1]);
    if (n->op == (uint8_t)LT_IR_FNEG) {
        eb(x, 0x35u); e32(x, 0x8000);
    } else if (n->op == (uint8_t)LT_IR_FABS) {
        eb(x, 0x25u); e32(x, 0x7FFF);
    } else {
        eb(x, 0x89u); mrm(x, 3, R_AX, R_CX);
        eb(x, 0x81u); mrm(x, 3, 4, R_CX); e32(x, 0x8000);
        eb(x, 0x89u); mrm(x, 3, R_AX, R_DX);
        eb(x, 0x81u); mrm(x, 3, 4, R_DX); e32(x, 0x7FFF);
        eb(x, 0x81u); mrm(x, 3, 7, R_DX); e32(x, (k == 2) ? 0x80 : 0x400);
        eb(x, 0x0Fu); eb(x, (uint8_t)(0x40u + CC_B)); mrm(x, 3, R_AX, R_CX);
    }
    stv(x, R_AX, n->a[0]);
}

static void unord(lt_xmod_t *x, int w64, int sr)
{
    uint8_t p = (uint8_t)(w64 ? 0xF2u : 0xF3u);

    sse(x, 0u, 0x28u, 3, 0);
    sse(x, p, 0xC2u, 3, sr); eb(x, 3u);
}

static void blend(lt_xmod_t *x, int w64)
{
    mask(x, 2, w64 ? (int64_t)0x7FF8000000000000LL : (int64_t)0x7FC00000L);
    sse(x, 0u, 0x54u, 2, 3);
    sse(x, 0u, 0x55u, 3, 0);
    sse(x, 0u, 0x56u, 3, 2);
    sse(x, 0u, 0x28u, 0, 3);
}

static void qnan(lt_xmod_t *x, int w64)
{
    unord(x, w64, 3);
    blend(x, w64);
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
lt_xhfn(lt_lnch_t *l)
{
    union { lt_f32fn_t f; uint64_t u; } a;
    union { lt_f64fn_t d; uint64_t u; } b;
    union { lt_lnfn_t n; uint64_t u; } c;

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

static void trace(lt_xmod_t *x, const lt_bin_t *n, uint32_t i)
{
    int32_t  oc = (int32_t)offsetof(lt_lnch_t, ocur);
    int32_t  oe = (int32_t)offsetof(lt_lnch_t, oend);
    uint32_t j;

    ldm(x, R_AX, R_BX, oc);
    rexw(x, 0, R_BX); eb(x, 0x83u); mrm(x, 2, 0, R_BX); e32(x, oc); eb(x, 8u);
    rexw(x, R_AX, R_BX); eb(x, 0x3Bu); mrm(x, 2, R_AX, R_BX); e32(x, oe);
    eb(x, 0x73u); j = x->clen; eb(x, 0u);

    eb(x, 0xC7u); mrm(x, 0, 0, R_AX);
    e32(x, (int32_t)((i & 0xFFFFu) | ((uint32_t)n->op << 16)
                     | ((uint32_t)n->ty << 24)));
    eb(x, 0x8Bu); mrm(x, 2, R_CX, R_BP); e32(x, x->tido);
    eb(x, 0x89u); mrm(x, 1, R_CX, R_AX); eb(x, 4u);

    if (j < x->clen) x->code[j] = (uint8_t)(x->clen - (j + 1u));
    x->otrc++;
}

static void stopck(lt_xmod_t *x, uint32_t i)
{
    uint32_t go;

    assert(x != NULL);
    assert(i < LT_MAX_BINS);

    rexw(x, 0, R_BX); eb(x, 0xFFu); mrm(x, 2, 1, R_BX);
    e32(x, (int32_t)offsetof(lt_lnch_t, obud));
    go = jrel(x, CC_NS);
    movi(x, R_AX, (int64_t)i);
    stm(x, R_AX, R_BX, (int32_t)offsetof(lt_lnch_t, oins));
    jmp(x, X_STOP);
    here(x, go);
}

static void fenck(lt_xmod_t *x, uint32_t k, uint32_t w, uint32_t *ok)
{
    int32_t  fl = (int32_t)(offsetof(lt_lnch_t, flo) + (size_t)k * 8u);
    int32_t  fh = (int32_t)(offsetof(lt_lnch_t, fhi) + (size_t)k * 8u);
    uint32_t nx;

    assert(x != NULL && ok != NULL);
    assert(k < LT_MAX_XFEN && w <= 8u);

    rexw(x, R_CX, R_BX); eb(x, 0x3Bu); mrm(x, 2, R_CX, R_BX); e32(x, fl);
    nx = jrel(x, CC_B);
    rexw(x, R_DX, R_CX); eb(x, 0x8Du); mrm(x, 1, R_DX, R_CX); eb(x, (uint8_t)w);
    rexw(x, R_DX, R_BX); eb(x, 0x3Bu); mrm(x, 2, R_DX, R_BX); e32(x, fh);
    *ok = jrel(x, CC_BE);
    here(x, nx);
}

static void fence(lt_xmod_t *x, uint32_t w)
{
    uint32_t ok[LT_MAX_XFEN + 1u];

    assert(x != NULL);
    assert(w <= 8u);

    if (x->fenc == 0u) return;
    rexw(x, 0, R_BX); eb(x, 0x83u); mrm(x, 2, 7, R_BX);
    e32(x, (int32_t)offsetof(lt_lnch_t, fhi)); eb(x, 0u);
    ok[0] = jrel(x, CC_E);
    for (uint32_t k = 0; k < LT_MAX_XFEN; k++) fenck(x, k, w, &ok[k + 1u]);
    movi(x, R_DX, (int64_t)x->opix);
    stm(x, R_DX, R_BX, (int32_t)offsetof(lt_lnch_t, oins));
    movi(x, R_DX, 1);
    stm(x, R_DX, R_BX, (int32_t)offsetof(lt_lnch_t, ofen));
    jmp(x, X_STOP);
    for (uint32_t k = 0; k <= LT_MAX_XFEN; k++) here(x, ok[k]);
}

static uint32_t stopst(lt_xmod_t *x, int dbg)
{
    uint32_t over = dbg ? jrel(x, -1) : 0u;
    uint32_t stp  = x->clen;

    assert(x != NULL);
    assert(over < LT_MAX_CODE);

    if (dbg) {
        ldm(x, R_AX, R_BP, x->tido);
        stm(x, R_AX, R_BX, (int32_t)offsetof(lt_lnch_t, olane));
        put32(x, over, (int32_t)x->clen - (int32_t)(over + 4u));
    }
    return stp;
}

static void hcall(lt_xmod_t *x, const lt_bin_t *n)
{
    int w64 = (lt_itbits(n->ty) == 64u);
    int h   = half(n->ty);
    int k   = hfidx(n->op);

    rflsh(x);
    if (k < 0) {
        nope(x, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    if (w64) k += (k < 4) ? 4 : 1;

    fld(x, 0, n->a[1], w64, h);
    rexw(x, 0, R_SP); eb(x, 0x81u); mrm(x, 3, 5, R_SP); e32(x, 32);
    ldm(x, R_AX, R_BX,
        (int32_t)(offsetof(lt_lnch_t, fn) + (size_t)k * 8u));
    eb(x, 0xFFu); mrm(x, 3, 2, R_AX);
    rexw(x, 0, R_SP); eb(x, 0x81u); mrm(x, 3, 0, R_SP); e32(x, 32);
    qnan(x, w64);
    fst(x, 0, n->a[0], w64, h);
}

static void fma3(lt_xmod_t *x, const lt_bin_t *n, int w64)
{
    ldx(x, 0, n->a[1], w64);
    ldx(x, 1, n->a[2], w64);
    ldx(x, 2, n->a[3], w64);
    eb(x, 0xC4u); eb(x, 0xE2u); eb(x, (uint8_t)(w64 ? 0xF1u : 0x71u));
    eb(x, 0xA9u); mrm(x, 3, 0, 2);
    qnan(x, w64);
    stx(x, 0, n->a[0], w64);
    x->nfma++;
}

static void ftz(lt_xmod_t *x, const lt_bin_t *n, int w64)
{
    int64_t ab = w64 ? (int64_t)0x7FFFFFFFFFFFFFFFLL : (int64_t)0x7FFFFFFFL;
    int64_t mn = w64 ? (int64_t)0x0010000000000000LL : (int64_t)0x00800000L;
    int64_t sg = w64 ? (int64_t)0x8000000000000000ULL : (int64_t)0x80000000L;

    assert(x != NULL && n != NULL);

    ldx(x, 0, n->a[1], w64);
    sse(x, 0u, 0x28u, 1, 0);
    mask(x, 2, ab);
    sse(x, 0u, 0x54u, 1, 2);
    mask(x, 2, mn);
    sse(x, (uint8_t)(w64 ? 0xF2u : 0xF3u), 0xC2u, 1, 2); eb(x, 1u);
    mask(x, 2, sg);
    sse(x, 0u, 0x54u, 2, 0);
    sse(x, 0u, 0x54u, 2, 1);
    sse(x, 0u, 0x55u, 1, 0);
    sse(x, 0u, 0x56u, 1, 2);
    stx(x, 1, n->a[0], w64);
}

static void mxset(lt_xmod_t *x, int64_t rm)
{
    static const uint32_t RC[LT_RM_COUNT] = { 0u, 1u, 2u, 3u };

    assert(rm > 0 && rm < (int64_t)LT_RM_COUNT);

    eb(x, 0x0Fu); eb(x, 0xAEu); mrm(x, 2, 3, R_BP); e32(x, x->mxo);
    eb(x, 0x8Bu); mrm(x, 2, R_AX, R_BP); e32(x, x->mxo);
    eb(x, 0x25u); e32(x, (int32_t)0xFFFF9FFFL);
    eb(x, 0x0Du); e32(x, (int32_t)(RC[rm] << 13));
    eb(x, 0x89u); mrm(x, 2, R_AX, R_BP); e32(x, x->mxo + 4);
    eb(x, 0x0Fu); eb(x, 0xAEu); mrm(x, 2, 2, R_BP); e32(x, x->mxo + 4);
    x->mxon = 1u;
}

static void mxrst(lt_xmod_t *x)
{
    assert(x != NULL);

    x->mxon = 0u;
    eb(x, 0x0Fu); eb(x, 0xAEu); mrm(x, 2, 2, R_BP); e32(x, x->mxo);
}

static void frnd(lt_xmod_t *x, const lt_bin_t *n, int w64, int k)
{
    uint8_t md = 0u;

    if (n->op == (uint8_t)LT_IR_FFLOOR) md = 1u;
    if (n->op == (uint8_t)LT_IR_FCEIL)  md = 2u;
    if (n->op == (uint8_t)LT_IR_FTRUNC) md = 3u;
    fld(x, 1, n->a[1], w64, k);
    eb(x, 0x66u); eb(x, 0x0Fu); eb(x, 0x3Au);
    eb(x, (uint8_t)(w64 ? 0x0Bu : 0x0Au)); mrm(x, 3, 0, 1);
    eb(x, md);
    qnan(x, w64);
    fst(x, 0, n->a[0], w64, k);
    x->nsse41++;
}

static void fbin(lt_xmod_t *x, const lt_bin_t *n, int w64, int k)
{
    uint8_t p  = (uint8_t)(w64 ? 0xF2u : 0xF3u);
    int     mm = (n->op == (uint8_t)LT_IR_FMIN
                  || n->op == (uint8_t)LT_IR_FMAX);

    fld(x, 0, n->a[1], w64, k);
    if (n->op == (uint8_t)LT_IR_FSQRT) { sse(x, p, 0x51u, 0, 0); }
    else {
        fld(x, 1, n->a[2], w64, k);
        if (mm) unord(x, w64, 1);
        switch (n->op) {
        case LT_IR_FADD: sse(x, p, 0x58u, 0, 1); break;
        case LT_IR_FSUB: sse(x, p, 0x5Cu, 0, 1); break;
        case LT_IR_FMUL: sse(x, p, 0x59u, 0, 1); break;
        case LT_IR_FDIV: sse(x, p, 0x5Eu, 0, 1); break;
        case LT_IR_FMIN: sse(x, p, 0x5Du, 0, 1); break;
        case LT_IR_FMAX: sse(x, p, 0x5Fu, 0, 1); break;
        default:
            nope(x, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
            return;
        }
        if (mm) { blend(x, w64); fst(x, 0, n->a[0], w64, k); return; }
    }
    qnan(x, w64);
    fst(x, 0, n->a[0], w64, k);
}

static void flt1(lt_xmod_t *x, const lt_bin_t *n)
{
    int     k   = half(n->ty);
    int     w64 = (lt_itbits(n->ty) == 64u);
    uint8_t p   = (uint8_t)(w64 ? 0xF2u : 0xF3u);

    if (n->op == (uint8_t)LT_IR_FMA) {
        if (k != 0) {
            nope(x, LT_W_DBLRND, LT_EHOLE, lt_itnm(n->ty), n->line);
            return;
        }
        fma3(x, n, w64);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FFTZ || n->op == (uint8_t)LT_IR_FNEG
        || n->op == (uint8_t)LT_IR_FABS) {
        int64_t m;

        if (k != 0) { hbit(x, n, k); return; }
        if (n->op == (uint8_t)LT_IR_FFTZ) { ftz(x, n, w64); return; }
        m = (n->op == (uint8_t)LT_IR_FNEG)
          ? (w64 ? (int64_t)0x8000000000000000ULL : (int64_t)0x80000000L)
          : (w64 ? (int64_t)0x7FFFFFFFFFFFFFFFLL : (int64_t)0x7FFFFFFFL);
        ldx(x, 0, n->a[1], w64); mask(x, 1, m);
        sse(x, 0u, (uint8_t)(n->op == (uint8_t)LT_IR_FNEG ? 0x57u : 0x54u), 0, 1);
        stx(x, 0, n->a[0], w64);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FFLOOR || n->op == (uint8_t)LT_IR_FCEIL
        || n->op == (uint8_t)LT_IR_FROUND || n->op == (uint8_t)LT_IR_FTRUNC) {
        frnd(x, n, w64, k);
        return;
    }
    if (n->op == (uint8_t)LT_IR_FRCP) {
        one(x, 0, w64); fld(x, 1, n->a[1], w64, k); sse(x, p, 0x5Eu, 0, 1);
        qnan(x, w64);
        fst(x, 0, n->a[0], w64, k);
        return;
    }
    fbin(x, n, w64, k);
}

static void flt(lt_xmod_t *x, const lt_bin_t *n)
{
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE
        || (lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) {
        flt1(x, n);
        return;
    }
    mxset(x, (int64_t)LT_CRND(n->imm));
    flt1(x, n);
    mxrst(x);
}

static void fcmp(lt_xmod_t *x, const lt_bin_t *n, int cc, int par)
{
    int w64 = (lt_itbits(n->ty) == 64u);
    int k   = half(n->ty);

    fld(x, 0, n->a[1], w64, k);
    fld(x, 1, n->a[2], w64, k);
    if (w64) eb(x, 0x66u);
    eb(x, 0x0Fu); eb(x, 0x2Eu); mrm(x, 3, 0, 1);
    eb(x, 0x0Fu); eb(x, (uint8_t)(0x90u + (unsigned)cc)); mrm(x, 3, 0, R_AX);
    if (par != 0) {
        eb(x, 0x0Fu);
        eb(x, (uint8_t)(par == 1 ? CC_NP : CC_P) + 0x90u);
        mrm(x, 3, 0, R_CX);
        eb(x, (uint8_t)(par == 1 ? 0x20u : 0x08u));
        mrm(x, 3, R_CX, R_AX);
    }
    rexw(x, R_AX, R_AX); eb(x, 0x0Fu); eb(x, 0xB6u); mrm(x, 3, R_AX, R_AX);
    stv(x, R_AX, n->a[0]);
}

/* ---- Integer operations ---- */

static void alu(lt_xmod_t *x, const lt_bin_t *n)
{
    int c = rsrc(x, n->a[2]);

    ldv(x, R_AX, n->a[1]);
    if (c < 0) { ldv(x, R_CX, n->a[2]); c = R_CX; }

    switch (n->op) {
    case LT_IR_IADD: rexw(x, c, R_AX); eb(x, 0x01u); mrm(x, 3, c, R_AX); break;
    case LT_IR_ISUB: rexw(x, c, R_AX); eb(x, 0x29u); mrm(x, 3, c, R_AX); break;
    case LT_IR_IMUL: rexw(x, R_AX, c); eb(x, 0x0Fu); eb(x, 0xAFu);
                     mrm(x, 3, R_AX, c); break;
    case LT_IR_BAND: rexw(x, c, R_AX); eb(x, 0x21u); mrm(x, 3, c, R_AX); break;
    case LT_IR_BOR:  rexw(x, c, R_AX); eb(x, 0x09u); mrm(x, 3, c, R_AX); break;
    case LT_IR_BXOR: rexw(x, c, R_AX); eb(x, 0x31u); mrm(x, 3, c, R_AX); break;
    default:
        nope(x, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static void shift(lt_xmod_t *x, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);

    ldv(x, R_AX, n->a[1]);
    ldv(x, R_CX, n->a[2]);
    if (w < 64u) {
        rexw(x, 0, R_CX); eb(x, 0x81u); mrm(x, 3, 4, R_CX);
        e32(x, (int32_t)w - 1);
        if (n->op == (uint8_t)LT_IR_BSHR) xtend(x, R_AX, w, 0);
        if (n->op == (uint8_t)LT_IR_BSAR) xtend(x, R_AX, w, 1);
    }
    rexw(x, 0, R_AX); eb(x, 0xD3u);
    if (n->op == (uint8_t)LT_IR_BSHL)      mrm(x, 3, 4, R_AX);
    else if (n->op == (uint8_t)LT_IR_BSHR) mrm(x, 3, 5, R_AX);
    else                                   mrm(x, 3, 7, R_AX);
    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static void unop(lt_xmod_t *x, const lt_bin_t *n)
{
    ldv(x, R_AX, n->a[1]);

    switch (n->op) {
    case LT_IR_INEG: rexw(x, 0, R_AX); eb(x, 0xF7u); mrm(x, 3, 3, R_AX); break;
    case LT_IR_BNOT: rexw(x, 0, R_AX); eb(x, 0xF7u); mrm(x, 3, 2, R_AX); break;
    case LT_IR_MOV: break;
    default:
        nope(x, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static void mulh(lt_xmod_t *x, const lt_bin_t *n)
{
    int w64 = (lt_itbits(n->ty) == 64u);
    int s   = (lt_itcls(n->ty) == LT_TC_SINT);

    if (lt_itbits(n->ty) < 32u) {
        lt_wput(LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line,
                lt_itbits(n->ty), 32u);
        x->nerr++;
        return;
    }

    ldv(x, R_AX, n->a[1]);
    ldv(x, R_CX, n->a[2]);
    if (w64) rexw(x, 0, R_CX);
    eb(x, 0xF7u); mrm(x, 3, s ? 5 : 4, R_CX);
    rexw(x, R_DX, R_AX); eb(x, 0x89u); mrm(x, 3, R_DX, R_AX);
    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static void divmod(lt_xmod_t *x, const lt_bin_t *n)
{
    int      w64 = (lt_itbits(n->ty) == 64u);
    int      s   = (lt_itcls(n->ty) == LT_TC_SINT);
    int      rem = (n->op == (uint8_t)LT_IR_IREM);
    uint32_t z, e, m = 0, f = 0;

    ldv(x, R_AX, n->a[1]);
    ldv(x, R_CX, n->a[2]);
    /* The tests below read all 64 bits and a narrow value leaves the top
       ones as they were. */
    narrow(x, R_AX, n->ty);
    narrow(x, R_CX, n->ty);
    rexw(x, R_CX, R_CX); eb(x, 0x85u); mrm(x, 3, R_CX, R_CX);
    z = jrel(x, CC_E);
    if (s) {
        rexw(x, 0, R_CX); eb(x, 0x83u); mrm(x, 3, 7, R_CX); eb(x, 0xFFu);
        m = jrel(x, CC_E);
    }

    if (s) { if (w64) rexw(x, 0, 0); eb(x, 0x99u); }
    else   { rexw(x, R_DX, R_DX); eb(x, 0x31u); mrm(x, 3, R_DX, R_DX); }
    if (w64) rexw(x, 0, R_CX);
    eb(x, 0xF7u); mrm(x, 3, s ? 7 : 6, R_CX);
    if (rem) { rexw(x, R_DX, R_AX); eb(x, 0x89u); mrm(x, 3, R_DX, R_AX); }
    e = jrel(x, -1);

    if (s) {
        here(x, m);
        if (rem) { rexw(x, R_AX, R_AX); eb(x, 0x31u); mrm(x, 3, R_AX, R_AX); }
        else     { rexw(x, 0, R_AX); eb(x, 0xF7u); mrm(x, 3, 3, R_AX); }
        f = jrel(x, -1);
    }
    here(x, z);
    rexw(x, R_AX, R_AX); eb(x, 0x31u); mrm(x, 3, R_AX, R_AX);
    here(x, e);
    if (s) here(x, f);
    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static void minmax(lt_xmod_t *x, const lt_bin_t *n)
{
    int s  = (lt_itcls(n->ty) == LT_TC_SINT);
    int mn = (n->op == (uint8_t)LT_IR_IMIN);
    int cc = mn ? (s ? CC_G : CC_A) : (s ? CC_L : CC_B);

    ldv(x, R_AX, n->a[1]);
    ldv(x, R_CX, n->a[2]);
    narrow(x, R_AX, n->ty);
    narrow(x, R_CX, n->ty);
    rexw(x, R_CX, R_AX); eb(x, 0x39u); mrm(x, 3, R_CX, R_AX);
    rexw(x, R_AX, R_CX); eb(x, 0x0Fu);
    eb(x, (uint8_t)(0x40u + (unsigned)cc)); mrm(x, 3, R_AX, R_CX);
    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static void pick(lt_xmod_t *x, const lt_bin_t *n)
{
    ldv(x, R_DX, n->a[3]);
    ldv(x, R_AX, n->a[1]);
    ldv(x, R_CX, n->a[2]);
    rexw(x, R_DX, R_DX); eb(x, 0x85u); mrm(x, 3, R_DX, R_DX);
    rexw(x, R_AX, R_CX); eb(x, 0x0Fu); eb(x, 0x44u); mrm(x, 3, R_AX, R_CX);
    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static void brev64(lt_xmod_t *x)
{
    static const int64_t M[3] = { 0x0F0F0F0F0F0F0F0Fll, 0x3333333333333333ll,
                                  0x5555555555555555ll };
    static const uint8_t SH[3] = { 4u, 2u, 1u };

    rexw(x, 0, R_AX); eb(x, 0x0Fu); eb(x, 0xC8u);
    for (uint32_t i = 0; i < 3u; i++) {
        movi(x, R_DX, M[i]);
        rexw(x, R_AX, R_CX); eb(x, 0x89u); mrm(x, 3, R_AX, R_CX);
        rexw(x, R_DX, R_CX); eb(x, 0x21u); mrm(x, 3, R_DX, R_CX);
        rexw(x, 0, R_CX); eb(x, 0xC1u); mrm(x, 3, 4, R_CX); eb(x, SH[i]);
        rexw(x, 0, R_AX); eb(x, 0xC1u); mrm(x, 3, 5, R_AX); eb(x, SH[i]);
        rexw(x, R_DX, R_AX); eb(x, 0x21u); mrm(x, 3, R_DX, R_AX);
        rexw(x, R_CX, R_AX); eb(x, 0x09u); mrm(x, 3, R_CX, R_AX);
    }
}

static void bits(lt_xmod_t *x, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);
    uint32_t z, e;

    if (w == 0u) w = 64u;
    ldv(x, R_AX, n->a[1]);
    xtend(x, R_AX, w, 0);

    if (n->op == (uint8_t)LT_IR_BPOPC) {
        eb(x, 0xF3u); rexw(x, R_AX, R_AX); eb(x, 0x0Fu); eb(x, 0xB8u);
        mrm(x, 3, R_AX, R_AX);
        x->npopc++;
    } else if (n->op == (uint8_t)LT_IR_BCLZ) {
        rexw(x, R_AX, R_AX); eb(x, 0x85u); mrm(x, 3, R_AX, R_AX);
        z = jrel(x, CC_E);
        rexw(x, R_CX, R_AX); eb(x, 0x0Fu); eb(x, 0xBDu); mrm(x, 3, R_CX, R_AX);
        eb(x, 0xB8u); e32(x, (int32_t)w - 1);
        eb(x, 0x29u); mrm(x, 3, R_CX, R_AX);
        e = jrel(x, -1);
        here(x, z);
        eb(x, 0xB8u); e32(x, (int32_t)w);
        here(x, e);
    } else {
        brev64(x);
        if (w < 64u) {
            rexw(x, 0, R_AX); eb(x, 0xC1u); mrm(x, 3, 5, R_AX);
            eb(x, (uint8_t)(64u - w));
        }
    }
    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static int cc_of(int64_t mode, lt_itcls_t c)
{
    int s = (c == LT_TC_SINT);
    int f = (c == LT_TC_FLOAT);

    switch (mode) {
    case LT_CM_EQ:  return CC_E;
    case LT_CM_NE:  return CC_NE;
    case LT_CM_LT:  return s ? CC_L  : CC_B;
    case LT_CM_LE:  return s ? CC_LE : CC_BE;
    case LT_CM_GT:  return s ? CC_G  : CC_A;
    case LT_CM_GE:  return s ? CC_GE : CC_AE;
    case LT_CM_EQU: return f ? CC_E  : -1;
    case LT_CM_NEU: return f ? CC_NE : -1;
    case LT_CM_LTU: return f ? CC_B  : -1;
    case LT_CM_LEU: return f ? CC_BE : -1;
    case LT_CM_GTU: return f ? CC_A  : -1;
    case LT_CM_GEU: return f ? CC_AE : -1;
    case LT_CM_NUM: return f ? CC_NP : -1;
    case LT_CM_NAN: return f ? CC_P  : -1;
    default:        return -1;
    }
}

static int par_of(int64_t mode)
{
    switch (mode) {
    case LT_CM_EQ: case LT_CM_NE: case LT_CM_LT:
    case LT_CM_LE: case LT_CM_GT: case LT_CM_GE:
        return 1;
    case LT_CM_NEU: case LT_CM_GTU: case LT_CM_GEU:
        return 2;
    default:
        return 0;
    }
}

static void cmp(lt_xmod_t *x, const lt_bin_t *n)
{
    int cc = cc_of(n->imm, lt_itcls(n->ty));

    if (cc < 0) {
        lt_wput(LT_W_NOCMP, LT_EHOLE, lt_cmnm((uint32_t)n->imm), n->line,
                (uint32_t)n->imm, n->ty);
        x->nerr++;
        return;
    }
    if (lt_itcls(n->ty) == LT_TC_FLOAT) {
        fcmp(x, n, cc, par_of(n->imm));
        return;
    }

    ldv(x, R_AX, n->a[1]);
    ldv(x, R_CX, n->a[2]);
    narrow(x, R_AX, n->ty);
    narrow(x, R_CX, n->ty);
    rexw(x, R_CX, R_AX); eb(x, 0x39u); mrm(x, 3, R_CX, R_AX);
    eb(x, 0x0Fu); eb(x, (uint8_t)(0x90u + (unsigned)cc)); mrm(x, 3, 0, R_AX);
    rexw(x, R_AX, R_AX); eb(x, 0x0Fu); eb(x, 0xB6u); mrm(x, 3, R_AX, R_AX);
    stv(x, R_AX, n->a[0]);
}

/* ---- Memory operations ---- */

static void addr(lt_xmod_t *x, int32_t base, int32_t off)
{
    ldv(x, R_CX, base);
    ldv(x, R_DX, off);
    rexw(x, R_DX, R_CX); eb(x, 0x01u); mrm(x, 3, R_DX, R_CX);
}

static void smaddr(lt_xmod_t *x, int r)
{
    assert(x != NULL);
    assert(r == R_AX || r == R_DX);

    ldm(x, r, R_BP, (x->vmaj != 0u) ? x->ntro : x->ntdo);
    rexw(x, r, r); eb(x, 0x69u); mrm(x, 3, r, r);
    e32(x, (int32_t)x->stride);
    rexw(x, r, R_BX); eb(x, 0x03u); mrm(x, 2, r, R_BX);
    e32(x, (int32_t)offsetof(lt_lnch_t, slab));
}

static void smbase(lt_xmod_t *x)
{
    smaddr(x, R_DX);
    rexw(x, R_DX, R_CX); eb(x, 0x01u); mrm(x, 3, R_DX, R_CX);
}

static void lmaddr(lt_xmod_t *x, int r)
{
    assert(x != NULL);
    assert(r != R_14);

    if (x->vmaj != 0u) { ldm(x, r, R_BP, x->lmbo); return; }
    rexw(x, r, R_14); eb(x, 0x8Du); mrm(x, 2, r, R_14); e32(x, x->lmo);
}

static void lmbase(lt_xmod_t *x)
{
    lmaddr(x, R_DX);
    rexw(x, R_DX, R_CX); eb(x, 0x01u); mrm(x, 3, R_DX, R_CX);
}

static void mem(lt_xmod_t *x, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);
    uint32_t g;

    if (n->op == (uint8_t)LT_IR_LOAD || n->op == (uint8_t)LT_IR_SLOAD
        || n->op == (uint8_t)LT_IR_LLOAD || n->op == (uint8_t)LT_IR_GLOAD) {
        addr(x, n->a[1], n->a[2]);
        if (n->op == (uint8_t)LT_IR_SLOAD) smbase(x);
        if (n->op == (uint8_t)LT_IR_LLOAD) lmbase(x);
        g = guard(x);
        if (n->op == (uint8_t)LT_IR_LOAD) fence(x, (w + 7u) / 8u);
        if      (w <= 8u)  { eb(x, 0x0Fu); eb(x, 0xB6u); mrm(x, 0, R_AX, R_CX); }
        else if (w <= 16u) { eb(x, 0x0Fu); eb(x, 0xB7u); mrm(x, 0, R_AX, R_CX); }
        else if (w <= 32u) { eb(x, 0x8Bu); mrm(x, 0, R_AX, R_CX); }
        else { rexw(x, R_AX, R_CX); eb(x, 0x8Bu); mrm(x, 0, R_AX, R_CX); }
        unguard(x, g);
        narrow(x, R_AX, n->ty);
        stv(x, R_AX, n->a[0]);
        return;
    }

    addr(x, n->a[0], n->a[1]);
    if (n->op == (uint8_t)LT_IR_SSTORE) smbase(x);
    if (n->op == (uint8_t)LT_IR_LSTORE) lmbase(x);
    ldv(x, R_AX, n->a[2]);
    g = guard(x);
    if (n->op == (uint8_t)LT_IR_STORE) fence(x, (w + 7u) / 8u);
    if      (w <= 8u)  { eb(x, 0x88u); mrm(x, 0, R_AX, R_CX); }
    else if (w <= 16u) { eb(x, 0x66u); eb(x, 0x89u); mrm(x, 0, R_AX, R_CX); }
    else if (w <= 32u) { eb(x, 0x89u); mrm(x, 0, R_AX, R_CX); }
    else { rexw(x, R_AX, R_CX); eb(x, 0x89u); mrm(x, 0, R_AX, R_CX); }
    unguard(x, g);
}

static void rmw(lt_xmod_t *x, const lt_bin_t *n, int w64)
{
    int32_t sl = x->slot[n->a[3]];

    switch (n->op) {
    case LT_IR_ATOMAND: rexn(x, w64, R_DX, R_14); eb(x, 0x23u); break;
    case LT_IR_ATOMOR:  rexn(x, w64, R_DX, R_14); eb(x, 0x0Bu); break;
    case LT_IR_ATOMXOR: rexn(x, w64, R_DX, R_14); eb(x, 0x33u); break;
    case LT_IR_ATOMMIN: case LT_IR_ATOMMAX: {
        int s  = (lt_itcls(n->ty) == LT_TC_SINT);
        int mn = (n->op == (uint8_t)LT_IR_ATOMMIN);
        int cc = mn ? (s ? CC_G : CC_A) : (s ? CC_L : CC_B);

        rexn(x, w64, R_DX, R_14); eb(x, 0x3Bu);
        mrm(x, 2, R_DX, R_14); e32(x, sl);
        rexn(x, w64, R_DX, R_14); eb(x, 0x0Fu);
        eb(x, (uint8_t)(0x40u + (unsigned)cc));
        break;
    }
    default:
        nope(x, LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line);
        return;
    }
    mrm(x, 2, R_DX, R_14); e32(x, sl);
}

static void atom(lt_xmod_t *x, const lt_bin_t *n)
{
    uint32_t w   = lt_itbits(n->ty);
    int      w64 = (w == 64u);
    uint32_t top, g;

    rflsh(x);
    if (lt_itcls(n->ty) == LT_TC_FLOAT || w < 32u) {
        nope(x, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    if (n->a[3] < 0 || (uint32_t)n->a[3] >= LT_MAX_BVAL) {
        nope(x, LT_W_NOSLOT, LT_EHOLE, "src", n->line);
        return;
    }

    addr(x, n->a[1], n->a[2]);
    g = guard(x);
    fence(x, w / 8u);

    if (n->op == (uint8_t)LT_IR_ATOMADD) {
        ldv(x, R_AX, n->a[3]);
        eb(x, 0xF0u);
        if (w64) rexw(x, R_AX, R_CX);
        eb(x, 0x0Fu); eb(x, 0xC1u); mrm(x, 0, R_AX, R_CX);
    } else if (n->op == (uint8_t)LT_IR_ATOMXCH) {
        ldv(x, R_AX, n->a[3]);
        if (w64) rexw(x, R_AX, R_CX);
        eb(x, 0x87u); mrm(x, 0, R_AX, R_CX);
    } else if (n->op == (uint8_t)LT_IR_ATOMCAS) {
        ldv(x, R_AX, n->a[3]);
        ldv(x, R_DX, n->a[4]);
        eb(x, 0xF0u);
        if (w64) rexw(x, R_DX, R_CX);
        eb(x, 0x0Fu); eb(x, 0xB1u); mrm(x, 0, R_DX, R_CX);
    } else {
        if (w64) rexw(x, R_AX, R_CX);
        eb(x, 0x8Bu); mrm(x, 0, R_AX, R_CX);
        top = x->clen;
        rexw(x, R_AX, R_DX); eb(x, 0x89u); mrm(x, 3, R_AX, R_DX);
        rmw(x, n, w64);
        eb(x, 0xF0u);
        if (w64) rexw(x, R_DX, R_CX);
        eb(x, 0x0Fu); eb(x, 0xB1u); mrm(x, 0, R_DX, R_CX);
        eb(x, 0x0Fu); eb(x, (uint8_t)(0x80u + (unsigned)CC_NE));
        e32(x, (int32_t)top - (int32_t)(x->clen + 4u));
    }
    narrow(x, R_AX, n->ty);
    stvm(x, R_AX, n->a[0]);
    unguard(x, g);
}

/* ---- Conversion ---- */

static void bias(lt_xmod_t *x)
{
    sse(x, 0u, 0x28u, 4, 0);
    sse(x, 0xF2u, 0x5Cu, 4, 3);
    eb(x, 0xF2u); rexw(x, R_CX, 4); eb(x, 0x0Fu); eb(x, 0x2Cu);
    mrm(x, 3, R_CX, 4);
    movi(x, R_DX, (int64_t)0x8000000000000000ULL);
    rexw(x, R_DX, R_CX); eb(x, 0x31u); mrm(x, 3, R_DX, R_CX);
    eb(x, 0x66u); eb(x, 0x0Fu); eb(x, 0x2Fu); mrm(x, 3, 0, 3);
    rexw(x, R_AX, R_CX); eb(x, 0x0Fu); eb(x, (uint8_t)(0x40u + CC_AE));
    mrm(x, 3, R_AX, R_CX);
}

static void f2i(lt_xmod_t *x, const lt_bin_t *n, int sw, int k)
{
    union { double d; uint64_t u; } lb, hb;
    uint32_t w  = lt_itbits(n->ty);
    uint64_t sb = 1ull << (w - 1u);
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    int64_t  lo = sg ? (int64_t)~(sb - 1ull) : 0;
    int64_t  hi = sg ? (int64_t)(sb - 1ull)
                     : ((w >= 64u) ? (int64_t)~0ull
                                   : (int64_t)((1ull << w) - 1ull));

    lb.d = (double)lo;
    hb.d = ldexp(1.0, sg ? (int)w - 1 : (int)w);

    fld(x, 0, n->a[1], sw, k);
    if (!sw) sse(x, 0xF3u, 0x5Au, 0, 0);
    mask(x, 1, (int64_t)lb.u);
    mask(x, 2, (int64_t)hb.u);
    if (!sg && w >= 64u) {
        union { double d; uint64_t u; } bb;

        bb.d = ldexp(1.0, 63);
        mask(x, 3, (int64_t)bb.u);
    }
    eb(x, 0xF2u); rexw(x, R_AX, 0); eb(x, 0x0Fu); eb(x, 0x2Cu);
    mrm(x, 3, R_AX, 0);
    if (!sg && w >= 64u) bias(x);

    movi(x, R_DX, lo);
    eb(x, 0x66u); eb(x, 0x0Fu); eb(x, 0x2Fu); mrm(x, 3, 0, 1);
    rexw(x, R_AX, R_DX); eb(x, 0x0Fu); eb(x, (uint8_t)(0x40u + CC_B));
    mrm(x, 3, R_AX, R_DX);

    movi(x, R_DX, hi);
    eb(x, 0x66u); eb(x, 0x0Fu); eb(x, 0x2Fu); mrm(x, 3, 0, 2);
    rexw(x, R_AX, R_DX); eb(x, 0x0Fu); eb(x, (uint8_t)(0x40u + CC_AE));
    mrm(x, 3, R_AX, R_DX);

    rexw(x, R_DX, R_DX); eb(x, 0x31u); mrm(x, 3, R_DX, R_DX);
    eb(x, 0x66u); eb(x, 0x0Fu); eb(x, 0x2Eu); mrm(x, 3, 0, 0);
    rexw(x, R_AX, R_DX); eb(x, 0x0Fu); eb(x, (uint8_t)(0x40u + CC_P));
    mrm(x, 3, R_AX, R_DX);

    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static void u64f(lt_xmod_t *x, int dw)
{
    uint8_t  pfx = (uint8_t)(dw ? 0xF2u : 0xF3u);
    uint32_t j, k;

    assert(x != NULL);
    assert(R_AX != R_DX);

    rexw(x, R_AX, R_AX); eb(x, 0x85u); mrm(x, 3, R_AX, R_AX);
    eb(x, 0x78u); j = x->clen; eb(x, 0u);
    eb(x, pfx); rexw(x, 0, R_AX); eb(x, 0x0Fu); eb(x, 0x2Au); mrm(x, 3, 0, R_AX);
    eb(x, 0xEBu); k = x->clen; eb(x, 0u);
    if (j < x->clen) x->code[j] = (uint8_t)(x->clen - (j + 1u));

    rexw(x, R_AX, R_DX); eb(x, 0x89u); mrm(x, 3, R_AX, R_DX);
    rexw(x, 0, R_DX); eb(x, 0xD1u); mrm(x, 3, 5, R_DX);
    eb(x, 0x83u); mrm(x, 3, 4, R_AX); eb(x, 1u);
    rexw(x, R_AX, R_DX); eb(x, 0x09u); mrm(x, 3, R_AX, R_DX);
    eb(x, pfx); rexw(x, 0, R_DX); eb(x, 0x0Fu); eb(x, 0x2Au); mrm(x, 3, 0, R_DX);
    sse(x, pfx, 0x58u, 0, 0);
    if (k < x->clen) x->code[k] = (uint8_t)(x->clen - (k + 1u));
}

static void cvt1(lt_xmod_t *x, const lt_bin_t *n)
{
    uint32_t st = LT_CSTY(n->imm);
    int      sf = (lt_itcls(st) == LT_TC_FLOAT);
    int      df = (lt_itcls(n->ty) == LT_TC_FLOAT);
    int      sk = half(st), dk = half(n->ty);
    int      sw = (lt_itbits(st) == 64u);
    int      dw = (lt_itbits(n->ty) == 64u);

    if (!sf && !df) {
        ldv(x, R_AX, n->a[1]);
        if (st != n->ty) narrow(x, R_AX, st);
        narrow(x, R_AX, n->ty);
        stv(x, R_AX, n->a[0]);
        return;
    }
    if (dk != 0 && ((sf && sw)
                    || (!sf && dk == 2 && lt_itbits(st) > 16u))) {
        nope(x, LT_W_DBLRND, LT_EHOLE, lt_itnm(st), n->line);
        return;
    }
    if (sf && df) {
        if (sk != 0 || dk != 0) {
            fld(x, 0, n->a[1], sw, sk);
            if (dw) sse(x, 0xF3u, 0x5Au, 0, 0);
            qnan(x, dw);
            fst(x, 0, n->a[0], dw, dk);
            return;
        }
        ldx(x, 0, n->a[1], sw);
        if (sw != dw) {
            sse(x, (uint8_t)(sw ? 0xF2u : 0xF3u), 0x5Au, 0, 0);
            qnan(x, dw);
        }
        stx(x, 0, n->a[0], dw);
        return;
    }
    if (df) {
        ldv(x, R_AX, n->a[1]);
        narrow(x, R_AX, st);
        if (sw && lt_itcls(st) != LT_TC_SINT) {
            u64f(x, dw);
        } else {
            eb(x, (uint8_t)(dw ? 0xF2u : 0xF3u));
            rexw(x, 0, R_AX); eb(x, 0x0Fu); eb(x, 0x2Au); mrm(x, 3, 0, R_AX);
        }
        fst(x, 0, n->a[0], dw, dk);
        return;
    }
    if (lt_itbits(n->ty) == 0u) {
        nope(x, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    f2i(x, n, sw, sk);
}

static void cvt(lt_xmod_t *x, const lt_bin_t *n)
{
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) { cvt1(x, n); return; }
    mxset(x, (int64_t)LT_CRND(n->imm));
    cvt1(x, n);
    mxrst(x);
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

static uint32_t wid(lt_xmod_t *x, const lt_bin_t *n)
{
    uint32_t w = x->wave;

    assert(x != NULL && n != NULL);

    if (w == 0u) {
        nope(x, LT_W_NOWIDTH, LT_EHOLE, lt_irnm(n->op), n->line);
        return 0u;
    }
    if (w > 64u || (w & (w - 1u)) != 0u) {
        nope(x, LT_W_BADWIDTH, LT_EHOLE, lt_irnm(n->op), n->line);
        return 0u;
    }
    return w;
}

static void sreg(lt_xmod_t *x, const lt_blk_t *b, const lt_bin_t *n)
{
    if (n->imm == (int64_t)LT_SR_ACC) {
        ldm(x, R_AX, R_BX, (int32_t)offsetof(lt_lnch_t, acc));
    } else if (n->imm == (int64_t)LT_SR_GMEM) {
        ldm(x, R_AX, R_BX, (int32_t)offsetof(lt_lnch_t, gmem));
    } else if (n->imm == (int64_t)LT_SR_LMEM) {
        lmaddr(x, R_AX);
    } else if (n->imm == (int64_t)LT_SR_SMEM) {
        smaddr(x, R_AX);
    } else if (n->imm == (int64_t)LT_SR_STACK) {
        movi(x, R_AX, (int64_t)b->lmem);
    } else if (n->imm == (int64_t)LT_SR_LANE) {
        uint32_t w = wid(x, n);

        if (w == 0u) return;
        ldm(x, R_AX, R_BP, (x->wide != 0u) ? x->curid : x->tido);
        if (w < 64u) { eb(x, 0x25u); e32(x, (int32_t)(w - 1u)); }
    } else if (x->wide != 0u && n->imm == (int64_t)LT_SR_LID_X) {
        ldm(x, R_AX, R_BP, x->curid);
    } else if (x->wide != 0u
               && (n->imm == (int64_t)LT_SR_LID_Y
                   || n->imm == (int64_t)LT_SR_LID_Z)) {
        movi(x, R_AX, 0);
    } else {
        int32_t o = sroff(n->imm);

        if (o < 0) {
            lt_wput(LT_W_NOOP, LT_EHOLE, "sreg", n->line,
                    (uint32_t)n->imm, 0u);
            x->nerr++;
            return;
        }
        eb(x, 0x8Bu); mrm(x, 2, R_AX, R_BX); e32(x, o);
    }
    stv(x, R_AX, n->a[0]);
}

static int64_t kidx(const lt_blk_t *b, int32_t v)
{
    for (uint32_t i = 0; i < b->nins; i++)
        if (b->ins[i].op == (uint8_t)LT_IR_CONST && b->ins[i].a[0] == v)
            return b->ins[i].imm;
    return -1;
}

static void karg(lt_xmod_t *x, const lt_blk_t *b, const lt_bin_t *n)
{
    int64_t i = kidx(b, n->a[1]);

    if (i < 0 || i >= (int64_t)LT_MAX_KARG) {
        nope(x, LT_W_NOSLOT, LT_EHOLE, "arg", n->line);
        return;
    }

    ldm(x, R_AX, R_BX,
        (int32_t)(offsetof(lt_lnch_t, arg) + (size_t)i * 8u));
    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static void execi(lt_xmod_t *x)
{
    if (x->nexec == 0u) return;
    rexw(x, 0, R_14); eb(x, 0xC7u); mrm(x, 2, 0, R_14);
    e32(x, x->execo); e32(x, 1);
}

static void emask(lt_xmod_t *x, const lt_bin_t *n)
{
    int32_t o;

    if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
        if (x->edep >= LT_MAX_XDEP) {
            nope(x, LT_W_BADEXEC, LT_EBAD, "push", n->line);
            return;
        }
        o = x->execo + xslt(x, 1u + x->edep);
        ldm(x, R_AX, R_14, x->execo);
        stm(x, R_AX, R_14, o);
        x->edep++;
        return;
    }
    if (n->op == (uint8_t)LT_IR_POPEXEC) {
        if (x->edep == 0u) {
            nope(x, LT_W_BADEXEC, LT_EBAD, "pop", n->line);
            return;
        }
        x->edep--;
        o = x->execo + xslt(x, 1u + x->edep);
        ldm(x, R_AX, R_14, o);
        stm(x, R_AX, R_14, x->execo);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ELSEEXEC) {
        if (x->edep == 0u) {
            nope(x, LT_W_BADEXEC, LT_EBAD, "else", n->line);
            return;
        }
        o = x->execo + xslt(x, x->edep);
        ldm(x, R_AX, R_14, x->execo);
        rexw(x, 0, R_AX); eb(x, 0xF7u); mrm(x, 3, 2, R_AX);
        ldm(x, R_CX, R_14, o);
        rexw(x, R_CX, R_AX); eb(x, 0x21u); mrm(x, 3, R_CX, R_AX);
        stm(x, R_AX, R_14, x->execo);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ALLEXEC) {
        execi(x);
        return;
    }
    ldv(x, R_AX, n->a[0]);
    rexw(x, R_AX, R_AX); eb(x, 0x85u); mrm(x, 3, R_AX, R_AX);
    eb(x, 0x0Fu); eb(x, (uint8_t)(0x90u + (unsigned)CC_NE)); mrm(x, 3, 0, R_AX);
    rexw(x, R_AX, R_AX); eb(x, 0x0Fu); eb(x, 0xB6u); mrm(x, 3, R_AX, R_AX);
    rexw(x, R_AX, R_14); eb(x, 0x21u); mrm(x, 2, R_AX, R_14);
    e32(x, x->execo);
}

/* ---- Frame ---- */

static int room(const lt_xmod_t *x)
{
    assert(x != NULL);
    assert(X_ROOM < LT_MAX_CODE);

    if (x->clen + X_ROOM <= LT_MAX_CODE) return 1;
    (void)LT_WHY(LT_W_CODEFULL, LT_EFULL, NULL, 0u, x->clen, LT_MAX_CODE);
    return 0;
}

static int sized(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(LT_MAX_BLBL > 0u);

    if (b->nval > LT_MAX_BVAL) {
        (void)LT_WHY(LT_W_VALFULL, LT_EFULL, NULL, 0u, b->nval, LT_MAX_BVAL);
        return 0;
    }
    if (b->nlbl > LT_MAX_BLBL) {
        (void)LT_WHY(LT_W_LBLFULL, LT_EFULL, NULL, 0u, b->nlbl, LT_MAX_BLBL);
        return 0;
    }
    return 1;
}

static int islane(uint32_t op)
{
    return op < lt_ir_opn && lt_ir_ops[op].cls == LT_IC_LANE;
}

static void stack(lt_xmod_t *x, const lt_blk_t *b)
{
    int32_t  o = -16;
    uint32_t hi = 0;

    assert(x != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    o -= 8; x->mxo = o;
    o -= 8; x->tido = o;
    o -= 8; x->ntdo = o;
    o -= 8; x->liveo = o;
    if (x->vmaj != 0u) { o -= 8; x->ntro = o; o -= 8; x->lmbo = o; }
    if (x->wide != 0u) { o -= 8; x->wendo = o; o -= 8; x->curid = o; }
    if (x->rdv != 0u)
        { o -= 8; x->survo = o; o -= 8; x->mino = o; o -= 8; x->rnco = o; }

    for (uint32_t i = 0; i < b->nins; i++) {
        int64_t k;

        if (b->ins[i].op != (uint8_t)LT_IR_ARG) continue;
        k = kidx(b, b->ins[i].a[1]);
        if (k >= 0 && k + 1 > (int64_t)hi) hi = (uint32_t)k + 1u;
    }
    x->narg  = hi;
    x->frame = (-o + 15) & ~15;
}

static uint32_t vmajok(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->wave <= 64u);

    if ((lt_copt() & LT_OF_VALMAJ) == 0u) return 0u;
    if (b->wave < 2u || b->wave > 64u)    return 0u;
    return ((b->wave & (b->wave - 1u)) == 0u) ? 1u : 0u;
}

static void frame(lt_xmod_t *x, const lt_blk_t *b)
{
    uint32_t s  = 0;
    uint32_t w, lm, pr, lk;

    assert(x != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    x->vmaj = vmajok(b);
    w  = (x->vmaj != 0u) ? b->wave : 1u;
    x->wlan = w;
    x->pitc = (x->vmaj != 0u) ? X_SLOT * w + X_PAD : X_SLOT;
    pr = x->pitc / w;
    lm = (b->lmem + 15u) & ~15u;
    lk = (x->vmaj != 0u) ? 0u : lm / X_SLOT;
    x->lmsz = lm;
    x->lmbo = 0;
    x->ntro = 0;

    for (uint32_t i = 0; i < b->nval; i++)
        { x->slot[i] = (int32_t)(s * x->pitc); s++; }
    x->nval = b->nval;
    if (x->vmaj == 0u) { x->lmo = (int32_t)(s * X_SLOT); s += lk; }
    x->slabsz = s * X_SLOT;

    x->nbar  = 0u;
    x->nbr   = 0u;
    x->nexec = 0u;
    x->nlan  = 0u;
    x->nbcu  = 0u;
    x->wave  = b->wave;
    for (uint32_t i = 0; i < b->nins; i++) {
        if (b->ins[i].op == (uint8_t)LT_IR_BAR) { x->nbar++; x->nbr++; }
        if (b->ins[i].op == (uint8_t)LT_IR_SSTORE
            || b->ins[i].op == (uint8_t)LT_IR_SLOAD) x->nbar++;
        if (lt_ir_ops[b->ins[i].op].cls == LT_IC_EXEC) x->nexec++;
        if (islane(b->ins[i].op)) { x->nbar += 2u; x->nlan++; }
        if (x->gath != 0u && b->ins[i].op == (uint8_t)LT_IR_BRCU)
            { x->nbar += 2u; x->nlan++; x->nbcu++; }
    }

    x->reso   = (int32_t)(s * x->pitc);
    if (x->nbar != 0u) s++;
    x->execo  = (int32_t)(s * x->pitc);
    if (x->nexec != 0u) s += 1u + LT_MAX_XDEP;
    x->xexo   = (int32_t)(s * x->pitc);
    if (x->nlan != 0u && x->nexec != 0u) s++;
    x->xsno   = (int32_t)(s * x->pitc);
    if (x->nlan != 0u) s++;
    x->rndo   = (int32_t)(s * x->pitc);
    if (x->rdv != 0u) s++;
    x->bcuo   = (int32_t)(s * x->pitc);
    if (x->nbcu != 0u) s++;
    if (x->vmaj != 0u) x->lmo = (int32_t)(s * x->pitc);
    x->stride = (s * pr + lm - lk * X_SLOT + 15u) & ~15u;
    x->lstp   = (x->vmaj != 0u) ? X_SLOT : x->stride;
    x->smem   = b->smem;
    x->gmem   = b->gmem;

    stack(x, b);
}

/* ---- Prologue and epilogue ---- */

static void fset(lt_xmod_t *x, int32_t off, int32_t v)
{
    rexw(x, 0, R_BP); eb(x, 0xC7u); mrm(x, 2, 0, R_BP); e32(x, off); e32(x, v);
}

static void nlane(lt_xmod_t *x)
{
    assert(x != NULL);
    assert(x->clen < LT_MAX_CODE);

    eb(x, 0x8Bu); mrm(x, 2, R_AX, R_BX); e32(x, lszo(0u));
    for (uint32_t k = 1u; k < 3u; k++) {
        eb(x, 0x0Fu); eb(x, 0xAFu); mrm(x, 2, R_AX, R_BX); e32(x, lszo(k));
    }
}

static void head(lt_xmod_t *x)
{
    assert(x->frame > 0 && x->frame < LT_PAGE);

    x->kbar = 0u;
    x->kbr  = 0u;
    eb(x, 0x55u);
    rexw(x, R_SP, R_BP); eb(x, 0x89u); mrm(x, 3, R_SP, R_BP);
    eb(x, 0x53u);
    eb(x, 0x41u); eb(x, 0x56u);
    rexw(x, 0, R_SP); eb(x, 0x81u); mrm(x, 3, 5, R_SP); e32(x, x->frame);
#ifdef _WIN32
    rexw(x, R_CX, R_BX); eb(x, 0x89u); mrm(x, 3, R_CX, R_BX);
#else
    rexw(x, R_DI, R_BX); eb(x, 0x89u); mrm(x, 3, R_DI, R_BX);
#endif
    nlane(x);
    stm(x, R_AX, R_BP, x->ntdo);
    stm(x, R_AX, R_BP, x->liveo);
    if (x->rdv != 0u) fset(x, x->rnco, 0);
    if (x->vmaj == 0u) return;
    rexw(x, 0, R_AX); eb(x, 0x81u); mrm(x, 3, 0, R_AX);
    e32(x, (int32_t)x->wlan - 1);
    rexw(x, 0, R_AX); eb(x, 0x81u); mrm(x, 3, 4, R_AX);
    e32(x, -(int32_t)x->wlan);
    stm(x, R_AX, R_BP, x->ntro);
}

static void resst(lt_xmod_t *x, int32_t v)
{
    rexw(x, 0, R_14); eb(x, 0xC7u); mrm(x, 2, 0, R_14);
    e32(x, x->reso); e32(x, v);
}

static void tile(lt_xmod_t *x)
{
    assert(x != NULL);
    assert(x->wlan > 1u);

    rexw(x, R_AX, R_CX); eb(x, 0x89u); mrm(x, 3, R_AX, R_CX);
    rexw(x, 0, R_CX); eb(x, 0x81u); mrm(x, 3, 4, R_CX);
    e32(x, (int32_t)x->wlan - 1);
    rexw(x, 0, R_AX); eb(x, 0x81u); mrm(x, 3, 4, R_AX);
    e32(x, -(int32_t)x->wlan);
}

static void seat(lt_xmod_t *x)
{
    assert(x != NULL);
    assert(x->wlan > 1u);

    if (x->lmsz != 0u) {
        rexw(x, R_CX, R_DX); eb(x, 0x89u); mrm(x, 3, R_CX, R_DX);
        rexw(x, R_DX, R_DX); eb(x, 0x69u); mrm(x, 3, R_DX, R_DX);
        e32(x, (int32_t)x->lmsz);
        rexw(x, R_14, R_DX); eb(x, 0x01u); mrm(x, 3, R_14, R_DX);
        rexw(x, 0, R_DX); eb(x, 0x81u); mrm(x, 3, 0, R_DX); e32(x, x->lmo);
        stm(x, R_DX, R_BP, x->lmbo);
    }
    rexw(x, 0, R_CX); eb(x, 0xC1u); mrm(x, 3, 4, R_CX); eb(x, 3u);
    rexw(x, R_CX, R_14); eb(x, 0x01u); mrm(x, 3, R_CX, R_14);
}

static void catchup(lt_xmod_t *x)
{
    uint32_t ex;

    assert(x != NULL);
    assert(x->rdv != 0u);

    ldm(x, R_CX, R_BP, x->survo);
    rexw(x, R_CX, R_CX); eb(x, 0x85u); mrm(x, 3, R_CX, R_CX);
    ex = jrel(x, CC_E);
    rexw(x, 0, R_AX); eb(x, 0x83u); mrm(x, 3, 7, R_AX); eb(x, 0xFFu);
    jcc(x, CC_E, X_TAIL);
    rexw(x, R_AX, R_BP); eb(x, 0x3Bu); mrm(x, 2, R_AX, R_BP); e32(x, x->mino);
    jcc(x, CC_GE, X_TAIL);
    stm(x, R_AX, R_BP, x->mino);
    jmp(x, X_TAIL);
    here(x, ex);
    rexw(x, R_AX, R_BP); eb(x, 0x3Bu); mrm(x, 2, R_AX, R_BP); e32(x, x->mino);
    jcc(x, CC_NE, X_TAIL);
}

static uint32_t laneh(lt_xmod_t *x, uint32_t *jge)
{
    uint32_t bh;

    ldm(x, R_AX, R_BP, x->tido);
    rexw(x, R_AX, R_BP); eb(x, 0x3Bu); mrm(x, 2, R_AX, R_BP); e32(x, x->ntdo);
    *jge = jrel(x, CC_GE);

    ldm(x, R_14, R_BX, (int32_t)offsetof(lt_lnch_t, slab));
    if (x->vmaj != 0u) tile(x);
    rexw(x, R_AX, R_AX); eb(x, 0x69u); mrm(x, 3, R_AX, R_AX);
    e32(x, (int32_t)x->stride);
    rexw(x, R_AX, R_14); eb(x, 0x01u); mrm(x, 3, R_AX, R_14);
    if (x->vmaj != 0u) seat(x);

    if (x->nbar == 0u) return 0u;

    ldm(x, R_AX, R_14, x->reso);
    if (x->rdv != 0u) catchup(x);
    rexw(x, R_AX, R_AX); eb(x, 0x85u); mrm(x, 3, R_AX, R_AX);
    bh = jrel(x, CC_E);
    rexw(x, 0, R_AX); eb(x, 0x83u); mrm(x, 3, 7, R_AX); eb(x, 0xFFu);
    jcc(x, CC_E, X_TAIL);
    rexw(x, 0, R_AX); eb(x, 0x3Du); e32(x, (int32_t)x->nbar);   /* per llvm-mc cmpq-imm32-rax */
    jcc(x, CC_A, X_TAIL);
    rexw(x, R_DX, 0); eb(x, 0x8Du); eb(x, 0x15u);               /* per llvm-mc leaq-rip-rdx */
    x->btab = x->clen;
    e32(x, 0);
    rexw(x, R_AX, 0); eb(x, 0x63u); eb(x, 0x04u); eb(x, 0x82u); /* per llvm-mc movslq-rdx-rax-4 */
    rexw(x, R_DX, R_AX); eb(x, 0x01u); mrm(x, 3, R_DX, R_AX);   /* per llvm-mc addq-rdx-rax */
    eb(x, 0xFFu); mrm(x, 3, 4, R_AX);                           /* per llvm-mc jmpq-rax */
    return bh;
}

static void btab(lt_xmod_t *x)
{
    uint32_t base;

    assert(x != NULL);
    assert(x->kbar <= LT_MAX_XBAR);

    if (x->nbar == 0u) return;
    base = x->clen;
    put32(x, x->btab, (int32_t)base - (int32_t)(x->btab + 4u));
    e32(x, 0);
    for (uint32_t k = 1; k <= x->nbar; k++)
        e32(x, (int32_t)x->bat[k] - (int32_t)base);
}

static void tail(lt_xmod_t *x)
{
    rexw(x, R_SP, R_BP); eb(x, 0x8Du); mrm(x, 1, R_SP, R_BP); eb(x, 0xF0u);
    eb(x, 0x41u); eb(x, 0x5Eu);
    eb(x, 0x5Bu);
    eb(x, 0x5Du);
    eb(x, 0xC3u);
}

/* ---- Body ---- */

static void mfen(lt_xmod_t *x, const lt_bin_t *n)
{
    assert(x != NULL && n != NULL);
    assert(LT_MORD(n->imm) < (uint32_t)LT_MO_COUNT);

    if (LT_MORD(n->imm) != (uint32_t)LT_MO_SC) return;
    eb(x, 0x0Fu);
    eb(x, 0xAEu);
    eb(x, 0xF0u);                                    /* per llvm-mc mfence */
}

static void halt(lt_xmod_t *x, uint32_t k)
{
    assert(x != NULL);
    assert(k > 0u);

    rflsh(x);
    if (k > x->nbar || k > LT_MAX_XBAR) {
        lt_wput(LT_W_TOOBAR, LT_EFULL, NULL, 0u, k, x->nbar);
        x->nerr++;
        return;
    }
    resst(x, (int32_t)k);
    if (x->rdv != 0u) {
        ldm(x, R_AX, R_BP, x->rnco);
        stm(x, R_AX, R_14, x->rndo);
    }
    jmp(x, X_TAIL);
    x->bat[k] = x->clen;
}

static void sync(lt_xmod_t *x)
{
    assert(x != NULL);
    assert(x->kbar <= LT_MAX_XBAR);

    halt(x, ++x->kbar);
}

/* The lowest number goes first, so the barriers are numbered above every
   other stop and wait for all of them. */
static void barr(lt_xmod_t *x)
{
    assert(x != NULL);
    assert(x->nbr <= x->nbar);

    x->kbr++;
    halt(x, x->nbar - x->nbr + x->kbr);
}

static void done(lt_xmod_t *x)
{
    assert(x != NULL);
    assert(x->nval <= LT_MAX_BVAL);

    rflsh(x);
    if (x->nbar != 0u) {
        resst(x, -1);
        rexw(x, 0, R_BP); eb(x, 0xFFu); mrm(x, 2, 1, R_BP);
        e32(x, x->liveo);
    }
    jmp(x, X_TAIL);
}

static void trap(lt_xmod_t *x, const lt_bin_t *n)
{
    assert(x != NULL && n != NULL);
    assert(n->na == 0u);

    rflsh(x);
    movi(x, R_AX, (int64_t)n->line);
    stm(x, R_AX, R_BX, (int32_t)offsetof(lt_lnch_t, trap));
    jmp(x, X_STOP);
}

static int32_t slotof(const lt_xmod_t *x, int32_t v)
{
    assert(x != NULL);
    assert(x->nval <= LT_MAX_BVAL);

    return (v >= 0 && (uint32_t)v < x->nval) ? x->slot[v] : 0;
}

static void lset(lt_xmod_t *x, size_t off, int64_t v)
{
    assert(x != NULL);
    assert(off < sizeof(lt_lnch_t));

    movi(x, R_AX, v);
    stm(x, R_AX, R_BX, (int32_t)off);
}

static void mlane(lt_xmod_t *x, const lt_bin_t *n)
{
    assert(x != NULL && n != NULL);
    assert(n->na == 4u);

    lset(x, offsetof(lt_lnch_t, xa), slotof(x, n->a[1]));
    lset(x, offsetof(lt_lnch_t, xb), slotof(x, n->a[2]));
    lset(x, offsetof(lt_lnch_t, xc), slotof(x, n->a[3]));
    lset(x, offsetof(lt_lnch_t, xstp), (int64_t)xslt(x, 1u));
    lset(x, offsetof(lt_lnch_t, xsrc), (int64_t)LT_MSHP(n->imm));
    lset(x, offsetof(lt_lnch_t, xlan), (int64_t)LT_MIDX(n->imm));
}

static void lgo(lt_xmod_t *x, uint32_t ty, int64_t xe, uint32_t w)
{
    assert(x != NULL);
    assert(x->rdv == 0u || x->reso != 0);

    lset(x, offsetof(lt_lnch_t, xstr), (int64_t)x->stride);
    lset(x, offsetof(lt_lnch_t, xlst), (int64_t)x->lstp);
    lset(x, offsetof(lt_lnch_t, xty),  (int64_t)ty);
    lset(x, offsetof(lt_lnch_t, xexe), xe);
    lset(x, offsetof(lt_lnch_t, xwid), (int64_t)w);
    if (x->rdv != 0u) {
        lset(x, offsetof(lt_lnch_t, xres), (int64_t)x->reso);
        lset(x, offsetof(lt_lnch_t, xrnd), (int64_t)x->rndo);
        lset(x, offsetof(lt_lnch_t, xbar), (int64_t)x->kbar);
        ldm(x, R_AX, R_BP, x->rnco);
        stm(x, R_AX, R_BX, (int32_t)offsetof(lt_lnch_t, xnow));
    }
    ldm(x, R_AX, R_BP, x->tido);
    stm(x, R_AX, R_BX, (int32_t)offsetof(lt_lnch_t, xcur));

    ldm(x, R_AX, R_BX, (int32_t)(offsetof(lt_lnch_t, fn) + 64u));
#ifdef _WIN32
    rexw(x, R_BX, R_CX); eb(x, 0x89u); mrm(x, 3, R_BX, R_CX);
#else
    rexw(x, R_BX, R_DI); eb(x, 0x89u); mrm(x, 3, R_BX, R_DI);
#endif
    rexw(x, 0, R_SP); eb(x, 0x81u); mrm(x, 3, 5, R_SP); e32(x, 32);
    eb(x, 0xFFu); mrm(x, 3, 2, R_AX);
    rexw(x, 0, R_SP); eb(x, 0x81u); mrm(x, 3, 0, R_SP); e32(x, 32);
}

static void lane(lt_xmod_t *x, const lt_bin_t *n)
{
    int      mm = (n->op == (uint8_t)LT_IR_MATMUL
                   || n->op == (uint8_t)LT_IR_FRAG);
    int32_t  ll = (n->na > 2u) ? slotof(x, n->a[2]) : 0;
    int64_t  xe = (int64_t)LT_X_ALL;
    uint32_t w  = wid(x, n);

    assert(x != NULL && n != NULL);
    assert(x->stride != 0u);

    if (w == 0u) return;
    if (x->nexec != 0u) {
        xe = (int64_t)x->xexo;
        ldm(x, R_AX, R_14, x->execo);
        stm(x, R_AX, R_14, x->xexo);
    }
    if (!mm && n->na > 1u) {
        ldv(x, R_AX, n->a[1]);
        stm(x, R_AX, R_14, x->xsno);
    }
    sync(x);

    lset(x, offsetof(lt_lnch_t, xop),  (int64_t)n->op);
    if (mm) mlane(x, n);
    else {
        lset(x, offsetof(lt_lnch_t, xsrc), x->xsno);
        lset(x, offsetof(lt_lnch_t, xlan), ll);
        lset(x, offsetof(lt_lnch_t, xa), n->imm);
    }
    lgo(x, n->ty, xe, w);

    narrow(x, R_AX, n->ty);
    stvm(x, R_AX, n->a[0]);
    sync(x);
}

static void ubr(lt_xmod_t *x, const lt_bin_t *n)
{
    int64_t  xe = (int64_t)LT_X_ALL;
    uint32_t w  = wid(x, n);

    assert(x != NULL && n != NULL);
    assert(n->na >= 2u);

    if (w == 0u) return;
    if (x->nexec != 0u) {
        xe = (int64_t)x->xexo;
        ldm(x, R_AX, R_14, x->execo);
        stm(x, R_AX, R_14, x->xexo);
    }
    ldv(x, R_AX, n->a[0]);
    stm(x, R_AX, R_14, x->xsno);
    sync(x);

    lset(x, offsetof(lt_lnch_t, xop),  (int64_t)LT_IR_READFRST);
    lset(x, offsetof(lt_lnch_t, xsrc), x->xsno);
    lset(x, offsetof(lt_lnch_t, xlan), 0);
    lset(x, offsetof(lt_lnch_t, xa),   0);
    lgo(x, LT_IT_U64, xe, w);
    stm(x, R_AX, R_14, x->bcuo);
    sync(x);

    ldm(x, R_AX, R_14, x->bcuo);
    rexw(x, R_AX, R_AX); eb(x, 0x85u); mrm(x, 3, R_AX, R_AX);
    jcc(x, CC_NE, n->a[1]);
}

/* ---- Scale and split ---- */

static void hjump(lt_xmod_t *x, uint32_t k)
{
    ldm(x, R_AX, R_BX, (int32_t)(offsetof(lt_lnch_t, fn) + (size_t)k * 8u));
#ifdef _WIN32
    rexw(x, R_BX, R_CX); eb(x, 0x89u); mrm(x, 3, R_BX, R_CX);
#else
    rexw(x, R_BX, R_DI); eb(x, 0x89u); mrm(x, 3, R_BX, R_DI);
#endif
    rexw(x, 0, R_SP); eb(x, 0x81u); mrm(x, 3, 5, R_SP); e32(x, 32);
    eb(x, 0xFFu); mrm(x, 3, 2, R_AX);
    rexw(x, 0, R_SP); eb(x, 0x81u); mrm(x, 3, 0, R_SP); e32(x, 32);
}

static void hfarg(lt_xmod_t *x, int32_t v, int k, uint32_t ty, int32_t off)
{
    assert(x != NULL);
    assert(off >= 0);

    if (k != 0) { fld(x, 0, v, 0, k); movxd(x, R_AX, 0); }
    else        { ldv(x, R_AX, v); narrow(x, R_AX, ty); }
    stm(x, R_AX, R_BX, off);
}

static int hnum(uint32_t op)
{
    return op == (uint32_t)LT_IR_FMINNUM || op == (uint32_t)LT_IR_FMAXNUM
        || op == (uint32_t)LT_IR_FCLASS;
}

static void fmth(lt_xmod_t *x, const lt_bin_t *n)
{
    int k = hnum(n->op) ? 0 : half(n->ty);
    int64_t wt;

    assert(x != NULL && n != NULL);
    assert(n->na >= 2u);

    rflsh(x);
    if (lt_itcls(n->ty) != LT_TC_FLOAT) {
        nope(x, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    wt = (k != 0) ? (int64_t)LT_IT_F32 : (int64_t)n->ty;

    hfarg(x, n->a[1], k, n->ty, (int32_t)offsetof(lt_lnch_t, xa));
    if (hnum(n->op)) {
        hfarg(x, n->a[2], k, n->ty, (int32_t)offsetof(lt_lnch_t, xb));
    } else {
        if (n->op == (uint8_t)LT_IR_FLDEXP) ldv(x, R_AX, n->a[2]);
        else movi(x, R_AX, 0);
        stm(x, R_AX, R_BX, (int32_t)offsetof(lt_lnch_t, xb));
    }
    lset(x, offsetof(lt_lnch_t, xop), (int64_t)n->op);
    lset(x, offsetof(lt_lnch_t, xty), wt);
    hjump(x, 9u);

    if (n->op == (uint8_t)LT_IR_FFREXPE || k == 0) {
        stv(x, R_AX, n->a[0]);
        return;
    }
    movdx(x, 0, R_AX);
    fst(x, 0, n->a[0], 0, k);
}

static void bperm(lt_xmod_t *x, const lt_bin_t *n)
{
    static const size_t OF[3] = {
        offsetof(lt_lnch_t, xa), offsetof(lt_lnch_t, xb),
        offsetof(lt_lnch_t, xc)
    };

    assert(x != NULL && n != NULL);
    assert(n->na == 4u);

    rflsh(x);
    if (lt_itbits(n->ty) != 32u) {
        nope(x, LT_W_NOTYPE, LT_EHOLE, lt_itnm(n->ty), n->line);
        return;
    }
    for (uint32_t k = 0; k < 3u; k++) {
        ldv(x, R_AX, n->a[k + 1u]);
        xtend(x, R_AX, 32u, 0);
        stm(x, R_AX, R_BX, (int32_t)OF[k]);
    }
    lset(x, offsetof(lt_lnch_t, xop), (int64_t)n->op);
    lset(x, offsetof(lt_lnch_t, xty), (int64_t)n->ty);
    hjump(x, 9u);
    narrow(x, R_AX, n->ty);
    stv(x, R_AX, n->a[0]);
}

static int rndok(lt_xmod_t *x, const lt_bin_t *n)
{
    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return 1;
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) return 1;
    if (half(n->ty) != 2) return 1;
    nope(x, LT_W_NORND, LT_EHOLE, lt_rmnm(LT_CRND(n->imm)), n->line);
    return 0;
}

static void brnch(lt_xmod_t *x, const lt_bin_t *n)
{
    assert(x != NULL && n != NULL);
    assert(n->na >= 1u);

    rflsh(x);
    if (n->op == (uint8_t)LT_IR_BR) { jmp(x, n->a[0]); return; }
    if (n->op == (uint8_t)LT_IR_BRX) {
        if (x->nexec == 0u) return;
        rexw(x, 0, R_14); eb(x, 0x83u); mrm(x, 2, 7, R_14);
        e32(x, x->execo); eb(x, 0u);
        jcc(x, CC_E, n->a[0]);
        return;
    }
    ldv(x, R_AX, n->a[0]);
    rexw(x, R_AX, R_AX); eb(x, 0x85u); mrm(x, 3, R_AX, R_AX);
    jcc(x, CC_NE, n->a[1]);
}

static void facc(lt_xmod_t *x, const lt_bin_t *n, int pre)
{
    uint32_t o = LT_MORD(n->imm);

    assert(x != NULL && n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT);

    if (o == (uint32_t)LT_MO_WEAK || o == (uint32_t)LT_MO_RELAXED) return;
    if (pre != 0 && o == (uint32_t)LT_MO_ACQUIRE) return;
    if (pre == 0 && o == (uint32_t)LT_MO_RELEASE) return;
    mfen(x, n);
}

static void memo(lt_xmod_t *x, const lt_bin_t *n, int at)
{
    assert(x != NULL && n != NULL);
    assert(at == 0 || at == 1);

    facc(x, n, 1);
    if (at != 0) atom(x, n); else mem(x, n);
    facc(x, n, 0);
}

static void brctl(lt_xmod_t *x, const lt_bin_t *n)
{
    assert(x != NULL && n != NULL);
    assert(n->op < LT_IR_COUNT);

    switch (n->op) {
    case LT_IR_RET: case LT_IR_EXIT: done(x); break;
    case LT_IR_TRAP: trap(x, n); break;
    default:
        if (n->op == LT_IR_BRCU && x->gath != 0u) ubr(x, n); else brnch(x, n);
        break;
    }
}

static void step(lt_xmod_t *x, const lt_blk_t *b, const lt_bin_t *n)
{
    if (!rndok(x, n)) return;
    if (islane(n->op)) { lane(x, n); return; }
    switch (n->op) {
    case LT_IR_NOP: case LT_IR_WAIT:
        break;
    case LT_IR_FENCE: mfen(x, n); break;
    case LT_IR_PUSHEXEC: case LT_IR_POPEXEC:  case LT_IR_ANDEXEC:
    case LT_IR_ELSEEXEC: case LT_IR_ALLEXEC:  emask(x, n); break;
    case LT_IR_CONST:
        movi(x, R_AX, n->imm);
        narrow(x, R_AX, n->ty);
        stv(x, R_AX, n->a[0]);
        break;
    case LT_IR_SREG:  sreg(x, b, n); break;
    case LT_IR_ARG:   karg(x, b, n); break;
    case LT_IR_CMP:   cmp(x, n); break;
    case LT_IR_SLOAD: case LT_IR_SSTORE: sync(x); memo(x, n, 0); break;
    case LT_IR_LOAD: case LT_IR_STORE:
    case LT_IR_LLOAD: case LT_IR_LSTORE:
    case LT_IR_GLOAD: case LT_IR_GSTORE: memo(x, n, 0); break;
    case LT_IR_BAR:   barr(x); break;
    case LT_IR_INEG: case LT_IR_BNOT: case LT_IR_MOV: unop(x, n); break;
    case LT_IR_CVT:   cvt(x, n); break;
    case LT_IR_FADD: case LT_IR_FSUB: case LT_IR_FMUL: case LT_IR_FDIV:
    case LT_IR_FMA:  case LT_IR_FNEG: case LT_IR_FABS: case LT_IR_FMIN:
    case LT_IR_FMAX: case LT_IR_FSQRT: case LT_IR_FRCP:
    case LT_IR_FFLOOR: case LT_IR_FCEIL: case LT_IR_FROUND:
    case LT_IR_FTRUNC: case LT_IR_FFTZ:
        flt(x, n); break;
    case LT_IR_FLOG2: case LT_IR_FEXP2: case LT_IR_FSIN: case LT_IR_FCOS:
    case LT_IR_FTANH:
        hcall(x, n); break;
    case LT_IR_FLDEXP: case LT_IR_FFREXPM:
    case LT_IR_FFREXPE: case LT_IR_FSAT: case LT_IR_FCLASS:
    case LT_IR_FMINNUM: case LT_IR_FMAXNUM: fmth(x, n); break;
    case LT_IR_ATOMADD: case LT_IR_ATOMAND: case LT_IR_ATOMOR:
    case LT_IR_ATOMXOR: case LT_IR_ATOMMIN: case LT_IR_ATOMMAX:
    case LT_IR_ATOMXCH: case LT_IR_ATOMCAS:
        memo(x, n, 1); break;
    case LT_IR_BPOPC: case LT_IR_BCLZ: case LT_IR_BBREV: bits(x, n); break;
    case LT_IR_BPERM: bperm(x, n); break;
    case LT_IR_IMULH: mulh(x, n); break;
    case LT_IR_IDIV: case LT_IR_IREM: divmod(x, n); break;
    case LT_IR_IMIN: case LT_IR_IMAX: minmax(x, n); break;
    case LT_IR_SEL:  pick(x, n); break;
    case LT_IR_IADD: case LT_IR_ISUB: case LT_IR_IMUL:
    case LT_IR_BAND: case LT_IR_BOR:  case LT_IR_BXOR:
        alu(x, n); break;
    case LT_IR_BSHL: case LT_IR_BSHR: case LT_IR_BSAR:
        shift(x, n); break;
    case LT_IR_BR: case LT_IR_BRC: case LT_IR_BRCU: case LT_IR_BRX:
    case LT_IR_RET: case LT_IR_EXIT: case LT_IR_TRAP: brctl(x, n); break;
    default:
        lt_wput(LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, n->op, n->ty);
        x->nerr++;
        break;
    }
}

static void patch(lt_xmod_t *x, const lt_blk_t *b, uint32_t cont, uint32_t stp)
{
    for (uint32_t i = 0; i < x->nfix; i++) {
        uint32_t at  = x->fix[i].at;
        uint32_t lbl = x->fix[i].lbl;
        uint32_t dst;

        if (lbl == (uint32_t)X_STOP)      dst = stp;
        else if (lbl == (uint32_t)X_TAIL) dst = cont;
        else if (lbl < b->nlbl)      dst = x->lat[lbl];
        else {
            lt_wput(LT_W_BADBR, LT_EHOLE, NULL, 0u, lbl, b->nlbl);
            x->nerr++;
            continue;
        }

        put32(x, at, (int32_t)dst - (int32_t)(at + 4u));
    }
}

static int atlbl(const lt_blk_t *b, uint32_t i)
{
    assert(b != NULL);
    assert(b->nlbl <= LT_MAX_BLBL);

    for (uint32_t k = 0; k < b->nlbl; k++)
        if (b->lbl[k].at == (int32_t)i) return 1;
    return 0;
}

static void marks(lt_xmod_t *x, const lt_blk_t *b, uint32_t i)
{
    if (x->rgon != 0u && atlbl(b, i)) rflsh(x);
    for (uint32_t k = 0; k < b->nlbl; k++)
        if (b->lbl[k].at == (int32_t)i) x->lat[k] = x->clen;
}

/* ---- What survives to a use ---- */

static int flpt(const lt_blk_t *b, uint32_t j)
{
    uint32_t op = b->ins[j].op;

    assert(b != NULL);
    assert(j < b->nins);

    if (atlbl(b, j)) return 1;
    if (lt_ir_ops[op].cls == LT_IC_LANE) return 1;
    if (lt_ir_ops[op].cls == LT_IC_ATOM) return 1;
    if ((lt_ir_ops[op].flags & LT_IF_TERM) != 0u) return 1;
    switch (op) {
    case LT_IR_BR: case LT_IR_BRC: case LT_IR_BAR: case LT_IR_BPERM:
    case LT_IR_FLOG2: case LT_IR_FEXP2: case LT_IR_FSIN: case LT_IR_FCOS:
    case LT_IR_FTANH:
    case LT_IR_FLDEXP: case LT_IR_FFREXPM: case LT_IR_FFREXPE:
    case LT_IR_FSAT:
        return 1;
    default:
        return 0;
    }
}

static uint32_t uses(const lt_blk_t *b, uint32_t j, int32_t d)
{
    const lt_bin_t *n  = &b->ins[j];
    uint32_t        fl = lt_ir_ops[n->op].flags;
    uint32_t        lb = ((fl & LT_IF_LABEL) != 0u) ? 1u : 0u;
    uint32_t        sk = ((fl & LT_IF_SINK) != 0u) ? 1u : 0u;
    uint32_t        c  = 0u;

    assert(b != NULL);
    assert(j < b->nins);

    for (uint32_t k = (sk != 0u) ? 0u : 1u; k + lb < n->na; k++)
        if (n->a[k] == d) c++;
    return c;
}

static void live(lt_xmod_t *x, const lt_blk_t *b)
{
    assert(x != NULL && b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins && i < LT_MAX_BINS; i++) {
        const lt_bin_t *n = &b->ins[i];
        uint32_t        c = 0u;
        int32_t         d;

        x->rlv[i] = 0u;
        if ((lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u || n->na == 0u)
            continue;
        d = n->a[0];
        if (d < 0) continue;
        for (uint32_t k = 1u; k <= LT_MAX_XLOK && i + k < b->nins; k++) {
            const lt_bin_t *m = &b->ins[i + k];

            if (flpt(b, i + k)) break;
            c += uses(b, i + k, d);
            if (c >= 255u) break;
            if ((lt_ir_ops[m->op].flags & LT_IF_SINK) == 0u && m->na != 0u
                && m->a[0] == d) break;
        }
        x->rlv[i] = (uint8_t)((c > 255u) ? 255u : c);
    }
}

/* ---- Wide (SIMD) wave execution ---- */

/*
 * A whole wave runs at once in AVX-512 registers, laid over valmaj's frame,
 * where a value's lane copies already sit eight bytes apart. Eight lanes fill
 * a zmm as sixty-four-bit elements, so a wave is a handful of them. EXEC is a
 * per-lane word in the frame still, read into a k mask before each vector op,
 * which is how divergence stays free: andexec narrows the words, elseexec
 * flips to the other arm off the stack, and every masked op honours whichever
 * is live. Anything not vectorised runs the committed lane-at-a-time path
 * inside a small loop over the wave, so the answer is always right.
 */

static void alu2(lt_xmod_t *x, uint8_t op, int dst, int src)
{
    rexw(x, src, dst); eb(x, op); mrm(x, 3, src, dst);
}

static void ev(lt_xmod_t *x, const lt_ev_t *e)
{
    uint32_t n;

    if (x->clen >= LT_MAX_CODE) { nope(x, LT_W_CODEFULL, LT_EFULL, NULL, 0u); return; }
    n = lt_evenc(&x->code[x->clen], LT_MAX_CODE - x->clen, e);
    if (n == 0u) { x->nerr++; return; }
    x->clen += n;
    x->nevex++;
}

static void evop(lt_xmod_t *x, uint8_t map, uint8_t pp, uint8_t w, uint8_t op,
                 int reg, int vvv, int rm, int hi, uint8_t imm)
{
    lt_ev_t e;

    lt_evini(&e);
    e.map = map; e.pp = pp; e.w = w; e.op = op;
    e.ll = (uint8_t)LT_EV_L512; e.adr = (uint8_t)LT_EA_REG;
    e.reg = (uint8_t)reg; e.vvv = (uint8_t)vvv; e.rm = (uint8_t)rm;
    if (hi != 0) { e.nimm = 1u; e.imm = imm; }
    ev(x, &e);
}

static void evmem(lt_xmod_t *x, uint8_t op, int zr, int base, int32_t off, int km)
{
    lt_ev_t e;

    lt_evini(&e);
    e.map = 1u; e.pp = 2u; e.w = 1u; e.op = op;
    e.ll = (uint8_t)LT_EV_L512; e.adr = (uint8_t)LT_EA_MEM;
    e.tup = (uint8_t)LT_XT_FULLMEM;
    e.reg = (uint8_t)zr; e.rm = (uint8_t)base; e.disp = off;
    e.aaa = (uint8_t)km;
    ev(x, &e);
}

static void evshift(lt_xmod_t *x, uint8_t ext, int zr, uint8_t imm)
{
    lt_ev_t e;

    lt_evini(&e);
    e.map = 1u; e.pp = 1u; e.w = 1u;
    e.op = (ext == 4u) ? 0x72u : 0x73u;
    e.ll = (uint8_t)LT_EV_L512; e.adr = (uint8_t)LT_EA_REG;
    e.reg = ext; e.vvv = (uint8_t)zr; e.rm = (uint8_t)zr;
    e.nimm = 1u; e.imm = imm;
    ev(x, &e);
}

static void wnarrow(lt_xmod_t *x, int zr, uint32_t ty)
{
    if (lt_itbits(ty) >= 64u) return;
    evshift(x, 6u, zr, 32u);
    evshift(x, (lt_itcls(ty) == LT_TC_SINT) ? 4u : 2u, zr, 32u);
}

static void wmask(lt_xmod_t *x, uint32_t l0)
{
    alu2(x, 0x89u, R_DX, R_13);
    if (l0 != 0u) { rexw(x, 0, R_DX); eb(x, 0xC1u); mrm(x, 3, 5, R_DX); eb(x, (uint8_t)l0); }
    eb(x, 0xC5u); eb(x, 0xF8u); eb(x, 0x92u); mrm(x, 3, K_M, R_DX);
    if (x->nexec != 0u) {
        evmem(x, 0x6Fu, Z_E, R_15, x->execo + (int32_t)(l0 * 8u), 0);
        evop(x, 2u, 1u, 1u, 0x27u, K_T, Z_E, Z_E, 0, 0u);
        eb(x, 0xC5u); eb(x, 0xF4u); eb(x, 0x41u); mrm(x, 3, K_M, K_T);
    }
}

static int32_t wslot(lt_xmod_t *x, int32_t v)
{
    if (v < 0 || (uint32_t)v >= x->nval) {
        nope(x, LT_W_NOSLOT, LT_EHOLE, "wide", 0u);
        return 0;
    }
    return x->slot[v];
}

static void wbin(lt_xmod_t *x, const lt_bin_t *n, uint8_t map, uint8_t pp,
                 uint8_t w, uint8_t op)
{
    int32_t  sa = wslot(x, n->a[1]), sb = wslot(x, n->a[2]), sd = wslot(x, n->a[0]);
    uint32_t nc = (x->wave + 7u) / 8u;

    for (uint32_t c = 0; c < nc; c++) {
        int32_t bo = (int32_t)(c * 64u);

        wmask(x, c * 8u);
        evmem(x, 0x6Fu, Z_A, R_15, sa + bo, 0);
        evmem(x, 0x6Fu, Z_B, R_15, sb + bo, 0);
        evop(x, map, pp, w, op, Z_D, Z_A, Z_B, 0, 0u);
        wnarrow(x, Z_D, n->ty);
        evmem(x, 0x7Fu, Z_D, R_15, sd + bo, K_M);
    }
}

static void wfbin(lt_xmod_t *x, const lt_bin_t *n, uint8_t op)
{
    int f64 = (lt_itbits(n->ty) == 64u);

    if (f64) wbin(x, n, 1u, 1u, 1u, op);
    else     wbin(x, n, 1u, 0u, 0u, op);
}

static void wmov(lt_xmod_t *x, const lt_bin_t *n)
{
    int32_t  sa = wslot(x, n->a[1]), sd = wslot(x, n->a[0]);
    uint32_t nc = (x->wave + 7u) / 8u;

    for (uint32_t c = 0; c < nc; c++) {
        int32_t bo = (int32_t)(c * 64u);

        wmask(x, c * 8u);
        evmem(x, 0x6Fu, Z_D, R_15, sa + bo, 0);
        wnarrow(x, Z_D, n->ty);
        evmem(x, 0x7Fu, Z_D, R_15, sd + bo, K_M);
    }
}

static void wneg(lt_xmod_t *x, const lt_bin_t *n)
{
    int32_t  sa = wslot(x, n->a[1]), sd = wslot(x, n->a[0]);
    uint32_t nc = (x->wave + 7u) / 8u;

    for (uint32_t c = 0; c < nc; c++) {
        int32_t bo = (int32_t)(c * 64u);

        wmask(x, c * 8u);
        evmem(x, 0x6Fu, Z_A, R_15, sa + bo, 0);
        evop(x, 1u, 1u, 1u, 0xEFu, Z_B, Z_B, Z_B, 0, 0u);
        evop(x, 1u, 1u, 1u, 0xFBu, Z_D, Z_B, Z_A, 0, 0u);
        wnarrow(x, Z_D, n->ty);
        evmem(x, 0x7Fu, Z_D, R_15, sd + bo, K_M);
    }
}

static void wnot(lt_xmod_t *x, const lt_bin_t *n)
{
    int32_t  sa = wslot(x, n->a[1]), sd = wslot(x, n->a[0]);
    uint32_t nc = (x->wave + 7u) / 8u;

    for (uint32_t c = 0; c < nc; c++) {
        int32_t bo = (int32_t)(c * 64u);

        wmask(x, c * 8u);
        evmem(x, 0x6Fu, Z_A, R_15, sa + bo, 0);
        evop(x, 3u, 1u, 1u, 0x25u, Z_B, Z_B, Z_B, 1, 0xFFu);
        evop(x, 1u, 1u, 1u, 0xEFu, Z_D, Z_A, Z_B, 0, 0u);
        wnarrow(x, Z_D, n->ty);
        evmem(x, 0x7Fu, Z_D, R_15, sd + bo, K_M);
    }
}

static void wsqrt(lt_xmod_t *x, const lt_bin_t *n)
{
    int32_t  sa = wslot(x, n->a[1]), sd = wslot(x, n->a[0]);
    uint32_t nc = (x->wave + 7u) / 8u;
    int      f64 = (lt_itbits(n->ty) == 64u);

    for (uint32_t c = 0; c < nc; c++) {
        int32_t bo = (int32_t)(c * 64u);

        wmask(x, c * 8u);
        evmem(x, 0x6Fu, Z_A, R_15, sa + bo, 0);
        evop(x, 1u, f64 ? 1u : 0u, (uint8_t)(f64 ? 1u : 0u), 0x51u,
             Z_D, (int)LT_EV_NOV, Z_A, 0, 0u);
        wnarrow(x, Z_D, n->ty);
        evmem(x, 0x7Fu, Z_D, R_15, sd + bo, K_M);
    }
}

static int wvec(const lt_bin_t *n)
{
    uint32_t bits = lt_itbits(n->ty);
    uint32_t cls  = lt_itcls(n->ty);
    int      w32  = (bits == 32u);
    int      w64  = (bits == 64u);
    int      iok  = (cls == LT_TC_SINT || cls == LT_TC_UINT || cls == LT_TC_BITS);

    switch (n->op) {
    case LT_IR_IADD: case LT_IR_ISUB:
    case LT_IR_BAND: case LT_IR_BOR: case LT_IR_BXOR:
    case LT_IR_INEG: case LT_IR_BNOT:
        return (w32 || w64) && iok;
    case LT_IR_MOV:
        return w32 || w64;
    case LT_IR_FADD: case LT_IR_FSUB: case LT_IR_FMUL: case LT_IR_FDIV:
    case LT_IR_FSQRT:
        return cls == LT_TC_FLOAT && (w32 || w64)
               && n->imm == (int64_t)LT_RM_RNE;
    default:
        return 0;
    }
}

static void wemit(lt_xmod_t *x, const lt_bin_t *n)
{
    switch (n->op) {
    case LT_IR_IADD: wbin(x, n, 1u, 1u, 1u, 0xD4u); break;
    case LT_IR_ISUB: wbin(x, n, 1u, 1u, 1u, 0xFBu); break;
    case LT_IR_BAND: wbin(x, n, 1u, 1u, 1u, 0xDBu); break;
    case LT_IR_BOR:  wbin(x, n, 1u, 1u, 1u, 0xEBu); break;
    case LT_IR_BXOR: wbin(x, n, 1u, 1u, 1u, 0xEFu); break;
    case LT_IR_FADD: wfbin(x, n, 0x58u); break;
    case LT_IR_FSUB: wfbin(x, n, 0x5Cu); break;
    case LT_IR_FMUL: wfbin(x, n, 0x59u); break;
    case LT_IR_FDIV: wfbin(x, n, 0x5Eu); break;
    case LT_IR_MOV:  wmov(x, n); break;
    case LT_IR_INEG: wneg(x, n); break;
    case LT_IR_BNOT: wnot(x, n); break;
    case LT_IR_FSQRT: wsqrt(x, n); break;
    default: break;
    }
}

static void wscalar(lt_xmod_t *x, const lt_blk_t *b, const lt_bin_t *n)
{
    uint32_t top, ex;

    alu2(x, 0x89u, R_14, R_15);
    alu2(x, 0x89u, R_AX, R_12);
    rexw(x, 0, R_AX); eb(x, 0xC1u); mrm(x, 3, 4, R_AX); eb(x, 3u);
    alu2(x, 0x01u, R_AX, R_15);
    stm(x, R_AX, R_BP, x->wendo);
    ldm(x, R_AX, R_BP, x->tido);
    stm(x, R_AX, R_BP, x->curid);
    top = x->clen;
    rexw(x, R_14, R_BP); eb(x, 0x3Bu); mrm(x, 2, R_14, R_BP); e32(x, x->wendo);
    eb(x, 0x0Fu); eb(x, (uint8_t)(0x80u + (unsigned)CC_AE));
    ex = x->clen; e32(x, 0);
    step(x, b, n);
    rexw(x, 0, R_14); eb(x, 0x83u); mrm(x, 3, 0, R_14); eb(x, 8u);
    rexw(x, 0, R_BP); eb(x, 0xFFu); mrm(x, 2, 0, R_BP); e32(x, x->curid);
    eb(x, 0xE9u); e32(x, (int32_t)top - (int32_t)(x->clen + 4u));
    put32(x, ex, (int32_t)x->clen - (int32_t)(ex + 4u));
}

static void whead(lt_xmod_t *x)
{
    assert(x->frame > 0 && x->frame < LT_PAGE);

    eb(x, 0x55u);
    alu2(x, 0x89u, R_BP, R_SP);
    eb(x, 0x53u);
    eb(x, 0x41u); eb(x, 0x54u);
    eb(x, 0x41u); eb(x, 0x55u);
    eb(x, 0x41u); eb(x, 0x56u);
    eb(x, 0x41u); eb(x, 0x57u);
    rexw(x, 0, R_SP); eb(x, 0x81u); mrm(x, 3, 5, R_SP); e32(x, x->frame);
    rexw(x, 0, R_SP); eb(x, 0x83u); mrm(x, 3, 4, R_SP); eb(x, 0xF0u);
#ifdef _WIN32
    alu2(x, 0x89u, R_BX, R_CX);
#else
    alu2(x, 0x89u, R_BX, R_DI);
#endif
    nlane(x);
    stm(x, R_AX, R_BP, x->ntdo);
}

static void wtail(lt_xmod_t *x)
{
    rexw(x, R_SP, R_BP); eb(x, 0x8Du); mrm(x, 1, R_SP, R_BP); eb(x, 0xD8u);
    eb(x, 0x41u); eb(x, 0x5Fu);
    eb(x, 0x41u); eb(x, 0x5Eu);
    eb(x, 0x41u); eb(x, 0x5Du);
    eb(x, 0x41u); eb(x, 0x5Cu);
    eb(x, 0x5Bu);
    eb(x, 0x5Du);
    eb(x, 0xC3u);
}

static void wbase(lt_xmod_t *x)
{
    ldm(x, R_15, R_BX, (int32_t)offsetof(lt_lnch_t, slab));
    ldm(x, R_AX, R_BP, x->tido);
    rexw(x, R_AX, R_AX); eb(x, 0x69u); mrm(x, 3, R_AX, R_AX); e32(x, (int32_t)x->stride);
    alu2(x, 0x01u, R_15, R_AX);
    ldm(x, R_AX, R_BP, x->ntdo);
    ldm(x, R_CX, R_BP, x->tido);
    alu2(x, 0x29u, R_AX, R_CX);
    movi(x, R_CX, (int64_t)x->wave);
    alu2(x, 0x39u, R_AX, R_CX);
    alu2(x, 0x89u, R_12, R_CX);
    eb(x, 0x4Cu); eb(x, 0x0Fu); eb(x, 0x42u); mrm(x, 3, R_12, R_AX);
    movi(x, R_13, -1);
    movi(x, R_CX, 64);
    alu2(x, 0x29u, R_CX, R_12);
    rexw(x, 0, R_13); eb(x, 0xD3u); mrm(x, 3, 5, R_13);
}

static void wexec1(lt_xmod_t *x)
{
    uint32_t nc = (x->wave + 7u) / 8u;

    if (x->nexec == 0u) return;
    movi(x, R_AX, 1);
    evop(x, 2u, 1u, 1u, 0x7Cu, Z_E, (int)LT_EV_NOV, R_AX, 0, 0u);
    for (uint32_t c = 0; c < nc; c++)
        evmem(x, 0x7Fu, Z_E, R_15, x->execo + (int32_t)(c * 64u), 0);
}

static int wideok(const lt_blk_t *b)
{
    if ((lt_copt() & LT_OF_WIDE) == 0u) return 0;
    if (vmajok(b) == 0u)                return 0;
    if (b->lmem != 0u || b->smem != 0u) return 0;

    for (uint32_t i = 0; i < b->nins && i < LT_MAX_BINS; i++) {
        uint32_t op = b->ins[i].op;

        if (lt_ir_ops[op].cls == LT_IC_LANE) return 0;
        switch (op) {
        case LT_IR_BAR: case LT_IR_BR: case LT_IR_BRC: case LT_IR_BRCU:
        case LT_IR_BRX: case LT_IR_CALL: case LT_IR_TRAP:
            return 0;
        case LT_IR_RET: case LT_IR_EXIT:
            if (i + 1u != b->nins) return 0;
            break;
        default:
            break;
        }
    }
    return 1;
}

static lt_res_t xwide(lt_xmod_t *x, const lt_blk_t *b)
{
    uint32_t wtop, dfx;

    x->rgon = 0u;
    x->edep = 0u;
    rclr(x);
    whead(x);
    movi(x, R_AX, 0);
    stm(x, R_AX, R_BP, x->tido);
    wtop = x->clen;
    ldm(x, R_AX, R_BP, x->tido);
    rexw(x, R_AX, R_BP); eb(x, 0x3Bu); mrm(x, 2, R_AX, R_BP); e32(x, x->ntdo);
    eb(x, 0x0Fu); eb(x, (uint8_t)(0x80u + (unsigned)CC_GE));
    dfx = x->clen; e32(x, 0);
    wbase(x);
    wexec1(x);
    for (uint32_t i = 0; i < b->nins && i < LT_MAX_BINS; i++) {
        const lt_bin_t *n = &b->ins[i];

        if (n->op == (uint8_t)LT_IR_RET || n->op == (uint8_t)LT_IR_EXIT
            || n->op == (uint8_t)LT_IR_NOP || n->op == (uint8_t)LT_IR_WAIT)
            continue;
        if (wvec(n)) wemit(x, n);
        else         wscalar(x, b, n);
    }
    ldm(x, R_AX, R_BP, x->tido);
    rexw(x, 0, R_AX); eb(x, 0x81u); mrm(x, 3, 0, R_AX); e32(x, (int32_t)x->wave);
    stm(x, R_AX, R_BP, x->tido);
    eb(x, 0xE9u); e32(x, (int32_t)wtop - (int32_t)(x->clen + 4u));
    put32(x, dfx, (int32_t)x->clen - (int32_t)(dfx + 4u));
    wtail(x);
    x->gen++;
    if (x->edep != 0u)
        return LT_WHY(LT_W_EXECBAL, LT_EBAD, NULL, 0u, x->edep, 0u);
    return (x->nerr == 0u) ? LT_OK : LT_EBAD;
}

/* ---- Entry ---- */

void
lt_xini(lt_xmod_t *x)
{
    uint32_t g;

    assert(x != NULL);
    g = x->gen;
    x->clen = 0u;
    memset(x->lat, 0, sizeof x->lat);
    memset(&x->nfix, 0, offsetof(lt_xmod_t, rlv) - offsetof(lt_xmod_t, nfix));
    memset(&x->nsld, 0, sizeof *x - offsetof(lt_xmod_t, nsld));
    x->gen = g + 1u;
}

static void lsto(lt_xmod_t *x, uint32_t k)
{
    eb(x, 0x89u); mrm(x, 2, R_AX, R_BX); e32(x, lido(k));
}

static void lbump(lt_xmod_t *x, uint32_t k)
{
    eb(x, 0x8Bu); mrm(x, 2, R_AX, R_BX); e32(x, lido(k));
    eb(x, 0x83u); mrm(x, 3, 0, R_AX); eb(x, 1u);
    eb(x, 0x3Bu); mrm(x, 2, R_AX, R_BX); e32(x, lszo(k));
}

static void lzed(lt_xmod_t *x)
{
    assert(x != NULL);
    assert(x->clen < LT_MAX_CODE);

    eb(x, 0x31u); mrm(x, 3, R_AX, R_AX);
    for (uint32_t k = 0; k < 3u; k++) lsto(x, k);
}

static void lstep(lt_xmod_t *x)
{
    uint32_t c0, c1, e0, e1;

    assert(x != NULL);
    assert(x->clen < LT_MAX_CODE);

    lbump(x, 0u);
    c0 = jrel(x, CC_B);
    eb(x, 0x31u); mrm(x, 3, R_AX, R_AX);
    lsto(x, 0u);
    lbump(x, 1u);
    c1 = jrel(x, CC_B);
    eb(x, 0x31u); mrm(x, 3, R_AX, R_AX);
    lsto(x, 1u);
    eb(x, 0x8Bu); mrm(x, 2, R_AX, R_BX); e32(x, lido(2u));
    eb(x, 0x83u); mrm(x, 3, 0, R_AX); eb(x, 1u);
    lsto(x, 2u);
    e0 = jrel(x, -1);
    here(x, c1);
    lsto(x, 1u);
    e1 = jrel(x, -1);
    here(x, c0);
    lsto(x, 0u);
    here(x, e0);
    here(x, e1);
}

static uint32_t loopt(lt_xmod_t *x, uint32_t lh)
{
    uint32_t cont;

    assert(x != NULL);
    assert(lh < LT_MAX_CODE);

    if (x->nbar != 0u) {
        resst(x, -1);
        rexw(x, 0, R_BP); eb(x, 0xFFu); mrm(x, 2, 1, R_BP); e32(x, x->liveo);
    }
    cont = x->clen;
    ldm(x, R_AX, R_BP, x->tido);
    rexw(x, 0, R_AX); eb(x, 0x83u); mrm(x, 3, 0, R_AX); eb(x, 1u);
    stm(x, R_AX, R_BP, x->tido);
    lstep(x);
    eb(x, 0xE9u); e32(x, (int32_t)lh - (int32_t)(x->clen + 4u));
    return cont;
}

static uint32_t looph(lt_xmod_t *x, uint32_t *done)
{
    uint32_t lane, bh;

    movi(x, R_AX, 0);
    stm(x, R_AX, R_BP, x->tido);
    lzed(x);
    lane = x->clen;
    bh   = laneh(x, done);
    if (x->nbar != 0u)
        put32(x, bh, (int32_t)x->clen - (int32_t)(bh + 4u));
    execi(x);
    return lane;
}

uint64_t
lt_xval(const lt_xmod_t *x, const lt_lnch_t *l, int32_t v)
{
    uint64_t r = 0;
    size_t   o;

    assert(x != NULL && l != NULL);
    assert(x->stride != 0u);

    if (v < 0 || (uint32_t)v >= x->nval) return 0u;
    if (l->slab == 0u) return 0u;

    o = (size_t)(l->olane / x->wlan) * x->wlan * x->stride
      + (size_t)(l->olane % x->wlan) * x->lstp + (size_t)x->slot[v];
    memcpy(&r, (const void *)(uintptr_t)(l->slab + o), sizeof r);
    return r;
}

static void rndbk(lt_xmod_t *x, uint32_t top, uint32_t etop)
{
    assert(x != NULL);
    assert(etop >= top);

    if (x->rdv != 0u) {
        uint32_t sk;

        ldm(x, R_AX, R_BP, x->survo);
        rexw(x, R_AX, R_AX); eb(x, 0x85u); mrm(x, 3, R_AX, R_AX);
        sk = jrel(x, CC_E);
        fset(x, x->survo, 0);
        rexw(x, 0, R_BP); eb(x, 0xFFu); mrm(x, 2, 0, R_BP); e32(x, x->rnco);
        eb(x, 0xE9u); e32(x, (int32_t)etop - (int32_t)(x->clen + 4u));
        here(x, sk);
    }
    if (x->nbar != 0u) {
        ldm(x, R_AX, R_BP, x->liveo);
        rexw(x, R_AX, R_AX); eb(x, 0x85u); mrm(x, 3, R_AX, R_AX);
        eb(x, 0x0Fu); eb(x, 0x85u);
        e32(x, (int32_t)top - (int32_t)(x->clen + 4u));
    }
}

lt_res_t
lt_xemit(lt_xmod_t *x, const lt_blk_t *b)
{
    assert(x != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    uint32_t top, etop, lane, cont, done, stp;
    int      trc = lt_oon(LT_O_STEP);
    int      dbg = lt_dbon();

    if (!sized(b)) return LT_EFULL;
    if (lt_bfix(b) != LT_OK || lt_bdef(b) != LT_OK) return LT_EHOLE;

    x->gath = (uint32_t)lt_blsk(b);
    x->rdv  = x->gath | (uint32_t)lt_bbsk(b);
    x->wide = (uint32_t)(wideok(b) && dbg == 0 && trc == 0);
    frame(x, b);
    if (x->nbar > LT_MAX_XBAR)
        return LT_WHY(LT_W_TOOBAR, LT_EFULL, NULL, 0u, x->nbar, LT_MAX_XBAR);
    if (x->stride > LT_MAX_XSLAB) return LT_EFULL;
    if (x->wide != 0u) return xwide(x, b);
    x->edep = 0u;
    x->rgon = (uint32_t)(dbg == 0);
    x->fenc = (uint32_t)(dbg != 0);
    rclr(x);
    live(x, b);
    head(x);

    top  = x->clen;
    if (x->rdv != 0u) { fset(x, x->survo, 1); fset(x, x->mino, 0x7FFFFFFF); }
    etop = x->clen;
    lane = looph(x, &done);

    for (uint32_t i = 0; i < b->nins; i++) {
        if (!room(x)) return LT_EFULL;
        marks(x, b, i);
        if (dbg) stopck(x, i);
        x->opix = i;
        if (trc) trace(x, &b->ins[i], i);
        x->rkep = x->rlv[i];
        step(x, b, &b->ins[i]);
    }
    rflsh(x);
    marks(x, b, b->nins);

    cont = loopt(x, lane);

    put32(x, done, (int32_t)x->clen - (int32_t)(done + 4u));
    rndbk(x, top, etop);

    stp = stopst(x, dbg);
    tail(x);
    patch(x, b, cont, stp);
    btab(x);
    x->gen++;

    if (x->edep != 0u)
        return LT_WHY(LT_W_EXECBAL, LT_EBAD, NULL, 0u, x->edep, 0u);
    if (x->kbar + x->kbr != x->nbar)
        return LT_WHY(LT_W_BARBAL, LT_EBAD, NULL, 0u, x->kbar + x->kbr, x->nbar);
    return (x->nerr == 0u) ? LT_OK : LT_EBAD;
}
