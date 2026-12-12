/*
 * lt_z.c — Lingua to HLASM.
 *
 * The scalar z host. One lane at a time round a loop, every value in a
 * doubleword of storage, and no register allocation whatsoever. R0 and R1
 * are the working pair, R2 to R7 are scratch and carry the arguments into
 * asm/z/mac, R8 counts the lanes still running, R11 is the lane and R12
 * addresses that lane's frame. Floats pass through F0, F2 and F4 and go
 * back to storage as bits.
 *
 * Emitting text rather than bytes is the whole trick. It costs speed and
 * it means z390 or HLASM does the encoding, which is a lot of work this
 * file does not have to do and a lot of output you can read.
 *
 * Every lane owns a frame, so a barrier suspends a lane rather than
 * finishing it: the loop sweeps the lanes until all of them are done, and
 * a cross-lane operation resumes on the far side of a sweep with every
 * other lane's operand already in storage. The fold itself is LTZWAVE out
 * of asm/z/mac, and it answers what src/ir/lt_lane.c answers.
 *
 * Machine floor: z/Architecture base, plus long displacement (z990), plus
 * extended immediate and FPR-GR transfer (z9) for LGFI, FLOGR, LDGR and
 * LGDR, plus the population-count, high-word and floating-point extension
 * facilities (z196) for POPCNT, AHHLR, the two CONVERT TO LOGICAL forms
 * and SRNMB, and fast-BCR-serialization, which shares STFLE bit 45 with
 * population-count and is what makes the BCR 14,0 fence a fence. Nothing
 * here is HFP or DFP, and nothing needs z15: POPCNT is the per-byte form
 * summed the way the Principles of Operation's own programming note sums it.
 *
 * HLASM still lives on an 80 column card, so a DC line running past column
 * 71 becomes a continuation and the assembler gets very confused. Branches
 * to a block or a frame label are BRCL rather than RX, because RX reaches
 * 4096 bytes from a base register and a translated kernel is bigger than
 * that; the short skips this file generates itself stay BRC, and the calls
 * into the macro library are BRASL for the same reason.
 *
 * The prologue, epilogue and console message are LTZENTR, LTZEXIT and
 * LTZWTO, and the cross-lane fold and the two bit operations with no
 * instruction of their own are LTZWAVE, LTZWOP and LTZBITS, all out of
 * asm/z/mac, which is Latimer's own macro library. Nothing emitted here
 * reaches into z390's, so the text assembles under IBM HLASM and not only
 * under the emulator. z/OS standard linkage, and the save area layout with
 * the argument for it is in asm/z/mac/LTZENTR.MAC.
 *
 * This one is a bit of fun. I could do it and I like writing HLASM, and
 * it has run under z390 and briefly on a real mainframe. Yeah, why not ay?
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_z.h"
#include "lt_cfg.h"
#include "lt_ir.h"
#include "lt_why.h"
#include <assert.h>
#include <string.h>

#define Z_PAD  64u

/* ---- Where a value lives ---- */

static uint32_t slot(const lt_zmod_t *z, int32_t v)
{
    assert(z != NULL);
    assert(z->pitc != 0u && z->wlan <= 64u);

    return (uint32_t)v * z->pitc;
}

static void ld(lt_zmod_t *z, const char *r, int32_t v)
{
    fprintf(z->out, "         LG    %s,%u(,R12)\n", r, slot(z, v));
}

static uint32_t gopen(lt_zmod_t *z)
{
    uint32_t k;

    assert(z != NULL);
    assert(z->out != NULL);

    if (z->nexec == 0u) return 0u;
    k = ++z->seq;
    fprintf(z->out, "         LG    R5,%u(,R12)\n", z->execo);
    fprintf(z->out, "         LTGR  R5,R5\n");
    fprintf(z->out, "         BRC   8,I%04uG\n", k);
    return k;
}

static void gshut(lt_zmod_t *z, uint32_t k)
{
    assert(z != NULL);
    assert(z->out != NULL);

    if (k != 0u) fprintf(z->out, "I%04uG   DS    0H\n", k);
}

static void st(lt_zmod_t *z, const char *r, int32_t v)
{
    uint32_t k = gopen(z);

    fprintf(z->out, "         STG   %s,%u(,R12)\n", r, slot(z, v));
    gshut(z, k);
}

static void nope(lt_zmod_t *z, const lt_bin_t *n)
{
    z->nerr++;
    (void)LT_WHY(LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, n->ty, 0u);
}

static int wok(lt_zmod_t *z, const lt_bin_t *n, const char *what)
{
    assert(z != NULL && n != NULL && what != NULL);
    assert(z->out != NULL);

    if (z->wave != 0u && z->wave <= 64u
        && (z->wave & (z->wave - 1u)) == 0u) return 1;
    z->nerr++;
    (void)LT_WHY((z->wave == 0u) ? LT_W_NOWIDTH : LT_W_BADWIDTH, LT_EHOLE,
                 what, n->line, z->wave, 0u);
    return 0;
}

static void lane(lt_zmod_t *z)
{
    assert(z != NULL);
    assert(z->out != NULL);

    fprintf(z->out, "         LGR   R0,R11\n");
}

static void notyp(lt_zmod_t *z, const lt_bin_t *n, uint32_t t)
{
    z->nerr++;
    (void)LT_WHY(LT_W_NOTYPE, LT_EHOLE, lt_itnm(t), n->line, t, 0u);
}

/* ---- Widening a narrow slot into the register it is worked in ---- */

static const char *sxr(uint32_t w)
{
    if (w == 8u)  return "LGBR";
    if (w == 16u) return "LGHR";
    return (w == 32u) ? "LGFR" : NULL;
}

static const char *zxr(uint32_t w)
{
    if (w == 8u)  return "LLGCR";
    if (w == 16u) return "LLGHR";
    return (w == 32u) ? "LLGFR" : NULL;
}

static void wide(lt_zmod_t *z, const char *r, uint32_t t)
{
    const char *x = (lt_itcls(t) == LT_TC_SINT) ? sxr(lt_itbits(t))
                                                : zxr(lt_itbits(t));

    if (x != NULL) fprintf(z->out, "         %-5s %s,%s\n", x, r, r);
}

static void narrow(lt_zmod_t *z, const char *r, uint32_t t)
{
    const char *x = zxr(lt_itbits(t));

    if (x != NULL) fprintf(z->out, "         %-5s %s,%s\n", x, r, r);
}

/* ---- One operation ---- */

static void binop(lt_zmod_t *z, const lt_bin_t *n, const char *op64,
                  const char *op32)
{
    int w = (lt_itbits(n->ty) == 64u);

    ld(z, "R0", n->a[1]);
    ld(z, "R1", n->a[2]);
    if (w) {
        fprintf(z->out, "         %-5s R0,R1\n", op64);
    } else {
        fprintf(z->out, "         %-5s R0,R1\n", op32);
        fprintf(z->out, "         LLGFR R0,R0\n");
    }
    st(z, "R0", n->a[0]);
}

static void shift(lt_zmod_t *z, const lt_bin_t *n, const char *op)
{
    uint32_t    w = lt_itbits(n->ty);
    const char *x;

    if (w == 0u) w = 64u;
    x = (n->op == (uint8_t)LT_IR_BSAR) ? sxr(w) : zxr(w);

    ld(z, "R0", n->a[1]);
    ld(z, "R1", n->a[2]);
    if (x != NULL && n->op != (uint8_t)LT_IR_BSHL)
        fprintf(z->out, "         %-5s R0,R0\n", x);
    if (w < 64u)
        fprintf(z->out, "         NILL  R1,%u\n", w - 1u);
    fprintf(z->out, "         %-5s R0,R0,0(R1)\n", op);
    st(z, "R0", n->a[0]);
}

static void konst(lt_zmod_t *z, const lt_bin_t *n)
{
    uint64_t v = (uint64_t)n->imm;
    uint32_t w = lt_itbits(n->ty);

    if (w == 0u) w = 64u;
    if (w < 64u) v &= (1ull << w) - 1ull;
    if (v <= 0x7FFFu)
        fprintf(z->out, "         LGHI  R0,%u\n", (unsigned)v);
    else
        fprintf(z->out, "         LG    R0,=XL8'%016llX'\n",
                (unsigned long long)v);
    st(z, "R0", n->a[0]);
}


/* ---- Arithmetic and bits ---- */

static void mulh(lt_zmod_t *z, const lt_bin_t *n)
{
    uint32_t    w  = lt_itbits(n->ty);
    int         sg = (lt_itcls(n->ty) == LT_TC_SINT);
    const char *x  = sg ? sxr(w) : zxr(w);

    ld(z, "R0", n->a[1]);
    ld(z, "R1", n->a[2]);
    if (x != NULL) {
        fprintf(z->out, "         %-5s R0,R0\n", x);
        fprintf(z->out, "         %-5s R1,R1\n", x);
    }
    fprintf(z->out, "         MSGR  R0,R1\n");
    fprintf(z->out, "         %-5s R0,R0,%u\n", sg ? "SRAG" : "SRLG", w);
    st(z, "R0", n->a[0]);
}

static void divmod(lt_zmod_t *z, const lt_bin_t *n)
{
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    int      rm = (n->op == (uint8_t)LT_IR_IREM);
    uint32_t k  = ++z->seq;

    ld(z, "R1", n->a[1]);
    ld(z, "R3", n->a[2]);
    wide(z, "R1", n->ty);
    wide(z, "R3", n->ty);
    fprintf(z->out, "         LTGR  R3,R3\n");
    fprintf(z->out, "         BRC   8,I%04uZ\n", k);
    if (sg) {
        fprintf(z->out, "         CGHI  R3,-1\n");
        fprintf(z->out, "         BRC   8,I%04uM\n", k);
        fprintf(z->out, "         DSGR  R0,R3\n");
    } else {
        fprintf(z->out, "         LGHI  R0,0\n");
        fprintf(z->out, "         DLGR  R0,R3\n");
    }
    if (!rm) fprintf(z->out, "         LGR   R0,R1\n");
    narrow(z, "R0", n->ty);
    fprintf(z->out, "         BRC   15,I%04uE\n", k);
    if (sg) {
        fprintf(z->out, "I%04uM   DS    0H\n", k);
        if (rm) fprintf(z->out, "         LGHI  R0,0\n");
        else {
            fprintf(z->out, "         LCGR  R0,R1\n");
            narrow(z, "R0", n->ty);
        }
        fprintf(z->out, "         BRC   15,I%04uE\n", k);
    }
    fprintf(z->out, "I%04uZ   DS    0H\n", k);
    fprintf(z->out, "         LGHI  R0,0\n");
    fprintf(z->out, "I%04uE   DS    0H\n", k);
    st(z, "R0", n->a[0]);
}

static void minmax(lt_zmod_t *z, const lt_bin_t *n)
{
    int      sg = (lt_itcls(n->ty) == LT_TC_SINT);
    int      mn = (n->op == (uint8_t)LT_IR_IMIN);
    uint32_t k  = ++z->seq;

    ld(z, "R0", n->a[1]);
    ld(z, "R1", n->a[2]);
    wide(z, "R0", n->ty);
    wide(z, "R1", n->ty);
    fprintf(z->out, "         %-5s R0,R1\n", sg ? "CGR" : "CLGR");
    fprintf(z->out, "         BRC   %u,I%04uE\n", mn ? 12u : 10u, k);
    fprintf(z->out, "         LGR   R0,R1\n");
    fprintf(z->out, "I%04uE   DS    0H\n", k);
    narrow(z, "R0", n->ty);
    st(z, "R0", n->a[0]);
}

static void popc(lt_zmod_t *z, const lt_bin_t *n)
{
    ld(z, "R0", n->a[1]);
    narrow(z, "R0", n->ty);
    fprintf(z->out, "         POPCNT R0,R0\n");
    fprintf(z->out, "         AHHLR R0,R0,R0\n");
    fprintf(z->out, "         SLLG  R1,R0,16\n");
    fprintf(z->out, "         ALGR  R0,R1\n");
    fprintf(z->out, "         SLLG  R1,R0,8\n");
    fprintf(z->out, "         ALGR  R0,R1\n");
    fprintf(z->out, "         SRLG  R0,R0,56\n");
    st(z, "R0", n->a[0]);
}

static void clz(lt_zmod_t *z, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);
    uint32_t k;

    if (w == 0u) w = 64u;
    ld(z, "R1", n->a[1]);
    narrow(z, "R1", n->ty);
    if (w < 64u) fprintf(z->out, "         SLLG  R1,R1,%u\n", 64u - w);
    fprintf(z->out, "         FLOGR R0,R1\n");
    if (w < 64u) {
        k = ++z->seq;
        fprintf(z->out, "         BRC   7,I%04uE\n", k);
        fprintf(z->out, "         LGHI  R0,%u\n", w);
        fprintf(z->out, "I%04uE   DS    0H\n", k);
    }
    st(z, "R0", n->a[0]);
}

static void brev(lt_zmod_t *z, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);

    if (w == 0u) w = 64u;
    ld(z, "R2", n->a[1]);
    fprintf(z->out, "         LGHI  R6,%u\n", w);
    fprintf(z->out, "         BRASL R14,LTBREV\n");
    st(z, "R3", n->a[0]);
}

static void bperm(lt_zmod_t *z, const lt_bin_t *n)
{
    if (lt_itbits(n->ty) != 32u) { notyp(z, n, n->ty); return; }
    ld(z, "R2", n->a[1]);
    ld(z, "R4", n->a[2]);
    fprintf(z->out, "         LLGFR R2,R2\n");
    fprintf(z->out, "         SLLG  R4,R4,32\n");
    fprintf(z->out, "         OGR   R2,R4\n");
    ld(z, "R4", n->a[3]);
    fprintf(z->out, "         LLGFR R4,R4\n");
    fprintf(z->out, "         BRASL R14,LTBPRM\n");
    st(z, "R3", n->a[0]);
}

static int alu(lt_zmod_t *z, const lt_bin_t *n)
{
    switch (n->op) {
    case LT_IR_IADD:  binop(z, n, "AGR", "AR");  return 1;
    case LT_IR_ISUB:  binop(z, n, "SGR", "SR");  return 1;
    case LT_IR_BAND:  binop(z, n, "NGR", "NR");  return 1;
    case LT_IR_BOR:   binop(z, n, "OGR", "OR");  return 1;
    case LT_IR_BXOR:  binop(z, n, "XGR", "XR");  return 1;
    case LT_IR_BSHL:  shift(z, n, "SLLG");       return 1;
    case LT_IR_BSHR:  shift(z, n, "SRLG");       return 1;
    case LT_IR_BSAR:  shift(z, n, "SRAG");       return 1;
    case LT_IR_IDIV:  case LT_IR_IREM: divmod(z, n); return 1;
    case LT_IR_IMIN:  case LT_IR_IMAX: minmax(z, n); return 1;
    case LT_IR_BPOPC: popc(z, n);  return 1;
    case LT_IR_BCLZ:  clz(z, n);   return 1;
    case LT_IR_BBREV: brev(z, n);  return 1;
    case LT_IR_BPERM: bperm(z, n); return 1;
    default: break;
    }
    if (n->op != (uint8_t)LT_IR_IMUL && n->op != (uint8_t)LT_IR_IMULH)
        return 0;
    if (lt_itbits(n->ty) == 0u
        || (lt_itbits(n->ty) == 64u && n->op == (uint8_t)LT_IR_IMULH)) {
        nope(z, n);
        return 1;
    }
    if (n->op == (uint8_t)LT_IR_IMULH) { mulh(z, n); return 1; }

    ld(z, "R0", n->a[1]);
    ld(z, "R1", n->a[2]);
    if (lt_itbits(n->ty) == 64u) {
        fprintf(z->out, "         MSGR  R0,R1\n");
    } else {
        fprintf(z->out, "         MSR   R0,R1\n");
        fprintf(z->out, "         LLGFR R0,R0\n");
    }
    st(z, "R0", n->a[0]);
    return 1;
}

/* ---- Where a float lives ---- */

static int fw(uint32_t t)
{
    if (lt_itcls(t) != LT_TC_FLOAT) return -1;
    if (lt_itbits(t) == 32u) return 0;
    return (lt_itbits(t) == 64u) ? 1 : -1;
}

static void fld(lt_zmod_t *z, const char *f, int32_t v, int w)
{
    ld(z, "R0", v);
    if (!w) fprintf(z->out, "         SLLG  R0,R0,32\n");
    fprintf(z->out, "         LDGR  %s,R0\n", f);
}

static void fkon(lt_zmod_t *z, const char *f, int w, const char *bits)
{
    fprintf(z->out, "         LG    R0,=XL8'%s%s'\n",
            bits, w ? "" : "00000000");
    fprintf(z->out, "         LDGR  %s,R0\n", f);
}

static void fcan(lt_zmod_t *z, int32_t v, int w)
{
    uint32_t k = ++z->seq;

    fprintf(z->out, "         BRC   14,I%04uE\n", k);
    fprintf(z->out, "         LG    R0,=XL8'%s'\n",
            w ? "7FF8000000000000" : "000000007FC00000");
    fprintf(z->out, "I%04uE   DS    0H\n", k);
    st(z, "R0", v);
}

static void fout(lt_zmod_t *z, const char *f, int32_t v, int w)
{
    fprintf(z->out, "         %-5s %s,%s\n", w ? "CDBR" : "CEBR", f, f);
    fprintf(z->out, "         LGDR  R0,%s\n", f);
    if (!w) fprintf(z->out, "         SRLG  R0,R0,32\n");
    fcan(z, v, w);
}

/* ---- Float arithmetic ---- */

static void fbin(lt_zmod_t *z, const lt_bin_t *n, int w, const char *m)
{
    fld(z, "F0", n->a[1], w);
    fld(z, "F2", n->a[2], w);
    fprintf(z->out, "         %-5s F0,F2\n", m);
    fout(z, "F0", n->a[0], w);
}

static void fmm(lt_zmod_t *z, const lt_bin_t *n, int w)
{
    uint32_t k = ++z->seq;
    unsigned m = (n->op == (uint8_t)LT_IR_FMAX) ? 2u : 4u;

    fld(z, "F0", n->a[1], w);
    fld(z, "F2", n->a[2], w);
    fprintf(z->out, "         %-5s F0,F2\n", w ? "CDBR" : "CEBR");
    fprintf(z->out, "         BRC   %u,I%04uE\n", m, k);
    fprintf(z->out, "         LDR   F0,F2\n");
    fprintf(z->out, "I%04uE   DS    0H\n", k);
    fprintf(z->out, "         LGDR  R0,F0\n");
    if (!w) fprintf(z->out, "         SRLG  R0,R0,32\n");
    fcan(z, n->a[0], w);
}

static void fmad(lt_zmod_t *z, const lt_bin_t *n, int w)
{
    fld(z, "F0", n->a[3], w);
    fld(z, "F2", n->a[1], w);
    fld(z, "F4", n->a[2], w);
    fprintf(z->out, "         %-5s F0,F2,F4\n", w ? "MADBR" : "MAEBR");
    fout(z, "F0", n->a[0], w);
}

static void fsat(lt_zmod_t *z, const lt_bin_t *n, int w)
{
    uint32_t k = ++z->seq;

    fld(z, "F0", n->a[1], w);
    fkon(z, "F2", w, w ? "0000000000000000" : "00000000");
    fprintf(z->out, "         %-5s F0,F2\n", w ? "CDBR" : "CEBR");
    fprintf(z->out, "         BRC   2,I%04uT\n", k);
    fprintf(z->out, "         BRC   15,I%04uF\n", k);
    fprintf(z->out, "I%04uT   DS    0H\n", k);
    fkon(z, "F2", w, w ? "3FF0000000000000" : "3F800000");
    fprintf(z->out, "         %-5s F0,F2\n", w ? "CDBR" : "CEBR");
    fprintf(z->out, "         BRC   4,I%04uE\n", k);
    fprintf(z->out, "I%04uF   DS    0H\n", k);
    fprintf(z->out, "         LDR   F0,F2\n");
    fprintf(z->out, "I%04uE   DS    0H\n", k);
    fprintf(z->out, "         LGDR  R0,F0\n");
    if (!w) fprintf(z->out, "         SRLG  R0,R0,32\n");
    st(z, "R0", n->a[0]);
}

static int fsgn(lt_zmod_t *z, const lt_bin_t *n, int w)
{
    uint32_t k;

    switch (n->op) {
    case LT_IR_FNEG:
        ld(z, "R0", n->a[1]);
        fprintf(z->out, "         XG    R0,=XL8'%s'\n",
                w ? "8000000000000000" : "0000000080000000");
        st(z, "R0", n->a[0]);
        return 1;
    case LT_IR_FABS:
        ld(z, "R0", n->a[1]);
        fprintf(z->out, "         NG    R0,=XL8'%s'\n",
                w ? "7FFFFFFFFFFFFFFF" : "000000007FFFFFFF");
        st(z, "R0", n->a[0]);
        return 1;
    case LT_IR_FFTZ:
        k = ++z->seq;
        ld(z, "R0", n->a[1]);
        fprintf(z->out, "         LGR   R1,R0\n");
        fprintf(z->out, "         NG    R1,=XL8'%s'\n",
                w ? "7FFFFFFFFFFFFFFF" : "000000007FFFFFFF");
        fprintf(z->out, "         CLG   R1,=XL8'%s'\n",
                w ? "0010000000000000" : "0000000000800000");
        fprintf(z->out, "         BRC   10,I%04uE\n", k);
        fprintf(z->out, "         NG    R0,=XL8'%s'\n",
                w ? "8000000000000000" : "0000000080000000");
        fprintf(z->out, "I%04uE   DS    0H\n", k);
        st(z, "R0", n->a[0]);
        return 1;
    default:
        return 0;
    }
}

static int fun1(lt_zmod_t *z, const lt_bin_t *n, int w)
{
    const char *m;

    switch (n->op) {
    case LT_IR_FSQRT:
        fld(z, "F0", n->a[1], w);
        fprintf(z->out, "         %-5s F0,F0\n", w ? "SQDBR" : "SQEBR");
        fout(z, "F0", n->a[0], w);
        return 1;
    case LT_IR_FRCP:
        fkon(z, "F0", w, w ? "3FF0000000000000" : "3F800000");
        fld(z, "F2", n->a[1], w);
        fprintf(z->out, "         %-5s F0,F2\n", w ? "DDBR" : "DEBR");
        fout(z, "F0", n->a[0], w);
        return 1;
    case LT_IR_FSAT:   fsat(z, n, w); return 1;
    case LT_IR_FFLOOR: m = "7"; break;
    case LT_IR_FCEIL:  m = "6"; break;
    case LT_IR_FROUND: m = "4"; break;
    case LT_IR_FTRUNC: m = "5"; break;
    default: return 0;
    }
    fld(z, "F2", n->a[1], w);
    fprintf(z->out, "         %-5s F0,%s,F2\n", w ? "FIDBR" : "FIEBR", m);
    fout(z, "F0", n->a[0], w);
    return 1;
}

static int fkind(uint32_t op)
{
    switch (op) {
    case LT_IR_FADD:   case LT_IR_FSUB:   case LT_IR_FMUL:
    case LT_IR_FDIV:   case LT_IR_FMIN:   case LT_IR_FMAX:
    case LT_IR_FMA:    case LT_IR_FNEG:   case LT_IR_FABS:
    case LT_IR_FFTZ:   case LT_IR_FSQRT:  case LT_IR_FRCP:
    case LT_IR_FFLOOR: case LT_IR_FCEIL:  case LT_IR_FROUND:
    case LT_IR_FTRUNC: case LT_IR_FSAT:
        return 1;
    default:
        return 0;
    }
}

static int flt(lt_zmod_t *z, const lt_bin_t *n)
{
    int w;

    if (!fkind(n->op)) return 0;
    w = fw(n->ty);
    if (w < 0) { notyp(z, n, n->ty); return 1; }

    switch (n->op) {
    case LT_IR_FADD: fbin(z, n, w, w ? "ADBR" : "AEBR");  return 1;
    case LT_IR_FSUB: fbin(z, n, w, w ? "SDBR" : "SEBR");  return 1;
    case LT_IR_FMUL: fbin(z, n, w, w ? "MDBR" : "MEEBR"); return 1;
    case LT_IR_FDIV: fbin(z, n, w, w ? "DDBR" : "DEBR");  return 1;
    case LT_IR_FMIN: case LT_IR_FMAX: fmm(z, n, w);       return 1;
    case LT_IR_FMA:  fmad(z, n, w);                       return 1;
    default: break;
    }
    if (fsgn(z, n, w)) return 1;
    return fun1(z, n, w);
}

/* ---- Convert ---- */

static void clmp(lt_zmod_t *z, uint64_t v, int hi, int sg)
{
    uint32_t k = ++z->seq;

    fprintf(z->out, "         LG    R1,=XL8'%016llX'\n",
            (unsigned long long)v);
    fprintf(z->out, "         %-5s R0,R1\n", sg ? "CGR" : "CLGR");
    fprintf(z->out, "         BRC   %u,I%04uE\n", hi ? 12u : 10u, k);
    fprintf(z->out, "         LGR   R0,R1\n");
    fprintf(z->out, "I%04uE   DS    0H\n", k);
}

static void cvii(lt_zmod_t *z, const lt_bin_t *n, uint32_t sty)
{
    const char *s = sxr(lt_itbits(sty));
    const char *d = zxr(lt_itbits(n->ty));

    ld(z, "R0", n->a[1]);
    if (s != NULL && lt_itcls(sty) == LT_TC_SINT)
        fprintf(z->out, "         %-5s R0,R0\n", s);
    if (lt_itcls(n->ty) == LT_TC_PRED)
        fprintf(z->out, "         NG    R0,=XL8'0000000000000001'\n");
    else if (d != NULL)
        fprintf(z->out, "         %-5s R0,R0\n", d);
    st(z, "R0", n->a[0]);
}

static void cvif(lt_zmod_t *z, const lt_bin_t *n, uint32_t sty, int w)
{
    const char *s = sxr(lt_itbits(sty));

    ld(z, "R0", n->a[1]);
    if (s != NULL && lt_itcls(sty) == LT_TC_SINT)
        fprintf(z->out, "         %-5s R0,R0\n", s);
    fprintf(z->out, "         %-5s F0,R0\n", w ? "CDGBR" : "CEGBR");
    fprintf(z->out, "         LGDR  R0,F0\n");
    if (!w) fprintf(z->out, "         SRLG  R0,R0,32\n");
    st(z, "R0", n->a[0]);
}

static void cvfi(lt_zmod_t *z, const lt_bin_t *n, int w)
{
    uint32_t    dw = lt_itbits(n->ty);
    const char *d  = zxr(dw);
    uint32_t    k;

    fld(z, "F0", n->a[1], w);
    if (lt_itcls(n->ty) == LT_TC_SINT) {
        k = ++z->seq;
        fprintf(z->out, "         %-5s R0,5,F0\n", w ? "CGDBR" : "CGEBR");
        fprintf(z->out, "         %-5s F0,F0\n", w ? "CDBR" : "CEBR");
        fprintf(z->out, "         BRC   14,I%04uE\n", k);
        fprintf(z->out, "         LGHI  R0,0\n");
        fprintf(z->out, "I%04uE   DS    0H\n", k);
        if (dw < 64u) {
            clmp(z, 0u - (1ull << (dw - 1u)), 0, 1);
            clmp(z, (1ull << (dw - 1u)) - 1ull, 1, 1);
        }
    } else {
        fprintf(z->out, "         %-5s R0,5,F0,0\n", w ? "CLGDBR" : "CLGEBR");
        if (dw < 64u) clmp(z, (1ull << dw) - 1ull, 1, 0);
    }
    if (d != NULL) fprintf(z->out, "         %-5s R0,R0\n", d);
    st(z, "R0", n->a[0]);
}

static void cvff(lt_zmod_t *z, const lt_bin_t *n, int sw, int dw)
{
    if (sw == dw) {
        ld(z, "R0", n->a[1]);
        st(z, "R0", n->a[0]);
        return;
    }
    fld(z, "F2", n->a[1], sw);
    fprintf(z->out, "         %-5s F0,F2\n", dw ? "LDEBR" : "LEDBR");
    fout(z, "F0", n->a[0], dw);
}

static void cvtop(lt_zmod_t *z, const lt_bin_t *n)
{
    uint32_t sty = LT_CSTY(n->imm);
    int      sf = (lt_itcls(sty) == LT_TC_FLOAT);
    int      df = (lt_itcls(n->ty) == LT_TC_FLOAT);
    int      sw = fw(sty);
    int      dw = fw(n->ty);

    assert(z != NULL && n != NULL);
    assert(n->na >= 2u);

    if (sf && sw < 0) { notyp(z, n, sty);    return; }
    if (df && dw < 0) { notyp(z, n, n->ty); return; }
    if (lt_itbits(sty) == 0u || lt_itbits(n->ty) == 0u) { nope(z, n); return; }
    if (sf && df)   { cvff(z, n, sw, dw); return; }
    if (!sf && !df) { cvii(z, n, sty);     return; }
    if (!sf) {
        if (lt_itbits(sty) == 64u && lt_itcls(sty) != LT_TC_SINT) {
            notyp(z, n, sty);
            return;
        }
        cvif(z, n, sty, dw);
        return;
    }
    cvfi(z, n, sw);
}

/* ---- Compare, select and the branches ---- */

static const uint8_t ICC[LT_CM_COUNT] = {
    8u, 7u, 4u, 13u, 2u, 11u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u
};

static const uint8_t FCC[LT_CM_COUNT] = {
    8u, 6u, 4u, 12u, 2u, 10u, 9u, 7u, 5u, 13u, 3u, 11u, 14u, 1u
};

static void fcmp(lt_zmod_t *z, const lt_bin_t *n)
{
    uint32_t m = (uint32_t)n->imm;
    int      w = fw(n->ty);
    uint32_t k;

    if (m >= (uint32_t)LT_CM_COUNT) { nope(z, n);        return; }
    if (w < 0)                      { notyp(z, n, n->ty); return; }
    k = ++z->seq;
    fld(z, "F0", n->a[1], w);
    fld(z, "F2", n->a[2], w);
    fprintf(z->out, "         %-5s F0,F2\n", w ? "CDBR" : "CEBR");
    fprintf(z->out, "         LGHI  R0,1\n");
    fprintf(z->out, "         BRC   %u,I%04uE\n", (unsigned)FCC[m], k);
    fprintf(z->out, "         LGHI  R0,0\n");
    fprintf(z->out, "I%04uE   DS    0H\n", k);
    st(z, "R0", n->a[0]);
}

static void cmpop(lt_zmod_t *z, const lt_bin_t *n)
{
    lt_itcls_t  c = lt_itcls(n->ty);
    uint32_t    m = (uint32_t)n->imm;
    const char *s;
    uint32_t    k;

    if (c == LT_TC_FLOAT) { fcmp(z, n); return; }
    k = ++z->seq;
    if (m >= (uint32_t)LT_CM_COUNT || ICC[m] == 0u
        || (c != LT_TC_SINT && c != LT_TC_UINT && c != LT_TC_BITS)) {
        nope(z, n);
        return;
    }
    ld(z, "R0", n->a[1]);
    ld(z, "R1", n->a[2]);
    s = (c == LT_TC_SINT) ? sxr(lt_itbits(n->ty))
                          : zxr(lt_itbits(n->ty));
    if (s != NULL) {
        fprintf(z->out, "         %-5s R0,R0\n", s);
        fprintf(z->out, "         %-5s R1,R1\n", s);
    }
    fprintf(z->out, "         %-5s R0,R1\n", c == LT_TC_SINT ? "CGR" : "CLGR");
    fprintf(z->out, "         BRC   %u,I%04uT\n", (unsigned)ICC[m], k);
    fprintf(z->out, "         LGHI  R0,0\n");
    fprintf(z->out, "         BRC   15,I%04uE\n", k);
    fprintf(z->out, "I%04uT   DS    0H\n", k);
    fprintf(z->out, "         LGHI  R0,1\n");
    fprintf(z->out, "I%04uE   DS    0H\n", k);
    st(z, "R0", n->a[0]);
}

static void selop(lt_zmod_t *z, const lt_bin_t *n)
{
    uint32_t k = ++z->seq;

    ld(z, "R0", n->a[3]);
    fprintf(z->out, "         LTGR  R0,R0\n");
    fprintf(z->out, "         BRC   8,I%04uF\n", k);
    ld(z, "R0", n->a[1]);
    fprintf(z->out, "         BRC   15,I%04uE\n", k);
    fprintf(z->out, "I%04uF   DS    0H\n", k);
    ld(z, "R0", n->a[2]);
    fprintf(z->out, "I%04uE   DS    0H\n", k);
    st(z, "R0", n->a[0]);
}

static void done(lt_zmod_t *z)
{
    if (z->nbar != 0u) {
        fprintf(z->out, "         LGHI  R0,-1\n");
        fprintf(z->out, "         STG   R0,%u(,R12)\n", z->reso);
        fprintf(z->out, "         AGHI  R8,-1\n");
    }
    fprintf(z->out, "         BRCL  15,LEND\n");
}

static int ctl(lt_zmod_t *z, const lt_bin_t *n)
{
    switch (n->op) {
    case LT_IR_CMP:
        cmpop(z, n);
        return 1;
    case LT_IR_SEL:
        selop(z, n);
        return 1;
    case LT_IR_BNOT:
        ld(z, "R0", n->a[1]);
        if (lt_itcls(n->ty) == LT_TC_PRED) {
            fprintf(z->out, "         LGHI  R1,1\n");
        } else {
            fprintf(z->out, "         LGHI  R1,-1\n");
        }
        fprintf(z->out, "         XGR   R0,R1\n");
        if (lt_itcls(n->ty) != LT_TC_PRED && lt_itbits(n->ty) != 64u)
            fprintf(z->out, "         LLGFR R0,R0\n");
        st(z, "R0", n->a[0]);
        return 1;
    case LT_IR_INEG:
        ld(z, "R0", n->a[1]);
        fprintf(z->out, "         LCGR  R0,R0\n");
        if (lt_itbits(n->ty) != 64u) fprintf(z->out, "         LLGFR R0,R0\n");
        st(z, "R0", n->a[0]);
        return 1;
    case LT_IR_BR:
        fprintf(z->out, "         BRCL  15,LB%03d\n", n->a[0]);
        return 1;
    case LT_IR_BRC: case LT_IR_BRCU:
        ld(z, "R0", n->a[0]);
        fprintf(z->out, "         LTGR  R0,R0\n");
        fprintf(z->out, "         BRCL  7,LB%03d\n", n->a[1]);
        return 1;
    case LT_IR_EXIT: case LT_IR_RET:
        done(z);
        return 1;
    case LT_IR_TRAP:
        z->ntrap++;
        fprintf(z->out, "         BRCL  15,LTRAP\n");
        return 1;
    default:
        return 0;
    }
}

/* ---- EXEC ---- */

static void emask(lt_zmod_t *z, const lt_bin_t *n)
{
    uint32_t o;

    if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
        if (z->edep >= LT_Z_DEP) {
            z->nerr++;
            (void)LT_WHY(LT_W_BADEXEC, LT_EBAD, "push", n->line, z->edep, 0u);
            return;
        }
        o = z->execo + z->pitc * (1u + z->edep);
        fprintf(z->out, "         LG    R0,%u(,R12)\n", z->execo);
        fprintf(z->out, "         STG   R0,%u(,R12)\n", o);
        z->edep++;
        return;
    }
    if (n->op == (uint8_t)LT_IR_POPEXEC || n->op == (uint8_t)LT_IR_ELSEEXEC) {
        if (z->edep == 0u) {
            z->nerr++;
            (void)LT_WHY(LT_W_BADEXEC, LT_EBAD, "pop", n->line, 0u, 0u);
            return;
        }
        if (n->op == (uint8_t)LT_IR_POPEXEC) z->edep--;
        o = z->execo + z->pitc
          * (1u + z->edep - (n->op == LT_IR_POPEXEC ? 0u : 1u));
        if (n->op == (uint8_t)LT_IR_ELSEEXEC) {
            fprintf(z->out, "         LG    R0,%u(,R12)\n", z->execo);
            fprintf(z->out, "         LGHI  R1,1\n");
            fprintf(z->out, "         XGR   R0,R1\n");
            fprintf(z->out, "         NG    R0,%u(,R12)\n", o);
        } else {
            fprintf(z->out, "         LG    R0,%u(,R12)\n", o);
        }
        fprintf(z->out, "         STG   R0,%u(,R12)\n", z->execo);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ALLEXEC) {
        fprintf(z->out, "         LGHI  R0,1\n");
        fprintf(z->out, "         STG   R0,%u(,R12)\n", z->execo);
        return;
    }
    ld(z, "R0", n->a[0]);
    fprintf(z->out, "         LTGR  R0,R0\n");
    fprintf(z->out, "         LGHI  R0,1\n");
    fprintf(z->out, "         BRC   7,I%04uE\n", ++z->seq);
    fprintf(z->out, "         LGHI  R0,0\n");
    fprintf(z->out, "I%04uE   DS    0H\n", z->seq);
    fprintf(z->out, "         NG    R0,%u(,R12)\n", z->execo);
    fprintf(z->out, "         STG   R0,%u(,R12)\n", z->execo);
}

static void zfen(lt_zmod_t *z, const lt_bin_t *n)
{
    assert(z != NULL && n != NULL);
    assert(LT_MORD(n->imm) < (uint32_t)LT_MO_COUNT);

    if (LT_MORD(n->imm) != (uint32_t)LT_MO_SC) return;
    fprintf(z->out, "         BCR   14,0\n");    /* per zpop 5-139 */
}

/* ---- The barrier, and what a lane sees of the others ---- */

static void sync(lt_zmod_t *z, const lt_bin_t *n)
{
    if (z->kbar >= z->nbar) {
        z->nerr++;
        (void)LT_WHY(LT_W_TOOBAR, LT_EFULL, lt_irnm(n->op), n->line,
                     z->kbar + 1u, z->nbar);
        return;
    }
    z->kbar++;
    fprintf(z->out, "         LGHI  R0,%u\n", z->kbar);
    fprintf(z->out, "         STG   R0,%u(,R12)\n", z->reso);
    fprintf(z->out, "         BRCL  15,LEND\n");
    fprintf(z->out, "RS%03u    DS    0H\n", z->kbar);
}

static const char *wnm(uint32_t op)
{
    switch (op) {
    case LT_IR_READEXEC: return "EXE";
    case LT_IR_BALLOT:   return "BAL";
    case LT_IR_VANY:     return "ANY";
    case LT_IR_VALL:     return "ALL";
    case LT_IR_SHUFFLE:  case LT_IR_READLANE: return "SHF";
    case LT_IR_READFRST: return "FST";
    case LT_IR_REDADD:   return "ADD";
    case LT_IR_REDAND:   return "AND";
    case LT_IR_REDOR:    return "OR";
    case LT_IR_REDXOR:   return "XOR";
    case LT_IR_REDMIN:   return "MIN";
    default:             return "MAX";
    }
}

static void xlane(lt_zmod_t *z, const lt_bin_t *n)
{
    uint32_t w  = lt_itbits(n->ty);
    uint32_t la = (n->na > 2u) ? slot(z, n->a[2]) : 0u;

    if (n->op == (uint8_t)LT_IR_MATMUL || n->op == (uint8_t)LT_IR_FRAG) {
        z->nerr++;
        (void)LT_WHY(LT_W_NOMATRIX, LT_EHOLE, lt_irnm(n->op), n->line,
                     LT_MSHP(n->imm), 0u);
        return;
    }
    if (n->op == (uint8_t)LT_IR_LPERM) {
        z->nerr++;
        (void)LT_WHY(LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line,
                     LT_LPRM(n->imm), 0u);
        return;
    }
    if (n->op == (uint8_t)LT_IR_SHFLOWN) {
        z->nerr++;
        (void)LT_WHY(LT_W_NOOP, LT_EHOLE, lt_irnm(n->op), n->line, n->op, 0u);
        return;
    }
    if (!wok(z, n, lt_irnm(n->op))) return;
    if (w == 0u) w = 64u;
    if (z->nexec != 0u) {
        fprintf(z->out, "         LG    R0,%u(,R12)\n", z->execo);
        fprintf(z->out, "         STG   R0,%u(,R12)\n", z->xexo);
    }
    if (n->na > 1u) {
        ld(z, "R0", n->a[1]);
        fprintf(z->out, "         STG   R0,%u(,R12)\n", z->xsno);
    }
    sync(z, n);
    fprintf(z->out, "         LTZWOP OP=%s,SRC=%u,LAN=%u,WD=%u,SG=%u\n",
            wnm(n->op), z->xsno, la, w,
            (lt_itcls(n->ty) == LT_TC_SINT) ? 1u : 0u);
    st(z, "R3", n->a[0]);
    sync(z, n);
}

/* ---- Memory ---- */

static uint32_t mwide(uint32_t t)
{
    uint32_t w = lt_itbits(t);

    if (w >= 64u) return 8u;
    if (w <= 8u)  return 1u;
    return (w <= 16u) ? 2u : 4u;
}

static const char *mldop(uint32_t nb)
{
    if (nb == 1u) return "LLGC";
    if (nb == 2u) return "LLGH";
    return (nb == 4u) ? "LLGF" : "LG";
}

static const char *mstop(uint32_t nb)
{
    if (nb == 1u) return "STC";
    if (nb == 2u) return "STH";
    return (nb == 4u) ? "ST" : "STG";
}

static void mbase(lt_zmod_t *z, uint32_t op)
{
    if (op == (uint32_t)LT_IR_SLOAD || op == (uint32_t)LT_IR_SSTORE) {
        fprintf(z->out, "         LARL  R2,SMEM\n");
        fprintf(z->out, "         AGR   R1,R2\n");
        return;
    }
    if (op == (uint32_t)LT_IR_LLOAD || op == (uint32_t)LT_IR_LSTORE) {
        if (z->vmaj != 0u) {
            fprintf(z->out, "         LG    R2,%u(,R12)\n", z->lmbo);
        } else {
            fprintf(z->out, "         LGFI  R2,%u\n", z->lmo);
            fprintf(z->out, "         AGR   R2,R12\n");
        }
        fprintf(z->out, "         AGR   R1,R2\n");
    }
}

static int mem(lt_zmod_t *z, const lt_bin_t *n)
{
    uint32_t nb = mwide(n->ty);
    uint32_t k;

    switch (n->op) {
    case LT_IR_LOAD: case LT_IR_SLOAD: case LT_IR_LLOAD:
    case LT_IR_GLOAD:
        ld(z, "R1", n->a[1]);
        ld(z, "R0", n->a[2]);
        fprintf(z->out, "         AGR   R1,R0\n");
        mbase(z, n->op);
        k = gopen(z);
        fprintf(z->out, "         %-5s R0,0(,R1)\n", mldop(nb));
        if (lt_itcls(n->ty) == LT_TC_PRED)
            fprintf(z->out, "         NILL  R0,1\n");
        gshut(z, k);
        st(z, "R0", n->a[0]);
        return 1;
    case LT_IR_STORE: case LT_IR_SSTORE: case LT_IR_LSTORE:
    case LT_IR_GSTORE:
        ld(z, "R1", n->a[0]);
        ld(z, "R0", n->a[1]);
        fprintf(z->out, "         AGR   R1,R0\n");
        mbase(z, n->op);
        ld(z, "R0", n->a[2]);
        k = gopen(z);
        fprintf(z->out, "         %-5s R0,0(,R1)\n", mstop(nb));
        gshut(z, k);
        return 1;
    default:
        return 0;
    }
}

/* ---- The atomics, which are all one compare and swap loop ---- */

static void rmw(lt_zmod_t *z, const lt_bin_t *n, int w)
{
    uint32_t k;

    fprintf(z->out, "         %-5s R3,R0\n", w ? "LGR" : "LR");
    ld(z, "R4", n->a[3]);
    switch (n->op) {
    case LT_IR_ATOMADD: fprintf(z->out, "         %-5s R3,R4\n",
                                w ? "AGR" : "AR"); return;
    case LT_IR_ATOMAND: fprintf(z->out, "         %-5s R3,R4\n",
                                w ? "NGR" : "NR"); return;
    case LT_IR_ATOMOR:  fprintf(z->out, "         %-5s R3,R4\n",
                                w ? "OGR" : "OR"); return;
    case LT_IR_ATOMXOR: fprintf(z->out, "         %-5s R3,R4\n",
                                w ? "XGR" : "XR"); return;
    case LT_IR_ATOMXCH: fprintf(z->out, "         LGR   R3,R4\n"); return;
    default: break;
    }
    k = ++z->seq;
    wide(z, "R3", n->ty);
    wide(z, "R4", n->ty);
    fprintf(z->out, "         %-5s R3,R4\n",
            (lt_itcls(n->ty) == LT_TC_SINT) ? "CGR" : "CLGR");
    fprintf(z->out, "         BRC   %u,I%04uE\n",
            (n->op == (uint8_t)LT_IR_ATOMMIN) ? 12u : 10u, k);
    fprintf(z->out, "         LGR   R3,R4\n");
    fprintf(z->out, "I%04uE   DS    0H\n", k);
}

static void atom(lt_zmod_t *z, const lt_bin_t *n)
{
    uint32_t w = lt_itbits(n->ty);
    uint32_t k, g;

    if (lt_itcls(n->ty) == LT_TC_FLOAT || w < 32u) {
        notyp(z, n, n->ty);
        return;
    }
    ld(z, "R1", n->a[1]);
    ld(z, "R0", n->a[2]);
    fprintf(z->out, "         AGR   R1,R0\n");
    fprintf(z->out, "         LGR   R2,R1\n");
    g = gopen(z);
    if (n->op == (uint8_t)LT_IR_ATOMCAS) {
        ld(z, "R0", n->a[3]);
        ld(z, "R3", n->a[4]);
        fprintf(z->out, "         %-5s R0,R3,0(R2)\n", (w == 64u) ? "CSG" : "CS");
    } else {
        k = ++z->seq;
        fprintf(z->out, "         %-5s R0,0(,R2)\n", (w == 64u) ? "LG" : "L");
        fprintf(z->out, "I%04uT   DS    0H\n", k);
        rmw(z, n, w == 64u);
        fprintf(z->out, "         %-5s R0,R3,0(R2)\n", (w == 64u) ? "CSG" : "CS");
        fprintf(z->out, "         BRC   4,I%04uT\n", k);
    }
    if (w != 64u) fprintf(z->out, "         LLGFR R0,R0\n");
    gshut(z, g);
    st(z, "R0", n->a[0]);
}

/* ---- One operation ---- */

static int rndon(lt_zmod_t *z, const lt_bin_t *n)
{
    static const int BRM[LT_RM_COUNT] = { 0, 3, 2, 1 };

    assert(z != NULL && n != NULL);

    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return 0;
    if (LT_CRND(n->imm) >= (uint32_t)LT_RM_COUNT) return 0;
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) return 0;
    fprintf(z->out, "         SRNMB %d(0)\n", BRM[LT_CRND(n->imm)]);
    return 1;
}

static void sreg(lt_zmod_t *z, const lt_bin_t *n)
{
    if (n->imm == (int64_t)LT_SR_LANE) {
        if (!wok(z, n, lt_srnm((uint32_t)n->imm))) return;
        lane(z);
        if (z->wave < 64u)
            fprintf(z->out, "         NILL  R0,X'%04X'\n", z->wave - 1u);
    }
    else if (n->imm == (int64_t)LT_SR_LID_X) lane(z);
    else if (n->imm == (int64_t)LT_SR_LSZ_X)
        fprintf(z->out, "         LGHI  R0,%u\n", z->lanes);
    else if (n->imm == (int64_t)LT_SR_LSZ_Y
             || n->imm == (int64_t)LT_SR_LSZ_Z
             || n->imm == (int64_t)LT_SR_GSZ_X
             || n->imm == (int64_t)LT_SR_GSZ_Y
             || n->imm == (int64_t)LT_SR_GSZ_Z)
        fprintf(z->out, "         LGHI  R0,1\n");
    else if (n->imm == (int64_t)LT_SR_LMEM) {
        if (z->vmaj != 0u) {
            fprintf(z->out, "         LG    R0,%u(,R12)\n", z->lmbo);
        } else {
            fprintf(z->out, "         LGFI  R0,%u\n", z->lmo);
            fprintf(z->out, "         AGR   R0,R12\n");
        }
    }
    else if (n->imm == (int64_t)LT_SR_SMEM)
        fprintf(z->out, "         LARL  R0,SMEM\n");
    else if (n->imm == (int64_t)LT_SR_LID_Y
             || n->imm == (int64_t)LT_SR_LID_Z) {
        z->nerr++;
        (void)LT_WHY(LT_W_LANE1D, LT_EHOLE, lt_srnm((uint32_t)n->imm),
                     n->line, 0u, 0u);
        return;
    }
    else if (n->imm == (int64_t)LT_SR_GID_X
             || n->imm == (int64_t)LT_SR_GID_Y
             || n->imm == (int64_t)LT_SR_GID_Z
             || n->imm == (int64_t)LT_SR_STACK)
        fprintf(z->out, "         LGHI  R0,0\n");
    else { nope(z, n); return; }
    st(z, "R0", n->a[0]);
}

static void facc(lt_zmod_t *z, const lt_bin_t *n, int pre)
{
    uint32_t o = LT_MORD(n->imm);

    assert(z != NULL && n != NULL);
    assert(o < (uint32_t)LT_MO_COUNT);

    if (o == (uint32_t)LT_MO_WEAK || o == (uint32_t)LT_MO_RELAXED) return;
    if (pre != 0 && o == (uint32_t)LT_MO_ACQUIRE) return;
    if (pre == 0 && o == (uint32_t)LT_MO_RELEASE) return;
    zfen(z, n);
}

static void memo(lt_zmod_t *z, const lt_bin_t *n)
{
    assert(z != NULL && n != NULL);
    assert((lt_ir_ops[n->op].flags & LT_IF_MEMORD) != 0u);

    facc(z, n, 1);
    if (lt_ir_ops[n->op].cls == LT_IC_ATOM) atom(z, n);
    else                                    (void)mem(z, n);
    facc(z, n, 0);
}

static void one1(lt_zmod_t *z, const lt_bin_t *n)
{
    switch (n->op) {
    case LT_IR_NOP: case LT_IR_WAIT:
        return;
    case LT_IR_FENCE: zfen(z, n); return;
    case LT_IR_CONST:
        konst(z, n);
        return;
    case LT_IR_ARG:
        fprintf(z->out, "         LARL  R0,PBLK\n");
        st(z, "R0", n->a[0]);
        return;
    case LT_IR_CVT:
        cvtop(z, n);
        return;
    case LT_IR_SREG:
        sreg(z, n);
        return;
    case LT_IR_BAR:
        sync(z, n);
        return;
    case LT_IR_MOV:
        ld(z, "R0", n->a[1]);
        if (lt_itbits(n->ty) != 64u) fprintf(z->out, "         LLGFR R0,R0\n");
        st(z, "R0", n->a[0]);
        return;
    default:
        break;
    }
    if (lt_ir_ops[n->op].cls == LT_IC_LANE) { xlane(z, n); return; }
    if (lt_ir_ops[n->op].cls == LT_IC_EXEC) { emask(z, n); return; }
    if ((lt_ir_ops[n->op].flags & LT_IF_MEMORD) != 0u) { memo(z, n); return; }
    if (alu(z, n)) return;
    if (ctl(z, n)) return;
    if (flt(z, n)) return;
    nope(z, n);
}

static void one(lt_zmod_t *z, const lt_blk_t *b, const lt_bin_t *n)
{
    int rm;

    assert(z != NULL && b != NULL && n != NULL);

    rm = rndon(z, n);
    one1(z, n);
    if (rm) fprintf(z->out, "         SRNMB 0(0)\n");
}

/* ---- The whole program ---- */

void lt_zini(lt_zmod_t *z, FILE *out, uint32_t lanes, const lt_kprm_t *p)
{
    assert(z != NULL && out != NULL);
    assert(lanes > 0u && lanes <= LT_Z_LANES);

    memset(z, 0, sizeof *z);
    z->out   = out;
    z->lanes = lanes;
    z->prm   = p;
}

static uint32_t nbuf(const lt_zmod_t *z)
{
    assert(z != NULL);
    assert(z->prm == NULL || z->prm->n <= LT_MAX_KPRM);

    return z->prm == NULL ? 0u : lt_kbufs(z->prm);
}

static int usef(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins && i < LT_MAX_BINS; i++)
        if (lt_itcls(b->ins[i].ty) == LT_TC_FLOAT) return 1;
    return 0;
}

static int lanesk(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->nins <= LT_MAX_BINS);

    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];
        uint32_t        lo, hi;
        int32_t         l, t;

        if ((lt_ir_ops[n->op].flags & LT_IF_LABEL) == 0u || n->na == 0u)
            continue;
        l = n->a[n->na - 1u];
        if (l < 0 || (uint32_t)l >= b->nlbl) continue;
        t = b->lbl[l].at;
        if (t < 0) continue;
        lo = ((uint32_t)t < i) ? (uint32_t)t : i + 1u;
        hi = ((uint32_t)t < i) ? i : (uint32_t)t;
        for (uint32_t k = lo; k < hi && k < b->nins; k++)
            if (lt_ir_ops[b->ins[k].op].cls == LT_IC_LANE) return 1;
    }
    return 0;
}

static uint32_t vmajok(const lt_blk_t *b)
{
    assert(b != NULL);
    assert(b->wave <= 64u);

    if ((lt_copt() & LT_OF_VALMAJ) == 0u) return 0u;
    if (b->wave < 2u || b->wave > 64u)    return 0u;
    return ((b->wave & (b->wave - 1u)) == 0u) ? 1u : 0u;
}

static uint32_t log2of(uint32_t w)
{
    uint32_t k = 0u;

    assert(w != 0u && w <= 64u);
    assert((w & (w - 1u)) == 0u);

    for (uint32_t i = 0; i < 7u && (1u << i) < w; i++) k = i + 1u;
    return k;
}

static void frame(lt_zmod_t *z, const lt_blk_t *b)
{
    uint32_t s = b->nval + 4u;
    uint32_t w, lm, pr;

    assert(z != NULL && b != NULL);
    assert(b->nval <= LT_MAX_BVAL);

    z->vmaj = vmajok(b);
    w = (z->vmaj != 0u) ? b->wave : 1u;
    z->wlan = w;
    z->wsh  = log2of(w);
    z->pitc = (z->vmaj != 0u) ? 8u * w + Z_PAD : 8u;
    pr = z->pitc / w;
    lm = (b->lmem + 7u) & ~7u;
    z->lmsz = lm;
    z->lmbo = 0u;
    z->wave  = b->wave;
    z->smem  = b->smem;
    z->nbar  = 0u;
    z->nexec = 0u;
    z->nlan  = 0u;
    z->nbit  = 0u;
    for (uint32_t i = 0; i < b->nins; i++) {
        uint32_t op = b->ins[i].op;

        if (op == (uint32_t)LT_IR_BAR) z->nbar++;
        if (lt_ir_ops[op].cls == LT_IC_LANE) { z->nbar += 2u; z->nlan++; }
        if (lt_ir_ops[op].cls == LT_IC_EXEC) z->nexec++;
        if (op == (uint32_t)LT_IR_BBREV || op == (uint32_t)LT_IR_BPERM)
            z->nbit++;
    }
    if (z->vmaj != 0u && lm != 0u) { z->lmbo = s * z->pitc; s++; }
    z->reso  = s * z->pitc;    s++;
    z->execo = s * z->pitc;    s += 2u + LT_Z_DEP;
    z->xexo  = (s - 1u) * z->pitc;
    z->xsno  = s * z->pitc;    s++;
    z->lmo   = s * z->pitc;
    z->stride = s * pr + lm;
    z->lstp   = (z->vmaj != 0u) ? 8u : z->stride;
}

static void pfrm(lt_zmod_t *z)
{
    assert(z != NULL);
    assert(z->wlan != 0u && z->stride != 0u);

    if (z->vmaj == 0u) {
        fprintf(z->out, "         LGFI  R2,%u\n", z->stride);
        fprintf(z->out, "         MSGR  R2,R11\n");
        fprintf(z->out, "         LARL  R12,VALS\n");
        fprintf(z->out, "         AGR   R12,R2\n");
        return;
    }
    fprintf(z->out, "         SRLG  R2,R11,%u\n", z->wsh);
    fprintf(z->out, "         SLLG  R2,R2,%u\n", z->wsh);
    fprintf(z->out, "         LGR   R3,R11\n");
    fprintf(z->out, "         SGR   R3,R2\n");
    fprintf(z->out, "         LGFI  R4,%u\n", z->stride);
    fprintf(z->out, "         MSGR  R2,R4\n");
    fprintf(z->out, "         LARL  R12,VALS\n");
    fprintf(z->out, "         AGR   R12,R2\n");
    if (z->lmbo != 0u) {
        fprintf(z->out, "         LGFI  R4,%u\n", z->lmsz);
        fprintf(z->out, "         LGR   R2,R3\n");
        fprintf(z->out, "         MSGR  R2,R4\n");
        fprintf(z->out, "         AGR   R2,R12\n");
        fprintf(z->out, "         AGFI  R2,%u\n", z->lmo);
    }
    fprintf(z->out, "         SLLG  R3,R3,3\n");
    fprintf(z->out, "         AGR   R12,R3\n");
    if (z->lmbo != 0u)
        fprintf(z->out, "         STG   R2,%u(,R12)\n", z->lmbo);
}

static void seat(lt_zmod_t *z)
{
    uint32_t j = 0u;

    assert(z != NULL);
    assert(z->prm != NULL);

    fprintf(z->out, "         LARL  R9,PBLK\n");
    for (uint32_t k = 0; k < z->prm->n && k < LT_MAX_KPRM; k++) {
        const lt_karg_t *a = &z->prm->a[k];
        int              w = (a->kind == LT_KK_PTR)
                          || (a->kind == LT_KK_WORD && a->siz == 8u);

        if (w) {
            fprintf(z->out, "         LARL  R10,BUFS\n");
            if (j != 0u)
                fprintf(z->out, "         AGHI  R10,%u\n", j * LT_Z_WORDS * 4u);
            fprintf(z->out, "         STG   R10,%u(,R9)\n", a->off);
            j++;
            continue;
        }
        if (a->kind == LT_KK_HID) {
            z->nerr++;
            (void)LT_WHY(LT_W_PRMHIDE, LT_EHOLE, NULL, k, a->off, a->siz);
            continue;
        }
        if (a->siz != 4u && a->siz != 8u) {
            z->nerr++;
            (void)LT_WHY(LT_W_PRMKIND, LT_EHOLE, NULL, k, a->siz, 4u);
            continue;
        }
        fprintf(z->out, "         LGHI  R10,%u\n", LT_K_VALUE);
        fprintf(z->out, "         %-5s R10,%u(,R9)\n",
                a->siz == 8u ? "STG" : "ST", a->off);
    }
}

static void wipe(lt_zmod_t *z)
{
    if (z->nbar == 0u && z->nexec == 0u) return;
    fprintf(z->out, "         LGHI  R11,0\n");
    fprintf(z->out, "LINI     DS    0H\n");
    pfrm(z);
    fprintf(z->out, "         LGHI  R0,0\n");
    fprintf(z->out, "         STG   R0,%u(,R12)\n", z->reso);
    fprintf(z->out, "         LGHI  R0,1\n");
    fprintf(z->out, "         STG   R0,%u(,R12)\n", z->execo);
    fprintf(z->out, "         STG   R0,%u(,R12)\n", z->xexo);
    fprintf(z->out, "         AGHI  R11,1\n");
    fprintf(z->out, "         CGHI  R11,%u\n", z->lanes);
    fprintf(z->out, "         BRC   4,LINI\n");
}

static void head(lt_zmod_t *z, const char *name, int fp)
{
    fprintf(z->out, "*%s\n", "===============================================");
    fprintf(z->out, "*  Emitted by Latimer from a compiled GPU kernel.\n");
    fprintf(z->out, "*  Do not edit. The interesting file is the cubin.\n");
    fprintf(z->out, "*%s\n", "===============================================");
    fprintf(z->out, "%-8s LTZENTR\n", "LTZK");
    if (fp) {
        fprintf(z->out, "         LGHI  R0,0\n");
        fprintf(z->out, "         SFPC  R0\n");
    }
    if (z->prm != NULL) seat(z);
    wipe(z);
    if (z->nbar != 0u) {
        fprintf(z->out, "         LGHI  R8,%u\n", z->lanes);
        fprintf(z->out, "SWEEP    DS    0H\n");
    }
    fprintf(z->out, "         LGHI  R11,0\n");
    fprintf(z->out, "LANE     DS    0H\n");
    pfrm(z);
    for (uint32_t k = 1; k <= z->nbar; k++) {
        if (k == 1u) {
            fprintf(z->out, "         LG    R0,%u(,R12)\n", z->reso);
            fprintf(z->out, "         LTGR  R0,R0\n");
            fprintf(z->out, "         BRC   8,LBODY\n");
            fprintf(z->out, "         BRCL  4,LEND\n");
        }
        fprintf(z->out, "         CGHI  R0,%u\n", k);
        fprintf(z->out, "         BRCL  8,RS%03u\n", k);
    }
    if (z->nbar != 0u) {
        fprintf(z->out, "         BRCL  15,LEND\n");
        fprintf(z->out, "LBODY    DS    0H\n");
    }
    (void)name;
}

static void tail(lt_zmod_t *z)
{
    uint32_t n = nbuf(z) * LT_Z_WORDS;

    fprintf(z->out, "LEND     DS    0H\n");
    fprintf(z->out, "         AGHI  R11,1\n");
    fprintf(z->out, "         CGHI  R11,%u\n", z->lanes);
    fprintf(z->out, "         BRCL  4,LANE\n");
    if (z->nbar != 0u) {
        fprintf(z->out, "         LTGR  R8,R8\n");
        fprintf(z->out, "         BRCL  7,SWEEP\n");
    }
    fprintf(z->out, "         LGHI  R9,0\n");
    if (n != 0u) {
        fprintf(z->out, "         LGHI  R11,0\n");
        fprintf(z->out, "CHK      DS    0H\n");
        fprintf(z->out, "         LGR   R1,R11\n");
        fprintf(z->out, "         SLLG  R1,R1,2\n");
        fprintf(z->out, "         LARL  R10,BUFS\n");
        fprintf(z->out, "         L     R2,0(R1,R10)\n");
        fprintf(z->out, "         LARL  R10,SEEDC\n");
        fprintf(z->out, "         C     R2,0(R1,R10)\n");
        fprintf(z->out, "         BRC   8,CHKOK\n");
        fprintf(z->out, "         AHI   R9,1\n");
        fprintf(z->out, "CHKOK    DS    0H\n");
        fprintf(z->out, "         AGHI  R11,1\n");
        fprintf(z->out, "         CGHI  R11,%u\n", n);
        fprintf(z->out, "         BRC   4,CHK\n");
    }
    fprintf(z->out, "         LTR   R9,R9\n");
    fprintf(z->out, "         BRC   8,ZQUIET\n");
    fprintf(z->out, "         LTZWTO 'a cubin ran on a mainframe'\n");
    fprintf(z->out, "         BRC   15,ZOUT\n");
    fprintf(z->out, "ZQUIET   DS    0H\n");
    fprintf(z->out, "         LTZWTO 'the kernel wrote nothing'\n");
    fprintf(z->out, "ZOUT     DS    0H\n");
    fprintf(z->out, "         LTZEXIT\n");
    if (z->ntrap == 0u) return;
    fprintf(z->out, "LTRAP    DS    0H\n");
    fprintf(z->out, "         LTZWTO 'the kernel trapped'\n");
    fprintf(z->out, "         LTZEXIT RC=12\n");
}

static void bufs(lt_zmod_t *z, const char *lbl)
{
    uint32_t n = nbuf(z);

    assert(z != NULL && lbl != NULL);
    assert(n <= LT_MAX_KPRM);

    for (uint32_t j = 0; j < n; j++) {
        for (uint32_t i = 0; i < z->lanes; i++)
            fprintf(z->out, "%-8s DC    F'%u'\n",
                    (j == 0u && i == 0u) ? lbl : "", i * (2u * j + 3u) + j);
        fprintf(z->out, "         DC    %uF'0'\n", LT_Z_WORDS - z->lanes);
    }
}

static void store(lt_zmod_t *z)
{
    uint32_t sz = (z->prm == NULL) ? 0u : z->prm->size;

    for (uint32_t i = 0; i < 16u; i++)
        fprintf(z->out, "R%-7u EQU   %u\n", i, i);
    for (uint32_t i = 0; i < 3u; i++)
        fprintf(z->out, "F%-7u EQU   %u\n", i * 2u, i * 2u);
    fprintf(z->out, "         LTORG\n");
    fprintf(z->out, "VALS     DS    %uD\n",
            (z->stride * (((z->lanes + z->wlan - 1u) / z->wlan) * z->wlan)
             + 7u) / 8u);
    fprintf(z->out, "SMEM     DS    %uD\n", (z->smem + 7u) / 8u + 1u);
    fprintf(z->out, "PBLK     DS    %uD\n", (sz + 7u) / 8u + 1u);
    bufs(z, "BUFS");
    bufs(z, "SEEDC");
    if (z->nlan != 0u)
        fprintf(z->out,
                "         LTZWAVE STR=%u,NL=%u,WID=%u,EXE=%u,LST=%u,"
                "BASE=VALS\n",
                z->stride, z->lanes, z->wave, z->xexo, z->lstp);
    if (z->nbit != 0u) fprintf(z->out, "         LTZBITS\n");
    fprintf(z->out, "         END\n");
}

lt_res_t lt_zemit(lt_zmod_t *z, const lt_blk_t *b, const char *name)
{
    assert(z != NULL && b != NULL && name != NULL);
    assert(b->nins <= LT_MAX_BINS);

    if (lt_bdef(b) != LT_OK) return LT_EHOLE;
    if (lanesk(b)) return LT_WHY(LT_W_LANEDIV, LT_EHOLE, name, 0u, 0u, 0u);
    frame(z, b);
    if (z->nbar > LT_Z_BAR)
        return LT_WHY(LT_W_TOOBAR, LT_EFULL, name, 0u, z->nbar, LT_Z_BAR);
    if (nbuf(z) * LT_Z_WORDS * 4u > 32767u)
        return LT_WHY(LT_W_PRMFULL, LT_EFULL, name, 0u, nbuf(z),
                      32767u / (LT_Z_WORDS * 4u));
    head(z, name, usef(b));
    for (uint32_t i = 0; i < b->nins; i++) {
        for (uint32_t k = 0; k < b->nlbl; k++)
            if (b->lbl[k].at >= 0 && (uint32_t)b->lbl[k].at == i)
                fprintf(z->out, "LB%03u    DS    0H\n", k);
        one(z, b, &b->ins[i]);
    }
    for (uint32_t k = 0; k < b->nlbl; k++)
        if (b->lbl[k].at >= 0 && (uint32_t)b->lbl[k].at >= b->nins)
            fprintf(z->out, "LB%03u    DS    0H\n", k);
    done(z);
    tail(z);
    store(z);
    if (z->edep != 0u)
        return LT_WHY(LT_W_EXECBAL, LT_EBAD, name, 0u, z->edep, 0u);
    if (z->kbar != z->nbar)
        return LT_WHY(LT_W_TOOBAR, LT_EBAD, name, 0u, z->kbar, z->nbar);
    return z->nerr == 0u ? LT_OK : LT_EHOLE;
}
