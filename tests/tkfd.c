/*
 * tkfd.c — the KFD surface and the device behind it.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_kfd.h"
#include "lt_hsa.h"
#include "lt_why.h"
#include "apert_ids.h"
#include "mmap_ids.h"
#include "kern_ids.h"
#include "drm_ids.h"
#include "aqlv_ids.h"
#include "pm4_ids.h"
#include "gcn_tgt.h"
#include "lt_gas.h"
#include "lt_obs.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ---- A slab standing in for the memory a shim would have mapped ---- */

#define TK_SLAB  (256u * 1024u)
#define TK_RING  4096u

/* ---- The device under test ---- */

static lt_dvst_t *dv(void)
{
    return lt_dvix(0u);
}

static uint8_t SLAB[TK_SLAB] __attribute__((aligned(4096)));

static uint64_t at(uint32_t off)
{
    return (uint64_t)(uintptr_t)(SLAB + off);
}

static uint32_t rq(lt_kioc_t k)
{
    return lt_kfd_ioc[k].req;
}

static int alloc(int fd, uint64_t va, uint64_t n, uint32_t fl, uint64_t *h)
{
    uint8_t a[LT_KS_ALLOC_MEMORY_OF_GPU];
    int     r;

    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_ALLOC_MEMORY_OF_GPU_VA_ADDR, va);
    lt_dvp64(a, LT_KF_ALLOC_MEMORY_OF_GPU_SIZE, n);
    lt_dvp64(a, LT_KF_ALLOC_MEMORY_OF_GPU_FLAGS, fl);
    lt_dvp64(a, LT_KF_ALLOC_MEMORY_OF_GPU_GPU_ID, lt_dvnod(dv())->gpu);
    r = lt_kioc(fd, rq(LT_KI_ALLOC_MEMORY_OF_GPU), a);
    if (r == 0 && h != NULL)
        *h = lt_dvg64(a, LT_KF_ALLOC_MEMORY_OF_GPU_HANDLE);
    return r;
}

static int mapto(int fd, uint64_t h)
{
    static uint32_t ids[LT_MAX_DEV];
    uint8_t         a[LT_KS_MAP_MEMORY_TO_GPU];

    ids[0] = lt_dvnod(dv())->gpu;
    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_MAP_MEMORY_TO_GPU_HANDLE, h);
    lt_dvp64(a, LT_KF_MAP_MEMORY_TO_GPU_N_DEVICES, 1u);
    lt_dvp64(a, LT_KF_MAP_MEMORY_TO_GPU_DEVICE_IDS_ARRAY_PTR,
             (uint64_t)(uintptr_t)ids);
    return lt_kioc(fd, rq(LT_KI_MAP_MEMORY_TO_GPU), a);
}

static int bringup(void)
{
    uint8_t a[LT_KS_RUNTIME_ENABLE];
    int     fd;

    lt_wclr();
    th_dset("gfx1100:host");
    (void)lt_kdini();
    fd = lt_kopen(LT_KFD_PATH);
    if (fd <= 0) return -1;

    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_ACQUIRE_VM_GPU_ID, lt_dvnod(dv())->gpu);
    if (lt_kioc(fd, rq(LT_KI_ACQUIRE_VM), a) != 0) return -1;

    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_RUNTIME_ENABLE_MODE_MASK,
             LT_KC_RUNTIME_ENABLE_MODE_ENABLE_MASK);
    if (lt_kioc(fd, rq(LT_KI_RUNTIME_ENABLE), a) != 0) return -1;
    return fd;
}

/* ---- The table is the kernel's, not ours ---- */

static void kfd01(void)
{
    CHEQI(lt_kfd_nioc, LT_KFD_NIOC);
    for (uint32_t i = 0u; i < lt_kfd_nioc; i++) {
        uint32_t r = lt_kfd_ioc[i].req;
        CHEQX((r >> 8) & 0xFFu, LT_KFD_BASE);
        CHEQX(r & 0xFFu, lt_kfd_ioc[i].nr);
        CHEQX((r >> 16) & 0x3FFFu, lt_kfd_ioc[i].size);
        CHEQI(lt_kwhich(lt_kfd_ioc[i].nr), (long)i);
    }
    CHEQI(lt_kwhich(0xFFu), LT_KI_NONE);
    CHEQX(LT_KR_GET_VERSION, 0x80084B01u);
    PASS();
}
TH_REG("kfd", 1, "every request number is its own asm-generic encoding", kfd01)

static void kfd02(void)
{
    hsa_kernel_dispatch_packet_t p;

    CHEQI(sizeof p, LT_AQ_Z_DISPATCH);
    CHEQI(offsetof(hsa_kernel_dispatch_packet_t, header),
          LT_AQ_DISPATCH_HEADER & 0xFFFFu);
    CHEQI(offsetof(hsa_kernel_dispatch_packet_t, setup),
          LT_AQ_DISPATCH_SETUP & 0xFFFFu);
    CHEQI(offsetof(hsa_kernel_dispatch_packet_t, grid_size_x),
          LT_AQ_DISPATCH_GRID_SIZE_X & 0xFFFFu);
    CHEQI(offsetof(hsa_kernel_dispatch_packet_t, group_segment_size),
          LT_AQ_DISPATCH_GROUP_SEGMENT_SIZE & 0xFFFFu);
    CHEQI(offsetof(hsa_kernel_dispatch_packet_t, kernel_object),
          LT_AQ_DISPATCH_KERNEL_OBJECT & 0xFFFFu);
    CHEQI(offsetof(hsa_kernel_dispatch_packet_t, kernarg_address),
          LT_AQ_DISPATCH_KERNARG_ADDRESS & 0xFFFFu);
    CHEQI(offsetof(hsa_kernel_dispatch_packet_t, completion_signal),
          LT_AQ_DISPATCH_COMPLETION_SIGNAL & 0xFFFFu);
    CHEQI(sizeof(hsa_barrier_and_packet_t), LT_AQ_Z_BARRIER);
    PASS();
}
TH_REG("kfd", 2, "the packet spec and the HSA header agree offset for offset",
       kfd02)

static void kfd03(void)
{
    CHEQI(LT_SG_Z_SIGNAL, 64);
    CHEQX(LT_SG_SIGNAL_VALUE, 0x00080008u);
    CHEQX(LT_SG_SIGNAL_EVENT_MAILBOX_PTR, 0x00080010u);
    CHEQX(LT_SG_SIGNAL_EVENT_ID, 0x00040018u);
    CHEQI(LT_AP_Z_APERT, 56);
    CHEQI(LT_AP_Z_EVDATA, 48);
    CHEQX(LT_AP_EVDATA_EVENT_ID, 0x00040028u);
    CHEQI(LT_MM_DBELL_PAGE, 8192);
    CHEQI(LT_MM_TYPE_DOORBELL, 3);
    PASS();
}
TH_REG("kfd", 3, "the signal, the aperture and the mmap encoding are sized",
       kfd03)

/* ---- The way in ---- */

static void kfd04(void)
{
    uint8_t a[64];
    int     fd = bringup();

    CHECK(fd > 0);
    memset(a, 0, sizeof a);
    CHEQI(lt_kioc(fd + 7, rq(LT_KI_GET_VERSION), a), LT_KE_BADF);
    CHEQI(lt_kioc(fd, 0x80084C01u, a), LT_KE_INVAL);
    CHEQI(lt_kioc(fd, 0x80084B7Fu, a), LT_KE_INVAL);
    CHEQI(lt_kioc(fd, rq(LT_KI_GET_VERSION), NULL), LT_KE_INVAL);
    CHECK(lt_knmiss() >= 2u);
    CHEQI(lt_kclos(fd), 0);
    CHEQI(lt_kclos(fd), LT_KE_BADF);
    PASS();
}
TH_REG("kfd", 4, "a foreign descriptor and an unknown number are refused",
       kfd04)

static void kfd05(void)
{
    uint8_t a[64];
    int     fd = bringup();

    CHECK(fd > 0);
    memset(a, 0, sizeof a);
    CHEQI(lt_kioc(fd, rq(LT_KI_GET_VERSION), a), 0);
    CHEQI(lt_dvg32(a, LT_KF_GET_VERSION_MAJOR_VERSION), 1);
    CHEQI(lt_dvg32(a, LT_KF_GET_VERSION_MINOR_VERSION), lt_dvnod(dv())->kmin);

    memset(a, 0xAA, sizeof a);
    CHEQI(lt_kioc(fd, 0x80044B01u, a), 0);
    CHEQI(lt_dvg32(a, LT_KF_GET_VERSION_MAJOR_VERSION), 1);
    CHEQX(a[4], 0xAAu);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 5, "a short argument is zero padded and only its bytes come back",
       kfd05)

/* ---- The address space ---- */

static void kfd06(void)
{
    uint64_t h = 0u;
    uint8_t  a[LT_KS_FREE_MEMORY_OF_GPU];
    int      fd = bringup();

    CHECK(fd > 0);
    CHEQI(alloc(fd, 0u, 4096u, LT_KC_ALLOC_MEM_FLAGS_GTT, &h), LT_KE_INVAL);
    CHEQI(alloc(fd, at(0), 0u, LT_KC_ALLOC_MEM_FLAGS_GTT, &h), LT_KE_INVAL);
    CHEQI(alloc(fd, ~0ull - 16u, 4096u, LT_KC_ALLOC_MEM_FLAGS_GTT, &h),
          LT_KE_INVAL);
    CHEQI(alloc(fd, at(0), 4096u, LT_KC_ALLOC_MEM_FLAGS_GTT, &h), 0);
    CHECK((h >> 32) == lt_dvnod(dv())->gpu);
    CHEQI(alloc(fd, at(2048), 4096u, LT_KC_ALLOC_MEM_FLAGS_GTT, NULL),
          LT_KE_INVAL);

    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_FREE_MEMORY_OF_GPU_HANDLE, h + 999u);
    CHEQI(lt_kioc(fd, rq(LT_KI_FREE_MEMORY_OF_GPU), a), LT_KE_INVAL);
    lt_dvp64(a, LT_KF_FREE_MEMORY_OF_GPU_HANDLE, h);
    CHEQI(lt_kioc(fd, rq(LT_KI_FREE_MEMORY_OF_GPU), a), 0);
    CHEQI(lt_dvnbo(dv()), 0);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 6, "a range with no address, no size, or an owner is refused",
       kfd06)

/* ---- Queues ---- */

static int mkq(int fd, uint32_t off, uint32_t *qid, uint64_t *db)
{
    uint8_t  a[LT_KS_CREATE_QUEUE];
    uint64_t h = 0u;
    int      r;

    if (alloc(fd, at(off), TK_RING + 4096u, LT_KC_ALLOC_MEM_FLAGS_GTT, &h) != 0)
        return -1;
    if (mapto(fd, h) != 0) return -1;

    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_CREATE_QUEUE_GPU_ID, lt_dvnod(dv())->gpu);
    lt_dvp64(a, LT_KF_CREATE_QUEUE_QUEUE_TYPE, LT_KC_QUEUE_TYPE_COMPUTE_AQL);
    lt_dvp64(a, LT_KF_CREATE_QUEUE_RING_BASE_ADDRESS, at(off));
    lt_dvp64(a, LT_KF_CREATE_QUEUE_RING_SIZE, TK_RING);
    lt_dvp64(a, LT_KF_CREATE_QUEUE_READ_POINTER_ADDRESS, at(off + TK_RING));
    lt_dvp64(a, LT_KF_CREATE_QUEUE_WRITE_POINTER_ADDRESS,
             at(off + TK_RING + 8u));
    r = lt_kioc(fd, rq(LT_KI_CREATE_QUEUE), a);
    if (r != 0) return r;
    *qid = lt_dvg32(a, LT_KF_CREATE_QUEUE_QUEUE_ID);
    *db  = lt_dvg64(a, LT_KF_CREATE_QUEUE_DOORBELL_OFFSET);
    return 0;
}

static void kfd07(void)
{
    uint32_t qid = 0u;
    uint64_t db = 0u;
    uint8_t  a[LT_KS_CREATE_QUEUE];
    int      fd = bringup();

    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(mkq(fd, 0u, &qid, &db), 0);
    CHECK(qid != 0u);
    CHEQI(db >> 62, LT_MM_TYPE_DOORBELL);
    CHEQI((db >> 46) & 0xFFFFu, lt_dvnod(dv())->gpu);
    CHEQI(db & (LT_MM_DBELL_PAGE - 1u), qid * LT_MM_DBELL_SIZE);
    CHEQI(lt_dvnq(dv()), 1);

    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_DESTROY_QUEUE_QUEUE_ID, qid + 40u);
    CHEQI(lt_kioc(fd, rq(LT_KI_DESTROY_QUEUE), a), LT_KE_INVAL);
    lt_dvp64(a, LT_KF_DESTROY_QUEUE_QUEUE_ID, qid);
    CHEQI(lt_kioc(fd, rq(LT_KI_DESTROY_QUEUE), a), 0);
    CHEQI(lt_dvnq(dv()), 0);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 7, "a queue hands back the doorbell the kernel would have",
       kfd07)

static void kfd08(void)
{
    uint8_t  a[LT_KS_CREATE_QUEUE];
    uint64_t h = 0u;
    int      fd = bringup();

    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(alloc(fd, at(0), TK_RING + 4096u, LT_KC_ALLOC_MEM_FLAGS_GTT, &h), 0);
    CHEQI(mapto(fd, h), 0);

    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_CREATE_QUEUE_GPU_ID, lt_dvnod(dv())->gpu);
    lt_dvp64(a, LT_KF_CREATE_QUEUE_QUEUE_TYPE, LT_KC_QUEUE_TYPE_SDMA);
    lt_dvp64(a, LT_KF_CREATE_QUEUE_RING_BASE_ADDRESS, at(0));
    lt_dvp64(a, LT_KF_CREATE_QUEUE_RING_SIZE, TK_RING);
    lt_dvp64(a, LT_KF_CREATE_QUEUE_READ_POINTER_ADDRESS, at(TK_RING));
    lt_dvp64(a, LT_KF_CREATE_QUEUE_WRITE_POINTER_ADDRESS, at(TK_RING + 8u));
    CHEQI(lt_kioc(fd, rq(LT_KI_CREATE_QUEUE), a), LT_KE_INVAL);

    lt_dvp64(a, LT_KF_CREATE_QUEUE_QUEUE_TYPE, LT_KC_QUEUE_TYPE_COMPUTE_AQL);
    lt_dvp64(a, LT_KF_CREATE_QUEUE_RING_SIZE, 3000u);
    CHEQI(lt_kioc(fd, rq(LT_KI_CREATE_QUEUE), a), LT_KE_INVAL);

    lt_dvp64(a, LT_KF_CREATE_QUEUE_RING_SIZE, TK_RING);
    lt_dvp64(a, LT_KF_CREATE_QUEUE_RING_BASE_ADDRESS, at(0) + TK_SLAB);
    CHEQI(lt_kioc(fd, rq(LT_KI_CREATE_QUEUE), a), LT_KE_INVAL);
    CHEQI(lt_dvnq(dv()), 0);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 8, "a ring outside mapped memory or the wrong shape is refused",
       kfd08)

/* ---- Events ---- */

static void kfd09(void)
{
    uint8_t  a[LT_KS_CREATE_EVENT];
    uint8_t  w[LT_KS_WAIT_EVENTS];
    uint8_t  ed[LT_AP_Z_EVDATA];
    uint32_t id;
    int      fd = bringup();

    CHECK(fd > 0);
    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_CREATE_EVENT_EVENT_TYPE, LT_KC_EVENT_SIGNAL);
    lt_dvp64(a, LT_KF_CREATE_EVENT_AUTO_RESET, 1u);
    CHEQI(lt_kioc(fd, rq(LT_KI_CREATE_EVENT), a), 0);
    id = lt_dvg32(a, LT_KF_CREATE_EVENT_EVENT_ID);
    CHECK(id != 0u);
    CHEQI(lt_dvg32(a, LT_KF_CREATE_EVENT_EVENT_SLOT_INDEX), id);

    memset(ed, 0, sizeof ed);
    lt_dvp64(ed, LT_AP_EVDATA_EVENT_ID, id);
    memset(w, 0, sizeof w);
    lt_dvp64(w, LT_KF_WAIT_EVENTS_EVENTS_PTR, (uint64_t)(uintptr_t)ed);
    lt_dvp64(w, LT_KF_WAIT_EVENTS_NUM_EVENTS, 1u);
    CHEQI(lt_kioc(fd, rq(LT_KI_WAIT_EVENTS), w), 0);
    CHEQI(lt_dvg32(w, LT_KF_WAIT_EVENTS_WAIT_RESULT), 1);

    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_SET_EVENT_EVENT_ID, id);
    CHEQI(lt_kioc(fd, rq(LT_KI_SET_EVENT), a), 0);
    CHEQI(lt_kioc(fd, rq(LT_KI_WAIT_EVENTS), w), 0);
    CHEQI(lt_dvg32(w, LT_KF_WAIT_EVENTS_WAIT_RESULT), 0);
    CHEQI(lt_kioc(fd, rq(LT_KI_WAIT_EVENTS), w), 0);
    CHEQI(lt_dvg32(w, LT_KF_WAIT_EVENTS_WAIT_RESULT), 1);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 9, "an auto reset event satisfies one wait and then no more",
       kfd09)

/* ---- What the device will not answer ---- */

static void kfd10(void)
{
    uint8_t a[256];
    int     fd = bringup();

    CHECK(fd > 0);
    memset(a, 0, sizeof a);
    CHEQI(lt_kioc(fd, rq(LT_KI_GET_TILE_CONFIG), a), LT_KE_NOSYS);
    CHEQI(lt_kioc(fd, rq(LT_KI_CRIU_OP), a), LT_KE_NOSYS);
    CHEQI(lt_kioc(fd, rq(LT_KI_DBG_TRAP), a), LT_KE_NOSYS);
    CHEQI(lt_kioc(fd, rq(LT_KI_SMI_EVENTS), a), LT_KE_NOSYS);
    CHECK(lt_wn() > 0u);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 10, "an ioctl the device does not answer says so and does nothing",
       kfd10)

static uint8_t FUZZ[LT_MAX_KBUF];

static void kfd11(void)
{
    uint8_t *a = FUZZ;
    int     fd = bringup();

    CHECK(fd > 0);
    for (uint32_t nr = 0u; nr < 256u; nr++) {
        uint32_t r = (3u << 30) | (64u << 16) | (LT_KFD_BASE << 8) | nr;
        memset(a, 0, sizeof FUZZ);
        (void)lt_kioc(fd, r, a);
        memset(a, 0xFF, sizeof FUZZ);
        (void)lt_kioc(fd, r, a);
    }
    CHECK(lt_dvon(dv()));
    memset(a, 0, sizeof FUZZ);
    CHEQI(lt_kioc(fd, rq(LT_KI_GET_VERSION), a), 0);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 11, "every command number, zeroed and set, and the device is up",
       kfd11)

/* ---- The dispatch path, without a code object to run ---- */

static void kfd12(void)
{
    uint32_t qid = 0u;
    uint64_t db = 0u;
    uint8_t *ring;
    int      fd = bringup();

    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(mkq(fd, 0u, &qid, &db), 0);

    ring = SLAB;
    lt_dvp64(ring, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_DISPATCH);
    lt_dvp64(ring, LT_AQ_DISPATCH_KERNEL_OBJECT, 0xDEADBEEFull);
    lt_dvp64(ring, LT_AQ_DISPATCH_GRID_SIZE_X, 1u);
    lt_dvp64(ring, LT_AQ_DISPATCH_GRID_SIZE_Y, 1u);
    lt_dvp64(ring, LT_AQ_DISPATCH_GRID_SIZE_Z, 1u);
    lt_dvp64(ring, LT_AQ_DISPATCH_WORKGROUP_SIZE_X, 1u);
    lt_dvp64(ring, LT_AQ_DISPATCH_WORKGROUP_SIZE_Y, 1u);
    lt_dvp64(ring, LT_AQ_DISPATCH_WORKGROUP_SIZE_Z, 1u);

    lt_wclr();
    CHEQI(lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 1u), LT_KE_INVAL);
    CHECK(lt_dvq(dv(), qid) != NULL);
    CHEQI(lt_dvq(dv(), qid)->dead, 1);
    CHEQI(lt_dvq(dv(), qid)->why, LT_W_KNOKD);
    CHECK(lt_dvon(dv()));
    PASS();
}
TH_REG("kfd", 12, "a dispatch naming no kernel kills its queue, not the device",
       kfd12)

static void kfd13(void)
{
    uint32_t qid = 0u;
    uint64_t db = 0u;
    uint8_t  a[64];
    int      fd = bringup();

    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(mkq(fd, 0u, &qid, &db), 0);

    lt_dvp64(SLAB, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_AGENT);
    lt_wclr();
    CHEQI(lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 1u), LT_KE_INVAL);
    CHEQI(lt_dvq(dv(), qid)->why, LT_W_KPKTTYPE);

    memset(a, 0, sizeof a);
    CHEQI(lt_kioc(fd, rq(LT_KI_GET_VERSION), a), 0);
    CHEQI(lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 2u), LT_KE_INVAL);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 13, "a packet type the processor does not run kills its queue",
       kfd13)

static void kfd14(void)
{
    uint32_t qid = 0u;
    uint64_t db = 0u, sig;
    uint64_t h = 0u;
    uint8_t *ring;
    int      fd = bringup();

    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(mkq(fd, 0u, &qid, &db), 0);
    sig = at(TK_RING + 4096u - 64u);
    CHEQI(alloc(fd, sig, 64u, LT_KC_ALLOC_MEM_FLAGS_GTT, &h), LT_KE_INVAL);

    sig = at(TK_RING + 2048u);
    lt_dvp64((uint8_t *)(uintptr_t)sig, LT_SG_SIGNAL_VALUE, 1u);

    ring = SLAB;
    lt_dvp64(ring, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_BARRIER_AND);
    lt_dvp64(ring, LT_AQ_DISPATCH_COMPLETION_SIGNAL, sig);

    CHEQI(lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 1u), 0);
    CHEQI((int64_t)lt_dvg64((const uint8_t *)(uintptr_t)sig,
                            LT_SG_SIGNAL_VALUE), 0);
    CHEQI(lt_dvg64((const uint8_t *)(uintptr_t)at(TK_RING), 0x00080000u), 1);
    CHEQI(lt_dvq(dv(), qid)->dead, 0);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 14, "a barrier retires and its completion signal comes down one",
       kfd14)

static void kfd15(void)
{
    uint32_t qid = 0u;
    uint64_t db = 0u, sig;
    int      fd = bringup();

    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(mkq(fd, 0u, &qid, &db), 0);
    sig = at(TK_RING + 2048u);
    lt_dvp64((uint8_t *)(uintptr_t)sig, LT_SG_SIGNAL_VALUE, 4u);

    lt_dvp64(SLAB, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_BARRIER_AND);
    lt_dvp64(SLAB, LT_AQ_BARRIER_DEP_SIGNAL0, sig);
    lt_dvp64(SLAB, LT_AQ_DISPATCH_COMPLETION_SIGNAL, 0u);

    lt_wclr();
    CHEQI(lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 1u), LT_KE_INVAL);
    CHEQI(lt_dvq(dv(), qid)->why, LT_W_KBARWAIT);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 15, "a barrier on a signal nothing satisfied refuses rather than hangs",
       kfd15)

static void kfd16(void)
{
    uint64_t k = 0u;
    int      fd = bringup();

    CHECK(fd > 0);
    CHEQI(lt_kmmap(fd, lt_dvdbas(dv()), LT_MM_DBELL_PAGE, &k), 0);
    CHEQI(k, LT_MM_TYPE_DOORBELL);
    CHEQI(lt_kmmap(fd, lt_dvdbas(dv()), 4096u, &k), LT_KE_INVAL);
    CHEQI(lt_kmmap(fd, (uint64_t)LT_MM_TYPE_EVENTS << 62, 4096u, &k),
          LT_KE_INVAL);
    CHEQI(lt_kmmap(fd + 3, lt_dvdbas(dv()), LT_MM_DBELL_PAGE, &k), LT_KE_BADF);
    CHEQI(lt_kring(dv(), 1u, 1u), LT_KE_INVAL);
    CHEQI(lt_kring(dv(), LT_MM_DBELL_PAGE, 1u), LT_KE_INVAL);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 16, "only a doorbell page and the mmio page may be mapped", kfd16)

/* ---- A code object, a doorbell, and an answer ---- */

#define TK_N     16u
#define TK_LANE  8u
#define TK_HSA   (64u * 1024u)

static uint8_t  HSACO[TK_HSA];
static lt_img_t TKM;
static float    TA[TK_N], TB[TK_N], TC[TK_N];

static uint32_t rdb(const char *path, void *dst, uint32_t max)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) return 0u;
    n = fread(dst, 1u, max, f);
    (void)fclose(f);
    return (uint32_t)n;
}

static uint64_t rd(const uint8_t *p, uint32_t w)
{
    uint64_t v = 0u;
    for (uint32_t i = 0u; i < w; i++) v |= (uint64_t)p[i] << (8u * i);
    return v;
}

static uint32_t segs(const uint8_t *f, uint32_t n, uint8_t *dst, uint32_t max)
{
    uint64_t phoff = rd(f + 32, 8u), top = 0u;
    uint32_t phnum = (uint32_t)rd(f + 56, 2u), phsz = (uint32_t)rd(f + 54, 2u);

    for (uint32_t i = 0u; i < phnum; i++) {
        const uint8_t *ph = f + phoff + (uint64_t)i * phsz;
        uint64_t off = rd(ph + 8, 8u), va = rd(ph + 16, 8u);
        uint64_t fsz = rd(ph + 32, 8u), msz = rd(ph + 40, 8u);
        if (rd(ph, 4u) != 1u) continue;
        if (va + msz > max || off + fsz > n) return 0u;
        memcpy(dst + va, f + off, (size_t)fsz);
        if (va + msz > top) top = va + msz;
    }
    return (uint32_t)top;
}

#define TK_FMA "v_fma_f16 vdst=0x0 src0=v0 src1=v0 src2=v0 neg=0x0 "                "omod=0x0 clamp=0x0 opsel=0x0 abs=0x0"

static int spoilk(lt_gtgt_t t)
{
    lt_gkd_t kd;
    uint32_t w[LT_MAX_GWORD];
    uint32_t n = 0u, at2 = 0u, last = 0u;
    int      got = 0;

    if (lt_gkd(&kd, &TKM, "vector_add") != LT_OK) return 0;
    if (lt_gasm(w, &n, TK_FMA, t) != LT_OK) return 0;

    for (uint32_t c = 0u; c < kd.size / 4u && at2 < kd.size; c++) {
        uint32_t  b[LT_MAX_GDW + 1u];
        uint32_t  avail = (kd.size - at2) / 4u;
        uint32_t  take  = avail < LT_MAX_GDW + 1u ? avail : LT_MAX_GDW + 1u;
        lt_inst_t i;

        memcpy(b, HSACO + kd.code + at2, take * 4u);
        if (lt_gdec(&i, b, take, t) != LT_OK) break;
        if (i.len == n) { last = at2; got = 1; }
        at2 += i.len * 4u;
    }
    if (got == 0) return 0;
    memcpy(HSACO + kd.code + last, w, n * 4u);
    return 1;
}

static uint64_t loadko(int fd, uint32_t off, uint64_t *kd, int spoil)
{
    const lt_sym_t *s;
    uint64_t        h = 0u;
    uint32_t        n = rdb("tests/kernels/tri_vadd.hsaco", HSACO, sizeof HSACO), top;

    if (n == 0u) return 0u;
    if (lt_load(&TKM, HSACO, n) != LT_OK) return 0u;
    s = lt_symb(&TKM, "vector_add", ".kd");
    if (s == NULL) return 0u;
    if (spoil != 0 && spoilk(lt_gtgt(TKM.eflags)) == 0) return 0u;
    top = segs(HSACO, n, SLAB + off, TK_SLAB - off);
    if (top == 0u) return 0u;
    if (alloc(fd, at(off), top, LT_KC_ALLOC_MEM_FLAGS_GTT
                                | LT_KC_ALLOC_MEM_FLAGS_EXECUTABLE, &h) != 0)
        return 0u;
    if (mapto(fd, h) != 0) return 0u;
    *kd = at(off) + s->val;
    return h;
}

static void kfd17(void)
{
    uint32_t qid = 0u;
    uint64_t db = 0u, kd = 0u, sig, karg;
    uint64_t *ka;
    uint8_t  *ring;
    int       fd;

    TH_NEEDHOST();
    fd = bringup();
    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(mkq(fd, 0u, &qid, &db), 0);
    if (loadko(fd, 32768u, &kd, 0) == 0u) SKIP("no tests/kernels/tri_vadd.hsaco");
    CHEQI(lt_dvnkr(dv()), 0);
    CHECK(lt_dvkat(dv(), kd) == NULL);

    karg = at(TK_RING + 1024u);
    ka   = (uint64_t *)(uintptr_t)karg;
    for (uint32_t k = 0u; k < TK_N; k++) {
        TA[k] = (float)k;
        TB[k] = (float)(2u * k);
        TC[k] = -1.0f;
    }
    ka[0] = (uint64_t)(uintptr_t)TA;
    ka[1] = (uint64_t)(uintptr_t)TB;
    ka[2] = (uint64_t)(uintptr_t)TC;
    ka[3] = TK_N;
    ka[4] = TK_LANE;

    sig = at(TK_RING + 2048u);
    lt_dvp64((uint8_t *)(uintptr_t)sig, LT_SG_SIGNAL_VALUE, 1u);

    ring = SLAB;
    lt_dvp64(ring, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_DISPATCH);
    lt_dvp64(ring, LT_AQ_DISPATCH_SETUP, 1u);
    lt_dvp64(ring, LT_AQ_DISPATCH_WORKGROUP_SIZE_X, TK_LANE);
    lt_dvp64(ring, LT_AQ_DISPATCH_WORKGROUP_SIZE_Y, 1u);
    lt_dvp64(ring, LT_AQ_DISPATCH_WORKGROUP_SIZE_Z, 1u);
    lt_dvp64(ring, LT_AQ_DISPATCH_GRID_SIZE_X, TK_N);
    lt_dvp64(ring, LT_AQ_DISPATCH_GRID_SIZE_Y, 1u);
    lt_dvp64(ring, LT_AQ_DISPATCH_GRID_SIZE_Z, 1u);
    lt_dvp64(ring, LT_AQ_DISPATCH_KERNEL_OBJECT, kd);
    lt_dvp64(ring, LT_AQ_DISPATCH_KERNARG_ADDRESS, karg);
    lt_dvp64(ring, LT_AQ_DISPATCH_COMPLETION_SIGNAL, sig);

    lt_wclr();
    CHEQI(lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 1u), 0);
    CHEQI(lt_dvq(dv(), qid)->dead, 0);
    CHEQI((int64_t)lt_dvg64((const uint8_t *)(uintptr_t)sig,
                            LT_SG_SIGNAL_VALUE), 0);
    CHEQI(lt_dvg64((const uint8_t *)(uintptr_t)at(TK_RING), 0x00080000u), 1);
    for (uint32_t k = 0u; k < TK_N; k++) CHECK(TC[k] == TA[k] + TB[k]);
    CHEQI(lt_dvnkr(dv()), 1);
    CHECK(lt_dvkat(dv(), kd) != NULL);
    CHEQI(lt_dvkat(dv(), kd)->size, 176);
    CHEQI(lt_dvkat(dv(), kd)->entry - kd, 0x1040);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 17, "a descriptor is fetched at dispatch, the doorbell rings, and the answer is right",
       kfd17)

static lt_abd_t AB;
static char     ABUF[TH_BUFSZ];

static void wrdmp(FILE *f, const void *v)
{
    (void)v;
    (void)lt_abdmp(&AB, f);
}

static void kfd18(void)
{
    uint32_t qid = 0u;
    uint64_t db = 0u;
    int      fd = bringup();

    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(mkq(fd, 0u, &qid, &db), 0);
    lt_dvp64(SLAB, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_DISPATCH);
    lt_dvp64(SLAB, LT_AQ_DISPATCH_KERNEL_OBJECT, 0xC0FFEEull);
    lt_dvp64(SLAB, LT_AQ_DISPATCH_GRID_SIZE_X, 8u);
    lt_dvp64(SLAB, LT_AQ_DISPATCH_WORKGROUP_SIZE_X, 8u);

    lt_wclr();
    CHEQI(lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 1u), LT_KE_INVAL);
    CHEQI(lt_dvabd(dv(), qid, &AB), 1);
    CHEQX(AB.code, LT_AB_DEVICE);
    CHEQI(AB.reason, LT_W_KNOKD);
    CHECK(AB.nmap > 0u);
    CHECK(th_cap(wrdmp, NULL, ABUF, (int)sizeof ABUF) > 0);
    CHSUB(ABUF, "A108");
    CHSUB(ABUF, "MEMORY MAP");
    CHSUB(ABUF, "DISPATCH");
    CHSUB(ABUF, "END OF DUMP");
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 18, "a dead queue writes a dump somebody else can read", kfd18)

/* ---- What the render node and the tree say ---- */

static void kfd19(void)
{
    uint8_t  a[LT_KS_GET_PROCESS_APERTURES];
    uint8_t  e[LT_AP_Z_APERT];
    int      fd = bringup();

    CHECK(fd > 0);
    memset(a, 0, sizeof a);
    CHEQI(lt_kioc(fd, rq(LT_KI_GET_PROCESS_APERTURES_NEW), a), 0);
    CHEQI(lt_dvg32(a, LT_KF_GET_PROCESS_APERTURES_NEW_NUM_OF_NODES), 1);
    memset(e, 0, sizeof e);
    lt_dvp64(a, LT_KF_GET_PROCESS_APERTURES_NEW_KFD_PROCESS_DEVICE_APERTURES_PTR,
             (uint64_t)(uintptr_t)e);
    lt_dvp64(a, LT_KF_GET_PROCESS_APERTURES_NEW_NUM_OF_NODES, 4u);
    CHEQI(lt_kioc(fd, rq(LT_KI_GET_PROCESS_APERTURES_NEW), a), 0);
    CHEQI(lt_dvg32(a, LT_KF_GET_PROCESS_APERTURES_NEW_NUM_OF_NODES), 1);
    CHECK(lt_dvg64(e, LT_AP_APERT_LDS_BASE) == LT_KN_LDS_BASE);
    CHECK(lt_dvg64(e, LT_AP_APERT_SCRATCH_LIMIT) == LT_KN_SCRATCH_LIMIT);
    CHECK(lt_dvg64(e, LT_AP_APERT_GPUVM_BASE) == 4096u);
    CHECK(lt_dvg64(e, LT_AP_APERT_GPUVM_LIMIT) == (1ull << 47) - 1u);
    CHEQI(lt_dvg32(e, LT_AP_APERT_GPU_ID), lt_dvnod(dv())->gpu);

    memset(a, 0, sizeof a);
    CHEQI(lt_kioc(fd, rq(LT_KI_GET_PROCESS_APERTURES), a), 0);
    CHEQI(lt_dvg32(a, LT_KF_GET_PROCESS_APERTURES_NUM_OF_NODES), 1);
    CHECK(lt_dvg64(a, LT_AP_APERT_LDS_BASE) == LT_KN_LDS_BASE);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 19, "the apertures are the formulae kfd_flat_memory.c places them by",
       kfd19)

static char TOP[LT_MAX_KBUF];

static void kfd20(void)
{
    int n;

    lt_wclr();
    th_dset("gfx1100:host");
    (void)lt_kdini();
    CHEQI(lt_ktnum(), 12);
    CHEQI(lt_dvhst(6u, 0u, 1ull << 34, 4700u), LT_OK);
    n = lt_ktrd("nodes/1/properties", TOP, sizeof TOP);
    CHECK(n > 0);
    CHSUB(TOP, "gfx_target_version 110000\n");
    CHSUB(TOP, "simd_per_cu 4\n");
    CHSUB(TOP, "drm_render_minor 128\n");
    CHSUB(TOP, "num_cp_queues 8\n");
    CHSUB(TOP, "max_engine_clk_ccompute 4700\n");
    CHECK(strstr(TOP, "simd_count") == NULL);
    CHECK(strstr(TOP, "wave_front_size") == NULL);
    CHECK(lt_wn() > 0u);
    CHEQI(lt_wat(0u)->code, LT_W_KNOTOPO);
    CHSUB(lt_wat(0u)->what, "gc_info");

    CHECK(lt_ktrd("nodes/1/gpu_id", TOP, sizeof TOP) > 0);
    CHSTR(TOP, "7710\n");
    CHECK(lt_ktrd("nodes/0/properties", TOP, sizeof TOP) > 0);
    CHSUB(TOP, "cpu_cores_count 6\n");
    CHSUB(TOP, "simd_count 0\n");
    CHECK(lt_ktrd("nodes/0/mem_banks/0/properties", TOP, sizeof TOP) > 0);
    CHSUB(TOP, "heap_type 0\n");
    CHSUB(TOP, "size_in_bytes 17179869184\n");
    CHECK(lt_ktrd("nodes/1/io_links/0/properties", TOP, sizeof TOP) > 0);
    CHSUB(TOP, "type 2\n");
    CHSUB(TOP, "node_from 1\n");
    CHSUB(TOP, "node_to 0\n");
    CHSUB(TOP, "weight 20\n");
    CHECK(strstr(TOP, "min_bandwidth") == NULL);
    CHECK(lt_ktrd("nodes/1/mem_banks/0/properties", TOP, sizeof TOP) > 0);
    CHSUB(TOP, "heap_type 1\n");
    CHEQI(lt_ktrd("nodes/2/properties", TOP, sizeof TOP), LT_KE_NOENT);
    PASS();
}
TH_REG("kfd", 20, "the tree carries what the kernel computes and leaves out what it reads off the card",
       kfd20)

static void kfd21(void)
{
    th_dset("gfx1100:host");
    (void)lt_kdini();
    CHEQI(lt_dvpset(dv(), "simd_count", 384u), LT_OK);
    CHEQI(lt_dvpset(dv(), "gfx_target_version", 1u), LT_EBAD);
    CHEQI(lt_dvpset(dv(), "nothing_of_the_sort", 1u), LT_EBAD);
    CHEQI(lt_dvpset(dv(), "mem.width", 384u), LT_OK);
    CHECK(lt_ktrd("nodes/1/properties", TOP, sizeof TOP) > 0);
    CHSUB(TOP, "simd_count 384\n");
    CHECK(lt_ktrd("nodes/1/mem_banks/0/properties", TOP, sizeof TOP) > 0);
    CHSUB(TOP, "width 384\n");
    th_dset("gfx1100:host");
    (void)lt_kdini();
    CHECK(lt_ktrd("nodes/1/properties", TOP, sizeof TOP) > 0);
    CHECK(strstr(TOP, "simd_count") == NULL);
    PASS();
}
TH_REG("kfd", 21, "an operator may state a refused property, and a reset forgets it",
       kfd21)

static void kfd22(void)
{
    uint8_t  a[LT_DR_Z_VERSION];
    uint8_t  d[LT_DR_Z_DEVICE];
    char     nm[16];
    uint32_t v = 0u;
    int      fd;

    th_dset("gfx1100:host");
    (void)lt_kdini();
    CHEQI(lt_ropen("/dev/dri/renderD129"), LT_KE_NOENT);
    fd = lt_ropen("/dev/dri/renderD128");
    CHECK(fd > 0);
    CHEQI(lt_rioc(fd + 5, LT_DR_IOCTL_VERSION, a), LT_KE_BADF);

    memset(a, 0, sizeof a);
    CHEQI(lt_rioc(fd, LT_DR_IOCTL_VERSION, a), 0);
    CHEQI(lt_dvg32(a, LT_DR_VERSION_VERSION_MAJOR), 3);
    CHEQI(lt_dvg32(a, LT_DR_VERSION_VERSION_MINOR), 54);
    CHEQI(lt_dvg64(a, LT_DR_VERSION_NAME_LEN), 6);
    memset(nm, 0, sizeof nm);
    lt_dvp64(a, LT_DR_VERSION_NAME, (uint64_t)(uintptr_t)nm);
    CHEQI(lt_rioc(fd, LT_DR_IOCTL_VERSION, a), 0);
    CHSTR(nm, "amdgpu");

    memset(a, 0, sizeof a);
    CHEQI(lt_rioc(fd, LT_DR_IOCTL_GET_CLIENT, a), 0);
    CHEQI(lt_dvg32(a, LT_DR_CLIENT_AUTH), 1);

    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_DR_INFO_QUERY, LT_DR_INFO_ACCEL_WORKING);
    lt_dvp64(a, LT_DR_INFO_RETURN_POINTER, (uint64_t)(uintptr_t)&v);
    lt_dvp64(a, LT_DR_INFO_RETURN_SIZE, 4u);
    CHEQI(lt_rioc(fd, LT_DR_IOCTL_AMDGPU_INFO, a), 0);
    CHEQI(v, 1);

    memset(d, 0, sizeof d);
    lt_dvp64(a, LT_DR_INFO_QUERY, LT_DR_INFO_DEV_INFO);
    lt_dvp64(a, LT_DR_INFO_RETURN_POINTER, (uint64_t)(uintptr_t)d);
    lt_dvp64(a, LT_DR_INFO_RETURN_SIZE, sizeof d);
    CHEQI(lt_rioc(fd, LT_DR_IOCTL_AMDGPU_INFO, a), 0);
    CHEQI(lt_dvg32(d, LT_DR_DEVICE_FAMILY), 145);
    CHECK(lt_dvg64(d, LT_DR_DEVICE_VIRTUAL_ADDRESS_MAX) == (1ull << 47));
    CHECK(lt_dvg64(d, LT_DR_DEVICE_HIGH_VA_OFFSET) == 0xffff800000000000ull);
    CHEQI(lt_dvg32(d, LT_DR_DEVICE_GPU_COUNTER_FREQ), 1000000);

    lt_dvp64(a, LT_DR_INFO_QUERY, LT_DR_INFO_READ_MMR_REG);
    lt_dvp64(a, LT_DR_INFO_RETURN_POINTER, (uint64_t)(uintptr_t)&v);
    lt_dvp64(a, LT_DR_INFO_RETURN_SIZE, 4u);
    lt_dvp64(a, LT_DR_INFO_MMR_DWORD_OFFSET, LT_DR_MMR_GB_ADDR_CONFIG);
    lt_dvp64(a, LT_DR_INFO_MMR_COUNT, 1u);
    CHEQI(lt_rioc(fd, LT_DR_IOCTL_AMDGPU_INFO, a), 0);
    CHEQX(v, 0x545u);
    lt_dvp64(a, LT_DR_INFO_MMR_DWORD_OFFSET, 0x263du);
    CHEQI(lt_rioc(fd, LT_DR_IOCTL_AMDGPU_INFO, a), LT_KE_INVAL);
    lt_dvp64(a, LT_DR_INFO_QUERY, LT_DR_INFO_VRAM_GTT);
    CHEQI(lt_rioc(fd, LT_DR_IOCTL_AMDGPU_INFO, a), LT_KE_INVAL);

    CHEQI(lt_rioc(fd, (3u << 30) | (16u << 16) | (LT_DR_IOCTL_BASE << 8)
                      | (LT_DR_COMMAND_BASE + LT_DR_AMDGPU_GEM_CREATE), a), LT_KE_NOSYS);
    CHSTR(lt_rname(LT_DR_COMMAND_BASE + LT_DR_AMDGPU_GEM_CREATE), "gem_create");
    CHEQI(lt_rclos(fd), 0);
    PASS();
}
TH_REG("kfd", 22, "the render node answers version, client and info, and refuses the GEM ioctls",
       kfd22)

static void kfd23(void)
{
    uint64_t h = 0u, hu = 0u, hd = 0u, poff = 0u;
    uint8_t  a[LT_KS_ALLOC_MEMORY_OF_GPU];
    int      fd = bringup(), rfd;

    CHECK(fd > 0);
    rfd = lt_ropen("/dev/dri/renderD128");
    CHECK(rfd > 0);
    CHEQI(alloc(fd, at(0), 8192u, LT_KC_ALLOC_MEM_FLAGS_VRAM, &h), 0);
    CHECK(lt_dvbo(dv(), h)->moff == lt_dvmbas(dv()));
    CHEQI(lt_rmmap(rfd, lt_dvbo(dv(), h)->moff, 8192u, &poff), 0);
    CHEQI(poff, 0);
    CHEQI(lt_rmmap(rfd, lt_dvbo(dv(), h)->moff, 12288u, &poff), LT_KE_INVAL);
    CHEQI(lt_rmmap(fd, lt_dvbo(dv(), h)->moff, 4096u, &poff), LT_KE_BADF);

    CHEQI(alloc(fd, at(16384), 4096u, LT_KC_ALLOC_MEM_FLAGS_USERPTR, &hu), 0);
    CHEQI(lt_rmmap(rfd, lt_dvbo(dv(), hu)->moff, 4096u, &poff), LT_KE_INVAL);

    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_ALLOC_MEMORY_OF_GPU_VA_ADDR, at(32768));
    lt_dvp64(a, LT_KF_ALLOC_MEMORY_OF_GPU_SIZE, 4096u);
    lt_dvp64(a, LT_KF_ALLOC_MEMORY_OF_GPU_FLAGS, LT_KC_ALLOC_MEM_FLAGS_DOORBELL);
    lt_dvp64(a, LT_KF_ALLOC_MEMORY_OF_GPU_GPU_ID, lt_dvnod(dv())->gpu);
    CHEQI(lt_kioc(fd, rq(LT_KI_ALLOC_MEMORY_OF_GPU), a), LT_KE_INVAL);
    CHEQI(alloc(fd, at(32768), LT_MM_DBELL_PAGE, LT_KC_ALLOC_MEM_FLAGS_DOORBELL, &hd), 0);
    CHECK(lt_dvbo(dv(), hd)->moff == lt_dvdbas(dv()));
    CHEQI(lt_rmmap(rfd, lt_dvdbas(dv()), 8192u, &poff), LT_KE_INVAL);
    (void)lt_rclos(rfd);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 23, "a render mmap reaches the buffer the KFD handed out, and only that",
       kfd23)

static void kfd24(void)
{
    uint32_t qid = 0u, id;
    uint64_t db = 0u;
    uint8_t  a[LT_KS_CREATE_EVENT];
    uint8_t  w[LT_KS_WAIT_EVENTS];
    uint8_t  ed[LT_AP_Z_EVDATA];
    int      fd = bringup();

    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(mkq(fd, 0u, &qid, &db), 0);
    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_CREATE_EVENT_EVENT_TYPE, LT_KC_EVENT_HW_EXCEPTION);
    CHEQI(lt_kioc(fd, rq(LT_KI_CREATE_EVENT), a), 0);
    id = lt_dvg32(a, LT_KF_CREATE_EVENT_EVENT_ID);
    CHEQI(lt_dvg64(a, LT_KF_CREATE_EVENT_EVENT_PAGE_OFFSET), 0);

    memset(ed, 0, sizeof ed);
    lt_dvp64(ed, LT_AP_EVDATA_EVENT_ID, id);
    memset(w, 0, sizeof w);
    lt_dvp64(w, LT_KF_WAIT_EVENTS_EVENTS_PTR, (uint64_t)(uintptr_t)ed);
    lt_dvp64(w, LT_KF_WAIT_EVENTS_NUM_EVENTS, 1u);
    CHEQI(lt_kioc(fd, rq(LT_KI_WAIT_EVENTS), w), 0);
    CHEQI(lt_dvg32(w, LT_KF_WAIT_EVENTS_WAIT_RESULT), 1);

    lt_dvp64(SLAB, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_AGENT);
    lt_wclr();
    CHEQI(lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 1u), LT_KE_INVAL);
    CHEQI(lt_kioc(fd, rq(LT_KI_WAIT_EVENTS), w), 0);
    CHEQI(lt_dvg32(w, LT_KF_WAIT_EVENTS_WAIT_RESULT), 0);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 24, "a dead queue raises every hardware exception event, as the KFD would",
       kfd24)

static void kfd25(void)
{
    uint32_t qid = 0u, id;
    uint64_t db = 0u, sig, mbox;
    uint8_t  a[LT_KS_CREATE_EVENT];
    int      fd = bringup();

    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(mkq(fd, 0u, &qid, &db), 0);
    memset(a, 0, sizeof a);
    lt_dvp64(a, LT_KF_CREATE_EVENT_EVENT_TYPE, LT_KC_EVENT_SIGNAL);
    CHEQI(lt_kioc(fd, rq(LT_KI_CREATE_EVENT), a), 0);
    id = lt_dvg32(a, LT_KF_CREATE_EVENT_EVENT_ID);
    CHECK(lt_dvg64(a, LT_KF_CREATE_EVENT_EVENT_PAGE_OFFSET) == ((uint64_t)LT_MM_TYPE_EVENTS << 62));
    CHEQI(lt_dvg32(a, LT_KF_CREATE_EVENT_EVENT_SLOT_INDEX), id);

    sig  = at(TK_RING + 2048u);
    mbox = at(TK_RING + 3072u);
    lt_dvp64((uint8_t *)(uintptr_t)sig, LT_SG_SIGNAL_VALUE, 1u);
    lt_dvp64((uint8_t *)(uintptr_t)sig, LT_SG_SIGNAL_EVENT_MAILBOX_PTR, mbox);
    lt_dvp64((uint8_t *)(uintptr_t)sig, LT_SG_SIGNAL_EVENT_ID, id);
    lt_dvp64(SLAB, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_BARRIER_AND);
    lt_dvp64(SLAB, LT_AQ_DISPATCH_COMPLETION_SIGNAL, sig);
    CHEQI(lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 1u), 0);
    CHEQI(lt_dvg64((const uint8_t *)(uintptr_t)mbox, 0x00080000u), id);
    CHECK(lt_dvev(dv(), id) != NULL);
    CHEQI(lt_dvev(dv(), id)->set, 1);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 25, "a completed signal writes its event into the mailbox and sets it",
       kfd25)

/* ---- A vendor packet carrying PM4 ---- */

static uint32_t bput(uint32_t v, uint32_t b, uint32_t x)
{
    return v | (x << (b & 0xFFFFu));
}

static uint32_t pm4h(uint32_t op, uint32_t ndw)
{
    return bput(bput(bput(0u, LT_P4_B_HDR_TYPE, LT_AV_PM4_TYPE3),
                     LT_P4_B_HDR_COUNT, ndw - 2u), LT_P4_B_HDR_OPCODE, op);
}

static void venpk(uint32_t fmt, uint32_t op)
{
    uint8_t *ib = SLAB + TK_RING + 64u;
    uint64_t va = at(TK_RING + 64u);

    lt_dvp64(ib, LT_AV_ACQMEM_HEADER, pm4h(op, LT_AV_DW_GCR));
    lt_dvp64(ib, LT_AV_ACQMEM_COHER_SIZE, LT_AV_SIZE_ALL);
    lt_dvp64(ib, LT_AV_ACQMEM_COHER_SIZE_HI, LT_AV_SIZE_HI_ALL);
    lt_dvp64(ib, LT_AV_ACQMEM_GCR_CNTL, bput(0u, LT_AV_B_GLK_INV, 1u));

    lt_dvp64(SLAB, LT_AV_PM4IB_HEADER, LT_AQ_PT_VENDOR);
    lt_dvp64(SLAB, LT_AV_PM4IB_VENHDR, fmt);
    lt_dvp64(SLAB, LT_AV_PM4IB_IBHDR, pm4h(LT_P4_OP_INDIRECT_BUFFER, 4u));
    lt_dvp64(SLAB, LT_AV_PM4IB_IBLO, (uint32_t)va);
    lt_dvp64(SLAB, LT_AV_PM4IB_IBHI, (uint32_t)(va >> 32));
    lt_dvp64(SLAB, LT_AV_PM4IB_IBCTL, bput(LT_AV_DW_GCR, LT_AV_B_IB_VALID, 1u));
}

static int venrun(uint32_t fmt, uint32_t op, uint32_t *qid)
{
    uint64_t db = 0u;
    int      fd = bringup();

    if (fd <= 0) return -1;
    memset(SLAB, 0, sizeof SLAB);
    if (mkq(fd, 0u, qid, &db) != 0) return -1;
    venpk(fmt, op);
    lt_wclr();
    return lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 1u);
}

static void kfd26(void)
{
    uint32_t qid = 0u;

    CHEQI(venrun(LT_AV_FMT_PM4IB, LT_P4_OP_ACQUIRE_MEM, &qid), 0);
    CHECK(lt_dvq(dv(), qid) != NULL);
    CHEQI(lt_dvq(dv(), qid)->dead, 0);
    CHEQI(lt_dvq(dv(), qid)->npkt, 1);
    PASS();
}
TH_REG("kfd", 26, "a vendor packet whose PM4 drops the code caches is consumed",
       kfd26)

static void kfd27(void)
{
    uint32_t qid = 0u;

    CHEQI(venrun(LT_AV_FMT_PM4IB + 1u, LT_P4_OP_ACQUIRE_MEM, &qid),
          LT_KE_INVAL);
    CHECK(lt_dvq(dv(), qid) != NULL);
    CHEQI(lt_dvq(dv(), qid)->dead, 1);
    CHEQI(lt_dvq(dv(), qid)->why, LT_W_KVENFMT);
    PASS();
}
TH_REG("kfd", 27, "a vendor packet in a format the processor does not run kills its queue",
       kfd27)

static void kfd28(void)
{
    uint32_t qid = 0u;

    CHEQI(venrun(LT_AV_FMT_PM4IB, LT_P4_OP_INDIRECT_BUFFER, &qid),
          LT_KE_INVAL);
    CHECK(lt_dvq(dv(), qid) != NULL);
    CHEQI(lt_dvq(dv(), qid)->dead, 1);
    CHEQI(lt_dvq(dv(), qid)->why, LT_W_KPM4OP);
    PASS();
}
TH_REG("kfd", 28, "a PM4 opcode an AQL queue does not run refuses by name",
       kfd28)

/* ---- What a presented target carries ---- */

static void kfd29(void)
{
    static lt_dprp_t p[LT_MAX_DPRP];

    for (uint32_t i = 0u; i < lt_dpvn; i++) {
        const lt_dpv_t *v = &lt_dpv[i];
        uint32_t        n = lt_dvtpf(p, LT_MAX_DPRP, v->vend, v->tgt);
        uint32_t        hit = 0u;

        CHECK(n > 0u);
        for (uint32_t k = 0u; k < n; k++)
            if (p[k].kind == v->kind && strcmp(p[k].name, v->name) == 0
                && p[k].known && p[k].src == v->src && p[k].val == v->val)
                hit = 1u;
        CHEQI(hit, 1);
    }
    PASS();
}
TH_REG("kfd", 29, "every value the description carries lands on a property its vendor names",
       kfd29)

static const lt_dprp_t *prop(const lt_dvst_t *d, const char *name,
                             uint32_t kind)
{
    for (uint32_t i = 0u; i < lt_dvnprp(d); i++) {
        const lt_dprp_t *r = lt_dvprp(d, i);

        if (r != NULL && r->kind == kind && strcmp(r->name, name) == 0)
            return r;
    }
    return NULL;
}

static void kfd30(void)
{
    const lt_dprp_t *r;

    lt_wclr();
    CHEQI(lt_dvup("gfx942:host"), LT_OK);
    CHSTR(lt_dvnod(dv())->isa, "amdgcn-amd-amdhsa--gfx942");
    r = prop(dv(), "gfx_target_version", LT_DP_NODE);
    CHECK(r != NULL && r->known);
    CHEQI(r->val, 90402);
    CHSTR(r->src, "linux k_kfd_device.c:348");
    r = prop(dv(), "wave_front_size", LT_DP_NODE);
    CHECK(r != NULL && r->known);
    CHEQI(r->val, 64);
    CHSTR(r->src, "probe mi300x-gfx942 topology.txt:6357");
    CHEQI(lt_dvpset(dv(), "wave_front_size", 1u), LT_EBAD);
    r = prop(dv(), "unique_id", LT_DP_NODE);
    CHECK(r != NULL && !r->known);
    CHEQI(lt_dvpset(dv(), "unique_id", 1u), LT_OK);
    CHECK(r->known);
    CHSTR(r->src, "operator");
    CHEQI(lt_dvup("gfx1100:host"), LT_OK);
    r = prop(dv(), "gfx_target_version", LT_DP_NODE);
    CHECK(r != NULL && r->known);
    CHEQI(r->val, LT_KN_GFX_TARGET_VERSION);
    r = prop(dv(), "wave_front_size", LT_DP_NODE);
    CHECK(r != NULL && !r->known);
    lt_dvrst();
    PASS();
}
TH_REG("kfd", 30, "each target carries its own values, and a stated one says operator",
       kfd30)

static void kfd31(void)
{
    lt_wclr();
    CHEQI(lt_dvup(NULL), LT_EBAD);
    CHEQI(lt_wat(lt_wn() - 1u)->code, LT_W_KNOSET);
    CHEQI(lt_dvup(""), LT_EBAD);
    CHEQI(lt_dvup("worm"), LT_EBAD);
    CHEQI(lt_wat(lt_wn() - 1u)->code, LT_W_HNOTGT);
    CHEQI(lt_dvup("gfx942:elsewhere"), LT_EHOLE);
    CHEQI(lt_dvup("gfx942:host,gfx1100:host"), LT_OK);
    CHEQI(lt_dvn(), 2);
    CHEQI(lt_dvnod(lt_dvix(0u))->tgt, LT_G_GFX942);
    CHEQI(lt_dvnod(lt_dvix(1u))->tgt, LT_G_GFX1100);
    lt_dvrst();
    PASS();
}
TH_REG("kfd", 31, "the device set is stated at run time and a target it does not name refuses",
       kfd31)

/* ---- An operation the host cannot emit ---- */

static int seen(uint16_t ev)
{
    for (uint32_t i = 0u; i < lt_on(); i++) {
        const lt_orec_t *r = lt_oat(i);

        if (r != NULL && r->ev == ev) return 1;
    }
    return 0;
}

static void setka(uint64_t karg)
{
    uint64_t *ka = (uint64_t *)(uintptr_t)karg;

    for (uint32_t k = 0u; k < TK_N; k++) {
        TA[k] = (float)k;
        TB[k] = (float)(2u * k);
        TC[k] = -1.0f;
    }
    ka[0] = (uint64_t)(uintptr_t)TA;
    ka[1] = (uint64_t)(uintptr_t)TB;
    ka[2] = (uint64_t)(uintptr_t)TC;
    ka[3] = TK_N;
    ka[4] = TK_LANE;
}

static void mkpkt(uint8_t *p, uint64_t kd, uint64_t karg, uint64_t sig)
{
    memset(p, 0, LT_AQ_Z_DISPATCH);
    lt_dvp64(p, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_DISPATCH);
    lt_dvp64(p, LT_AQ_DISPATCH_SETUP, 1u);
    lt_dvp64(p, LT_AQ_DISPATCH_WORKGROUP_SIZE_X, TK_LANE);
    lt_dvp64(p, LT_AQ_DISPATCH_WORKGROUP_SIZE_Y, 1u);
    lt_dvp64(p, LT_AQ_DISPATCH_WORKGROUP_SIZE_Z, 1u);
    lt_dvp64(p, LT_AQ_DISPATCH_GRID_SIZE_X, TK_N);
    lt_dvp64(p, LT_AQ_DISPATCH_GRID_SIZE_Y, 1u);
    lt_dvp64(p, LT_AQ_DISPATCH_GRID_SIZE_Z, 1u);
    lt_dvp64(p, LT_AQ_DISPATCH_KERNEL_OBJECT, kd);
    lt_dvp64(p, LT_AQ_DISPATCH_KERNARG_ADDRESS, karg);
    lt_dvp64(p, LT_AQ_DISPATCH_COMPLETION_SIGNAL, sig);
}

static void kfd32(void)
{
    uint32_t qa = 0u, qb = 0u;
    uint64_t da = 0u, dbb = 0u, bad = 0u, good = 0u;
    uint64_t ka1, sg1, ka2, sg2;
    int      fd;

    TH_NEEDHOST();
    fd = bringup();
    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    CHEQI(mkq(fd, 0u, &qa, &da), 0);
    if (loadko(fd, 32768u, &bad, 1) == 0u)
        SKIP("no tests/kernels/tri_vadd.hsaco, or no site to spoil in it");

    ka1 = at(TK_RING + 1024u);
    sg1 = at(TK_RING + 2048u);
    setka(ka1);
    lt_dvp64((uint8_t *)(uintptr_t)sg1, LT_SG_SIGNAL_VALUE, 1u);
    mkpkt(SLAB, bad, ka1, sg1);

    lt_oclr();
    lt_oarm(LT_OC_RUN | LT_OC_WHY);
    lt_wclr();
    CHEQI(lt_kring(dv(), da & (LT_MM_DBELL_PAGE - 1u), 1u), LT_KE_INVAL);

    CHEQI(lt_dvq(dv(), qa)->dead, 1);
    CHEQI(lt_dvq(dv(), qa)->why, LT_W_DBLRND);
    CHECK(seen(LT_O_REFUSE));
    CHECK(!seen(LT_O_LAUNCH));
    CHECK(lt_dvkat(dv(), bad) == NULL);
    CHEQI((int64_t)lt_dvg64((const uint8_t *)(uintptr_t)sg1,
                            LT_SG_SIGNAL_VALUE), 1);

    CHECK(lt_dvon(dv()));
    CHEQI(mkq(fd, 8192u, &qb, &dbb), 0);
    if (loadko(fd, 65536u, &good, 0) == 0u) SKIP("no tests/kernels/tri_vadd.hsaco");
    ka2 = at(8192u + TK_RING + 1024u);
    sg2 = at(8192u + TK_RING + 2048u);
    setka(ka2);
    lt_dvp64((uint8_t *)(uintptr_t)sg2, LT_SG_SIGNAL_VALUE, 1u);
    mkpkt(SLAB + 8192u, good, ka2, sg2);

    lt_oclr();
    lt_wclr();
    CHEQI(lt_kring(dv(), dbb & (LT_MM_DBELL_PAGE - 1u), 1u), 0);
    CHEQI(lt_dvq(dv(), qb)->dead, 0);
    CHECK(seen(LT_O_LAUNCH));
    CHECK(seen(LT_O_RETIRE));
    for (uint32_t k = 0u; k < TK_N; k++) CHECK(TC[k] == TA[k] + TB[k]);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 32, "an operation the host cannot emit refuses before the launch",
       kfd32)

static uint8_t HOST[8192] __attribute__((aligned(4096)));

static void kfd33(void)
{
    uint64_t p = (uint64_t)(uintptr_t)HOST, db = 0u;
    uint32_t qid = 0u, id, one = rq(LT_KI_SVM) + (8u << 16);
    uint8_t  a[LT_KS_SVM + 8u], e[LT_KS_CREATE_EVENT];
    int      fd = bringup();

    CHECK(fd > 0);
    memset(SLAB, 0, sizeof SLAB);
    memset(HOST, 0, sizeof HOST);
    memset(a, 0, sizeof a);
    CHECK(lt_dvptr(dv(), 0u, p, 8u) == NULL);
    lt_dvp64(a, LT_KF_SVM_START_ADDR, p);
    lt_dvp64(a, LT_KF_SVM_SIZE, sizeof HOST);
    lt_dvp64(a, LT_KF_SVM_NATTR, 1u);
    lt_dvp64(a, 0x00040018u, 9u);
    CHEQI(lt_kioc(fd, one, a), LT_KE_INVAL);
    lt_dvp64(a, LT_KF_SVM_START_ADDR, p + 8u);
    lt_dvp64(a, 0x00040018u, 5u);
    CHEQI(lt_kioc(fd, one, a), LT_KE_INVAL);
    lt_dvp64(a, LT_KF_SVM_START_ADDR, p);
    lt_dvp64(a, LT_KF_SVM_OP, 1u);
    CHEQI(lt_kioc(fd, one, a), LT_KE_NOSYS);
    CHECK(lt_dvptr(dv(), 0u, p, 8u) == NULL);
    lt_dvp64(a, LT_KF_SVM_OP, 0u);
    CHEQI(lt_kioc(fd, one, a), 0);
    CHECK(lt_dvptr(dv(), 0u, p, sizeof HOST) == HOST);
    CHECK(lt_dvptr(dv(), 0u, p, sizeof HOST + 1u) == NULL);

    /* A queue that dies writes why where the save area says to. */
    CHEQI(mkq(fd, 0u, &qid, &db), 0);
    memset(e, 0, sizeof e);
    lt_dvp64(e, LT_KF_CREATE_EVENT_EVENT_TYPE, LT_KC_EVENT_SIGNAL);
    CHEQI(lt_kioc(fd, rq(LT_KI_CREATE_EVENT), e), 0);
    id = lt_dvg32(e, LT_KF_CREATE_EVENT_EVENT_ID);
    lt_dvp64(HOST, 0x00080018u, p + 4096u);
    lt_dvp64(HOST, 0x00040020u, id);
    CHEQI(lt_dvqcs(dv(), qid, p), LT_OK);
    lt_dvp64(SLAB, LT_AQ_DISPATCH_HEADER, LT_AQ_PT_AGENT);
    lt_wclr();
    CHEQI(lt_kring(dv(), db & (LT_MM_DBELL_PAGE - 1u), 1u), LT_KE_INVAL);
    CHEQ(lt_dvg64(HOST + 4096u, 0x00080000u), 8u);
    CHEQI(lt_dvev(dv(), id)->set, 1);
    (void)lt_kclos(fd);
    PASS();
}
TH_REG("kfd", 33, "a dead queue answers in the process's own memory, once that is shared",
       kfd33)
