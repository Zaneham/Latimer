/*
 * lt_hsa.h — the virtual device, HSA side.
 *
 * The runtime entry points an unmodified ROCm host program calls. Types
 * and constants follow hsa.h and hsa_ext_amd.h from ROCR-Runtime.
 *
 * One agent per configured device. A queue, a region and a code object
 * belong to the agent they were made on, and the only way between two of
 * them is a copy the program asks for.
 *
 * A signal handle is the address of an amd_signal_t in system memory, so
 * the device completes its own packets by writing through it.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_HSA_H
#define LT_HSA_H

#include "lt.h"
#include "lt_arena.h"
#include <stddef.h>

/* ---- Ceilings ---- */

#define LT_MAX_HSIG   64u
#define LT_MAX_HQ     4u
#define LT_MAX_HRING  1024u
#define LT_MAX_HRDR   4u
#define LT_MAX_HEXE   4u
#define LT_MAX_HKRN   2048u
#define LT_MAX_HSEG   64u

/* ---- The agent this host presents when nothing else was configured ---- */

#define LT_HSA_GFX    "gfx942"
#define LT_HSA_ISA    "amdgcn-amd-amdhsa--gfx942"
#define LT_HSA_GPU    1u
#define LT_HSA_KARG   1u
#define LT_HSA_COARSE 2u
#define LT_HSA_SYSMEM 3u
#define LT_HSA_ALIGN  4096u
#define LT_HSA_PKT    64u
#define LT_HSA_ENV    "LT_LAENE"
#define LT_HSA_GPU0   0x1E1Eu

/* ---- Runtime types ---- */

typedef uint32_t hsa_status_t;
typedef int64_t  hsa_signal_value_t;
typedef uint32_t hsa_queue_type32_t;

typedef struct { uint64_t handle; } hsa_agent_t;
typedef struct { uint64_t handle; } hsa_signal_t;
typedef struct { uint64_t handle; } hsa_region_t;
typedef struct { uint64_t handle; } hsa_isa_t;
typedef struct { uint64_t handle; } hsa_executable_t;
typedef struct { uint64_t handle; } hsa_executable_symbol_t;
typedef struct { uint64_t handle; } hsa_code_object_reader_t;
typedef struct { uint64_t handle; } hsa_loaded_code_object_t;
typedef struct { uint64_t handle; } hsa_amd_memory_pool_t;

typedef struct { uint32_t x; uint32_t y; uint32_t z; } hsa_dim3_t;

typedef struct {
    hsa_queue_type32_t type;
    uint32_t           features;
    void              *base_address;
    hsa_signal_t       doorbell_signal;
    uint32_t           size;
    uint32_t           reserved1;
    uint64_t           id;
} hsa_queue_t;

typedef struct {
    uint16_t     header;
    uint16_t     setup;
    uint16_t     workgroup_size_x;
    uint16_t     workgroup_size_y;
    uint16_t     workgroup_size_z;
    uint16_t     reserved0;
    uint32_t     grid_size_x;
    uint32_t     grid_size_y;
    uint32_t     grid_size_z;
    uint32_t     private_segment_size;
    uint32_t     group_segment_size;
    uint64_t     kernel_object;
    void        *kernarg_address;
    uint64_t     reserved2;
    hsa_signal_t completion_signal;
} hsa_kernel_dispatch_packet_t;

typedef struct {
    uint16_t     header;
    uint16_t     reserved0;
    uint32_t     reserved1;
    hsa_signal_t dep_signal[5];
    uint64_t     reserved2;
    hsa_signal_t completion_signal;
} hsa_barrier_and_packet_t;

typedef hsa_barrier_and_packet_t hsa_barrier_or_packet_t;

/* ---- Callbacks the specification hands the client ---- */

typedef hsa_status_t (*lt_hacb_t)(hsa_agent_t agent, void *data);
typedef hsa_status_t (*lt_hrcb_t)(hsa_region_t region, void *data);
typedef hsa_status_t (*lt_hpcb_t)(hsa_amd_memory_pool_t pool, void *data);
typedef void (*lt_hqcb_t)(hsa_status_t status, hsa_queue_t *source,
                          void *data);

/* ---- Status ---- */

#define HSA_STATUS_SUCCESS                          0x0u
#define HSA_STATUS_INFO_BREAK                       0x1u
#define HSA_STATUS_ERROR                            0x1000u
#define HSA_STATUS_ERROR_INVALID_ARGUMENT           0x1001u
#define HSA_STATUS_ERROR_INVALID_QUEUE_CREATION     0x1002u
#define HSA_STATUS_ERROR_INVALID_ALLOCATION         0x1003u
#define HSA_STATUS_ERROR_INVALID_AGENT              0x1004u
#define HSA_STATUS_ERROR_INVALID_REGION             0x1005u
#define HSA_STATUS_ERROR_INVALID_SIGNAL             0x1006u
#define HSA_STATUS_ERROR_INVALID_QUEUE              0x1007u
#define HSA_STATUS_ERROR_OUT_OF_RESOURCES           0x1008u
#define HSA_STATUS_ERROR_INVALID_PACKET_FORMAT      0x1009u
#define HSA_STATUS_ERROR_NOT_INITIALIZED            0x100Bu
#define HSA_STATUS_ERROR_REFCOUNT_OVERFLOW          0x100Cu
#define HSA_STATUS_ERROR_INCOMPATIBLE_ARGUMENTS     0x100Du
#define HSA_STATUS_ERROR_INVALID_ISA                0x100Fu
#define HSA_STATUS_ERROR_INVALID_CODE_OBJECT        0x1010u
#define HSA_STATUS_ERROR_INVALID_EXECUTABLE         0x1011u
#define HSA_STATUS_ERROR_FROZEN_EXECUTABLE          0x1012u
#define HSA_STATUS_ERROR_INVALID_SYMBOL_NAME        0x1013u
#define HSA_STATUS_ERROR_EXCEPTION                  0x1016u
#define HSA_STATUS_ERROR_INVALID_EXECUTABLE_SYMBOL  0x1019u
#define HSA_STATUS_ERROR_INVALID_CODE_OBJECT_READER 0x1021u
#define HSA_STATUS_ERROR_INVALID_MEMORY_POOL        40u

/* ---- Agents ---- */

#define HSA_DEVICE_TYPE_CPU  0u
#define HSA_DEVICE_TYPE_GPU  1u

#define HSA_AGENT_FEATURE_KERNEL_DISPATCH        1u
#define HSA_MACHINE_MODEL_LARGE                  1u
#define HSA_PROFILE_BASE                         0u
#define HSA_PROFILE_FULL                         1u
#define HSA_DEFAULT_FLOAT_ROUNDING_MODE_DEFAULT  0u
#define HSA_DEFAULT_FLOAT_ROUNDING_MODE_ZERO     1u
#define HSA_DEFAULT_FLOAT_ROUNDING_MODE_NEAR     2u

#define HSA_AGENT_INFO_NAME                         0u
#define HSA_AGENT_INFO_VENDOR_NAME                  1u
#define HSA_AGENT_INFO_FEATURE                      2u
#define HSA_AGENT_INFO_MACHINE_MODEL                3u
#define HSA_AGENT_INFO_PROFILE                      4u
#define HSA_AGENT_INFO_DEFAULT_FLOAT_ROUNDING_MODE  5u
#define HSA_AGENT_INFO_WAVEFRONT_SIZE               6u
#define HSA_AGENT_INFO_WORKGROUP_MAX_DIM            7u
#define HSA_AGENT_INFO_WORKGROUP_MAX_SIZE           8u
#define HSA_AGENT_INFO_GRID_MAX_DIM                 9u
#define HSA_AGENT_INFO_GRID_MAX_SIZE               10u
#define HSA_AGENT_INFO_FBARRIER_MAX_SIZE           11u
#define HSA_AGENT_INFO_QUEUES_MAX                  12u
#define HSA_AGENT_INFO_QUEUE_MIN_SIZE              13u
#define HSA_AGENT_INFO_QUEUE_MAX_SIZE              14u
#define HSA_AGENT_INFO_QUEUE_TYPE                  15u
#define HSA_AGENT_INFO_NODE                        16u
#define HSA_AGENT_INFO_DEVICE                      17u
#define HSA_AGENT_INFO_CACHE_SIZE                  18u
#define HSA_AGENT_INFO_ISA                         19u
#define HSA_AGENT_INFO_EXTENSIONS                  20u
#define HSA_AGENT_INFO_VERSION_MAJOR               21u
#define HSA_AGENT_INFO_VERSION_MINOR               22u
#define HSA_AGENT_INFO_FAST_F16_OPERATION          24u
#define HSA_AMD_AGENT_INFO_PRODUCT_NAME        0xA009u

#define HSA_ISA_INFO_NAME_LENGTH  0u
#define HSA_ISA_INFO_NAME         1u

/* ---- Regions ---- */

#define HSA_REGION_SEGMENT_GLOBAL              0u
#define HSA_REGION_GLOBAL_FLAG_KERNARG         1u
#define HSA_REGION_GLOBAL_FLAG_FINE_GRAINED    2u
#define HSA_REGION_GLOBAL_FLAG_COARSE_GRAINED  4u

#define HSA_REGION_INFO_SEGMENT                   0u
#define HSA_REGION_INFO_GLOBAL_FLAGS              1u
#define HSA_REGION_INFO_SIZE                      2u
#define HSA_REGION_INFO_ALLOC_MAX_SIZE            4u
#define HSA_REGION_INFO_RUNTIME_ALLOC_ALLOWED     5u
#define HSA_REGION_INFO_RUNTIME_ALLOC_GRANULE     6u
#define HSA_REGION_INFO_RUNTIME_ALLOC_ALIGNMENT   7u

/* ---- Memory pools ---- */

#define HSA_AMD_SEGMENT_GLOBAL                          0u
#define HSA_AMD_MEMORY_POOL_GLOBAL_FLAG_KERNARG_INIT    1u
#define HSA_AMD_MEMORY_POOL_GLOBAL_FLAG_FINE_GRAINED    2u
#define HSA_AMD_MEMORY_POOL_GLOBAL_FLAG_COARSE_GRAINED  4u
#define HSA_AMD_MEMORY_POOL_LOCATION_CPU                0u
#define HSA_AMD_MEMORY_POOL_LOCATION_GPU                1u

#define HSA_AMD_MEMORY_POOL_INFO_SEGMENT                 0u
#define HSA_AMD_MEMORY_POOL_INFO_GLOBAL_FLAGS            1u
#define HSA_AMD_MEMORY_POOL_INFO_SIZE                    2u
#define HSA_AMD_MEMORY_POOL_INFO_RUNTIME_ALLOC_ALLOWED   5u
#define HSA_AMD_MEMORY_POOL_INFO_RUNTIME_ALLOC_GRANULE   6u
#define HSA_AMD_MEMORY_POOL_INFO_RUNTIME_ALLOC_ALIGNMENT 7u
#define HSA_AMD_MEMORY_POOL_INFO_ACCESSIBLE_BY_ALL      15u
#define HSA_AMD_MEMORY_POOL_INFO_ALLOC_MAX_SIZE         16u
#define HSA_AMD_MEMORY_POOL_INFO_LOCATION               17u

/* ---- Signals ---- */

#define HSA_SIGNAL_CONDITION_EQ   0u
#define HSA_SIGNAL_CONDITION_NE   1u
#define HSA_SIGNAL_CONDITION_LT   2u
#define HSA_SIGNAL_CONDITION_GTE  3u
#define HSA_WAIT_STATE_BLOCKED    0u
#define HSA_WAIT_STATE_ACTIVE     1u

/* ---- Queues ---- */

#define HSA_QUEUE_TYPE_MULTI               0u
#define HSA_QUEUE_TYPE_SINGLE              1u
#define HSA_QUEUE_TYPE_COOPERATIVE         2u
#define HSA_QUEUE_FEATURE_KERNEL_DISPATCH  1u

/* ---- Packets ---- */

#define HSA_PACKET_TYPE_VENDOR_SPECIFIC  0u
#define HSA_PACKET_TYPE_INVALID          1u
#define HSA_PACKET_TYPE_KERNEL_DISPATCH  2u
#define HSA_PACKET_TYPE_BARRIER_AND      3u
#define HSA_PACKET_TYPE_AGENT_DISPATCH   4u
#define HSA_PACKET_TYPE_BARRIER_OR       5u

#define HSA_FENCE_SCOPE_NONE    0u
#define HSA_FENCE_SCOPE_AGENT   1u
#define HSA_FENCE_SCOPE_SYSTEM  2u

#define HSA_PACKET_HEADER_TYPE                       0u
#define HSA_PACKET_HEADER_BARRIER                    8u
#define HSA_PACKET_HEADER_SCACQUIRE_FENCE_SCOPE      9u
#define HSA_PACKET_HEADER_SCRELEASE_FENCE_SCOPE     11u
#define HSA_KERNEL_DISPATCH_PACKET_SETUP_DIMENSIONS  0u

typedef struct {
    uint32_t type;
    uint32_t barrier;
    uint32_t acq;
    uint32_t rel;
} lt_hpkt_t;

/* ---- Executables ---- */

#define HSA_SYMBOL_KIND_KERNEL      1u
#define HSA_SYMBOL_LINKAGE_PROGRAM  1u

#define HSA_EXECUTABLE_SYMBOL_INFO_TYPE                              0u
#define HSA_EXECUTABLE_SYMBOL_INFO_NAME_LENGTH                       1u
#define HSA_EXECUTABLE_SYMBOL_INFO_NAME                              2u
#define HSA_EXECUTABLE_SYMBOL_INFO_LINKAGE                           5u
#define HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_KERNARG_SEGMENT_SIZE      11u
#define HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_KERNARG_SEGMENT_ALIGNMENT 12u
#define HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_GROUP_SEGMENT_SIZE        13u
#define HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_PRIVATE_SEGMENT_SIZE      14u
#define HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_DYNAMIC_CALLSTACK         15u
#define HSA_EXECUTABLE_SYMBOL_INFO_IS_DEFINITION                    17u
#define HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_CALL_CONVENTION           18u
#define HSA_EXECUTABLE_SYMBOL_INFO_AGENT                            20u
#define HSA_EXECUTABLE_SYMBOL_INFO_KERNEL_OBJECT                    22u

/* ---- src/dev ---- */

hsa_status_t hsa_init(void);
hsa_status_t hsa_shut_down(void);
hsa_status_t hsa_iterate_agents(lt_hacb_t cb, void *data);
hsa_status_t hsa_agent_get_info(hsa_agent_t agent, uint32_t attr, void *value);
hsa_status_t hsa_isa_get_info_alt(hsa_isa_t isa, uint32_t attr, void *value);
hsa_status_t hsa_agent_iterate_regions(hsa_agent_t agent, lt_hrcb_t cb,
                                       void *data);
hsa_status_t hsa_region_get_info(hsa_region_t region, uint32_t attr,
                                 void *value);
hsa_status_t hsa_memory_allocate(hsa_region_t region, size_t size, void **ptr);
hsa_status_t hsa_memory_free(void *ptr);
hsa_status_t hsa_memory_copy(void *dst, const void *src, size_t size);
hsa_status_t hsa_amd_agent_iterate_memory_pools(hsa_agent_t agent,
                                                lt_hpcb_t cb, void *data);
hsa_status_t hsa_amd_memory_pool_get_info(hsa_amd_memory_pool_t pool,
                                          uint32_t attr, void *value);
hsa_status_t hsa_amd_memory_pool_allocate(hsa_amd_memory_pool_t pool,
                                          size_t size, uint32_t flags,
                                          void **ptr);
hsa_status_t hsa_amd_memory_pool_free(void *ptr);
hsa_status_t hsa_amd_agents_allow_access(uint32_t n, const hsa_agent_t *agents,
                                         const uint32_t *flags,
                                         const void *ptr);
hsa_status_t hsa_amd_memory_async_copy(void *dst, hsa_agent_t dagent,
                                       const void *src, hsa_agent_t sagent,
                                       size_t size, uint32_t ndep,
                                       const hsa_signal_t *deps,
                                       hsa_signal_t done);
hsa_status_t hsa_signal_create(hsa_signal_value_t init, uint32_t ncons,
                               const hsa_agent_t *cons, hsa_signal_t *out);
hsa_status_t hsa_signal_destroy(hsa_signal_t sig);
hsa_signal_value_t hsa_signal_load_relaxed(hsa_signal_t sig);
hsa_signal_value_t hsa_signal_load_scacquire(hsa_signal_t sig);
void hsa_signal_store_relaxed(hsa_signal_t sig, hsa_signal_value_t val);
void hsa_signal_store_screlease(hsa_signal_t sig, hsa_signal_value_t val);
hsa_signal_value_t hsa_signal_wait_scacquire(hsa_signal_t sig, uint32_t cond,
                                             hsa_signal_value_t cmp,
                                             uint64_t timeout, uint32_t hint);
hsa_status_t hsa_queue_create(hsa_agent_t agent, uint32_t size, uint32_t type,
                              lt_hqcb_t cb, void *data, uint32_t priv,
                              uint32_t grp, hsa_queue_t **out);
hsa_status_t hsa_queue_destroy(hsa_queue_t *q);
uint64_t hsa_queue_load_write_index_relaxed(const hsa_queue_t *q);
void     hsa_queue_store_write_index_relaxed(const hsa_queue_t *q, uint64_t v);
uint64_t hsa_queue_load_read_index_relaxed(const hsa_queue_t *q);
hsa_status_t hsa_code_object_reader_create_from_memory(const void *co,
                                                       size_t size,
                                                       hsa_code_object_reader_t *out);
hsa_status_t hsa_code_object_reader_destroy(hsa_code_object_reader_t rdr);
hsa_status_t hsa_executable_create_alt(uint32_t profile, uint32_t rmode,
                                       const char *opts, hsa_executable_t *out);
hsa_status_t hsa_executable_destroy(hsa_executable_t exe);
hsa_status_t hsa_executable_load_agent_code_object(hsa_executable_t exe,
                                                   hsa_agent_t agent,
                                                   hsa_code_object_reader_t rdr,
                                                   const char *opts,
                                                   hsa_loaded_code_object_t *out);
hsa_status_t hsa_executable_freeze(hsa_executable_t exe, const char *opts);
hsa_status_t hsa_executable_get_symbol_by_name(hsa_executable_t exe,
                                               const char *name,
                                               const hsa_agent_t *agent,
                                               hsa_executable_symbol_t *out);
hsa_status_t hsa_executable_symbol_get_info(hsa_executable_symbol_t sym,
                                            uint32_t attr, void *value);

void lt_hpdec(uint16_t header, lt_hpkt_t *out);

#endif /* LT_HSA_H */
