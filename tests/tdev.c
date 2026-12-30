/*
 * tdev.c — the virtual device.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"
#include "lt_dev.h"
#include "lt_ent.h"
#include "lt_why.h"
#include "vmm_ids.h"
#include <stddef.h>
#include <string.h>

static const char SAXPY[] =
    ".version 8.0\n"
    ".target sm_89\n"
    ".address_size 64\n"
    ".entry saxpy (\n"
    "\t.param .u64 px,\n"
    "\t.param .u64 py,\n"
    "\t.param .f32 a\n"
    ")\n"
    "{\n"
    "\t.reg .u32 %r<4>;\n"
    "\t.reg .u64 %rd<9>;\n"
    "\t.reg .f32 %f<5>;\n"
    "$BB0:\n"
    "\tld.param.u64 %rd1, [px];\n"
    "\tld.param.u64 %rd2, [py];\n"
    "\tld.param.f32 %f4, [a];\n"
    "\tmov.u32 %r1, %ctaid.x;\n"
    "\tmov.u32 %r2, %ntid.x;\n"
    "\tmul.lo.u32 %r3, %r1, %r2;\n"
    "\tmov.u32 %r1, %tid.x;\n"
    "\tadd.u32 %r3, %r3, %r1;\n"
    "\tcvt.u64.u32 %rd3, %r3;\n"
    "\tmad.lo.u64 %rd4, %rd3, 4, %rd1;\n"
    "\tld.global.f32 %f1, [%rd4];\n"
    "\tmad.lo.u64 %rd5, %rd3, 4, %rd2;\n"
    "\tld.global.f32 %f2, [%rd5];\n"
    "\tmul.rn.f32 %f3, %f1, %f4;\n"
    "\tadd.rn.f32 %f3, %f3, %f2;\n"
    "\tst.global.f32 [%rd5], %f3;\n"
    "\texit;\n"
    "}\n";

static void *CTX, *MOD, *FN;
static CUdevice DEV;

static void dev01(void)
{
    char n[64];
    int  v = 0;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuDeviceGet(&DEV, 0), CUDA_SUCCESS);
    CHEQI(cuDeviceGetName(n, (int)sizeof n, DEV), CUDA_SUCCESS);
    CHSUB(n, "Latimer");
    CHEQI(cuDeviceGetAttribute(&v, 75, DEV), CUDA_SUCCESS);
    CHNE(v, 0);
    CHEQI(cuDeviceGetAttribute(&v, 4242, DEV), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuCtxCreate_v2(&CTX, 0u, DEV), CUDA_SUCCESS);
    PASS();
}
TH_REG("dev", 1, "a device that says what it is", dev01)

static void dev02(void)
{
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&MOD, SAXPY), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&FN, MOD, "saxpy"), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&FN, MOD, "nosuch"), CUDA_ERROR_NOT_FOUND);
    CHEQI(cuModuleLoadData(&MOD, "not ptx at all"), CUDA_ERROR_INVALID_IMAGE);
    PASS();
}
TH_REG("dev", 2, "a module loads and names its kernel", dev02)

static int host(void)
{
#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__) || defined(__riscv)
    return 1;
#else
    return 0;
#endif
}

static void dev03(void)
{
    static float hx[16], hy[16];
    CUdeviceptr dx = 0, dy = 0;
    float a = 2.5f;
    void *args[3];

    if (!host()) SKIP("no native back end on this host");
    for (int i = 0; i < 16; i++) { hx[i] = (float)i; hy[i] = 1.0f; }

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&MOD, SAXPY), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&FN, MOD, "saxpy"), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&dx, sizeof hx), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&dy, sizeof hy), CUDA_SUCCESS);
    CHEQI(cuMemcpyHtoD_v2(dx, hx, sizeof hx), CUDA_SUCCESS);
    CHEQI(cuMemcpyHtoD_v2(dy, hy, sizeof hy), CUDA_SUCCESS);

    args[0] = &dx; args[1] = &dy; args[2] = &a;
    CHEQI(cuLaunchKernel(FN, 4u, 1u, 1u, 4u, 1u, 1u, 0u, NULL, args, NULL),
          CUDA_SUCCESS);
    CHEQI(cuCtxSynchronize(), CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(hy, dy, sizeof hy), CUDA_SUCCESS);

    for (int i = 0; i < 16; i++) {
        float want = 2.5f * (float)i + 1.0f;
        float d = hy[i] - want;
        CHECK((d < 0.0f ? -d : d) < 1e-4f);
    }
    CHNE(lt_dused(), 0u);
    PASS();
}
TH_REG("dev", 3, "four blocks of four lanes compute a saxpy", dev03)

static void dev04(void)
{
    void *m = NULL, *f = NULL;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuLaunchKernel(NULL, 1u, 1u, 1u, 1u, 1u, 1u, 0u, NULL, NULL, NULL),
          CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuModuleLoadData(&m, SAXPY), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "saxpy"), CUDA_SUCCESS);
    CHEQI(cuLaunchKernel(f, 0u, 1u, 1u, 4u, 1u, 1u, 0u, NULL, NULL, NULL),
          CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuModuleUnload(m), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "saxpy"), CUDA_ERROR_INVALID_VALUE);
    PASS();
}
TH_REG("dev", 4, "a bad launch is refused rather than attempted", dev04)

static const char RSUM[] =
    ".version 8.0\n"
    ".target sm_89\n"
    ".address_size 64\n"
    ".entry rsum (\n"
    "\t.param .u64 pin,\n"
    "\t.param .u64 pout\n"
    ")\n"
    "{\n"
    "\t.reg .u32 %r<9>;\n"
    "\t.reg .u64 %rd<12>;\n"
    "\t.reg .pred %p<2>;\n"
    "\t.shared .align 4 .b8 shmem[16];\n"
    "$BB0:\n"
    "\tld.param.u64 %rd1, [pin];\n"
    "\tld.param.u64 %rd2, [pout];\n"
    "\tmov.u64 %rd3, 0;\n"
    "\tmov.u32 %r1, %tid.x;\n"
    "\tmov.u32 %r2, %ctaid.x;\n"
    "\tmov.u32 %r3, %ntid.x;\n"
    "\tmul.lo.u32 %r4, %r2, %r3;\n"
    "\tadd.u32 %r5, %r4, %r1;\n"
    "\tcvt.u64.u32 %rd4, %r5;\n"
    "\tmad.lo.u64 %rd5, %rd4, 4, %rd1;\n"
    "\tld.global.u32 %r6, [%rd5];\n"
    "\tcvt.u64.u32 %rd6, %r1;\n"
    "\tmad.lo.u64 %rd7, %rd6, 4, %rd3;\n"
    "\tst.shared.u32 [%rd7], %r6;\n"
    "\tbar.sync 0;\n"
    "\tsetp.ne.u32 %p1, %r1, 0;\n"
    "\t@%p1 bra $END;\n"
    "\tld.shared.u32 %r7, [%rd3];\n"
    "\tld.shared.u32 %r8, [%rd3+4];\n"
    "\tadd.u32 %r7, %r7, %r8;\n"
    "\tld.shared.u32 %r8, [%rd3+8];\n"
    "\tadd.u32 %r7, %r7, %r8;\n"
    "\tld.shared.u32 %r8, [%rd3+12];\n"
    "\tadd.u32 %r7, %r7, %r8;\n"
    "\tcvt.u64.u32 %rd8, %r2;\n"
    "\tmad.lo.u64 %rd9, %rd8, 4, %rd2;\n"
    "\tst.global.u32 [%rd9], %r7;\n"
    "$END:\n"
    "\texit;\n"
    "}\n";

static void dev05(void)
{
    static int32_t in[8]  = { 1, 2, 3, 4, 100, 200, 300, 400 };
    static int32_t out[2] = { -1, -1 };
    CUdeviceptr di = 0, dout = 0;
    void *m = NULL, *f = NULL;
    void *args[2];

    if (!host()) SKIP("no native back end on this host");
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&m, RSUM), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "rsum"), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&di, sizeof in), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&dout, sizeof out), CUDA_SUCCESS);
    CHEQI(cuMemcpyHtoD_v2(di, in, sizeof in), CUDA_SUCCESS);
    CHEQI(cuMemcpyHtoD_v2(dout, out, sizeof out), CUDA_SUCCESS);

    args[0] = &di;
    args[1] = &dout;
    CHEQI(cuLaunchKernel(f, 2u, 1u, 1u, 4u, 1u, 1u, 0u, NULL, args, NULL),
          CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(out, dout, sizeof out), CUDA_SUCCESS);

    CHEQI(out[0], 10);
    CHEQI(out[1], 1000);
    PASS();
}
TH_REG("dev", 5, "a shared reduction crosses a barrier in every block", dev05)

static void dev06(void)
{
    void *m = NULL, *f = NULL;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&m, RSUM), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "rsum"), CUDA_SUCCESS);
    CHEQI(cuLaunchKernel(f, 1u, 1u, 1u, 4u, 2u, 1u, 0u, NULL, NULL, NULL),
          CUDA_ERROR_INVALID_VALUE);
    PASS();
}
TH_REG("dev", 6, "a 2-D block is refused rather than a third of it run", dev06)

/* ---- A compiled binary, not source ---- */

static uint8_t CUB[65536];

static uint32_t slurp(const char *path)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    if (f == NULL) return 0u;
    memset(CUB, 0, sizeof CUB);
    n = fread(CUB, 1u, sizeof CUB, f);
    fclose(f);
    return (uint32_t)n;
}

static void dev07(void)
{
    static float ha[8], hb[8], hc[8];
    CUdeviceptr da = 0, db = 0, dc = 0;
    void *m = NULL, *f = NULL;
    void *args[5];
    uint32_t n = 8u, w = 4u;

    if (!host()) SKIP("no native back end on this host");
    if (slurp("tests/kernels/tri_vadd.cubin") == 0u) SKIP("no tri_vadd.cubin here");
    for (int i = 0; i < 8; i++) { ha[i] = (float)i; hb[i] = 2.0f * (float)i; }

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&m, CUB), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "vector_add"), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "nosuch"), CUDA_ERROR_NOT_FOUND);
    CHEQI(cuModuleGetFunction(&f, m, "vector_add"), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&da, sizeof ha), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&db, sizeof hb), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&dc, sizeof hc), CUDA_SUCCESS);
    CHEQI(cuMemcpyHtoD_v2(da, ha, sizeof ha), CUDA_SUCCESS);
    CHEQI(cuMemcpyHtoD_v2(db, hb, sizeof hb), CUDA_SUCCESS);

    args[0] = &da; args[1] = &db; args[2] = &dc; args[3] = &n; args[4] = &w;
    CHEQI(cuLaunchKernel(f, 2u, 1u, 1u, 4u, 1u, 1u, 0u, NULL, args, NULL),
          CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(hc, dc, sizeof hc), CUDA_SUCCESS);

    for (int i = 0; i < 8; i++) {
        float d = hc[i] - 3.0f * (float)i;

        CHECK((d < 0.0f ? -d : d) < 1e-4f);
    }
    PASS();
}
TH_REG("dev", 7, "a cubin the driver made runs on the CPU and adds", dev07)

static void dev08(void)
{
    static int32_t buf[8];
    CUdeviceptr d = 0;
    void *m = NULL, *f = NULL;
    void *args[2];
    uint32_t k = 3u, n = 4u;

    if (!host()) SKIP("no native back end on this host");
    if (slurp("tests/kernels/dev_two.cubin") == 0u) SKIP("no dev_two.cubin here");
    for (int i = 0; i < 8; i++) buf[i] = i;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&m, CUB), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&d, sizeof buf), CUDA_SUCCESS);
    CHEQI(cuMemcpyHtoD_v2(d, buf, sizeof buf), CUDA_SUCCESS);

    args[0] = &d; args[1] = &k;
    CHEQI(cuModuleGetFunction(&f, m, "twice"), CUDA_SUCCESS);
    CHEQI(cuLaunchKernel(f, 1u, 1u, 1u, 8u, 1u, 1u, 0u, NULL, args, NULL),
          CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "negate"), CUDA_SUCCESS);
    CHEQI(cuLaunchKernel(f, 1u, 1u, 1u, 8u, 1u, 1u, 0u, NULL, args, NULL),
          CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(buf, d, sizeof buf), CUDA_SUCCESS);

    for (int i = 0; i < 8; i++) CHEQI(buf[i], -3 * i);
    args[1] = &n;
    CHEQI(cuModuleGetFunction(&f, m, "lpick"), CUDA_SUCCESS);
    CHEQI(cuLaunchKernel(f, 1u, 1u, 1u, 8u, 1u, 1u, 0u, NULL, args, NULL),
          CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(buf, d, sizeof buf), CUDA_SUCCESS);
    for (int i = 0; i < 8; i++) CHEQI(buf[i], 10 * (i & 3) + i);
    PASS();
}
TH_REG("dev", 8, "three kernels in one cubin, each with its own frame", dev08)

static void dev09(void)
{
    void *m = NULL, *f = NULL;

    if (slurp("tests/kernels/dev_two.cubin") == 0u) SKIP("no dev_two.cubin here");
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&m, CUB), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "twice"), CUDA_SUCCESS);
    CHEQI(cuLaunchKernel(f, 1u, 1u, 1u, 8u, 1u, 1u, 0u, NULL, NULL, NULL),
          CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuModuleUnload(m), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "twice"), CUDA_ERROR_INVALID_VALUE);
    PASS();
}
TH_REG("dev", 9, "a cubin launch with no arguments is refused", dev09)

typedef CUresult (*dev_gpa_t)(const char *, void **, int, unsigned long long);
typedef CUresult (*dev_any_t)(void);

static void dev10(void)
{
    uint32_t n = lt_en();
    uint32_t live = 0u;
    int      id;

    CHNE(n, 0u);
    for (uint32_t i = 0; i < n; i++) {
        CHNE(lt_enm(i), NULL);
        if (lt_esta(i) == LT_E_LIVE) live++;
    }
    CHNE(live, 0u);
    CHECK(live < n);

    id = lt_efnd("cuInit");
    CHECK(id >= 0);
    CHEQI(lt_esta((uint32_t)id), LT_E_LIVE);
    CHEQI(lt_eapi((uint32_t)id), LT_A_CU);
    CHEQI(lt_efnd("cuNotAThing"), -1);
    CHECK(lt_efnd("hsa_init") >= 0);

    lt_ezro();
    CHEQI(lt_ecnt((uint32_t)id), 0u);
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(lt_ecnt((uint32_t)id), 1u);
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(lt_ecnt((uint32_t)id), 2u);
    CHEQI(lt_eref((uint32_t)id), 0u);
    PASS();
}
TH_REG("dev", 10, "every entry point has a name and a counter", dev10)

static void dev11(void)
{
    int       id = lt_efnd("cuStreamBeginCapture");
    dev_any_t f;
    void     *p = NULL;

    CHECK(id >= 0);
    CHEQI(lt_esta((uint32_t)id), LT_E_STUB);
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(lt_eadr((uint32_t)id, &p), 0);
    CHNE(p, NULL);

    lt_ezro();
    lt_wclr();
    memcpy(&f, &p, sizeof f);
    CHEQI(f(), CUDA_ERROR_NOT_SUPPORTED);
    CHEQI(lt_ecnt((uint32_t)id), 1u);
    CHEQI(lt_eref((uint32_t)id), 1u);
    CHEQI(lt_wn(), 1u);
    CHEQI(lt_wat(0)->code, LT_W_NOENTRY);
    CHSTR(lt_wat(0)->what, "cuStreamBeginCapture");
    PASS();
}
TH_REG("dev", 11, "a name with nothing behind it refuses by name", dev11)

static void dev12(void)
{
    void      *p = NULL;
    int        st = -1;
    dev_gpa_t  g;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuGetProcAddress_v2("cuInit", &p, LT_CU_VER, 0ull, &st),
          CUDA_SUCCESS);
    CHEQI(st, CU_PROC_FOUND);
    CHNE(p, NULL);
    memcpy(&g, &p, sizeof g);
    CHECK(g != NULL);

    p = NULL; st = -1;
    CHEQI(cuGetProcAddress_v2("cuNotAThing", &p, LT_CU_VER, 0ull, &st),
          CUDA_SUCCESS);
    CHEQI(st, CU_PROC_NOSYM);
    CHECK(p == NULL);

    p = NULL;
    CHEQI(cuGetProcAddress("cuMemAlloc", &p, LT_CU_VER, 0ull), CUDA_SUCCESS);
    CHNE(p, NULL);
    CHECK(lt_ewnt((uint32_t)lt_efnd("cuMemAlloc_v2")) > 0u);

    CHEQI(cuGetProcAddress_v2(NULL, &p, LT_CU_VER, 0ull, &st),
          CUDA_ERROR_INVALID_VALUE);
    PASS();
}
TH_REG("dev", 12, "cuGetProcAddress finds a name and upgrades to _v2", dev12)

static void dev13(void)
{
    void *s = NULL, *e1 = NULL, *e2 = NULL;
    unsigned fl = 9u;
    int      pr = 9;
    float    ms = -1.0f;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuStreamCreate(&s, 0u), CUDA_SUCCESS);
    CHNE(s, NULL);
    CHEQI(cuStreamGetFlags(s, &fl), CUDA_SUCCESS);
    CHEQI(fl, 0u);
    CHEQI(cuStreamGetPriority(s, &pr), CUDA_SUCCESS);
    CHEQI(pr, 0);
    CHEQI(cuStreamQuery(s), CUDA_SUCCESS);
    CHEQI(cuStreamSynchronize(s), CUDA_SUCCESS);
    CHEQI(cuStreamSynchronize(NULL), CUDA_SUCCESS);
    CHEQI(cuStreamSynchronize(&fl), CUDA_ERROR_INVALID_HANDLE);

    CHEQI(cuEventCreate(&e1, 0u), CUDA_SUCCESS);
    CHEQI(cuEventCreate(&e2, 0u), CUDA_SUCCESS);
    CHEQI(cuEventQuery(e1), CUDA_ERROR_NOT_READY);
    CHEQI(cuEventRecord(e1, s), CUDA_SUCCESS);
    CHEQI(cuEventRecord(e2, s), CUDA_SUCCESS);
    CHEQI(cuEventQuery(e1), CUDA_SUCCESS);
    CHEQI(cuEventSynchronize(e2), CUDA_SUCCESS);
    CHEQI(cuEventElapsedTime(&ms, e1, e2), CUDA_SUCCESS);
    CHECK(ms >= 0.0f);
    CHEQI(cuEventDestroy_v2(e1), CUDA_SUCCESS);
    CHEQI(cuEventDestroy_v2(e2), CUDA_SUCCESS);
    CHEQI(cuStreamDestroy_v2(s), CUDA_SUCCESS);
    PASS();
}
TH_REG("dev", 13, "a stream and two events, all of it synchronous", dev13)

static void dev14(void)
{
    CUdeviceptr d = 0;
    uint32_t    got[8];
    void       *s = NULL;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuStreamCreate(&s, 0u), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&d, sizeof got), CUDA_SUCCESS);
    CHEQI(cuMemsetD32_v2(d, 0xA5A5A5A5u, 8u), CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoHAsync_v2(got, d, sizeof got, s), CUDA_SUCCESS);
    for (int i = 0; i < 8; i++) CHEQX(got[i], 0xA5A5A5A5u);

    CHEQI(cuMemsetD8Async(d, 0x11u, sizeof got, s), CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(got, d, sizeof got), CUDA_SUCCESS);
    for (int i = 0; i < 8; i++) CHEQX(got[i], 0x11111111u);

    CHEQI(cuMemsetD16_v2(d, 0x2233u, 16u), CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(got, d, sizeof got), CUDA_SUCCESS);
    for (int i = 0; i < 8; i++) CHEQX(got[i], 0x22332233u);
    CHEQI(cuStreamDestroy_v2(s), CUDA_SUCCESS);
    PASS();
}
TH_REG("dev", 14, "fills and a copy that names a stream", dev14)

static void dev15(void)
{
    int         v = 0, maj = 0, min = 0;
    CUdevice    dv = 9;
    void       *c = NULL;
    size_t      fr = 0, tot = 0;
    const char *nm = NULL;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuDriverGetVersion(&v), CUDA_SUCCESS);
    CHEQI(v, LT_CU_VER);
    CHEQI(cuDeviceGetCount(&v), CUDA_SUCCESS);
    CHEQI(v, 1);
    CHEQI(cuDeviceComputeCapability(&maj, &min, 0), CUDA_SUCCESS);
    CHNE(maj, 0);
    CHEQI(cuCtxGetDevice(&dv), CUDA_SUCCESS);
    CHEQI(dv, 0);
    CHEQI(cuDevicePrimaryCtxRetain(&c, 0), CUDA_SUCCESS);
    CHNE(c, NULL);
    CHEQI(cuCtxSetCurrent(c), CUDA_SUCCESS);
    CHEQI(cuCtxGetCurrent(&c), CUDA_SUCCESS);
    CHEQI(cuDevicePrimaryCtxRelease_v2(0), CUDA_SUCCESS);
    CHEQI(cuDevicePrimaryCtxRelease_v2(1), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuMemGetInfo_v2(&fr, &tot), CUDA_SUCCESS);
    CHNE(tot, 0u);
    CHECK(fr <= tot);
    CHEQI(cuGetErrorName(CUDA_ERROR_NOT_SUPPORTED, &nm), CUDA_SUCCESS);
    CHSTR(nm, "CUDA_ERROR_NOT_SUPPORTED");
    PASS();
}
TH_REG("dev", 15, "the version and device questions a runtime asks first",
       dev15)

static void dev16(void)
{
    void *lib = NULL, *krn = NULL, *fn = NULL, *mod = NULL;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuLibraryLoadData(&lib, SAXPY, NULL, NULL, 0u, NULL, NULL, 0u),
          CUDA_SUCCESS);
    CHNE(lib, NULL);
    CHEQI(cuLibraryGetModule(&mod, lib), CUDA_SUCCESS);
    CHECK(mod == lib);
    CHEQI(cuLibraryGetKernel(&krn, lib, "saxpy"), CUDA_SUCCESS);
    CHNE(krn, NULL);
    CHEQI(cuKernelGetFunction(&fn, krn), CUDA_SUCCESS);
    CHECK(fn == krn);
    CHEQI(cuLibraryGetKernel(&krn, lib, "nosuch"), CUDA_ERROR_NOT_FOUND);
    CHEQI(cuKernelGetFunction(NULL, krn), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuModuleLoadFatBinary(&mod, SAXPY), CUDA_ERROR_INVALID_IMAGE);
    CHEQI(cuLibraryUnload(lib), CUDA_SUCCESS);
    PASS();
}
TH_REG("dev", 16, "a library hands out a kernel and the function behind it",
       dev16)

static void vprop(CUmemAllocationProp *p)
{
    memset(p, 0, sizeof *p);
    p->type          = (int)LT_VM_MEM_ALLOCATION_TYPE_PINNED;
    p->rhandle       = (int)LT_VM_MEM_HANDLE_TYPE_NONE;
    p->location.type = (int)LT_VM_MEM_LOCATION_TYPE_DEVICE;
    p->location.id   = 0;
}

static void dev17(void)
{
    CUmemGenericAllocationHandle h = 0;
    CUmemAllocationProp          pr;
    CUmemAccessDesc              ac;
    CUdeviceptr                  va = 0;
    size_t                       gr = 0;
    uint32_t                     put[8], got[8];

    vprop(&pr);
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuMemGetAllocationGranularity(&gr, &pr,
              LT_VM_MEM_ALLOC_GRANULARITY_RECOMMENDED), CUDA_SUCCESS);
    CHEQI(gr, LT_VMGRAN);

    CHEQI(cuMemAddressReserve(&va, 2u * gr, 0u, 0u, 0ull), CUDA_SUCCESS);
    CHNE(va, 0u);
    CHEQI(cuMemCreate(&h, 2u * gr, &pr, 0ull), CUDA_SUCCESS);
    CHNE(h, 0u);
    CHEQI(cuMemMap(va, 2u * gr, 0u, h, 0ull), CUDA_SUCCESS);

    memset(&ac, 0, sizeof ac);
    ac.location.type = (int)LT_VM_MEM_LOCATION_TYPE_DEVICE;
    ac.location.id   = 0;
    ac.flags         = (int)LT_VM_MEM_ACCESS_FLAGS_PROT_READWRITE;
    CHEQI(cuMemSetAccess(va, 2u * gr, &ac, 1u), CUDA_SUCCESS);

    CHEQI(cuMemRelease(h), CUDA_SUCCESS);

    for (int i = 0; i < 8; i++) put[i] = 0xC0DE0000u + (uint32_t)i;
    CHEQI(cuMemcpyHtoD_v2(va, put, sizeof put), CUDA_SUCCESS);
    CHEQI(cuMemsetD32_v2(va + gr, 0x5A5A5A5Au, 4u), CUDA_SUCCESS);
    memset(got, 0, sizeof got);
    CHEQI(cuMemcpyDtoH_v2(got, va, sizeof got), CUDA_SUCCESS);
    for (int i = 0; i < 8; i++) CHEQX(got[i], 0xC0DE0000u + (uint32_t)i);
    CHEQI(cuMemcpyDtoH_v2(got, va + gr, 16u), CUDA_SUCCESS);
    for (int i = 0; i < 4; i++) CHEQX(got[i], 0x5A5A5A5Au);

    CHEQI(cuMemAddressFree(va, 2u * gr), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuMemUnmap(va, 2u * gr), CUDA_SUCCESS);
    CHEQI(cuMemAddressFree(va, 2u * gr), CUDA_SUCCESS);
    PASS();
}
TH_REG("dev", 17, "reserve, create, map, grant, use and unmap", dev17)

static void dev18(void)
{
    CUmemGenericAllocationHandle h = 0, h2 = 0;
    CUmemAllocationProp          pr;
    CUmemAccessDesc              ac;
    CUdeviceptr                  va = 0;
    size_t                       gr = LT_VMGRAN;

    CHEQI(offsetof(CUmemAllocationProp, type), LT_VM_PROP_TYPE_OFF);
    CHEQI(offsetof(CUmemAllocationProp, rhandle), LT_VM_PROP_HANDLE_OFF);
    CHEQI(offsetof(CUmemAllocationProp, location), LT_VM_PROP_LOC_TYPE_OFF);
    CHEQI(offsetof(CUmemAllocationProp, location.id), LT_VM_PROP_LOC_ID_OFF);
    CHEQI(offsetof(CUmemAllocationProp, w32meta), LT_VM_PROP_WIN32_OFF);
    CHEQI(offsetof(CUmemAllocationProp, aflags), LT_VM_PROP_FLAGS_OFF);
    CHEQI(sizeof(CUmemAllocationProp), LT_VM_PROP_SIZE);
    CHEQI(offsetof(CUmemAccessDesc, location), LT_VM_DESC_LOC_TYPE_OFF);
    CHEQI(offsetof(CUmemAccessDesc, location.id), LT_VM_DESC_LOC_ID_OFF);
    CHEQI(offsetof(CUmemAccessDesc, flags), LT_VM_DESC_FLAGS_OFF);
    CHEQI(sizeof(CUmemAccessDesc), LT_VM_DESC_SIZE);

    vprop(&pr);
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuMemAddressReserve(&va, gr, 0u, 0u, 0ull), CUDA_SUCCESS);
    CHEQI(cuMemAddressReserve(&va, gr - 1u, 0u, 0u, 0ull),
          CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuMemAddressReserve(&va, gr, 0u, va, 0ull), CUDA_ERROR_OUT_OF_MEMORY);

    pr.location.type = (int)LT_VM_MEM_LOCATION_TYPE_HOST;
    CHEQI(cuMemCreate(&h, gr, &pr, 0ull), CUDA_ERROR_NOT_SUPPORTED);
    vprop(&pr);
    pr.type = (int)LT_VM_MEM_ALLOCATION_TYPE_INVALID;
    CHEQI(cuMemCreate(&h, gr, &pr, 0ull), CUDA_ERROR_INVALID_VALUE);
    vprop(&pr);
    CHEQI(cuMemCreate(&h, gr, &pr, 0ull), CUDA_SUCCESS);

    CHEQI(cuMemMap(va, gr, 64u, h, 0ull), CUDA_ERROR_NOT_SUPPORTED);
    CHEQI(cuMemMap(va, gr, 0u, h + 4096u, 0ull), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuMemMap(va, gr, 0u, h, 0ull), CUDA_SUCCESS);
    CHEQI(cuMemCreate(&h2, gr, &pr, 0ull), CUDA_SUCCESS);
    CHEQI(cuMemMap(va, gr, 0u, h2, 0ull), CUDA_ERROR_INVALID_VALUE);

    memset(&ac, 0, sizeof ac);
    ac.location.type = (int)LT_VM_MEM_LOCATION_TYPE_DEVICE;
    ac.location.id   = 1;
    ac.flags         = (int)LT_VM_MEM_ACCESS_FLAGS_PROT_READWRITE;
    CHEQI(cuMemSetAccess(va, gr, &ac, 1u), CUDA_ERROR_INVALID_VALUE);
    ac.location.id = 0;
    ac.flags       = 2;
    CHEQI(cuMemSetAccess(va, gr, &ac, 1u), CUDA_ERROR_INVALID_VALUE);
    ac.flags = (int)LT_VM_MEM_ACCESS_FLAGS_PROT_READ;
    CHEQI(cuMemSetAccess(va, gr, &ac, 1u), CUDA_SUCCESS);

    CHEQI(cuMemUnmap(va, gr), CUDA_SUCCESS);
    CHEQI(cuMemUnmap(va, gr), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuMemRelease(h), CUDA_SUCCESS);
    CHEQI(cuMemRelease(h), CUDA_ERROR_INVALID_VALUE);
    CHEQI(cuMemAddressFree(va, gr), CUDA_SUCCESS);
    PASS();
}
TH_REG("dev", 18, "the allocator refuses what it cannot honour by name", dev18)

static void dev19(void)
{
    static int32_t buf[8];
    CUdeviceptr d = 0;
    void *m = NULL, *f = NULL;
    void *args[2];
    uint32_t n = 5u;

    if (!host()) SKIP("no native back end on this host");
    if (slurp("tests/kernels/cmp64.cubin") == 0u) SKIP("no cmp64.cubin here");
    for (int i = 0; i < 8; i++) buf[i] = 0;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&m, CUB), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&d, sizeof buf), CUDA_SUCCESS);
    CHEQI(cuMemcpyHtoD_v2(d, buf, sizeof buf), CUDA_SUCCESS);

    args[0] = &d; args[1] = &n;
    CHEQI(cuModuleGetFunction(&f, m, "cmp64"), CUDA_SUCCESS);
    CHEQI(cuLaunchKernel(f, 1u, 1u, 1u, 8u, 1u, 1u, 0u, NULL, args, NULL),
          CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(buf, d, sizeof buf), CUDA_SUCCESS);

    for (int i = 0; i < 8; i++) CHEQI(buf[i], (i < 5) ? 7 : 0);
    PASS();
}
TH_REG("dev", 19, "a 64-bit compare may chain and answer through one predicate", dev19)

static void dev20(void)
{
    CUdeviceptr a = 0, b = 0, c = 0;

    if (!host()) SKIP("no native back end on this host");
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&a, 3u), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&b, 4097u), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&c, 64u), CUDA_SUCCESS);
    CHEQX((uint32_t)(a & 511u), 0u);
    CHEQX((uint32_t)(b & 511u), 0u);
    CHEQX((uint32_t)(c & 511u), 0u);
    CHNE(a, b);
    PASS();
}
TH_REG("dev", 20, "device memory comes back aligned the way a guest allocator assumes", dev20)

static const char WIDEP[] =
    ".version 8.0\n.target sm_89\n.address_size 64\n"
    ".entry wk (\n\t.param .u64 pa,\n\t.param .align 8 .b8 pf[48],\n"
    "\t.param .u64 po\n)\n"
    "{\n\t.reg .u64 %rd<12>;\n\t.reg .u32 %r<4>;\n"
    "$BB0:\n"
    "\tld.param.u64 %rd1, [pa];\n"
    "\tld.param.u64 %rd2, [pf];\n"
    "\tld.param.u64 %rd3, [pf+8];\n"
    "\tld.param.u64 %rd4, [pf+32];\n"
    "\tld.param.u32 %r1, [pf+40];\n"
    "\tld.param.u32 %r2, [pf+44];\n"
    "\tld.param.u64 %rd5, [po];\n"
    "\tst.global.u64 [%rd5], %rd1;\n"
    "\tst.global.u64 [%rd5+8], %rd2;\n"
    "\tst.global.u64 [%rd5+16], %rd3;\n"
    "\tst.global.u64 [%rd5+24], %rd4;\n"
    "\tst.global.u32 [%rd5+32], %r1;\n"
    "\tst.global.u32 [%rd5+36], %r2;\n"
    "\texit;\n}\n";

static void dev21(void)
{
    struct { uint64_t p[5]; uint32_t op; uint32_t lim; } f;
    static uint64_t out[5];
    uint64_t    a = 0x1111000u;
    CUdeviceptr dob = 0;
    void       *args[3];

    if (!host()) SKIP("no native back end on this host");
    for (uint32_t i = 0; i < 5u; i++) f.p[i] = 0xA0u + 0x10u * i;
    f.op = 2u; f.lim = 3u;
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&MOD, WIDEP), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&FN, MOD, "wk"), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&dob, sizeof out), CUDA_SUCCESS);
    args[0] = &a; args[1] = &f; args[2] = &dob;
    CHEQI(cuLaunchKernel(FN, 1u, 1u, 1u, 1u, 1u, 1u, 0u, NULL, args, NULL),
          CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(out, dob, sizeof out), CUDA_SUCCESS);
    CHEQX((uint32_t)out[0], 0x1111000u);
    CHEQX((uint32_t)out[1], 0xA0u);
    CHEQX((uint32_t)out[2], 0xB0u);
    CHEQX((uint32_t)out[3], 0xE0u);
    CHEQX((uint32_t)(out[4] & 0xFFFFFFFFu), 2u);
    CHEQX((uint32_t)(out[4] >> 32), 3u);
    PASS();
}
TH_REG("dev", 21, "a parameter wider than a slot is read at every offset, not just its first eight bytes", dev21)

static void dev22(void)
{
    CUdeviceptr a = 0, b = 0, c = 0, d = 0;
    size_t      fr = 0u, now = 0u, all = 0u;

    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuMemGetInfo_v2(&fr, &all), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&a, 3000u), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&b, 5000u), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&c, 100u), CUDA_SUCCESS);
    CHEQI(cuMemFree_v2(b), CUDA_SUCCESS);
    CHEQI(cuMemFree_v2(b), CUDA_SUCCESS);
    CHEQI(cuMemFree_v2(a), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&d, 8000u), CUDA_SUCCESS);
    CHEQ(d, a);
    CHEQI(cuMemAlloc_v2(&b, 200u), CUDA_SUCCESS);
    CHECK(b >= d + 8000u && b != c);
    CHEQI(cuMemFree_v2(c), CUDA_SUCCESS);
    CHEQI(cuMemFree_v2(d), CUDA_SUCCESS);
    CHEQI(cuMemFree_v2(b), CUDA_SUCCESS);
    CHEQI(cuMemGetInfo_v2(&now, &all), CUDA_SUCCESS);
    CHEQ(now, fr);
    for (uint32_t k = 0; k < 64u; k++) {
        CHEQI(cuMemAlloc_v2(&a, all / 8u), CUDA_SUCCESS);
        CHEQI(cuMemFree_v2(a), CUDA_SUCCESS);
    }
    PASS();
}
TH_REG("dev", 22, "freed blocks join up and are handed out again", dev22)

static const char TREE[] =
    ".version 7.0\n"
    ".target sm_70\n"
    ".address_size 64\n"
    ".entry m_tree (\n"
    "  .param .u64 param0,\n"
    "  .param .u64 param1\n"
    ")\n"
    "{\n"
    "  .reg .b32  %r<18>;\n"
    "  .reg .u64  %rd<15>;\n"
    "  .reg .pred %p<3>;\n"
    "  .shared .align 4 .b8 shmem[1024];\n"
    "\n"
    "$L1_1:\n"
    "  ld.param.u64 %rd1, [param0];\n"
    "  ld.param.u64 %rd2, [param1];\n"
    "  mov.u64 %rd3, 0;\n"
    "  mov.u32 %r1, %tid.x;\n"
    "  mov.u32 %r2, %ntid.x;\n"
    "  cvt.s64.s32 %rd5, %r1;\n"
    "  mad.lo.u64 %rd4, %rd5, 4, %rd3;\n"
    "  mov.u32 %r3, %ctaid.x;\n"
    "  mul.lo.u32 %r4, %r3, %r2;\n"
    "  add.u32 %r5, %r4, %r1;\n"
    "  cvt.s64.s32 %rd7, %r5;\n"
    "  mad.lo.u64 %rd6, %rd7, 4, %rd2;\n"
    "  ld.global.u32 %r6, [%rd6];\n"
    "  st.shared.u32 [%rd4], %r6;\n"
    "  bar.sync 0;\n"
    "  div.s32 %r7, %r2, 2;\n"
    "  cvt.s64.s32 %rd9, %r1;\n"
    "  mad.lo.u64 %rd8, %rd9, 4, %rd3;\n"
    "  mov.u32 %r8, %r7;\n"
    "  bra $L1_2;\n"
    "$L1_2:\n"
    "  setp.gt.s32 %p1, %r8, 0;\n"
    "  @%p1 bra $L1_3;\n"
    "  bra $L1_5;\n"
    "$L1_3:\n"
    "  setp.lt.s32 %p2, %r1, %r8;\n"
    "  @%p2 bra $L1_6;\n"
    "  bra $L1_7;\n"
    "$L1_4:\n"
    "  shr.s32 %r9, %r8, 1;\n"
    "  mov.u32 %r8, %r9;\n"
    "  bra $L1_2;\n"
    "$L1_5:\n"
    "  mov.u32 %r10, %ctaid.x;\n"
    "  mul.lo.u32 %r11, %r10, %r2;\n"
    "  add.u32 %r12, %r11, %r1;\n"
    "  cvt.s64.s32 %rd11, %r12;\n"
    "  mad.lo.u64 %rd10, %rd11, 4, %rd1;\n"
    "  add.u64 %rd12, %rd3, 0;\n"
    "  ld.shared.u32 %r13, [%rd12];\n"
    "  st.global.u32 [%rd10], %r13;\n"
    "  exit;\n"
    "$L1_6:\n"
    "  ld.shared.u32 %r14, [%rd8];\n"
    "  add.u32 %r15, %r1, %r8;\n"
    "  cvt.s64.s32 %rd14, %r15;\n"
    "  mad.lo.u64 %rd13, %rd14, 4, %rd3;\n"
    "  ld.shared.u32 %r16, [%rd13];\n"
    "  add.u32 %r17, %r14, %r16;\n"
    "  st.shared.u32 [%rd8], %r17;\n"
    "  bra $L1_7;\n"
    "$L1_7:\n"
    "  bar.sync 0;\n"
    "  bra $L1_4;\n"
    "}\n";

static void dev23(void)
{
    static uint32_t h[96];
    void       *m = NULL, *f = NULL, *args[2];
    CUdeviceptr o = 0, a = 0;

    TH_NEEDHOST();
    for (uint32_t k = 0; k < 96u; k++) h[k] = k + 1u;
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&m, TREE), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "m_tree"), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&o, sizeof h), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&a, sizeof h), CUDA_SUCCESS);
    CHEQI(cuMemcpyHtoD_v2(a, h, sizeof h), CUDA_SUCCESS);
    args[0] = &o; args[1] = &a;
    CHEQI(cuLaunchKernel(f, 3u, 1u, 1u, 32u, 1u, 1u, 0u, NULL, args, NULL),
          CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(h, o, sizeof h), CUDA_SUCCESS);
    for (uint32_t k = 0; k < 96u; k++) CHEQ(h[k], 528u + 1024u * (k / 32u));
    PASS();
}
TH_REG("dev", 23, "a barrier waits for the lanes still in the arm in front of it", dev23)

static const char SDIV[] =
    ".version 7.0\n"
    ".target sm_70\n"
    ".address_size 64\n"
    ".visible .entry dv(.param .u64 o, .param .u64 a) {\n"
    "  .reg .u64 %rd<9>;\n"
    "  .reg .u32 %r<9>;\n"
    "  .reg .s32 %q<9>;\n"
    "  .reg .pred %p<3>;\n"
    "  ld.param.u64 %rd1, [o];\n"
    "  ld.param.u64 %rd2, [a];\n"
    "  mov.u32 %r1, %tid.x;\n"
    "  mul.wide.u32 %rd3, %r1, 8;\n"
    "  add.u64 %rd4, %rd1, %rd3;\n"
    "  add.u64 %rd5, %rd2, %rd3;\n"
    "  ld.global.u32 %r2, [%rd5];\n"
    "  ld.global.u32 %r3, [%rd5+4];\n"
    "  div.s32 %r4, %r2, %r3;\n"
    "  rem.s32 %r5, %r2, %r3;\n"
    "  st.global.u32 [%rd4], %r4;\n"
    "  st.global.u32 [%rd4+4], %r5;\n"
    "  ret;\n"
    "}\n";

static void dev24(void)
{
    static uint32_t h[8] = { 0x80000000u, 0xFFFFFFFFu, 7u, 0u,
                             0xFFFFFFF9u, 2u, 100u, 0xFFFFFFFFu };
    static const uint32_t w[8] = { 0x80000000u, 0u, 0u, 0u,
                                   0xFFFFFFFDu, 0xFFFFFFFFu, 0xFFFFFF9Cu, 0u };
    void       *m = NULL, *f = NULL, *args[2];
    CUdeviceptr o = 0, a = 0;

    TH_NEEDHOST();
    CHEQI(cuInit(0u), CUDA_SUCCESS);
    CHEQI(cuModuleLoadData(&m, SDIV), CUDA_SUCCESS);
    CHEQI(cuModuleGetFunction(&f, m, "dv"), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&o, sizeof h), CUDA_SUCCESS);
    CHEQI(cuMemAlloc_v2(&a, sizeof h), CUDA_SUCCESS);
    CHEQI(cuMemcpyHtoD_v2(a, h, sizeof h), CUDA_SUCCESS);
    args[0] = &o; args[1] = &a;
    CHEQI(cuLaunchKernel(f, 1u, 1u, 1u, 4u, 1u, 1u, 0u, NULL, args, NULL),
          CUDA_SUCCESS);
    CHEQI(cuMemcpyDtoH_v2(h, o, sizeof h), CUDA_SUCCESS);
    for (uint32_t k = 0; k < 8u; k++)
        if (k != 3u) CHEQX(h[k], w[k]);
    PASS();
}
TH_REG("dev", 24, "a 32-bit divide by a loaded minus one does not trap the host", dev24)
