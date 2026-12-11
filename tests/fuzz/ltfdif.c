/*
 * ltfdif.c — one generated block through both, and the diff.
 *
 * The comparison surface is everything a launch can be seen to have done:
 * the two argument buffers, the shared region, and every lane's slot.
 *
 * (c) 2026 Zane Hambly.
 */

#include "ltfz.h"
#include "lt_ir.h"
#if defined(__riscv)
#include "lt_rv.h"
#define HMOD  lt_rmod_t
#define HINI  lt_rini
#define HEMIT lt_remit
#define HRUN  lt_rrun
#define HNAME "rv64"
#elif defined(__aarch64__)
#include "lt_sve.h"
#define HMOD  lt_smod_t
#define HINI  lt_sini
#define HEMIT lt_semit
#define HRUN  lt_srun
#define HNAME "aarch64"
#else
#include "lt_x86.h"
#define HMOD  lt_xmod_t
#define HINI  lt_xini
#define HEMIT lt_xemit
#define HRUN  lt_xrun
#define HNAME "x86"
#endif
#include "lt_dbg.h"
#include "lt_ivm.h"
#include <string.h>
#include <stdio.h>
#include <assert.h>

/* ---- State ---- */

#define FZ_GUARD 4096u
#define FZ_MARK  0xA5u

static lt_blk_t  B;
static lt_blk_t  R;
static fz_gen_t  G;
static fz_mac_t  M;
static HMOD X;
static lt_lnch_t LN;
static uint8_t   HB[FZ_GUARD + FZ_ADDR + FZ_GUARD];
static uint8_t   SEED[FZ_ADDR];
static uint64_t  SLAB[FZ_SLAB / 8u];

static const uint32_t LSZ[3] = { FZ_LANE, 1u, 1u };
static const uint32_t GSZ[3] = { 3u, 2u, 1u };
static const uint32_t GID[3] = { 1u, 0u, 0u };

static char WHAT[128];
static lt_ivm_t  IV;
static lt_lnch_t IL;
static int       IVON;
static int       IVST;

static const char *hnm(void)
{
    return IVON ? "ivm" : HNAME;
}

static uint8_t *hbase(void)
{
    return HB + FZ_GUARD;
}

static uint32_t tiled(uint32_t ln)
{
    uint32_t w = (X.wlan != 0u) ? X.wlan : 1u;

    assert(w <= 64u);
    assert(ln != 0u);

    return ((ln + w - 1u) / w) * w;
}

static void fill(uint64_t sd)
{
    uint64_t s = sd ^ 0xD1B54A32D192ED03ull;

    for (uint32_t i = 0; i < FZ_ADDR; i++) {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        SEED[i] = (uint8_t)(s >> 33);
    }
}

/* ---- The native back end ---- */

static int onhost(const lt_blk_t *b)
{
    uint32_t ln, need;

    HINI(&X);
    if (HEMIT(&X, b) != LT_OK) return 0;

    ln   = FZ_LANE;
    need = tiled(ln) * X.stride + X.smem;
    if (need > FZ_SLAB || b->nval > FZ_MAXV) return 0;

    memset(SLAB, 0, need);
    memset(HB, FZ_MARK, sizeof HB);
    memcpy(hbase(), SEED, FZ_ADDR);
    memset(&LN, 0, sizeof LN);
    LN.slab   = (uint64_t)(uintptr_t)SLAB;
    LN.arg[0] = (uint64_t)(uintptr_t)hbase();
    LN.arg[1] = (uint64_t)(uintptr_t)(hbase() + FZ_MEM);
    for (uint32_t i = 0; i < 3u; i++) {
        LN.lsz[i] = LSZ[i];
        LN.gsz[i] = GSZ[i];
        LN.gid[i] = GID[i];
    }
    {
        lt_res_t r = HRUN(&X, &LN);

        return r == LT_OK || (r == LT_EBAD && LN.trap >= 0);
    }
}

/* ---- The Lingua VM ---- */

static int onivm(const lt_blk_t *b)
{
    lt_res_t r;

    assert(b != NULL);
    assert(b->nins > 0u);

    if (b->nval > FZ_MAXV || lt_ivini(&IV, b) != LT_OK) return 0;
    memset(HB, FZ_MARK, sizeof HB);
    memcpy(hbase(), SEED, FZ_ADDR);
    memset(&IL, 0, sizeof IL);
    IL.arg[0] = (uint64_t)(uintptr_t)hbase();
    IL.arg[1] = (uint64_t)(uintptr_t)(hbase() + FZ_MEM);
    for (uint32_t i = 0; i < 3u; i++) {
        IL.lsz[i] = LSZ[i];
        IL.gsz[i] = GSZ[i];
        IL.gid[i] = GID[i];
    }
    if (!IVST) r = lt_ivrun(&IV, &IL);
    else {
        int more = 1;

        r = lt_ivbeg(&IV, &IL);
        for (uint32_t k = 0u; r == LT_OK && more && k < FZ_STEP; k++)
            r = lt_ivstp(&IV, &IL, &more);
    }
    return r == LT_OK || (r == LT_EBAD && IL.trap >= 0);
}

static int run1(const lt_blk_t *b)
{
    return IVON ? onivm(b) : onhost(b);
}

static int fence(void)
{
    for (uint32_t i = 0; i < FZ_GUARD; i++)
        if (HB[i] != FZ_MARK || HB[FZ_GUARD + FZ_ADDR + i] != FZ_MARK) {
            (void)snprintf(WHAT, sizeof WHAT,
                           "%s wrote outside the argument buffers", hnm());
            return 1;
        }
    return 0;
}

static uint64_t slotof(uint32_t l, int32_t v)
{
    uint64_t r = 0u;
    uint32_t w = (X.wlan != 0u) ? X.wlan : 1u;

    if (IVON) return lt_ivval(&IV, &IL, l, v);

    memcpy(&r, (const uint8_t *)SLAB + (l / w) * w * X.stride
                                     + (l % w) * X.lstp
                                     + (uint32_t)X.slot[v], sizeof r);
    return r;
}

/* ---- The comparison ---- */

static int diff(const lt_blk_t *b)
{
    uint32_t ln = FZ_LANE;
    const uint8_t *sh = (const uint8_t *)SLAB + tiled(ln) * X.stride;
    uint32_t ns = X.smem;

    if (IVON) {
        sh = (const uint8_t *)(uintptr_t)IL.slab + ln * IV.stride;
        ns = IV.smsz;
    }

    if (fence()) return 1;

    for (uint32_t i = 0; i < FZ_ADDR; i++)
        if (hbase()[i] != M.mem[i]) {
            (void)snprintf(WHAT, sizeof WHAT,
                           "%s byte %u: %s %02X, interp %02X",
                           (i < FZ_MEM) ? "arg0" : "arg1", i, hnm(),
                           hbase()[i], M.mem[i]);
            return 1;
        }
    for (uint32_t i = 0; i < ns && i < FZ_SHM; i++)
        if (sh[i] != M.shm[i]) {
            (void)snprintf(WHAT, sizeof WHAT,
                           "shared byte %u: %s %02X, interp %02X", i,
                           hnm(), sh[i], M.shm[i]);
            return 1;
        }
    for (uint32_t l = 0; l < ln; l++)
        for (uint32_t v = 0; v < b->nval; v++) {
            uint64_t a = slotof(l, (int32_t)v);
            uint64_t c = M.sl[l][v];

            if (a == c) continue;
            (void)snprintf(WHAT, sizeof WHAT,
                           "lane %u value %u: %s %016llX, interp %016llX",
                           l, v, hnm(), (unsigned long long)a,
                           (unsigned long long)c);
            return 1;
        }
    return 0;
}

static int hung(const lt_blk_t *b)
{
    int r;

    lt_dbarm(1);
    lt_dbbud((int64_t)(8u * M.step + 200000u));
    r = run1(b) ? lt_dbhit() : 0;
    lt_dbarm(0);
    return r;
}

static int cmp1(const lt_blk_t *b, fz_cov_t *c)
{
    memcpy(M.mem, SEED, FZ_ADDR);
    M.arg[0] = (uint64_t)(uintptr_t)hbase();
    M.arg[1] = (uint64_t)(uintptr_t)(hbase() + FZ_MEM);
    for (uint32_t i = 0; i < 3u; i++) {
        M.lsz[i] = LSZ[i];
        M.gsz[i] = GSZ[i];
        M.gid[i] = GID[i];
    }
    fz_run(&M, b, FZ_LANE);
    if (M.err != 0u) {
        (void)snprintf(WHAT, sizeof WHAT, "interpreter stopped, code %u",
                       M.err);
        return 2;
    }
    if (hung(b)) {
        (void)snprintf(WHAT, sizeof WHAT,
                       "%s never finished; the interpreter took %llu steps",
                       hnm(), (unsigned long long)M.step);
        return 1;
    }
    if (!run1(b)) return 0;
    if (c != NULL) { c->emit++; c->ran++; }
    return diff(b);
}

/* ---- Reduction ---- */

static int held(const lt_blk_t *b, int32_t v)
{
    for (uint32_t i = 0; i < b->nins; i++) {
        const lt_bin_t *n = &b->ins[i];
        lt_iclass_t     k = lt_ir_ops[n->op].cls;

        if (k != LT_IC_MEM && k != LT_IC_ATOM) continue;
        if ((lt_ir_ops[n->op].flags & LT_IF_SINK) != 0u) {
            if (n->a[0] == v || n->a[1] == v) return 1;
        } else if (n->a[1] == v || n->a[2] == v) {
            return 1;
        }
    }
    return 0;
}

static void drop(const lt_blk_t *s, lt_blk_t *d, uint32_t at)
{
    memcpy(d, s, sizeof *d);
    d->nins = 0u;
    for (uint32_t i = 0; i < s->nins; i++) {
        if (i == at) continue;
        d->ins[d->nins++] = s->ins[i];
    }
    for (uint32_t i = 0; i < d->nlbl; i++)
        if (d->lbl[i].at > (int32_t)at) d->lbl[i].at--;
}

static void reduce(void)
{
    for (uint32_t pass = 0; pass < 6u; pass++) {
        uint32_t cut = 0u;

        for (uint32_t i = 0; i < B.nins; i++) {
            const lt_bin_t *n = &B.ins[i];

            if ((lt_ir_ops[n->op].flags & LT_IF_SINK) == 0u && n->na > 0u
                && held(&B, n->a[0])) continue;
            drop(&B, &R, i);
            if (lt_bfix(&R) != LT_OK || cmp1(&R, NULL) != 1) continue;
            memcpy(&B, &R, sizeof B);
            cut++;
            i--;
        }
        if (cut == 0u) return;
    }
}

/* ---- Entry ---- */

int
fz_one(uint64_t sd, uint32_t pin, fz_cov_t *c, int loud)
{
    assert(c != NULL);
    assert(FZ_ADDR > FZ_MEM);

    if (loud < 0)
        (void)fprintf(stderr, "seed 0x%016llX\n", (unsigned long long)sd);
    fill(sd);
    if (!fz_gen(&G, &B, c, sd, pin)) return 0;
    if (!cmp1(&B, c)) return 0;

    if (loud != 0) {
        printf("\nDISAGREEMENT  seed 0x%016llX  pin %u\n",
               (unsigned long long)sd, pin);
        printf("  %s\n", WHAT);
        (void)fflush(stdout);
    }
    if (loud > 1) {
        reduce();
        (void)cmp1(&B, NULL);
        printf("  reduced to %u instructions, %u values\n", B.nins, B.nval);
        printf("  %s\n", WHAT);
        lt_bdump(stdout, &B);
        (void)fflush(stdout);
    }
    return 1;
}

int
fz_two(const lt_blk_t *b, uint64_t sd)
{
    assert(b != NULL);
    assert(b->nins > 0u);

    fill(sd);
    return cmp1(b, NULL);
}

void
fz_ivm(int on)
{
    IVON = (on != 0);
    IVST = (on > 1);
}

const char *
fz_what(void)
{
    assert(sizeof WHAT > 1u);
    assert(WHAT[sizeof WHAT - 1u] == 0);

    return WHAT;
}

int
fz_soak(uint64_t sd, uint64_t n, uint32_t pin, fz_cov_t *c, int loud)
{
    uint64_t bad = 0u;

    assert(c != NULL);
    assert(n > 0u);

    for (uint64_t i = 0; i < n; i++) {
        if (fz_one(sd + i, pin, c, loud)) {
            bad++;
            if (loud > 1) return (int)bad;
        }
    }
    return (int)bad;
}

void
fz_rep(FILE *f, const fz_cov_t *c)
{
    uint32_t no = 0u, nt = 0u, nm = 0u, nr = 0u, ns = 0u;

    assert(f != NULL && c != NULL);

    for (uint32_t i = 0; i < (uint32_t)LT_IR_COUNT; i++) if (c->op[i]) no++;
    for (uint32_t i = 0; i < (uint32_t)LT_IT_COUNT; i++) if (c->ty[i]) nt++;
    for (uint32_t i = 0; i < (uint32_t)LT_CM_COUNT; i++) if (c->md[i]) nm++;
    for (uint32_t i = 0; i < (uint32_t)LT_RM_COUNT; i++) if (c->rm[i]) nr++;
    for (uint32_t i = 0; i < (uint32_t)LT_SR_COUNT; i++) if (c->sr[i]) ns++;

    (void)fprintf(f, "  %llu blocks, %llu emitted, %llu ran, %llu ops\n",
                  (unsigned long long)c->blk, (unsigned long long)c->emit,
                  (unsigned long long)c->ran, (unsigned long long)c->ins);
    (void)fprintf(f, "  reached %u/%u operations, %u/%u types, %u/%u modes,"
                  " %u/%u roundings, %u/%u sregs\n", no,
                  (uint32_t)LT_IR_COUNT, nt, (uint32_t)LT_IT_COUNT, nm,
                  (uint32_t)LT_CM_COUNT, nr, (uint32_t)LT_RM_COUNT, ns,
                  (uint32_t)LT_SR_COUNT);

    for (uint32_t i = 0; i < (uint32_t)LT_IR_COUNT; i++)
        if (c->op[i] == 0u) (void)fprintf(f, "  never reached: %s\n",
                                          lt_irnm(i));
}
