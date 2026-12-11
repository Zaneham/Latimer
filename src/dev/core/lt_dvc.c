/*
 * lt_dvc.c — the devices come up, answer for themselves, and go down.
 *
 * (c) 2026 Zane Hambly.
 */

#include "dvc.h"
#include "lt_why.h"
#include "lt_obs.h"
#include "lt_nvd.h"
#include "lt_amdd.h"
#include "lt_gcn.h"
#include "gcn_tgt.h"
#include "kfd_ids.h"
#include "lt_cfg.h"
#include "cfg_ids.h"
#include <string.h>
#include <assert.h>

/* ---- State ---- */

lt_dvst_t LT_DV[LT_MAX_DEV];

static uint32_t NDEV;

/* ---- Apertures, one set per device ---- */

uint64_t
lt_dvdb(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->gpu != 0u);

    return ((uint64_t)LT_MM_TYPE_DOORBELL << 62) | ((uint64_t)d->gpu << 46);
}

uint64_t
lt_dvmm(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->gpu != 0u);

    return ((uint64_t)LT_MM_TYPE_MMIO << 62) | ((uint64_t)d->gpu << 46);
}

uint64_t
lt_dvhnd(const lt_dvst_t *d, uint64_t i)
{
    assert(d != NULL);
    assert(d->gpu != 0u);

    return ((uint64_t)d->gpu << 32) | i;
}

/* ---- Coming up ---- */

static uint32_t gfxver(const char *nm)
{
    uint32_t n = (uint32_t)strlen(nm);
    uint32_t maj = 0u, mnr, stp;

    assert(nm != NULL);
    assert(n >= 3u);

    if (n < 3u) return 0u;
    for (uint32_t i = 0u; i + 2u < n; i++) maj = maj * 10u + (uint32_t)(nm[i] - '0');
    mnr = (uint32_t)(nm[n - 2u] - '0');
    stp = (nm[n - 1u] >= 'a') ? 10u + (uint32_t)(nm[n - 1u] - 'a')
                              : (uint32_t)(nm[n - 1u] - '0');
    return maj * 10000u + mnr * 100u + stp;  /* per linux k_kfd_device.c:348 */
}

static void ident(lt_dvst_t *d, uint32_t tgt)
{
    const char *nm;

    assert(d != NULL);
    assert(d->gpu != 0u);

    nm = lt_gcn_tnm[tgt];
    (void)snprintf(d->isab, sizeof d->isab, "%s%s", LT_DV_TRIP, nm);
    (void)snprintf(d->namb, sizeof d->namb, "%s%s", LT_DV_PFX, nm);

    d->nod.gpu    = d->gpu;
    d->nod.node   = LT_DV_NODE + d->ix;
    d->nod.vend   = LT_DV_VEND;
    d->nod.devi   = 0u;
    d->nod.gfxver = gfxver(nm + 3u);
    d->nod.tgt    = tgt;
    d->nod.kmaj   = LT_DV_KMAJ;
    d->nod.kmin   = LT_DV_KMIN;
    d->nod.tick   = LT_DV_TICK;
    d->nod.isa    = d->isab;
    d->nod.name   = d->namb;
}

lt_res_t
lt_dvadb(uint32_t gpu, uint32_t tgt, lt_laene_eng_t eng, lt_dvst_t **out)
{
    lt_dvst_t *d;
    lt_res_t   rc;

    assert(out != NULL);
    assert(LT_MAX_DEV > 0u);

    if (gpu == 0u || gpu > 0xFFFFu)
        return LT_WHY(LT_W_KBADGPU, LT_EBAD, "device", 0u, gpu, 0xFFFFu);
    if (lt_dvsel(gpu) != NULL)
        return LT_WHY(LT_W_KBADGPU, LT_EBAD, "device", 0u, gpu, NDEV);
    if (NDEV >= LT_MAX_DEV)
        return LT_WHY(LT_W_KDEVFULL, LT_EFULL, "device", 0u, NDEV, LT_MAX_DEV);
    if (tgt == 0u || tgt >= (uint32_t)LT_G_COUNT)
        return LT_WHY(LT_W_HNOTGT, LT_EBAD, "device", 0u, tgt,
                      (uint32_t)LT_G_COUNT);

    switch (eng) {
    case LT_LAENE_HOST:
    case LT_LAENE_EMU:
        break;
    case LT_LAENE_CARD:
        rc = lt_ndbup();
        if (rc != LT_OK) return rc;
        break;
    default:
        return LT_WHY(LT_W_LNOENG, LT_EHOLE, "device", 0u, (uint32_t)eng, gpu);
    }

    d = &LT_DV[NDEV];
    memset(d, 0, sizeof *d);
    d->ix    = NDEV;
    d->gpu   = gpu;
    d->eng   = (uint32_t)eng;
    ident(d, tgt);
    d->nexth = 1u;
    d->nextm = lt_dvmbas(d);
    d->nextq = 1u;
    d->nexte = 1u;
    d->up    = 1u;
    lt_dvvcl(d);
    lt_dvtpi(d);
    NDEV++;
    *out = d;
    return LT_OK;
}

/* ---- The device set, stated at run time ---- */

static uint32_t tgtof(const char *nm, uint32_t n)
{
    assert(nm != NULL);
    assert(LT_G_COUNT > 0);

    for (uint32_t t = 1u; t < (uint32_t)LT_G_COUNT; t++) {
        const char *s = lt_gcn_tnm[t];

        if (strlen(s) == (size_t)n && strncmp(s, nm, (size_t)n) == 0) return t;
    }
    return 0u;
}

static lt_res_t addone(uint32_t gpu, uint32_t i, const char *p, uint32_t n)
{
    lt_laene_eng_t eng = LT_LAENE_HOST;
    lt_dvst_t     *d   = NULL;
    uint32_t       nm  = n, t;

    assert(p != NULL);
    assert(i < LT_MAX_DEV);

    for (uint32_t k = 0u; k < n; k++)
        if (p[k] == ':') { nm = k; break; }
    if (nm < n) {
        const char *e  = p + nm + 1u;
        uint32_t    en = n - nm - 1u;

        if (en == 4u && strncmp(e, "card", 4u) == 0)      eng = LT_LAENE_CARD;
        else if (en == 3u && strncmp(e, "emu", 3u) == 0)  eng = LT_LAENE_EMU;
        else if (en != 4u || strncmp(e, "host", 4u) != 0)
            return LT_WHY(LT_W_LNOENG, LT_EHOLE, "device set", i, en, 0u);
    }
    t = tgtof(p, nm);
    if (t == 0u) return LT_WHY(LT_W_HNOTGT, LT_EBAD, "device set", i, nm, 0u);
    return lt_dvadb(gpu, t, eng, &d);
}

lt_res_t
lt_dvcfg(uint32_t gpu0, const char *set)
{
    uint32_t at = 0u;
    lt_res_t rc;

    assert(gpu0 != 0u);
    assert(LT_MAX_DSPEC > 0u);

    if (set == NULL || set[0] == '\0')
        return LT_WHY(LT_W_KNOSET, LT_EBAD, "device set", 0u, 0u, LT_MAX_DEV);
    for (uint32_t i = 0u; i < LT_MAX_DEV && set[at] != '\0'; i++) {
        uint32_t n = 0u;

        while (n < LT_MAX_DSPEC && set[at + n] != '\0' && set[at + n] != ',') n++;
        if (n == LT_MAX_DSPEC && set[at + n] != '\0' && set[at + n] != ',')
            return LT_WHY(LT_W_HNOTGT, LT_EBAD, "device set", i, n, LT_MAX_DSPEC);
        rc = addone(gpu0 + i, i, set + at, n);
        if (rc != LT_OK) return rc;
        at += n;
        if (set[at] == ',') at++;
    }
    if (set[at] != '\0')
        return LT_WHY(LT_W_KDEVFULL, LT_EFULL, "device set", 0u, LT_MAX_DEV,
                      LT_MAX_DEV);
    return LT_OK;
}

lt_res_t
lt_dvup(const char *set)
{
    assert(LT_MAX_DEV > 0u);
    assert(LT_MAX_DBO > 0u);

    lt_dvrst();
    return lt_dvcfg(LT_DV_GPU, set);
}

lt_res_t
lt_dvini(void)
{
    assert(LT_MAX_DEV > 0u);
    assert(LT_MAX_DBO > 0u);

    return lt_dvup(lt_cval(LT_CV_LAENE));
}

void
lt_dvrst(void)
{
    assert(LT_MAX_DQ > 0u);
    assert(LT_MAX_DEVT > 0u);

    memset(LT_DV, 0, sizeof LT_DV);
    NDEV = 0u;
    lt_dvhcl();
}

void
lt_dvzap(void)
{
    assert(LT_MAX_DEV > 0u);
    assert(LT_MAX_DBO > 0u);

    lt_ndclr();
    lt_dvrst();
}

/* ---- Which one is meant ---- */

uint32_t
lt_dvn(void)
{
    assert(NDEV <= LT_MAX_DEV);
    assert(LT_MAX_DEV > 0u);
    return NDEV;
}

uint32_t
lt_dvidx(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->ix < LT_MAX_DEV);

    return d->ix;
}

lt_dvst_t *
lt_dvix(uint32_t i)
{
    assert(NDEV <= LT_MAX_DEV);
    assert(LT_MAX_DEV > 0u);

    return (i < NDEV) ? &LT_DV[i] : NULL;
}

lt_dvst_t *
lt_dvsel(uint32_t gpu)
{
    assert(NDEV <= LT_MAX_DEV);
    assert(LT_MAX_DEV > 0u);

    if (gpu == 0u) return NULL;
    for (uint32_t i = 0u; i < NDEV && i < LT_MAX_DEV; i++)
        if (LT_DV[i].gpu == gpu) return &LT_DV[i];
    return NULL;
}

lt_laene_eng_t
lt_dveng(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->eng <= (uint32_t)LT_LAENE_EMU);
    return (lt_laene_eng_t)d->eng;
}

const char *
lt_dvenm(lt_laene_eng_t eng)
{
    assert(LT_MAX_DEV > 0u);
    assert(eng <= LT_LAENE_EMU);

    switch (eng) {
    case LT_LAENE_HOST: return lt_dvhnm();
    case LT_LAENE_CARD: return lt_ndup() ? lt_ndnm() : lt_adnm();
    case LT_LAENE_EMU:  return "emulator";
    }
    return "none";
}

/* ---- What the launcher is told ---- */

#define DV_AMAX 4096u

static FILE    *ALOG;
static uint32_t ALIN;

int
lt_dvatt(FILE *f)
{
    assert(ALIN <= DV_AMAX);
    assert(LT_MAX_DEV > 0u);

    if (f == NULL || ALOG != NULL) return -1;
    ALOG = f;
    (void)fprintf(ALOG, "shim latimer\n");
    (void)fflush(ALOG);
    return 0;
}

void
lt_dvsay(const char *tag, const char *nm)
{
    assert(tag != NULL);
    assert(nm != NULL);

    if (ALOG == NULL || ALIN >= DV_AMAX) return;
    ALIN++;
    (void)fprintf(ALOG, "%s %.95s\n", tag, nm);
    (void)fflush(ALOG);
}

int
lt_dvon(const lt_dvst_t *d)
{
    assert(LT_MAX_DBO > 0u);
    assert(LT_MAX_DKRN > 0u);
    return d != NULL && d->up != 0u;
}

const lt_dnod_t *
lt_dvnod(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->nod.isa != NULL);
    return &d->nod;
}

const char *
lt_dvsrc(void)
{
    assert(lt_kfd_src != NULL);
    assert(lt_aq_src != NULL);
    return lt_kfd_src;
}

/* ---- What the runtime turns on before it does anything ---- */

lt_res_t
lt_dvrun(lt_dvst_t *d, uint32_t mode)
{
    assert(LT_MAX_DQ > 0u);
    assert(LT_MAX_DBO > 0u);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if ((mode & ~(LT_KC_RUNTIME_ENABLE_MODE_ENABLE_MASK
                  | LT_KC_RUNTIME_ENABLE_MODE_TTMP_SAVE_MASK)) != 0u)
        return LT_WHY(LT_W_KBADARG, LT_EBAD, "runtime_enable", 0u, mode, 3u);

    d->rmode = mode;
    d->run   = (mode & LT_KC_RUNTIME_ENABLE_MODE_ENABLE_MASK) ? 1u : 0u;
    return LT_OK;
}

lt_res_t
lt_dvacq(lt_dvst_t *d, uint32_t fid)
{
    assert(LT_MAX_DBO > 0u);
    assert(LT_MAX_DVM > 0u);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (d->vm1 != 0u) {
        if (fid != 0u && fid == d->vmf) return LT_OK;
        return LT_W0(LT_W_KVMTWICE, LT_EBAD);
    }

    d->vm1 = 1u;
    d->vmf = fid;
    return LT_OK;
}

int
lt_dvvm(const lt_dvst_t *d)
{
    assert(LT_MAX_DBO > 0u);
    assert(LT_MAX_DQ > 0u);
    return d != NULL && d->vm1 != 0u;
}

/* ---- Reading bytes nobody trusts ---- */

uint32_t
lt_dvg32(const uint8_t *p, uint32_t f)
{
    uint32_t o = f & 0xFFFFu, w = f >> 16;
    uint32_t v = 0u;

    assert(p != NULL);
    assert(w == 1u || w == 2u || w == 4u);

    if (w > 4u) return 0u;
    for (uint32_t i = 0u; i < w && i < 4u; i++)
        v |= (uint32_t)p[o + i] << (8u * i);
    return v;
}

uint64_t
lt_dvg64(const uint8_t *p, uint32_t f)
{
    uint32_t o = f & 0xFFFFu, w = f >> 16;
    uint64_t v = 0u;

    assert(p != NULL);
    assert(w <= 8u);

    if (w > 8u) return 0u;
    for (uint32_t i = 0u; i < w && i < 8u; i++)
        v |= (uint64_t)p[o + i] << (8u * i);
    return v;
}

void
lt_dvp64(uint8_t *p, uint32_t f, uint64_t v)
{
    uint32_t o = f & 0xFFFFu, w = f >> 16;

    assert(p != NULL);
    assert(w <= 8u);

    for (uint32_t i = 0u; i < w && i < 8u; i++)
        p[o + i] = (uint8_t)(v >> (8u * i));
}

/* ---- The one field host and device both write, read as one ---- */

static uint64_t *word(const uint8_t *p, uint32_t f)
{
    assert((f >> 16) == 8u);
    assert((((uintptr_t)p + (f & 0xFFFFu)) & 7u) == 0u);

    return (uint64_t *)(void *)(uintptr_t)(p + (f & 0xFFFFu));
}

uint64_t
lt_dvag(const uint8_t *p, uint32_t f)
{
    assert(p != NULL);
    assert((f >> 16) == 8u);

    return __atomic_load_n(word(p, f), __ATOMIC_SEQ_CST);
}

void
lt_dvas(uint8_t *p, uint32_t f, uint64_t v)
{
    assert(p != NULL);
    assert((f >> 16) == 8u);

    __atomic_store_n(word(p, f), v, __ATOMIC_SEQ_CST);
}

uint64_t
lt_dvaa(uint8_t *p, uint32_t f, int64_t by)
{
    assert(p != NULL);
    assert((f >> 16) == 8u);

    return __atomic_add_fetch(word(p, f), (uint64_t)by, __ATOMIC_SEQ_CST);
}

uint32_t
lt_dvbits(uint32_t w, uint32_t b)
{
    uint32_t lo = b & 0xFFFFu, n = b >> 16;

    assert(n >= 1u && n <= 16u);
    assert(lo < 16u);

    if (n >= 32u) return w;
    return (w >> lo) & ((1u << n) - 1u);
}

/* ---- Policy the runtime states and the device keeps ---- */

lt_res_t
lt_dvpol(lt_dvst_t *d, uint32_t dflt, uint32_t alt, uint64_t base,
         uint64_t size)
{
    assert(LT_MAX_DBO > 0u);
    assert(LT_MAX_DVM > 0u);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (base + size < base)
        return LT_WHY(LT_W_KVARANGE, LT_EBAD, "set_memory_policy", 0u,
                      (uint32_t)(base >> 32), (uint32_t)size);

    d->pold  = dflt;
    d->pnew  = alt;
    d->pbase = base;
    d->psize = size;
    return LT_OK;
}

lt_res_t
lt_dvscr(lt_dvst_t *d, uint64_t va)
{
    assert(LT_MAX_DBO > 0u);
    assert(LT_MAX_DVM > 0u);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    d->scr = va;
    return LT_OK;
}

lt_res_t
lt_dvtrap(lt_dvst_t *d, uint64_t tba, uint64_t tma)
{
    assert(LT_MAX_DBO > 0u);
    assert(LT_MAX_DVM > 0u);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    d->tba = tba;
    d->tma = tma;
    return LT_OK;
}

/* ---- A clock that only moves when it is read ---- */

void
lt_dvtick(lt_dvst_t *d)
{
    assert(d != NULL);
    assert(LT_DV_STEP != 0ull);

    d->clk += LT_DV_STEP;
}

uint64_t
lt_dvclk(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(LT_DV_TICK != 0ull);

    return d->clk;
}

/* ---- The interrupt line, raised below and taken above ---- */

void
lt_dvirq(lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->up != 0u);

    if (d->irq < 0xFFFFFFFFu) d->irq++;
}

uint32_t
lt_dvirt(lt_dvst_t *d)
{
    uint32_t n;

    assert(d != NULL);
    assert(d->ix < LT_MAX_DEV);

    n = d->irq;
    d->irq = 0u;
    return n;
}

/* ---- Whether a function above may put traffic on the bus ---- */

void
lt_dvbm(lt_dvst_t *d, uint32_t fn, uint32_t on)
{
    assert(d != NULL);
    assert(d->ix < LT_MAX_DEV);

    d->fnup = (fn != 0u) ? 1u : 0u;
    d->mstr = (fn != 0u && on != 0u) ? 1u : 0u;
}

int
lt_dvmst(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->ix < LT_MAX_DEV);

    return d->fnup == 0u || d->mstr != 0u;
}

uint64_t
lt_dvfree(const lt_dvst_t *d)
{
    uint64_t used = 0u;

    assert(d != NULL);
    assert(LT_DV_POOL != 0ull);

    for (uint32_t i = 0u; i < LT_MAX_DBO; i++)
        if (d->bo[i].live != 0u) used += d->bo[i].size;
    return (used < LT_DV_POOL) ? LT_DV_POOL - used : 0u;
}

uint64_t
lt_dvdbas(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(LT_MM_DBELL_SIZE == 8u);

    return lt_dvdb(d);
}

uint64_t
lt_dvpool(void)
{
    assert(LT_DV_POOL != 0ull);
    assert(LT_DV_MBASE != 0ull);

    return LT_DV_POOL;
}

uint64_t
lt_dvmbas(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->ix < LT_MAX_DEV);

    return LT_DV_MBASE + (uint64_t)d->ix * LT_DV_POOL;
}
