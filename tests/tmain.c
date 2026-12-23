/*
 * tmain.c — Latimer test runner.
 *
 * Each test runs in its own process by default, so a fault or a hang costs
 * one test rather than the run. --inproc runs them here, for a debugger.
 *
 * (c) 2026 Zane Hambly.
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

#include "tharns.h"

#ifdef _WIN32
#  include <io.h>
#  define th_dup    _dup
#  define th_dup2   _dup2
#  define th_close  _close
#  define th_fileno _fileno
#else
#  include <unistd.h>
#  define th_dup    dup
#  define th_dup2   dup2
#  define th_close  close
#  define th_fileno fileno
#endif

tcase_t th_list[TH_MAXTS];
int th_cnt, th_over;
int npass, nfail, nskip;

/* ---- Families ---- */

typedef struct {
    const char *fam;
    const char *file;
    const char *what;
} tfam_t;

static const tfam_t fam_order[] = {
    { "smk", "tsmoke.c",   "harness smoke"   },
    { "elf", "telf.c",     "ELF64 container" },
    { "gcn", "tgcn.c",     "AMDGCN decode"   },
    { "sass", "tsass.c",   "SASS decode"     },
    { "slow", "tslow.c",   "SASS lowering"   },
    { "as",  "tas.c",      "the SASS assembler" },
    { "gas", "tgas.c",     "the AMDGCN assembler" },
    { "cub", "tcub.c",     "cubin container" },
    { "prm", "tprm.c",     "the launch shape"  },
    { "why", "twhy.c",     "refusal record"  },
    { "abd", "tabd.c",     "the abend dump"  },
    { "obs", "tobs.c",     "observation stream" },
    { "dbg", "tdbg.c",     "stopping part way" },
    { "ptx", "tptx.c",     "PTX front end"   },
    { "ttx", "tttx.c",     "Tensix decode"   },
    { "ir",  "tir.c",      "Lingua"         },
    { "ivm", "tivm.c",     "the Lingua virtual machine" },
    { "emu", "temu.c",     "the emulator" },
    { "x86", "tx86.c",     "x86-64 back end" },
    { "vex", "tvex.c",     "the exec mask in k1 to k4" },
    { "evx", "tevx.c",     "the EVEX prefix, and what it computes" },
    { "a64", "ta64.c",     "aarch64 back end" },
    { "rv",  "trv.c",      "RV64 back end"    },
    { "spv", "tspv.c",     "SPIR-V back end" },
    { "arn", "tarn.c",     "the device arena" },
    { "xlt", "txlt.c",     "the translation core" },
    { "dev", "tdev.c",     "virtual device"  },
    { "crt", "tcrt.c",     "the CUDA runtime API" },
    { "zst", "tzst.c",     "the payload decompressors" },
    { "hsa", "thsa.c",     "HSA device"      },
    { "kfd", "tkfd.c",     "the KFD ioctl surface" },
    { "mdv", "tmdv.c",     "more than one device" },
    { "lae", "tlaene.c",   "one workload over unlike devices" },
    { "reg", "treg.c",     "the register file and the command processor" },
    { "pci", "tpci.c",     "the PCIe boundary" },
    { "ttp", "tttp.c",    "the Tenstorrent PCIe boundary" },
    { "noc", "tnoc.c",    "the Tenstorrent network on chip" },
    { "vbi", "tvbios.c",   "the video BIOS the driver reads at probe" },
    { "vbr", "tvbrom.c",   "the probe path from the ROM window to the image" },
    { "rob", "trobust.c",  "malformed input" },
    { "amd", "tamd.c",     "AMDGCN back end" },
    { "nv",  "tnv.c",      "NVIDIA back end" },
    { "nvs", "tnvs.c",     "the NVIDIA host on the card" },
    { "z",   "tz.c",       "z/Architecture back end" },
    { "vk",  "tvk.c",      "Vulkan runtime"  },
    { "sfp", "tsfpu.c",    "Tensix SFPU back end" },
    { "mtx", "tmtx.c",     "every host, one block" },
    { "gst", "tgst.c",     "every guest, every host" },
    { "mm",  "tmm.c",      "litmus tests"    },
    { "det", "tdet.c",     "determinism"     },
    { "cor", "tcor.c",     "answers, not acceptance" },
    { "blas", "tblas.c",   "the substituted BLAS"    },
    { "fz",  "tfz.c",      "differential fuzzing"    },
    { "fef", "tfef.c",     "the front end fuzzed from its tables" },
};

#define NFAM ((int)(sizeof(fam_order) / sizeof(fam_order[0])))

static int fam_idx(const char *fam)
{
    for (int i = 0; i < NFAM; i++)
        if (strcmp(fam, fam_order[i].fam) == 0) return i;
    return -1;
}

/* ---- Startup checks ---- */

static int th_check(void)
{
    int bad = 0;

    if (th_over) {
        printf("harness: %d tests over TH_MAXTS, raise it\n", th_over);
        bad = 1;
    }
    for (int i = 0; i < th_cnt; i++) {
        const tcase_t *t = &th_list[i];
        char           want[16];

        if (fam_idx(t->tfam) < 0) {
            printf("harness: %s is in family \"%s\", not in fam_order\n",
                   t->tname, t->tfam);
            bad = 1;
            continue;
        }
        (void)snprintf(want, sizeof want, "%s%02d", t->tfam, t->tnum);
        if (strcmp(want, t->tname) != 0) {
            printf("harness: %s should be named %s\n", t->tname, want);
            bad = 1;
        }
    }
    for (int f = 0; f < NFAM; f++) {
        int seen = 0;
        for (int i = 0; i < th_cnt; i++)
            if (strcmp(th_list[i].tfam, fam_order[f].fam) == 0) seen = 1;
        if (!seen) {
            printf("harness: family %s (%s) has no tests\n",
                   fam_order[f].fam, fam_order[f].file);
            bad = 1;
        }
    }
    return bad;
}

static int case_cmp(const void *a, const void *b)
{
    const tcase_t *x = a, *y = b;
    int fx = fam_idx(x->tfam), fy = fam_idx(y->tfam);
    if (fx != fy)         return fx < fy ? -1 : 1;
    if (x->tnum != y->tnum) return x->tnum < y->tnum ? -1 : 1;
    return strcmp(x->tname, y->tname);
}

/* ---- Display ---- */

static void fmt_res(const tcase_t *tc, const char *tag, char *b, size_t n)
{
    char pad[TH_DESCW + 1];
    int  dots = TH_DESCW - (int)strlen(tc->tdesc);

    if (dots < 0) dots = 0;
    memset(pad, '.', (size_t)dots);
    pad[dots] = '\0';
    (void)snprintf(b, n, "  %-*s %s %s %s\n", TH_NAMEW, tc->tname, tc->tdesc,
                   pad, tag);
}

static void print_result(const tcase_t *tc, const char *tag)
{
    char line[TH_NAMEW + TH_DESCW + 160];

    fmt_res(tc, tag, line, sizeof line);
    (void)fputs(line, stdout);
    (void)fflush(stdout);
}

/* ---- Capture ---- */

#define GBUF_SZ (1 << 16)

static int   verb;
static char  gbuf[GBUF_SZ];
static int   glen;
static int   gcut;
static FILE *capf;
static int   capfd = -1;
static int   cerfd = -1;

static void gadd(const char *s, size_t n)
{
    if (glen + (int)n >= GBUF_SZ) {
        gcut = 1;
        n = (size_t)(GBUF_SZ - 1 - glen);
    }
    memcpy(gbuf + glen, s, n);
    glen += (int)n;
    gbuf[glen] = '\0';
}

static void cap_on(void)
{
    (void)fflush(stdout);
    (void)fflush(stderr);
    capf = fopen("obj/trunner.cap", "w+");
    if (!capf) return;
    capfd = th_dup(1);
    cerfd = th_dup(2);
    if (capfd < 0 || cerfd < 0 || th_dup2(th_fileno(capf), 1) < 0
        || th_dup2(th_fileno(capf), 2) < 0) {
        if (capfd >= 0) { (void)th_dup2(capfd, 1); (void)th_close(capfd); }
        if (cerfd >= 0) { (void)th_dup2(cerfd, 2); (void)th_close(cerfd); }
        capfd = -1;
        cerfd = -1;
        (void)fclose(capf);
        capf = NULL;
    }
}

static void cap_off(int keep)
{
    if (!capf) return;
    (void)fflush(stdout);
    (void)fflush(stderr);
    (void)th_dup2(capfd, 1);
    (void)th_dup2(cerfd, 2);
    (void)th_close(capfd);
    (void)th_close(cerfd);
    capfd = -1;
    cerfd = -1;
    if (keep) {
        static char chunk[4096];
        size_t n;

        rewind(capf);
        while ((n = fread(chunk, 1, sizeof chunk, capf)) > 0)
            gadd(chunk, n);
    }
    (void)fclose(capf);
    capf = NULL;
}

/* ---- Running ---- */

static int run_inproc(tcase_t *tc)
{
    int wp = npass, wf = nfail, ws = nskip, rc;

    tc->func();

    if      (nfail > wf) rc = TH_XFAIL;
    else if (nskip > ws) rc = TH_XSKIP;
    else                 rc = TH_XPASS;

    npass = wp; nfail = wf; nskip = ws;
    return rc;
}

static const char *tagof(int rc)
{
    switch (rc) {
    case TH_XPASS: npass++; return "PASS";
    case TH_XFAIL: nfail++; return "FAIL";
    case TH_XSKIP: nskip++; return "SKIP";
    case TH_HUNG:  nfail++; return "HUNG";
    case TH_CRASH:
    default:       nfail++; return "CRASH";
    }
}

static int run_test(const char *exe, tcase_t *tc, int inproc)
{
    const char *tag;
    int         rc, bad;

    if (!verb) cap_on();
    rc  = inproc ? run_inproc(tc) : th_spawn(exe, tc->tname);
    bad = rc != TH_XPASS && rc != TH_XSKIP;
    if (!verb) cap_off(bad);
    tag = tagof(rc);

    if (verb) {
        print_result(tc, tag);
    } else if (bad) {
        char line[TH_NAMEW + TH_DESCW + 160];

        fmt_res(tc, tag, line, sizeof line);
        gadd(line, strlen(line));
    }
    return bad ? 'F' : (rc == TH_XSKIP ? 'S' : 'P');
}

static void grpln(const char *fam, int nf, int ns)
{
    char head[96], tail[48];
    int  dots;

    (void)snprintf(head, sizeof head, "[%s] %s", fam,
                   fam_order[fam_idx(fam)].what);
    if (nf && ns)
        (void)snprintf(tail, sizeof tail, "%d failed, %d skipped", nf, ns);
    else if (nf)
        (void)snprintf(tail, sizeof tail, "%d failed", nf);
    else if (ns)
        (void)snprintf(tail, sizeof tail, "%d skipped", ns);
    else
        (void)snprintf(tail, sizeof tail, "ok");

    dots = TH_NAMEW + TH_DESCW + 2 - (int)strlen(head);
    if (dots < 3) dots = 3;
    printf("%s ", head);
    for (int i = 0; i < dots; i++) putchar('.');
    printf(" %s\n", tail);
    if (glen) (void)fputs(gbuf, stdout);
    if (gcut) printf("  (output cut at %d bytes)\n", GBUF_SZ);
    (void)fflush(stdout);
    glen = 0;
    gcut = 0;
    gbuf[0] = '\0';
}

static void usage(void)
{
    printf("usage: trunner [-v] [--fam FAM] [--test NAME] [--list] "
           "[--families] [--inproc]\n");
}

int
main(int argc, char *argv[])
{
    const char *ffam = NULL, *ftest = NULL;
    int lmode = 0, fmode = 0, inproc = 0;

    for (int i = 1; i < argc; i++) {
        if      (strcmp(argv[i], "--fam")  == 0 && i + 1 < argc) ffam  = argv[++i];
        else if (strcmp(argv[i], "--test") == 0 && i + 1 < argc) ftest = argv[++i];
        else if (strcmp(argv[i], "--list")     == 0) lmode  = 1;
        else if (strcmp(argv[i], "--families") == 0) fmode  = 1;
        else if (strcmp(argv[i], "--inproc")   == 0) inproc = 1;
        else if (strcmp(argv[i], "-v")         == 0) verb   = 1;
        else if (strcmp(argv[i], "--help")     == 0) { usage(); return 0; }
    }

    if (th_check() != 0) {
        printf("harness: refusing to run with the above unresolved\n");
        return 2;
    }

    qsort(th_list, (size_t)th_cnt, sizeof th_list[0], case_cmp);

    if (ffam && fam_idx(ffam) < 0) {
        printf("trunner: no family \"%s\". --families lists them.\n", ffam);
        return 2;
    }

    if (fmode) {
        for (int f = 0; f < NFAM; f++) {
            int n = 0;
            for (int i = 0; i < th_cnt; i++)
                if (strcmp(th_list[i].tfam, fam_order[f].fam) == 0) n++;
            printf("  %-4s %-14s %3d  %s\n", fam_order[f].fam,
                   fam_order[f].file, n, fam_order[f].what);
        }
        return 0;
    }

    if (lmode) {
        for (int i = 0; i < th_cnt; i++) {
            const tcase_t *t = &th_list[i];
            if (ffam && strcmp(t->tfam, ffam) != 0) continue;
            if (i == 0 || strcmp(t->tfam, th_list[i - 1].tfam) != 0)
                printf("[%s] %s\n", t->tfam, fam_order[fam_idx(t->tfam)].what);
            printf("  %-*s %s\n", TH_NAMEW, t->tname, t->tdesc);
        }
        return 0;
    }

    if (inproc && ftest) {
        for (int i = 0; i < th_cnt; i++)
            if (strcmp(th_list[i].tname, ftest) == 0)
                return run_inproc(&th_list[i]);
        return TH_XFAIL;
    }

    printf("Latimer Test Suite\n");
    printf("====================\n");

    if (ftest) verb = 1;

    const char *last = NULL;
    int gf = 0, gs = 0;
    int ngrp = 0, gpass = 0, gfail = 0, gskip = 0;
    for (int i = 0; i < th_cnt; i++) {
        tcase_t *t = &th_list[i];
        int      r;

        if (ffam  && strcmp(t->tfam, ffam) != 0)   continue;
        if (ftest && strcmp(t->tname, ftest) != 0) continue;

        if (!last || strcmp(t->tfam, last) != 0) {
            if (last) {
                if (!verb) grpln(last, gf, gs);
                ngrp++;
                if (gf) gfail++; else if (gs) gskip++; else gpass++;
            }
            if (verb)
                printf("[%s] %s\n", t->tfam, fam_order[fam_idx(t->tfam)].what);
            last = t->tfam;
            gf = 0;
            gs = 0;
        }
        r = run_test(argv[0], t, inproc);
        if (r == 'F') gf++;
        else if (r == 'S') gs++;
    }
    if (last) {
        if (!verb) grpln(last, gf, gs);
        ngrp++;
        if (gf) gfail++; else if (gs) gskip++; else gpass++;
    }

    printf("====================\n");
    if (verb) {
        printf("%d tests: %d passed, %d failed, %d skipped\n",
               npass + nfail + nskip, npass, nfail, nskip);
    } else {
        printf("%d group%s: %d passed", ngrp, ngrp == 1 ? "" : "s", gpass);
        if (gfail) printf(", %d failed", gfail);
        if (gskip) printf(", %d skipped", gskip);
        printf("\n");
    }

    return nfail > 0 ? 1 : 0;
}
