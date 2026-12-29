/*
 * lt_dvq.c — queues, their rings and their doorbells, and the events the
 * runtime waits on.
 *
 * (c) 2026 Zane Hambly.
 */

#include "dvc.h"
#include "lt_why.h"
#include "lt_obs.h"
#include "kfd_ids.h"
#include <string.h>
#include <assert.h>

/* struct kfd_context_save_area_header, field and width as lt_dvg64 takes them.
   Whatever killed the queue, it says illegal instruction. The dump has the
   real reason. */
#define CS_SIZE    40u          /* per linux kfd_ioctl.h:1103 */
#define CS_PAYLOAD 0x00080018u  /* per linux kfd_ioctl.h:1112 */
#define CS_EVENT   0x00040020u  /* per linux kfd_ioctl.h:1113 */
#define CS_ILLEGAL 0x8u         /* per linux kfd_ioctl.h:964 */

/* ---- Finding one ---- */

static uint32_t qix(const lt_dvst_t *d, uint32_t id)
{
    if (d == NULL) return LT_MAX_DQ;
    for (uint32_t i = 0u; i < LT_MAX_DQ; i++)
        if (d->q[i].live != 0u && d->q[i].id == id) return i;
    return LT_MAX_DQ;
}

static lt_dq_t *qbyid(lt_dvst_t *d, uint32_t id)
{
    uint32_t i = qix(d, id);
    return (i < LT_MAX_DQ) ? &d->q[i] : NULL;
}

static lt_dq_t *qbydb(lt_dvst_t *d, uint64_t db)
{
    if (d == NULL) return NULL;
    for (uint32_t i = 0u; i < LT_MAX_DQ; i++)
        if (d->q[i].live != 0u && d->q[i].dbell == db) return &d->q[i];
    return NULL;
}

static uint32_t eix(const lt_dvst_t *d, uint32_t id)
{
    if (d == NULL) return LT_MAX_DEVT;
    for (uint32_t i = 0u; i < LT_MAX_DEVT; i++)
        if (d->ev[i].live != 0u && d->ev[i].id == id) return i;
    return LT_MAX_DEVT;
}

static lt_devt_t *ebyid(lt_dvst_t *d, uint32_t id)
{
    uint32_t i = eix(d, id);
    return (i < LT_MAX_DEVT) ? &d->ev[i] : NULL;
}

static int pow2(uint32_t n)
{
    return n != 0u && (n & (n - 1u)) == 0u;
}

/* ---- Bringing a queue up ---- */

static lt_res_t newq(lt_dvst_t *d, uint32_t vmid, uint32_t type, uint64_t ring,
                     uint32_t rsize, uint64_t rptr, uint64_t wptr,
                     const char *what, lt_dq_t **out)
{
    lt_dq_t *q = NULL;
    uint32_t n;

    assert(out != NULL);
    assert(what != NULL);

    if (!lt_dvon(d))    return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (d->nextq >= LT_MM_DBELL_MAX)
        return LT_WHY(LT_W_KQFULL, LT_EFULL, what, 0u, d->nextq,
                      LT_MM_DBELL_MAX);
    n = rsize / LT_AQ_Z_DISPATCH;
    if (rsize == 0u || rsize % LT_AQ_Z_DISPATCH != 0u || !pow2(n))
        return LT_WHY(LT_W_KRINGSZ, LT_EBAD, what, 0u, rsize, LT_AQ_Z_DISPATCH);
    if (lt_dvptr(d, vmid, ring, LT_AQ_Z_DISPATCH) == NULL
        || lt_dvptr(d, vmid, rptr, 8u) == NULL
        || lt_dvptr(d, vmid, wptr, 8u) == NULL)
        return LT_WHY(LT_W_KRINGVA, LT_EBAD, what, 0u, (uint32_t)(ring >> 32),
                      rsize);

    for (uint32_t i = 0u; i < LT_MAX_DQ; i++)
        if (d->q[i].live == 0u) { q = &d->q[i]; break; }
    if (q == NULL) return LT_WHY(LT_W_KQFULL, LT_EFULL, what, 0u, d->nq,
                                 LT_MAX_DQ);

    memset(q, 0, sizeof *q);
    q->ring  = ring;
    q->rptr  = rptr;
    q->wptr  = wptr;
    q->rsize = rsize;
    q->nslot = n;
    q->id    = d->nextq;
    q->type  = type;
    q->vmid  = vmid;
    q->gpu   = d->gpu;
    q->dbell = lt_dvdb(d) | ((uint64_t)d->nextq * LT_MM_DBELL_SIZE);
    q->live  = 1u;
    d->nextq++;
    d->nq++;
    *out = q;
    return LT_OK;
}

lt_res_t
lt_dvqn(lt_dvst_t *d, uint32_t type, uint64_t ring, uint32_t rsize,
        uint64_t rptr, uint64_t wptr, uint32_t *idout, uint64_t *dbout)
{
    lt_dq_t *q = NULL;
    lt_res_t rc;

    assert(idout != NULL);
    assert(dbout != NULL);

    if (!lt_dvon(d))    return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (!lt_dvvm(d))    return LT_W0(LT_W_KNOVM, LT_EBAD);
    if (type != LT_KC_QUEUE_TYPE_COMPUTE_AQL)
        return LT_WHY(LT_W_KQTYPE, LT_EHOLE, "create_queue", 0u, type,
                      LT_KC_QUEUE_TYPE_COMPUTE_AQL);

    rc = newq(d, 0u, type, ring, rsize, rptr, wptr, "create_queue", &q);
    if (rc != LT_OK) return rc;
    *idout = q->id;
    *dbout = q->dbell;
    return LT_OK;
}

lt_res_t
lt_dvqad(lt_dvst_t *d, uint32_t vmid, uint64_t ring, uint32_t rsize,
         uint64_t rptr, uint64_t wptr, uint32_t *idout)
{
    lt_dq_t *q = NULL;
    lt_res_t rc;

    assert(idout != NULL);
    assert(LT_MAX_DVM == 16u);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (vmid >= LT_MAX_DVM)
        return LT_WHY(LT_W_RVMID, LT_EBAD, "add_queue", 0u, vmid, LT_MAX_DVM);
    rc = newq(d, vmid, LT_KC_QUEUE_TYPE_COMPUTE_AQL, ring, rsize, rptr, wptr,
              "add_queue", &q);
    if (rc != LT_OK) return rc;
    *idout = q->id;
    return LT_OK;
}

lt_res_t
lt_dvqd(lt_dvst_t *d, uint32_t id)
{
    lt_dq_t *q = qbyid(d, id);

    assert(LT_MAX_DQ > 0u);
    assert(d == NULL || d->nq <= LT_MAX_DQ);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (q == NULL)   return LT_WHY(LT_W_KNOQ, LT_EBAD, "destroy_queue",
                                   0u, id, d->nq);
    memset(q, 0, sizeof *q);
    d->nq--;
    return LT_OK;
}

const lt_dq_t *
lt_dvq(const lt_dvst_t *d, uint32_t id)
{
    uint32_t i = qix(d, id);

    assert(LT_MAX_DQ > 0u);
    assert(d == NULL || d->nq <= LT_MAX_DQ);

    return (i < LT_MAX_DQ) ? &d->q[i] : NULL;
}

uint32_t
lt_dvnq(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->nq <= LT_MAX_DQ);
    return d->nq;
}

lt_res_t
lt_dvqcs(lt_dvst_t *d, uint32_t id, uint64_t csa)
{
    lt_dq_t *q = qbyid(d, id);

    assert(LT_MAX_DQ > 0u);
    assert(d == NULL || d->nq <= LT_MAX_DQ);

    if (q == NULL) return LT_WHY(LT_W_KNOQ, LT_EBAD, "create_queue", 0u, id,
                                 0u);
    q->csa = csa;
    return LT_OK;
}

/* The runtime leaves an address and an event at the head of the save area.
   The exception goes to the one and the other is set, and that is what wakes
   the callback hsa_queue_create was given. 0 says nothing was left there. */
static int payload(lt_dvst_t *d, const lt_dq_t *q)
{
    const uint8_t *h;
    uint8_t       *p;
    lt_devt_t     *e;

    assert(d != NULL && q != NULL);
    assert(CS_SIZE == 40u);

    if (q->csa == 0u) return 0;
    h = lt_dvptr(d, q->vmid, q->csa, CS_SIZE);
    if (h == NULL) return 0;
    p = lt_dvptr(d, q->vmid, lt_dvg64(h, CS_PAYLOAD), 8u);
    e = ebyid(d, lt_dvg32(h, CS_EVENT));
    if (p == NULL || e == NULL) return 0;
    lt_dvp64(p, 0x00080000u, lt_dvg64(p, 0x00080000u) | CS_ILLEGAL);
    e->set = 1u;
    return 1;
}

lt_res_t
lt_dvkill(lt_dvst_t *d, lt_dq_t *q, uint16_t why)
{
    assert(q != NULL);
    assert(why != 0u);

    q->dead = 1u;
    q->why  = why;
    if (payload(d, q) == 0) lt_dvexc(d);
    return LT_EHOLE;
}

void
lt_dvexc(lt_dvst_t *d)
{
    assert(d != NULL);
    assert(d->nev <= LT_MAX_DEVT);

    for (uint32_t i = 0u; i < LT_MAX_DEVT; i++)
        if (d->ev[i].live != 0u
            && d->ev[i].type == LT_KC_EVENT_HW_EXCEPTION)
            d->ev[i].set = 1u;
}

lt_res_t
lt_dvqwp(lt_dvst_t *d, uint64_t dbell, uint64_t *widx)
{
    lt_dq_t *q = qbydb(d, dbell);

    assert(widx != NULL);
    assert(LT_MAX_DQ > 0u);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (q == NULL)   return LT_WHY(LT_W_KDBELL, LT_EBAD, "doorbell", 0u,
                                   (uint32_t)dbell, d->nq);
    if (lt_dvat(d, q->wptr, 8u) == NULL) return lt_dvkill(d, q, LT_W_KRINGVA);
    *widx = lt_dvg64((const uint8_t *)(uintptr_t)q->wptr, 0x00080000u);
    return LT_OK;
}

/* ---- The doorbell ---- */

lt_res_t
lt_dvqdb(lt_dvst_t *d, uint64_t dbell, uint64_t widx)
{
    lt_dq_t  *q = qbydb(d, dbell);
    uint64_t  i;
    uint32_t  spun = 0u;

    assert(LT_MAX_DPKT > 0u);
    assert(LT_AQ_Z_DISPATCH == 64u);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (q == NULL)   return LT_WHY(LT_W_KDBELL, LT_EBAD, "doorbell", 0u,
                                   (uint32_t)dbell, d->nq);
    if (q->dead)     return LT_WHY(LT_W_KQDEAD, LT_EHOLE, "doorbell", 0u,
                                   q->id, q->why);
    if (widx < q->nread) return LT_OK;
    if (widx - q->nread > (uint64_t)q->nslot)
        return lt_dvkill(d, q, LT_W_KWRAP);

    for (i = q->nread; i < widx && spun < LT_MAX_DPKT; i++, spun++) {
        const uint8_t *p = lt_dvptr(d, q->vmid, q->ring + (i % q->nslot)
                                    * LT_AQ_Z_DISPATCH, LT_AQ_Z_DISPATCH);
        uint8_t *r = lt_dvptr(d, q->vmid, q->rptr, 8u);
        lt_res_t rc;
        if (p == NULL || r == NULL) return lt_dvkill(d, q, LT_W_KRINGVA);
        rc = lt_dvpkt(d, q->id, p);
        if (rc != LT_OK) { q->nread = i; return rc; }
        q->nread = i + 1u;
        q->npkt++;
        lt_dvp64(r, 0x00080000u, q->nread);
    }
    return LT_OK;
}

/* ---- Events ---- */

lt_res_t
lt_dven(lt_dvst_t *d, uint32_t type, uint32_t autor, uint32_t *idout,
        uint32_t *trout, uint32_t *slout)
{
    lt_devt_t *e = NULL;

    assert(idout != NULL);
    assert(trout != NULL);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (slout == NULL) return LT_EBAD;
    if (type != LT_KC_EVENT_SIGNAL && type != LT_KC_EVENT_MEMORY
        && type != LT_KC_EVENT_HW_EXCEPTION)
        return LT_WHY(LT_W_KEVTYPE, LT_EHOLE, "create_event", 0u, type,
                      LT_KC_EVENT_SIGNAL);

    for (uint32_t i = 0u; i < LT_MAX_DEVT; i++)
        if (d->ev[i].live == 0u) { e = &d->ev[i]; break; }
    if (e == NULL) return LT_WHY(LT_W_KEVFULL, LT_EFULL, "create_event", 0u,
                                 d->nev, LT_MAX_DEVT);

    memset(e, 0, sizeof *e);
    e->id    = d->nexte;
    e->type  = type;
    e->trig  = d->nexte;
    e->slot  = d->nexte;
    e->autor = (autor != 0u) ? 1u : 0u;
    e->live  = 1u;
    d->nexte++;
    d->nev++;

    *idout = e->id;
    *trout = e->trig;
    *slout = e->slot;
    return LT_OK;
}

lt_res_t
lt_dved(lt_dvst_t *d, uint32_t id)
{
    lt_devt_t *e = ebyid(d, id);

    assert(LT_MAX_DEVT > 0u);
    assert(d == NULL || d->nev <= LT_MAX_DEVT);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (e == NULL)   return LT_WHY(LT_W_KNOEV, LT_EBAD, "destroy_event",
                                   0u, id, d->nev);
    memset(e, 0, sizeof *e);
    d->nev--;
    return LT_OK;
}

lt_res_t
lt_dves(lt_dvst_t *d, uint32_t id)
{
    lt_devt_t *e = ebyid(d, id);

    assert(LT_MAX_DEVT > 0u);
    assert(d == NULL || d->nev <= LT_MAX_DEVT);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (e == NULL)   return LT_WHY(LT_W_KNOEV, LT_EBAD, "set_event",
                                   0u, id, d->nev);
    e->set = 1u;
    return LT_OK;
}

lt_res_t
lt_dver(lt_dvst_t *d, uint32_t id)
{
    lt_devt_t *e = ebyid(d, id);

    assert(LT_MAX_DEVT > 0u);
    assert(d == NULL || d->nev <= LT_MAX_DEVT);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (e == NULL)   return LT_WHY(LT_W_KNOEV, LT_EBAD, "reset_event",
                                   0u, id, d->nev);
    e->set = 0u;
    return LT_OK;
}

const lt_devt_t *
lt_dvev(const lt_dvst_t *d, uint32_t id)
{
    uint32_t i = eix(d, id);

    assert(LT_MAX_DEVT > 0u);
    assert(d == NULL || d->nev <= LT_MAX_DEVT);

    return (i < LT_MAX_DEVT) ? &d->ev[i] : NULL;
}

lt_res_t
lt_dvew(lt_dvst_t *d, const uint32_t *ids, uint32_t n, uint32_t all,
        uint32_t *out)
{
    uint32_t hit = 0u;

    assert(out != NULL);
    assert(LT_MAX_DEVT > 0u);

    if (!lt_dvon(d)) return LT_W0(LT_W_KNORUN, LT_EBAD);
    if (ids == NULL || n == 0u || n > LT_MAX_DEVT) return LT_EBAD;

    for (uint32_t i = 0u; i < n; i++) {
        lt_devt_t *e = ebyid(d, ids[i]);
        if (e == NULL) return LT_WHY(LT_W_KNOEV, LT_EBAD, "wait_events",
                                     0u, ids[i], d->nev);
        if (e->set == 0u) continue;
        hit++;
        if (e->autor) e->set = 0u;
    }
    *out = (all != 0u) ? (hit == n) : (hit != 0u);
    return LT_OK;
}
