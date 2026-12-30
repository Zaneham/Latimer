/*
 * lt_ivm.c — deterministic pure-C99 Lingua IR virtual machine.
 *
 * Steps lanes in deterministic order across barriers and cross-lane waves,
 * sharing lt_lane, lt_mmul, lt_frag, and lt_soft with the native emitters.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_ivm.h"
#include "lt_lane.h"
#include "lt_soft.h"
#include "lt_obs.h"
#include "lt_dbg.h"
#include "lt_why.h"
#include <math.h>
#include <string.h>
#include <assert.h>

/* ---- Static scratch and per-lane execution state ---- */

static uint64_t SLAB[LT_MAX_ISLB / 8u];
static uint64_t ACCF[LT_MAX_XACC / 8u];

/*
 * ivst_t — transient per-work-group execution state for up to LT_MAX_ILAN lanes.
 *
 * @pc:   next instruction index for each lane.
 * @done: 1 when the lane has retired, 0 while still active in the group.
 * @rel:  1 when the lane was released past the sync point it is parked at.
 * @sl:   the line each lane started the current step on.
 * @edep: current structured exec-mask stack depth for each lane.
 * @estk: saved parent exec-mask values per lane and depth.
 * @cdep: current intra-block call return-stack depth for each lane.
 * @cstk: saved return instruction indices per lane and call depth.
 * @nlan: total active lane count in the current work-group.
 * @smem: base address of shared memory inside the slab.
 * @bud:  remaining lt_dbg step budget (or INT64_MAX when unarmed).
 * @stop: 1 when debugger budget or memory fence halted execution early.
 * @ sln: lane index that triggered the debugger or fence stop.
 * @spc:  instruction index that triggered the debugger or fence stop.
 * @wild: 1 when halt was caused by an out-of-bounds fence violation.
 */
typedef struct {
    uint32_t pc[LT_MAX_ILAN];
    uint8_t  done[LT_MAX_ILAN];
    uint8_t  rel[LT_MAX_ILAN];
    uint32_t sl[LT_MAX_ILAN];
    uint8_t  edep[LT_MAX_ILAN];
    uint8_t  estk[LT_MAX_ILAN][LT_MAX_IDEP];
    uint8_t  cdep[LT_MAX_ILAN];
    uint32_t cstk[LT_MAX_ILAN][LT_MAX_ICDP];
    uint32_t nlan;
    uint64_t smem;
    int64_t  bud;
    int      stop;
    uint32_t sln;
    uint32_t spc;
    int      wild;
} ivst_t;

static ivst_t ST;

static lt_ivjr_t JR[LT_MAX_IVJ];
static uint32_t  JN;
static int       JON;

static void
jrec(uint32_t lane, uint64_t ad, uint32_t nb, uint32_t wr, uint32_t shr)
{
    assert(nb <= 8u);
    assert(wr <= 2u);

    if (!JON || JN >= LT_MAX_IVJ) return;
    JR[JN].ad   = ad;
    JR[JN].lane = lane;
    JR[JN].nb   = (uint8_t)nb;
    JR[JN].wr   = (uint8_t)wr;
    JR[JN].shr  = (uint8_t)shr;
    JN++;
}

/* ---- Width and bit-pattern helpers ---- */

/*
 * tmsk — compute the unsigned bitmask for a Lingua bit width.
 *
 * @w: bit width in [1, 64].
 * Returns a mask with the low @w bits set to 1.
 */
static uint64_t
tmsk(uint32_t w)
{
    assert(w != 0u);
    assert(w <= 64u);

    return (w >= 64u) ? ~0ull : ((1ull << w) - 1ull);
}

/*
 * sextw — sign-extend a @w-bit unsigned bit pattern to 64 bits.
 *
 * @v: raw value whose low @w bits hold the two's-complement operand.
 * @w: bit width in [1, 64].
 * Returns the sign-extended 64-bit unsigned representation.
 */
static uint64_t
sextw(uint64_t v, uint32_t w)
{
    uint64_t m = tmsk(w);
    uint64_t s = 1ull << (w - 1u);

    assert(w != 0u);
    assert(w <= 64u);

    return ((v & m) ^ s) - s;
}

/*
 * normv — normalize a 64-bit slot value to the canonical width of @ty.
 *
 * @v:  unmasked 64-bit value.
 * @ty: Lingua IR type identifier.
 * Returns sign-extended bits for LT_TC_SINT or zero-extended bits otherwise.
 */
static uint64_t
normv(uint64_t v, uint32_t ty)
{
    uint32_t w = lt_itbits(ty);

    assert(ty < (uint32_t)LT_IT_COUNT);
    assert(w != 0u && w <= 64u);

    if (w >= 64u) return v;
    if (lt_itcls(ty) == LT_TC_SINT) return sextw(v, w);
    return v & tmsk(w);
}

/*
 * u2f32 — reinterpret a 32-bit unsigned integer as IEEE binary32.
 *
 * @u: raw 32-bit IEEE-754 pattern.
 * Returns the corresponding float value.
 */
static float
u2f32(uint32_t u)
{
    union { uint32_t u; float f; } c;

    assert(sizeof c.u == sizeof c.f);
    assert(sizeof c.u == 4u);

    c.u = u;
    return c.f;
}

/*
 * f322u — reinterpret an IEEE binary32 float as a 32-bit unsigned integer.
 *
 * @f: float value to pack.
 * Returns the raw 32-bit IEEE-754 bit pattern widened to uint64_t.
 */
static uint64_t
f322u(float f)
{
    union { uint32_t u; float f; } c;

    assert(sizeof c.u == sizeof c.f);
    assert(sizeof c.f == 4u);

    c.f = f;
    return (uint64_t)c.u;
}

/*
 * u2f64 — reinterpret a 64-bit unsigned integer as IEEE binary64.
 *
 * @u: raw 64-bit IEEE-754 pattern.
 * Returns the corresponding double value.
 */
static double
u2f64(uint64_t u)
{
    union { uint64_t u; double d; } c;

    assert(sizeof c.u == sizeof c.d);
    assert(sizeof c.d == 8u);

    c.u = u;
    return c.d;
}

/*
 * f642u — reinterpret an IEEE binary64 double as a 64-bit unsigned integer.
 *
 * @d: double value to pack.
 * Returns the raw 64-bit IEEE-754 bit pattern.
 */
static uint64_t
f642u(double d)
{
    union { uint64_t u; double d; } c;

    assert(sizeof c.u == sizeof c.d);
    assert(sizeof c.d == 8u);

    c.d = d;
    return c.u;
}

/* ---- Half-precision (f16 and bf16) exact RNE conversions ---- */

/*
 * h16f — widen an IEEE binary16 bit pattern to binary32.
 *
 * @v: 16-bit half-precision bit pattern in the low bits of @v.
 * Returns the exact float value (preserving NaN class and sign).
 */
static float
h16f(uint64_t v)
{
    uint32_t s = (uint32_t)((v >> 15) & 1u);
    uint32_t e = (uint32_t)((v >> 10) & 0x1Fu);
    uint32_t m = (uint32_t)(v & 0x3FFu);
    uint32_t k = 0u;

    assert((v >> 16) == 0u);
    assert(e <= 31u);

    if (e == 31u) return u2f32((s << 31) | 0x7F800000u | (m << 13));
    if (e != 0u)  return u2f32((s << 31) | ((e + 112u) << 23) | (m << 13));
    if (m == 0u)  return u2f32(s << 31);
    while ((m & 0x400u) == 0u) { m <<= 1; k++; }
    return u2f32((s << 31) | ((113u - k) << 23) | ((m & 0x3FFu) << 13));
}

/*
 * f2h16 — round a binary32 float to IEEE binary16 under round-to-nearest-even.
 *
 * @f: float operand to narrow.
 * Returns the 16-bit binary16 bit pattern (canonical 0x7E00 on NaN).
 */
static uint64_t
f2h16(float f)
{
    uint32_t u = (uint32_t)f322u(f);
    uint32_t s = (u >> 16) & 0x8000u;
    uint32_t e = (u >> 23) & 0xFFu;
    uint32_t m = u & 0x7FFFFFu;

    assert(s == 0u || s == 0x8000u);
    assert(e <= 0xFFu);

    if (e == 0xFFu) return (uint64_t)(s | 0x7C00u);
    if (e > 142u)   return (uint64_t)(s | 0x7C00u);
    if (e < 102u)   return (uint64_t)s;
    if (e < 113u) {
        uint32_t sh = 126u - e;
        uint32_t sig = m | 0x800000u;
        uint32_t rbit = 1u << (sh - 1u);
        uint32_t q = sig >> sh;
        uint32_t rem = sig & ((1u << sh) - 1u);

        if (rem > rbit || (rem == rbit && (q & 1u) != 0u)) q++;
        return (uint64_t)(s | q);
    }
    {
        uint32_t q = ((e - 112u) << 10) | (m >> 13);
        uint32_t rem = m & 0x1FFFu;

        if (rem > 0x1000u || (rem == 0x1000u && (q & 1u) != 0u)) q++;
        return (uint64_t)(s | q);
    }
}

/*
 * f2bf16 — round a binary32 float to bfloat16 under round-to-nearest-even.
 *
 * @f: float operand to narrow.
 * Returns the 16-bit bf16 bit pattern (canonical 0x7FC0 on NaN).
 */
static uint64_t
f2bf16(float f)
{
    uint32_t u = (uint32_t)f322u(f);

    assert(sizeof f == 4u);
    assert(f == f);

    u += 0x7FFFu + ((u >> 16) & 1u);
    return (uint64_t)(u >> 16);
}

/*
 * as_f64 — decode a slot bit pattern of floating-point type @ty to double.
 *
 * @v:  raw 64-bit slot value.
 * @ty: floating-point Lingua type (f16, bf16, f32, or f64).
 * Returns the exact widened double value.
 */
static double
as_f64(uint64_t v, uint32_t ty)
{
    assert(lt_itcls(ty) == LT_TC_FLOAT);
    assert(ty < (uint32_t)LT_IT_COUNT);

    if (ty == (uint32_t)LT_IT_F64)  return u2f64(v);
    if (ty == (uint32_t)LT_IT_F32)  return (double)u2f32((uint32_t)v);
    if (ty == (uint32_t)LT_IT_F16)  return (double)h16f(v & 0xFFFFu);
    return (double)u2f32((uint32_t)(v & 0xFFFFu) << 16);
}

/*
 * pk_flt — pack a double result into canonical bits for float type @ty.
 *
 * @d:  numeric result in double precision.
 * @ty: target Lingua float type (f16, bf16, f32, or f64).
 * Returns canonical quiet-NaN bits if @d is NaN, else rounded @ty bits.
 */
static uint64_t
pk_flt(double d, uint32_t ty)
{
    assert(lt_itcls(ty) == LT_TC_FLOAT);
    assert(ty < (uint32_t)LT_IT_COUNT);

    if (d != d) {
        if (ty == (uint32_t)LT_IT_F64)  return 0x7FF8000000000000ull;
        if (ty == (uint32_t)LT_IT_F32)  return 0x7FC00000ull;
        if (ty == (uint32_t)LT_IT_F16)  return 0x7E00ull;
        return 0x7FC0ull;
    }
    if (ty == (uint32_t)LT_IT_F64)  return f642u(d);
    if (ty == (uint32_t)LT_IT_F32)  return f322u((float)d);
    if (ty == (uint32_t)LT_IT_F16)  return f2h16((float)d);
    return f2bf16((float)d);
}

/* ---- Slab slot and execution-mask access ---- */

/*
 * lbase — compute the byte address of lane @lane's frame inside @l->slab.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor with non-zero slab pointer.
 * @lane: linear lane index within the work-group.
 * Returns the 64-bit host pointer value for the start of lane @lane's frame.
 */
static uint64_t
lbase(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane)
{
    assert(m != NULL && l != NULL);
    assert(l->slab != 0u);

    return l->slab + (uint64_t)lane * (uint64_t)m->stride;
}

/*
 * rdsl — read a 64-bit word at byte offset @off inside lane @lane's frame.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index.
 * @off:  byte offset within the lane's stride.
 * Returns the 64-bit unsigned integer stored at that slot.
 */
static uint64_t
rdsl(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane, uint32_t off)
{
    uint64_t v = 0u;

    assert(m != NULL && l != NULL);
    assert(off + 8u <= m->stride);

    memcpy(&v, (const void *)(uintptr_t)(lbase(m, l, lane) + off), 8u);
    return v;
}

/*
 * wrsl — write a 64-bit word at byte offset @off inside lane @lane's frame.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index.
 * @off:  byte offset within the lane's stride.
 * @v:    64-bit value to store.
 */
static void
wrsl(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane, uint32_t off,
     uint64_t v)
{
    assert(m != NULL && l != NULL);
    assert(off + 8u <= m->stride);

    memcpy((void *)(uintptr_t)(lbase(m, l, lane) + off), &v, 8u);
}

/*
 * rdv — read SSA value @v for lane @lane.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index.
 * @v:    SSA value index in [0, m->nval).
 * Returns the 64-bit slot contents.
 */
static uint64_t
rdv(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane, int32_t v)
{
    assert(m != NULL && l != NULL);
    assert(v >= 0 && (uint32_t)v < m->nval);

    return rdsl(m, l, lane, (uint32_t)v * 8u);
}

/*
 * wrv — conditionally write normalized @val to SSA slot @v if lane is active.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index.
 * @v:    SSA destination value index.
 * @ty:   Lingua type used for width normalization.
 * @val:  computed result value.
 */
static void
wrv(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane, int32_t v,
    uint32_t ty, uint64_t val)
{
    uint64_t u;

    assert(m != NULL && l != NULL);
    assert(v >= 0 && (uint32_t)v < m->nval);

    if (rdsl(m, l, lane, m->xexo) == 0u) return;
    u = normv(val, ty);
    wrsl(m, l, lane, (uint32_t)v * 8u, u);
}

/* ---- Memory safety fence check ---- */

/*
 * fncok — check whether host memory range [@ad, @ad + @nb) passes active fences.
 *
 * @l:    active launch descriptor holding fence bounds flo/fhi.
 * @lane: linear lane index performing the memory access.
 * @pc:   instruction index performing the memory access.
 * @ad:   starting byte address of the access.
 * @nb:   access byte width (1, 2, 4, or 8).
 * Returns 1 when permitted (or fences unarmed), 0 on fence violation.
 */
static int
fncok(const lt_lnch_t *l, uint32_t lane, uint32_t pc, uint64_t ad, uint32_t nb)
{
    assert(l != NULL);
    assert(nb != 0u && nb <= 8u);

    if (ad == 0u) {
        ST.stop = 1;
        ST.wild = 1;
        ST.sln  = lane;
        ST.spc  = pc;
        return 0;
    }
    if (l->fhi[0] == 0u) return 1;
    for (uint32_t k = 0u; k < LT_MAX_XFEN; k++) {
        if (l->fhi[k] == 0u) continue;
        if (ad >= l->flo[k] && ad <= l->fhi[k] && l->fhi[k] - ad >= nb)
            return 1;
    }
    ST.stop = 1;
    ST.wild = 1;
    ST.sln  = lane;
    ST.spc  = pc;
    return 0;
}

/* ---- Scalar ALU, bitwise, float, comparison, and conversion helpers ---- */

/*
 * ialu — evaluate integer arithmetic and min/max operations.
 *
 * @op: Lingua integer opcode.
 * @ty: operand/result Lingua type.
 * @a:  first source operand bits.
 * @b:  second source operand bits (unused for LT_IR_INEG).
 * Returns the unmasked 64-bit integer result.
 */
static uint64_t
ialu(uint32_t op, uint32_t ty, uint64_t a, uint64_t b)
{
    uint32_t w  = lt_itbits(ty);
    int      sg = (lt_itcls(ty) == LT_TC_SINT);
    uint64_t ua = a & tmsk(w), ub = b & tmsk(w);
    int64_t  sa = (int64_t)sextw(ua, w), sb = (int64_t)sextw(ub, w);

    assert(w != 0u && w <= 64u);
    assert(ty < (uint32_t)LT_IT_COUNT);

    switch (op) {
    case LT_IR_IADD: return ua + ub;
    case LT_IR_ISUB: return ua - ub;
    case LT_IR_IMUL: return ua * ub;
    case LT_IR_INEG: return 0ull - ua;
    case LT_IR_IMIN: return sg ? (uint64_t)(sa < sb ? sa : sb) : (ua < ub ? ua : ub);
    case LT_IR_IMAX: return sg ? (uint64_t)(sa > sb ? sa : sb) : (ua > ub ? ua : ub);
    case LT_IR_IDIV:
        if (ub == 0u) return 0u;
        if (sg && sa == (-9223372036854775807ll - 1ll) && sb == -1ll)
            return (uint64_t)sa;
        return sg ? (uint64_t)(sa / sb) : (ua / ub);
    default:
        if (ub == 0u) return 0u;
        if (sg && sa == (-9223372036854775807ll - 1ll) && sb == -1ll)
            return 0u;
        return sg ? (uint64_t)(sa % sb) : (ua % ub);
    }
}

/*
 * imulh — compute the high half of a 32-bit or 64-bit integer product.
 *
 * @ty: 32-bit or 64-bit integer type.
 * @a:  first multiplicand bits.
 * @b:  second multiplicand bits.
 * Returns the upper 32 or 64 bits of @a * @b.
 */
static uint64_t
imulh(uint32_t ty, uint64_t a, uint64_t b)
{
    int sg = (lt_itcls(ty) == LT_TC_SINT);

    assert(lt_itbits(ty) == 32u || lt_itbits(ty) == 64u);
    assert(ty < (uint32_t)LT_IT_COUNT);

    if (lt_itbits(ty) == 32u) {
        if (sg) {
            int64_t p = (int64_t)(int32_t)(uint32_t)a
                      * (int64_t)(int32_t)(uint32_t)b;
            return (uint64_t)p >> 32;
        }
        return ((a & 0xFFFFFFFFull) * (b & 0xFFFFFFFFull)) >> 32;
    }
    {
        uint64_t al = a & 0xFFFFFFFFull, ah = a >> 32;
        uint64_t bl = b & 0xFFFFFFFFull, bh = b >> 32;
        uint64_t p0 = al * bl, p1 = al * bh, p2 = ah * bl, p3 = ah * bh;
        uint64_t cy = ((p0 >> 32) + (p1 & 0xFFFFFFFFull)
                       + (p2 & 0xFFFFFFFFull)) >> 32;
        uint64_t hi = p3 + (p1 >> 32) + (p2 >> 32) + cy;

        if (sg) {
            if ((a >> 63) != 0u) hi -= b;
            if ((b >> 63) != 0u) hi -= a;
        }
        return hi;
    }
}

/*
 * balu — evaluate bitwise logic, shifts, popcount, clz, and bit-reverse.
 *
 * @op: Lingua bitwise opcode.
 * @ty: operand Lingua type defining the operation bit width.
 * @a:  first source operand bits.
 * @b:  second source operand bits (shift count or mask).
 * Returns the bitwise result over width lt_itbits(@ty).
 */
static uint64_t
balu(uint32_t op, uint32_t ty, uint64_t a, uint64_t b)
{
    uint32_t w  = lt_itbits(ty);
    uint64_t m  = tmsk(w);
    uint64_t ua = a & m, ub = b & m, r = 0u;
    uint32_t c  = 0u;

    assert(ty < (uint32_t)LT_IT_COUNT);
    assert(w != 0u && w <= 64u);

    switch (op) {
    case LT_IR_BAND: return ua & ub;
    case LT_IR_BOR:  return ua | ub;
    case LT_IR_BXOR: return ua ^ ub;
    case LT_IR_BNOT: return ~ua & m;
    case LT_IR_BSHL: return (ua << (ub % w)) & m;
    case LT_IR_BSHR: return (ua >> (ub % w)) & m;
    case LT_IR_BSAR: return (uint64_t)((int64_t)sextw(ua, w) >> (ub % w)) & m;
    case LT_IR_BPOPC:
        for (uint32_t k = 0u; k < w; k++) r += (ua >> k) & 1ull;
        break;
    case LT_IR_BCLZ:
        for (; c < w; c++) {
            if (((ua >> (w - 1u - c)) & 1ull) != 0u) break;
        }
        r = (uint64_t)c;
        break;
    default:
        for (uint32_t k = 0u; k < w; k++)
            r |= ((ua >> k) & 1ull) << (w - 1u - k);
        break;
    }
    return r;
}

/*
 * fbit — evaluate sign/subnormal bit operations (fneg, fabs, fftz) preserving NaNs.
 *
 * @op: LT_IR_FNEG, LT_IR_FABS, or LT_IR_FFTZ.
 * @ty: floating-point Lingua type.
 * @a:  raw operand bit pattern.
 * Returns transformed bit pattern without quieting NaN payloads.
 */
static uint64_t
fbit(uint32_t op, uint32_t ty, uint64_t a)
{
    uint32_t w  = lt_itbits(ty);
    uint64_t sb = 1ull << (w - 1u);
    uint64_t u  = a & tmsk(w);

    assert(lt_itcls(ty) == LT_TC_FLOAT);
    assert(w == 16u || w == 32u || w == 64u);

    if (op == (uint32_t)LT_IR_FNEG) return u ^ sb;
    if (op == (uint32_t)LT_IR_FABS) return u & ~sb;
    {
        uint32_t mb = (ty == (uint32_t)LT_IT_F16) ? 10u
                    : (ty == (uint32_t)LT_IT_BF16) ? 7u
                    : (w == 32u) ? 23u : 52u;
        uint64_t mm = (1ull << mb) - 1ull;
        uint64_t ex = (sb - 1ull) & ~mm;

        if ((u & ex) == 0u && (u & mm) != 0u) return u & sb;
        return u;
    }
}

static uint64_t
fstep(uint64_t q, uint32_t w, int up)
{
    uint64_t sb = 1ull << (w - 1u);

    assert(w == 32u || w == 64u);
    assert((q >> w) == 0u || w == 64u);

    if ((q & (sb - 1u)) == 0u) return up ? 1u : (sb | 1u);
    if ((q & sb) == 0u) return up ? q + 1u : q - 1u;
    return up ? q - 1u : q + 1u;
}

static double
tsum(double a, double b, double r)
{
    double t = r - a;

    assert(sizeof a == 8u);
    assert(sizeof t == 8u);

    return (a - (r - t)) + (b - t);
}

static double
fma32(double x, double y, double z)
{
    double   p = x * y, s = p + z, e = tsum(p, z, s), d, o;
    float    r = (float)s, n;
    uint32_t q;

    assert(sizeof q == sizeof r);
    assert(sizeof s == 8u);

    d = (double)r;
    if (e == 0.0 || d == s || s != s || (s - s) != 0.0) return d;
    memcpy(&q, &r, sizeof q);
    q = (uint32_t)fstep(q, 32u, s > d);
    memcpy(&n, &q, sizeof n);
    o = (double)n;
    if (s != (d + o) * 0.5) return d;
    return ((e > 0.0) == (o > d)) ? o : d;
}

/*
 * falu — evaluate IEEE-754 arithmetic and elementary math operations.
 *
 * @op: Lingua floating-point opcode.
 * @ty: floating-point Lingua type (f16, bf16, f32, or f64).
 * @a:  first source operand bits.
 * @b:  second source operand bits.
 * @c:  third source operand bits (for LT_IR_FMA).
 * Returns canonicalized target-precision bit pattern.
 */
static uint64_t
falu(uint32_t op, uint32_t ty, uint64_t a, uint64_t b, uint64_t c)
{
    double x = as_f64(a, ty);
    double y = as_f64(b, ty);
    double r;

    assert(lt_itcls(ty) == LT_TC_FLOAT);
    assert(ty < (uint32_t)LT_IT_COUNT);

    switch (op) {
    case LT_IR_FADD:   r = (ty == (uint32_t)LT_IT_F32) ? (double)((float)x + (float)y) : (x + y); break;
    case LT_IR_FSUB:   r = (ty == (uint32_t)LT_IT_F32) ? (double)((float)x - (float)y) : (x - y); break;
    case LT_IR_FMUL:   r = (ty == (uint32_t)LT_IT_F32) ? (double)((float)x * (float)y) : (x * y); break;
    case LT_IR_FDIV:   r = (ty == (uint32_t)LT_IT_F32) ? (double)((float)x / (float)y) : (x / y); break;
    case LT_IR_FMA:    r = (ty == (uint32_t)LT_IT_F32) ? fma32(x, y, as_f64(c, ty)) : fma(x, y, as_f64(c, ty)); break;
    case LT_IR_FMIN:   r = (x != x || y != y) ? u2f64(0x7FF8000000000000ull) : (x < y ? x : y); break;
    case LT_IR_FMAX:   r = (x != x || y != y) ? u2f64(0x7FF8000000000000ull) : (x > y ? x : y); break;
    case LT_IR_FSQRT:  r = (ty == (uint32_t)LT_IT_F32) ? (double)sqrtf((float)x) : sqrt(x); break;
    case LT_IR_FRCP:   r = (ty == (uint32_t)LT_IT_F32) ? (double)(1.0f / (float)x) : (1.0 / x); break;
    case LT_IR_FLOG2:  r = (ty == (uint32_t)LT_IT_F32) ? (double)log2f((float)x) : log2(x); break;
    case LT_IR_FEXP2:  r = (ty == (uint32_t)LT_IT_F32) ? (double)exp2f((float)x) : exp2(x); break;
    case LT_IR_FSIN:   r = (ty == (uint32_t)LT_IT_F32) ? (double)sinf((float)x)  : sin(x); break;
    case LT_IR_FCOS:   r = (ty == (uint32_t)LT_IT_F32) ? (double)cosf((float)x)  : cos(x); break;
    case LT_IR_FTANH:  r = (ty == (uint32_t)LT_IT_F32) ? (double)tanhf((float)x) : tanh(x); break;
    case LT_IR_FFLOOR: r = floor(x); break;
    case LT_IR_FCEIL:  r = ceil(x);  break;
    case LT_IR_FROUND: r = nearbyint(x); break;
    default:           r = trunc(x); break;
    }
    return pk_flt(r, ty);
}

static double
fmaerr(double x, double y, double z, double r)
{
    double p = x * y, pe = fma(x, y, -p);
    double t = p + z, te = tsum(p, z, t);
    double s1 = te + pe, f1 = tsum(te, pe, s1);
    double d = t - r, s2 = d + s1, f2 = tsum(d, s1, s2);

    assert(sizeof p == 8u);
    assert(sizeof r == 8u);

    return s2 + (f2 + f1);
}

static int
nzfin(double x, double y)
{
    assert(sizeof x == 8u);
    assert(sizeof y == 8u);

    return x != 0.0 && y != 0.0 && (x - x) == 0.0 && (y - y) == 0.0;
}

static double
mant(double x, int *e)
{
    uint64_t u = f642u(x);
    int      be = (int)((u >> 52) & 0x7FFu), k = 0;

    assert(e != NULL);
    assert(x != 0.0 && (x - x) == 0.0);

    if (be == 0) {
        u  = f642u(x * 18014398509481984.0);
        be = (int)((u >> 52) & 0x7FFu);
        k  = 54;
    }
    *e = be - 1022 - k;
    return u2f64((u & ~(0x7FFull << 52)) | (1022ull << 52));
}

static double
tmul(double x, double y, double r)
{
    int    ex = 0, ey = 0;
    double mx = mant(x, &ex), my = mant(y, &ey);
    double p = mx * my, pe = fma(mx, my, -p);
    double rs = ldexp(r, -(ex + ey)), d = p - rs, de = tsum(p, -rs, d);

    assert(r == r);
    assert(mx != 0.0 && my != 0.0);

    return d + (de + pe);
}

static double
tdiv(double x, double y, double r)
{
    int    ex = 0, ey = 0;
    double mx = mant(x, &ex), my = mant(y, &ey);
    double rs = ldexp(r, -(ex - ey)), t = fma(-rs, my, mx);

    assert(r == r);
    assert(my != 0.0);

    return (my < 0.0) ? -t : t;
}

static double
dres(const lt_bin_t *n, double x, double y, double z, double *r)
{
    int w = (n->ty == (uint8_t)LT_IT_F64);

    assert(n != NULL && r != NULL);
    assert(n->ty == (uint8_t)LT_IT_F32 || w);

    switch (n->op) {
    case LT_IR_FADD:  *r = x + y; return tsum(x, y, *r);
    case LT_IR_FSUB:  *r = x - y; return tsum(x, -y, *r);
    case LT_IR_FMUL:
        *r = x * y;
        return (w && nzfin(x, y)) ? tmul(x, y, *r) : fma(x, y, -*r);
    case LT_IR_FDIV:
        *r = x / y;
        if (w && nzfin(x, y)) return tdiv(x, y, *r);
        return (y < 0.0) ? -fma(-*r, y, x) : fma(-*r, y, x);
    case LT_IR_FSQRT:
        *r = sqrt(x);
        if (w && x > 0.0 && x < ldexp(1.0, -900))
            return fma(-ldexp(*r, 500), ldexp(*r, 500), ldexp(x, 1000));
        return fma(-*r, *r, x);
    default:
        if (!w) { double p = x * y; *r = p + z; return tsum(p, z, *r); }
        *r = fma(x, y, z);
        return fmaerr(x, y, z, *r);
    }
}

static uint64_t
dfix(double r, double e, uint32_t ty, uint32_t rm)
{
    uint32_t w  = lt_itbits(ty);
    uint64_t q  = pk_flt(r, ty);
    double   qd = as_f64(q, ty);
    int      s  = (r > qd) ? 1 : (r < qd) ? -1 : (e > 0.0) ? 1 : (e < 0.0) ? -1 : 0;

    assert(w == 32u || w == 64u);
    assert(rm < (uint32_t)LT_RM_COUNT);

    if (rm == (uint32_t)LT_RM_RNE) {
        if (e == 0.0 || w != 32u || (r - r) != 0.0) return q;
        return pk_flt(u2f64(((e > 0.0) == (r > 0.0)) ? f642u(r) + 1u
                                                       : f642u(r) - 1u), ty);
    }
    if (s == 0) return q;
    if (rm == (uint32_t)LT_RM_RTP) return (s > 0) ? fstep(q, w, 1) : q;
    if (rm == (uint32_t)LT_RM_RTN) return (s < 0) ? fstep(q, w, 0) : q;
    if (s > 0 && (f642u(qd) >> 63) != 0u) return fstep(q, w, 1);
    if (s < 0 && (f642u(qd) >> 63) == 0u) return fstep(q, w, 0);
    return q;
}

static double
ierr(uint64_t x, int sg, double r)
{
    assert(r == r);
    assert(sg == 0 || sg == 1);

    if (sg) {
        if (r >= 9223372036854775808.0) return -1.0;
        if ((int64_t)r == (int64_t)x) return 0.0;
        return ((int64_t)x > (int64_t)r) ? 1.0 : -1.0;
    }
    if (r >= 18446744073709551616.0) return -1.0;
    if ((uint64_t)r == x) return 0.0;
    return (x > (uint64_t)r) ? 1.0 : -1.0;
}

static uint64_t
cvtd(const lt_bin_t *n, uint64_t v)
{
    uint32_t st = LT_CSTY(n->imm), dt = n->ty, rm = LT_CRND(n->imm);
    int      sg = (lt_itcls(st) == LT_TC_SINT);
    uint64_t x;
    double   r;

    assert(n != NULL);
    assert(dt == (uint32_t)LT_IT_F32 || dt == (uint32_t)LT_IT_F64);

    if (lt_itcls(st) == LT_TC_FLOAT) {
        r = as_f64(v, st);
        return (r != r) ? pk_flt(r, dt) : dfix(r, 0.0, dt, rm);
    }
    x = normv(v, st);
    r = sg ? (double)(int64_t)x : (double)x;
    return dfix(r, ierr(x, sg, r), dt, rm);
}

static int
znegz(const lt_bin_t *n, double x, double y, double z)
{
    double u = (n->op == (uint8_t)LT_IR_FMA) ? x * y : x;
    double v = (n->op == (uint8_t)LT_IR_FSUB) ? -y
             : (n->op == (uint8_t)LT_IR_FMA) ? z : y;

    assert(n != NULL);
    assert(n->op < (uint8_t)LT_IR_COUNT);

    if (n->op != (uint8_t)LT_IR_FADD && n->op != (uint8_t)LT_IR_FSUB
        && n->op != (uint8_t)LT_IR_FMA) return 0;
    return !(u == 0.0 && v == 0.0 && (f642u(u) >> 63) == 0u
             && (f642u(v) >> 63) == 0u);
}

static uint64_t
frnd(const lt_bin_t *n, uint64_t a, uint64_t b, uint64_t c)
{
    uint32_t ty = n->ty, w = lt_itbits(ty), rm = LT_CRND(n->imm);
    double   x = as_f64(a, ty), y = as_f64(b, ty), z = as_f64(c, ty);
    double   r = 0.0, e = dres(n, x, y, z, &r);
    uint64_t q;

    assert(rm < (uint32_t)LT_RM_COUNT);
    assert(w == 32u || w == 64u);

    if (r != r) return pk_flt(r, ty);
    if ((r - r) != 0.0 && (x - x) == 0.0 && (y - y) == 0.0 && (z - z) == 0.0
        && !(n->op == (uint8_t)LT_IR_FDIV && y == 0.0))
        e = (r > 0.0) ? -1.0 : 1.0;
    q = pk_flt(r, ty);
    if (as_f64(q, ty) == 0.0 && r == 0.0 && e == 0.0
        && rm == (uint32_t)LT_RM_RTN && znegz(n, x, y, z))
        return (w == 64u) ? 0x8000000000000000ull : 0x80000000ull;
    return dfix(r, e, ty, rm);
}

static int
dirop(const lt_bin_t *n)
{
    assert(n != NULL);
    assert(n->op < (uint8_t)LT_IR_COUNT);

    if ((lt_ir_ops[n->op].flags & LT_IF_RND) == 0u) return 0;
    if (LT_CRND(n->imm) == (uint32_t)LT_RM_RNE) return 0;
    return n->ty == (uint8_t)LT_IT_F32 || n->ty == (uint8_t)LT_IT_F64;
}

/*
 * soft1 — invoke lt_soft for bperm, fclass, fminnum, fmaxnum, fsat, ldexp, frexp.
 *
 * @n:  Lingua instruction node.
 * @a:  first source operand bits.
 * @b:  second source operand bits.
 * @c:  third source operand bits (for LT_IR_BPERM).
 * Returns the resulting 64-bit slot value.
 */
static uint64_t
soft1(const lt_bin_t *n, uint64_t a, uint64_t b, uint64_t c)
{
    lt_lnch_t q;
    int       hf = (n->ty == (uint8_t)LT_IT_F16 || n->ty == (uint8_t)LT_IT_BF16);
    int       keep = (n->op == (uint8_t)LT_IR_BPERM
                      || n->op == (uint8_t)LT_IR_FMINNUM
                      || n->op == (uint8_t)LT_IR_FMAXNUM
                      || n->op == (uint8_t)LT_IR_FCLASS);

    assert(n != NULL);
    assert(n->ty < (uint8_t)LT_IT_COUNT);

    memset(&q, 0, sizeof q);
    q.xop = n->op;
    q.xty = (!keep && hf) ? (uint64_t)LT_IT_F32 : (uint64_t)n->ty;
    q.xa  = (!keep && hf) ? f322u((float)as_f64(a, n->ty)) : (a & tmsk(lt_itbits(n->ty)));
    q.xb  = (n->op == (uint8_t)LT_IR_FMINNUM || n->op == (uint8_t)LT_IR_FMAXNUM)
          ? (b & tmsk(lt_itbits(n->ty))) : b;
    q.xc  = c & 0xFFFFFFFFull;
    if (!keep && hf && n->op != (uint8_t)LT_IR_FFREXPE)
        return pk_flt((double)u2f32((uint32_t)lt_soft(&q)), n->ty);
    return lt_soft(&q);
}

/*
 * cmp1 — evaluate integer and IEEE-754 floating-point comparisons.
 *
 * @mode: comparison mode in [0, LT_CM_COUNT).
 * @ty:   source operand Lingua type.
 * @a:    first operand bits.
 * @b:    second operand bits.
 * Returns 1u when true, 0u when false.
 */
static uint64_t
cmp1(uint32_t mode, uint32_t ty, uint64_t a, uint64_t b)
{
    assert(mode < (uint32_t)LT_CM_COUNT);
    assert(ty < (uint32_t)LT_IT_COUNT);

    if (lt_itcls(ty) == LT_TC_FLOAT) {
        double x = as_f64(a, ty), y = as_f64(b, ty);
        int    un = (x != x || y != y);

        switch (mode) {
        case LT_CM_EQ:  return (!un && x == y) ? 1u : 0u;
        case LT_CM_NE:  return (!un && x != y) ? 1u : 0u;
        case LT_CM_LT:  return (!un && x <  y) ? 1u : 0u;
        case LT_CM_LE:  return (!un && x <= y) ? 1u : 0u;
        case LT_CM_GT:  return (!un && x >  y) ? 1u : 0u;
        case LT_CM_GE:  return (!un && x >= y) ? 1u : 0u;
        case LT_CM_EQU: return (un  || x == y) ? 1u : 0u;
        case LT_CM_NEU: return (un  || x != y) ? 1u : 0u;
        case LT_CM_LTU: return (un  || x <  y) ? 1u : 0u;
        case LT_CM_LEU: return (un  || x <= y) ? 1u : 0u;
        case LT_CM_GTU: return (un  || x >  y) ? 1u : 0u;
        case LT_CM_GEU: return (un  || x >= y) ? 1u : 0u;
        case LT_CM_NUM: return un ? 0u : 1u;
        default:        return un ? 1u : 0u;
        }
    }
    {
        uint32_t w  = lt_itbits(ty);
        uint64_t ua = a & tmsk(w), ub = b & tmsk(w);
        int64_t  sa = (int64_t)sextw(ua, w), sb = (int64_t)sextw(ub, w);
        int      sg = (lt_itcls(ty) == LT_TC_SINT);

        switch (mode) {
        case LT_CM_EQ: return (ua == ub) ? 1u : 0u;
        case LT_CM_NE: return (ua != ub) ? 1u : 0u;
        case LT_CM_LT: return (sg ? (sa <  sb) : (ua <  ub)) ? 1u : 0u;
        case LT_CM_LE: return (sg ? (sa <= sb) : (ua <= ub)) ? 1u : 0u;
        case LT_CM_GT: return (sg ? (sa >  sb) : (ua >  ub)) ? 1u : 0u;
        default:       return (sg ? (sa >= sb) : (ua >= ub)) ? 1u : 0u;
        }
    }
}

/*
 * cvt_f2i — convert a float to a clamped integer per spec/ir/ops.spec.
 *
 * @d:  truncated floating-point value.
 * @ty: target integer/predicate/bits Lingua type.
 * Returns 0 on NaN, or the clamped target-width integer bits.
 */
static uint64_t
cvt_f2i(double d, uint32_t ty)
{
    uint32_t w  = lt_itbits(ty);
    int      sg = (lt_itcls(ty) == LT_TC_SINT);

    assert(w != 0u && w <= 64u);
    assert(lt_itcls(ty) != LT_TC_FLOAT);

    if (d != d) return 0u;
    d = trunc(d);
    if (sg) {
        double lo = -ldexp(1.0, (int)(w - 1u));
        double hi = (w == 64u) ? 9223372036854775808.0
                               : (ldexp(1.0, (int)(w - 1u)) - 1.0);

        if (d <= lo) return 1ull << (w - 1u);
        if (d >= hi) return (w == 64u) ? 0x7FFFFFFFFFFFFFFFull
                                       : ((1ull << (w - 1u)) - 1ull);
        return (uint64_t)(int64_t)d;
    }
    if (d <= 0.0) return 0u;
    {
        double hi = (w == 64u) ? 18446744073709551616.0
                               : (ldexp(1.0, (int)w) - 1.0);

        if (d >= hi) return tmsk(w);
        return (uint64_t)d;
    }
}

/*
 * cvt1 — evaluate LT_IR_CVT across integer, predicate, and float types.
 *
 * @n: Lingua convert instruction node carrying source type in LT_CSTY(imm).
 * @v: raw source operand bits.
 * Returns converted bit pattern.
 */
static uint64_t
cvt1(const lt_bin_t *n, uint64_t v)
{
    uint32_t st  = LT_CSTY(n->imm);
    uint32_t dt  = n->ty;
    int      sfl = (lt_itcls(st) == LT_TC_FLOAT);
    int      dfl = (lt_itcls(dt) == LT_TC_FLOAT);

    assert(n != NULL);
    assert(st < (uint32_t)LT_IT_COUNT && dt < (uint32_t)LT_IT_COUNT);

    if (!sfl && !dfl) {
        uint64_t x = normv(v, st);

        if (dt == (uint32_t)LT_IT_PRED) return (x != 0u) ? 1u : 0u;
        return normv(x, dt);
    }
    if (dfl && (dt == (uint32_t)LT_IT_F32 || dt == (uint32_t)LT_IT_F64)
        && st != (uint32_t)LT_IT_PRED)
        return cvtd(n, v);
    if (sfl && dfl) return pk_flt(as_f64(v, st), dt);
    if (dfl) {
        uint64_t x = normv(v, st);
        double   d = (lt_itcls(st) == LT_TC_SINT) ? (double)(int64_t)x
                                                  : (double)x;
        return pk_flt(d, dt);
    }
    if (dt == (uint32_t)LT_IT_PRED)
        return (as_f64(v, st) == as_f64(v, st) && as_f64(v, st) != 0.0) ? 1u : 0u;
    return cvt_f2i(as_f64(v, st), dt);
}

/* ---- System registers, memory, atomics, and exec mask ---- */

/*
 * sreg1 — read a Lingua system register for lane @lane.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index within the work-group.
 * @sr:   system register identifier in [0, LT_SR_COUNT).
 * Returns the 64-bit system register value.
 */
static uint64_t
sreg1(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane, uint32_t sr)
{
    uint32_t lx = l->lsz[0], ly = l->lsz[1];
    uint32_t ix = lane % lx;
    uint32_t iy = (lane / lx) % ly;
    uint32_t iz = lane / (lx * ly);

    assert(m != NULL && l != NULL);
    assert(sr < (uint32_t)LT_SR_COUNT);

    switch (sr) {
    case LT_SR_LID_X: return ix;
    case LT_SR_LID_Y: return iy;
    case LT_SR_LID_Z: return iz;
    case LT_SR_LSZ_X: return l->lsz[0];
    case LT_SR_LSZ_Y: return l->lsz[1];
    case LT_SR_LSZ_Z: return l->lsz[2];
    case LT_SR_GID_X: return l->gid[0];
    case LT_SR_GID_Y: return l->gid[1];
    case LT_SR_GID_Z: return l->gid[2];
    case LT_SR_GSZ_X: return l->gsz[0];
    case LT_SR_GSZ_Y: return l->gsz[1];
    case LT_SR_GSZ_Z: return l->gsz[2];
    case LT_SR_LANE:  return lane & (m->wave - 1u);
    case LT_SR_LMEM:  return lbase(m, l, lane) + m->lmo;
    case LT_SR_STACK: return m->blk->lmem;
    case LT_SR_ACC:   return l->acc;
    case LT_SR_SMEM:  return ST.smem;
    default:          return l->gmem;
    }
}

/*
 * mload — execute a predicated global, shared, or local memory load.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index.
 * @pc:   instruction index for fence reporting.
 * @n:    load instruction node.
 */
static void
mload(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane, uint32_t pc,
      const lt_bin_t *n)
{
    uint32_t nb = (lt_itbits(n->ty) + 7u) / 8u;
    uint64_t ad, v = 0u;

    assert(m != NULL && l != NULL && n != NULL);
    assert(nb >= 1u && nb <= 8u);

    if (rdsl(m, l, lane, m->xexo) == 0u) return;
    ad = rdv(m, l, lane, n->a[1]) + rdv(m, l, lane, n->a[2]);
    if (n->op == (uint8_t)LT_IR_SLOAD) ad += ST.smem;
    if (n->op == (uint8_t)LT_IR_LLOAD) ad += lbase(m, l, lane) + m->lmo;
    if (!fncok(l, lane, pc, ad, nb)) return;
    if (n->op != (uint8_t)LT_IR_LLOAD)
        jrec(lane, ad, nb, 0u, n->op == (uint8_t)LT_IR_SLOAD);
    memcpy(&v, (const void *)(uintptr_t)ad, nb);
    wrv(m, l, lane, n->a[0], n->ty, v);
}

/*
 * mstor — execute a predicated global, shared, or local memory store.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index.
 * @pc:   instruction index for fence reporting.
 * @n:    store instruction node.
 */
static void
mstor(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane, uint32_t pc,
      const lt_bin_t *n)
{
    uint32_t nb = (lt_itbits(n->ty) + 7u) / 8u;
    uint64_t ad, v;

    assert(m != NULL && l != NULL && n != NULL);
    assert(nb >= 1u && nb <= 8u);

    if (rdsl(m, l, lane, m->xexo) == 0u) return;
    ad = rdv(m, l, lane, n->a[0]) + rdv(m, l, lane, n->a[1]);
    if (n->op == (uint8_t)LT_IR_SSTORE) ad += ST.smem;
    if (n->op == (uint8_t)LT_IR_LSTORE) ad += lbase(m, l, lane) + m->lmo;
    if (!fncok(l, lane, pc, ad, nb)) return;
    if (n->op != (uint8_t)LT_IR_LSTORE)
        jrec(lane, ad, nb, 1u, n->op == (uint8_t)LT_IR_SSTORE);
    v = rdv(m, l, lane, n->a[2]);
    memcpy((void *)(uintptr_t)ad, &v, nb);
}

/*
 * matom — execute a predicated 32-bit or 64-bit atomic read-modify-write op.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index.
 * @pc:   instruction index for fence reporting.
 * @n:    atomic instruction node.
 */
static void
matom(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane, uint32_t pc,
      const lt_bin_t *n)
{
    uint32_t w  = lt_itbits(n->ty);
    uint32_t nb = w / 8u;
    uint64_t ad, old = 0u, arg, nxt;

    assert(m != NULL && l != NULL && n != NULL);
    assert(w == 32u || w == 64u);

    if (rdsl(m, l, lane, m->xexo) == 0u) return;
    ad = rdv(m, l, lane, n->a[1]) + rdv(m, l, lane, n->a[2]);
    if (!fncok(l, lane, pc, ad, nb)) return;
    jrec(lane, ad, nb, 2u, ad >= ST.smem && ad < ST.smem + m->smsz);
    memcpy(&old, (const void *)(uintptr_t)ad, nb);
    old &= tmsk(w);
    arg  = rdv(m, l, lane, n->a[3]) & tmsk(w);
    switch (n->op) {
    case LT_IR_ATOMADD: nxt = old + arg; break;
    case LT_IR_ATOMAND: nxt = old & arg; break;
    case LT_IR_ATOMOR:  nxt = old | arg; break;
    case LT_IR_ATOMXOR: nxt = old ^ arg; break;
    case LT_IR_ATOMMIN: nxt = ialu(LT_IR_IMIN, n->ty, old, arg); break;
    case LT_IR_ATOMMAX: nxt = ialu(LT_IR_IMAX, n->ty, old, arg); break;
    case LT_IR_ATOMXCH: nxt = arg; break;
    default:            nxt = (old == arg) ? (rdv(m, l, lane, n->a[4]) & tmsk(w)) : old; break;
    }
    nxt &= tmsk(w);
    memcpy((void *)(uintptr_t)ad, &nxt, nb);
    wrv(m, l, lane, n->a[0], n->ty, old);
}

/*
 * emsk1 — update structured execution mask stack for lane @lane.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index.
 * @n:    exec-class instruction node.
 */
static void
emsk1(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane, const lt_bin_t *n)
{
    uint64_t cur = rdsl(m, l, lane, m->xexo);
    uint8_t  d   = ST.edep[lane];

    assert(m != NULL && l != NULL && n != NULL);
    assert(d <= LT_MAX_IDEP);

    if (n->op == (uint8_t)LT_IR_PUSHEXEC) {
        ST.estk[lane][d] = (uint8_t)cur;
        ST.edep[lane]    = (uint8_t)(d + 1u);
        return;
    }
    if (n->op == (uint8_t)LT_IR_POPEXEC) {
        ST.edep[lane] = (uint8_t)(d - 1u);
        wrsl(m, l, lane, m->xexo, ST.estk[lane][d - 1u]);
        return;
    }
    if (n->op == (uint8_t)LT_IR_ELSEEXEC) {
        uint64_t par = ST.estk[lane][d - 1u];
        wrsl(m, l, lane, m->xexo, par & (cur ^ 1ull));
        return;
    }
    if (n->op == (uint8_t)LT_IR_ALLEXEC) {
        wrsl(m, l, lane, m->xexo, 1u);
        return;
    }
    wrsl(m, l, lane, m->xexo, cur & ((rdv(m, l, lane, n->a[0]) != 0u) ? 1u : 0u));
}

/* ---- Single-lane scalar step and cross-lane wave sync ---- */

/*
 * ctrl1 — execute a control-flow instruction on lane @lane.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index.
 * @pc:   current instruction index.
 * @n:    control-class instruction node.
 */
static void
ctrl1(const lt_ivm_t *m, lt_lnch_t *l, uint32_t lane, uint32_t pc,
      const lt_bin_t *n)
{
    assert(m != NULL && l != NULL && n != NULL);
    assert(lane < ST.nlan);

    if (n->op == (uint8_t)LT_IR_BR) {
        ST.pc[lane] = m->lat[(uint32_t)n->a[0]];
        return;
    }
    if (n->op == (uint8_t)LT_IR_BRX) {
        ST.pc[lane] = (rdsl(m, l, lane, m->xexo) == 0u)
                    ? m->lat[(uint32_t)n->a[0]] : pc + 1u;
        return;
    }
    if (n->op == (uint8_t)LT_IR_BRC || n->op == (uint8_t)LT_IR_BRCU) {
        if (rdv(m, l, lane, n->a[0]) != 0u)
            ST.pc[lane] = m->lat[(uint32_t)n->a[1]];
        else
            ST.pc[lane] = pc + 1u;
        return;
    }
    if (n->op == (uint8_t)LT_IR_CALL) {
        uint8_t cd = ST.cdep[lane];
        ST.cstk[lane][cd] = pc + 1u;
        ST.cdep[lane]     = (uint8_t)(cd + 1u);
        ST.pc[lane]       = m->lat[(uint32_t)n->a[0]];
        return;
    }
    if (n->op == (uint8_t)LT_IR_RET && ST.cdep[lane] != 0u) {
        ST.cdep[lane]--;
        ST.pc[lane] = ST.cstk[lane][ST.cdep[lane]];
        return;
    }
    if (n->op == (uint8_t)LT_IR_TRAP) {
        if (rdsl(m, l, lane, m->xexo) == 0u) {
            ST.pc[lane] = pc + 1u;
            return;
        }
        l->trap       = (int64_t)n->line;
        l->olane      = lane;
        ST.stop       = 1;
        ST.done[lane] = 1u;
        return;
    }
    ST.done[lane] = 1u;
}

/*
 * oneop — evaluate one non-lane, non-barrier instruction on lane @lane.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index.
 * @pc:   instruction index in m->blk->ins.
 */
static void
oneop(const lt_ivm_t *m, lt_lnch_t *l, uint32_t lane, uint32_t pc)
{
    const lt_bin_t *n = &m->blk->ins[pc];
    uint64_t        a1, a2, a3;

    assert(m != NULL && l != NULL);
    assert(pc < m->blk->nins);

    if (lt_ir_ops[n->op].cls == LT_IC_CTRL) { ctrl1(m, l, lane, pc, n); return; }
    ST.pc[lane] = pc + 1u;
    if (lt_ir_ops[n->op].cls == LT_IC_EXEC) { emsk1(m, l, lane, n); return; }
    a1 = (n->na > 1u && n->op != (uint8_t)LT_IR_ARG) ? rdv(m, l, lane, n->a[1]) : 0u;
    a2 = (n->na > 2u) ? rdv(m, l, lane, n->a[2]) : 0u;
    a3 = (n->na > 3u) ? rdv(m, l, lane, n->a[3]) : 0u;
    switch (n->op) {
    case LT_IR_NOP: case LT_IR_FENCE: case LT_IR_WAIT: return;
    case LT_IR_CONST: wrv(m, l, lane, n->a[0], n->ty, (uint64_t)n->imm); return;
    case LT_IR_SREG:  wrv(m, l, lane, n->a[0], n->ty, sreg1(m, l, lane, (uint32_t)n->imm)); return;
    case LT_IR_ARG:   wrv(m, l, lane, n->a[0], n->ty, l->arg[(uint32_t)m->cval[n->a[1]]]); return;
    case LT_IR_MOV:   wrv(m, l, lane, n->a[0], n->ty, a1); return;
    case LT_IR_SEL:   wrv(m, l, lane, n->a[0], n->ty, (a3 != 0u) ? a1 : a2); return;
    case LT_IR_CVT:   wrv(m, l, lane, n->a[0], n->ty, cvt1(n, a1)); return;
    case LT_IR_CMP:   wrv(m, l, lane, n->a[0], LT_IT_PRED, cmp1((uint32_t)n->imm, n->ty, a1, a2)); return;
    case LT_IR_IMULH: wrv(m, l, lane, n->a[0], n->ty, imulh(n->ty, a1, a2)); return;
    case LT_IR_IADD: case LT_IR_ISUB: case LT_IR_IMUL: case LT_IR_INEG:
    case LT_IR_IMIN: case LT_IR_IMAX: case LT_IR_IDIV: case LT_IR_IREM:
        wrv(m, l, lane, n->a[0], n->ty, ialu(n->op, n->ty, a1, a2)); return;
    case LT_IR_BPERM: case LT_IR_FSAT: case LT_IR_FLDEXP: case LT_IR_FFREXPM:
    case LT_IR_FFREXPE: case LT_IR_FMINNUM: case LT_IR_FMAXNUM: case LT_IR_FCLASS:
        wrv(m, l, lane, n->a[0], lt_idty(n->op, n->ty), soft1(n, a1, a2, a3));
        return;
    case LT_IR_FNEG: case LT_IR_FABS: case LT_IR_FFTZ:
        wrv(m, l, lane, n->a[0], n->ty, fbit(n->op, n->ty, a1)); return;
    case LT_IR_LOAD: case LT_IR_SLOAD: case LT_IR_LLOAD: case LT_IR_GLOAD:
        mload(m, l, lane, pc, n); return;
    case LT_IR_STORE: case LT_IR_SSTORE: case LT_IR_LSTORE: case LT_IR_GSTORE:
        mstor(m, l, lane, pc, n); return;
    default:
        if (lt_ir_ops[n->op].cls == LT_IC_BIT)
            wrv(m, l, lane, n->a[0], n->ty, balu(n->op, n->ty, a1, a2));
        else if (lt_ir_ops[n->op].cls == LT_IC_ATOM)
            matom(m, l, lane, pc, n);
        else if (dirop(n))
            wrv(m, l, lane, n->a[0], n->ty, frnd(n, a1, a2, a3));
        else
            wrv(m, l, lane, n->a[0], n->ty, falu(n->op, n->ty, a1, a2, a3));
        return;
    }
}

/*
 * wlane — evaluate a synchronized cross-lane LT_IC_LANE instruction across all lanes.
 *
 * @m:  prepared VM module.
 * @l:  active launch descriptor.
 * @pc: instruction index of the LT_IC_LANE operation.
 */
static void
wlane(const lt_ivm_t *m, lt_lnch_t *l, uint32_t pc)
{
    const lt_bin_t *n  = &m->blk->ins[pc];
    int             mm = (n->op == (uint8_t)LT_IR_MATMUL
                          || n->op == (uint8_t)LT_IR_FRAG);
    uint64_t        out[LT_MAX_ILAN];

    assert(m != NULL && l != NULL);
    assert(pc < m->blk->nins && lt_ir_ops[n->op].cls == LT_IC_LANE);

    for (uint32_t k = 0u; k < ST.nlan; k++) {
        if (ST.done[k] != 0u || ST.pc[k] != pc) continue;
        if (!mm && n->na > 1u) wrsl(m, l, k, m->xsno, rdv(m, l, k, n->a[1]));
        if (!mm && n->na > 2u) wrsl(m, l, k, m->xlno, rdv(m, l, k, n->a[2]));
    }
    l->xop  = n->op;
    l->xty  = n->ty;
    l->xstr = m->stride;
    l->xlst = m->stride;
    l->xexe = m->xexo;
    l->xwid = m->wave;
    l->xres = 0u;
    if (mm) {
        l->xa   = (uint64_t)n->a[1] * 8u;
        l->xb   = (uint64_t)n->a[2] * 8u;
        l->xc   = (uint64_t)n->a[3] * 8u;
        l->xstp = 8u;
        l->xsrc = LT_MSHP(n->imm);
        l->xlan = LT_MIDX(n->imm);
    } else {
        l->xsrc = m->xsno;
        l->xlan = m->xlno;
        l->xa   = (uint64_t)n->imm;
    }
    for (uint32_t k = 0u; k < ST.nlan; k++) {
        if (ST.done[k] == 0u && ST.pc[k] == pc) continue;
        out[k] = rdsl(m, l, k, m->xexo);
        wrsl(m, l, k, m->xexo, 0u);
    }
    for (uint32_t k = 0u; k < ST.nlan; k++) {
        if (ST.done[k] != 0u || ST.pc[k] != pc) continue;
        l->xcur = k;
        out[k]  = lt_lane(l);
    }
    for (uint32_t k = 0u; k < ST.nlan; k++) {
        if (ST.done[k] != 0u || ST.pc[k] != pc) {
            wrsl(m, l, k, m->xexo, out[k]);
            continue;
        }
        wrv(m, l, k, n->a[0], n->ty, out[k]);
        ST.pc[k] = pc + 1u;
    }
}

/*
 * tick1 — account debugger budget and observation stream before executing @pc.
 *
 * @m:    prepared VM module.
 * @l:    active launch descriptor.
 * @lane: linear lane index about to step.
 * @pc:   instruction index about to execute.
 * Returns 1 when execution may proceed, or 0 when debugger budget halted.
 */
static int
tick1(const lt_ivm_t *m, lt_lnch_t *l, uint32_t lane, uint32_t pc)
{
    const lt_bin_t *n = &m->blk->ins[pc];

    assert(m != NULL && l != NULL);
    assert(pc < m->blk->nins);

    if (lt_dbon()) {
        if (ST.bud <= 0) {
            ST.bud  = -1;
            ST.stop = 1;
            ST.sln  = lane;
            ST.spc  = pc;
            return 0;
        }
        ST.bud--;
    }
    l->olane = lane;
    if (lt_oon(LT_O_STEP)) {
        lt_olane(lane);
        lt_oput(LT_O_STEP, pc, n->op, n->ty);
    }
    return 1;
}

/*
 * isync — check whether an opcode requires work-group synchronization.
 *
 * @op: Lingua IR opcode.
 * Returns 1 for bar, sload, sstore, or cross-lane LT_IC_LANE ops; 0 otherwise.
 */
static int
isync(const lt_ivm_t *m, uint32_t op)
{
    assert(op < (uint32_t)LT_IR_COUNT);
    assert(lt_ir_opn == (uint32_t)LT_IR_COUNT);

    if (op == (uint32_t)LT_IR_BAR) return 1;
    if (op == (uint32_t)LT_IR_BRCU && m->rzv != 0u) return 1;
    if (op == (uint32_t)LT_IR_SLOAD || op == (uint32_t)LT_IR_SSTORE) return 1;
    return lt_ir_ops[op].cls == LT_IC_LANE;
}

/*
 * sync1 — release one synchronized phase across all parked lanes at minimum pc.
 *
 * @m:   prepared VM module.
 * @l:   active launch descriptor.
 * @mpc: minimum instruction index among non-retired lanes.
 */
static void
ubr(const lt_ivm_t *m, lt_lnch_t *l, uint32_t mpc)
{
    const lt_bin_t *n = &m->blk->ins[mpc];
    uint32_t        w = (m->wave != 0u) ? m->wave : ST.nlan;

    assert(m != NULL && l != NULL);
    assert(w != 0u);

    for (uint32_t b = 0u; b < ST.nlan; b += w) {
        uint32_t e = (b + w < ST.nlan) ? b + w : ST.nlan;
        int      got = 0, hot = 0;
        uint64_t c = 0u;

        for (uint32_t k = b; k < e; k++) {
            if (ST.done[k] != 0u || ST.pc[k] != mpc) continue;
            if (!got) { c = rdv(m, l, k, n->a[0]); got = 1; }
            if (!hot && rdsl(m, l, k, m->xexo) != 0u) {
                c = rdv(m, l, k, n->a[0]);
                hot = 1;
            }
        }
        for (uint32_t k = b; k < e; k++) {
            if (ST.done[k] != 0u || ST.pc[k] != mpc) continue;
            if (!tick1(m, l, k, mpc)) return;
            ST.pc[k] = (c != 0u) ? m->lat[(uint32_t)n->a[1]] : mpc + 1u;
        }
    }
}

static void
sync1(const lt_ivm_t *m, lt_lnch_t *l, uint32_t mpc)
{
    uint32_t op = m->blk->ins[mpc].op;

    assert(m != NULL && l != NULL);
    assert(mpc < m->blk->nins);

    if (lt_ir_ops[op].cls == LT_IC_LANE) {
        for (uint32_t k = 0u; k < ST.nlan; k++) {
            if (ST.done[k] != 0u || ST.pc[k] != mpc) continue;
            if (!tick1(m, l, k, mpc)) return;
        }
        wlane(m, l, mpc);
        return;
    }
    if (op == (uint32_t)LT_IR_BRCU) { ubr(m, l, mpc); return; }
    for (uint32_t k = 0u; k < ST.nlan; k++)
        if (ST.done[k] == 0u && ST.pc[k] == mpc) ST.rel[k] = 1u;
}

/* ---- Block validation and public entry points ---- */

/*
 * chkop — validate per-instruction constraints at lt_ivini() time.
 *
 * @m: VM module being initialized (const table already populated).
 * @b: Lingua block under inspection.
 * @n: instruction node to validate.
 * Returns LT_OK when valid, or LT_EHOLE / LT_EFULL with a recorded why code.
 */
static lt_res_t
chkop(const lt_ivm_t *m, const lt_blk_t *b, const lt_bin_t *n)
{
    assert(m != NULL && b != NULL && n != NULL);
    assert(n->op < (uint8_t)LT_IR_COUNT);

    if (n->op == (uint8_t)LT_IR_ARG) {
        int32_t s = n->a[1];

        assert(s >= 0 && (uint32_t)s < b->nval);
        if (m->chas[s] == 0u)
            return LT_WHY(LT_W_NOSLOT, LT_EHOLE, "arg", n->line, 0u, 0u);
        if (m->cval[s] < 0 || m->cval[s] >= (int64_t)LT_MAX_KARG)
            return LT_WHY(LT_W_NOARGS, LT_EHOLE, "arg", n->line, 0u, 0u);
    }
    if (lt_ir_ops[n->op].cls == LT_IC_LANE || n->imm == (int64_t)LT_SR_LANE) {
        if (b->wave == 0u && n->op == (uint8_t)LT_IR_SREG)
            return LT_WHY(LT_W_NOWIDTH, LT_EHOLE, "lane", n->line, 0u, 0u);
        if (lt_ir_ops[n->op].cls == LT_IC_LANE
            && (b->wave == 0u || b->wave > 64u || (b->wave & (b->wave - 1u)) != 0u))
            return LT_WHY(b->wave == 0u ? LT_W_NOWIDTH : LT_W_BADWIDTH,
                          LT_EHOLE, lt_irnm(n->op), n->line, 0u, 0u);
    }
    return LT_OK;
}

/*
 * lt_ivini — validate a Lingua block and prepare its VM frame layout.
 *
 * @m: destination VM descriptor to populate.
 * @b: lowered Lingua IR block to validate and bind.
 * Returns LT_OK on success, LT_EFULL if ceilings are exceeded, or LT_EHOLE /
 * LT_EBAD on verification failure.
 */
lt_res_t
lt_ivini(lt_ivm_t *m, const lt_blk_t *b)
{
    uint32_t off, ed = 0u;

    assert(m != NULL);
    assert(b != NULL);

    memset(m, 0, sizeof(*m));
    if (b->nval > LT_MAX_BVAL || b->nlbl > LT_MAX_BLBL) return LT_EFULL;
    if (lt_bfix(b) != LT_OK || lt_bdef(b) != LT_OK) return LT_EHOLE;

    m->blk  = b;
    m->nval = b->nval;
    m->wave = b->wave;
    m->rzv  = (uint32_t)lt_blsk(b);
    m->lmsz = (b->lmem + 15u) & ~15u;
    m->smsz = (b->smem + 15u) & ~15u;
    off     = b->nval * 8u;
    m->xexo = off; off += 8u;
    m->xsno = off; off += 8u;
    m->xlno = off; off += 8u;
    m->lmo  = (off + 15u) & ~15u;
    m->stride = (m->lmo + m->lmsz + 15u) & ~15u;

    for (uint32_t k = 0u; k < b->nlbl; k++) m->lat[k] = (uint32_t)b->lbl[k].at;
    for (uint32_t i = 0u; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];

        if (n->op == (uint8_t)LT_IR_CONST) {
            m->cval[n->a[0]] = n->imm;
            m->chas[n->a[0]] = 1u;
        }
        if (n->op == (uint8_t)LT_IR_PUSHEXEC && ++ed > LT_MAX_IDEP)
            return LT_WHY(LT_W_BADEXEC, LT_EBAD, "push", n->line, 0u, 0u);
        if (n->op == (uint8_t)LT_IR_POPEXEC) {
            if (ed == 0u) return LT_WHY(LT_W_BADEXEC, LT_EBAD, "pop", n->line, 0u, 0u);
            ed--;
        }
        {
            lt_res_t rc = chkop(m, b, n);
            if (rc != LT_OK) return rc;
        }
    }
    return (ed == 0u) ? LT_OK : LT_EBAD;
}

/*
 * prep — validate launch dimensions, bind slab/acc/fences, and reset lanes.
 *
 * @m: prepared VM module.
 * @l: launch descriptor to normalize and bind.
 * Returns LT_OK on success, or LT_EFULL if lanes or slab exceed ceilings.
 */
static lt_res_t
prep(const lt_ivm_t *m, lt_lnch_t *l)
{
    uint64_t ln, sm, need;

    assert(m != NULL && l != NULL);
    assert(m->stride != 0u);

    for (uint32_t k = 0u; k < 3u; k++) {
        if (l->lsz[k] == 0u) l->lsz[k] = 1u;
        if (l->gsz[k] == 0u) l->gsz[k] = 1u;
    }
    ln = (uint64_t)l->lsz[0] * l->lsz[1] * l->lsz[2];
    sm = (uint64_t)m->smsz + l->dsh;
    need = ln * (uint64_t)m->stride + sm;
    if (ln > LT_MAX_ILAN || need > LT_MAX_ISLB)
        return LT_WHY(LT_W_TOOLANE, LT_EFULL, NULL, 0u, (uint32_t)ln, m->stride);
    if (l->acc  == 0u) l->acc  = (uint64_t)(uintptr_t)ACCF;
    if (l->slab == 0u) l->slab = (uint64_t)(uintptr_t)SLAB;
    memset((void *)(uintptr_t)l->slab, 0, (size_t)need);

    for (uint32_t k = 0u; k < LT_MAX_XFEN; k++) { l->flo[k] = 0u; l->fhi[k] = 0u; }
    for (uint32_t k = 0u; k < LT_MAX_DFEN; k++)
        (void)lt_dbfgt(k, &l->flo[k], &l->fhi[k]);
    if (l->fhi[0] != 0u) {
        if (l->gmem != 0u && m->blk->gmem != 0u) {
            l->flo[LT_MAX_XFEN - 3u] = l->gmem;
            l->fhi[LT_MAX_XFEN - 3u] = l->gmem + m->blk->gmem;
        }
        l->flo[LT_MAX_XFEN - 2u] = l->slab;
        l->fhi[LT_MAX_XFEN - 2u] = l->slab + need;
        l->flo[LT_MAX_XFEN - 1u] = l->acc;
        l->fhi[LT_MAX_XFEN - 1u] = l->acc + LT_MAX_XACC;
    }
    memset(&ST, 0, sizeof ST);
    ST.nlan = (uint32_t)ln;
    ST.smem = l->slab + ln * (uint64_t)m->stride;
    ST.bud  = lt_dbget();
    l->trap = -1;
    for (uint32_t k = 0u; k < ST.nlan; k++) wrsl(m, l, k, m->xexo, 1u);
    return LT_OK;
}

static int
spin(const lt_ivm_t *m, lt_lnch_t *l, int hold)
{
    assert(m != NULL && l != NULL);
    assert(hold == 0 || hold == 1);

    for (;;) {
        uint32_t live = 0u, held = 0u, mpc = m->blk->nins, nbar = mpc;
        int      prog = 0;

        for (uint32_t k = 0u; k < ST.nlan && !ST.stop; k++) {
            while (ST.done[k] == 0u && !ST.stop) {
                uint32_t pc = ST.pc[k];

                if (pc >= m->blk->nins) { ST.done[k] = 1u; break; }
                /* Where we stop instructions */
                if (hold && m->blk->ins[pc].line != ST.sl[k]) { held++; break; }
                if (ST.rel[k] == 0u && isync(m, m->blk->ins[pc].op)) {
                    live++;
                    if (pc < mpc) mpc = pc;
                    if (pc < nbar && m->blk->ins[pc].op != (uint8_t)LT_IR_BAR)
                        nbar = pc;
                    break;
                }
                ST.rel[k] = 0u;
                if (!tick1(m, l, k, pc)) break;
                if (m->blk->ins[pc].op == (uint8_t)LT_IR_BAR) ST.pc[k] = pc + 1u;
                else                                         oneop(m, l, k, pc);
                prog = 1;
            }
        }
        if (ST.stop) return 0;
        if (live == 0u) return held != 0u;
        if (!prog) {
            if (held != 0u && nbar == m->blk->nins) return 1;
            sync1(m, l, nbar != m->blk->nins ? nbar : mpc);
        }
    }
}

static lt_res_t
fin(lt_lnch_t *l)
{
    assert(l != NULL);
    assert(ST.nlan <= LT_MAX_ILAN);

    if (lt_dbon()) {
        if (ST.wild) lt_dbfen(ST.bud, ST.sln, ST.spc);
        else {
            lt_dbdon(ST.bud, ST.sln);
            if (lt_dbhit()) lt_dbins(ST.spc);
        }
    }
    if (ST.wild) return LT_EBAD;
    if (l->trap >= 0)
        return LT_WHY(LT_W_TRAPPED, LT_EBAD, NULL, (uint32_t)l->trap,
                      (uint32_t)l->olane, 0u);
    return LT_OK;
}

/*
 * lt_ivrun — deterministically execute one work-group of a prepared block.
 *
 * @m: prepared VM module created by lt_ivini().
 * @l: launch descriptor supplying arguments, grid/local sizes, and buffers.
 * Returns LT_OK on completion or clean debugger stop, LT_EFULL on ceiling
 * overflow, or LT_EBAD on trap or memory fence violation.
 */
lt_res_t
lt_ivrun(const lt_ivm_t *m, lt_lnch_t *l)
{
    lt_res_t rc;

    assert(m != NULL && l != NULL);
    assert(m->blk != NULL);

    rc = prep(m, l);
    if (rc != LT_OK) return rc;
    (void)spin(m, l, 0);
    return fin(l);
}

lt_res_t
lt_ivbeg(const lt_ivm_t *m, lt_lnch_t *l)
{
    assert(m != NULL && l != NULL);
    assert(m->blk != NULL);

    return prep(m, l);
}

lt_res_t
lt_ivstp(const lt_ivm_t *m, lt_lnch_t *l, int *more)
{
    assert(m != NULL && l != NULL);
    assert(more != NULL);

    for (uint32_t k = 0u; k < ST.nlan; k++)
        ST.sl[k] = (ST.pc[k] < m->blk->nins) ? m->blk->ins[ST.pc[k]].line : 0u;
    JN = 0u;
    *more = spin(m, l, 1);
    if (*more) return ST.wild ? LT_EBAD : LT_OK;
    return fin(l);
}

void
lt_ivjon(int on)
{
    assert(on == 0 || on == 1);
    assert(JN <= LT_MAX_IVJ);

    JON = on;
    JN  = 0u;
}

uint32_t
lt_ivjn(void)
{
    assert(JN <= LT_MAX_IVJ);
    assert(JON == 0 || JON == 1);

    return JN;
}

const lt_ivjr_t *
lt_ivjr(uint32_t k)
{
    assert(JN <= LT_MAX_IVJ);
    assert(JON == 0 || JON == 1);

    return (k < JN) ? &JR[k] : NULL;
}

uint32_t
lt_ivat(const lt_ivm_t *m, uint32_t lane)
{
    assert(m != NULL);
    assert(m->blk != NULL);

    if (lane >= ST.nlan || ST.done[lane] != 0u) return UINT32_MAX;
    return ST.pc[lane];
}

void
lt_ivput(const lt_ivm_t *m, lt_lnch_t *l, uint32_t lane, int32_t v,
         uint64_t x)
{
    assert(m != NULL && l != NULL);
    assert(m->stride != 0u);

    if (l->slab == 0u || lane >= ST.nlan) return;
    if (v < 0 || (uint32_t)v >= m->nval) return;
    wrsl(m, l, lane, (uint32_t)v * 8u, x);
}

/*
 * lt_ivval — read a 64-bit SSA value slot from the most recent VM launch.
 *
 * @m:    prepared VM module used for the launch.
 * @l:    launch descriptor used for the launch.
 * @lane: linear lane index within the work-group.
 * @v:    SSA value index in [0, m->nval).
 * Returns the raw 64-bit slot bit pattern, or 0 if out of range.
 */
uint64_t
lt_ivval(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t lane, int32_t v)
{
    uint64_t ln;

    assert(m != NULL && l != NULL);
    assert(m->stride != 0u);

    ln = (uint64_t)l->lsz[0] * l->lsz[1] * l->lsz[2];
    if (l->slab == 0u || lane >= ln) return 0u;
    if (v < 0 || (uint32_t)v >= m->nval) return 0u;
    return rdv(m, l, lane, v);
}

/*
 * lt_ivmsk — build a 64-bit active execution bitmask for a wave of lanes.
 *
 * @m:    prepared VM module used for the launch.
 * @l:    launch descriptor used for the launch.
 * @base: starting linear lane index (clamped to at most 64 lanes).
 * Returns a bitmask whose bit k is 1 when lane (base + k) has exec != 0.
 */
uint64_t
lt_ivmsk(const lt_ivm_t *m, const lt_lnch_t *l, uint32_t base)
{
    uint64_t ln, msk = 0u;

    assert(m != NULL && l != NULL);
    assert(m->stride != 0u);

    ln = (uint64_t)l->lsz[0] * l->lsz[1] * l->lsz[2];
    if (l->slab == 0u || base >= ln) return 0u;
    for (uint32_t k = 0u; k < 64u && (uint64_t)(base + k) < ln; k++) {
        if (ST.done[base + k] == 0u && rdsl(m, l, base + k, m->xexo) != 0u)
            msk |= 1ull << k;
    }
    return msk;
}
