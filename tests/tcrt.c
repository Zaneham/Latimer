/*
 * tcrt.c — the CUDA runtime entry points and the fatbin they arrive in.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_crt.h"
#include "lt_dev.h"
#include "lt_ent.h"
#include "lt_fat.h"
#include "lt_why.h"
#include <string.h>

#define T_FAT  8192u
#define T_HDR  96u

static unsigned char FAT[T_FAT];
static unsigned char PROP[2048];

static const char VADD[] =
    ".version 8.0\n"
    ".target sm_89\n"
    ".address_size 64\n"
    ".entry vector_add (\n"
    "\t.param .u64 pa,\n"
    "\t.param .u64 pb,\n"
    "\t.param .u64 pc,\n"
    "\t.param .u32 pn\n"
    ")\n"
    "{\n"
    "\t.reg .u32 %r<4>;\n"
    "\t.reg .u64 %rd<9>;\n"
    "\t.reg .f32 %f<5>;\n"
    "$BB0:\n"
    "\tld.param.u64 %rd1, [pa];\n"
    "\tld.param.u64 %rd2, [pb];\n"
    "\tld.param.u64 %rd3, [pc];\n"
    "\tmov.u32 %r1, %tid.x;\n"
    "\tcvt.u64.u32 %rd4, %r1;\n"
    "\tmad.lo.u64 %rd5, %rd4, 4, %rd1;\n"
    "\tld.global.f32 %f1, [%rd5];\n"
    "\tmad.lo.u64 %rd6, %rd4, 4, %rd2;\n"
    "\tld.global.f32 %f2, [%rd6];\n"
    "\tadd.rn.f32 %f3, %f1, %f2;\n"
    "\tmad.lo.u64 %rd7, %rd4, 4, %rd3;\n"
    "\tst.global.f32 [%rd7], %f3;\n"
    "\texit;\n"
    "}\n";

static void p16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v & 0xffu);
    p[1] = (unsigned char)((v >> 8) & 0xffu);
}

static void p32(unsigned char *p, unsigned v)
{
    p16(p, v & 0xffffu);
    p16(p + 2, (v >> 16) & 0xffffu);
}

static void p64(unsigned char *p, unsigned long long v)
{
    p32(p, (unsigned)(v & 0xffffffffu));
    p32(p + 4, (unsigned)((v >> 32) & 0xffffffffu));
}

static unsigned entb(unsigned at, const void *txt, unsigned n, unsigned kind,
                     unsigned sm)
{
    unsigned pad = (n + 8u) & ~7u;

    p16(FAT + at, kind);
    p16(FAT + at + 2, 0x0101u);
    p32(FAT + at + 4, 80u);
    p64(FAT + at + 8, pad);
    p32(FAT + at + 16, n);
    p16(FAT + at + 26, 8u);
    p32(FAT + at + 28, sm);
    p64(FAT + at + 56, n);
    memcpy(FAT + at + 80u, txt, n);
    return at + 80u + pad;
}

static unsigned ent(unsigned at, const char *txt, unsigned kind, unsigned sm)
{
    return entb(at, txt, (unsigned)strlen(txt) + 1u, kind, sm);
}

static unsigned build(const char *txt, unsigned kind, unsigned sm)
{
    unsigned e;

    memset(FAT, 0, sizeof FAT);
    p32(FAT, 0xba55ed50u);
    p16(FAT + 4, 1u);
    p16(FAT + 6, 16u);
    e = ent(16u, txt, kind, sm);
    p64(FAT + 8, e - 16u);
    return e;
}

static unsigned build2(const char *txt, unsigned k1, unsigned s1,
                       unsigned k2, unsigned s2)
{
    unsigned e = ent(build(txt, k1, s1), txt, k2, s2);

    p64(FAT + 8, e - 16u);
    return e;
}

/* ---- The container ---- */

static void crt01(void)
{
    lt_fent_t e;
    uint32_t  n = 0u, sz = 0u;

    CHNE(build(VADD, LT_FK_PTX, 89u), 0u);
    CHEQI(lt_fsize(FAT, &sz), LT_OK);
    CHEQI(lt_fnum(FAT, &n), LT_OK);
    CHEQI(n, 1u);
    CHEQI(lt_fget(FAT, 0u, &e), LT_OK);
    CHEQI(e.kind, LT_FK_PTX);
    CHEQI(e.arch, 89u);
    CHEQI(e.comp, LT_FC_NONE);
    CHEQI(e.len, (uint32_t)strlen(VADD) + 1u);
    CHECK(e.img != NULL);
    CHSUB((const char *)e.img, ".entry vector_add");
    PASS();
}
TH_REG("crt", 1, "a fatbin holding one PTX entry parses", crt01)

static void crt02(void)
{
    lt_fent_t e;
    uint32_t  n = 0u;

    (void)build(VADD, LT_FK_PTX, 89u);
    FAT[0] = 0x00u;
    CHEQI(lt_fnum(FAT, &n), LT_EBAD);

    (void)build(VADD, LT_FK_PTX, 89u);
    p16(FAT + 6, 8u);
    CHEQI(lt_fnum(FAT, &n), LT_EBAD);

    (void)build(VADD, LT_FK_PTX, 89u);
    p64(FAT + 8, 0xffffffffull);
    CHEQI(lt_fnum(FAT, &n), LT_EBAD);

    (void)build(VADD, LT_FK_PTX, 89u);
    p32(FAT + 20, 8u);
    CHEQI(lt_fget(FAT, 0u, &e), LT_EBAD);

    (void)build(VADD, LT_FK_PTX, 89u);
    p64(FAT + 24, 0xfffful);
    CHEQI(lt_fget(FAT, 0u, &e), LT_EBAD);
    PASS();
}
TH_REG("crt", 2, "a malformed fatbin refuses rather than reads past", crt02)

static void crt03(void)
{
    lt_fent_t e;

    uint32_t got = 0u;

    (void)build(VADD, LT_FK_PTX, 89u);
    p32(FAT + 56, 0x8041u);
    CHEQI(lt_fget(FAT, 0u, &e), LT_OK);
    CHEQI(e.comp, LT_FC_ZSTD);
    lt_wclr();
    CHEQI(lt_fdec(&e, FAT + 4096u, 2048u, &got), LT_EBAD);
    CHNE(lt_wn(), 0u);
    CHSTR(lt_wname(lt_wat(0)->code), "zmag");

    (void)build(VADD, LT_FK_PTX, 89u);
    p32(FAT + 56, 0x2041u);
    CHEQI(lt_fget(FAT, 0u, &e), LT_OK);
    CHEQI(e.comp, LT_FC_LZ4);
    PASS();
}
TH_REG("crt", 3, "the entry flags say which scheme the payload is in", crt03)

static void crt04(void)
{
    lt_fent_t e;

    (void)build(VADD, LT_FK_CUB, 90u);
    lt_wclr();
    CHEQI(lt_fpick(FAT, LT_CU_SM, 0u, &e), LT_EHOLE);
    CHSTR(lt_wname(lt_wat(0)->code), "fnoent");

    (void)build(VADD, LT_FK_PTX, 50u);
    CHEQI(lt_fpick(FAT, LT_CU_SM, 0u, &e), LT_OK);
    CHEQI(e.arch, 50u);
    PASS();
}
TH_REG("crt", 4, "an entry newer than the device is not chosen", crt04)


/* ---- Registration and launch ---- */

static const char STUB[1];

static void **reg(void)
{
    static struct { int m; int v; const void *d; void *f; } w;
    void **h;

    w.m = LT_FW_MAGIC; w.v = 1; w.d = FAT; w.f = NULL;
    (void)build(VADD, LT_FK_PTX, 89u);
    h = __cudaRegisterFatBinary(&w);
    if (h != NULL) {
        __cudaRegisterFunction(h, STUB, NULL, "vector_add", -1,
                               NULL, NULL, NULL, NULL, NULL);
        __cudaRegisterFatBinaryEnd(h);
    }
    return h;
}

static void crt05(void)
{
    float   a[8], b[8], c[8];
    void   *da = NULL, *db = NULL, *dc = NULL, *args[4];
    void  **h;
    dim3    g, blk;
    unsigned n = 8u;

    h = reg();
    CHNE(h, NULL);
    for (unsigned i = 0; i < n; i++) {
        a[i] = (float)i; b[i] = 0.5f * (float)i; c[i] = -1.0f;
    }
    CHEQI(cudaMalloc(&da, sizeof a), cudaSuccess);
    CHEQI(cudaMalloc(&db, sizeof b), cudaSuccess);
    CHEQI(cudaMalloc(&dc, sizeof c), cudaSuccess);
    CHEQI(cudaMemsetAsync(dc, 0, sizeof c, NULL), cudaSuccess);
    CHEQI(cudaMemcpyAsync(da, a, sizeof a, cudaMemcpyHostToDevice, NULL),
          cudaSuccess);
    CHEQI(cudaMemcpyAsync(db, b, sizeof b, cudaMemcpyHostToDevice, NULL),
          cudaSuccess);

    args[0] = &da; args[1] = &db; args[2] = &dc; args[3] = &n;
    g.x = 1u; g.y = 1u; g.z = 1u;
    blk.x = n; blk.y = 1u; blk.z = 1u;
    CHEQI(cudaLaunchKernel(STUB, g, blk, args, 0u, NULL), cudaSuccess);
    CHEQI(cudaStreamSynchronize(NULL), cudaSuccess);
    CHEQI(cudaMemcpyAsync(c, dc, sizeof c, cudaMemcpyDeviceToHost, NULL),
          cudaSuccess);
    for (unsigned i = 0; i < n; i++) CHECK(c[i] == a[i] + b[i]);
    __cudaUnregisterFatBinary(h);
    PASS();
}
TH_REG("crt", 5, "a stub registered against a fatbin launches and adds",
       crt05)

static void crt06(void)
{
    void **h;
    dim3   g, b;
    int    occ = 0;

    h = reg();
    CHNE(h, NULL);
    g.x = 1u; g.y = 1u; g.z = 1u;
    b.x = 4u; b.y = 1u; b.z = 1u;
    lt_wclr();
    CHEQI(cudaLaunchKernel((const void *)&FAT[0], g, b, NULL, 0u, NULL),
          cudaErrorInvalidDeviceFunction);
    CHSTR(lt_wname(lt_wat(0)->code), "cnostub");
    CHEQI(cudaGetLastError(), cudaErrorInvalidDeviceFunction);
    CHEQI(cudaGetLastError(), cudaSuccess);

    CHEQI(cudaOccupancyMaxActiveBlocksPerMultiprocessorWithFlags(
              &occ, STUB, 32, 0u, 0u), cudaSuccess);
    CHEQI(occ, 1);
    CHEQI(cudaOccupancyMaxActiveBlocksPerMultiprocessorWithFlags(
              &occ, STUB, 1 << 20, 0u, 0u), cudaSuccess);
    CHEQI(occ, 0);
    PASS();
}
TH_REG("crt", 6, "a launch through an unregistered stub refuses by name",
       crt06)

static void crt07(void)
{
    dim3   g, b;
    size_t sh = 0u;
    void  *st = &sh;

    g.x = 3u; g.y = 4u; g.z = 5u;
    b.x = 6u; b.y = 7u; b.z = 8u;
    CHEQI(__cudaPushCallConfiguration(g, b, 128u, st), 0u);
    memset(&g, 0, sizeof g);
    memset(&b, 0, sizeof b);
    st = NULL;
    CHEQI(__cudaPopCallConfiguration(&g, &b, &sh, &st), cudaSuccess);
    CHEQI(g.x, 3u); CHEQI(g.z, 5u);
    CHEQI(b.x, 6u); CHEQI(b.z, 8u);
    CHEQI(sh, 128u);
    CHEQ(st, (void *)&sh);
    lt_wclr();
    CHEQI(__cudaPopCallConfiguration(&g, &b, &sh, &st),
          cudaErrorInvalidConfiguration);
    CHSTR(lt_wname(lt_wat(0)->code), "cnocfg");
    PASS();
}
TH_REG("crt", 7, "a call configuration comes back the way it went in", crt07)

/* ---- Memory, streams and events ---- */

static void crt08(void)
{
    void  *p = NULL, *hp = NULL, *dp = NULL;
    size_t fr = 0u, tot = 0u;
    unsigned char src[64], dst[64];

    CHEQI(cudaMalloc(&p, 256u), cudaSuccess);
    CHNE(p, NULL);
    CHEQI(cudaMemset(p, 0x5a, 256u), cudaSuccess);
    CHEQI(((const unsigned char *)p)[255], 0x5au);
    CHEQI(cudaFree(p), cudaSuccess);
    CHEQI(cudaMallocHost(&hp, 128u), cudaSuccess);
    CHEQI(cudaHostRegister(hp, 128u, 0u), cudaSuccess);
    CHEQI(cudaHostGetDevicePointer(&dp, hp, 0u), cudaSuccess);
    CHEQ(dp, hp);
    CHEQI(cudaHostUnregister(hp), cudaSuccess);
    CHEQI(cudaFreeHost(hp), cudaSuccess);
    CHEQI(cudaMallocManaged(&p, 64u, 1u), cudaSuccess);
    CHEQI(cudaMemGetInfo(&fr, &tot), cudaSuccess);
    CHECK(fr <= tot);

    memset(src, 0x11, sizeof src);
    memset(dst, 0, sizeof dst);
    CHEQI(cudaMemcpy2DAsync(dst, 8u, src, 8u, 4u, 8u, cudaMemcpyDefault,
                            NULL), cudaSuccess);
    CHEQI(dst[3], 0x11u);
    CHEQI(dst[4], 0x00u);
    CHEQI(cudaMemcpyPeerAsync(dst, 1, src, 0, 8u, NULL),
          cudaErrorInvalidDevice);
    PASS();
}
TH_REG("crt", 8, "the allocators and the strided copy", crt08)

static void crt09(void)
{
    void *s = NULL, *e = NULL;
    int   cap = 7;

    CHEQI(cudaStreamCreateWithFlags(&s, 0u), cudaSuccess);
    CHNE(s, NULL);
    CHEQI(cudaEventCreateWithFlags(&e, 0u), cudaSuccess);
    CHNE(e, NULL);
    CHEQI(cudaEventRecord(e, s), cudaSuccess);
    CHEQI(cudaEventSynchronize(e), cudaSuccess);
    CHEQI(cudaStreamWaitEvent(s, e, 0u), cudaSuccess);
    CHEQI(cudaStreamIsCapturing(s, &cap), cudaSuccess);
    CHEQI(cap, cudaStreamCaptureStatusNone);
    CHEQI(cudaStreamSynchronize(s), cudaSuccess);
    CHEQI(cudaEventDestroy(e), cudaSuccess);
    CHEQI(cudaStreamDestroy(s), cudaSuccess);
    CHEQI(cudaStreamSynchronize((void *)&cap),
          cudaErrorInvalidResourceHandle);
    PASS();
}
TH_REG("crt", 9, "streams and events, and nothing is ever capturing", crt09)

/* ---- The device ---- */

static void crt10(void)
{
    int  n = 0, v = 0, d = 9;
    char bus[32];

    CHEQI(cudaGetDeviceCount(&n), cudaSuccess);
    CHEQI(n, 1);
    CHEQI(cudaSetDevice(0), cudaSuccess);
    CHEQI(cudaSetDevice(1), cudaErrorInvalidDevice);
    CHEQI(cudaGetDevice(&d), cudaSuccess);
    CHEQI(d, 0);
    CHEQI(cudaDeviceGetAttribute(&v, 10, 0), cudaSuccess);
    CHEQI(v, LT_CU_WAVE);
    CHEQI(cudaDeviceGetAttribute(&v, 4242, 0), cudaErrorInvalidValue);
    CHEQI(cudaDeviceGetPCIBusId(bus, (int)sizeof bus, 0), cudaSuccess);
    CHSUB(bus, "0000:00:00.0");
    CHEQI(cudaDeviceSynchronize(), cudaSuccess);
    CHEQI(cudaSetDeviceFlags(0u), cudaSuccess);
    CHEQI(cudaDeviceCanAccessPeer(&v, 0, 0), cudaSuccess);
    CHEQI(v, 0);
    lt_wclr();
    CHEQI(cudaDeviceEnablePeerAccess(1, 0u), cudaErrorInvalidDevice);
    CHSTR(lt_wname(lt_wat(0)->code), "cnopeer");
    PASS();
}
TH_REG("crt", 10, "the device questions a runtime asks first", crt10)

static void crt11(void)
{
    int      maj = 0, min = 0, warp = 0, thr = 0;
    uint64_t tot = 0u;

    CHEQI(cudaGetDeviceProperties_v2(PROP, 0), cudaSuccess);
    CHEQI(cudaGetDeviceProperties_v2(PROP, 1), cudaErrorInvalidDevice);
    CHSUB((const char *)PROP, "Latimer");
    memcpy(&maj,  PROP + LT_CP_MAJOR,  sizeof maj);
    memcpy(&min,  PROP + LT_CP_MINOR,  sizeof min);
    memcpy(&warp, PROP + LT_CP_WARP,   sizeof warp);
    memcpy(&thr,  PROP + LT_CP_MAXTHR, sizeof thr);
    memcpy(&tot,  PROP + LT_CP_TOTAL,  sizeof tot);
    CHEQI(maj, 8);
    CHEQI(min, 9);
    CHEQI(warp, LT_CU_WAVE);
    CHEQI(thr, LT_MAX_DBLK);
    CHNE(tot, 0u);
    memcpy(&thr, PROP + LT_CP_BDIM, sizeof thr);
    CHEQI(thr, LT_MAX_DBLK);
    PASS();
}
TH_REG("crt", 11, "cudaDeviceProp is written where the probe found it",
       crt11)

static void crt12(void)
{
    CHSTR(cudaGetErrorString(cudaSuccess), "no error");
    CHSTR(cudaGetErrorString(cudaErrorNotSupported), "operation not supported");
    CHSTR(cudaGetErrorString(4242), "unrecognized error code");
    CHEQI(cudaPeekAtLastError(), cudaSuccess);
    CHEQI(cudaMalloc(NULL, 8u), cudaErrorInvalidValue);
    CHEQI(cudaPeekAtLastError(), cudaErrorInvalidValue);
    CHEQI(cudaGetLastError(), cudaErrorInvalidValue);
    CHEQI(cudaPeekAtLastError(), cudaSuccess);
    PASS();
}
TH_REG("crt", 12, "the last error sticks until it is read", crt12)

/* ---- What refuses by name ---- */

static void crt13(void)
{
    static const char *const HOLE[] = {
        "cudaLaunchKernelExC", "cudaLaunchCooperativeKernel",
        "cudaStreamBeginCapture", "cudaStreamEndCapture",
        "cudaGraphInstantiate", "cudaGraphLaunch", "cudaGraphExecUpdate",
        "cudaGraphExecDestroy", "cudaGraphDestroy"
    };
    static const char *const REAL[] = {
        "__cudaRegisterFatBinary", "__cudaRegisterFunction",
        "cudaLaunchKernel", "cudaMalloc", "cudaMemcpyAsync",
        "cudaStreamIsCapturing", "cudaGetDeviceProperties_v2",
        "cudaGetErrorString", "cudaFuncGetAttributes", "cudaFuncSetAttribute"
    };
    uint32_t n = (uint32_t)(sizeof HOLE / sizeof HOLE[0]);
    uint32_t m = (uint32_t)(sizeof REAL / sizeof REAL[0]);

    for (uint32_t i = 0; i < n; i++) {
        int id = lt_efnd(HOLE[i]);

        CHECK(id >= 0);
        CHEQI(lt_eapi((uint32_t)id), LT_A_CRT);
        CHEQI(lt_esta((uint32_t)id), LT_E_STUB);
    }
    for (uint32_t i = 0; i < m; i++) {
        int id = lt_efnd(REAL[i]);

        CHECK(id >= 0);
        CHEQI(lt_eapi((uint32_t)id), LT_A_CRT);
        CHEQI(lt_esta((uint32_t)id), LT_E_LIVE);
    }
    PASS();
}
TH_REG("crt", 13, "the nine ggml needs that are not built refuse by name",
       crt13)

static void crt14(void)
{
    uint32_t live = 0u, all = lt_en();

    for (uint32_t i = 0; i < all; i++)
        if (lt_eapi(i) == LT_A_CRT && lt_esta(i) == LT_E_LIVE) live++;
    CHEQI(live, 48u);
    PASS();
}
TH_REG("crt", 14, "forty-eight of cudart's names have something behind them",
       crt14)

static void crt15(void)
{
    lt_fent_t e;
    uint32_t  n = 0u;

    CHNE(build2(VADD, LT_FK_PTX, 89u, LT_FK_CUB, 75u), 0u);
    CHEQI(lt_fnum(FAT, &n), LT_OK);
    CHEQI(n, 2u);

    CHEQI(lt_fpick(FAT, LT_CU_SM, 0u, &e), LT_OK);
    CHEQI(e.kind, LT_FK_CUB);
    CHEQI(e.arch, 75u);

    CHEQI(lt_fpick(FAT, LT_CU_SM, LT_FK_PTX, &e), LT_OK);
    CHEQI(e.kind, LT_FK_PTX);
    CHEQI(e.arch, 89u);

    lt_wclr();
    CHEQI(lt_fpick(FAT, 50u, LT_FK_CUB, &e), LT_EHOLE);
    CHSTR(lt_wname(lt_wat(0)->code), "fnoent");
    PASS();
}
TH_REG("crt", 15, "a cubin is preferred, and either kind can be asked for",
       crt15)

/* ---- What a function says about itself ---- */

static unsigned char CUB[4096];
static unsigned char FA[80];

static unsigned cubin(void)
{
    FILE  *f = fopen("tests/kernels/tri_vadd.cubin", "rb");
    size_t n;

    if (f == NULL) return 0u;
    n = fread(CUB, 1u, sizeof CUB, f);
    fclose(f);
    return (n < sizeof CUB) ? (unsigned)n : 0u;
}

static int fword(unsigned o)
{
    int v;

    memcpy(&v, FA + o, sizeof v);
    return v;
}

static void crt16(void)
{
    static const int WANT[LT_FA_N] = { 1024, 0, 0, 0, 12, 89, 89, 0, 49152,
                                       -1 };
    unsigned n = cubin();
    void    *mod = NULL, *fn = NULL;
    int      v = 0, dev = 0;

    if (n == 0u) SKIP("no tri_vadd.cubin here");
    CHEQI(cudaGetDevice(&dev), cudaSuccess);
    CHEQI(cuModuleLoadData(&mod, CUB), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&fn, mod, "vector_add"), CUDA_SUCCESS);
    for (int a = 0; a < LT_FA_N; a++) {
        CHEQI(cuFuncGetAttribute(&v, a, fn), CUDA_SUCCESS);
        CHEQI(v, WANT[a]);
    }
    CHEQI(cuFuncGetAttribute(&v, LT_FA_N, fn), CUDA_ERROR_NOT_SUPPORTED);

    CHEQI(cuFuncSetAttribute(fn, 8, 65536), CUDA_SUCCESS);
    CHEQI(cuFuncGetAttribute(&v, 8, fn), CUDA_SUCCESS);
    CHEQI(v, 65536);
    CHEQI(cuFuncSetAttribute(fn, 8, LT_CU_SHOPT), CUDA_SUCCESS);
    CHEQI(cuFuncSetAttribute(fn, 8, LT_CU_SHOPT + 1), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuFuncSetAttribute(fn, 8, -1), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuFuncSetAttribute(fn, 9, 100), CUDA_SUCCESS);
    CHEQI(cuFuncSetAttribute(fn, 9, -1), CUDA_SUCCESS);
    CHEQI(cuFuncSetAttribute(fn, 9, 101), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuFuncSetAttribute(fn, 9, -2), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuFuncSetAttribute(fn, 0, 0), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuFuncSetAttribute(fn, 11, 0), CUDA_ERROR_NOT_SUPPORTED);
    CHEQI(cuModuleUnload(mod), CUDA_SUCCESS);
    PASS();
}
TH_REG("crt", 16, "a cubin's kernel answers every attribute the card's driver gives for the same file",
       crt16)

static void **regc(unsigned n)
{
    static struct { int m; int v; const void *d; void *f; } w;
    void   **h;
    unsigned e;

    memset(FAT, 0, sizeof FAT);
    p32(FAT, 0xba55ed50u);
    p16(FAT + 4, 1u);
    p16(FAT + 6, 16u);
    e = entb(16u, CUB, n, LT_FK_CUB, 89u);
    p64(FAT + 8, e - 16u);
    w.m = LT_FW_MAGIC; w.v = 1; w.d = FAT; w.f = NULL;
    h = __cudaRegisterFatBinary(&w);
    if (h != NULL) {
        __cudaRegisterFunction(h, STUB, NULL, "vector_add", -1,
                               NULL, NULL, NULL, NULL, NULL);
        __cudaRegisterFatBinaryEnd(h);
    }
    return h;
}

static void crt17(void)
{
    unsigned n = cubin();
    void   **h;

    if (n == 0u) SKIP("no tri_vadd.cubin here");
    h = regc(n);
    CHNE(h, NULL);
    memset(FA, 0xAA, sizeof FA);
    CHEQI(cudaFuncGetAttributes(FA, STUB), cudaSuccess);
    CHEQI(fword(0u), 0);
    CHEQI(fword(4u), 0);
    CHEQI(fword(8u), 0);
    CHEQI(fword(16u), 0);
    CHEQI(fword(24u), 1024);
    CHEQI(fword(28u), 12);
    CHEQI(fword(32u), 89);
    CHEQI(fword(36u), 89);
    CHEQI(fword(40u), 0);
    CHEQI(fword(44u), 49152);
    CHEQI(fword(48u), -1);
    for (unsigned o = 52u; o < LT_FA_SIZE; o += 4u) CHEQI(fword(o), 0);
    CHEQI(FA[LT_FA_SIZE], 0xAAu);

    CHEQI(cudaFuncSetAttribute(STUB, 8, 70000), cudaSuccess);
    CHEQI(cudaFuncGetAttributes(FA, STUB), cudaSuccess);
    CHEQI(fword(44u), 70000);
    CHEQI(cudaFuncSetAttribute(STUB, 8, -1), cudaErrorInvalidValue);
    CHEQI(cudaFuncSetAttribute(STUB, 3, 0), cudaErrorInvalidValue);
    CHEQI(cudaGetLastError(), cudaErrorInvalidValue);
    CHEQI(cudaFuncGetAttributes(FA, &FAT[0]), cudaErrorInvalidDeviceFunction);
    CHEQI(cudaFuncGetAttributes(NULL, STUB), cudaErrorInvalidValue);
    (void)cudaGetLastError();
    __cudaUnregisterFatBinary(h);
    PASS();
}
TH_REG("crt", 17, "cudaFuncAttributes is written where the probe found it",
       crt17)

static void crt18(void)
{
    void **h = reg();

    CHNE(h, NULL);
    memset(FA, 0xAA, sizeof FA);
    CHEQI(cudaFuncGetAttributes(FA, STUB), cudaErrorNotSupported);
    lt_wclr();
    CHEQI(cudaFuncGetAttributes(FA, STUB), cudaErrorNotSupported);
    CHSTR(lt_wname(lt_wat(0)->code), "nokdesc");
    CHEQI(lt_wat(0)->a, 2u);
    CHEQI(FA[0], 0xAAu);
    CHEQI(cudaFuncSetAttribute(STUB, 8, 4096), cudaSuccess);
    (void)cudaGetLastError();
    __cudaUnregisterFatBinary(h);
    PASS();
}
TH_REG("crt", 18, "a PTX kernel states no register count, so the whole struct refuses and says which word",
       crt18)
