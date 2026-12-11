/*
 * tmain.c — Latimer test runner.
 *
 * Each test runs in its own process by default, so a fault or a hang costs
 * one test rather than the run. --inproc runs them here, for a debugger.
 *
 * (c) 2026 Zane Hambly.
 */

#include "tharns.h"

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

static void print_result(const tcase_t *tc, const char *tag)
{
    int dots = TH_DESCW - (int)strlen(tc->tdesc);
    if (dots < 0) dots = 0;
    printf("  %-*s %s ", TH_NAMEW, tc->tname, tc->tdesc);
    for (int i = 0; i < dots; i++) putchar('.');
    printf(" %s\n", tag);
    (void)fflush(stdout);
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

static void tally(const tcase_t *tc, int rc)
{
    switch (rc) {
    case TH_XPASS: npass++; print_result(tc, "PASS");  break;
    case TH_XFAIL: nfail++; print_result(tc, "FAIL");  break;
    case TH_XSKIP: nskip++; print_result(tc, "SKIP");  break;
    case TH_HUNG:  nfail++; print_result(tc, "HUNG");  break;
    case TH_CRASH:
    default:       nfail++; print_result(tc, "CRASH"); break;
    }
}

static void usage(void)
{
    printf("usage: trunner [--fam FAM] [--test NAME] [--list] [--families] "
           "[--inproc]\n");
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

    const char *last = NULL;
    for (int i = 0; i < th_cnt; i++) {
        tcase_t *t = &th_list[i];
        if (ffam  && strcmp(t->tfam, ffam) != 0)   continue;
        if (ftest && strcmp(t->tname, ftest) != 0) continue;

        if (!last || strcmp(t->tfam, last) != 0) {
            printf("[%s] %s\n", t->tfam, fam_order[fam_idx(t->tfam)].what);
            last = t->tfam;
        }
        if (inproc) tally(t, run_inproc(t));
        else        tally(t, th_spawn(argv[0], t->tname));
    }

    printf("====================\n");
    printf("%d tests: %d passed, %d failed, %d skipped\n",
           npass + nfail + nskip, npass, nfail, nskip);

    return nfail > 0 ? 1 : 0;
}
