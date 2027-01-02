/*
 * lt_hsa.c — the HSA runtime entry points.
 *
 * One kernel agent per configured device. A queue, a region and a code
 * object belong to the agent they were made on, and a store to a queue's
 * doorbell runs that agent's command processor and nobody else's.
 *
 * A signal handle is the address of an amd_signal_t in the system arena,
 * which every device maps, so a packet reaches the device with its
 * completion signal intact and the device writes it. What is left here is
 * the decision the device does not model, whether a packet is well formed
 * and whether a barrier is ready yet.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_hsa.h"
#include "lt_cfg.h"
#include "lt_ent.h"
#include "lt_gcn.h"
#include "lt_dvc.h"
#include "lt_why.h"
#include "aql_ids.h"
#include "sig_ids.h"
#include "kfd_ids.h"
#include "gcn_tgt.h"
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>
#include <assert.h>

/* ---- State ---- */

typedef struct {
    hsa_queue_t q;
    uint64_t    wr;
    uint64_t    rd;
    uint64_t    rptr;
    uint64_t    wptr;
    uint64_t    bo;
    lt_hqcb_t   cb;
    void       *data;
    lt_dvst_t  *dev;
    uint32_t    qid;
    uint8_t     used;
} lt_hq_t;

typedef struct {
    const uint8_t *data;
    uint32_t       size;
    uint8_t        used;
} lt_hrdr_t;

typedef struct {
    char     name[LT_MAX_NAME];
    uint64_t kobj;
    uint64_t entry;
    uint32_t grp;
    uint32_t prv;
    uint32_t karg;
} lt_hkrn_t;

typedef struct {
    lt_img_t   img;
    lt_gtgt_t  tgt;
    lt_hkrn_t  krn[LT_MAX_HKRN];
    lt_dvst_t *dev;
    uint64_t   base;
    uint64_t   bo;
    uint32_t   nkrn;
    uint8_t    loaded;
    uint8_t    frozen;
    uint8_t    used;
} lt_hexe_t;

static lt_hq_t   qs[LT_MAX_HQ];
static lt_hrdr_t rdrs[LT_MAX_HRDR];
static lt_hexe_t exes[LT_MAX_HEXE];
static uint32_t  refs;
static uint32_t  nsig;
static uint64_t  qid;
static uint8_t   mine;

#define SHT_PROGBITS   1u
#define SHF_EXECINSTR  0x4u
#define STT_OBJECT     1u
#define KD_SIZE        64u

#define PT_LOAD        1u
#define EH_PHOFF       32u
#define EH_PHESZ       54u
#define EH_PHNUM       56u
#define PH_OFF         8u
#define PH_VADDR       16u
#define PH_FILESZ      32u
#define PH_MEMSZ       40u

#define H_MFLG  (LT_KC_ALLOC_MEM_FLAGS_GTT | LT_KC_ALLOC_MEM_FLAGS_WRITABLE)
#define H_SFLG  (LT_KC_ALLOC_MEM_FLAGS_USERPTR | LT_KC_ALLOC_MEM_FLAGS_WRITABLE)
#define H_QFLG  (H_MFLG | LT_KC_ALLOC_MEM_FLAGS_AQL_QUEUE_MEM)
#define H_XFLG  (H_MFLG | LT_KC_ALLOC_MEM_FLAGS_EXECUTABLE)

/* ---- Agents ---- */

static lt_dvst_t *agof(hsa_agent_t a)
{
    if (a.handle == 0u || a.handle > (uint64_t)lt_dvn()) return NULL;
    return lt_dvix((uint32_t)a.handle - 1u);
}

static uint64_t aghn(const lt_dvst_t *d)
{
    assert(d != NULL);
    assert(lt_dvidx(d) < LT_MAX_DEV);

    return (uint64_t)lt_dvidx(d) + 1u;
}

static const char *aggfx(const lt_dvst_t *d)
{
    uint32_t t = lt_dvnod(d)->tgt;

    assert(t != 0u);
    assert(t < (uint32_t)LT_G_COUNT);

    return lt_gcn_tnm[t];
}

static uint32_t agwave(const lt_dvst_t *d)
{
    uint32_t t = lt_dvnod(d)->tgt;

    assert(t != 0u);
    assert(t < (uint32_t)LT_G_COUNT);

    /* per llvm-amdgpu-usage amdgpu-processors */
    return (t >= (uint32_t)LT_G_GFX1010) ? 32u : 64u;
}

/* ---- Handles ---- */

static lt_dvst_t *isaof(hsa_isa_t s)
{
    hsa_agent_t a = { 0u };

    a.handle = s.handle;
    return agof(a);
}

static int issys(uint64_t h)
{
    return h == LT_HSA_SYSMEM;
}

static lt_dvst_t *rgof(uint64_t h)
{
    uint64_t k = h & 0xFu;

    if (h > 0xFFu || issys(h)) return NULL;
    if (k != LT_HSA_KARG && k != LT_HSA_COARSE) return NULL;
    return lt_dvix((uint32_t)(h >> 4));
}

static int isreg(uint64_t h)
{
    return issys(h) || rgof(h) != NULL;
}

static uint64_t rghn(const lt_dvst_t *d, uint64_t kind)
{
    assert(d != NULL);
    assert(kind == LT_HSA_KARG || kind == LT_HSA_COARSE);

    return ((uint64_t)lt_dvidx(d) << 4) | kind;
}

/* ---- System memory, which every agent reaches and none owns ---- */

static int insys(const void *p, uint64_t n)
{
    const uint8_t *b = p;

    assert(n != 0u);
    assert(lt_asize() > 0u);

    return p != NULL && lt_aowns(b) && lt_aowns(b + (n - 1u));
}

static lt_res_t sysmap(void)
{
    uint64_t va = (uint64_t)(uintptr_t)lt_abase();
    uint64_t n  = (uint64_t)lt_asize();
    uint32_t k  = lt_dvn();
    uint64_t h  = 0u, m = 0u;
    lt_res_t rc;

    assert(k > 0u);
    assert(n > 0u);

    for (uint32_t i = 0u; i < k && i < LT_MAX_DEV; i++) {
        lt_dvst_t *d = lt_dvix(i);

        if (lt_dvat(d, va, n) != NULL) continue;
        rc = lt_dvalc(d, va, n, H_SFLG, &h, &m);
        if (rc != LT_OK) return rc;
        rc = lt_dvmap(d, h);
        if (rc != LT_OK) return rc;
        rc = lt_dvsys(d, va, (void *)(uintptr_t)va, n);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}

/* ---- Which agent a pointer belongs to, if any ---- */

static lt_dvst_t *owner(const void *p, uint64_t n, const lt_dbo_t **out)
{
    uint64_t va = (uint64_t)(uintptr_t)p;
    uint32_t k  = lt_dvn();

    assert(out != NULL);
    assert(k <= LT_MAX_DEV);

    *out = NULL;
    if (p == NULL || n == 0u || insys(p, n)) return NULL;
    for (uint32_t i = 0u; i < k && i < LT_MAX_DEV; i++) {
        lt_dvst_t      *d = lt_dvix(i);
        const lt_dbo_t *b = lt_dvat(d, va, n);

        if (b != NULL) { *out = b; return d; }
    }
    return NULL;
}

static uint8_t *sigof(hsa_signal_t s)
{
    uint8_t *p = (uint8_t *)(uintptr_t)s.handle;

    if (s.handle == 0u || (s.handle & 7u) != 0u) return NULL;
    if (!insys(p, LT_SG_Z_SIGNAL)) return NULL;
    return (lt_dvag(p, LT_SG_SIGNAL_KIND) == LT_SG_KIND_USER) ? p : NULL;
}

static hsa_signal_value_t sgval(const uint8_t *s)
{
    assert(s != NULL);
    assert(LT_SG_Z_SIGNAL == 64u);

    return (hsa_signal_value_t)lt_dvag(s, LT_SG_SIGNAL_VALUE);
}

static void sgset(uint8_t *s, hsa_signal_value_t v)
{
    assert(s != NULL);
    assert(LT_SG_Z_SIGNAL == 64u);

    lt_dvas(s, LT_SG_SIGNAL_VALUE, (uint64_t)v);
}

static uint8_t *mksig(hsa_signal_value_t init)
{
    uint8_t *p;

    assert(LT_SG_Z_SIGNAL == 64u);
    assert(nsig <= LT_MAX_HSIG);

    if (nsig >= LT_MAX_HSIG) return NULL;
    p = lt_abump(LT_SG_Z_SIGNAL, LT_SG_Z_SIGNAL);
    if (p == NULL) return NULL;
    memset(p, 0, LT_SG_Z_SIGNAL);
    lt_dvas(p, LT_SG_SIGNAL_KIND, LT_SG_KIND_USER);
    sgset(p, init);
    nsig++;
    return p;
}

static lt_hq_t *qof(const hsa_queue_t *q)
{
    for (uint32_t i = 0; i < LT_MAX_HQ; i++)
        if (qs[i].used && &qs[i].q == q) return &qs[i];
    return NULL;
}

static lt_hrdr_t *rdrof(hsa_code_object_reader_t r)
{
    if (r.handle == 0u || r.handle > LT_MAX_HRDR) return NULL;
    return rdrs[r.handle - 1u].used ? &rdrs[r.handle - 1u] : NULL;
}

static lt_hexe_t *exeof(hsa_executable_t x)
{
    if (x.handle == 0u || x.handle > LT_MAX_HEXE) return NULL;
    return exes[x.handle - 1u].used ? &exes[x.handle - 1u] : NULL;
}

static lt_hkrn_t *symof(hsa_executable_symbol_t s, lt_hexe_t **e)
{
    uint64_t   ei = s.handle >> 16;
    uint64_t   ki = s.handle & 0xFFFFu;
    lt_hexe_t *x;

    assert(e != NULL);
    if (ei == 0u || ei > LT_MAX_HEXE || ki == 0u || ki > LT_MAX_HKRN)
        return NULL;
    x = &exes[ei - 1u];
    if (!x->used || ki > x->nkrn) return NULL;
    assert(x->nkrn <= LT_MAX_HKRN);
    *e = x;
    return &x->krn[ki - 1u];
}

/* ---- Answers ---- */

static hsa_status_t str64(void *v, const char *s)
{
    size_t n = strlen(s);

    assert(v != NULL);
    assert(s != NULL);
    if (n > 63u) n = 63u;
    memset(v, 0, 64u);
    memcpy(v, s, n);
    return HSA_STATUS_SUCCESS;
}

static hsa_status_t u16(void *v, uint16_t x)
{
    memcpy(v, &x, sizeof x);
    return HSA_STATUS_SUCCESS;
}

static hsa_status_t u32(void *v, uint32_t x)
{
    memcpy(v, &x, sizeof x);
    return HSA_STATUS_SUCCESS;
}

static hsa_status_t u64(void *v, uint64_t x)
{
    memcpy(v, &x, sizeof x);
    return HSA_STATUS_SUCCESS;
}

static hsa_status_t usz(void *v, size_t x)
{
    memcpy(v, &x, sizeof x);
    return HSA_STATUS_SUCCESS;
}

static hsa_status_t ubool(void *v, int x)
{
    bool b = (x != 0);

    memcpy(v, &b, sizeof b);
    return HSA_STATUS_SUCCESS;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

/* ---- The device set the program was configured with ---- */

static lt_res_t topo(void)
{
    assert(lt_dvn() == 0u);
    assert(LT_MAX_DEV > 0u);

    return lt_dvcfg(LT_HSA_GPU0, lt_cval(LT_CV_LAENE));
}

static lt_res_t ready(void)
{
    uint32_t n = lt_dvn();
    lt_res_t rc;

    assert(n > 0u);
    assert(n <= LT_MAX_DEV);

    for (uint32_t i = 0u; i < n && i < LT_MAX_DEV; i++) {
        lt_dvst_t *d = lt_dvix(i);

        if (!lt_dvvm(d)) {
            rc = lt_dvacq(d, 0u);
            if (rc != LT_OK) return rc;
        }
        rc = lt_dvrun(d, LT_KC_RUNTIME_ENABLE_MODE_ENABLE_MASK);
        if (rc != LT_OK) return rc;
    }
    return LT_OK;
}

/* ---- Runtime ---- */

hsa_status_t
hsa_init(void)
{
    lt_erec(LT_I_hsa_init);

    if (refs == UINT32_MAX) return HSA_STATUS_ERROR_REFCOUNT_OVERFLOW;
    if (refs == 0u) {
        memset(qs,   0, sizeof qs);
        memset(rdrs, 0, sizeof rdrs);
        memset(exes, 0, sizeof exes);
        lt_azero();
        qid  = 0u;
        nsig = 0u;
    }
    if (lt_dvn() == 0u) {
        if (topo() != LT_OK) return HSA_STATUS_ERROR_OUT_OF_RESOURCES;
        mine = 1u;
    }
    if (ready() != LT_OK)  return HSA_STATUS_ERROR_OUT_OF_RESOURCES;
    if (sysmap() != LT_OK) return HSA_STATUS_ERROR_OUT_OF_RESOURCES;
    refs++;
    assert(refs > 0u);
    assert(lt_dvn() > 0u);
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_shut_down(void)
{
    lt_erec(LT_I_hsa_shut_down);

    if (refs == 0u) return HSA_STATUS_ERROR_NOT_INITIALIZED;
    refs--;
    if (refs == 0u) {
        memset(qs,   0, sizeof qs);
        memset(rdrs, 0, sizeof rdrs);
        memset(exes, 0, sizeof exes);
        if (mine != 0u) lt_dvzap();
        mine = 0u;
        nsig = 0u;
    }
    assert(refs < UINT32_MAX);
    assert(mine == 0u || refs > 0u);
    return HSA_STATUS_SUCCESS;
}

/* ---- Agents ---- */

hsa_status_t
hsa_iterate_agents(lt_hacb_t cb, void *data)
{
    uint32_t n = lt_dvn();

    lt_erec(LT_I_hsa_iterate_agents);

    if (refs == 0u)  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (cb == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    assert(n > 0u);
    assert(n <= LT_MAX_DEV);

    for (uint32_t i = 0u; i < n && i < LT_MAX_DEV; i++) {
        hsa_agent_t  a  = { 0u };
        hsa_status_t st;

        a.handle = (uint64_t)i + 1u;
        st = cb(a, data);
        if (st != HSA_STATUS_SUCCESS) return st;
    }
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_agent_get_info(hsa_agent_t agent, uint32_t attr, void *value)
{
    static const uint16_t   wg[3] = { 1024u, 1024u, 1024u };
    static const hsa_dim3_t grid  = { UINT32_MAX, UINT32_MAX, UINT32_MAX };
    lt_dvst_t              *d = agof(agent);

    lt_erec(LT_I_hsa_agent_get_info);

    if (refs == 0u)     return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (d == NULL)      return HSA_STATUS_ERROR_INVALID_AGENT;
    if (value == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;

    switch (attr) {
    case HSA_AGENT_INFO_NAME:           return str64(value, aggfx(d));
    case HSA_AGENT_INFO_VENDOR_NAME:    return str64(value, "Latimer");
    case HSA_AGENT_INFO_FEATURE:
        return u32(value, HSA_AGENT_FEATURE_KERNEL_DISPATCH);
    case HSA_AGENT_INFO_MACHINE_MODEL:  return u32(value, HSA_MACHINE_MODEL_LARGE);
    case HSA_AGENT_INFO_PROFILE:        return u32(value, HSA_PROFILE_FULL);
    case HSA_AGENT_INFO_DEFAULT_FLOAT_ROUNDING_MODE:
        return u32(value, HSA_DEFAULT_FLOAT_ROUNDING_MODE_NEAR);
    case HSA_AGENT_INFO_WAVEFRONT_SIZE: return u32(value, agwave(d));
    case HSA_AGENT_INFO_WORKGROUP_MAX_DIM:
        memcpy(value, wg, sizeof wg);   return HSA_STATUS_SUCCESS;
    case HSA_AGENT_INFO_WORKGROUP_MAX_SIZE: return u32(value, 1024u);
    case HSA_AGENT_INFO_GRID_MAX_DIM:
        memcpy(value, &grid, sizeof grid); return HSA_STATUS_SUCCESS;
    case HSA_AGENT_INFO_GRID_MAX_SIZE:  return u32(value, UINT32_MAX);
    case HSA_AGENT_INFO_FBARRIER_MAX_SIZE: return u32(value, 32u);
    case HSA_AGENT_INFO_QUEUES_MAX:     return u32(value, LT_MAX_HQ);
    case HSA_AGENT_INFO_QUEUE_MIN_SIZE: return u32(value, 1u);
    case HSA_AGENT_INFO_QUEUE_MAX_SIZE: return u32(value, LT_MAX_HRING);
    case HSA_AGENT_INFO_QUEUE_TYPE:     return u32(value, HSA_QUEUE_TYPE_MULTI);
    case HSA_AGENT_INFO_NODE:           return u32(value, lt_dvnod(d)->node);
    case HSA_AGENT_INFO_DEVICE:         return u32(value, HSA_DEVICE_TYPE_GPU);
    case HSA_AGENT_INFO_CACHE_SIZE:
        memset(value, 0, 4u * sizeof(uint32_t)); return HSA_STATUS_SUCCESS;
    case HSA_AGENT_INFO_ISA:            return u64(value, aghn(d));
    case HSA_AGENT_INFO_EXTENSIONS:
        memset(value, 0, 128u);         return HSA_STATUS_SUCCESS;
    case HSA_AGENT_INFO_VERSION_MAJOR:  return u16(value, 1u);
    case HSA_AGENT_INFO_VERSION_MINOR:  return u16(value, 1u);
    case HSA_AGENT_INFO_FAST_F16_OPERATION: return ubool(value, 0);
    case HSA_AMD_AGENT_INFO_PRODUCT_NAME:
        return str64(value, lt_dvnod(d)->name);
    default:                            return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    }
}

hsa_status_t
hsa_isa_get_info_alt(hsa_isa_t isa, uint32_t attr, void *value)
{
    lt_dvst_t  *d = isaof(isa);
    const char *nm;
    uint32_t    n;

    lt_erec(LT_I_hsa_isa_get_info_alt);

    if (refs == 0u)    return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (d == NULL)     return HSA_STATUS_ERROR_INVALID_ISA;
    if (value == NULL) return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    nm = lt_dvnod(d)->isa;
    n  = (uint32_t)strlen(nm);
    assert(n > 0u);
    assert(n < LT_MAX_DISA);

    switch (attr) {
    case HSA_ISA_INFO_NAME_LENGTH: return u32(value, n);
    case HSA_ISA_INFO_NAME:
        memcpy(value, nm, n);      return HSA_STATUS_SUCCESS;
    default:                       return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    }
}

/* ---- Regions ---- */

hsa_status_t
hsa_agent_iterate_regions(hsa_agent_t agent, lt_hrcb_t cb, void *data)
{
    lt_dvst_t *d = agof(agent);

    lt_erec(LT_I_hsa_agent_iterate_regions);

    if (refs == 0u)  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (d == NULL)   return HSA_STATUS_ERROR_INVALID_AGENT;
    if (cb == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;

    for (uint64_t k = LT_HSA_KARG; k <= LT_HSA_SYSMEM; k++) {
        hsa_region_t r  = { 0u };
        hsa_status_t st;

        r.handle = (k == LT_HSA_SYSMEM) ? LT_HSA_SYSMEM : rghn(d, k);
        st = cb(r, data);
        assert(isreg(r.handle));
        if (st != HSA_STATUS_SUCCESS) return st;
    }
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_region_get_info(hsa_region_t region, uint32_t attr, void *value)
{
    int      sys = issys(region.handle);
    size_t   room = sys ? lt_asize() : (size_t)lt_dvvsz();
    uint32_t fl;

    lt_erec(LT_I_hsa_region_get_info);

    if (refs == 0u)              return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (!isreg(region.handle))   return HSA_STATUS_ERROR_INVALID_REGION;
    if (value == NULL)           return HSA_STATUS_ERROR_INVALID_ARGUMENT;

    if (sys)
        fl = HSA_REGION_GLOBAL_FLAG_FINE_GRAINED;
    else if ((region.handle & 0xFu) == LT_HSA_KARG)
        fl = HSA_REGION_GLOBAL_FLAG_KERNARG | HSA_REGION_GLOBAL_FLAG_FINE_GRAINED;
    else
        fl = HSA_REGION_GLOBAL_FLAG_COARSE_GRAINED;

    switch (attr) {
    case HSA_REGION_INFO_SEGMENT:        return u32(value, HSA_REGION_SEGMENT_GLOBAL);
    case HSA_REGION_INFO_GLOBAL_FLAGS:   return u32(value, fl);
    case HSA_REGION_INFO_SIZE:           return usz(value, room);
    case HSA_REGION_INFO_ALLOC_MAX_SIZE: return usz(value, room);
    case HSA_REGION_INFO_RUNTIME_ALLOC_ALLOWED:   return ubool(value, 1);
    case HSA_REGION_INFO_RUNTIME_ALLOC_GRANULE:   return usz(value, LT_HSA_ALIGN);
    case HSA_REGION_INFO_RUNTIME_ALLOC_ALIGNMENT: return usz(value, LT_HSA_ALIGN);
    default:                             return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    }
}

/* ---- Memory the agent owns ---- */

static hsa_status_t give(uint64_t h, size_t size, void **ptr)
{
    lt_dvst_t *d = rgof(h);
    uint64_t   bo = 0u, va = 0u;

    assert(ptr != NULL);
    assert(LT_HSA_ALIGN != 0u);

    if (issys(h)) {
        *ptr = lt_abump(size, LT_HSA_ALIGN);
        return (*ptr != NULL) ? HSA_STATUS_SUCCESS
                              : HSA_STATUS_ERROR_OUT_OF_RESOURCES;
    }
    if (d == NULL) return HSA_STATUS_ERROR_INVALID_REGION;
    if (lt_dvnew(d, (uint64_t)size, H_MFLG, &bo, &va) != LT_OK)
        return HSA_STATUS_ERROR_OUT_OF_RESOURCES;
    *ptr = (void *)(uintptr_t)va;
    return HSA_STATUS_SUCCESS;
}

static hsa_status_t take(void *ptr)
{
    const lt_dbo_t *b = NULL;
    lt_dvst_t      *d;

    assert(LT_MAX_DEV > 0u);
    assert(ptr != NULL);

    if (insys(ptr, 1u)) return HSA_STATUS_SUCCESS;
    d = owner(ptr, 1u, &b);
    if (d == NULL || b->va != (uint64_t)(uintptr_t)ptr)
        return HSA_STATUS_ERROR_INVALID_ALLOCATION;
    return (lt_dvfre(d, b->handle) == LT_OK)
        ? HSA_STATUS_SUCCESS : HSA_STATUS_ERROR_INVALID_ALLOCATION;
}

static hsa_status_t side(const void *p, uint64_t n, lt_dvst_t **out)
{
    const lt_dbo_t *b = NULL;

    assert(out != NULL);
    assert(n != 0u);

    *out = owner(p, n, &b);
    if (*out != NULL) return HSA_STATUS_SUCCESS;
    return (owner(p, 1u, &b) != NULL) ? HSA_STATUS_ERROR_INVALID_ARGUMENT
                                      : HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_memory_allocate(hsa_region_t region, size_t size, void **ptr)
{
    lt_erec(LT_I_hsa_memory_allocate);

    if (refs == 0u)                 return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (ptr == NULL || size == 0u)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (!isreg(region.handle))      return HSA_STATUS_ERROR_INVALID_REGION;
    return give(region.handle, size, ptr);
}

hsa_status_t
hsa_memory_free(void *ptr)
{
    lt_erec(LT_I_hsa_memory_free);

    if (refs == 0u)  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (ptr == NULL) return HSA_STATUS_SUCCESS;
    return take(ptr);
}

hsa_status_t
hsa_memory_copy(void *dst, const void *src, size_t size)
{
    lt_dvst_t   *sd = NULL, *td = NULL;
    hsa_status_t st;

    lt_erec(LT_I_hsa_memory_copy);

    if (refs == 0u)                  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (dst == NULL || src == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (size == 0u)                  return HSA_STATUS_SUCCESS;

    st = side(src, (uint64_t)size, &sd);
    if (st != HSA_STATUS_SUCCESS) return st;
    st = side(dst, (uint64_t)size, &td);
    if (st != HSA_STATUS_SUCCESS) return st;

    if (sd != NULL && td != NULL && sd != td)
        return (lt_dvcpy(sd, (uint64_t)(uintptr_t)src, td,
                         (uint64_t)(uintptr_t)dst, (uint64_t)size) == LT_OK)
            ? HSA_STATUS_SUCCESS : HSA_STATUS_ERROR_INVALID_ARGUMENT;
    memcpy(dst, src, size);
    return HSA_STATUS_SUCCESS;
}

/* ---- Memory pools ---- */

hsa_status_t
hsa_amd_agent_iterate_memory_pools(hsa_agent_t agent, lt_hpcb_t cb, void *data)
{
    lt_dvst_t *d = agof(agent);

    lt_erec(LT_I_hsa_amd_agent_iterate_memory_pools);

    if (refs == 0u)  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (d == NULL)   return HSA_STATUS_ERROR_INVALID_AGENT;
    if (cb == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;

    for (uint64_t k = LT_HSA_KARG; k <= LT_HSA_SYSMEM; k++) {
        hsa_amd_memory_pool_t pl = { 0u };
        hsa_status_t          st;

        pl.handle = (k == LT_HSA_SYSMEM) ? LT_HSA_SYSMEM : rghn(d, k);
        st = cb(pl, data);
        assert(isreg(pl.handle));
        if (st != HSA_STATUS_SUCCESS) return st;
    }
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_amd_memory_pool_get_info(hsa_amd_memory_pool_t pool, uint32_t attr,
                             void *value)
{
    int      sys = issys(pool.handle);
    size_t   room = sys ? lt_asize() : (size_t)lt_dvvsz();
    uint32_t fl;

    lt_erec(LT_I_hsa_amd_memory_pool_get_info);

    if (refs == 0u)             return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (!isreg(pool.handle))    return HSA_STATUS_ERROR_INVALID_MEMORY_POOL;
    if (value == NULL)          return HSA_STATUS_ERROR_INVALID_ARGUMENT;

    if (sys)
        fl = HSA_AMD_MEMORY_POOL_GLOBAL_FLAG_FINE_GRAINED;
    else if ((pool.handle & 0xFu) == LT_HSA_KARG)
        fl = HSA_AMD_MEMORY_POOL_GLOBAL_FLAG_KERNARG_INIT
           | HSA_AMD_MEMORY_POOL_GLOBAL_FLAG_FINE_GRAINED;
    else
        fl = HSA_AMD_MEMORY_POOL_GLOBAL_FLAG_COARSE_GRAINED;

    switch (attr) {
    case HSA_AMD_MEMORY_POOL_INFO_SEGMENT:      return u32(value, HSA_AMD_SEGMENT_GLOBAL);
    case HSA_AMD_MEMORY_POOL_INFO_GLOBAL_FLAGS: return u32(value, fl);
    case HSA_AMD_MEMORY_POOL_INFO_SIZE:         return usz(value, room);
    case HSA_AMD_MEMORY_POOL_INFO_RUNTIME_ALLOC_ALLOWED:   return ubool(value, 1);
    case HSA_AMD_MEMORY_POOL_INFO_RUNTIME_ALLOC_GRANULE:   return usz(value, LT_HSA_ALIGN);
    case HSA_AMD_MEMORY_POOL_INFO_RUNTIME_ALLOC_ALIGNMENT: return usz(value, LT_HSA_ALIGN);
    case HSA_AMD_MEMORY_POOL_INFO_ACCESSIBLE_BY_ALL: return ubool(value, sys);
    case HSA_AMD_MEMORY_POOL_INFO_ALLOC_MAX_SIZE: return usz(value, room);
    case HSA_AMD_MEMORY_POOL_INFO_LOCATION:
        return u32(value, sys ? HSA_AMD_MEMORY_POOL_LOCATION_CPU
                              : HSA_AMD_MEMORY_POOL_LOCATION_GPU);
    default:                                    return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    }
}

hsa_status_t
hsa_amd_memory_pool_allocate(hsa_amd_memory_pool_t pool, size_t size,
                             uint32_t flags, void **ptr)
{
    lt_erec(LT_I_hsa_amd_memory_pool_allocate);

    if (refs == 0u)                 return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (ptr == NULL || size == 0u)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (flags > 3u)                 return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (!isreg(pool.handle))        return HSA_STATUS_ERROR_INVALID_MEMORY_POOL;
    return give(pool.handle, size, ptr);
}

hsa_status_t
hsa_amd_memory_pool_free(void *ptr)
{
    lt_erec(LT_I_hsa_amd_memory_pool_free);

    return hsa_memory_free(ptr);
}

hsa_status_t
hsa_amd_agents_allow_access(uint32_t n, const hsa_agent_t *agents,
                            const uint32_t *flags, const void *ptr)
{
    const lt_dbo_t *b = NULL;
    lt_dvst_t      *d;
    int             sys;

    lt_erec(LT_I_hsa_amd_agents_allow_access);

    (void)flags;
    if (refs == 0u)                 return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (n == 0u || agents == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (n > LT_MAX_DEV)             return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    sys = insys(ptr, 1u);
    d   = sys ? NULL : owner(ptr, 1u, &b);
    if (!sys && d == NULL)          return HSA_STATUS_ERROR_INVALID_ARGUMENT;

    for (uint32_t i = 0u; i < n && i < LT_MAX_DEV; i++) {
        lt_dvst_t *a = agof(agents[i]);

        if (a == NULL) return HSA_STATUS_ERROR_INVALID_AGENT;
        if (d != NULL && a != d) {
            (void)LT_WHY(LT_W_HXAGENT, LT_EBAD, "allow_access", i,
                         (uint32_t)agents[i].handle, (uint32_t)aghn(d));
            return HSA_STATUS_ERROR_INVALID_AGENT;
        }
    }
    return HSA_STATUS_SUCCESS;
}

/* ---- The one route between two agents ---- */

static hsa_status_t depsok(const hsa_signal_t *deps, uint32_t n)
{
    assert(n <= 5u);
    assert(deps != NULL || n == 0u);

    for (uint32_t i = 0u; i < n && i < 5u; i++) {
        const uint8_t *g;

        if (deps[i].handle == 0u) continue;
        g = sigof(deps[i]);
        if (g == NULL) return HSA_STATUS_ERROR_INVALID_SIGNAL;
        if (sgval(g) != 0) {
            (void)LT_WHY(LT_W_KBARWAIT, LT_EHOLE, "async_copy", i,
                         (uint32_t)deps[i].handle, 0u);
            return HSA_STATUS_ERROR;
        }
    }
    return HSA_STATUS_SUCCESS;
}

static hsa_status_t xside(const void *p, uint64_t n, hsa_agent_t a,
                          lt_dvst_t **out)
{
    const lt_dbo_t *b = NULL;
    lt_dvst_t      *d = agof(a);

    assert(out != NULL);
    assert(n != 0u);

    *out = NULL;
    if (d == NULL)      return HSA_STATUS_ERROR_INVALID_AGENT;
    if (insys(p, n))    return HSA_STATUS_SUCCESS;
    if (owner(p, n, &b) != d) {
        (void)LT_WHY(LT_W_HXAGENT, LT_EBAD, "async_copy", 0u,
                     (uint32_t)a.handle, (uint32_t)n);
        return HSA_STATUS_ERROR_INVALID_AGENT;
    }
    *out = d;
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_amd_memory_async_copy(void *dst, hsa_agent_t dagent, const void *src,
                          hsa_agent_t sagent, size_t size, uint32_t ndep,
                          const hsa_signal_t *deps, hsa_signal_t done)
{
    lt_dvst_t   *sd = NULL, *td = NULL;
    uint8_t     *g = sigof(done);
    hsa_status_t st;

    lt_erec(LT_I_hsa_amd_memory_async_copy);

    if (refs == 0u)                  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (dst == NULL || src == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (size == 0u || ndep > 5u)     return HSA_STATUS_ERROR_INVALID_ARGUMENT;

    st = xside(src, (uint64_t)size, sagent, &sd);
    if (st != HSA_STATUS_SUCCESS) return st;
    st = xside(dst, (uint64_t)size, dagent, &td);
    if (st != HSA_STATUS_SUCCESS) return st;
    st = depsok(deps, ndep);
    if (st != HSA_STATUS_SUCCESS) return st;

    if (sd == NULL && td == NULL)
        memcpy(dst, src, size);
    else if (lt_dvcpy((sd != NULL) ? sd : td, (uint64_t)(uintptr_t)src,
                      (td != NULL) ? td : sd, (uint64_t)(uintptr_t)dst,
                      (uint64_t)size) != LT_OK)
        return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (g != NULL) sgset(g, sgval(g) - 1);
    return HSA_STATUS_SUCCESS;
}

/* ---- Packet decode ---- */

void
lt_hpdec(uint16_t header, lt_hpkt_t *out)
{
    assert(out != NULL);
    out->type    = (uint32_t)(header >> HSA_PACKET_HEADER_TYPE) & 0xFFu;
    out->barrier = (uint32_t)(header >> HSA_PACKET_HEADER_BARRIER) & 1u;
    out->acq     = (uint32_t)(header >> HSA_PACKET_HEADER_SCACQUIRE_FENCE_SCOPE) & 3u;
    out->rel     = (uint32_t)(header >> HSA_PACKET_HEADER_SCRELEASE_FENCE_SCOPE) & 3u;
    assert(out->type <= 0xFFu);
}

/* ---- Dispatch ---- */

static hsa_status_t fail(lt_res_t r)
{
    switch (r) {
    case LT_OK:     return HSA_STATUS_SUCCESS;
    case LT_EHOLE:  return HSA_STATUS_ERROR_EXCEPTION;
    case LT_EISA:   return HSA_STATUS_ERROR_INVALID_ISA;
    case LT_EBAD:
    case LT_ETRUNC:
    case LT_EFULL:  return HSA_STATUS_ERROR_INVALID_CODE_OBJECT;
    default:        return HSA_STATUS_ERROR;
    }
}

static int shaped(const hsa_kernel_dispatch_packet_t *p)
{
    uint32_t dims;

    assert(p != NULL);
    assert(HSA_KERNEL_DISPATCH_PACKET_SETUP_DIMENSIONS == 0u);

    dims = (uint32_t)(p->setup >> HSA_KERNEL_DISPATCH_PACKET_SETUP_DIMENSIONS)
         & 3u;
    if (dims == 0u) return 0;
    if (p->workgroup_size_x == 0u || p->workgroup_size_y == 0u
        || p->workgroup_size_z == 0u) return 0;
    if (p->grid_size_x == 0u || p->grid_size_y == 0u || p->grid_size_z == 0u)
        return 0;
    if (dims < 2u && (p->workgroup_size_y != 1u || p->grid_size_y != 1u))
        return 0;
    if (dims < 3u && (p->workgroup_size_z != 1u || p->grid_size_z != 1u))
        return 0;
    return 1;
}

static hsa_status_t kdisp(const lt_hq_t *q, const void *slot)
{
    hsa_kernel_dispatch_packet_t p;

    assert(slot != NULL);
    assert(q->dev != NULL);

    memcpy(&p, slot, sizeof p);
    if (!shaped(&p)) return HSA_STATUS_ERROR_INVALID_PACKET_FORMAT;
    return fail(lt_dvpkt(q->dev, q->qid, slot));
}

/* ---- Command processor ---- */

static void *pkt(const lt_hq_t *q, uint64_t idx)
{
    assert(q->q.base_address != NULL);
    assert(q->q.size > 0u);
    return (uint8_t *)q->q.base_address
         + (size_t)(idx & (q->q.size - 1u)) * LT_HSA_PKT;
}

static int deps(const void *slot, int all)
{
    hsa_barrier_and_packet_t b;
    uint32_t live = 0u, met = 0u;

    assert(slot != NULL);
    memcpy(&b, slot, sizeof b);

    for (uint32_t i = 0; i < 5u; i++) {
        const uint8_t *g;

        if (b.dep_signal[i].handle == 0u) continue;
        g = sigof(b.dep_signal[i]);
        if (g == NULL) return -1;
        live++;
        if (sgval(g) == 0) met++;
    }
    assert(met <= live);
    return all ? (met == live) : (met > 0u);
}

static hsa_status_t kbar(const lt_hq_t *q, const void *slot, int all, int *go)
{
    int r = deps(slot, all);

    assert(go != NULL);
    assert(q->dev != NULL);

    *go = 1;
    if (r < 0) return HSA_STATUS_ERROR_INVALID_PACKET_FORMAT;
    if (r == 0) { *go = 0; return HSA_STATUS_SUCCESS; }
    return fail(lt_dvpkt(q->dev, q->qid, slot));
}

static void done(lt_hq_t *q, const void *slot, uint32_t type, hsa_status_t st)
{
    hsa_signal_t cs = { 0u };
    uint8_t     *g;

    assert(q != NULL);
    assert(slot != NULL);

    if (st == HSA_STATUS_SUCCESS) return;
    if (type == HSA_PACKET_TYPE_KERNEL_DISPATCH
        || type == HSA_PACKET_TYPE_BARRIER_AND
        || type == HSA_PACKET_TYPE_BARRIER_OR)
        cs.handle = lt_dvg64(slot, LT_AQ_DISPATCH_COMPLETION_SIGNAL);
    g = sigof(cs);

    if (q->cb != NULL) q->cb(st, &q->q, q->data);
    if (g != NULL) sgset(g, -(hsa_signal_value_t)st);
}

static int step(lt_hq_t *q)
{
    void        *slot = pkt(q, q->rd);
    uint16_t     h;
    lt_hpkt_t    d;
    hsa_status_t st;
    int          go = 1;

    assert(q->used);
    memcpy(&h, slot, sizeof h);
    lt_hpdec(h, &d);

    switch (d.type) {
    case HSA_PACKET_TYPE_KERNEL_DISPATCH:
        st = kdisp(q, slot);
        break;
    case HSA_PACKET_TYPE_BARRIER_AND:
    case HSA_PACKET_TYPE_BARRIER_OR:
        st = kbar(q, slot, d.type == HSA_PACKET_TYPE_BARRIER_AND, &go);
        if (go == 0) return 0;
        break;
    default:
        st = HSA_STATUS_ERROR_INVALID_PACKET_FORMAT;
        break;
    }
    done(q, slot, d.type, st);
    q->rd++;
    memcpy((void *)(uintptr_t)q->rptr, &q->rd, sizeof q->rd);
    assert(q->rd <= q->wr);
    return 1;
}

static void cp(lt_hq_t *q)
{
    const uint8_t     *g = sigof(q->q.doorbell_signal);
    hsa_signal_value_t db;

    assert(q->used);
    assert(q->q.doorbell_signal.handle != 0u);

    if (g == NULL) return;
    db = sgval(g);
    for (uint32_t n = 0; n < q->q.size; n++) {
        if (db < 0 || q->rd > (uint64_t)db || q->rd >= q->wr) return;
        if (!step(q)) return;
    }
}

/* ---- Signals ---- */

hsa_status_t
hsa_signal_create(hsa_signal_value_t init, uint32_t ncons,
                  const hsa_agent_t *cons, hsa_signal_t *out)
{
    uint8_t *g;

    lt_erec(LT_I_hsa_signal_create);

    if (refs == 0u)                  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (out == NULL)                 return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (ncons > 0u && cons == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    for (uint32_t i = 0u; i < ncons && i < LT_MAX_DEV; i++)
        if (agof(cons[i]) == NULL) return HSA_STATUS_ERROR_INVALID_AGENT;

    g = mksig(init);
    if (g == NULL) return HSA_STATUS_ERROR_OUT_OF_RESOURCES;
    out->handle = (uint64_t)(uintptr_t)g;
    assert(sigof(*out) == g);
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_signal_destroy(hsa_signal_t sig)
{
    uint8_t *g = sigof(sig);

    lt_erec(LT_I_hsa_signal_destroy);

    if (refs == 0u)  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (g == NULL)   return HSA_STATUS_ERROR_INVALID_SIGNAL;

    for (uint32_t i = 0; i < LT_MAX_HQ; i++)
        if (qs[i].used && qs[i].q.doorbell_signal.handle == sig.handle)
            return HSA_STATUS_ERROR_INVALID_SIGNAL;
    lt_dvas(g, LT_SG_SIGNAL_KIND, LT_SG_KIND_INVALID);
    nsig--;
    assert(sigof(sig) == NULL);
    return HSA_STATUS_SUCCESS;
}

hsa_signal_value_t
hsa_signal_load_relaxed(hsa_signal_t sig)
{
    const uint8_t *g = sigof(sig);

    lt_erec(LT_I_hsa_signal_load_relaxed);

    return (refs != 0u && g != NULL) ? sgval(g) : 0;
}

hsa_signal_value_t
hsa_signal_load_scacquire(hsa_signal_t sig)
{
    lt_erec(LT_I_hsa_signal_load_scacquire);

    return hsa_signal_load_relaxed(sig);
}

void
hsa_signal_store_relaxed(hsa_signal_t sig, hsa_signal_value_t val)
{
    uint8_t *g = sigof(sig);

    lt_erec(LT_I_hsa_signal_store_relaxed);

    if (refs == 0u || g == NULL) return;
    sgset(g, val);
    assert(sigof(sig) == g);

    for (uint32_t i = 0; i < LT_MAX_HQ; i++)
        if (qs[i].used && qs[i].q.doorbell_signal.handle == sig.handle)
            cp(&qs[i]);
}

void
hsa_signal_store_screlease(hsa_signal_t sig, hsa_signal_value_t val)
{
    lt_erec(LT_I_hsa_signal_store_screlease);

    hsa_signal_store_relaxed(sig, val);
}

static int sat(uint32_t cond, hsa_signal_value_t v, hsa_signal_value_t c)
{
    switch (cond) {
    case HSA_SIGNAL_CONDITION_EQ:  return v == c;
    case HSA_SIGNAL_CONDITION_NE:  return v != c;
    case HSA_SIGNAL_CONDITION_LT:  return v <  c;
    case HSA_SIGNAL_CONDITION_GTE: return v >= c;
    default:                       return 1;
    }
}

hsa_signal_value_t
hsa_signal_wait_scacquire(hsa_signal_t sig, uint32_t cond,
                          hsa_signal_value_t cmp, uint64_t timeout,
                          uint32_t hint)
{
    const uint8_t     *g = sigof(sig);
    hsa_signal_value_t v;

    lt_erec(LT_I_hsa_signal_wait_scacquire);

    (void)hint; (void)timeout;
    if (refs == 0u || g == NULL) return 0;
    assert(LT_SG_Z_SIGNAL == 64u);

    v = sgval(g);
    if (!sat(cond, v, cmp))
        (void)LT_WHY(LT_W_HNOWAIT, LT_EHOLE, "signal_wait", cond,
                     (uint32_t)v, (uint32_t)cmp);
    return v;
}

/* ---- Queues ---- */

static void ringini(void *ring, uint32_t size)
{
    uint8_t *p = ring;
    uint16_t h = HSA_PACKET_TYPE_INVALID;

    assert(ring != NULL);
    assert(size > 0u);
    memset(ring, 0, (size_t)size * LT_HSA_PKT);
    for (uint32_t i = 0; i < size; i++)
        memcpy(p + (size_t)i * LT_HSA_PKT, &h, sizeof h);
}

/* ---- The ring, the two indices and the device queue over them ---- */

static hsa_status_t qbring(lt_dvst_t *d, uint32_t size, lt_hq_t *q)
{
    uint64_t bytes = (uint64_t)size * LT_HSA_PKT;
    uint64_t bo = 0u, base = 0u, db = 0u;

    assert(d != NULL);
    assert(size > 0u);

    if (lt_dvnew(d, bytes + LT_HSA_PKT, H_QFLG, &bo, &base) != LT_OK)
        return HSA_STATUS_ERROR_OUT_OF_RESOURCES;
    ringini((void *)(uintptr_t)base, size);

    q->bo   = bo;
    q->rptr = base + bytes;
    q->wptr = base + bytes + 8u;
    if (lt_dvqn(d, LT_KC_QUEUE_TYPE_COMPUTE_AQL, base, (uint32_t)bytes,
                q->rptr, q->wptr, &q->qid, &db) != LT_OK) {
        (void)lt_dvfre(d, bo);
        return HSA_STATUS_ERROR_INVALID_QUEUE_CREATION;
    }
    q->dev = d;
    q->q.base_address = (void *)(uintptr_t)base;
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_queue_create(hsa_agent_t agent, uint32_t size, uint32_t type,
                 lt_hqcb_t cb, void *data, uint32_t priv, uint32_t grp,
                 hsa_queue_t **out)
{
    lt_dvst_t   *d = agof(agent);
    lt_hq_t     *q = NULL;
    uint8_t     *g;
    hsa_status_t st;
    uint32_t     i;

    lt_erec(LT_I_hsa_queue_create);

    (void)priv; (void)grp;
    if (refs == 0u)                  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (out == NULL || size == 0u)   return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if ((size & (size - 1u)) != 0u)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (size > LT_MAX_HRING)         return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (d == NULL)                   return HSA_STATUS_ERROR_INVALID_AGENT;
    if (type == HSA_QUEUE_TYPE_COOPERATIVE)
        return HSA_STATUS_ERROR_INVALID_QUEUE_CREATION;
    if (type != HSA_QUEUE_TYPE_SINGLE && type != HSA_QUEUE_TYPE_MULTI)
        return HSA_STATUS_ERROR_INVALID_ARGUMENT;

    for (i = 0; i < LT_MAX_HQ && qs[i].used; i++) ;
    if (i == LT_MAX_HQ) return HSA_STATUS_ERROR_OUT_OF_RESOURCES;

    q = &qs[i];
    memset(q, 0, sizeof *q);
    st = qbring(d, size, q);
    if (st != HSA_STATUS_SUCCESS) { memset(q, 0, sizeof *q); return st; }

    g = mksig(-1);
    if (g == NULL) {
        (void)lt_dvqd(d, q->qid);
        (void)lt_dvfre(d, q->bo);
        memset(q, 0, sizeof *q);
        return HSA_STATUS_ERROR_OUT_OF_RESOURCES;
    }

    q->q.type                   = type;
    q->q.features               = HSA_QUEUE_FEATURE_KERNEL_DISPATCH;
    q->q.doorbell_signal.handle = (uint64_t)(uintptr_t)g;
    q->q.size                   = size;
    q->q.id                     = qid++;
    q->cb   = cb;
    q->data = data;
    q->used = 1u;

    assert(qof(&q->q) == q);
    assert(sigof(q->q.doorbell_signal) == g);
    *out = &q->q;
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_queue_destroy(hsa_queue_t *queue)
{
    lt_hq_t *q = qof(queue);
    uint8_t *g;

    lt_erec(LT_I_hsa_queue_destroy);

    if (refs == 0u)  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (q == NULL)   return HSA_STATUS_ERROR_INVALID_QUEUE;

    g = sigof(q->q.doorbell_signal);
    assert(g != NULL);
    if (g != NULL) { lt_dvas(g, LT_SG_SIGNAL_KIND, LT_SG_KIND_INVALID); nsig--; }
    (void)lt_dvqd(q->dev, q->qid);
    (void)lt_dvfre(q->dev, q->bo);
    q->used = 0u;
    assert(qof(queue) == NULL);
    return HSA_STATUS_SUCCESS;
}

uint64_t
hsa_queue_load_write_index_relaxed(const hsa_queue_t *queue)
{
    const lt_hq_t *q = qof(queue);

    lt_erec(LT_I_hsa_queue_load_write_index_relaxed);

    return (refs != 0u && q != NULL) ? q->wr : 0u;
}

void
hsa_queue_store_write_index_relaxed(const hsa_queue_t *queue, uint64_t v)
{
    lt_hq_t *q = qof(queue);

    lt_erec(LT_I_hsa_queue_store_write_index_relaxed);

    if (refs == 0u || q == NULL) return;
    q->wr = v;
    memcpy((void *)(uintptr_t)q->wptr, &v, sizeof v);
}

uint64_t
hsa_queue_load_read_index_relaxed(const hsa_queue_t *queue)
{
    const lt_hq_t *q = qof(queue);

    lt_erec(LT_I_hsa_queue_load_read_index_relaxed);

    return (refs != 0u && q != NULL) ? q->rd : 0u;
}

/* ---- Code objects ---- */

hsa_status_t
hsa_code_object_reader_create_from_memory(const void *co, size_t size,
                                          hsa_code_object_reader_t *out)
{
    uint32_t i;
    void    *copy;

    lt_erec(LT_I_hsa_code_object_reader_create_from_memory);

    if (refs == 0u)                               return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (co == NULL || size == 0u || out == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (size > LT_MAX_IMG)                        return HSA_STATUS_ERROR_OUT_OF_RESOURCES;

    for (i = 0; i < LT_MAX_HRDR && rdrs[i].used; i++) ;
    if (i == LT_MAX_HRDR) return HSA_STATUS_ERROR_OUT_OF_RESOURCES;

    copy = lt_abump(size, LT_HSA_ALIGN);
    if (copy == NULL) return HSA_STATUS_ERROR_OUT_OF_RESOURCES;
    memcpy(copy, co, size);

    rdrs[i].data = copy;
    rdrs[i].size = (uint32_t)size;
    rdrs[i].used = 1u;
    out->handle  = i + 1u;
    assert(rdrof(*out) == &rdrs[i]);
    assert(lt_aowns(copy));
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_code_object_reader_destroy(hsa_code_object_reader_t rdr)
{
    lt_hrdr_t *r = rdrof(rdr);

    lt_erec(LT_I_hsa_code_object_reader_destroy);

    if (refs == 0u)  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (r == NULL)   return HSA_STATUS_ERROR_INVALID_CODE_OBJECT_READER;
    r->used = 0u;
    assert(rdrof(rdr) == NULL);
    return HSA_STATUS_SUCCESS;
}

/* ---- Executables ---- */

hsa_status_t
hsa_executable_create_alt(uint32_t profile, uint32_t rmode, const char *opts,
                          hsa_executable_t *out)
{
    uint32_t i;

    lt_erec(LT_I_hsa_executable_create_alt);

    (void)opts;
    if (refs == 0u)                                    return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (out == NULL)                                   return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (profile > HSA_PROFILE_FULL)                    return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (rmode > HSA_DEFAULT_FLOAT_ROUNDING_MODE_NEAR)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;

    for (i = 0; i < LT_MAX_HEXE && exes[i].used; i++) ;
    if (i == LT_MAX_HEXE) return HSA_STATUS_ERROR_OUT_OF_RESOURCES;

    memset(&exes[i], 0, sizeof exes[i]);
    exes[i].used = 1u;
    out->handle  = i + 1u;
    assert(exeof(*out) == &exes[i]);
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_executable_destroy(hsa_executable_t exe)
{
    lt_hexe_t *e = exeof(exe);

    lt_erec(LT_I_hsa_executable_destroy);

    if (refs == 0u)  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (e == NULL)   return HSA_STATUS_ERROR_INVALID_EXECUTABLE;
    if (e->loaded)   (void)lt_dvfre(e->dev, e->bo);
    e->used = 0u;
    assert(exeof(exe) == NULL);
    return HSA_STATUS_SUCCESS;
}

static int intext(const lt_img_t *img, uint64_t addr)
{
    assert(img != NULL);
    assert(img->nsect <= LT_MAX_SECT);
    for (uint32_t i = 0; i < img->nsect; i++) {
        const lt_sect_t *s = &img->sects[i];

        if ((s->flags & SHF_EXECINSTR) == 0u) continue;
        if (addr >= s->addr && addr - s->addr < s->size) return 1;
    }
    return 0;
}

static lt_res_t kdread(lt_hexe_t *e, const lt_sym_t *y)
{
    const lt_img_t  *img = &e->img;
    const lt_sect_t *s;
    lt_hkrn_t       *k;
    const char      *nm;
    size_t           ln;
    uint64_t         off, entry;

    assert(e != NULL);
    assert(y != NULL);

    if (y->sect == 0u || y->sect >= img->nsect) return LT_EBAD;
    s = &img->sects[y->sect];
    if (s->type != SHT_PROGBITS) return LT_EBAD;
    if (y->val < s->addr || y->val - s->addr > s->size
        || s->size - (y->val - s->addr) < KD_SIZE)
        return LT_EBAD;
    off = s->off + (y->val - s->addr);
    if (off > img->size || img->size - off < KD_SIZE) return LT_ETRUNC;

    entry = y->val + rd64(img->data + off + 16u);
    if (!intext(img, entry)) return LT_EBAD;

    nm = lt_ynam(img, y);
    ln = strlen(nm);
    for (uint32_t i = 0; i < e->nkrn; i++)
        if (strcmp(e->krn[i].name, nm) == 0) return LT_OK;
    if (e->nkrn >= LT_MAX_HKRN)
        return LT_WHY(LT_W_KKRNFULL, LT_EFULL, nm, 0u, e->nkrn, LT_MAX_HKRN);
    if (ln >= LT_MAX_NAME)
        return LT_WHY(LT_W_TOONM, LT_EFULL, NULL, 0u, (uint32_t)ln,
                      LT_MAX_NAME);

    k = &e->krn[e->nkrn];
    memset(k->name, 0, sizeof k->name);
    memcpy(k->name, nm, ln + 1u);
    k->grp   = rd32(img->data + off);
    k->prv   = rd32(img->data + off + 4u);
    k->karg  = rd32(img->data + off + 8u);
    k->entry = e->base + entry;
    k->kobj  = e->base + y->val;
    e->nkrn++;
    return LT_OK;
}

/* ---- The image, where the agent that will run it can reach it ---- */

static uint64_t phtop(const lt_img_t *img, uint32_t n, uint64_t at,
                      uint32_t sz)
{
    uint64_t top = 0u;

    assert(img != NULL);
    assert(n <= LT_MAX_HSEG);

    for (uint32_t i = 0u; i < n && i < LT_MAX_HSEG; i++) {
        const uint8_t *ph = img->data + at + (uint64_t)i * sz;
        uint64_t       va = rd64(ph + PH_VADDR), msz = rd64(ph + PH_MEMSZ);

        if (rd32(ph) != PT_LOAD) continue;
        if (va + msz < va) return 0u;
        if (va + msz > top) top = va + msz;
    }
    return top;
}

static lt_res_t phload(const lt_img_t *img, uint32_t n, uint64_t at,
                       uint32_t sz, uint8_t *dst, uint64_t room)
{
    assert(dst != NULL);
    assert(n <= LT_MAX_HSEG);

    for (uint32_t i = 0u; i < n && i < LT_MAX_HSEG; i++) {
        const uint8_t *ph = img->data + at + (uint64_t)i * sz;
        uint64_t       off = rd64(ph + PH_OFF), va = rd64(ph + PH_VADDR);
        uint64_t       fsz = rd64(ph + PH_FILESZ), msz = rd64(ph + PH_MEMSZ);

        if (rd32(ph) != PT_LOAD) continue;
        if (fsz > msz || va + msz < va || va + msz > room) return LT_EBAD;
        if (off + fsz < off || off + fsz > img->size) return LT_ETRUNC;
        memcpy(dst + va, img->data + off, (size_t)fsz);
    }
    return LT_OK;
}

static lt_res_t image(lt_hexe_t *e, lt_dvst_t *d)
{
    const lt_img_t *img = &e->img;
    uint64_t        at, top;
    uint32_t        n, sz;

    assert(e != NULL);
    assert(d != NULL);

    if (img->size < 64u) return LT_ETRUNC;
    at = rd64(img->data + EH_PHOFF);
    sz = (uint32_t)img->data[EH_PHESZ] | ((uint32_t)img->data[EH_PHESZ + 1u] << 8);
    n  = (uint32_t)img->data[EH_PHNUM] | ((uint32_t)img->data[EH_PHNUM + 1u] << 8);

    if (n == 0u || n > LT_MAX_HSEG || sz < 56u) return LT_EBAD;
    if (at + (uint64_t)n * sz < at || at + (uint64_t)n * sz > img->size)
        return LT_ETRUNC;

    top = phtop(img, n, at, sz);
    if (top == 0u) return LT_EBAD;
    if (lt_dvnew(d, top, H_XFLG, &e->bo, &e->base) != LT_OK) return LT_EFULL;
    return phload(img, n, at, sz, (uint8_t *)(uintptr_t)e->base, top);
}

static lt_res_t kernels(lt_hexe_t *e)
{
    const lt_img_t *img = &e->img;

    assert(e != NULL);
    assert(img->nsym <= LT_MAX_SYM);

    for (uint32_t i = 0; i < img->nsym; i++) {
        const lt_sym_t *y  = &img->syms[i];
        const char     *nm = lt_ynam(img, y);
        size_t          n  = strlen(nm);
        lt_res_t        r;

        if (n < 4u || strcmp(nm + n - 3u, ".kd") != 0) continue;
        if ((y->info & 0xFu) != STT_OBJECT || y->size != KD_SIZE) continue;
        r = kdread(e, y);
        if (r != LT_OK) return r;
    }
    return LT_OK;
}

hsa_status_t
hsa_executable_load_agent_code_object(hsa_executable_t exe, hsa_agent_t agent,
                                      hsa_code_object_reader_t rdr,
                                      const char *opts,
                                      hsa_loaded_code_object_t *out)
{
    lt_hexe_t *e = exeof(exe);
    lt_hrdr_t *r = rdrof(rdr);
    lt_dvst_t *d = agof(agent);

    lt_erec(LT_I_hsa_executable_load_agent_code_object);

    (void)opts;
    if (refs == 0u)  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (e == NULL)   return HSA_STATUS_ERROR_INVALID_EXECUTABLE;
    if (e->frozen)   return HSA_STATUS_ERROR_FROZEN_EXECUTABLE;
    if (d == NULL)   return HSA_STATUS_ERROR_INVALID_AGENT;
    if (r == NULL)   return HSA_STATUS_ERROR_INVALID_CODE_OBJECT_READER;
    if (e->loaded)   return HSA_STATUS_ERROR_OUT_OF_RESOURCES;

    if (lt_load(&e->img, r->data, r->size) != LT_OK)
        return HSA_STATUS_ERROR_INVALID_CODE_OBJECT;
    if (e->img.isa != LT_ISA_GCN)
        return HSA_STATUS_ERROR_INCOMPATIBLE_ARGUMENTS;
    e->tgt = lt_gtgt(e->img.eflags);
    if (e->tgt == LT_G_UNK || (uint32_t)e->tgt != lt_dvnod(d)->tgt) {
        (void)LT_WHY(LT_W_HXISA, LT_EISA, lt_dvnod(d)->isa, 0u,
                     (uint32_t)e->tgt, lt_dvnod(d)->tgt);
        return HSA_STATUS_ERROR_INCOMPATIBLE_ARGUMENTS;
    }

    e->dev = d;
    if (image(e, d) != LT_OK) return HSA_STATUS_ERROR_INVALID_CODE_OBJECT;
    e->nkrn = 0u;
    if (kernels(e) != LT_OK) return HSA_STATUS_ERROR_INVALID_CODE_OBJECT;
    assert(e->nkrn <= LT_MAX_HKRN);

    e->loaded = 1u;
    if (out != NULL) out->handle = exe.handle;
    assert(exeof(exe) == e);
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_executable_freeze(hsa_executable_t exe, const char *opts)
{
    lt_hexe_t *e = exeof(exe);

    lt_erec(LT_I_hsa_executable_freeze);

    (void)opts;
    if (refs == 0u)  return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (e == NULL)   return HSA_STATUS_ERROR_INVALID_EXECUTABLE;
    if (e->frozen)   return HSA_STATUS_ERROR_FROZEN_EXECUTABLE;
    e->frozen = 1u;
    assert(exeof(exe) == e);
    return HSA_STATUS_SUCCESS;
}

hsa_status_t
hsa_executable_get_symbol_by_name(hsa_executable_t exe, const char *name,
                                  const hsa_agent_t *agent,
                                  hsa_executable_symbol_t *out)
{
    lt_hexe_t *e = exeof(exe);

    lt_erec(LT_I_hsa_executable_get_symbol_by_name);

    if (refs == 0u)                       return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (e == NULL)                        return HSA_STATUS_ERROR_INVALID_EXECUTABLE;
    if (name == NULL || out == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    if (agent != NULL && agof(*agent) != e->dev)
        return HSA_STATUS_ERROR_INVALID_AGENT;
    assert(e->nkrn <= LT_MAX_HKRN);

    for (uint32_t k = 0; k < e->nkrn; k++)
        if (strcmp(e->krn[k].name, name) == 0) {
            out->handle = (exe.handle << 16) | (uint64_t)(k + 1u);
            assert(symof(*out, &e) == &e->krn[k]);
            return HSA_STATUS_SUCCESS;
        }
    return HSA_STATUS_ERROR_INVALID_SYMBOL_NAME;
}

hsa_status_t
hsa_executable_symbol_get_info(hsa_executable_symbol_t sym, uint32_t attr,
                               void *value)
{
    lt_hexe_t *e = NULL;
    lt_hkrn_t *k = symof(sym, &e);
    uint32_t   n;

    lt_erec(LT_I_hsa_executable_symbol_get_info);

    if (refs == 0u)     return HSA_STATUS_ERROR_NOT_INITIALIZED;
    if (k == NULL)      return HSA_STATUS_ERROR_INVALID_EXECUTABLE_SYMBOL;
    if (value == NULL)  return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    assert(e != NULL);
    n = (uint32_t)strlen(k->name);
    assert(n < LT_MAX_NAME);

    switch (attr) {
    case HSA_EXECUTABLE_SYMBOL_INFO_TYPE:        return u32(value, HSA_SYMBOL_KIND_KERNEL);
    case HSA_EXECUTABLE_SYMBOL_INFO_NAME_LENGTH: return u32(value, n);
    case HSA_EXECUTABLE_SYMBOL_INFO_NAME:
        memcpy(value, k->name, n);               return HSA_STATUS_SUCCESS;
    case HSA_EXECUTABLE_SYMBOL_INFO_LINKAGE:     return u32(value, HSA_SYMBOL_LINKAGE_PROGRAM);
    case HSA_EXECUTABLE_SYMBOL_INFO_IS_DEFINITION: return ubool(value, 1);
    case HSA_EXECUTABLE_SYMBOL_INFO_AGENT:       return u64(value, aghn(e->dev));
    case HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_OBJECT:
        return u64(value, e->frozen ? k->kobj : 0u);
    case HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_KERNARG_SEGMENT_SIZE:      return u32(value, k->karg);
    case HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_KERNARG_SEGMENT_ALIGNMENT: return u32(value, 16u);
    case HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_GROUP_SEGMENT_SIZE:        return u32(value, k->grp);
    case HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_PRIVATE_SEGMENT_SIZE:      return u32(value, k->prv);
    case HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_DYNAMIC_CALLSTACK:         return ubool(value, 0);
    case HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_CALL_CONVENTION:           return u32(value, 0u);
    default:                                     return HSA_STATUS_ERROR_INVALID_ARGUMENT;
    }
}
