/*
 * ltrun.c — one kernel, one command, one answer, on whatever host is here.
 *
 * The front door for a single kernel. An hsaco, a cubin or a PTX file goes
 * in, the guest is worked out from the container, and the kernel is
 * translated and run over a scratch buffer with a known fill: on this CPU,
 * or on an NVIDIA card, or on an AMD card, whichever is present. What
 * changed comes back out. The host is auto-detected and can be forced with
 * --host or LT_HOST, and --check is the doctor: detect the machine and run
 * one known-good kernel on every host it found.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef _WIN32
#define _GNU_SOURCE
#endif
#include "lt_xlat.h"
#include "lt_gcn.h"
#include "lt_sass.h"
#include "lt_ptx.h"
#include "lt_nv.h"
#include "lt_amd.h"
#include "lt_blk.h"
#include "lt_prm.h"
#include "lt_lnch.h"
#include "lt_why.h"
#include "lt_cfg.h"
#include "lt_dbg.h"
#include "lt_abd.h"
#include "lt_crt.h"
#include "lt_emu.h"
#include "lt_ivm.h"
#include "hdet.h"
#include <assert.h>
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/personality.h>
#endif
#endif

#if defined(__x86_64__) || defined(_M_X64)
#include "lt_x86.h"
int lt_evhas(void);
#elif defined(__aarch64__)
#include "lt_sve.h"
#elif defined(__riscv)
#include "lt_rv.h"
#endif

#ifdef LT_ROCM
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wstrict-prototypes"
#  pragma GCC diagnostic ignored "-Wpedantic"
#  pragma GCC diagnostic ignored "-Wredundant-decls"
#  include <hsa/hsa.h>
#  pragma GCC diagnostic pop
#endif

/* ---- Ceilings ---- */

#define RN_IMG   (8u * 1024u * 1024u)
#define RN_TXT   (128u * 1024u * 1024u)
#define RN_SCR   (1u << 20)
#define RN_HEAD  (1u << 19)
#define RN_PRM   1024u
#define RN_KERN  1024u
#define RN_SHOW  4u
#define RN_TSET  16u
#define RN_SARG  32u
#define RN_SPTH  260u
#define LT_RN_EARG 2
#define RN_CFLT  5
#define RN_DONE  6
#define RN_CRSH  7
#define RN_BITS  48u
#define RN_FAR   ((int64_t)1 << RN_BITS)
#define RN_PATH  LT_MAX_ATAIL

/* ---- State ---- */

static uint8_t   IMG[RN_IMG];
static char      TXT[RN_TXT];
static uint8_t   SEED[RN_SCR];
static uint8_t   SCR[RN_SCR];
static uint8_t   GOT[RN_SCR];
static uint8_t   PBLK[RN_PRM];
static uint8_t   CBLK[16];

static lt_img_t  M;
static lt_pmod_t PM;
static lt_blk_t  B;
static lt_kprm_t PR;
static lt_lnch_t LN;
static char      NAME[LT_MAX_NAME];

static lt_isa_t  ISA;
static uint32_t  TGT;
static uint32_t  NBUF, GAP;
static uint32_t  LANES = 64u, BLOCKS = 1u;
static int       LIST, ALL, QUIET, INPROC, DOCTOR;

static hdet_t    HD;
static hdhost_t  HOST;
static int       HOSTSET;
static uint32_t  NRAN, NREF;

static int64_t     BUDG = -1;
static const char *ABP;
static const char *FROM;
static const char *FPATH;
static uint32_t    GRP;
static uint8_t     GSEG[LT_MAX_GDAT];
static char        PRO[LT_MAX_GDAT];
static int         EMU;
static int         LSET;
static lt_tarch_t  TARCH = LT_T_UNK;
static lt_tcfg_t   TCFG;
static const char *TSET[RN_TSET];
static uint32_t    NTSET;
static const char *SARG[RN_SARG];
static uint32_t    NSARG;
static uint32_t    TW[RN_IMG / 4u];
static uint32_t    NTW;
static uint64_t    ESEED = 1u;
static lt_emu_t    EM;
static lt_ivm_t    IV;
static char        ABPATH[LT_MAX_NAME + 8u];

/* ---- The native back end ---- */

#if defined(__x86_64__) || defined(_M_X64)
static lt_xmod_t HX;
#elif defined(__aarch64__)
static lt_smod_t HX;
#elif defined(__riscv)
static lt_rmod_t HX;
#endif

static const char *hnam(void)
{
#if defined(__x86_64__) || defined(_M_X64)
    return "x86-64";
#elif defined(__aarch64__)
    return "aarch64";
#elif defined(__riscv)
    return "rv64";
#else
    return NULL;
#endif
}

static lt_res_t emit(void)
{
    assert(B.nins != 0u);
    assert(hnam() != NULL);

#if defined(__x86_64__) || defined(_M_X64)
    lt_xini(&HX);
    return lt_xemit(&HX, &B);
#elif defined(__aarch64__)
    lt_sini(&HX);
    return lt_semit(&HX, &B);
#elif defined(__riscv)
    lt_rini(&HX);
    return lt_remit(&HX, &B);
#else
    return LT_EISA;
#endif
}

static uint32_t hlen(void)
{
#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__) \
    || defined(__riscv)
    assert(HX.clen != 0u);
    assert(hnam() != NULL);
    return HX.clen;
#else
    assert(hnam() == NULL);
    assert(LANES != 0u);
    return 0u;
#endif
}

static lt_res_t go(void)
{
    assert(LN.lsz[0] != 0u);
    assert(hnam() != NULL);

#if defined(__x86_64__) || defined(_M_X64)
    return lt_xrun(&HX, &LN);
#elif defined(__aarch64__)
    return lt_srun(&HX, &LN);
#elif defined(__riscv)
    return lt_rrun(&HX, &LN);
#else
    return LT_EISA;
#endif
}

/* ---- Refusals, and where to look next ---- */

static void dumpw(void)
{
    assert(NREF <= 0xFFFFu);
    assert(ISA != LT_ISA_COUNT);

    if (lt_wn() != 0u) lt_wdump(stderr);
}

static void crash(const char *name)
{
    assert(name != NULL);
    assert(ISA != LT_ISA_COUNT);

    NREF++;
    fprintf(stderr, "ltrun: %s faulted. Translated code runs natively here, "
            "so a kernel whose scalar arguments are not the ones it expects "
            "can address anything; the rest of the file still runs\n", name);
}

static void refuse(const char *stage, const char *what)
{
    assert(stage != NULL);
    assert(what != NULL);

    NREF++;
    fprintf(stderr, "ltrun: %s refused %s\n", stage, what);
    dumpw();
    fprintf(stderr, "ltrun: each W code is a line in spec/why/codes.spec, and "
            "'%s' over the whole file ranks every refusal in it\n",
            ISA == LT_ISA_GCN ? "make scan" : "make scan");
}

/* ---- The world the kernel sees ---- */

static void seed(void)
{
    assert(sizeof SEED == RN_SCR);
    assert(RN_HEAD < RN_SCR);

    if (DOCTOR) {
        for (uint32_t k = 0; k < RN_SCR / 4u; k++) {
            uint32_t w = 0x3F800000u | (k & 0xFFFFu);

            memcpy(SEED + k * 4u, &w, 4u);
        }
        return;
    }
    for (uint32_t i = 0; i < RN_SCR; i++) SEED[i] = (uint8_t)(i * 7u + 3u);
}

static uint64_t fnv(const uint8_t *p, uint32_t n)
{
    uint64_t h = 0xCBF29CE484222325ull;

    assert(p != NULL);
    assert(n != 0u);

    for (uint32_t i = 0; i < n; i++) {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

/* ---- What a guest asked for ---- */

static lt_res_t shape(const char *name)
{
    assert(name != NULL);
    assert(ISA != LT_ISA_UNK);

    if (ISA == LT_ISA_GCN)  return lt_gprm(&PR, &M, name);
    if (ISA == LT_ISA_SASS) return lt_sshp(&PR, &M, name, LT_NV_PBASE);
    return LT_EISA;
}

static int aprm(const char *name)
{
    uint32_t used = 0u, ka = 0u;
    uint32_t u[LT_GU_COUNT];
    lt_gkd_t kd;

    assert(name != NULL);
    assert(GAP == 0u);

    memset(&PR, 0, sizeof PR);
    if (shape(name) != LT_OK) {
        refuse("the front end", "to say what parameters this kernel takes");
        return -1;
    }
    NBUF = lt_kbufs(&PR);
    GAP  = lt_kgap(&PR, RN_SCR - RN_HEAD);
    if (GAP == 0u) {
        fprintf(stderr, "ltrun: %s wants %u buffers and %u bytes of scratch "
                "will not divide that far\n", name, NBUF, RN_SCR - RN_HEAD);
        NREF++;
        return -1;
    }
    PR.grid[0] = BLOCKS;
    PR.grp[0]  = LANES;
    PR.grid[1] = PR.grid[2] = PR.grp[1] = PR.grp[2] = 1u;
    memset(PBLK, 0, sizeof PBLK);
    if (lt_kfill(PBLK, (uint32_t)sizeof PBLK, &used, &PR,
                 (uint64_t)(uintptr_t)(SCR + RN_HEAD), GAP) != LT_OK) {
        refuse("the parameter block", "to be filled");
        return -1;
    }
    if (ISA == LT_ISA_GCN && lt_gkd(&kd, &M, name) == LT_OK) {
        lt_gusr(&kd, u);
        if (u[LT_GU_KARG] != LT_GU_NONE && u[LT_GU_KARG] < LT_MAX_KARG)
            ka = u[LT_GU_KARG];
    }
    memset(LN.arg, 0, sizeof LN.arg);
    LN.arg[ka] = (uint64_t)(uintptr_t)PBLK;
    return 0;
}

static int aptx(uint32_t fn, uint64_t base)
{
    const lt_pfn_t *f = &PM.fns[fn];

    assert(fn < PM.nfn);
    assert(f->nparam <= LT_MAX_PPARM);

    NBUF = 0u;
    for (uint32_t i = 0; i < f->nparam; i++)
        if (f->psz[i] == 8u) NBUF++;
    GAP = (NBUF <= 1u) ? (RN_SCR - RN_HEAD)
                       : ((RN_SCR - RN_HEAD) / NBUF) & ~(LT_K_ALIGN - 1u);
    if (NBUF != 0u && GAP == 0u) {
        fprintf(stderr, "ltrun: %s wants %u buffers and %u bytes of scratch "
                "will not divide that far\n", f->name, NBUF, RN_SCR - RN_HEAD);
        NREF++;
        return -1;
    }
    for (uint32_t i = 0, j = 0; i < f->nparam && i < LT_MAX_KARG; i++)
        LN.arg[i] = (f->psz[i] == 8u)
            ? base + (uint64_t)j++ * GAP
            : LT_K_VALUE;
    return 0;
}

/* ---- What the run states ---- */

typedef enum { SA_VAL = 0, SA_IN, SA_IO, SA_OUT } sakind_t;

typedef struct {
    sakind_t kind;
    uint32_t wid;
    uint64_t val;
    uint32_t at;
    uint32_t bytes;
    char     path[RN_SPTH];
} sarg_t;

static sarg_t SA[RN_SARG];

static uint32_t slurp(const char *path, void *into, uint32_t cap);

static int isspec(const char *a)
{
    assert(a != NULL);
    assert(RN_SARG != 0u);

    return strncmp(a, "in:", 3u) == 0 || strncmp(a, "out:", 4u) == 0
        || strncmp(a, "io:", 3u) == 0 || strncmp(a, "u32:", 4u) == 0
        || strncmp(a, "i32:", 4u) == 0 || strncmp(a, "f32:", 4u) == 0
        || strncmp(a, "u64:", 4u) == 0 || strncmp(a, "i64:", 4u) == 0
        || strncmp(a, "f64:", 4u) == 0;
}

static int snum(const char *s, const char *r, sarg_t *o)
{
    char  *end = NULL;
    float  f;
    double d;

    assert(s != NULL && r != NULL);
    assert(o != NULL);

    o->wid = (s[1] == '6') ? 8u : 4u;
    errno  = 0;
    if (s[0] == 'f' && o->wid == 4u) {
        uint32_t u;

        f = strtof(r, &end);
        memcpy(&u, &f, 4u);
        o->val = u;
    } else if (s[0] == 'f') {
        d = strtod(r, &end);
        memcpy(&o->val, &d, 8u);
    } else if (s[0] == 'u') {
        o->val = strtoull(r, &end, 0);
    } else {
        o->val = (uint64_t)strtoll(r, &end, 0);
    }
    if (s[0] != 'f' && errno == ERANGE) return -1;
    if (o->wid == 4u) o->val &= 0xFFFFFFFFu;
    return (r[0] == '\0' || end == NULL || *end != '\0') ? -1 : 0;
}

static int sread(const char *s, sarg_t *o)
{
    const char   *r = strchr(s, ':');
    const char   *cut;
    char         *end = NULL;
    unsigned long b;
    size_t        n;

    assert(s != NULL && o != NULL);
    assert(isspec(s));

    memset(o, 0, sizeof *o);
    if (r == NULL) return -1;
    r++;
    if (s[0] == 'u' || s[0] == 'f' || s[1] == '3' || s[1] == '6')
        return snum(s, r, o);
    o->kind = (s[0] == 'o') ? SA_OUT : (s[1] == 'n') ? SA_IN : SA_IO;
    n = strlen(r);
    if (o->kind == SA_OUT) {
        cut = strrchr(r, ':');
        if (cut == NULL) return -1;
        n = (size_t)(cut - r);
        b = strtoul(cut + 1, &end, 0);
        if (cut[1] == '\0' || end == NULL || *end != '\0') return -1;
        if (b == 0ul || b > RN_SCR - RN_HEAD) return -1;
        o->bytes = (uint32_t)b;
    }
    if (n == 0u || n >= sizeof o->path) return -1;
    memcpy(o->path, r, n);
    o->path[n] = '\0';
    return 0;
}

static int swant(uint32_t i, const char *what)
{
    assert(i < RN_SARG);
    assert(what != NULL);

    fprintf(stderr, "ltrun: argument %u wants %s, and the run states %s\n",
            i + 1u, what, SARG[i]);
    NREF++;
    return -1;
}

static int isw64(uint32_t i)
{
    assert(i < RN_SARG);
    assert(SA[i].wid <= 8u);

    return SA[i].kind == SA_VAL && SA[i].wid == 8u;
}

static int scount(uint32_t takes)
{
    assert(NSARG <= RN_SARG);
    assert(takes != NSARG);

    fprintf(stderr, "ltrun: the kernel takes %u argument%s and the run states "
            "%u\n", takes, takes == 1u ? "" : "s", NSARG);
    NREF++;
    return -1;
}

static int sbuf(uint32_t i, uint32_t j)
{
    sarg_t  *a = &SA[i];
    uint32_t n;

    assert(i < RN_SARG);
    assert(GAP != 0u && GAP < RN_SCR);

    if (a->kind == SA_VAL) return swant(i, "a buffer or a 64-bit value");
    a->at = RN_HEAD + j * GAP;
    if (a->at + GAP > RN_SCR) return swant(i, "more scratch than is left");
    if (a->kind == SA_OUT) {
        if (a->bytes > GAP) return swant(i, "a smaller buffer");
        memset(SCR + a->at, 0, a->bytes);
        return 0;
    }
    n = slurp(a->path, GOT, GAP + 1u);
    if (n == 0u) { NREF++; return -1; }
    if (n > GAP) return swant(i, "a smaller file");
    memcpy(SCR + a->at, GOT, n);
    a->bytes = n;
    return 0;
}

static int sptx(uint32_t fn)
{
    const lt_pfn_t *f = &PM.fns[fn];
    uint32_t        j = 0u;

    assert(fn < PM.nfn);
    assert(NSARG <= RN_SARG);

    if (f->nparam != NSARG) return scount(f->nparam);
    for (uint32_t i = 0; i < f->nparam && i < RN_SARG; i++) {
        if (f->psz[i] == 8u && !isw64(i)) {
            if (sbuf(i, j++) != 0) return -1;
            continue;
        }
        if (SA[i].kind != SA_VAL || f->psz[i] > 8u) return swant(i, "a value");
        if (f->psz[i] < 8u && isw64(i)) return swant(i, "a 32-bit value");
        LN.arg[i] = SA[i].val;
    }
    return 0;
}

static int sprm(void)
{
    uint32_t i = 0u, j = 0u, vis = 0u;

    assert(PR.n <= LT_MAX_KPRM);
    assert(NSARG <= RN_SARG);

    for (uint32_t k = 0; k < PR.n && k < LT_MAX_KPRM; k++)
        if (PR.a[k].kind != LT_KK_HID) vis++;
    if (vis != NSARG) return scount(vis);
    for (uint32_t k = 0; k < PR.n && k < LT_MAX_KPRM; k++) {
        const lt_karg_t *a = &PR.a[k];

        if (a->kind == LT_KK_HID) continue;
        if (!isw64(i) && (a->kind == LT_KK_PTR
                          || (a->kind == LT_KK_WORD && a->siz == 8u))) {
            if (sbuf(i++, j++) != 0) return -1;
            continue;
        }
        if (SA[i].kind != SA_VAL || a->siz > SA[i].wid
            || a->off + a->siz > RN_PRM) return swant(i, "a value");
        if (a->siz < 8u && isw64(i)) return swant(i, "a 32-bit value");
        for (uint32_t b = 0; b < a->siz; b++)
            PBLK[a->off + b] = (uint8_t)(SA[i].val >> (b * 8u));
        i++;
    }
    return 0;
}

static int shand(void)
{
    assert(NSARG <= RN_SARG);
    assert(sizeof SCR == RN_SCR);

    for (uint32_t i = 0; i < NSARG && i < RN_SARG; i++) {
        const sarg_t *a = &SA[i];
        FILE         *f;
        size_t        w;

        if (a->kind != SA_OUT && a->kind != SA_IO) continue;
        if (a->at + a->bytes > RN_SCR) return 1;
        f = fopen(a->path, "wb");
        if (f == NULL) {
            fprintf(stderr, "ltrun: cannot write %s\n", a->path);
            return 1;
        }
        w = fwrite(SCR + a->at, 1u, a->bytes, f);
        if (fclose(f) != 0 || w != a->bytes) {
            fprintf(stderr, "ltrun: %s came out short\n", a->path);
            return 1;
        }
    }
    return 0;
}

static int sgate(void)
{
    assert(NSARG <= RN_SARG);
    assert(ISA != LT_ISA_UNK);

    if (NSARG == 0u) return 0;
    if (ISA != LT_ISA_TTX && (EMU || HOST == HD_CPU)) return 0;
    fprintf(stderr, "ltrun: stated arguments run on this CPU and under the "
            "emulator, and Tensix takes its state by name\n");
    NREF++;
    return 1;
}

/* ---- What came back ---- */

static void dwords(uint32_t at, uint32_t end)
{
    assert(at < RN_SCR);
    assert(end <= RN_SCR);

    for (uint32_t k = 0; k < RN_SHOW && at + 4u <= end; k++, at += 4u) {
        union { uint32_t u; float f; } v;

        memcpy(&v.u, SCR + at, 4u);
        printf(" %08x(%g)", v.u, (double)v.f);
    }
}

static void bufrep(uint32_t j, uint32_t at, uint32_t span)
{
    uint32_t diff = 0u, first = span;
    char     lab[24];

    assert(at + span <= RN_SCR);
    assert(span != 0u);

    for (uint32_t i = 0; i < span; i++) {
        if (SCR[at + i] == SEED[at + i]) continue;
        if (first == span) first = i & ~3u;
        diff++;
    }
    if (ISA == LT_ISA_TTX) (void)snprintf(lab, sizeof lab, "dst");
    else (void)snprintf(lab, sizeof lab, "buffer %u", j);
    if (diff == 0u) { printf("  %s  unchanged\n", lab); return; }
    printf("  %s  %u of %u bytes differ, from +%u:", lab, diff, span, first);
    dwords(at + first, at + span);
    printf("\n");
}

static void report(const char *name, const char *on)
{
    assert(name != NULL);
    assert(NBUF <= LT_MAX_KPRM);

    if (ISA == LT_ISA_TTX)
        printf("ltrun: %s ran %u lanes on %s, Dst is %u bytes\n", name, LANES,
               on, GAP);
    else
        printf("ltrun: %s ran %u lanes over %u block%s on %s, %u buffer%s of "
               "%u bytes\n", name, LANES, BLOCKS, BLOCKS == 1u ? "" : "s", on,
               NBUF, NBUF == 1u ? "" : "s", GAP);
    for (uint32_t j = 0; j < NBUF; j++)
        bufrep(j, RN_HEAD + j * GAP, GAP);
    printf("  scratch  %016llx\n",
           (unsigned long long)fnv(SCR, RN_SCR));
}

/* ---- Was the answer a + b, for the doctor ---- */

static uint32_t f32u(const uint8_t *p, uint32_t off)
{
    uint32_t u;

    assert(p != NULL);
    assert(off + 4u <= RN_SCR);

    memcpy(&u, p + off, 4u);
    return u;
}

static int vcheck(void)
{
    uint32_t a0 = RN_HEAD, b0 = RN_HEAD + GAP, c0 = RN_HEAD + 2u * GAP;
    uint32_t changed = 0u, wrong = 0u;

    assert(GAP != 0u);
    assert(NBUF <= LT_MAX_KPRM);

    for (uint32_t i = 0; i < GAP / 4u && c0 + i * 4u + 4u <= RN_SCR; i++) {
        float a, b, e, c;

        if (f32u(SCR, c0 + i * 4u) == f32u(SEED, c0 + i * 4u)) continue;
        changed++;
        if (NBUF < 3u) continue;
        { uint32_t ua = f32u(SEED, a0 + i * 4u); memcpy(&a, &ua, 4u); }
        { uint32_t ub = f32u(SEED, b0 + i * 4u); memcpy(&b, &ub, 4u); }
        { uint32_t uc = f32u(SCR,  c0 + i * 4u); memcpy(&c, &uc, 4u); }
        e = a + b;
        if (memcmp(&e, &c, 4u) != 0) wrong++;
    }
    if (changed == 0u) { fprintf(stderr, "        the kernel wrote nothing\n"); return 1; }
    if (NBUF >= 3u && wrong != 0u) {
        fprintf(stderr, "        %u of %u written lanes are not a + b\n", wrong, changed);
        return 1;
    }
    return 0;
}

static int verdict(const char *name, const char *on)
{
    if (DOCTOR) return vcheck();
    report(name, on);
    return shand();
}

/* ---- One launch on this CPU ---- */

static int args1(const char *name, uint32_t fn)
{
    assert(name != NULL);
    assert(ISA != LT_ISA_UNK);

    memcpy(SCR, SEED, RN_SCR);
    memset(&LN, 0, sizeof LN);
    if (B.gmem > LT_MAX_GDAT) return -1;
    memcpy(GSEG, B.gdat, B.gmem);
    LN.gmem = (uint64_t)(uintptr_t)GSEG;
    GAP = 0u;
    if (ISA == LT_ISA_TTX) {
        LN.acc = (uint64_t)(uintptr_t)(SCR + RN_HEAD);
        NBUF   = 1u;
        GAP    = LT_T_DSIZE;
        return 0;
    }
    if (ISA == LT_ISA_PTX) {
        if (aptx(fn, (uint64_t)(uintptr_t)(SCR + RN_HEAD)) != 0) return -1;
        return NSARG != 0u ? sptx(fn) : 0;
    }
    if (aprm(name) != 0) return -1;
    return NSARG != 0u ? sprm() : 0;
}

/* ---- What the kernel printed ---- */

static void prdrn(void)
{
    lt_prng_t r[2];
    uint32_t  n, lost;

    assert(B.psz <= LT_MAX_GDAT);
    assert(B.pat <= LT_MAX_GDAT - B.psz);

    if (B.psz == 0u) return;
    r[0].at = (uint64_t)(uintptr_t)GSEG; r[0].len = LT_MAX_GDAT; r[0].p = GSEG;
    r[1].at = (uint64_t)(uintptr_t)SCR;  r[1].len = RN_SCR;      r[1].p = SCR;
    n = lt_bprn(GSEG + B.pat, B.psz, r, 2u, PRO, (uint32_t)sizeof PRO, &lost);
    if (n != 0u) fwrite(PRO, 1u, n, stdout);
    if (lost != 0u)
        fprintf(stderr, "ltrun: %u printf records did not fit and were dropped\n",
                lost);
}

static int launch(const char *name, int64_t bud)
{
    assert(name != NULL);
    assert(BLOCKS != 0u);

    LN.lsz[0] = LANES;
    LN.gsz[0] = BLOCKS;
    LN.lsz[1] = LN.lsz[2] = 1u;
    LN.gsz[1] = LN.gsz[2] = 1u;
    if (bud >= 0) lt_dbbud(bud);
    lt_wclr();
    for (uint32_t g = 0; g < BLOCKS; g++) {
        LN.gid[0] = g;
        GRP       = g;
        if (go() != LT_OK) { prdrn(); refuse("the run", name); return 1; }
        if (bud >= 0 && lt_dbhit()) break;
    }
    prdrn();
    return 0;
}

static int replay(const char *name, uint32_t fn);

/* ---- One kernel on this CPU ---- */

static int runcpu(const char *name, uint32_t fn)
{
    lt_xreq_t q;

    assert(name != NULL);
    assert(ISA != LT_ISA_UNK);

    memset(&q, 0, sizeof q);
    q.isa  = ISA;
    q.tgt  = TGT;
    q.img  = (ISA == LT_ISA_PTX || ISA == LT_ISA_TTX) ? NULL : &M;
    q.mod  = (ISA == LT_ISA_PTX) ? &PM : NULL;
    q.fn   = fn;
    q.name = name;
    if (ISA == LT_ISA_SASS) q.opt = LT_NV_PBASE;
    if (ISA == LT_ISA_TTX) {
        q.code = (const uint8_t *)TW;
        q.n    = NTW * 4u;
        q.tcfg = &TCFG;
    }

    lt_wclr();
    if (lt_xlate(&B, &q) != LT_OK) { refuse("the front end", name); return 1; }
    if (!QUIET && !DOCTOR)
        printf("ltrun: %s is %u operations, %u values, %u labels\n", name,
               B.nins, B.nval, B.nlbl);

    if (BUDG >= 0) {
        lt_dbarm(1);
        lt_dbfnc(0u, (uint64_t)(uintptr_t)SCR, (uint64_t)(uintptr_t)SCR + RN_SCR);
        lt_dbfnc(1u, (uint64_t)(uintptr_t)PBLK, (uint64_t)(uintptr_t)PBLK + RN_PRM);
    }
    lt_wclr();
    if (emit() != LT_OK) { refuse("the host back end", name); return 1; }
    if (!QUIET && !DOCTOR)
        printf("ltrun: %s took it in %u bytes\n", hnam(), hlen());

    if (args1(name, fn) || launch(name, BUDG)) return 1;
    if (BUDG >= 0) return replay(name, fn);
    NRAN++;
    return verdict(name, hnam());
}

/* ---- One kernel on a card: shared scratch fill ---- */

static int cprm(const char *name, uint64_t base)
{
    uint32_t used = 0u;

    assert(name != NULL);
    assert(ISA == LT_ISA_SASS);

    memset(&PR, 0, sizeof PR);
    GAP = 0u;
    if (shape(name) != LT_OK) {
        refuse("the front end", "to say what parameters this kernel takes");
        return -1;
    }
    NBUF = lt_kbufs(&PR);
    GAP  = lt_kgap(&PR, RN_SCR - RN_HEAD);
    if (GAP == 0u) {
        fprintf(stderr, "ltrun: %s wants %u buffers and %u bytes of scratch "
                "will not divide that far\n", name, NBUF, RN_SCR - RN_HEAD);
        NREF++;
        return -1;
    }
    memset(PBLK, 0, sizeof PBLK);
    if (lt_kfill(PBLK, (uint32_t)sizeof PBLK, &used, &PR, base, GAP) != LT_OK) {
        refuse("the parameter block", "to be filled");
        return -1;
    }
    return 0;
}

/* ---- One kernel on the NVIDIA card, through the driver ---- */

typedef unsigned long long CUdptr;
typedef int CUresult;
typedef CUresult (*ck_ctx_t)(void **, unsigned, int);
typedef CUresult (*ck_dtor_t)(void *);
typedef CUresult (*ck_modl_t)(void **, const void *);
typedef CUresult (*ck_func_t)(void **, void *, const char *);
typedef CUresult (*ck_alloc_t)(CUdptr *, size_t);
typedef CUresult (*ck_h2d_t)(CUdptr, const void *, size_t);
typedef CUresult (*ck_d2h_t)(void *, CUdptr, size_t);
typedef CUresult (*ck_lnch_t)(void *, unsigned, unsigned, unsigned,
                              unsigned, unsigned, unsigned, unsigned,
                              void *, void **, void **);
typedef CUresult (*ck_sync_t)(void);
typedef CUresult (*ck_estr_t)(CUresult, const char **);

static ck_ctx_t   cu_ctx;
static ck_modl_t  cu_modl;
static ck_dtor_t  cu_umod;
static ck_func_t  cu_func;
static ck_alloc_t cu_alloc;
static ck_h2d_t   cu_h2d;
static ck_d2h_t   cu_d2h;
static ck_lnch_t  cu_lnch;
static ck_sync_t  cu_sync;
static ck_estr_t  cu_estr;

static void      *NCTX;
static CUdptr     NDSCR, NDPRM;
static lt_skd_t   KD;
static lt_vmap_t  VM;
static lt_slw_t   SL;
static lt_nmod_t  NM;
static uint8_t    CUB[LT_MAX_NVCODE + 4096u];
static uint32_t   CULEN;

static int nvbind(void)
{
    union { hdfn_t f; ck_ctx_t c; ck_dtor_t d; ck_modl_t m; ck_func_t fn;
            ck_alloc_t a; ck_h2d_t h; ck_d2h_t o; ck_lnch_t l; ck_sync_t s;
            ck_estr_t e; } u;

    u.f = hdsym("cuCtxCreate_v2");        cu_ctx   = u.c;
    u.f = hdsym("cuModuleLoadData");      cu_modl  = u.m;
    u.f = hdsym("cuModuleUnload");        cu_umod  = u.d;
    u.f = hdsym("cuModuleGetFunction");   cu_func  = u.fn;
    u.f = hdsym("cuMemAlloc_v2");         cu_alloc = u.a;
    u.f = hdsym("cuMemcpyHtoD_v2");       cu_h2d   = u.h;
    u.f = hdsym("cuMemcpyDtoH_v2");       cu_d2h   = u.o;
    u.f = hdsym("cuLaunchKernel");        cu_lnch  = u.l;
    u.f = hdsym("cuCtxSynchronize");      cu_sync  = u.s;
    u.f = hdsym("cuGetErrorString");      cu_estr  = u.e;
    return (cu_ctx && cu_modl && cu_func && cu_alloc && cu_h2d && cu_d2h
            && cu_lnch && cu_sync) ? 0 : 1;
}

static const char *nvwhy(CUresult r)
{
    const char *s = NULL;

    if (cu_estr != NULL && cu_estr(r, &s) == 0 && s != NULL) return s;
    return "no description";
}

static int nvbuild(const char *name)
{
    lt_stgt_t sm;

    lt_wclr();
    if (lt_skd(&KD, &M, name, LT_NV_PBASE) != LT_OK || lt_stgt(&M, &sm) != LT_OK) {
        refuse("the front end", name);
        return 1;
    }
    lt_bini(&B);
    lt_vini(&VM);
    lt_slini(&SL, &B, &VM, sm, &KD);
    lt_wclr();
    if (lt_slimg(&SL, &M, name) != LT_OK) { refuse("the SASS front end", name); return 1; }

    lt_nini(&NM, name, 1u);
    lt_wclr();
    if (lt_nemit(&NM, &B) != LT_OK) { refuse("the NVIDIA back end", name); return 1; }
    lt_wclr();
    if (lt_nvcub(CUB, (uint32_t)sizeof CUB, &CULEN, &NM.k, NM.code, NM.clen) != LT_OK) {
        refuse("the cubin packer", name);
        return 1;
    }
    return 0;
}

static int nvup(void)
{
    if (cu_ctx(&NCTX, 0u, 0) != 0) { fprintf(stderr, "ltrun: the card gave no context\n"); return 1; }
    if (cu_alloc(&NDSCR, RN_SCR) != 0 || cu_alloc(&NDPRM, RN_PRM) != 0) {
        fprintf(stderr, "ltrun: the card would not give memory\n");
        return 1;
    }
    return 0;
}

static int nvlaunch(void *fn, uint32_t smem)
{
    void  *xtra[5];
    size_t n = 8u;

    memcpy(CBLK, &NDPRM, 8u);
    xtra[0] = (void *)(uintptr_t)1u;
    xtra[1] = CBLK;
    xtra[2] = (void *)(uintptr_t)2u;
    xtra[3] = &n;
    xtra[4] = (void *)(uintptr_t)0u;
    return cu_lnch(fn, BLOCKS, 1u, 1u, LANES, 1u, 1u, smem, NULL, NULL, xtra);
}

static int runnv(const char *name)
{
    void    *mod = NULL, *fn = NULL;
    CUresult r;

    assert(name != NULL);
    assert(HD.nvok != 0);

    if (ISA != LT_ISA_SASS) {
        fprintf(stderr, "ltrun: the NVIDIA card path takes a cubin; %s is "
                "another ISA, run it on the CPU\n", name);
        NREF++;
        return 1;
    }
    if (nvbind() != 0) { fprintf(stderr, "ltrun: the driver is missing an entry point\n"); return 1; }
    if (nvbuild(name)) return 1;
    if (nvup()) return 1;
    if (cprm(name, (uint64_t)NDSCR + RN_HEAD)) return 1;

    if (cu_modl(&mod, CUB) != 0) { fprintf(stderr, "ltrun: the card rejected our cubin\n"); return 1; }
    if (cu_func(&fn, mod, name) != 0) { fprintf(stderr, "ltrun: no %s in it\n", name); cu_umod(mod); return 1; }

    r = cu_h2d(NDSCR, SEED, RN_SCR);
    if (r == 0) r = cu_h2d(NDPRM, PBLK, sizeof PBLK);
    if (r == 0) r = nvlaunch(fn, KD.smem);
    if (r == 0) r = cu_sync();
    if (r == 0) r = cu_d2h(GOT, NDSCR, RN_SCR);
    cu_umod(mod);
    if (r != 0) {
        fprintf(stderr, "ltrun: the card said %d, %s\n", r, nvwhy(r));
        NREF++;
        return r == cudaErrorIllegalAddress ? RN_CFLT : 1;
    }
    memcpy(SCR, GOT, RN_SCR);
    NRAN++;
    return verdict(name, HD.nvnm[0] ? HD.nvnm : "the NVIDIA card");
}

/* ---- One kernel on the AMD card, through ROCm ---- */

#ifdef LT_ROCM

typedef int hipError_t;
extern hipError_t hipInit(unsigned);
extern hipError_t hipGetDeviceCount(int *);
extern hipError_t hipSetDevice(int);
extern hipError_t hipMalloc(void **, size_t);
extern hipError_t hipFree(void *);
extern hipError_t hipMemcpyHtoD(void *, const void *, size_t);
extern hipError_t hipMemcpyDtoH(void *, const void *, size_t);
extern hipError_t hipModuleLoadData(void **, const void *);
extern hipError_t hipModuleGetFunction(void **, void *, const char *);
extern hipError_t hipModuleLaunchKernel(void *, unsigned, unsigned, unsigned,
                                        unsigned, unsigned, unsigned, unsigned,
                                        void *, void **, void **);
extern hipError_t hipDeviceSynchronize(void);
extern const char *hipGetErrorString(hipError_t);

static lt_amod_t A;

static int amck(const char *what, hipError_t e)
{
    if (e == 0) return 0;
    fprintf(stderr, "ltrun: %s: %s\n", what, hipGetErrorString(e));
    return 1;
}

static int amsync(void)
{
    hipError_t e = hipDeviceSynchronize();

    if (amck("sync", e) == 0) return 0;
    NREF++;
    return e == cudaErrorIllegalAddress ? RN_CFLT : 1;
}

static int ambuild(const char *name, uint32_t fn)
{
    lt_stgt_t sm;
    lt_xreq_t q;

    lt_wclr();
    if (ISA == LT_ISA_PTX) {
        memset(&q, 0, sizeof q);
        q.isa  = ISA;
        q.tgt  = TGT;
        q.mod  = &PM;
        q.fn   = fn;
        q.name = name;
        if (lt_xlate(&B, &q) != LT_OK) { refuse("the PTX front end", name); return 1; }
    } else {
        if (lt_skd(&KD, &M, name, LT_NV_PBASE) != LT_OK || lt_stgt(&M, &sm) != LT_OK) {
            refuse("the front end", name);
            return 1;
        }
        lt_bini(&B);
        lt_vini(&VM);
        lt_slini(&SL, &B, &VM, sm, &KD);
        lt_wclr();
        if (lt_slimg(&SL, &M, name) != LT_OK) { refuse("the SASS front end", name); return 1; }
    }

    lt_aini(&A, LT_G_GFX942);
    lt_wclr();
    if (lt_aemit(&A, &B) != LT_OK || lt_ahsa(&A, name) != LT_OK) {
        refuse("the gfx942 back end", name);
        return 1;
    }
    return 0;
}

static int runamd(const char *name, uint32_t kfn)
{
    void    *mod = NULL, *fn = NULL, *dscr = NULL, *dblk = NULL, *dgbl = NULL;
    struct { void *p; void *g; } ref;
    void    *cfg[5];
    size_t   sz;
    int      nd = 0;

    assert(name != NULL);
    assert(HD.amdok != 0);

    if (ISA != LT_ISA_SASS && ISA != LT_ISA_PTX) {
        fprintf(stderr, "ltrun: the AMD card path takes a cubin or PTX; %s is "
                "another ISA, run it on the CPU\n", name);
        NREF++;
        return 1;
    }
    if (ambuild(name, kfn)) return 1;
    if (amck("init", hipInit(0u))) return 1;
    if (amck("count", hipGetDeviceCount(&nd)) || amck("setdev", hipSetDevice(0))) return 1;
    if (amck("load", hipModuleLoadData(&mod, A.obj))) return 1;
    if (amck("getfunc", hipModuleGetFunction(&fn, mod, name))) return 1;
    if (amck("malloc", hipMalloc(&dscr, RN_SCR))) return 1;
    if (amck("htod", hipMemcpyHtoD(dscr, SEED, RN_SCR))) return 1;

    cfg[0] = (void *)1; cfg[2] = (void *)2;
    cfg[3] = &sz;       cfg[4] = (void *)3;
    if (ISA == LT_ISA_PTX) {
        memset(&LN, 0, sizeof LN);
        if (aptx(kfn, (uint64_t)(uintptr_t)dscr + RN_HEAD)) return 1;
        if (A.narg + A.gbl > LT_MAX_KARG) { refuse("the launch", name); return 1; }
        if (A.gbl) {
            if (amck("gmalloc", hipMalloc(&dgbl, A.gsz ? A.gsz : 1u))) return 1;
            if (amck("ghtod", hipMemcpyHtoD(dgbl, A.gdat, A.gsz))) return 1;
            LN.arg[A.narg] = (uint64_t)(uintptr_t)dgbl;
        }
        sz     = (size_t)(A.narg + A.gbl) * 8u;
        cfg[1] = LN.arg;
    } else {
        if (cprm(name, (uint64_t)(uintptr_t)dscr + RN_HEAD)) return 1;
        if (amck("malloc", hipMalloc(&dblk, sizeof PBLK))) return 1;
        if (amck("htod", hipMemcpyHtoD(dblk, PBLK, sizeof PBLK))) return 1;
        if (1u + A.gbl > LT_MAX_KARG) { refuse("the launch", name); return 1; }
        ref.p = dblk;
        ref.g = NULL;
        if (A.gbl) {
            if (amck("gmalloc", hipMalloc(&dgbl, A.gsz ? A.gsz : 1u))) return 1;
            if (amck("ghtod", hipMemcpyHtoD(dgbl, A.gdat, A.gsz))) return 1;
            ref.g = dgbl;
        }
        sz     = (size_t)(1u + A.gbl) * 8u;
        cfg[1] = &ref;
    }
    if (amck("launch", hipModuleLaunchKernel(fn, BLOCKS, 1u, 1u, LANES, 1u, 1u, 0u, NULL, NULL, cfg))) return 1;
    { int s = amsync(); if (s != 0) return s; }
    if (amck("dtoh", hipMemcpyDtoH(GOT, dscr, RN_SCR))) return 1;
    (void)hipFree(dscr);
    if (dblk != NULL) (void)hipFree(dblk);
    if (dgbl != NULL) (void)hipFree(dgbl);
    memcpy(SCR, GOT, RN_SCR);
    NRAN++;
    return verdict(name, HD.amdnm[0] ? HD.amdnm : "the AMD card");
}
#endif /* LT_ROCM */

/* ---- What a replay writes down ---- */

#if defined(__x86_64__) || defined(_M_X64)

static lt_blk_t GB;

static lt_abd_t  AB;
static uint64_t  VALS[LT_MAX_AVAL];
static uint32_t  PATHS[RN_PATH];
static char      WHAT[160];

static const char *isanm(void)
{
    assert(ISA != LT_ISA_UNK);
    assert(ISA != LT_ISA_COUNT);

    if (ISA == LT_ISA_SASS) return "sass";
    if (ISA == LT_ISA_GCN)  return "gcn";
    if (ISA == LT_ISA_TTX)  return "ttx";
    return "ptx";
}

static void sdis(char *out, uint32_t n, const lt_sinst_t *i)
{
    uint32_t p;
    int      k;

    assert(out != NULL && i != NULL);
    assert(n > 1u);

    k = snprintf(out, n, "%s", i->mnem != NULL ? i->mnem : "?");
    p = (k < 0) ? 0u : (uint32_t)k;
    if (p < n && i->on[LT_SN_DST] != 0u) {
        k = snprintf(out + p, n - p, " R%llu",
                     (unsigned long long)i->f[LT_SN_DST]);
        p += (k < 0) ? 0u : (uint32_t)k;
    }
    for (uint32_t j = 0; j < 3u && p < n; j++) {
        const lt_ssrc_t *v = &i->src[j];

        k = 0;
        switch (v->kind) {
        case LT_SK_REG:  k = snprintf(out + p, n - p, " R%u", v->reg); break;
        case LT_SK_UREG: k = snprintf(out + p, n - p, " UR%u", v->reg); break;
        case LT_SK_IMM:  k = snprintf(out + p, n - p, " #%#x", v->imm); break;
        case LT_SK_CB:   k = snprintf(out + p, n - p, " c[%u][%#x]", v->cbi,
                                      v->cbo); break;
        case LT_SK_NONE:
        case LT_SK_COUNT:
        default:         break;
        }
        p += (k < 0) ? 0u : (uint32_t)k;
    }
}

static void sword(const char *name, uint32_t at)
{
    char       txt[LT_MAX_ATXT];
    lt_stgt_t  sm;
    lt_sinst_t si;
    uint64_t   lo, hi;
    uint32_t   hit = 0u, f1 = 0u;

    assert(name != NULL);
    assert(ISA == LT_ISA_SASS);

    lt_bini(&GB);
    lt_vini(&VM);
    if (lt_skd(&KD, &M, name, LT_NV_PBASE) != LT_OK
        || lt_stgt(&M, &sm) != LT_OK) return;
    lt_slini(&SL, &GB, &VM, sm, &KD);
    if (lt_slgrf(&SL, &M, name) != LT_OK) return;
    for (uint32_t f = 0; f < SL.nfn && f < LT_MAX_SFN; f++) {
        if (at > SL.fn[f].size || SL.fn[f].size - at < 16u) continue;
        if (SL.fn[f].sym < M.nsym)
            lt_abfn(&AB, lt_ynam(&M, &M.syms[SL.fn[f].sym]), at);
        hit++;
        f1 = f;
    }
    if (hit != 1u) {
        lt_abat(&AB, at, NULL, 0u, hit == 0u
                ? "(no function the kernel reaches is that long)"
                : "(the offset lies in more than one function it reaches)");
        return;
    }
    memcpy(&lo, SL.fn[f1].p + at, 8u);
    memcpy(&hi, SL.fn[f1].p + at + 8u, 8u);
    if (lt_sdec(&si, lo, hi, sm) == LT_OK) sdis(txt, (uint32_t)sizeof txt, &si);
    else (void)snprintf(txt, sizeof txt, "(did not decode)");
    lt_abat(&AB, at, SL.fn[f1].p + at, 16u, txt);
}

static void gword(const char *name, uint32_t at)
{
    char      txt[LT_MAX_ATXT];
    lt_gkd_t  kd;
    lt_inst_t gi;
    uint32_t  w[4], n;

    assert(name != NULL);
    assert(ISA == LT_ISA_GCN);

    lt_abfn(&AB, name, at);
    if (lt_gkd(&kd, &M, name) != LT_OK || kd.code > M.size
        || kd.size > M.size - kd.code || at > kd.size || kd.size - at < 4u) {
        lt_abat(&AB, at, NULL, 0u, "(the offset lies outside the kernel's code)");
        return;
    }
    n = (kd.size - at >= 16u) ? 16u : ((kd.size - at) & ~3u);
    memset(w, 0, sizeof w);
    memcpy(w, M.data + kd.code + at, n);
    if (lt_gdec(&gi, w, n / 4u, (lt_gtgt_t)TGT) == LT_OK && gi.mnem != NULL)
        (void)snprintf(txt, sizeof txt, "%s", gi.mnem);
    else
        (void)snprintf(txt, sizeof txt, "(did not decode)");
    lt_abat(&AB, at, M.data + kd.code + at, 4u, txt);
}

static void pword(const char *name, uint32_t line)
{
    char     txt[LT_MAX_ATXT];
    uint32_t ln = 1u, k = 0u, j = 0u;

    assert(name != NULL);
    assert(ISA == LT_ISA_PTX);

    lt_abfn(&AB, name, line);
    for (; k < RN_TXT && TXT[k] != '\0' && ln < line; k++)
        if (TXT[k] == '\n') ln++;
    while (k < RN_TXT && (TXT[k] == ' ' || TXT[k] == '\t')) k++;
    for (; k < RN_TXT && TXT[k] != '\0' && TXT[k] != '\n'
           && j + 1u < sizeof txt; k++)
        txt[j++] = TXT[k];
    txt[j] = '\0';
    lt_abat(&AB, line, NULL, 0u,
            (ln == line && j != 0u) ? txt : "(no such line in the PTX)");
}

static int teaof(const lt_bin_t *n, uint64_t *tea)
{
    int32_t b, o;

    assert(n != NULL && tea != NULL);
    assert(HX.stride != 0u);

    if (n->op == (uint8_t)LT_IR_LOAD || lt_ir_ops[n->op].cls == LT_IC_ATOM) {
        b = n->a[1];
        o = n->a[2];
    } else if (n->op == (uint8_t)LT_IR_STORE) {
        b = n->a[0];
        o = n->a[1];
    } else {
        return 0;
    }
    *tea = lt_xval(&HX, &LN, b) + lt_xval(&HX, &LN, o);
    return 1;
}

static void abmap(void)
{
    char     lab[LT_MAX_ALAB];
    uint64_t s = (uint64_t)(uintptr_t)SCR;
    uint64_t w = (HX.wlan != 0u) ? HX.wlan : 1u;

    assert(HX.stride != 0u);
    assert(NBUF <= LT_MAX_KPRM);

    lt_abtrk(&AB, s, RN_HEAD, LT_ABF_RW, "scratch head");
    for (uint32_t j = 0; j < NBUF && j + 4u < LT_MAX_AMAP; j++) {
        (void)snprintf(lab, sizeof lab, "buffer %u", j);
        lt_abtrk(&AB, s + RN_HEAD + (uint64_t)j * GAP, GAP, LT_ABF_RW, lab);
    }
    if (ISA != LT_ISA_PTX)
        lt_abtrk(&AB, (uint64_t)(uintptr_t)PBLK, PR.size, LT_ABF_ARG,
                 "parameter block");
    lt_abtrk(&AB, LN.slab,
             ((LANES + w - 1u) / w) * w * HX.stride + HX.smem + LN.dsh,
             LT_ABF_RW, "lane frames");
    if (B.gmem != 0u)
        lt_abtrk(&AB, LN.gmem, B.gmem, LT_ABF_RW, "global segment");
}

static void abnear(uint64_t tea)
{
    assert(AB.nmap <= LT_MAX_AMAP);
    assert(LT_MAX_ANEAR >= 16u);

    lt_abtea(&AB, tea);
    for (uint32_t k = 0; k < AB.nmap && k < LT_MAX_AMAP; k++) {
        const lt_areg_t *r = &AB.map[k];
        uint64_t         from, left;

        if (tea < r->base || tea - r->base >= r->size) continue;
        from = (tea - r->base >= 16u) ? r->base + ((tea - r->base - 16u) & ~3ull)
                                      : r->base;
        left = r->base + r->size - from;
        lt_abnr(&AB, r->lab, tea - r->base, from, (const void *)(uintptr_t)from,
                left > LT_MAX_ANEAR ? LT_MAX_ANEAR : (uint32_t)left);
        return;
    }
    lt_abnr(&AB, "", 0u, 0u, NULL, 0u);
}

static void abvals(void)
{
    uint32_t n = (B.nval < LT_MAX_AVAL) ? B.nval : LT_MAX_AVAL;

    assert(B.nval <= LT_MAX_BVAL);
    assert(HX.nval == B.nval || HX.nval != 0u);

    for (uint32_t v = 0; v < n; v++) VALS[v] = lt_xval(&HX, &LN, (int32_t)v);
    lt_abval(&AB, VALS, B.nval);
}

static void abkd(const char *name, uint32_t fn)
{
    uint32_t grid[3] = { BLOCKS, 1u, 1u }, blk[3] = { LANES, 1u, 1u };
    lt_akd_t kd;

    assert(name != NULL);
    assert(ISA != LT_ISA_UNK);

    if (ISA == LT_ISA_PTX) {
        uint32_t np = PM.fns[fn].nparam;

        lt_abdsp(&AB, grid, blk, LN.arg,
                 (np < LT_MAX_KARG ? np : LT_MAX_KARG) * 8u);
        return;
    }
    lt_abdsp(&AB, grid, blk, PBLK, PR.size);
    if (ISA != LT_ISA_SASS || lt_skd(&KD, &M, name, LT_NV_PBASE) != LT_OK)
        return;
    kd.entry = KD.code;
    kd.size  = KD.size;
    kd.cbank = KD.cbank;
    kd.cbase = KD.cbase;
    kd.psize = KD.psize;
    kd.smem  = KD.smem;
    kd.lmem  = KD.lmem;
    lt_abkd(&AB, &kd);
}

static void abwhy(int how, uint32_t lane, const lt_bin_t *n, uint32_t at)
{
    const char *from = (FROM != NULL) ? FROM : "cpu";

    assert((how & 1) == 0 || n != NULL);
    assert(WHAT[sizeof WHAT - 1u] == '\0');

    lt_wclr();
    if ((how & 1) == 0) {
        (void)snprintf(WHAT, sizeof WHAT, "%llu operations here after the "
                       "fault on %s", (unsigned long long)lt_dbran(), from);
        lt_wput(LT_W_CCLEAN, LT_EBAD, WHAT, 0u, 0u, 0u);
        return;
    }
    (void)snprintf(WHAT, sizeof WHAT, "lane %u of group %u before operation "
                   "%u, %s.%s, %s, first on %s", lane, GRP, at, lt_irnm(n->op),
                   lt_itnm(n->ty), (how & 2) != 0
                   ? "reaching outside every region of the launch"
                   : "where this CPU faulted", from);
    lt_wput(strcmp(from, "cpu") != 0 ? LT_W_CFAULT : LT_W_HFAULT, LT_EBAD,
            WHAT, n->line, 0u, 0u);
}

static void abfill(const char *name, uint32_t fn, int how, uint32_t lane,
                   uint32_t at, uint32_t n)
{
    uint64_t tea = 0u;
    int      hit = how & 1;

    assert(name != NULL);
    assert(hit == 0 || at < B.nins);

    abwhy(how, lane, hit ? &B.ins[at] : NULL, at);
    lt_abini(&AB);
    lt_abgst(&AB, isanm(), NULL, name, FPATH);
    lt_abhst(&AB, "x86");
    lt_absnp(&AB);
    if (hit) {
        if (ISA == LT_ISA_SASS)     sword(name, B.ins[at].line);
        else if (ISA == LT_ISA_GCN) gword(name, B.ins[at].line);
        else                        pword(name, B.ins[at].line);
        lt_ablan(&AB, lane, GRP, at, lt_dbran());
        abvals();
    }
    lt_abpth(&AB, &B, PATHS, n);
    abkd(name, fn);
    abmap();
    if (hit && teaof(&B.ins[at], &tea)) abnear(tea);
}

static uint32_t steps(const char *name, uint32_t fn, uint32_t lane,
                      uint32_t grp)
{
    uint32_t n = 0u;

    assert(name != NULL);
    assert(RN_PATH > 1u);

    for (uint32_t k = RN_PATH - 1u; k > 0u; k--) {
        if (BUDG < (int64_t)k) continue;
        if (args1(name, fn) || launch(name, BUDG - (int64_t)k)) return n;
        if (!lt_dbhit() || lt_dblan() != lane || GRP != grp) continue;
        if (lt_dbop() < B.nins && n + 1u < RN_PATH) PATHS[n++] = lt_dbop();
    }
    return n;
}

static void abtell(const char *name, int hit, uint32_t lane, uint32_t at)
{
    assert(name != NULL);
    assert(ABP != NULL);

    if (!hit) {
        printf("ltrun: %s faulted on %s and ran clean on this CPU; abend %s "
               "is in %s\n", name, FROM != NULL ? FROM : "the card",
               lt_abnam(AB.code), ABP);
        return;
    }
    printf("ltrun: %s stopped in lane %u before operation %u, %s.%s at guest "
           "+0x%x", name, lane, at, lt_irnm(B.ins[at].op),
           lt_itnm(B.ins[at].ty), B.ins[at].line);
    if (AB.hastea)
        printf(", addressing 0x%llx %s", (unsigned long long)AB.tea,
               AB.nrlab[0] != '\0' ? AB.nrlab : "in no region of the launch");
    printf("; abend %s is in %s\n", lt_abnam(AB.code), ABP);
}

static int replay(const char *name, uint32_t fn)
{
    uint32_t lane = lt_dblan(), at = lt_dbop(), grp = GRP, n = 0u;
    int      hit  = lt_dbhit(), wild = lt_dbwld();

    assert(name != NULL);
    assert(BUDG >= 0);

    if (ABP == NULL) return hit ? 0 : RN_DONE;
    if (!hit && (FROM == NULL || strcmp(FROM, "cpu") == 0)) {
        fprintf(stderr, "ltrun: %s ran clean under the debugger, so the "
                "fault did not come back and there is no dump\n", name);
        return RN_DONE;
    }
    if (hit && at >= B.nins) {
        fprintf(stderr, "ltrun: the stop in %s named no operation\n", name);
        return 1;
    }
    if (hit) {
        BUDG = (int64_t)lt_dbran();
        n    = steps(name, fn, lane, grp);
        PATHS[n++] = at;
    }
    if (args1(name, fn) || launch(name, BUDG)) return 1;
    abfill(name, fn, hit | (wild << 1), lane, at, n);
    if (lt_abfil(&AB, ABP) != 0) {
        fprintf(stderr, "ltrun: cannot write the abend dump to %s\n", ABP);
        return 1;
    }
    abtell(name, hit, lane, at);
    return 0;
}

#else

static int replay(const char *name, uint32_t fn)
{
    assert(name != NULL);
    assert(BUDG >= 0);

    (void)fn;
    if (ABP == NULL) return lt_dbhit() ? 0 : RN_DONE;
    fprintf(stderr, "ltrun: the replay of %s reads lane values through the "
            "x86-64 back end, and this CPU runs another\n", name);
    return 1;
}

#endif

/* ---- One kernel under the emulator ---- */

static uint32_t finds(uint32_t g)
{
    assert(EM.nfnd <= LT_MAX_EFND);
    assert(g < BLOCKS);

    for (uint32_t k = 0u; k < EM.nfnd; k++) {
        const lt_efnd_t *f = &EM.fnd[k];

        printf("ltrun: ");
        if (BLOCKS > 1u) printf("block %u, ", g);
        printf("0x%04X%s%s: %s (from 0x%04X)\n", f->at,
               f->reg != NULL ? " " : "", f->reg != NULL ? f->reg : "",
               lt_wtext(f->why), f->src);
    }
    if (EM.lost != 0u) printf("ltrun: block %u, %u more not kept\n", g, EM.lost);
    return EM.nfnd + EM.lost;
}

static void emwhy(void)
{
    static char what[96];
    uint32_t    at = lt_dbop();

    assert(what[sizeof what - 1u] == '\0');
    assert(B.nins <= LT_MAX_BINS);

    if (!lt_dbhit() || !lt_dbwld() || at >= B.nins) return;
    lt_wclr();
    (void)snprintf(what, sizeof what, "lane %u before operation %u, %s.%s",
                   lt_dblan(), at, lt_irnm(B.ins[at].op),
                   lt_itnm(B.ins[at].ty));
    lt_wput(LT_W_EMWILD, LT_EBAD, what, B.ins[at].line, 0u, 0u);
}

static int runemu(const char *name, uint32_t fn)
{
    uint32_t nf = 0u;

    assert(name != NULL);
    assert(BLOCKS != 0u);

    if (ISA != LT_ISA_GCN && ISA != LT_ISA_SASS && ISA != LT_ISA_PTX
        && ISA != LT_ISA_TTX) {
        fprintf(stderr, "ltrun: the emulator takes AMDGCN, SASS, PTX and "
                "Tensix, and %s is none of them\n", name);
        NREF++;
        return 1;
    }
    lt_wclr();
    EM.seed = ESEED;
    if ((ISA == LT_ISA_GCN  ? lt_emlow(&EM, &B, &M, name, (lt_gtgt_t)TGT)
         : ISA == LT_ISA_PTX ? lt_emptx(&EM, &B, &PM, fn)
         : ISA == LT_ISA_TTX ? lt_emttx(&EM, &B, TW, NTW, TARCH, &TCFG)
         : lt_emsas(&EM, &B, &M, name, (lt_stgt_t)TGT, LT_NV_PBASE)) != LT_OK
        || lt_ivini(&IV, &B) != LT_OK) { refuse("the emulator", name); return 1; }
    if (args1(name, fn)) return 1;
    LN.lsz[0] = LANES;
    LN.gsz[0] = BLOCKS;
    LN.lsz[1] = LN.lsz[2] = 1u;
    LN.gsz[1] = LN.gsz[2] = 1u;
    lt_dbarm(1);
    lt_dbbud(INT64_MAX);
    lt_dbfnc(0u, (uint64_t)(uintptr_t)SCR, (uint64_t)(uintptr_t)SCR + RN_SCR);
    lt_dbfnc(1u, (uint64_t)(uintptr_t)PBLK, (uint64_t)(uintptr_t)PBLK + RN_PRM);
    for (uint32_t g = 0u; g < BLOCKS; g++) {
        lt_res_t rc;

        LN.gid[0] = g;
        EM.seed   = ESEED + g;
        rc = lt_emrun(&EM, &IV, &LN);
        nf += finds(g);
        if (rc != LT_OK && EM.nfnd == 0u) {
            emwhy();
            lt_dbarm(0);
            refuse("the emulator", name);
            return 1;
        }
    }
    lt_dbarm(0);
    if (!QUIET) printf("ltrun: emulated, %u problem%s\n", nf, nf == 1u ? "" : "s");
    NRAN++;
    if (verdict(name, "the emulator") != 0) return 1;
    return nf != 0u;
}

/* ---- One kernel on the picked host ---- */

static int one(const char *name, uint32_t fn)
{
    assert(name != NULL);
    assert(ISA != LT_ISA_UNK);

    lt_wclr();
    if (ISA == LT_ISA_TTX && !HOSTSET) HOST = HD_CPU;
    if (sgate() != 0) return 1;
    if (EMU) return runemu(name, fn);
    if (HOST == HD_NV)  return runnv(name);
#ifdef LT_ROCM
    if (HOST == HD_AMD) return runamd(name, fn);
#else
    if (HOST == HD_AMD) {
        fprintf(stderr, "ltrun: this build has no ROCm, so no AMD card path\n");
        NREF++;
        return 1;
    }
#endif
    if (hnam() == NULL) {
        fprintf(stderr, "ltrun: no back end that executes on this CPU\n");
        NREF++;
        return 1;
    }
    return runcpu(name, fn);
}

/* ---- One kernel a process, so a faulting one costs a kernel ---- */

#define RN_AVN   (20u + RN_TSET + RN_SARG)
#define RN_AVW   512u

static char  AVB[RN_AVN][RN_AVW];
static char *AV[RN_AVN + 1u];
#ifdef _WIN32
static char  CMD[RN_AVN * (RN_AVW + 8u)];
static char  ONE[RN_AVW + 8u];
#endif

static void put(uint32_t k, const char *s)
{
    assert(k < RN_AVN);
    assert(s != NULL);

    (void)snprintf(AVB[k], RN_AVW, "%s", s);
    AV[k] = AVB[k];
}

static void nput(uint32_t k, uint32_t v)
{
    assert(k < RN_AVN);
    assert(v != 0u);

    (void)snprintf(AVB[k], RN_AVW, "%u", v);
    AV[k] = AVB[k];
}

#ifdef _WIN32
static int spawn(const char *name)
{
    STARTUPINFOA        si;
    PROCESS_INFORMATION pi;
    DWORD               st = 0u;

    assert(name != NULL);
    assert(AV[0] != NULL);

    CMD[0] = '\0';
    for (uint32_t k = 0; AV[k] != NULL && k < RN_AVN; k++) {
        (void)snprintf(ONE, sizeof ONE, "%s\"%s\"", k != 0u ? " " : "", AV[k]);
        (void)strncat(CMD, ONE, sizeof CMD - strlen(CMD) - 1u);
    }
    memset(&si, 0, sizeof si);
    si.cb = (DWORD)sizeof si;
    memset(&pi, 0, sizeof pi);
    if (CreateProcessA(AV[0], CMD, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)
        == 0) {
        fprintf(stderr, "ltrun: cannot re-run myself for %s\n", name);
        return 1;
    }
    (void)WaitForSingleObject(pi.hProcess, INFINITE);
    (void)GetExitCodeProcess(pi.hProcess, &st);
    (void)CloseHandle(pi.hThread);
    (void)CloseHandle(pi.hProcess);
    if (st >= 0x80000000u) return RN_CRSH;
    return (int)st;
}
#else
static int spawn(const char *name)
{
    pid_t p;
    int   st = 0;

    assert(name != NULL);
    assert(AV[0] != NULL);

    p = fork();
    if (p < 0) {
        fprintf(stderr, "ltrun: cannot fork for %s\n", name);
        return 1;
    }
    if (p == 0) {
#ifdef __linux__
        (void)personality(ADDR_NO_RANDOMIZE);
#endif
        (void)execv(AV[0], AV);
        _exit(127);
    }
    (void)waitpid(p, &st, 0);
    if (WIFSIGNALED(st)) return RN_CRSH;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}
#endif

static int kid(const char *name)
{
    int r = spawn(name);

    assert(name != NULL);
    assert(AV[0] != NULL);

    if (r == RN_CRSH) crash(name);
    return r;
}

/* ---- Which kernels a file holds ---- */

static const char *gnam(uint32_t i)
{
    const char *s;
    size_t      l;

    assert(i < M.nsym);
    assert(ISA == LT_ISA_GCN);

    s = lt_ynam(&M, &M.syms[i]);
    l = strlen(s);
    if (l < 4u || l - 3u >= sizeof NAME || strcmp(s + l - 3u, ".kd") != 0)
        return NULL;
    memcpy(NAME, s, l - 3u);
    NAME[l - 3u] = '\0';
    return NAME;
}

static uint32_t nkern(void)
{
    assert(ISA != LT_ISA_UNK);
    assert(PM.nfn <= LT_MAX_PFN);

    if (ISA == LT_ISA_PTX)  return PM.nfn;
    if (ISA == LT_ISA_SASS) return lt_snkr(&M);
    if (ISA == LT_ISA_TTX)  return 1u;
    return M.nsym;
}

static const char *kname(uint32_t i)
{
    assert(i < RN_KERN);
    assert(ISA != LT_ISA_UNK);

    if (ISA == LT_ISA_PTX)  return PM.fns[i].name;
    if (ISA == LT_ISA_SASS) return lt_sknm(&M, i);
    if (ISA == LT_ISA_TTX)  return "ttx_main";
    return gnam(i);
}

/* ---- Loading ---- */

static uint32_t slurp(const char *path, void *into, uint32_t cap)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    assert(path != NULL);
    assert(into != NULL);

    if (f == NULL) {
        fprintf(stderr, "ltrun: cannot read %s\n", path);
        return 0u;
    }
    n = fread(into, 1u, cap, f);
    (void)fclose(f);
    return (uint32_t)n;
}

static int istext(uint32_t n)
{
    assert(n != 0u);
    assert(sizeof IMG == RN_IMG);

    return !(n >= 4u && IMG[0] == 0x7Fu && IMG[1] == 'E'
             && IMG[2] == 'L' && IMG[3] == 'F');
}

static int words(const char *path, uint32_t n)
{
    assert(path != NULL);
    assert(sizeof TW == RN_IMG);

    if ((n & 3u) != 0u) {
        fprintf(stderr, "ltrun: %s is %u bytes, and Tensix words come in "
                "fours\n", path, n);
        return -1;
    }
    memcpy(TW, IMG, n);
    NTW = n / 4u;
    ISA = LT_ISA_TTX;
    return 0;
}

static void reset(void)
{
    assert(TARCH != LT_T_UNK);
    assert(LT_TS_COUNT != 0u);

    lt_tcini(&TCFG, TARCH);
    for (uint32_t f = 0u; f < (uint32_t)LT_TS_COUNT; f++)
        (void)lt_tcset(&TCFG, f, 0u);
}

static int sniff(const char *path)
{
    uint32_t n = slurp(path, IMG, RN_IMG);

    assert(path != NULL);
    assert(ISA == LT_ISA_UNK);

    if (n == 0u) return -1;
    if (TARCH != LT_T_UNK) return words(path, n);
    if (istext(n)) {
        n = slurp(path, TXT, RN_TXT - 1u);
        TXT[n] = '\0';
        lt_wclr();
        if (lt_pmod(&PM, TXT, n) != LT_OK) {
            fprintf(stderr, "ltrun: %s is neither an ELF container nor PTX "
                    "this parser accepts. It wants an hsaco, a cubin or a "
                    "PTX file, or Tensix with the chip named after it: "
                    "wormhole or blackhole\n", path);
            dumpw();
            return -1;
        }
        ISA = LT_ISA_PTX;
        return 0;
    }
    lt_wclr();
    if (n < 4u || memcmp(IMG, "\177ELF", 4u) != 0) {
        fprintf(stderr, "ltrun: %s is not an ELF or PTX. If it is Tensix, "
                "name the chip after it: wormhole or blackhole\n", path);
        return -1;
    }
    if (lt_load(&M, IMG, n) != LT_OK) {
        fprintf(stderr, "ltrun: %s is an ELF this build will not load\n", path);
        dumpw();
        return -1;
    }
    ISA = M.isa;
    return 0;
}

static const char *chip(lt_tarch_t a)
{
    assert((uint32_t)a < (uint32_t)LT_T_COUNT);
    assert(LT_T_COUNT == 3u);

    return a == LT_T_BLACKHOLE ? "blackhole" : "wormhole";
}

static int tset1(const char *s)
{
    const char   *eq = strchr(s, '=');
    char         *end = NULL;
    unsigned long v;
    uint32_t      f, n;
    lt_res_t      rc;

    assert(s != NULL);
    assert(TARCH != LT_T_UNK);

    if (eq == NULL) return -1;
    n = (uint32_t)(eq - s);
    for (f = 0u; f < (uint32_t)LT_TS_COUNT; f++)
        if (strlen(lt_ttx_stnm[f]) == n && strncmp(lt_ttx_stnm[f], s, n) == 0)
            break;
    if (f >= (uint32_t)LT_TS_COUNT) {
        fprintf(stderr, "ltrun: %.*s is not a piece of Tensix state. The "
                "names are in spec/ttx/state.spec\n", (int)n, s);
        return -1;
    }
    v = strtoul(eq + 1, &end, 0);
    if (eq[1] == '\0' || end == NULL || *end != '\0' || v > 0xFFFFFFFFul) {
        fprintf(stderr, "ltrun: %s wants a number after the =\n", s);
        return -1;
    }
    rc = lt_tcset(&TCFG, f, (uint32_t)v);
    if (rc == LT_EISA) {
        fprintf(stderr, "ltrun: %s has no %.*s\n", chip(TARCH), (int)n, s);
        return -1;
    }
    if (rc != LT_OK) {
        fprintf(stderr, "ltrun: %lu does not fit in %.*s\n", v, (int)n, s);
        return -1;
    }
    return 0;
}

static int tsets(void)
{
    assert(TARCH != LT_T_UNK);
    assert(NTSET <= RN_TSET);

    for (uint32_t k = 0u; k < NTSET; k++)
        if (tset1(TSET[k]) != 0) return -1;
    return 0;
}

static int target(const char *path)
{
    lt_stgt_t sm;
    int       say = !INPROC && !DOCTOR;

    assert(path != NULL);
    assert(ISA != LT_ISA_UNK);

    if (ISA == LT_ISA_PTX) {
        if (say) printf("ltrun: %s is PTX, %u function%s\n", path, PM.nfn,
               PM.nfn == 1u ? "" : "s");
        return 0;
    }
    if (ISA == LT_ISA_TTX) {
        TGT = (uint32_t)TARCH;
        reset();
        if (tsets() != 0) { NREF++; return -1; }
        if (!LSET) LANES = 32u;
        if (say) {
            printf("ltrun: %s is %u Tensix words for %s, every config "
                   "field 0", path, NTW, chip(TARCH));
            for (uint32_t k = 0u; k < NTSET; k++)
                printf("%s %s", k == 0u ? " but" : ",", TSET[k]);
            printf("\n");
        }
        return 0;
    }
    if (ISA == LT_ISA_GCN) {
        TGT = (uint32_t)lt_gtgt(M.eflags);
        if (say) printf("ltrun: %s is AMDGCN, e_flags %#x\n", path, M.eflags);
        return 0;
    }
    if (ISA == LT_ISA_SASS) {
        if (lt_stgt(&M, &sm) != LT_OK) {
            fprintf(stderr, "ltrun: %s is a cubin for an SM this build has "
                    "not measured\n", path);
            dumpw();
            return -1;
        }
        TGT = (uint32_t)sm;
        if (say) printf("ltrun: %s is a cubin, %u kernel%s\n", path, lt_snkr(&M),
               lt_snkr(&M) == 1u ? "" : "s");
        return 0;
    }
    fprintf(stderr, "ltrun: %s holds an ISA with no front end here\n", path);
    return -1;
}

/* ---- Driving ---- */

static int listem(void)
{
    uint32_t n = nkern(), k = 0u;

    assert(ISA != LT_ISA_UNK);
    assert(n <= RN_KERN + n);

    for (uint32_t i = 0; i < n && i < RN_KERN; i++) {
        const char *s = kname(i);

        if (s != NULL) { printf("  %s\n", s); k++; }
    }
    if (k == 0u) fprintf(stderr, "ltrun: no kernel in it\n");
    return (k == 0u) ? 1 : 0;
}

static uint32_t mkav(const char *self, const char *file, const char *name)
{
    uint32_t n = 0u;

    assert(self != NULL && file != NULL && name != NULL);
    assert(LANES != 0u);

    put(n++, self);
    put(n++, "--inproc");
    if (QUIET) put(n++, "-q");
    if (HOSTSET) { put(n++, "--host"); put(n++, hhnm(HOST)); }
    if (EMU) {
        put(n++, "--emu");
        put(n++, "--seed");
        (void)snprintf(AVB[n], RN_AVW, "%llu", (unsigned long long)ESEED);
        AV[n] = AVB[n];
        n++;
    }
    put(n++, "-n"); nput(n++, LANES);
    put(n++, "-b"); nput(n++, BLOCKS);
    put(n++, "-k"); put(n++, name);
    put(n++, file);
    if (ISA == LT_ISA_TTX) {
        put(n++, chip(TARCH));
        for (uint32_t k = 0u; k < NTSET; k++) put(n++, TSET[k]);
    }
    for (uint32_t k = 0u; k < NSARG; k++) put(n++, SARG[k]);
    AV[n] = NULL;
    return n;
}

/* ---- A kernel that faulted, replayed until it stops short ---- */

static const char *abpath(const char *name)
{
    uint32_t k = 0u;

    assert(name != NULL);
    assert(sizeof ABPATH > 8u);

    for (; name[k] != '\0' && k + 8u < sizeof ABPATH; k++)
        ABPATH[k] = (name[k] == '$' || name[k] == '/' || name[k] == '\\')
                  ? '_' : name[k];
    memcpy(ABPATH + k, ".abend", 7u);
    return ABPATH;
}

static int probe(const char *self, const char *file, const char *name,
                 int64_t bud, const char *path, const char *from)
{
    uint32_t n = 0u;

    assert(self != NULL && file != NULL && name != NULL);
    assert(bud >= 0);

    put(n++, self);
    put(n++, "--inproc");
    put(n++, "-q");
    put(n++, "--host"); put(n++, "cpu");
    put(n++, "-n"); nput(n++, LANES);
    put(n++, "-b"); nput(n++, BLOCKS);
    put(n++, "-k"); put(n++, name);
    (void)snprintf(AVB[n + 1u], RN_AVW, "%lld", (long long)bud);
    put(n++, "--budget"); AV[n] = AVB[n]; n++;
    if (path != NULL) {
        put(n++, "--abend"); put(n++, path);
        put(n++, "--from");  put(n++, from != NULL ? from : "cpu");
    }
    put(n++, file);
    for (uint32_t k = 0u; k < NSARG; k++) put(n++, SARG[k]);
    AV[n] = NULL;
    (void)fflush(stdout);
    return spawn(name);
}

static int64_t reach(const char *self, const char *file, const char *name,
                     int *clean)
{
    int64_t lo = 0, hi = 1;
    int     r  = 1;

    assert(clean != NULL);
    assert(RN_BITS < 62u);

    *clean = 0;
    for (uint32_t k = 0; k < RN_BITS; k++, hi *= 2) {
        r = probe(self, file, name, hi, NULL, NULL);
        if (r != 0) break;
        lo = hi;
    }
    if (r == RN_DONE) { *clean = 1; return hi; }
    if (r != RN_CRSH) return -1;
    for (uint32_t k = 0; k < RN_BITS && hi - lo > 1; k++) {
        int64_t mid = lo + (hi - lo) / 2;

        r = probe(self, file, name, mid, NULL, NULL);
        if (r == RN_CRSH) hi = mid;
        else if (r == 0)  lo = mid;
        else              return -1;
    }
    return lo;
}

static int abend(const char *self, const char *file, const char *name,
                 int why)
{
    const char *from = (why == RN_CFLT) ? hhnm(HOST) : "cpu";
    int64_t     at;
    int         clean = 0, r;

    assert(name != NULL);
    assert(why == RN_CFLT || why == RN_CRSH);

    r = probe(self, file, name, RN_FAR, abpath(name), from);
    if (r == 0 || r == RN_DONE) return 1;
    if (r != RN_CRSH) {
        fprintf(stderr, "ltrun: the replay of %s did not write its dump\n",
                name);
        return 1;
    }
    at = reach(self, file, name, &clean);
    if (at < 0) {
        fprintf(stderr, "ltrun: the replay of %s on this CPU found no "
                "operation it stops before\n", name);
        return 1;
    }
    if (clean && why == RN_CRSH) {
        fprintf(stderr, "ltrun: %s ran clean under the debugger, so the "
                "fault did not come back and there is no dump\n", name);
        return 1;
    }
    if (probe(self, file, name, at, abpath(name), from) != 0)
        fprintf(stderr, "ltrun: the replay of %s did not write its dump\n",
                name);
    return 1;
}

static int runall(const char *self, const char *file, const char *want)
{
    uint32_t n = nkern();
    int      bad = 0, hit = 0;

    assert(ISA != LT_ISA_UNK);
    assert(n <= RN_KERN + n);

    for (uint32_t i = 0; i < n && i < RN_KERN; i++) {
        const char *s = kname(i);
        int         r;

        if (s == NULL || s[0] == '\0') continue;
        if (want != NULL && strcmp(s, want) != 0) continue;
        if (want == NULL && ISA == LT_ISA_PTX && !PM.fns[i].entry) continue;
        hit = 1;
        if (!INPROC) {
            (void)fflush(stdout);
            (void)mkav(self, file, s);
            r = kid(s);
            if (r == RN_CRSH || r == RN_CFLT) r = abend(self, file, s, r);
            else if (r == 0)                  NRAN++;
        } else {
            r = one(s, i);
        }
        if (r != 0) bad = (bad == 0) ? r : 1;
        if (!ALL && want == NULL) break;
        if (want != NULL) break;
    }
    if (!hit) {
        fprintf(stderr, "ltrun: no kernel called %s. '-l' names the ones "
                "there are\n", want != NULL ? want : "anything");
        return 1;
    }
    return bad;
}

/* ---- The doctor ---- */

static void detect(void)
{
    printf("ltrun: the machine, and one kernel on each host it has\n");
    printf("  cpu    %s, vectors %s, the wide path %s\n", HD.cpu, HD.vec,
#if defined(__x86_64__) || defined(_M_X64)
           lt_evhas() ? "can run here" : "cannot run here (no AVX-512)");
#else
           "is x86 only");
#endif
    if (HD.nvok) printf("  nvidia %s via CUDA %s\n", HD.nvnm, HD.nvdrv[0] ? HD.nvdrv : "?");
    else         printf("  nvidia no driver or no card here\n");
#ifdef LT_ROCM
    if (HD.amdok) printf("  amd    %s via ROCm %s\n", HD.amdnm, HD.amdver[0] ? HD.amdver : "?");
    else          printf("  amd    ROCm built in, but no card answered\n");
#else
    printf("  amd    not built with ROCm on this machine\n");
#endif
}

static int armcpu(const char *name)
{
    printf("ltrun: %s via this CPU (%s): ", HD.cpu, HD.vec);
    (void)fflush(stdout);
    if (hnam() == NULL) { printf("no back end on this CPU\n"); return 1; }
    HOST = HD_CPU;
    if (runcpu(name, 0u) != 0) { printf("no\n"); return 1; }
    printf("translated and ran %s, ok\n", name);
    return 0;
}

static int armnv(const char *name)
{
    if (!HD.nvok) { printf("ltrun: no NVIDIA card, arm skipped\n"); return 0; }
    printf("ltrun: %s via CUDA %s: ", HD.nvnm, HD.nvdrv[0] ? HD.nvdrv : "?");
    (void)fflush(stdout);
    HOST = HD_NV;
    if (runnv(name) != 0) { printf("no\n"); return 1; }
    printf("translated and ran %s on the card, ok\n", name);
    return 0;
}

static int armamd(const char *name)
{
#ifdef LT_ROCM
    if (!HD.amdok) { printf("ltrun: no AMD card answered, arm skipped\n"); return 0; }
    printf("ltrun: %s via ROCm %s: ", HD.amdnm, HD.amdver[0] ? HD.amdver : "?");
    (void)fflush(stdout);
    HOST = HD_AMD;
    if (runamd(name, 0u) != 0) { printf("no\n"); return 1; }
    printf("translated and ran %s on the card, ok\n", name);
    return 0;
#else
    (void)name;
    printf("ltrun: no ROCm in this build, AMD arm skipped\n");
    return 0;
#endif
}

#define CK_GUEST "tests/kernels/tri_vadd.cubin"

static char CKPATH[1024];

static const char *ckpath(void)
{
    FILE  *f = fopen(CK_GUEST, "rb");
    char  *cut;
    size_t k;

    if (f != NULL) { (void)fclose(f); return CK_GUEST; }
#ifdef _WIN32
    k = (size_t)GetModuleFileNameA(NULL, CKPATH, (DWORD)sizeof CKPATH);
    if (k == 0u || k >= sizeof CKPATH) return CK_GUEST;
#else
    {
        ssize_t r = readlink("/proc/self/exe", CKPATH, sizeof CKPATH - 1u);

        if (r <= 0) return CK_GUEST;
        k = (size_t)r;
    }
#endif
    assert(k < sizeof CKPATH);
    CKPATH[k] = '\0';
    cut = strrchr(CKPATH, '/');
#ifdef _WIN32
    if (strrchr(CKPATH, '\\') > cut) cut = strrchr(CKPATH, '\\');
#endif
    if (cut == NULL) return CK_GUEST;
    k = (size_t)(cut - CKPATH) + 1u;
    if (k + sizeof CK_GUEST > sizeof CKPATH) return CK_GUEST;
    memcpy(CKPATH + k, CK_GUEST, sizeof CK_GUEST);
    assert(CKPATH[k + sizeof CK_GUEST - 1u] == '\0');
    return CKPATH;
}

static int doctor(void)
{
    const char *name;
    const char *gst = ckpath();
    int         bad = 0;

    DOCTOR = 1;
    seed();
    if (sniff(gst) != 0)  return 4;
    if (target(gst) != 0) return 4;
    name = (ISA == LT_ISA_SASS) ? (lt_snkr(&M) != 0u ? lt_sknm(&M, 0u) : NULL)
         : (ISA == LT_ISA_GCN && M.nsym != 0u ? "vector_add" : NULL);
    if (name == NULL) { fprintf(stderr, "ltrun: no kernel in %s\n", gst); return 4; }

    detect();
    printf("\n");
    bad |= armcpu(name);
    if (ISA == LT_ISA_SASS) {
        bad |= armnv(name);
        bad |= armamd(name);
    }
    return bad != 0 ? 1 : 0;
}

/* ---- Options ---- */

static int usage(FILE *f)
{
    assert(f != NULL);
    assert(LANES != 0u);

    fprintf(f,
"ltrun " LT_VERSION " — run a compiled GPU kernel on this machine and say what it computed.\n"
"\n"
"usage: ltrun [options] <kernel.hsaco | kernel.cubin | kernel.ptx>\n"
"       ltrun [options] kernel.ttx wormhole|blackhole [state=value ...]\n"
"       ltrun --check                 the doctor: detect the machine, run one kernel on each host\n"
"\n"
"  -k, --kernel NAME  which kernel in the file, default the first\n"
"  -l, --list         name every kernel in the file and stop\n"
"  -a, --all          run every kernel in the file, one per process\n"
"  -n, --lanes N      lanes in a block, default 64\n"
"  -b, --blocks N     blocks to run, default 1\n"
"      --host H       cpu, nv or amd, default the best one present\n"
"      --emu          emulate the GPU the kernel was built for instead of\n"
"                     translating it, and report every missing wait\n"
"      --seed N       with --emu, which order loads come back in, default 1\n"
"  -q, --quiet        the answer and nothing else\n"
"      --inproc       with -a, run them all in this one process instead\n"
"      --check        the doctor, or LT_HOST=cpu|nv|amd forces a host\n"
"      --env          every switch this build reads, and what each promises\n"
"  -h, --help         this\n"
"\n"
"The kernel is translated for the picked host and run over a scratch buffer\n"
"filled to a known pattern, with every pointer argument aimed at its own slice\n"
"of it and every scalar argument set to %u. What comes back is the bytes each\n"
"buffer changed and a digest of the whole scratch, so two runs are diffable.\n"
"\n"
"The host is auto-detected: an AMD or NVIDIA card if one is present, else this\n"
"CPU. --host or LT_HOST forces one. A card path takes a cubin.\n"
"\n"
"A run can state its own arguments after the file, one for each parameter in\n"
"order, spelt the way kath run spells them: in:FILE, io:FILE, out:FILE:BYTES,\n"
"u32:N, i32:N and f32:X. A parameter of eight bytes that is not a buffer is\n"
"u64:N, i64:N or f64:X, and a null pointer is u64:0. A buffer still gets its\n"
"slice of scratch, an out starts at nought, and out and io are written back to\n"
"their files after the run. That is here and under the emulator, not on a card.\n"
"\n"
"Tensix comes as raw instruction words with no container, so the chip is\n"
"named after the file. It runs here, one Dst filled to the known pattern,\n"
"with every config field 0, and the Dst that comes back\n"
"is what is reported.\n"
"\n"
"A kernel that faults, here or on the card, is replayed on this CPU under the\n"
"debugger until it stops one operation short, and ltrun names the abend dump\n"
"it wrote: the lane, the operation, its values and the address it reached for.\n"
"\n"
"  ltrun tests/kernels/tri_vadd.hsaco\n"
"  ltrun --host nv tests/kernels/tri_vadd.cubin\n"
"  ltrun --check\n", LT_K_VALUE);
    return 2;
}

static int number(const char *s, uint32_t *out)
{
    unsigned long v;

    assert(s != NULL);
    assert(out != NULL);

    v = strtoul(s, NULL, 10);
    if (v == 0ul || v > 65536ul) return -1;
    *out = (uint32_t)v;
    return 0;
}

static int sethost(const char *s)
{
    assert(s != NULL);
    assert(HOSTSET == 0);

    if (strcmp(s, "cpu") == 0) { HOST = HD_CPU; HOSTSET = 1; return 0; }
    if (strcmp(s, "nv") == 0 || strcmp(s, "cuda") == 0 || strcmp(s, "nvidia") == 0)
        { HOST = HD_NV; HOSTSET = 1; return 0; }
    if (strcmp(s, "amd") == 0 || strcmp(s, "rocm") == 0 || strcmp(s, "hip") == 0)
        { HOST = HD_AMD; HOSTSET = 1; return 0; }
    fprintf(stderr, "ltrun: --host wants cpu, nv or amd, not %s\n", s);
    return -1;
}

static int isopt(const char *a, const char *s, const char *l)
{
    assert(a != NULL);
    assert(l != NULL);

    return (s != NULL && strcmp(a, s) == 0) || strcmp(a, l) == 0;
}

static int sstate(const char *a)
{
    assert(a != NULL);
    assert(NSARG <= RN_SARG);

    if (NSARG >= RN_SARG) {
        fprintf(stderr, "ltrun: %u arguments is the most one run states\n",
                RN_SARG);
        return -1;
    }
    if (sread(a, &SA[NSARG]) != 0) {
        fprintf(stderr, "ltrun: %s is not in:FILE, io:FILE, out:FILE:BYTES, "
                "u32:N, i32:N, f32:X, u64:N, i64:N or f64:X\n", a);
        return -1;
    }
    SARG[NSARG++] = a;
    return 0;
}

static int takes(const char *a, const char **arg, int *i, int argc, char **argv)
{
    assert(a != NULL);
    assert(arg != NULL);

    if (isopt(a, "-k", "--kernel") || isopt(a, NULL, "--host")
        || isopt(a, NULL, "--budget") || isopt(a, NULL, "--abend")
        || isopt(a, NULL, "--from") || isopt(a, NULL, "--seed")) *arg = NULL;
    else if (!isopt(a, "-n", "--lanes") && !isopt(a, "-b", "--blocks"))
        return 0;
    if (*i + 1 >= argc) {
        fprintf(stderr, "ltrun: %s wants a value after it\n", a);
        return -3;
    }
    *i += 1;
    *arg = argv[*i];
    return 1;
}

static int flags(int argc, char **argv, const char **file, const char **want,
                 int *chk)
{
    assert(file != NULL);
    assert(want != NULL);

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = NULL;
        int         t = takes(a, &v, &i, argc, argv);

        if (t < 0) return -3;
        if (t > 0) {
            if (isopt(a, "-k", "--kernel")) { *want = v; continue; }
            if (isopt(a, NULL, "--host"))   { if (sethost(v) != 0) return -3; continue; }
            if (isopt(a, NULL, "--budget")) { BUDG = strtoll(v, NULL, 10); continue; }
            if (isopt(a, NULL, "--abend"))  { ABP = v; continue; }
            if (isopt(a, NULL, "--from"))   { FROM = v; continue; }
            if (isopt(a, NULL, "--seed"))   { ESEED = strtoull(v, NULL, 0); continue; }
            if (isopt(a, "-n", "--lanes")) LSET = 1;
            if (number(v, isopt(a, "-n", "--lanes") ? &LANES : &BLOCKS) == 0)
                continue;
            fprintf(stderr, "ltrun: %s wants a count from 1 to 65536, not "
                    "%s\n", a, v);
            return -3;
        }
        if (isopt(a, NULL, "--env"))   { lt_chelp(stdout); return -2; }
        if (isopt(a, "-h", "--help"))  { (void)usage(stdout); return -2; }
        if (isopt(a, NULL, "--check") || isopt(a, NULL, "--doctor")
            || isopt(a, NULL, "check")) { *chk = 1; continue; }
        if (isopt(a, "-l", "--list"))  { LIST = 1; continue; }
        if (isopt(a, "-a", "--all"))   { ALL = 1; continue; }
        if (isopt(a, "-q", "--quiet")) { QUIET = 1; continue; }
        if (isopt(a, NULL, "--inproc")) { INPROC = 1; continue; }
        if (isopt(a, NULL, "--emu"))   { EMU = 1; continue; }
        if (a[0] == '-') {
            fprintf(stderr, "ltrun: %s is not an option. '--help' lists "
                    "them\n", a);
            return -3;
        }
        if (isspec(a)) {
            if (sstate(a) != 0) return -3;
            continue;
        }
        if (strcmp(a, "wormhole") == 0)  { TARCH = LT_T_WORMHOLE;  continue; }
        if (strcmp(a, "blackhole") == 0) { TARCH = LT_T_BLACKHOLE; continue; }
        if (TARCH != LT_T_UNK && strchr(a, '=') != NULL) {
            if (NTSET >= RN_TSET) {
                fprintf(stderr, "ltrun: %u pieces of Tensix state is the "
                        "most one run takes\n", RN_TSET);
                return -3;
            }
            TSET[NTSET++] = a;
            continue;
        }
        *file = a;
    }
    if (*chk) return 0;
    return (*file == NULL) ? -1 : 0;
}

int main(int argc, char **argv)
{
    const char *file = NULL, *want = NULL;
    int         rc, chk = 0;

    if (lt_cfini() != LT_OK) { lt_wdump(stderr); return LT_RN_EARG; }
    rc = flags(argc, argv, &file, &want, &chk);
    if (rc == -2) return 0;
    if (rc == -3) return LT_RN_EARG;
    if (rc != 0)  return usage(stderr);

    if (chk || !(EMU || (INPROC && HOSTSET && HOST == HD_CPU))) hdet(&HD);
    if (chk) return doctor();
    if (!HOSTSET) HOST = hpick(&HD);
    if (BUDG < -1) BUDG = -1;

    FPATH = file;
    seed();
    if (sniff(file) != 0)  return 4;
    if (target(file) != 0) return 4;
    if (LIST) return listem();

    rc = runall(argv[0], file, want);
    if (NREF != 0u)
        fprintf(stderr, "ltrun: %u ran, %u refused\n", NRAN, NREF);
    return rc;
}
