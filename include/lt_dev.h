/*
 * lt_dev.h — the virtual device.
 *
 * The driver entry points an unmodified CUDA host program calls. This is
 * the only layer allowed to name both a guest and a host, because wiring
 * the two together is what it is for.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_DEV_H
#define LT_DEV_H

#include "lt.h"
#include "lt_arena.h"
#include <stddef.h>

/* ---- Ceilings ---- */

#define LT_MAX_DMOD   256u
#define LT_MAX_DKERN  256u
#define LT_MAX_DTEXT  (32u * 1024u * 1024u)
#define LT_MAX_DSNIF  (2u * 1024u * 1024u)
#define LT_MAX_DPRM   1024u
#define LT_MAX_DSTRM  16u
#define LT_MAX_DEVT   32u
#define LT_MAX_DVA    8u
#define LT_MAX_DBKS   8192u
#define LT_MAX_DVH    256u
#define LT_MAX_DVM    256u
#define LT_VMGRAN     4096u
#define LT_MAX_DBLK   1024
#define LT_CU_VER     12080
#define LT_CU_WAVE    32
#define LT_CU_SM      89u
#define LT_CU_SHBLK   49152
#define LT_CU_SHOPT   101376
#define LT_FA_N       10

/* ---- Driver types ---- */

typedef int                CUresult;
typedef int                CUdevice;
typedef unsigned long long CUdeviceptr;

typedef struct { char bytes[16]; } CUuuid;

typedef unsigned long long CUmemGenericAllocationHandle;

typedef struct {
    int type;                  /* per probe obj/nvx/vmm.jrnl */
    int id;                    /* per probe obj/nvx/vmm.jrnl */
} CUmemLocation;

typedef struct {
    int           type;        /* per probe obj/nvx/vmm.jrnl */
    int           rhandle;     /* per probe obj/nvx/vmm.jrnl */
    CUmemLocation location;    /* per probe obj/nvx/vmm.jrnl */
    void         *w32meta;     /* per probe obj/nvx/vmm.jrnl */
    struct {
        unsigned char  ctype;
        unsigned char  rdma;
        unsigned short usage;
        unsigned char  rsv[4];
    } aflags;                  /* per probe obj/nvx/vmm.jrnl */
} CUmemAllocationProp;

typedef struct {
    CUmemLocation location;    /* per probe obj/nvx/vmm.jrnl */
    int           flags;       /* per probe obj/nvx/vmm.jrnl */
} CUmemAccessDesc;

#define CUDA_SUCCESS                    0
#define CUDA_ERROR_INVALID_VALUE        1
#define CUDA_ERROR_OUT_OF_MEMORY        2
#define CUDA_ERROR_NOT_INITIALIZED      3
#define CUDA_ERROR_INVALID_DEVICE     101
#define CUDA_ERROR_INVALID_IMAGE      200
#define CUDA_ERROR_INVALID_CONTEXT    201
#define CUDA_ERROR_INVALID_HANDLE     400
#define CUDA_ERROR_NOT_FOUND          500
#define CUDA_ERROR_NOT_READY          600
#define CUDA_ERROR_NOT_SUPPORTED      801
#define CUDA_ERROR_UNKNOWN            999

#define CU_PROC_FOUND                   0
#define CU_PROC_NOSYM                   1
#define CU_PROC_NOVER                   2

typedef void (*lt_cufn_t)(void);

/* ---- Embedding ---- */

void   lt_dheap(void *base, size_t size);
size_t lt_dused(void);

/* ---- Which host executes ---- */

const char *lt_hnam(void);

/* ---- src/dev ---- */

CUresult cuInit(unsigned flags);
CUresult cuDeviceGet(CUdevice *out, int ordinal);
CUresult cuDeviceGetName(char *name, int len, CUdevice dev);
CUresult cuDeviceGetPCIBusId(char *buf, int len, CUdevice dev);
CUresult cuDeviceGetAttribute(int *out, int attr, CUdevice dev);
CUresult cuDeviceGetUuid(CUuuid *out, CUdevice dev);
CUresult cuDeviceGetUuid_v2(CUuuid *out, CUdevice dev);
CUresult cuCtxCreate_v2(void **ctx, unsigned flags, CUdevice dev);
CUresult cuCtxDestroy_v2(void *ctx);
CUresult cuCtxSynchronize(void);
CUresult cuModuleLoadData(void **mod, const void *image);
CUresult cuModuleLoadDataEx(void **mod, const void *image, unsigned n,
                            int *opts, void **vals);
CUresult cuModuleGetFunction(void **fn, void *mod, const char *name);
CUresult cuModuleUnload(void *mod);
CUresult cuModuleLoadFatBinary(void **mod, const void *fat);
CUresult cuLibraryLoadData(void **lib, const void *code, int *jopt,
                           void **jval, unsigned njopt, int *lopt,
                           void **lval, unsigned nlopt);
CUresult cuLibraryUnload(void *lib);
CUresult cuLibraryGetModule(void **mod, void *lib);
CUresult cuLibraryGetKernel(void **krn, void *lib, const char *name);
CUresult cuKernelGetFunction(void **fn, void *krn);
CUresult lt_dmrsv(void **mod, uint8_t **buf, uint32_t n);
CUresult lt_dmfin(void *mod, uint32_t n);
CUresult lt_dmfat(void **mod, const void *image);
CUresult cuMemAlloc_v2(CUdeviceptr *out, size_t size);
CUresult cuMemFree_v2(CUdeviceptr ptr);
CUresult cuMemcpyHtoD_v2(CUdeviceptr dst, const void *src, size_t size);
CUresult cuMemcpyDtoH_v2(void *dst, CUdeviceptr src, size_t size);
CUresult cuLaunchKernel(void *fn,
                        unsigned gx, unsigned gy, unsigned gz,
                        unsigned bx, unsigned by, unsigned bz,
                        unsigned shmem, void *stream,
                        void **args, void **extra);
CUresult cuGetErrorString(CUresult res, const char **str);
CUresult cuGetProcAddress(const char *sym, void **pfn, int ver,
                          unsigned long long flags);
CUresult cuGetProcAddress_v2(const char *sym, void **pfn, int ver,
                             unsigned long long flags, int *st);
CUresult lt_dnkr(void *mod, uint32_t *out);
CUresult lt_dknm(void *mod, uint32_t i, const char **out);
CUresult lt_dnins(void *fn, uint32_t *out);
CUresult lt_dinsn(void *fn, uint32_t i, uint32_t *op, uint32_t *ty,
                  int32_t *dst);
CUresult lt_dslot(void *fn, int32_t v, uint64_t *out);
CUresult cuMemHostAlloc(void **out, size_t size, unsigned flags);
CUresult cuMemFreeHost(void *ptr);
CUresult cuMemHostGetDevicePointer_v2(CUdeviceptr *out, void *host,
                                      unsigned flags);

CUresult cuMemAddressReserve(CUdeviceptr *out, size_t size, size_t align,
                             CUdeviceptr addr, unsigned long long flags);
CUresult cuMemAddressFree(CUdeviceptr ptr, size_t size);
CUresult cuMemCreate(CUmemGenericAllocationHandle *out, size_t size,
                     const CUmemAllocationProp *prop,
                     unsigned long long flags);
CUresult cuMemRelease(CUmemGenericAllocationHandle h);
CUresult cuMemMap(CUdeviceptr ptr, size_t size, size_t off,
                  CUmemGenericAllocationHandle h, unsigned long long flags);
CUresult cuMemUnmap(CUdeviceptr ptr, size_t size);
CUresult cuMemSetAccess(CUdeviceptr ptr, size_t size,
                        const CUmemAccessDesc *desc, size_t count);
CUresult cuMemGetAllocationGranularity(size_t *out,
                                       const CUmemAllocationProp *prop,
                                       unsigned option);

CUresult cuStreamCreate(void **out, unsigned flags);
CUresult cuStreamCreateWithPriority(void **out, unsigned flags, int prio);
CUresult cuStreamDestroy_v2(void *s);
CUresult cuStreamSynchronize(void *s);
CUresult cuStreamQuery(void *s);
CUresult cuStreamGetFlags(void *s, unsigned *out);
CUresult cuStreamGetPriority(void *s, int *out);
CUresult cuStreamGetCtx(void *s, void **out);
CUresult cuEventCreate(void **out, unsigned flags);
CUresult cuEventRecord(void *e, void *s);
CUresult cuEventRecordWithFlags(void *e, void *s, unsigned flags);
CUresult cuEventQuery(void *e);
CUresult cuEventSynchronize(void *e);
CUresult cuEventDestroy_v2(void *e);
CUresult cuEventElapsedTime(float *ms, void *a, void *b);
CUresult cuDriverGetVersion(int *out);
CUresult cuDeviceGetCount(int *out);
CUresult cuDeviceTotalMem_v2(size_t *out, CUdevice dev);
CUresult cuMemGetInfo_v2(size_t *freeb, size_t *total);
CUresult cuDeviceComputeCapability(int *maj, int *min, CUdevice dev);
CUresult cuCtxGetCurrent(void **out);
CUresult cuCtxSetCurrent(void *ctx);
CUresult cuCtxGetDevice(CUdevice *out);
CUresult cuCtxGetApiVersion(void *ctx, unsigned *out);
CUresult cuCtxPushCurrent_v2(void *ctx);
CUresult cuCtxPopCurrent_v2(void **out);
CUresult cuCtxGetStreamPriorityRange(int *lo, int *hi);
CUresult cuDevicePrimaryCtxRetain(void **out, CUdevice dev);
CUresult cuDevicePrimaryCtxRelease_v2(CUdevice dev);
CUresult cuDevicePrimaryCtxGetState(CUdevice dev, unsigned *flags, int *act);
CUresult cuDevicePrimaryCtxSetFlags_v2(CUdevice dev, unsigned flags);
CUresult cuMemcpyHtoDAsync_v2(CUdeviceptr dst, const void *src, size_t n,
                              void *s);
CUresult cuMemcpyDtoHAsync_v2(void *dst, CUdeviceptr src, size_t n, void *s);
CUresult cuMemcpyDtoD_v2(CUdeviceptr dst, CUdeviceptr src, size_t n);
CUresult cuMemcpyDtoDAsync_v2(CUdeviceptr dst, CUdeviceptr src, size_t n,
                              void *s);
CUresult cuMemcpy(CUdeviceptr dst, CUdeviceptr src, size_t n);
CUresult cuMemcpyAsync(CUdeviceptr dst, CUdeviceptr src, size_t n, void *s);
CUresult cuMemsetD8_v2(CUdeviceptr d, unsigned char v, size_t n);
CUresult cuMemsetD16_v2(CUdeviceptr d, unsigned short v, size_t n);
CUresult cuMemsetD32_v2(CUdeviceptr d, unsigned v, size_t n);
CUresult cuMemsetD8Async(CUdeviceptr d, unsigned char v, size_t n, void *s);
CUresult cuMemsetD16Async(CUdeviceptr d, unsigned short v, size_t n, void *s);
CUresult cuMemsetD32Async(CUdeviceptr d, unsigned v, size_t n, void *s);
CUresult cuGetErrorName(CUresult res, const char **str);
CUresult cuFuncGetAttribute(int *out, int attr, void *fn);
CUresult cuFuncSetAttribute(void *fn, int attr, int val);

#endif /* LT_DEV_H */
