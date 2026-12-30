/*
 * ltas.c — the SASS assembler on the command line. Gottah know yknow.
 *
 *   ltas file.sass out.bin        one 128-bit word per line, raw
 *   ltas -p kernel.cubin          every instruction as a line of source
 *   ltas -r kernel.cubin ...      decode, print, assemble back, compare
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_sas.h"
#include "lt_why.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define AS_MAX_BIT  128u
#define AS_MAX_BKT  64u

static uint8_t    IMG[LT_MAX_IMG];
static lt_img_t   M;
static lt_skd_t   KD;
static lt_sinst_t I;
static char       TXT[LT_MAX_SLINE];

static uint32_t NINS, NOK, NBAD, NLOST, NNODEC;
static int      SHOW;
static uint32_t RES[AS_MAX_BIT];

static struct { const char *mn; uint32_t n; uint64_t lo; uint64_t hi; }
    BKT[AS_MAX_BKT];
static uint32_t NBKT;

static void bucket(const char *mn, uint64_t lo, uint64_t hi)
{
    uint32_t k;

    assert(mn != NULL);
    assert(NBKT <= AS_MAX_BKT);

    for (k = 0; k < NBKT && k < AS_MAX_BKT; k++)
        if (BKT[k].mn == mn) break;
    if (k >= AS_MAX_BKT) return;
    if (k == NBKT) { BKT[NBKT].mn = mn; NBKT++; }
    BKT[k].n++;
    BKT[k].lo |= lo;
    BKT[k].hi |= hi;
}

static void bits(uint32_t *t, uint64_t lo, uint64_t hi)
{
    assert(t != NULL);
    assert(AS_MAX_BIT == 128u);

    for (uint32_t b = 0; b < AS_MAX_BIT; b++) {
        uint64_t w = (b < 64u) ? lo : hi;

        if ((w >> (b & 63u)) & 1ull) t[b]++;
    }
}

/* ---- Round trip ---- */

static const char *why1(void)
{
    const lt_wrec_t *r = lt_wn() > 0u ? lt_wat(0) : NULL;

    return r == NULL ? "none" : lt_wname(r->code);
}

static int trip(uint64_t lo, uint64_t hi, lt_stgt_t sm, const char *path,
                uint32_t at)
{
    uint64_t a = 0u, b = 0u, cl = 0u, ch = 0u;

    assert(path != NULL);
    assert(sm < LT_S_COUNT);

    NINS++;
    lt_wclr();
    if (lt_sdec(&I, lo, hi, sm) != LT_OK) {
        if (SHOW) printf("// %04x  %016llx %016llx does not decode\n", at,
                         (unsigned long long)lo, (unsigned long long)hi);
        NNODEC++;
        return 0;
    }
    if (lt_sapr(TXT, (uint32_t)sizeof TXT, &I, sm) != LT_OK
        || lt_sasm(&a, &b, TXT, sm) != LT_OK) {
        printf("%s+%u: %s (%s)\n", path, at, why1(), TXT);
        NBAD++;
        return 0;
    }
    if (SHOW) printf("%s\n", TXT);
    if (a == lo && b == hi) { NOK++; return 1; }

    (void)lt_sacv(&cl, &ch, &I, sm);
    bits(RES, lo ^ a, hi ^ b);
    bucket(I.mnem, lo ^ a, hi ^ b);
    if (((lo ^ a) & cl) != 0u || ((hi ^ b) & ch) != 0u) {
        printf("%s+%u: %s differs inside a field it names\n", path, at, TXT);
        NBAD++;
        return 0;
    }
    NLOST++;
    return 0;
}

/* ---- One cubin ---- */

static uint32_t rdbin(const char *path, void *dst, uint32_t max)
{
    FILE  *f = fopen(path, "rb");
    size_t n;

    assert(path != NULL && dst != NULL);
    assert(max > 0u);

    if (f == NULL) return 0u;
    n = fread(dst, 1u, max, f);
    if (n == max && fgetc(f) != EOF) {
        fprintf(stderr, "ltas: %s is over %u MB, raise LT_MAX_IMG\n",
                path, max >> 20);
        n = 0u;
    }
    (void)fclose(f);
    return (uint32_t)n;
}

static int cubin(const char *path)
{
    lt_stgt_t sm;
    uint32_t  n = rdbin(path, IMG, sizeof IMG);

    assert(path != NULL);
    assert(sizeof IMG == LT_MAX_IMG);

    if (n == 0u) { fprintf(stderr, "ltas: cannot read %s\n", path); return 1; }
    lt_wclr();
    if (lt_load(&M, IMG, n) != LT_OK) {
        fprintf(stderr, "ltas: %s is not an image\n", path);
        return 1;
    }
    if (lt_stgt(&M, &sm) != LT_OK) {
        fprintf(stderr, "ltas: %s names no target\n", path);
        return 1;
    }
    for (uint32_t k = 0; k < lt_snkr(&M); k++) {
        const char *kn = lt_sknm(&M, k);

        if (kn == NULL) continue;
        lt_wclr();
        if (lt_skd(&KD, &M, kn, 0x160u) != LT_OK) continue;
        if (SHOW) printf("// %s\n", kn);
        for (uint32_t at = 0; at + 16u <= KD.size; at += 16u) {
            uint64_t lo, hi;

            memcpy(&lo, M.data + KD.code + at, 8u);
            memcpy(&hi, M.data + KD.code + at + 8u, 8u);
            (void)trip(lo, hi, sm, path, at);
        }
    }
    return 0;
}

/* ---- A source file ---- */

static int source(const char *path, const char *out)
{
    FILE *f = fopen(path, "r");
    FILE *g;
    char  ln[LT_MAX_SLINE];

    assert(path != NULL && out != NULL);
    assert(LT_S_COUNT > 1);

    if (f == NULL) { fprintf(stderr, "ltas: cannot read %s\n", path); return 1; }
    g = fopen(out, "wb");
    if (g == NULL) {
        fprintf(stderr, "ltas: cannot write %s\n", out);
        (void)fclose(f);
        return 1;
    }
    while (fgets(ln, (int)sizeof ln, f) != NULL) {
        uint64_t lo, hi;
        uint8_t  w[16];

        lt_wclr();
        if (lt_sabl(ln)) continue;
        if (lt_sasm(&lo, &hi, ln, (lt_stgt_t)(LT_S_COUNT - 1)) != LT_OK) {
            fprintf(stderr, "ltas: %s: %s", path, ln);
            lt_wdump(stderr);
            (void)fclose(f);
            (void)fclose(g);
            return 1;
        }
        memcpy(w, &lo, 8u);
        memcpy(w + 8, &hi, 8u);
        (void)fwrite(w, 1u, sizeof w, g);
    }
    (void)fclose(f);
    (void)fclose(g);
    return 0;
}

/* ---- Entry ---- */

static void tally(void)
{
    assert(NBKT <= AS_MAX_BKT);
    assert(AS_MAX_BIT == 128u);

    printf("ltas: %u instructions, %u round trip, %u differ, "
           "%u refused, %u never decoded\n", NINS, NOK, NLOST, NBAD, NNODEC);
    for (uint32_t b = 0; b < AS_MAX_BIT; b++)
        if (RES[b] != 0u) printf("  bit %3u  %u\n", b, RES[b]);
    for (uint32_t k = 0; k < NBKT; k++) {
        printf("  %-10s %5u  bits", BKT[k].mn, BKT[k].n);
        for (uint32_t b = 0; b < AS_MAX_BIT; b++) {
            uint64_t w = (b < 64u) ? BKT[k].lo : BKT[k].hi;

            if ((w >> (b & 63u)) & 1ull) printf(" %u", b);
        }
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    int bad = 0;

    if (argc < 2) {
        fprintf(stderr, "usage: ltas in.sass out.bin | ltas -p|-r cubin...\n");
        return 2;
    }
    if (strcmp(argv[1], "-p") == 0) SHOW = 1;
    if (SHOW || strcmp(argv[1], "-r") == 0) {
        for (int k = 2; k < argc; k++) bad |= cubin(argv[k]);
        if (!SHOW) tally();
        return (bad != 0 || NBAD != 0u) ? 1 : 0;
    }
    if (argc != 3) {
        fprintf(stderr, "usage: ltas in.sass out.bin | ltas -p|-r cubin...\n");
        return 2;
    }
    bad = source(argv[1], argv[2]);
    return bad;
}
