/*
 * lt_dvcp.c — the command processor. A packet comes off the ring, the
 * descriptor it names is fetched and translated if the device is not
 * already holding it, the host runs it, and the completion signal goes
 * back.
 *
 * (c) 2026 Zane Hambly.
 */

#include "dvc.h"
#include "dvhost.h"
#include "lt_why.h"
#include "lt_obs.h"
#include "lt_gcn.h"
#include "aqlv_ids.h"
#include "pm4_ids.h"
#include <string.h>
#include <assert.h>

/* ---- State ---- */

static lt_lnch_t LN;

/* ---- Which host this is ---- */

const char *
lt_dvhnm(void)
{
    assert(HNAM != NULL);
    assert(LT_MAX_DQ > 0u);
    return HNAM;
}

/* ---- The signal a dispatch decrements, and the event it wakes ---- */

lt_res_t
lt_dvsig(lt_dvst_t *d, uint32_t vmid, uint64_t sig, int64_t by)
{
    uint8_t *s;
    uint64_t mbox;

    assert(by != 0);
    assert(LT_SG_Z_SIGNAL == 64u);

    if (sig == 0u) return LT_OK;
    s = lt_dvptr(d, vmid, sig, LT_SG_Z_SIGNAL);
    if (s == NULL || (sig & 7u) != 0u)
        return LT_WHY(LT_W_KNOSIG, LT_EBAD, "completion", 0u,
                      (uint32_t)(sig >> 32), (uint32_t)sig);

    (void)lt_dvaa(s, LT_SG_SIGNAL_VALUE, by);

    mbox = lt_dvg64(s, LT_SG_SIGNAL_EVENT_MAILBOX_PTR);
    if (mbox == 0u) return LT_OK;
    if (lt_dvat(d, mbox, 8u) == NULL)
        return LT_WHY(LT_W_KNOSIG, LT_EBAD, "mailbox", 0u,
                      (uint32_t)(mbox >> 32), (uint32_t)mbox);
    lt_dvp64((uint8_t *)(uintptr_t)mbox, 0x00080000u,
             lt_dvg32(s, LT_SG_SIGNAL_EVENT_ID));
    return lt_dves(d, lt_dvg32(s, LT_SG_SIGNAL_EVENT_ID));
}

/* ---- The host runs on guest addresses, so the space had better agree ---- */

static lt_res_t ident(lt_dvst_t *d, uint32_t vmid, uint64_t va, uint64_t len,
                      const char *what)
{
    const uint8_t *p;

    assert(what != NULL);
    assert(LT_MAX_DVM == 16u);

    if (len == 0u) return LT_OK;
    p = lt_dvptr(d, vmid, va, len);
    if (p == NULL)
        return LT_WHY(LT_W_KKARGS, LT_EBAD, what, 0u, (uint32_t)va,
                      (uint32_t)len);
    if (p != (const uint8_t *)(uintptr_t)va)
        return LT_WHY(LT_W_RIDENT, LT_EHOLE, what, vmid, (uint32_t)(va >> 32),
                      (uint32_t)va);
    return LT_OK;
}

/* ---- What hardware puts in the user SGPRs ---- */

static lt_res_t seed(lt_dvst_t *d, const lt_dkr_t *k, const uint8_t *p,
                     uint64_t pa, uint32_t vmid)
{
    uint32_t u[LT_GU_COUNT];
    uint64_t ka = lt_dvg64(p, LT_AQ_DISPATCH_KERNARG_ADDRESS);
    lt_gkd_t kd;
    lt_res_t rc;

    assert(k != NULL);
    assert(p != NULL);

    memset(&kd, 0, sizeof kd);
    kd.kprop = k->kprop;
    lt_gusr(&kd, u);

    if (u[LT_GU_QUEUE] != LT_GU_NONE || u[LT_GU_PSB] != LT_GU_NONE
        || u[LT_GU_FSI] != LT_GU_NONE)
        return LT_WHY(LT_W_KUSGPR, LT_EHOLE, k->name, 0u, kd.kprop, 0u);

    if (u[LT_GU_KARG] != LT_GU_NONE) {
        rc = ident(d, vmid, ka, 8u, k->name);
        if (rc != LT_OK) return rc;
        if (u[LT_GU_KARG] >= LT_MAX_KARG) return LT_EBAD;
        LN.arg[u[LT_GU_KARG]] = ka;
    }
    if (u[LT_GU_DISP] != LT_GU_NONE) {
        if (u[LT_GU_DISP] >= LT_MAX_KARG) return LT_EBAD;
        if (lt_dveng(d) != LT_LAENE_HOST && lt_dveng(d) != LT_LAENE_EMU)
            return LT_WHY(LT_W_LXDISP, LT_EHOLE, k->name, vmid,
                          (uint32_t)(pa >> 32), (uint32_t)pa);
        LN.arg[u[LT_GU_DISP]] = pa;
    }
    return LT_OK;
}

/* ---- The engine the device is backed by, over the whole grid ---- */

static lt_res_t onhost(lt_dvst_t *d, const lt_dkr_t *k)
{
    HMOD    *m = NULL;
    lt_res_t rc = lt_dvemit(d, k, &m);

    assert(d != NULL);
    assert(k != NULL);

    if (rc != LT_OK) return rc;
    for (uint32_t z = 0u; z < LN.gsz[2]; z++)
        for (uint32_t y = 0u; y < LN.gsz[1]; y++)
            for (uint32_t x = 0u; x < LN.gsz[0]; x++) {
                LN.gid[0] = x; LN.gid[1] = y; LN.gid[2] = z;
                rc = HRUN(m, &LN);
                if (rc != LT_OK) return rc;
            }
    return LT_OK;
}

static lt_res_t oncard(lt_dvst_t *d, const lt_dkr_t *k)
{
    lt_ndm_t *m = NULL;
    lt_res_t  rc = lt_dvcem(d, k, &m);

    assert(d != NULL);
    assert(k != NULL);

    if (rc != LT_OK) return rc;
    return lt_ndrun(m, LN.arg, LT_MAX_KARG, LN.gsz, LN.lsz, (uint32_t)LN.dsh);
}

static lt_res_t onemu(lt_dvst_t *d, const lt_dkr_t *k)
{
    lt_res_t rc = lt_dveml(d, k);

    assert(d != NULL);
    assert(k != NULL);

    if (rc != LT_OK) return rc;
    for (uint32_t z = 0u; z < LN.gsz[2]; z++)
        for (uint32_t y = 0u; y < LN.gsz[1]; y++)
            for (uint32_t x = 0u; x < LN.gsz[0]; x++) {
                LN.gid[0] = x; LN.gid[1] = y; LN.gid[2] = z;
                rc = lt_dvemr(&LN, 1u + x + y * LN.gsz[0]
                                   + z * LN.gsz[0] * LN.gsz[1]);
                if (rc != LT_OK) return rc;
            }
    return LT_OK;
}

static lt_res_t engine(lt_dvst_t *d, const lt_dkr_t *k)
{
    assert(d != NULL);
    assert(k != NULL);

    switch (lt_dveng(d)) {
    case LT_LAENE_HOST: return onhost(d, k);
    case LT_LAENE_CARD: return oncard(d, k);
    case LT_LAENE_EMU:  return onemu(d, k);
    }
    return LT_WHY(LT_W_LNOENG, LT_EHOLE, k->name, 0u,
                  (uint32_t)lt_dveng(d), 0u);
}

/* ---- One dispatch ---- */

static lt_res_t dispat(lt_dvst_t *d, const lt_dq_t *q, const uint8_t *p)
{
    const lt_dkr_t *k = NULL;
    uint64_t        ko = lt_dvg64(p, LT_AQ_DISPATCH_KERNEL_OBJECT);
    uint32_t        g[3], l[3], gs;
    lt_res_t        rc;

    assert(p != NULL);
    assert(q != NULL);

    rc = lt_dvkf(d, q->vmid, ko, &k);
    if (rc != LT_OK) return rc;

    g[0] = lt_dvg32(p, LT_AQ_DISPATCH_GRID_SIZE_X);
    g[1] = lt_dvg32(p, LT_AQ_DISPATCH_GRID_SIZE_Y);
    g[2] = lt_dvg32(p, LT_AQ_DISPATCH_GRID_SIZE_Z);
    l[0] = lt_dvg32(p, LT_AQ_DISPATCH_WORKGROUP_SIZE_X);
    l[1] = lt_dvg32(p, LT_AQ_DISPATCH_WORKGROUP_SIZE_Y);
    l[2] = lt_dvg32(p, LT_AQ_DISPATCH_WORKGROUP_SIZE_Z);

    for (uint32_t i = 0u; i < 3u; i++)
        if (g[i] == 0u || l[i] == 0u || g[i] % l[i] != 0u
            || l[i] > LT_MAX_DDIM)
            return LT_WHY(LT_W_KGRID, LT_EBAD, k->name, i, g[i], l[i]);

    gs = lt_dvg32(p, LT_AQ_DISPATCH_GROUP_SEGMENT_SIZE);

    memset(&LN, 0, sizeof LN);
    LN.dsh    = (gs > k->gsz) ? gs - k->gsz : 0u;
    LN.lsz[0] = l[0]; LN.lsz[1] = l[1]; LN.lsz[2] = l[2];
    LN.gsz[0] = g[0] / l[0]; LN.gsz[1] = g[1] / l[1]; LN.gsz[2] = g[2] / l[2];
    LN.gmem   = (uint64_t)(uintptr_t)lt_dvptr(d, q->vmid, k->entry, k->span);
    rc = seed(d, k, p, (uint64_t)(uintptr_t)p, q->vmid);
    if (rc != LT_OK) return rc;

    LT_OBS(LT_O_LAUNCH, q->id, ko, (uint64_t)g[0] * g[1] * g[2]);
    rc = engine(d, k);
    if (rc != LT_OK) return rc;
    LT_OBS(LT_O_RETIRE, q->id, ko, 0u);
    return LT_OK;
}

/* ---- A vendor packet, which on an AQL queue carries PM4 ---- */

static uint32_t fld(uint32_t w, uint32_t b)
{
    uint32_t lo = b & 0xFFFFu, n = b >> 16;

    assert(n >= 1u && n <= 32u);
    assert(lo < 32u && lo + n <= 32u);

    if (n >= 32u) return w >> lo;
    return (w >> lo) & ((1u << n) - 1u);
}

static uint32_t acqact(const uint8_t *w, uint32_t ndw)
{
    uint32_t c = lt_dvg32(w, LT_AV_ACQMEM_COHER_CNTL);
    uint32_t a = fld(c, LT_AV_B_TC_WB_ACTION) | fld(c, LT_AV_B_TC_ACTION)
               | fld(c, LT_AV_B_SH_KCACHE_ACTION)
               | fld(c, LT_AV_B_SH_ICACHE_ACTION);

    assert(w != NULL);
    assert(LT_AV_DW_GCR * 4u == LT_AV_Z_ACQMEM);

    if (ndw == LT_AV_DW_GCR) {
        uint32_t g = lt_dvg32(w, LT_AV_ACQMEM_GCR_CNTL);

        a |= fld(g, LT_AV_B_GLI_INV) | fld(g, LT_AV_B_GLK_INV)
           | fld(g, LT_AV_B_GLV_INV) | fld(g, LT_AV_B_GL1_INV)
           | fld(g, LT_AV_B_GL2_INV);
    }
    return a;
}

static lt_res_t acqm(lt_dvst_t *d, const uint8_t *w, uint32_t ndw)
{
    uint32_t szl, szh;
    uint64_t lo, sz;

    assert(d != NULL && w != NULL);
    assert(LT_AV_DW_COHER < LT_AV_DW_GCR);

    if (ndw != LT_AV_DW_COHER && ndw != LT_AV_DW_GCR)
        return LT_WHY(LT_W_KPM4LEN, LT_EHOLE, "acquire_mem", 0u, ndw,
                      LT_AV_DW_GCR);
    if (acqact(w, ndw) == 0u)
        return LT_WHY(LT_W_KPM4OP, LT_EHOLE, "acquire_mem", 0u,
                      LT_P4_OP_ACQUIRE_MEM, 0u);

    szl = lt_dvg32(w, LT_AV_ACQMEM_COHER_SIZE);
    szh = fld(lt_dvg32(w, LT_AV_ACQMEM_COHER_SIZE_HI), LT_AV_B_SIZE_HI);
    if (szl == LT_AV_SIZE_ALL && szh == LT_AV_SIZE_HI_ALL) {
        lt_dvkinv(d, 0u, UINT64_MAX);
        return LT_OK;
    }
    sz = (((uint64_t)szh << 32) | szl) << LT_AV_GRANULE_SHIFT;
    lo = (((uint64_t)fld(lt_dvg32(w, LT_AV_ACQMEM_COHER_BASE_HI),
                               LT_AV_B_BASE_HI) << 32)
          | lt_dvg32(w, LT_AV_ACQMEM_COHER_BASE)) << LT_AV_GRANULE_SHIFT;
    lt_dvkinv(d, lo, (lo + sz < lo) ? UINT64_MAX : lo + sz);
    return LT_OK;
}

static lt_res_t ibwalk(lt_dvst_t *d, const lt_dq_t *q, uint64_t va,
                       uint32_t ndw)
{
    const uint8_t *ib = NULL;
    uint32_t       at = 0u;

    assert(d != NULL && q != NULL);
    assert(LT_MAX_DIBW > 0u);

    if (ndw != 0u && ndw <= LT_MAX_DIBW)
        ib = lt_dvptr(d, q->vmid, va, (uint64_t)ndw * 4u);
    if (ib == NULL)
        return LT_WHY(LT_W_KIBVA, LT_EBAD, "pm4", 0u, (uint32_t)va, ndw);

    for (uint32_t k = 0u; k < LT_MAX_DIBW && at < ndw; k++) {
        const uint8_t *w  = ib + (uint64_t)at * 4u;
        uint32_t       h  = lt_dvg32(w, LT_P4_HEADER_WORD);
        uint32_t       n  = fld(h, LT_P4_B_HDR_COUNT) + 2u;
        uint32_t       op = fld(h, LT_P4_B_HDR_OPCODE);
        lt_res_t       rc = LT_OK;

        if (fld(h, LT_P4_B_HDR_TYPE) != LT_AV_PM4_TYPE3)
            return LT_WHY(LT_W_KPM4OP, LT_EHOLE, "pm4", at,
                          fld(h, LT_P4_B_HDR_TYPE), LT_AV_PM4_TYPE3);
        if (n > ndw - at)
            return LT_WHY(LT_W_KPM4LEN, LT_EHOLE, "pm4", at, n, ndw - at);
        if (op == LT_P4_OP_ACQUIRE_MEM) rc = acqm(d, w, n);
        else if (op != LT_P4_OP_NOP)
            rc = LT_WHY(LT_W_KPM4OP, LT_EHOLE, "pm4", at, op,
                        LT_P4_OP_ACQUIRE_MEM);
        if (rc != LT_OK) return rc;
        at += n;
    }
    return LT_OK;
}

static lt_res_t vendor(lt_dvst_t *d, const lt_dq_t *q, const uint8_t *p)
{
    uint32_t fmt = lt_dvg32(p, LT_AV_PM4IB_VENHDR);
    uint32_t ibh = lt_dvg32(p, LT_AV_PM4IB_IBHDR);
    uint32_t ctl = lt_dvg32(p, LT_AV_PM4IB_IBCTL);
    uint64_t va;

    assert(d != NULL && q != NULL);
    assert(LT_AV_Z_PM4IB == LT_AQ_Z_DISPATCH);

    if (fmt != LT_AV_FMT_PM4IB)
        return LT_WHY(LT_W_KVENFMT, LT_EHOLE, "packet", 0u, fmt,
                      LT_AV_FMT_PM4IB);
    if ((lt_dvg64(p, LT_AV_PM4IB_RESERVED0) | lt_dvg64(p, LT_AV_PM4IB_RESERVED1)
         | lt_dvg64(p, LT_AV_PM4IB_RESERVED2)
         | lt_dvg64(p, LT_AV_PM4IB_RESERVED3)) != 0u)
        return LT_W0(LT_W_KPKTRSV, LT_EBAD);
    if (fld(ibh, LT_P4_B_HDR_OPCODE) != LT_P4_OP_INDIRECT_BUFFER
        || fld(ctl, LT_AV_B_IB_VALID) == 0u)
        return LT_WHY(LT_W_KPM4OP, LT_EHOLE, "packet", 0u,
                      fld(ibh, LT_P4_B_HDR_OPCODE),
                      LT_P4_OP_INDIRECT_BUFFER);

    va = ((uint64_t)fld(lt_dvg32(p, LT_AV_PM4IB_IBHI), LT_AV_B_IB_BASE_HI)
          << 32)
       | ((uint64_t)fld(lt_dvg32(p, LT_AV_PM4IB_IBLO), LT_AV_B_IB_BASE_LO)
          << 2);
    return ibwalk(d, q, va, fld(ctl, LT_AV_B_IB_SIZE));
}

/* ---- A barrier the device can only satisfy if it already is ---- */

static lt_res_t barrier(lt_dvst_t *d, uint32_t vmid, const uint8_t *p, int all)
{
    static const uint32_t dep[5] = {
        LT_AQ_BARRIER_DEP_SIGNAL0, LT_AQ_BARRIER_DEP_SIGNAL1,
        LT_AQ_BARRIER_DEP_SIGNAL2, LT_AQ_BARRIER_DEP_SIGNAL3,
        LT_AQ_BARRIER_DEP_SIGNAL4
    };
    uint32_t live = 0u, met = 0u;

    assert(p != NULL);
    assert(LT_AQ_Z_BARRIER == 64u);

    for (uint32_t i = 0u; i < 5u; i++) {
        uint64_t s = lt_dvg64(p, dep[i]);
        const uint8_t *sp;
        if (s == 0u) continue;
        sp = lt_dvptr(d, vmid, s, LT_SG_Z_SIGNAL);
        if (sp == NULL || (s & 7u) != 0u)
            return LT_WHY(LT_W_KNOSIG, LT_EBAD, "barrier", i,
                          (uint32_t)(s >> 32), (uint32_t)s);
        live++;
        if ((int64_t)lt_dvag(sp, LT_SG_SIGNAL_VALUE) == 0) met++;
    }
    if (all ? (met == live) : (met > 0u)) return LT_OK;
    return LT_WHY(LT_W_KBARWAIT, LT_EHOLE, "barrier", live, met, (uint32_t)all);
}

/* ---- The code the last refusal recorded ---- */

static uint16_t lastwhy(uint16_t alt)
{
    uint32_t n = lt_wn();
    const lt_wrec_t *r = (n > 0u) ? lt_wat(n - 1u) : NULL;

    assert(alt != 0u);
    assert(n <= LT_MAX_WHY || lt_wlost() > 0u);

    return (r != NULL && r->code != 0u) ? r->code : alt;
}

/* ---- One packet of any kind ---- */

lt_res_t
lt_dvpkt(lt_dvst_t *d, uint32_t qid, const uint8_t *p)
{
    uint32_t h, ty;
    uint64_t sig;
    lt_res_t rc;
    lt_dq_t *q = NULL;

    assert(d != NULL);
    assert(LT_AQ_Z_DISPATCH == 64u);

    for (uint32_t i = 0u; i < LT_MAX_DQ; i++)
        if (d->q[i].live != 0u && d->q[i].id == qid) q = &d->q[i];
    if (q == NULL) return LT_WHY(LT_W_KNOQ, LT_EBAD, "packet", 0u, qid,
                                 d->nq);
    if (q->dead)   return LT_WHY(LT_W_KQDEAD, LT_EHOLE, "packet", 0u, q->id,
                                 q->why);

    memcpy(q->last, p, LT_AQ_Z_DISPATCH);
    h  = lt_dvg32(p, LT_AQ_DISPATCH_HEADER);
    ty = lt_dvbits(h, LT_AQ_B_TYPE);

    switch (ty) {
    case LT_AQ_PT_DISPATCH:
        if (lt_dvg64(p, LT_AQ_DISPATCH_RESERVED2) != 0u) {
            (void)LT_W0(LT_W_KPKTRSV, LT_EBAD);
            return lt_dvkill(d, q, LT_W_KPKTRSV);
        }
        rc = dispat(d, q, p);
        break;
    case LT_AQ_PT_BARRIER_AND:
        rc = barrier(d, q->vmid, p, 1);
        break;
    case LT_AQ_PT_BARRIER_OR:
        rc = barrier(d, q->vmid, p, 0);
        break;
    case LT_AQ_PT_VENDOR:
        rc = vendor(d, q, p);
        break;
    case LT_AQ_PT_INVALID:
    case LT_AQ_PT_AGENT:
    default:
        (void)LT_WHY(LT_W_KPKTTYPE, LT_EHOLE, "packet", 0u, ty,
                     LT_AQ_PT_DISPATCH);
        return lt_dvkill(d, q, LT_W_KPKTTYPE);
    }
    if (rc != LT_OK) return lt_dvkill(d, q, lastwhy(LT_W_KNOKD));

    sig = lt_dvg64(p, LT_AQ_DISPATCH_COMPLETION_SIGNAL);
    if (sig != 0u && lt_dvsig(d, q->vmid, sig, -1) != LT_OK)
        return lt_dvkill(d, q, LT_W_KNOSIG);
    return LT_OK;
}

/* ---- What a refused dispatch leaves behind ---- */

int
lt_dvabd(lt_dvst_t *d, uint32_t qid, lt_abd_t *A)
{
    const lt_dq_t  *q = lt_dvq(d, qid);
    const lt_dkr_t *k;
    uint32_t        g[3], l[3];

    assert(d != NULL);
    assert(A != NULL);

    if (q == NULL || q->dead == 0u) return 0;

    lt_abini(A);
    A->code   = lt_abcod(q->why);
    A->reason = q->why;
    k = lt_dvkat(d, lt_dvg64(q->last, LT_AQ_DISPATCH_KERNEL_OBJECT));
    lt_abgst(A, "gcn", lt_dvnod(d)->isa, (k != NULL) ? k->name : "",
             LT_DV_NAME);
    lt_abhst(A, HNAM);
    lt_absnp(A);

    for (uint32_t i = 0u; i < LT_MAX_DBO; i++) {
        const lt_dbo_t *b = &d->bo[i];
        uint32_t f;
        if (b->live == 0u) continue;
        f = (b->flags & LT_DB_EXEC) ? LT_ABF_RX : LT_ABF_RW;
        lt_abtrk(A, b->va, b->size, f, (b->flags & LT_DB_EXEC) ? "code" : "data");
    }

    for (uint32_t i = 0u; i < 3u; i++) {
        g[i] = lt_dvg32(q->last, LT_AQ_DISPATCH_GRID_SIZE_X + (i * 4u));
        l[i] = lt_dvg32(q->last, LT_AQ_DISPATCH_WORKGROUP_SIZE_X + (i * 2u));
    }
    lt_abdsp(A, g, l, q->last, LT_AQ_Z_DISPATCH);
    lt_abtea(A, lt_dvg64(q->last, LT_AQ_DISPATCH_KERNEL_OBJECT));
    return 1;
}
