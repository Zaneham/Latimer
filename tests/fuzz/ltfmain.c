/*
 * ltfmain.c — the soak runner, so a long run is one command and a seed.
 *
 * (c) 2026 Zane Hambly.
 */

#include "ltfz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static fz_cov_t COV;
static fg_cov_t FEC;

static void usage(void)
{
    printf("ltfuzz [--seed N] [--count N] [--safe] [--ivm] [--quiet|--reduce|--trace]\n");
    printf("  --safe   keep idiv away from the signed overflow pair\n");
    printf("  --reduce stop at the first disagreement and shrink it\n");
    printf("  --trace  name every seed on stderr, so a crash is a bug report\n");
    printf("  --ivm    the Lingua VM against the interpreter, not the native host\n");
    printf("  --step   the same, stepped one guest line at a time\n");
}

int main(int argc, char **argv)
{
    uint64_t sd = 1u, n = 1000u;
    uint32_t pin = 0u;
    int      loud = 1, bad, fe = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc)
            sd = strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--count") == 0 && i + 1 < argc)
            n = strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--safe") == 0) pin |= FZ_P_DIV;
        else if (strcmp(argv[i], "--quiet") == 0) loud = 0;
        else if (strcmp(argv[i], "--reduce") == 0) loud = 2;
        else if (strcmp(argv[i], "--trace") == 0) loud = -1;
        else if (strcmp(argv[i], "--front") == 0) fe = 1;
        else if (strcmp(argv[i], "--ivm") == 0) fz_ivm(1);
        else if (strcmp(argv[i], "--step") == 0) fz_ivm(2);
        else { usage(); return 2; }
    }
    if (n == 0u) n = 1u;

    if (fe != 0) {
        if (n == 1000u) n = fg_np();
        printf("ltfuzz: seed 0x%016llX, %llu instructions, %u in a sweep\n",
               (unsigned long long)sd, (unsigned long long)n, fg_np());
        (void)fflush(stdout);
        bad = fg_soak(sd, n, &FEC, loud);
        fg_rep(stdout, &FEC);
        if (bad == 0) {
            printf("ltfuzz: no disagreement\n");
            return 0;
        }
        printf("ltfuzz: %d disagreement(s)\n", bad);
        return 1;
    }

    printf("ltfuzz: seed 0x%016llX, %llu blocks, pin %u\n",
           (unsigned long long)sd, (unsigned long long)n, pin);
    (void)fflush(stdout);

    bad = fz_soak(sd, n, pin, &COV, loud);
    fz_rep(stdout, &COV);

    if (bad == 0) {
        printf("ltfuzz: no disagreement\n");
        return 0;
    }
    printf("ltfuzz: %d disagreement(s)\n", bad);
    return 1;
}
