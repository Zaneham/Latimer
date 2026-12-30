/*
 * lt_khnd.c — one function per ioctl the device answers, and one refusal
 * for every ioctl it does not.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_kfd.h"
#include "lt_why.h"
#include "apert_ids.h"
#include "kern_ids.h"
#include "mmap_ids.h"
#include <string.h>
#include <assert.h>

#define NAPTR  (LT_KF_GET_PROCESS_APERTURES_PROCESS_APERTURES >> 16)
#define NAPERT (NAPTR / LT_AP_Z_APERT)

/* ---- Reading and writing the copied argument ---- */

static uint32_t g32(const uint8_t *a, uint32_t f) { return lt_dvg32(a, f); }
static uint64_t g64(const uint8_t *a, uint32_t f) { return lt_dvg64(a, f); }
static void     put(uint8_t *a, uint32_t f, uint64_t v) { lt_dvp64(a, f, v); }

static int fail(uint16_t why, const char *what, uint32_t a, uint32_t b)
{
    assert(why != 0u);
    assert(what != NULL);
    return (int)LT_WHY(why, LT_KE_INVAL, what, 0u, a, b);
}

static int usr(uint64_t p, uint64_t n, uint64_t al)
{
    assert(n != 0u);
    assert(al == 4u || al == 8u);

    return p != 0u && (p & (al - 1u)) == 0u && p + n < LT_KUTOP;
}

/* ---- Shared virtual memory ---- */

#define SV_SET  0u       /* per linux kfd_ioctl.h:772 */
#define SV_LAST 7u       /* per linux kfd_ioctl.h:813 */
#define SV_ATTR 8u       /* per linux kfd_ioctl.h:824 */
#define SV_PAGE 0x1000u  /* per linux k_kfd_chardev.c kfd_ioctl_svm */

/* ---- Which open file an ioctl names ---- */

static uint32_t FID;
static uint8_t  FSET;

void
lt_kfid(uint32_t fid)
{
    assert(FSET <= 1u);
    assert(LT_KE_BUSY < 0);

    FID  = fid;
    FSET = 1u;
}

static int done(lt_res_t rc)
{
    assert(rc <= LT_OK);
    assert(LT_KE_INVAL != 0);

    return (rc == LT_OK) ? 0 : LT_KE_INVAL;
}

static lt_dvst_t *sel(const uint8_t *a, uint32_t f, const char *what)
{
    uint32_t   gpu = g32(a, f);
    lt_dvst_t *d = lt_dvsel(gpu);

    assert(a != NULL);
    assert(what != NULL);

    if (d == NULL) (void)fail(LT_W_KBADGPU, what, gpu, lt_dvn());
    return d;
}

/* ---- The device answers for itself ---- */

static int h_ver(uint8_t *a)
{
    const lt_dvst_t *d = lt_dvix(0u);

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (!lt_dvon(d)) return LT_KE_NODEV;
    put(a, LT_KF_GET_VERSION_MAJOR_VERSION, lt_dvnod(d)->kmaj);
    put(a, LT_KF_GET_VERSION_MINOR_VERSION, lt_dvnod(d)->kmin);
    return 0;
}

static int h_acq(uint8_t *a)
{
    lt_dvst_t *d = sel(a, LT_KF_ACQUIRE_VM_GPU_ID, "acquire_vm");
    uint32_t   f = (FSET != 0u) ? FID : g32(a, LT_KF_ACQUIRE_VM_DRM_FD) + 1u;
    lt_res_t   rc;

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    FSET = 0u;
    if (d == NULL) return LT_KE_INVAL;
    rc = lt_dvacq(d, f);
    if (rc != LT_OK && lt_dvvm(d)) return LT_KE_BUSY;  /* per linux k_kfd_chardev.c:1026 */
    return done(rc);
}

static int h_xnk(uint8_t *a)
{
    assert(a != NULL);
    assert(LT_KE_PERM < 0);

    return LT_KE_PERM;                                /* per linux k_kfd_chardev.c:1771 */
}

static int h_run(uint8_t *a)
{
    lt_res_t rc;

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    rc = lt_dvrun(lt_dvix(0u), g32(a, LT_KF_RUNTIME_ENABLE_MODE_MASK));
    if (rc != LT_OK) return LT_KE_INVAL;
    put(a, LT_KF_RUNTIME_ENABLE_CAPABILITIES_MASK, 0u);
    return 0;
}

static int h_clk(uint8_t *a)
{
    lt_dvst_t *d = sel(a, LT_KF_GET_CLOCK_COUNTERS_GPU_ID,
                       "get_clock_counters");

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (d == NULL) return LT_KE_INVAL;
    lt_dvtick(d);
    put(a, LT_KF_GET_CLOCK_COUNTERS_GPU_CLOCK_COUNTER, lt_dvclk(d));
    put(a, LT_KF_GET_CLOCK_COUNTERS_CPU_CLOCK_COUNTER, lt_dvclk(d));
    put(a, LT_KF_GET_CLOCK_COUNTERS_SYSTEM_CLOCK_COUNTER, lt_dvclk(d));
    put(a, LT_KF_GET_CLOCK_COUNTERS_SYSTEM_CLOCK_FREQ, lt_dvnod(d)->tick);
    return 0;
}

static int h_avail(uint8_t *a)
{
    lt_dvst_t *d = sel(a, LT_KF_AVAILABLE_MEMORY_GPU_ID, "available_memory");

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (d == NULL) return LT_KE_INVAL;
    put(a, LT_KF_AVAILABLE_MEMORY_AVAILABLE, lt_dvfree(d));
    return 0;
}

static int h_pol(uint8_t *a)
{
    lt_dvst_t *d = sel(a, LT_KF_SET_MEMORY_POLICY_GPU_ID, "set_memory_policy");
    uint32_t   c = g32(a, LT_KF_SET_MEMORY_POLICY_DEFAULT_POLICY);
    uint32_t   t = g32(a, LT_KF_SET_MEMORY_POLICY_ALTERNATE_POLICY);

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (d == NULL) return LT_KE_INVAL;
    if (c > LT_KC_CACHE_POLICY_NONCOHERENT || t > LT_KC_CACHE_POLICY_NONCOHERENT)
        return fail(LT_W_KBADARG, "set_memory_policy", c, t);
    return done(lt_dvpol(d, c, t,
                         g64(a, LT_KF_SET_MEMORY_POLICY_ALTERNATE_APERTURE_BASE),
                         g64(a, LT_KF_SET_MEMORY_POLICY_ALTERNATE_APERTURE_SIZE)));
}

static int h_scr(uint8_t *a)
{
    lt_dvst_t *d = sel(a, LT_KF_SET_SCRATCH_BACKING_VA_GPU_ID,
                       "set_scratch_backing_va");

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (d == NULL) return LT_KE_INVAL;
    return done(lt_dvscr(d, g64(a, LT_KF_SET_SCRATCH_BACKING_VA_VA_ADDR)));
}

static int h_trap(uint8_t *a)
{
    lt_dvst_t *d = sel(a, LT_KF_SET_TRAP_HANDLER_GPU_ID, "set_trap_handler");

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (d == NULL) return LT_KE_INVAL;
    return done(lt_dvtrap(d, g64(a, LT_KF_SET_TRAP_HANDLER_TBA_ADDR),
                          g64(a, LT_KF_SET_TRAP_HANDLER_TMA_ADDR)));
}

/* ---- Where the apertures sit, as kfd_flat_memory.c places them ---- */

static void apert(const lt_dvst_t *d, uint8_t *e)
{
    assert(d != NULL);
    assert(LT_AP_Z_APERT == 56u);

    put(e, LT_AP_APERT_LDS_BASE, LT_KN_LDS_BASE);
    put(e, LT_AP_APERT_LDS_LIMIT, LT_KN_LDS_LIMIT);
    put(e, LT_AP_APERT_SCRATCH_BASE, LT_KN_SCRATCH_BASE);
    put(e, LT_AP_APERT_SCRATCH_LIMIT, LT_KN_SCRATCH_LIMIT);
    put(e, LT_AP_APERT_GPUVM_BASE, LT_KN_GPUVM_BASE);
    put(e, LT_AP_APERT_GPUVM_LIMIT, LT_KN_GPUVM_LIMIT);
    put(e, LT_AP_APERT_GPU_ID, lt_dvnod(d)->gpu);
    put(e, LT_AP_APERT_PAD, 0u);
}

static int h_apn(uint8_t *a)
{
    uint64_t p = g64(a, LT_KF_GET_PROCESS_APERTURES_NEW_KFD_PROCESS_DEVICE_APERTURES_PTR);
    uint32_t n = g32(a, LT_KF_GET_PROCESS_APERTURES_NEW_NUM_OF_NODES);
    uint32_t k = lt_dvn();
    uint8_t  e[LT_AP_Z_APERT];

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (!lt_dvon(lt_dvix(0u))) return LT_KE_INVAL;
    if (n == 0u) {
        put(a, LT_KF_GET_PROCESS_APERTURES_NEW_NUM_OF_NODES, k);
        return 0;
    }
    if (n > k) n = k;
    if (!usr(p, (uint64_t)n * sizeof e, 8u))
        return (int)LT_WHY(LT_W_KBADARG, LT_KE_FAULT, "get_process_apertures_new",
                           0u, (uint32_t)(p >> 32), n);
    for (uint32_t i = 0u; i < n && i < LT_MAX_DEV; i++) {
        apert(lt_dvix(i), e);
        memcpy((void *)(uintptr_t)(p + (uint64_t)i * sizeof e), e, sizeof e);
    }
    put(a, LT_KF_GET_PROCESS_APERTURES_NEW_NUM_OF_NODES, n);
    return 0;
}

static int h_apo(uint8_t *a)
{
    uint32_t k = lt_dvn();
    uint32_t b = LT_KF_GET_PROCESS_APERTURES_PROCESS_APERTURES & 0xFFFFu;

    assert(a != NULL);
    assert(LT_KS_GET_PROCESS_APERTURES >= LT_AP_Z_APERT + 8u);

    if (!lt_dvon(lt_dvix(0u))) return LT_KE_INVAL;
    if (k > NAPERT) k = NAPERT;
    for (uint32_t i = 0u; i < k && i < LT_MAX_DEV; i++)
        apert(lt_dvix(i), a + b + i * LT_AP_Z_APERT);
    put(a, LT_KF_GET_PROCESS_APERTURES_NUM_OF_NODES, k);
    return 0;
}

/* ---- Memory ---- */

static int h_alc(uint8_t *a)
{
    lt_dvst_t *d = sel(a, LT_KF_ALLOC_MEMORY_OF_GPU_GPU_ID, "alloc");
    uint64_t   h = 0u, m = 0u;
    lt_res_t   rc;

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (d == NULL) return LT_KE_INVAL;
    rc = lt_dvalc(d, g64(a, LT_KF_ALLOC_MEMORY_OF_GPU_VA_ADDR),
                  g64(a, LT_KF_ALLOC_MEMORY_OF_GPU_SIZE),
                  g32(a, LT_KF_ALLOC_MEMORY_OF_GPU_FLAGS), &h, &m);
    if (rc != LT_OK) return LT_KE_INVAL;
    put(a, LT_KF_ALLOC_MEMORY_OF_GPU_HANDLE, h);
    put(a, LT_KF_ALLOC_MEMORY_OF_GPU_MMAP_OFFSET, m);
    return 0;
}

static int h_fre(uint8_t *a)
{
    uint64_t h = g64(a, LT_KF_FREE_MEMORY_OF_GPU_HANDLE);

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    return done(lt_dvfre(lt_dvsel((uint32_t)(h >> 32)), h));
}

static uint32_t each(uint64_t p, uint32_t n, uint64_t h, int un)
{
    const uint8_t *e = (const uint8_t *)(uintptr_t)p;
    uint32_t       ok = 0u;

    assert(n != 0u);
    assert(n <= LT_MAX_DEV);

    for (uint32_t i = 0u; i < n && i < LT_MAX_DEV; i++) {
        uint32_t   gpu = lt_dvg32(e + (size_t)i * 4u, 0x00040000u);
        lt_dvst_t *d = lt_dvsel(gpu);
        if (d == NULL) {
            (void)fail(LT_W_KBADGPU, un ? "unmap" : "map", gpu, lt_dvn());
            break;
        }
        if (((un != 0) ? lt_dvunm(d, h) : lt_dvmap(d, h)) != LT_OK) break;
        ok++;
    }
    return ok;
}

static int h_map(uint8_t *a)
{
    uint64_t p = g64(a, LT_KF_MAP_MEMORY_TO_GPU_DEVICE_IDS_ARRAY_PTR);
    uint32_t n = g32(a, LT_KF_MAP_MEMORY_TO_GPU_N_DEVICES);
    uint32_t ok;

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (n == 0u || n > LT_MAX_DEV || !usr(p, (uint64_t)n * 4u, 4u))
        return fail(LT_W_KBADARG, "map", n, LT_MAX_DEV);
    ok = each(p, n, g64(a, LT_KF_MAP_MEMORY_TO_GPU_HANDLE), 0);
    put(a, LT_KF_MAP_MEMORY_TO_GPU_N_SUCCESS, ok);
    return (ok == n) ? 0 : LT_KE_INVAL;
}

static int h_unm(uint8_t *a)
{
    uint64_t p = g64(a, LT_KF_UNMAP_MEMORY_FROM_GPU_DEVICE_IDS_ARRAY_PTR);
    uint32_t n = g32(a, LT_KF_UNMAP_MEMORY_FROM_GPU_N_DEVICES);
    uint32_t ok;

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (n == 0u || n > LT_MAX_DEV || !usr(p, (uint64_t)n * 4u, 4u))
        return fail(LT_W_KBADARG, "unmap", n, LT_MAX_DEV);
    ok = each(p, n, g64(a, LT_KF_UNMAP_MEMORY_FROM_GPU_HANDLE), 1);
    put(a, LT_KF_UNMAP_MEMORY_FROM_GPU_N_SUCCESS, ok);
    return (ok == n) ? 0 : LT_KE_INVAL;
}

/* ---- Queues ---- */

static int h_crq(uint8_t *a)
{
    lt_dvst_t *d = sel(a, LT_KF_CREATE_QUEUE_GPU_ID, "create_queue");
    uint32_t   id = 0u;
    uint64_t   db = 0u;
    lt_res_t   rc;

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    if (d == NULL) return LT_KE_INVAL;
    rc = lt_dvqn(d, g32(a, LT_KF_CREATE_QUEUE_QUEUE_TYPE),
                 g64(a, LT_KF_CREATE_QUEUE_RING_BASE_ADDRESS),
                 g32(a, LT_KF_CREATE_QUEUE_RING_SIZE),
                 g64(a, LT_KF_CREATE_QUEUE_READ_POINTER_ADDRESS),
                 g64(a, LT_KF_CREATE_QUEUE_WRITE_POINTER_ADDRESS), &id, &db);
    if (rc != LT_OK) return LT_KE_INVAL;
    if (lt_dvqcs(d, id, g64(a, LT_KF_CREATE_QUEUE_CTX_SAVE_RESTORE_ADDRESS))
        != LT_OK) return LT_KE_INVAL;
    put(a, LT_KF_CREATE_QUEUE_QUEUE_ID, id);
    put(a, LT_KF_CREATE_QUEUE_DOORBELL_OFFSET, db);
    return 0;
}

static int h_dsq(uint8_t *a)
{
    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    return done(lt_dvqd(lt_dvix(0u), g32(a, LT_KF_DESTROY_QUEUE_QUEUE_ID)));
}

/* ---- Events ---- */

static int h_crev(uint8_t *a)
{
    uint32_t id = 0u, tr = 0u, sl = 0u;
    lt_res_t rc;

    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);

    rc = lt_dven(lt_dvix(0u), g32(a, LT_KF_CREATE_EVENT_EVENT_TYPE),
                 g32(a, LT_KF_CREATE_EVENT_AUTO_RESET), &id, &tr, &sl);
    if (rc != LT_OK) return LT_KE_INVAL;
    put(a, LT_KF_CREATE_EVENT_EVENT_ID, id);
    put(a, LT_KF_CREATE_EVENT_EVENT_TRIGGER_DATA, tr);
    put(a, LT_KF_CREATE_EVENT_EVENT_SLOT_INDEX, sl);
    put(a, LT_KF_CREATE_EVENT_EVENT_PAGE_OFFSET,
        (g32(a, LT_KF_CREATE_EVENT_EVENT_TYPE) == LT_KC_EVENT_SIGNAL)
            ? ((uint64_t)LT_MM_TYPE_EVENTS << 62) : 0u);
    return 0;
}

static int h_dsev(uint8_t *a)
{
    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);
    return done(lt_dved(lt_dvix(0u), g32(a, LT_KF_DESTROY_EVENT_EVENT_ID)));
}

static int h_stev(uint8_t *a)
{
    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);
    return done(lt_dves(lt_dvix(0u), g32(a, LT_KF_SET_EVENT_EVENT_ID)));
}

static int h_rsev(uint8_t *a)
{
    assert(a != NULL);
    assert(LT_MAX_KBUF > 0u);
    return done(lt_dver(lt_dvix(0u), g32(a, LT_KF_RESET_EVENT_EVENT_ID)));
}

static int h_wait(uint8_t *a)
{
    uint32_t       ids[LT_MAX_KEVW];
    uint64_t       p = g64(a, LT_KF_WAIT_EVENTS_EVENTS_PTR);
    uint32_t       n = g32(a, LT_KF_WAIT_EVENTS_NUM_EVENTS);
    uint32_t       hit = 0u;
    const uint8_t *e;

    assert(a != NULL);
    assert(LT_MAX_KEVW > 0u);

    if (n == 0u || n > LT_MAX_KEVW || !usr(p, (uint64_t)n * LT_AP_Z_EVDATA, 8u))
        return fail(LT_W_KBADARG, "wait_events", n, LT_MAX_KEVW);
    e = (const uint8_t *)(uintptr_t)p;
    for (uint32_t i = 0u; i < n; i++)
        ids[i] = lt_dvg32(e + (size_t)i * LT_AP_Z_EVDATA, LT_AP_EVDATA_EVENT_ID);

    if (lt_dvew(lt_dvix(0u), ids, n, g32(a, LT_KF_WAIT_EVENTS_WAIT_FOR_ALL),
                &hit) != LT_OK)
        return LT_KE_INVAL;
    put(a, LT_KF_WAIT_EVENTS_WAIT_RESULT, hit ? 0u : 1u);
    return 0;
}

/* ---- Everything else ---- */

static int nope(lt_kioc_t k)
{
    assert((uint32_t)k < LT_KFD_NIOC);
    assert(lt_kfd_nioc == LT_KFD_NIOC);

    return (int)LT_WHY(LT_W_KNOIOC, LT_KE_NOSYS, lt_kname(k), 0u,
                       lt_kfd_ioc[k].nr, LT_KFD_NIOC);
}

/* A kernel translated for the host reaches the process's own pages at their
   own addresses, so a range is shared the moment it is named and what the
   attributes ask for is already so. The device keeps where the range is, as a
   signal may live there, and not what was asked of it, so a read back
   refuses. */
static int h_svm(uint8_t *a)
{
    uint64_t p = g64(a, LT_KF_SVM_START_ADDR), n = g64(a, LT_KF_SVM_SIZE);
    uint32_t k = g32(a, LT_KF_SVM_NATTR);

    assert(a != NULL);
    assert(LT_MAX_KBUF > LT_KS_SVM);

    if (g32(a, LT_KF_SVM_OP) != SV_SET
        || lt_dveng(lt_dvix(0u)) == LT_LAENE_CARD) return nope(LT_KI_SVM);
    if (p == 0u || n == 0u || ((p | n) & (SV_PAGE - 1u)) != 0u
        || p >= LT_KUTOP || n > LT_KUTOP - p)
        return fail(LT_W_KBADARG, "svm", (uint32_t)(p >> 32), (uint32_t)p);
    if (k == 0u || k > (LT_MAX_KBUF - LT_KS_SVM) / SV_ATTR)
        return fail(LT_W_KBADARG, "svm", k, LT_MAX_KBUF);
    for (uint32_t i = 0u; i < k; i++) {
        uint32_t t = g32(a + LT_KS_SVM + i * SV_ATTR, 0x00040000u);

        if (t > SV_LAST) return fail(LT_W_KBADARG, "svm", t, SV_LAST);
    }
    return (lt_dvsva(lt_dvix(0u), p, p + n) == LT_OK) ? 0 : LT_KE_NOMEM;
}

int
lt_khnd(lt_kioc_t k, uint8_t *a)
{
    assert(a != NULL);
    assert((uint32_t)k <= LT_KFD_NIOC);

    switch (k) {
    case LT_KI_GET_VERSION:                  return h_ver(a);
    case LT_KI_CREATE_QUEUE:                 return h_crq(a);
    case LT_KI_DESTROY_QUEUE:                return h_dsq(a);
    case LT_KI_SET_MEMORY_POLICY:            return h_pol(a);
    case LT_KI_GET_CLOCK_COUNTERS:           return h_clk(a);
    case LT_KI_GET_PROCESS_APERTURES:        return h_apo(a);
    case LT_KI_UPDATE_QUEUE:                 return nope(k);
    case LT_KI_CREATE_EVENT:                 return h_crev(a);
    case LT_KI_DESTROY_EVENT:                return h_dsev(a);
    case LT_KI_SET_EVENT:                    return h_stev(a);
    case LT_KI_RESET_EVENT:                  return h_rsev(a);
    case LT_KI_WAIT_EVENTS:                  return h_wait(a);
    case LT_KI_DBG_REGISTER_DEPRECATED:      return nope(k);
    case LT_KI_DBG_UNREGISTER_DEPRECATED:    return nope(k);
    case LT_KI_DBG_ADDRESS_WATCH_DEPRECATED: return nope(k);
    case LT_KI_DBG_WAVE_CONTROL_DEPRECATED:  return nope(k);
    case LT_KI_SET_SCRATCH_BACKING_VA:       return h_scr(a);
    case LT_KI_GET_TILE_CONFIG:              return nope(k);
    case LT_KI_SET_TRAP_HANDLER:             return h_trap(a);
    case LT_KI_GET_PROCESS_APERTURES_NEW:    return h_apn(a);
    case LT_KI_ACQUIRE_VM:                   return h_acq(a);
    case LT_KI_ALLOC_MEMORY_OF_GPU:          return h_alc(a);
    case LT_KI_FREE_MEMORY_OF_GPU:           return h_fre(a);
    case LT_KI_MAP_MEMORY_TO_GPU:            return h_map(a);
    case LT_KI_UNMAP_MEMORY_FROM_GPU:        return h_unm(a);
    case LT_KI_SET_CU_MASK:                  return nope(k);
    case LT_KI_GET_QUEUE_WAVE_STATE:         return nope(k);
    case LT_KI_GET_DMABUF_INFO:              return nope(k);
    case LT_KI_IMPORT_DMABUF:                return nope(k);
    case LT_KI_ALLOC_QUEUE_GWS:              return nope(k);
    case LT_KI_SMI_EVENTS:                   return nope(k);
    case LT_KI_SVM:                          return h_svm(a);
    case LT_KI_SET_XNACK_MODE:               return h_xnk(a);
    case LT_KI_CRIU_OP:                      return nope(k);
    case LT_KI_AVAILABLE_MEMORY:             return h_avail(a);
    case LT_KI_EXPORT_DMABUF:                return nope(k);
    case LT_KI_RUNTIME_ENABLE:               return h_run(a);
    case LT_KI_DBG_TRAP:                     return nope(k);
    case LT_KI_NONE:
    default: break;
    }
    return LT_KE_INVAL;
}
