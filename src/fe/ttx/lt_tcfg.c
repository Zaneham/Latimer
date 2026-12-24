/*
 * lt_tcfg.c — the Tensix configuration unit and the RWC counters.
 *
 * The device state that decides which rows of Dst an SFPLOAD reads. Every
 * field carries a known bit, and a write this cannot model clears it.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_ttx.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Field access ---- */

static const lt_tst_t *ent(const lt_tcfg_t *c, uint32_t f)
{
    assert(c != NULL);
    assert(f < (uint32_t)LT_TS_COUNT);

    if ((uint32_t)c->arch >= (uint32_t)LT_T_COUNT) return NULL;
    return &lt_ttx_st[(uint32_t)c->arch][f];
}

static int here(const lt_tcfg_t *c, uint32_t f)
{
    const lt_tst_t *e = ent(c, f);

    assert(c != NULL);
    assert(f < (uint32_t)LT_TS_COUNT);

    return e != NULL && e->bank != (uint8_t)LT_TB_NONE;
}

int lt_tcgot(const lt_tcfg_t *c, uint32_t f)
{
    assert(c != NULL);
    assert(f < (uint32_t)LT_TS_COUNT);

    return here(c, f) && (c->got & ((uint64_t)1 << f)) != 0u;
}

uint32_t lt_tcval(const lt_tcfg_t *c, uint32_t f)
{
    assert(c != NULL);
    assert(f < (uint32_t)LT_TS_COUNT);

    return lt_tcgot(c, f) ? c->v[f] : 0u;
}

void lt_tcbad(lt_tcfg_t *c, uint32_t f)
{
    assert(c != NULL);
    assert(f < (uint32_t)LT_TS_COUNT);

    c->got &= ~((uint64_t)1 << f);
    c->v[f] = 0u;
}

lt_res_t lt_tcset(lt_tcfg_t *c, uint32_t f, uint32_t v)
{
    const lt_tst_t *e = ent(c, f);

    assert(c != NULL);
    assert(f < (uint32_t)LT_TS_COUNT);

    if (e == NULL || e->bank == (uint8_t)LT_TB_NONE) return LT_EISA;
    if (v > (e->mask >> e->sh)) return LT_EBAD;
    c->v[f] = v;
    c->got |= (uint64_t)1 << f;
    return LT_OK;
}

void lt_tcini(lt_tcfg_t *c, lt_tarch_t arch)
{
    assert(c != NULL);
    assert((uint32_t)arch < (uint32_t)LT_T_COUNT);

    memset(c, 0, sizeof *c);
    c->arch = arch;
}

/* ---- Poison ---- */

static void bank(lt_tcfg_t *c, lt_tbank_t b)
{
    assert(c != NULL);
    assert(b <= LT_TB_NONE);

    for (uint32_t f = 0; f < (uint32_t)LT_TS_COUNT; f++) {
        const lt_tst_t *e = ent(c, f);

        if (e != NULL && e->bank == (uint8_t)b) lt_tcbad(c, f);
    }
}

/* ---- Instruction fields ---- */

static int fld(const lt_tinst_t *i, const char *n, uint32_t *out)
{
    assert(i != NULL && n != NULL);
    assert(i->nf <= LT_MAX_TF);

    for (uint32_t k = 0; k < i->nf && k < LT_MAX_TF; k++)
        if (i->fnm[k] != NULL && strcmp(i->fnm[k], n) == 0) {
            *out = i->fv[k];
            return 1;
        }
    return 0;
}

/* ---- SETC16 and the Config writers ---- */

static void setc16(lt_tcfg_t *c, uint32_t reg, uint32_t v)
{
    assert(c != NULL);
    assert(v <= 0xFFFFu);

    for (uint32_t f = 0; f < (uint32_t)LT_TS_COUNT; f++) {
        const lt_tst_t *e = ent(c, f);

        if (e == NULL || e->bank != (uint8_t)LT_TB_THD) continue;
        if ((uint32_t)e->idx != reg) continue;
        c->v[f] = (v & e->mask) >> e->sh;
        c->got |= (uint64_t)1 << f;
    }
}

static void rmwcib(lt_tcfg_t *c, uint32_t reg, uint32_t k, uint32_t mask,
                   uint32_t data)
{
    uint32_t bm = (mask & 0xFFu) << (8u * k);
    uint32_t bd = (data & 0xFFu) << (8u * k);

    assert(c != NULL);
    assert(k < 4u);

    for (uint32_t f = 0; f < (uint32_t)LT_TS_COUNT; f++) {
        const lt_tst_t *e = ent(c, f);
        uint32_t        w;

        if (e == NULL || e->bank != (uint8_t)LT_TB_CFG) continue;
        if ((uint32_t)e->idx != reg || (e->mask & bm) == 0u) continue;
        if ((e->mask & ~bm) != 0u && !lt_tcgot(c, f)) { lt_tcbad(c, f); continue; }
        w = (c->v[f] << e->sh) & e->mask;
        w = (w & ~bm) | (bd & bm & e->mask);
        c->v[f] = (w & e->mask) >> e->sh;
        c->got |= (uint64_t)1 << f;
    }
}

/* ---- RWC ---- */

static void setrwc(lt_tcfg_t *c, const lt_tinst_t *i)
{
    uint32_t cr = 0u, d = 0u, bm = 0u, nv, src;

    assert(c != NULL && i != NULL);
    assert(i->nf <= LT_MAX_TF);

    (void)fld(i, "rwc_cr", &cr);
    (void)fld(i, "rwc_d", &d);
    (void)fld(i, "BitMask", &bm);
    if ((bm & ~0xFu) != 0u) lt_tcbad(c, LT_TS_RWCSP);
    if ((bm & 4u) == 0u && (cr & 8u) == 0u) return;
    src = ((cr & 8u) != 0u) ? (uint32_t)LT_TS_RWCDST
        : ((cr & 4u) != 0u) ? (uint32_t)LT_TS_RWCDCR : (uint32_t)LT_TS_COUNT;
    if (src != (uint32_t)LT_TS_COUNT && !lt_tcgot(c, src)) {
        lt_tcbad(c, LT_TS_RWCDST);
        lt_tcbad(c, LT_TS_RWCDCR);
        return;
    }
    nv = d + (src != (uint32_t)LT_TS_COUNT ? lt_tcval(c, src) : 0u);
    (void)lt_tcset(c, LT_TS_RWCDST, nv & 0x3FFu);
    (void)lt_tcset(c, LT_TS_RWCDCR, nv & 0x3FFu);
}

static void incrwc(lt_tcfg_t *c, const lt_tinst_t *i)
{
    uint32_t cr = 0u, d = 0u;

    assert(c != NULL && i != NULL);
    assert(i->nf <= LT_MAX_TF);

    (void)fld(i, "rwc_cr", &cr);
    (void)fld(i, "rwc_d", &d);
    if ((cr & 4u) != 0u) {
        if (!lt_tcgot(c, LT_TS_RWCDCR)) { lt_tcbad(c, LT_TS_RWCDST); return; }
        (void)lt_tcset(c, LT_TS_RWCDCR, (lt_tcval(c, LT_TS_RWCDCR) + d) & 0x3FFu);
        (void)lt_tcset(c, LT_TS_RWCDST, lt_tcval(c, LT_TS_RWCDCR));
        return;
    }
    if (!lt_tcgot(c, LT_TS_RWCDST)) return;
    (void)lt_tcset(c, LT_TS_RWCDST, (lt_tcval(c, LT_TS_RWCDST) + d) & 0x3FFu);
}

/* ---- Address modifiers ---- */

static void amdst(lt_tcfg_t *c, uint32_t w)
{
    uint32_t inc = w & 0x3FFu;

    assert(c != NULL);
    assert(w <= 0xFFFFu);

    if ((w & 0x800u) != 0u) {
        (void)lt_tcset(c, LT_TS_RWCDST, 0u);
        (void)lt_tcset(c, LT_TS_RWCDCR, 0u);
        return;
    }
    if (!lt_tcgot(c, LT_TS_RWCDST) || !lt_tcgot(c, LT_TS_RWCDCR)) {
        lt_tcbad(c, LT_TS_RWCDST);
        lt_tcbad(c, LT_TS_RWCDCR);
        return;
    }
    if ((w & 0x1000u) != 0u) {
        (void)lt_tcset(c, LT_TS_RWCDST, (lt_tcval(c, LT_TS_RWCDST) + inc) & 0x3FFu);
        (void)lt_tcset(c, LT_TS_RWCDCR, lt_tcval(c, LT_TS_RWCDST));
    } else if ((w & 0x400u) != 0u) {
        (void)lt_tcset(c, LT_TS_RWCDCR, (lt_tcval(c, LT_TS_RWCDCR) + inc) & 0x3FFu);
        (void)lt_tcset(c, LT_TS_RWCDST, lt_tcval(c, LT_TS_RWCDCR));
    } else {
        (void)lt_tcset(c, LT_TS_RWCDST, (lt_tcval(c, LT_TS_RWCDST) + inc) & 0x3FFu);
    }
}

static void amrwc(lt_tcfg_t *c)
{
    lt_tcbad(c, LT_TS_RWCDST);
    lt_tcbad(c, LT_TS_RWCDCR);
    lt_tcbad(c, LT_TS_RWCXB);
}

static void amod(lt_tcfg_t *c, uint32_t k)
{
    uint32_t x = k;

    assert(c != NULL);
    assert(k < 8u);

    if (here(c, LT_TS_RWCXB)) {
        if (!lt_tcgot(c, LT_TS_RWCXB) || !lt_tcgot(c, LT_TS_AMODSET)) {
            amrwc(c);
            return;
        }
        if (lt_tcval(c, LT_TS_RWCXB) != 0u || lt_tcval(c, LT_TS_AMODSET) != 0u)
            x = (k & 3u) + 4u;
    }
    if (x >= LT_MAX_TAMOD
        || !lt_tcgot(c, (uint32_t)LT_TS_AMOD0 + x)
        || !lt_tcgot(c, (uint32_t)LT_TS_BIAS0 + x)) {
        amrwc(c);
        return;
    }
    amdst(c, lt_tcval(c, (uint32_t)LT_TS_AMOD0 + x));
    if (!here(c, LT_TS_RWCXB)) return;
    if ((lt_tcval(c, (uint32_t)LT_TS_BIAS0 + x) & 0x10u) != 0u)
        (void)lt_tcset(c, LT_TS_RWCXB, 0u);
    else if ((lt_tcval(c, (uint32_t)LT_TS_BIAS0 + x) & 3u) != 0u)
        (void)lt_tcset(c, LT_TS_RWCXB, lt_tcval(c, LT_TS_RWCXB) ^ 1u);
}

/* ---- Semaphores ---- */

static int semsel(const lt_tinst_t *i, uint32_t *m)
{
    uint32_t s = 0u;

    assert(i != NULL && m != NULL);
    assert(i->mnem != NULL);

    if (!fld(i, "sem_sel", &s) || s > 0xFFu) return 0;
    *m = s;
    return 1;
}

static void semone(lt_tcfg_t *c, const lt_tinst_t *i, uint32_t k, char w)
{
    uint32_t f = (uint32_t)LT_TS_SEM0 + k, x = (uint32_t)LT_TS_SMAX0 + k;
    uint32_t a = 0u, b = 0u;

    assert(c != NULL && i != NULL);
    assert(k < 8u);

    /* per tt-isa TensixCoprocessor/SEMINIT.md */
    if (w == 'I') {
        lt_tcbad(c, f);
        lt_tcbad(c, x);
        if (!fld(i, "init_value", &a) || !fld(i, "max_value", &b)) return;
        (void)lt_tcset(c, f, a);
        (void)lt_tcset(c, x, b);
        return;
    }
    if (!lt_tcgot(c, f)) return;
    a = lt_tcval(c, f);
    /* per tt-isa TensixCoprocessor/SEMPOST.md */
    if (w == 'P' && a < 15u) a++;
    /* per tt-isa TensixCoprocessor/SEMGET.md */
    if (w == 'G' && a > 0u) a--;
    (void)lt_tcset(c, f, a);
}

static int semop(lt_tcfg_t *c, const lt_tinst_t *i)
{
    uint32_t m = 0u;
    char     w;

    assert(c != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (strcmp(i->mnem, "SEMINIT") == 0)      w = 'I';
    else if (strcmp(i->mnem, "SEMPOST") == 0) w = 'P';
    else if (strcmp(i->mnem, "SEMGET") == 0)  w = 'G';
    else return 0;

    if (!semsel(i, &m)) { bank(c, LT_TB_SYN); return 1; }
    for (uint32_t k = 0; k < 8u; k++)
        if (((m >> k) & 1u) != 0u) semone(c, i, k, w);
    return 1;
}

lt_res_t lt_tcwai(const lt_tcfg_t *c, const lt_tinst_t *i, uint32_t at)
{
    uint32_t m = 0u, cd = 0u;

    assert(c != NULL && i != NULL);
    assert(i->mnem != NULL);

    /* per tt-isa TensixCoprocessor/SEMWAIT.md */
    if (!semsel(i, &m) || !fld(i, "wait_sem_cond", &cd) || cd == 0u)
        return LT_WA(LT_W_NORULE, LT_EHOLE, i->mnem, at);
    for (uint32_t k = 0; k < 8u; k++) {
        uint32_t f = (uint32_t)LT_TS_SEM0 + k, x = (uint32_t)LT_TS_SMAX0 + k;

        if (((m >> k) & 1u) == 0u) continue;
        if (!lt_tcgot(c, f))
            return LT_WHY(LT_W_NOSTATE, LT_EHOLE, lt_ttx_stnm[f], at, 0u, 0u);
        if ((cd & 2u) != 0u && !lt_tcgot(c, x))
            return LT_WHY(LT_W_NOSTATE, LT_EHOLE, lt_ttx_stnm[x], at, 0u, 0u);
        if (((cd & 1u) != 0u && lt_tcval(c, f) == 0u)
            || ((cd & 2u) != 0u && lt_tcval(c, f) >= lt_tcval(c, x)))
            return LT_WHY(LT_W_HNOWAIT, LT_EHOLE, lt_ttx_stnm[f], at,
                          lt_tcval(c, f), cd);
    }
    return LT_OK;
}

/* ---- One instruction against the model ---- */

static int rmwof(const char *m)
{
    assert(m != NULL);

    if (strncmp(m, "RMWCIB", 6u) != 0) return -1;
    if (m[6] < '0' || m[6] > '3' || m[7] != '\0') return -1;
    return m[6] - '0';
}

int lt_tccfg(lt_tcfg_t *c, const lt_tinst_t *i)
{
    uint32_t a = 0u, b = 0u, d = 0u;
    int      k;

    assert(c != NULL && i != NULL);
    assert(i->mnem != NULL);

    if (strcmp(i->mnem, "SETC16") == 0) {
        if (!fld(i, "setc16_reg", &a) || !fld(i, "setc16_value", &b)) {
            bank(c, LT_TB_THD);
            bank(c, LT_TB_CFG);
            return 1;
        }
        d = lt_tcval(c, LT_TS_STATEID);
        setc16(c, a, b);
        if (d != lt_tcval(c, LT_TS_STATEID) || !lt_tcgot(c, LT_TS_STATEID))
            bank(c, LT_TB_CFG);
        return 1;
    }
    if (strcmp(i->mnem, "WRCFG") == 0 || strcmp(i->mnem, "STREAMWRCFG") == 0
        || strcmp(i->mnem, "CFGSHIFTMASK") == 0) {
        bank(c, LT_TB_CFG);
        return 1;
    }
    k = rmwof(i->mnem);
    if (k >= 0) {
        if (fld(i, "CfgRegAddr", &a) && fld(i, "Mask", &b) && fld(i, "Data", &d))
            rmwcib(c, a, (uint32_t)k, b, d);
        else bank(c, LT_TB_CFG);
        return 1;
    }
    if (semop(c, i) != 0) return 1;
    if (strcmp(i->mnem, "SETRWC") == 0)  { setrwc(c, i); return 1; }
    if (strcmp(i->mnem, "INCRWC") == 0)  { incrwc(c, i); return 1; }
    if (strcmp(i->mnem, "RDCFG") == 0)   { return 1; }
    if (strcmp(i->mnem, "SFPCONFIG") == 0) {
        if (!fld(i, "config_dest", &a) || a == 15u) bank(c, LT_TB_LAN);
        return 0;
    }
    if (strcmp(i->mnem, "SFPLOADMACRO") == 0) bank(c, LT_TB_LAN);
    if (strstr(i->mnem, "RWC") != NULL) amrwc(c);
    if (fld(i, "addr_mode", &a)) amrwc(c);
    if (strcmp(i->mnem, "SFPLOAD") != 0 && strcmp(i->mnem, "SFPSTORE") != 0
        && fld(i, "sfpu_addr_mode", &a)) amrwc(c);
    return 0;
}

/* ---- SFPCONFIG ---- */

lt_res_t lt_tscfg(const lt_tinst_t *i, uint32_t at)
{
    uint32_t d = 0u;

    assert(i != NULL);
    assert(i->mnem != NULL);

    if (!fld(i, "config_dest", &d))
        return LT_WHY(LT_W_NOSLOT, LT_EHOLE, "config_dest", at, 0u, 0u);
    /* per tt-isa TensixCoprocessor/SFPCONFIG.md */
    if (d == 15u)
        return LT_WA(LT_W_BADEXEC, LT_EHOLE, "laneconfig", at);
    return LT_OK;
}

/* ---- Dst geometry ---- */

static uint32_t adj16(const lt_tcfg_t *c, uint32_t r)
{
    assert(c != NULL);
    assert(r < LT_T_DROW);

    if (c->arch != LT_T_BLACKHOLE || lt_tcval(c, LT_TS_REMAP) == 0u) return r;
    return (r & 0x3C7u) ^ ((r & 0x030u) >> 1) ^ ((r & 0x008u) << 2);
}

static uint32_t adj32(const lt_tcfg_t *c, uint32_t r)
{
    uint32_t x = adj16(c, r);

    assert(c != NULL);
    assert(r < LT_T_DROW);

    if (c->arch == LT_T_BLACKHOLE && lt_tcval(c, LT_TS_SWZL32) != 0u)
        x = (x & 0x3F3u) ^ ((x & 0x018u) >> 1) ^ ((x & 0x004u) << 1);
    return ((x & 0x1F8u) << 1) | (x & 0x207u);
}

static int want(const lt_tcfg_t *c, const uint32_t *f, uint32_t n, uint32_t *bad)
{
    assert(c != NULL && f != NULL && bad != NULL);
    assert(n > 0u);

    for (uint32_t k = 0; k < n; k++) {
        if (!here(c, f[k])) continue;
        if (lt_tcgot(c, f[k])) continue;
        *bad = f[k];
        return 0;
    }
    return 1;
}

static uint32_t base(const lt_tcfg_t *c, uint32_t imm)
{
    uint32_t sp = 0u;

    assert(c != NULL);
    assert((uint32_t)c->arch < (uint32_t)LT_T_COUNT);

    if (here(c, LT_TS_RWCSP))
        sp = (lt_tcval(c, LT_TS_RWCSP) + lt_tcval(c, LT_TS_SPBASE)) & 0x3FFu;
    return (imm + lt_tcval(c, LT_TS_DSTOFF) + lt_tcval(c, LT_TS_RWCDST)
            + lt_tcval(c, LT_TS_DSTBASE) + (sp & 3u)) & 0x3FFu;
}

static lt_res_t srcb(const lt_tcfg_t *c, uint32_t at, uint8_t *bits, uint8_t *cv)
{
    static const uint32_t need[] = { LT_TS_FP32EN, LT_TS_SRCBOVR, LT_TS_SRCBVAL,
                                     LT_TS_SRCB1, LT_TS_SFPFMTE, LT_TS_SFPFMTB };
    uint32_t bad = 0u, f;

    assert(c != NULL);
    assert(bits != NULL && cv != NULL);

    if (!want(c, need, 6u, &bad))
        return LT_WHY(LT_W_NOSTATE, LT_EHOLE, lt_ttx_stnm[bad], at, 0u, 0u);
    if (lt_tcval(c, LT_TS_FP32EN) != 0u) { *bits = 32u; *cv = LT_TD_FP32; return LT_OK; }
    f = lt_tcval(c, LT_TS_SRCBOVR) != 0u ? lt_tcval(c, LT_TS_SRCBVAL)
                                         : lt_tcval(c, LT_TS_SRCB1);
    if (here(c, LT_TS_SFPFMTE) && lt_tcval(c, LT_TS_SFPFMTE) != 0u)
        f = lt_tcval(c, LT_TS_SFPFMTB);
    if (f == 0u || f == 4u || f == 5u || f == 6u || f == 8u || f == 9u
        || f == 11u || f == 12u) {
        *bits = 16u; *cv = LT_TD_BF16; return LT_OK;
    }
    return LT_WHY(LT_W_DSTFMT, LT_EHOLE, "srcb", at, f, 0u);
}

lt_res_t lt_tcadr(lt_tcfg_t *c, const lt_tinst_t *i, uint32_t at, int st,
                  lt_tdst_t *out)
{
    static const uint32_t need[] = { LT_TS_DSTOFF, LT_TS_RWCDST, LT_TS_DSTBASE,
                                     LT_TS_RWCSP, LT_TS_SPBASE, LT_TS_REMAP,
                                     LT_TS_SWZL32, LT_TS_BLKRD, LT_TS_BLKWR,
                                     LT_TS_RDCOLX, LT_TS_WRCOLX, LT_TS_DESTIDX,
                                     LT_TS_STATEID };
    uint32_t m0 = 0u, im = 0u, am = 0u, bad = 0u, a;
    const lt_tdf_t *d;
    lt_res_t r;

    assert(c != NULL && i != NULL && out != NULL);
    assert((uint32_t)c->arch < (uint32_t)LT_T_COUNT);

    if (c->arch != LT_T_WORMHOLE && c->arch != LT_T_BLACKHOLE) return LT_EISA;
    if (!fld(i, "instr_mod0", &m0) || !fld(i, "dest_reg_addr", &im)
        || !fld(i, "sfpu_addr_mode", &am)) return LT_EBAD;
    if (!want(c, need, 13u, &bad))
        return LT_WHY(LT_W_NOSTATE, LT_EHOLE, lt_ttx_stnm[bad], at, 0u, 0u);
    if (lt_tcval(c, LT_TS_BLKRD) != 0u || lt_tcval(c, LT_TS_BLKWR) != 0u
        || lt_tcval(c, LT_TS_DESTIDX) != 0u)
        return LT_WHY(LT_W_NOSTATE, LT_EHOLE, "laneconfig", at, 0u, 0u);

    d = &lt_ttx_dfmt[(uint32_t)c->arch][m0 & 15u];
    out->bits = st ? d->sbits : d->lbits;
    out->conv = st ? d->sconv : d->lconv;
    if (out->conv == (uint8_t)LT_TD_SRCB) {
        r = srcb(c, at, &out->bits, &out->conv);
        if (r != LT_OK) return r;
        if (st && out->conv == (uint8_t)LT_TD_FP32) out->conv = (uint8_t)LT_TD_TOFP32;
        if (st && out->conv == (uint8_t)LT_TD_BF16) out->conv = (uint8_t)LT_TD_TOBF16;
    }
    a = base(c, im);
    out->odd = ((a & 2u) != 0u
                || lt_tcval(c, st ? LT_TS_WRCOLX : LT_TS_RDCOLX) != 0u) ? 1u : 0u;
    out->row  = (out->bits == 32u) ? adj32(c, a & ~3u) : adj16(c, a & ~3u);
    out->row2 = out->row + 8u;
    amod(c, am & 7u);
    return LT_OK;
}
