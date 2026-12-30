/*
 * lt_crt.h — the CUDA runtime entry points.
 *
 * The runtime is a layer over the driver, so this sits on top of lt_dev and
 * adds the one thing the driver has no notion of: a host side stub standing
 * for a kernel, bound to it by the registration a compiled host program runs
 * before main.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_CRT_H
#define LT_CRT_H

#include "lt.h"
#include "lt_fat.h"
#include <stddef.h>

/* ---- Ceilings ---- */

#ifdef LT_SHIM
#define LT_MAX_CFAT   1024u
#define LT_MAX_CFN    32768u
#define LT_MAX_CVAR   16384u
#else
#define LT_MAX_CFAT   1024u
#define LT_MAX_CFN    2048u
#define LT_MAX_CVAR   512u
#endif
#define LT_MAX_CCFG   8u
#define LT_MAX_CNAME  256u

/* ---- Runtime types ---- */

typedef int   cudaError_t;
typedef void *cudaStream_t;
typedef void *cudaEvent_t;
typedef void *cudaGraph_t;
typedef void *cudaGraphExec_t;
typedef void *cudaGraphNode_t;

typedef struct { unsigned int x, y, z; } dim3;

/* ---- Error numbers ---- */
/* per probe obj/crt/err.jrnl */

#define cudaSuccess                       0
#define cudaErrorInvalidValue             1
#define cudaErrorMemoryAllocation         2
#define cudaErrorInitializationError      3
#define cudaErrorInvalidConfiguration     9
#define cudaErrorInvalidSymbol           13
#define cudaErrorInvalidDeviceFunction   98
#define cudaErrorNoDevice               100
#define cudaErrorInvalidDevice          101
#define cudaErrorNoKernelImage          209
#define cudaErrorInvalidPtx             218
#define cudaErrorInvalidResourceHandle  400
#define cudaErrorNotReady               600
#define cudaErrorIllegalAddress         700
#define cudaErrorLaunchFailure          719
#define cudaErrorNotSupported           801
#define cudaErrorUnknown                999

/* ---- Copy directions ---- */
/* per probe obj/crt/prop.jrnl */

#define cudaMemcpyHostToHost      0
#define cudaMemcpyHostToDevice    1
#define cudaMemcpyDeviceToHost    2
#define cudaMemcpyDeviceToDevice  3
#define cudaMemcpyDefault         4

/* ---- cudaDeviceProp ---- */
/* per probe obj/crt/prop.jrnl */

#define LT_CP_SIZE    780u
#define LT_CP_NAME      0u
#define LT_CP_UUID    256u
#define LT_CP_TOTAL   288u
#define LT_CP_SHMEM   296u
#define LT_CP_REGS    304u
#define LT_CP_WARP    308u
#define LT_CP_PITCH   312u
#define LT_CP_MAXTHR  320u
#define LT_CP_BDIM    324u
#define LT_CP_GDIM    336u
#define LT_CP_CLOCK   348u
#define LT_CP_CONST   352u
#define LT_CP_MAJOR   360u
#define LT_CP_MINOR   364u
#define LT_CP_TXALGN  368u
#define LT_CP_NMP     388u
#define LT_CP_MCLOCK  608u
#define LT_CP_BUSW    612u
#define LT_CP_L2      616u
#define LT_CP_THRMP   624u
#define LT_CP_SHMP    640u
#define LT_CP_SHMOPT  696u
#define LT_CP_SHMRSV  712u

#define LT_FA_SIZE     76u

/* ---- Capture status ---- */

#define cudaStreamCaptureStatusNone  0

/* ---- Registration ---- */

void **__cudaRegisterFatBinary(void *wrap);
void   __cudaRegisterFatBinaryEnd(void **h);
void   __cudaUnregisterFatBinary(void **h);
void   __cudaRegisterFunction(void **h, const char *stub, char *dfn,
                              const char *name, int lim, void *tid,
                              void *bid, void *bdim, void *gdim, int *wsz);
void   __cudaRegisterVar(void **h, char *host, char *dev, const char *name,
                         int ext, size_t size, int cons, int global);

/* ---- Launch ---- */

unsigned   __cudaPushCallConfiguration(dim3 g, dim3 b, size_t sh,
                                       void *stream);
cudaError_t __cudaPopCallConfiguration(dim3 *g, dim3 *b, size_t *sh,
                                       void *stream);
cudaError_t cudaLaunchKernel(const void *fn, dim3 g, dim3 b, void **args,
                             size_t sh, cudaStream_t s);

/* ---- Function ---- */

cudaError_t cudaOccupancyMaxActiveBlocksPerMultiprocessorWithFlags(
                int *out, const void *fn, int bsz, size_t sh, unsigned flags);
cudaError_t cudaFuncGetAttributes(void *attr, const void *fn);
cudaError_t cudaFuncSetAttribute(const void *fn, int attr, int val);

/* ---- Memory ---- */

cudaError_t cudaMalloc(void **out, size_t n);
cudaError_t cudaFree(void *p);
cudaError_t cudaMallocHost(void **out, size_t n);
cudaError_t cudaFreeHost(void *p);
cudaError_t cudaHostAlloc(void **out, size_t n, unsigned flags);
cudaError_t cudaMallocManaged(void **out, size_t n, unsigned flags);
cudaError_t cudaHostRegister(void *p, size_t n, unsigned flags);
cudaError_t cudaHostUnregister(void *p);
cudaError_t cudaHostGetDevicePointer(void **out, void *p, unsigned flags);
cudaError_t cudaMemGetInfo(size_t *freeb, size_t *total);

/* ---- Transfer ---- */

cudaError_t cudaMemcpy(void *dst, const void *src, size_t n, int kind);
cudaError_t cudaMemcpyAsync(void *dst, const void *src, size_t n, int kind,
                            cudaStream_t s);
cudaError_t cudaMemcpy2DAsync(void *dst, size_t dp, const void *src,
                              size_t sp, size_t w, size_t h, int kind,
                              cudaStream_t s);
cudaError_t cudaMemcpyPeerAsync(void *dst, int dd, const void *src, int sd,
                                size_t n, cudaStream_t s);
cudaError_t cudaMemset(void *p, int v, size_t n);
cudaError_t cudaMemsetAsync(void *p, int v, size_t n, cudaStream_t s);

/* ---- Stream ---- */

cudaError_t cudaStreamCreateWithFlags(cudaStream_t *out, unsigned flags);
cudaError_t cudaStreamDestroy(cudaStream_t s);
cudaError_t cudaStreamSynchronize(cudaStream_t s);
cudaError_t cudaStreamWaitEvent(cudaStream_t s, cudaEvent_t e,
                                unsigned flags);
cudaError_t cudaStreamIsCapturing(cudaStream_t s, int *out);

/* ---- Event ---- */

cudaError_t cudaEventCreateWithFlags(cudaEvent_t *out, unsigned flags);
cudaError_t cudaEventDestroy(cudaEvent_t e);
cudaError_t cudaEventRecord(cudaEvent_t e, cudaStream_t s);
cudaError_t cudaEventSynchronize(cudaEvent_t e);

/* ---- Device ---- */

cudaError_t cudaGetDevice(int *out);
cudaError_t cudaSetDevice(int dev);
cudaError_t cudaGetDeviceCount(int *out);
cudaError_t cudaGetDeviceProperties_v2(void *prop, int dev);
cudaError_t cudaDeviceGetAttribute(int *out, int attr, int dev);
cudaError_t cudaDeviceGetPCIBusId(char *buf, int len, int dev);
cudaError_t cudaDeviceSynchronize(void);
cudaError_t cudaSetDeviceFlags(unsigned flags);
cudaError_t cudaDeviceCanAccessPeer(int *out, int dev, int peer);
cudaError_t cudaDeviceEnablePeerAccess(int peer, unsigned flags);

/* ---- Error ---- */

cudaError_t cudaGetLastError(void);
cudaError_t cudaPeekAtLastError(void);
const char *cudaGetErrorString(cudaError_t e);

#endif /* LT_CRT_H */
