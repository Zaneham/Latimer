/*
 * scan.c — lower a pile of kernels and tally what got refused, whatever the
 * guest. The container says which guest a file is: a cubin is SASS, an hsaco
 * is AMDGCN, text is PTX. Tensix is raw words with no container, so it is the
 * one guest named by a flag.
 *
 *   scan [-f list.txt] [-d abend.dump] kernel.cubin | kernel.hsaco | kernel.ptx ...
 *   scan [-f list.txt] -a wormhole|blackhole kernel.bin ...
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_sass.h"
#include "lt_gcn.h"
#include "lt_ptx.h"
#include "lt_ttx.h"
#include "lt_why.h"
#include "lt_abd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* ---- Ceilings ---- */

#define SC_MAX_TXT  (32u * 1024u * 1024u)
#define SC_MAX_WORD 65536u
#define SC_MAX_BKT  256u
#define SC_MAX_PATH 512u

/* ---- Which guest a file is ---- */

typedef enum { G_NONE = 0, G_SASS, G_GCN, G_PTX, G_TTX } guest_t;

static guest_t   RUNG;
static uint8_t   IMG[LT_MAX_IMG];
static char      TXT[SC_MAX_TXT];
static lt_img_t  M;
static lt_pmod_t PM;

/* Shared IR scratch: one guest runs per invocation, so one block will do. */
static lt_blk_t  B;
static lt_vmap_t VM;
static lt_kprm_t PR;
static uint8_t   PBLK[LT_MAX_KBLK];

static const char *gname(guest_t g)
{
    switch (g) {
    case G_SASS: return "a cubin (SASS)";
    case G_GCN:  return "an hsaco (AMDGCN)";
    case G_PTX:  return "PTX";
    case G_TTX:  return "Tensix";
    case G_NONE: break;
    }
    return "unknown";
}

/* A refusal points at a name its caller may have on the stack, and the table
   is printed long after that has gone. */
static const char *keep(char *to, const char *what)
{
    assert(to != NULL);
    assert(LT_MAX_NAME > 1u);

    if (what == NULL) return NULL;
    (void)snprintf(to, LT_MAX_NAME, "%s", what);
    return to;
}

/* ============================ SASS ================================= */

typedef struct {
    uint16_t    code;
    const char *what;
    char        name[LT_MAX_NAME];
    uint32_t    key;
    uint32_t    a;
    uint32_t    b;
    uint32_t    n;
    uint32_t    k;
    uint32_t    last;
} bkts_t;

static bkts_t   BKT_S[SC_MAX_BKT];
static uint32_t NBKT_S;

static lt_skd_t   KD_S;
static lt_slw_t   SLW;
static lt_sinst_t I_S;
static lt_stgt_t  SM;

static uint32_t S_FILE, S_KERN, S_INS, S_DEC, S_LOW, S_FULL, S_CLEAN, S_LNCH;
static uint32_t S_KID;

static void tally_s(const lt_wrec_t *r)
{
    uint32_t key = (r->what == NULL) ? r->a : 0u;

    for (uint32_t k = 0; k < NBKT_S; k++) {
        if (BKT_S[k].code != r->code || BKT_S[k].key != key) continue;
        if ((BKT_S[k].what == NULL) != (r->what == NULL)) continue;
        if (r->what != NULL && strcmp(BKT_S[k].what, r->what) != 0) continue;
        BKT_S[k].n++;
        if (BKT_S[k].last != S_KID) { BKT_S[k].k++; BKT_S[k].last = S_KID; }
        return;
    }
    if (NBKT_S >= SC_MAX_BKT) return;

    BKT_S[NBKT_S].code = r->code;
    BKT_S[NBKT_S].what = keep(BKT_S[NBKT_S].name, r->what);
    BKT_S[NBKT_S].key  = key;
    BKT_S[NBKT_S].a    = r->a;
    BKT_S[NBKT_S].b    = r->b;
    BKT_S[NBKT_S].n    = 1u;
    BKT_S[NBKT_S].k    = 1u;
    BKT_S[NBKT_S].last = S_KID;
    NBKT_S++;
}

static void note_s(void)
{
    uint32_t n = lt_wn();

    if (n == 0u) return;
    for (uint32_t k = 0; k < n; k++) {
        const lt_wrec_t *r = lt_wat(k);

        if (r != NULL) tally_s(r);
    }
}

/* ---- The abend dump ---- */

static const char *ABP;
static uint32_t    ABN;
static lt_abd_t    AB;
static const char *PATH;
static const char *KNAME;

static void dis_s(char *out, uint32_t n, const lt_sinst_t *i)
{
    uint32_t p;
    int      k;

    assert(out != NULL);
    assert(n > 1u);

    k = snprintf(out, n, "%s", i->mnem);
    if (k < 0) { out[0] = '\0'; return; }
    p = (uint32_t)k;
    if (p >= n) return;

    if (i->on[LT_SN_DST] != 0u) {
        k = snprintf(out + p, n - p, " R%llu",
                     (unsigned long long)i->f[LT_SN_DST]);
        if (k < 0) return;
        p += (uint32_t)k;
        if (p >= n) return;
    }
    for (uint32_t j = 0; j < 3u; j++) {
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
        if (k < 0) return;
        p += (uint32_t)k;
        if (p >= n) return;
    }
}

static const char *fname_s(uint32_t f)
{
    assert(SLW.nfn <= LT_MAX_SFN);
    assert(M.nsym <= LT_MAX_SYM);

    if (f >= SLW.nfn) return NULL;
    if (SLW.fn[f].sym >= M.nsym) return NULL;
    return lt_ynam(&M, &M.syms[SLW.fn[f].sym]);
}

static void walk_s(uint32_t at)
{
    uint32_t cur = SLW.cur, spot = at;

    assert(SLW.nsite <= LT_MAX_SSITE);
    assert(SLW.cur < LT_MAX_SFN);

    for (uint32_t d = 0; d < LT_MAX_AFN; d++) {
        uint32_t up = LT_MAX_SFN;

        lt_abfn(&AB, fname_s(cur), spot);
        for (uint32_t k = 0; k < SLW.nsite && k < LT_MAX_SSITE; k++)
            if (SLW.site[k].callee == cur && SLW.site[k].caller != cur) {
                up   = SLW.site[k].caller;
                spot = SLW.site[k].at;
                break;
            }
        if (up >= SLW.nfn) return;
        cur = up;
    }
}

static void abend(uint32_t at, const uint8_t *raw, const lt_sinst_t *i)
{
    lt_akd_t kd;
    char     text[LT_MAX_ATXT];

    assert(ABN <= 1u);
    assert(LT_MAX_ATXT > 8u);

    if (ABP == NULL || ABN != 0u) return;

    lt_abini(&AB);
    lt_abgst(&AB, "sass", "sm89", KNAME, PATH);
    lt_absnp(&AB);
    if (i != NULL) {
        dis_s(text, (uint32_t)sizeof text, i);
        lt_abat(&AB, at, raw, 16u, text);
    } else if (raw != NULL) {
        lt_abat(&AB, at, raw, 16u, "(did not decode)");
    }
    walk_s(at);
    lt_abblk(&AB, &B);

    kd.entry = KD_S.code;
    kd.size  = KD_S.size;
    kd.cbank = KD_S.cbank;
    kd.cbase = KD_S.cbase;
    kd.psize = KD_S.psize;
    kd.smem  = KD_S.smem;
    kd.lmem  = KD_S.lmem;
    lt_abkd(&AB, &kd);

    if (lt_abfil(&AB, ABP) != 0) {
        fprintf(stderr, "scan: cannot write %s\n", ABP);
        return;
    }
    ABN++;
    fprintf(stderr, "scan: abend %s written to %s\n", lt_abnam(AB.code), ABP);
}

static void shape_s(const char *name)
{
    uint32_t used = 0u;

    lt_wclr();
    if (lt_sshp(&PR, &M, name, 0x160u) != LT_OK) { note_s(); return; }
    if (lt_kfill(PBLK, (uint32_t)sizeof PBLK, &used, &PR, 0x10000u,
                 lt_kgap(&PR, 0x10000u)) != LT_OK) {
        note_s();
        return;
    }
    S_LNCH++;
}

static uint32_t frame1(uint32_t f)
{
    const lt_sfn_t *fn  = &SLW.fn[f];
    uint32_t        bad = 0u;

    SLW.cur = f;
    for (uint32_t at = 0; at < fn->size; at += 16u) {
        uint64_t lo, hi;

        memcpy(&lo, fn->p + at, 8u);
        memcpy(&hi, fn->p + at + 8u, 8u);
        S_INS++;
        lt_wclr();

        if (lt_sdec(&I_S, lo, hi, SM) != LT_OK) {
            note_s();
            abend(at, fn->p + at, NULL);
            bad++;
            continue;
        }
        S_DEC++;
        if (lt_slem(&SLW, &I_S, at) != LT_OK) {
            note_s();
            abend(at, fn->p + at, &I_S);
            bad++;
            continue;
        }
        S_LOW++;
    }
    return bad;
}

static void kernel_s(const char *name)
{
    uint32_t bad = 0u;

    KNAME = name;
    if (lt_skd(&KD_S, &M, name, 0x160u) != LT_OK) { note_s(); return; }
    if (lt_stgt(&M, &SM) != LT_OK) { note_s(); return; }
    S_KERN++;
    S_KID++;

    lt_bini(&B);
    lt_vini(&VM);
    lt_slini(&SLW, &B, &VM, SM, &KD_S);
    lt_wclr();
    if (lt_slgrf(&SLW, &M, name) != LT_OK) { note_s(); return; }
    if (lt_slpre(&SLW) != LT_OK) note_s();

    for (uint32_t f = 0; f < SLW.nfn; f++) bad += frame1(f);
    if (bad != 0u) return;
    S_CLEAN++;

    lt_bini(&B);
    lt_vini(&VM);
    lt_slini(&SLW, &B, &VM, SM, &KD_S);
    lt_wclr();
    if (lt_slimg(&SLW, &M, name) != LT_OK) { note_s(); return; }
    S_FULL++;
    shape_s(name);
}

static void proc_s(void)
{
    S_FILE++;
    for (uint32_t k = 0; k < lt_snkr(&M); k++) {
        const char *nm = lt_sknm(&M, k);

        if (nm != NULL) kernel_s(nm);
    }
}

static void pick_s(void)
{
    uint32_t bk = 0u, bn = 0u, at = SC_MAX_BKT;

    for (uint32_t k = 0; k < NBKT_S; k++) {
        if (BKT_S[k].k == 0u) continue;
        if (BKT_S[k].k < bk) continue;
        if (BKT_S[k].k == bk && BKT_S[k].n <= bn) continue;
        bk = BKT_S[k].k; bn = BKT_S[k].n; at = k;
    }
    if (at == SC_MAX_BKT) return;

    printf("%7u %7u  W%03u %-9s ", BKT_S[at].k, BKT_S[at].n, BKT_S[at].code,
           lt_wname(BKT_S[at].code));
    if (BKT_S[at].what != NULL) printf("%s", BKT_S[at].what);
    else                        printf("%#x", BKT_S[at].a);
    if (BKT_S[at].b != 0u) printf("  (got %u wanted %u)", BKT_S[at].a, BKT_S[at].b);
    printf("\n");
    BKT_S[at].k = 0u;
}

static void report_s(void)
{
    printf("\nscan: %u files, %u kernels, %u instructions\n",
           S_FILE, S_KERN, S_INS);
    printf("scan: %u decoded (%u short), %u lowered (%u short)\n",
           S_DEC, S_INS - S_DEC, S_LOW, S_INS - S_LOW);
    printf("scan: %u kernels refused nothing, %u closed their labels\n",
           S_CLEAN, S_FULL);
    printf("scan: %u can be handed a parameter block the cubin describes\n",
           S_LNCH);
    if (NBKT_S == 0u) { printf("scan: nothing refused\n"); return; }

    printf("\n%7s %7s  %-4s %-9s %s\n", "kernels", "count", "code", "name", "what");
    for (uint32_t k = 0; k < NBKT_S; k++) pick_s();
}

/* ============================ AMDGCN =============================== */

typedef struct {
    uint16_t    code;
    const char *what;
    char        name[LT_MAX_NAME];
    uint32_t    key;
    uint32_t    a;
    uint32_t    b;
    uint32_t    n;
    uint32_t    k;
    uint32_t    last;
} bktg_t;

static bktg_t   BKT_G[SC_MAX_BKT];
static uint32_t NBKT_G;

static lt_gkd_t  KD_G;
static lt_glow_t GLW;
static lt_inst_t I_G;

static uint32_t G_FILE, G_DEAD, G_KERN, G_INS, G_DEC, G_LOW, G_CLEAN, G_FULL;
static uint32_t G_SIL, G_KID, G_LNCH;
static uint32_t TK[LT_G_COUNT], TC[LT_G_COUNT];

static const char *const GTNM[LT_G_COUNT] = {
    "unknown", "gfx900", "gfx90a", "gfx942", "gfx1010",
    "gfx1011", "gfx1012", "gfx1013", "gfx1030",
    "gfx1100", "gfx1150", "gfx1151", "gfx1200"
};

static void tally_g(const lt_wrec_t *r)
{
    uint32_t key = (r->what == NULL) ? r->a : 0u;

    for (uint32_t k = 0; k < NBKT_G; k++) {
        if (BKT_G[k].code != r->code || BKT_G[k].key != key) continue;
        if ((BKT_G[k].what == NULL) != (r->what == NULL)) continue;
        if (r->what != NULL && strcmp(BKT_G[k].what, r->what) != 0) continue;
        BKT_G[k].n++;
        if (BKT_G[k].last != G_KID) { BKT_G[k].k++; BKT_G[k].last = G_KID; }
        return;
    }
    if (NBKT_G >= SC_MAX_BKT) return;

    BKT_G[NBKT_G].code = r->code;
    BKT_G[NBKT_G].what = keep(BKT_G[NBKT_G].name, r->what);
    BKT_G[NBKT_G].key  = key;
    BKT_G[NBKT_G].a    = r->a;
    BKT_G[NBKT_G].b    = r->b;
    BKT_G[NBKT_G].n    = 1u;
    BKT_G[NBKT_G].k    = 1u;
    BKT_G[NBKT_G].last = G_KID;
    NBKT_G++;
}

static void note_g(void)
{
    uint32_t n = lt_wn();

    if (n == 0u) { G_SIL++; return; }
    for (uint32_t k = 0; k < n; k++) {
        const lt_wrec_t *r = lt_wat(k);

        if (r != NULL) tally_g(r);
    }
}

static uint32_t flen(uint32_t w0, lt_gtgt_t t)
{
    for (uint32_t i = 0; i < lt_gcn_fmtn; i++) {
        const lt_gfmt_t *f = &lt_gcn_fmt[i];

        if (f->tgt != (uint8_t)t) continue;
        if ((w0 & f->mask) == f->sig) return f->ndw != 0u ? f->ndw : 1u;
    }
    return 1u;
}

static uint32_t walk_g(const uint8_t *c, uint32_t size, lt_gtgt_t t)
{
    uint32_t at = 0u, bad = 0u;

    for (uint32_t n = 0; n < size / 4u && at < size; n++) {
        uint32_t w[LT_MAX_GDW + 1u];
        uint32_t avail = (size - at) / 4u;
        uint32_t take  = avail < LT_MAX_GDW + 1u ? avail : LT_MAX_GDW + 1u;

        memcpy(w, c + at, take * 4u);
        G_INS++;
        lt_wclr();

        if (lt_gdec(&I_G, w, take, t) != LT_OK) {
            note_g();
            bad++;
            at += flen(w[0], t) * 4u;
            continue;
        }
        G_DEC++;
        if (lt_gemit(&GLW, &I_G, at) != LT_OK) { note_g(); bad++; }
        else                                    G_LOW++;
        at += I_G.len * 4u;
    }
    return bad;
}

static void shape_g(const char *name)
{
    uint32_t used = 0u;

    lt_wclr();
    if (lt_gprm(&PR, &M, name) != LT_OK) { note_g(); return; }
    PR.grid[0] = PR.grid[1] = PR.grid[2] = 1u;
    PR.grp[0]  = 64u;
    PR.grp[1]  = PR.grp[2] = 1u;
    if (lt_kfill(PBLK, (uint32_t)sizeof PBLK, &used, &PR, 0x10000u,
                 lt_kgap(&PR, 0x10000u)) != LT_OK) {
        note_g();
        return;
    }
    G_LNCH++;
}

static uint32_t ninst(const uint8_t *c, uint32_t size, lt_gtgt_t t)
{
    uint32_t at = 0u, k = 0u;

    for (uint32_t n = 0u; n < size / 4u && at < size; n++) {
        uint32_t w[LT_MAX_GDW + 1u];
        uint32_t avail = (size - at) / 4u;
        uint32_t take  = avail < LT_MAX_GDW + 1u ? avail : LT_MAX_GDW + 1u;

        memcpy(w, c + at, take * 4u);
        if (lt_gdec(&I_G, w, take, t) != LT_OK) return k;
        at += I_G.len * 4u;
        k++;
    }
    return k;
}

static lt_res_t full_g(const uint8_t *c, lt_gtgt_t t)
{
    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&GLW, &B, &VM, t);
    lt_glvw(&GLW, &M, M.data, M.size, KD_G.code);
    lt_wclr();
    return lt_gkern(&GLW, c, KD_G.size, &KD_G);
}

static void kernel_g(const char *name, lt_gtgt_t t)
{
    const uint8_t *c;
    uint32_t       bad = 0u;
    lt_res_t       rc;

    G_KID++;
    lt_wclr();
    if (lt_gkd(&KD_G, &M, name) != LT_OK) { note_g(); return; }
    G_KERN++;
    TK[t]++;
    c = M.data + KD_G.code;

    lt_bini(&B);
    lt_vini(&VM);
    lt_glini(&GLW, &B, &VM, t);
    lt_wclr();

    /* The walk takes an instruction at a time, so a mask or a call that only
       the whole kernel explains is not a refusal once the kernel goes in. */
    rc  = full_g(c, t);
    if (rc == LT_OK) {
        uint32_t n = ninst(c, KD_G.size, t);
        G_INS += n; G_DEC += n; G_LOW += n;
    } else {
        lt_bini(&B);
        lt_vini(&VM);
        lt_glini(&GLW, &B, &VM, t);
        lt_glvw(&GLW, &M, M.data, M.size, KD_G.code);
        GLW.trk = 1u;
        lt_wclr();
        if (lt_gpre(&GLW, &KD_G) != LT_OK) { note_g(); bad = 1u; }
        bad += walk_g(c, KD_G.size, t);
        if (bad != 0u) return;
    }
    G_CLEAN++;
    TC[t]++;
    if (rc != LT_OK) { (void)full_g(c, t); note_g(); return; }
    G_FULL++;
    shape_g(name);
}

static int iskd(const char *s)
{
    size_t n = strlen(s);

    return n > 3u && strcmp(s + n - 3u, ".kd") == 0;
}

static void proc_g(void)
{
    lt_gtgt_t t;

    G_FILE++;
    t = lt_gtgt(M.eflags);
    if (t == LT_G_UNK) {
        (void)LT_WHY(LT_W_BADMACH, LT_EISA, NULL, 0u, M.eflags & 0xFFu, 0u);
        note_g();
        return;
    }
    for (uint32_t k = 0; k < M.nsym && k < LT_MAX_SYM; k++) {
        const char *s = lt_ynam(&M, &M.syms[k]);
        char        nm[LT_MAX_NAME];
        size_t      w;

        if (!iskd(s)) continue;
        w = strlen(s) - 3u;
        if (w >= sizeof nm) continue;
        memcpy(nm, s, w);
        nm[w] = '\0';
        kernel_g(nm, t);
    }
}

static void bytgt(void)
{
    printf("\n%-9s %8s %8s\n", "target", "kernels", "clean");
    for (uint32_t t = 1; t < LT_G_COUNT; t++) {
        if (TK[t] == 0u) continue;
        printf("%-9s %8u %8u\n", GTNM[t] != NULL ? GTNM[t] : "?", TK[t], TC[t]);
    }
}

static void pick_g(void)
{
    uint32_t bk = 0u, bn = 0u, at = SC_MAX_BKT;

    for (uint32_t k = 0; k < NBKT_G; k++) {
        if (BKT_G[k].k == 0u) continue;
        if (BKT_G[k].k < bk) continue;
        if (BKT_G[k].k == bk && BKT_G[k].n <= bn) continue;
        bk = BKT_G[k].k; bn = BKT_G[k].n; at = k;
    }
    if (at == SC_MAX_BKT) return;

    printf("%7u %7u  W%03u %-9s ", BKT_G[at].k, BKT_G[at].n, BKT_G[at].code,
           lt_wname(BKT_G[at].code));
    if (BKT_G[at].what != NULL) printf("%s", BKT_G[at].what);
    else                        printf("%#x", BKT_G[at].a);
    if (BKT_G[at].b != 0u) printf("  (got %u wanted %u)", BKT_G[at].a, BKT_G[at].b);
    printf("\n");
    BKT_G[at].k = 0u;
}

static void report_g(void)
{
    printf("\nscan: %u files (%u would not load), %u kernels, %u instructions\n",
           G_FILE, G_DEAD, G_KERN, G_INS);
    printf("scan: %u decoded (%u short), %u lowered (%u short)\n",
           G_DEC, G_INS - G_DEC, G_LOW, G_INS - G_LOW);
    printf("scan: %u kernels refused nothing, %u closed their labels\n",
           G_CLEAN, G_FULL);
    printf("scan: %u can be handed a parameter block the hsaco describes\n",
           G_LNCH);
    if (G_SIL != 0u) printf("scan: %u refusals recorded no reason\n", G_SIL);
    bytgt();
    if (NBKT_G == 0u) { printf("\nscan: nothing refused\n"); return; }

    printf("\n%7s %7s  %-4s %-9s %s\n", "kernels", "count", "code", "name", "what");
    for (uint32_t k = 0; k < NBKT_G; k++) pick_g();
}

/* ============================ PTX ================================= */

typedef struct {
    uint16_t code;
    char     what[48];
    uint32_t key;
    uint32_t a;
    uint32_t b;
    uint32_t n;
    uint32_t k;
    uint32_t last;
} bktp_t;

static bktp_t   BKT_P[SC_MAX_BKT];
static uint32_t NBKT_P;

static uint32_t P_FILE, P_DEAD, P_FN, P_ENT, P_CLEAN, P_BAD, P_SIL, P_KID;

static void tally_p(const lt_wrec_t *r)
{
    const char *s   = (r->what != NULL) ? r->what : "";
    uint32_t    key = (r->what == NULL) ? r->a : 0u;

    assert(r != NULL);
    assert(NBKT_P <= SC_MAX_BKT);

    for (uint32_t k = 0; k < NBKT_P; k++) {
        if (BKT_P[k].code != r->code || BKT_P[k].key != key) continue;
        if (strcmp(BKT_P[k].what, s) != 0) continue;
        BKT_P[k].n++;
        if (BKT_P[k].last != P_KID) { BKT_P[k].k++; BKT_P[k].last = P_KID; }
        return;
    }
    if (NBKT_P >= SC_MAX_BKT) return;

    BKT_P[NBKT_P].code = r->code;
    (void)snprintf(BKT_P[NBKT_P].what, sizeof BKT_P[NBKT_P].what, "%s", s);
    BKT_P[NBKT_P].key  = key;
    BKT_P[NBKT_P].a    = r->a;
    BKT_P[NBKT_P].b    = r->b;
    BKT_P[NBKT_P].n    = 1u;
    BKT_P[NBKT_P].k    = 1u;
    BKT_P[NBKT_P].last = P_KID;
    NBKT_P++;
}

static void note_p(void)
{
    uint32_t n = lt_wn();

    assert(n <= LT_MAX_WHY);
    assert(NBKT_P <= SC_MAX_BKT);

    if (n == 0u) { P_SIL++; return; }
    for (uint32_t k = 0; k < n; k++) {
        const lt_wrec_t *r = lt_wat(k);

        if (r != NULL) tally_p(r);
    }
}

static void fn1(uint32_t i)
{
    assert(i < PM.nfn);
    assert(PM.nfn <= LT_MAX_PFN);

    P_KID++;
    P_FN++;
    if (PM.fns[i].entry != 0u) P_ENT++;

    lt_wclr();
    if (lt_pkern(&B, &VM, &PM, i) == LT_OK) { P_CLEAN++; return; }
    note_p();
    P_BAD++;
}

static void proc_p(void)
{
    P_FILE++;
    for (uint32_t i = 0; i < PM.nfn && i < LT_MAX_PFN; i++) fn1(i);
}

static void pick_p(void)
{
    uint32_t bk = 0u, bn = 0u, at = SC_MAX_BKT;

    assert(NBKT_P <= SC_MAX_BKT);

    for (uint32_t k = 0; k < NBKT_P; k++) {
        if (BKT_P[k].k == 0u) continue;
        if (BKT_P[k].k < bk) continue;
        if (BKT_P[k].k == bk && BKT_P[k].n <= bn) continue;
        bk = BKT_P[k].k; bn = BKT_P[k].n; at = k;
    }
    if (at == SC_MAX_BKT) return;

    printf("%7u %7u  W%03u %-9s ", BKT_P[at].k, BKT_P[at].n, BKT_P[at].code,
           lt_wname(BKT_P[at].code));
    if (BKT_P[at].what[0] != '\0') printf("%s", BKT_P[at].what);
    else                           printf("%#x", BKT_P[at].a);
    if (BKT_P[at].b != 0u) printf("  (got %u wanted %u)", BKT_P[at].a, BKT_P[at].b);
    printf("\n");
    BKT_P[at].k = 0u;
}

static void report_p(void)
{
    assert(P_CLEAN + P_BAD <= P_FN);
    assert(P_ENT <= P_FN);

    printf("\nscan: %u files (%u would not parse), %u functions, %u entries\n",
           P_FILE, P_DEAD, P_FN, P_ENT);
    printf("scan: %u lowered clean, %u refused\n", P_CLEAN, P_BAD);
    if (P_SIL != 0u) printf("scan: %u refusals recorded no reason\n", P_SIL);
    if (NBKT_P == 0u) { printf("\nscan: nothing refused\n"); return; }

    printf("\n%7s %7s  %-4s %-9s %s\n", "fns", "count", "code", "name", "what");
    for (uint32_t k = 0; k < NBKT_P; k++) pick_p();
}

/* ============================ Tensix ============================== */

typedef struct {
    uint16_t    code;
    const char *what;
    char        name[LT_MAX_NAME];
    uint32_t    key;
    uint32_t    a;
    uint32_t    b;
    uint32_t    n;
    uint32_t    k;
    uint32_t    last;
} bktt_t;

static bktt_t   BKT_T[SC_MAX_BKT];
static uint32_t NBKT_T;

static uint32_t   WRD[SC_MAX_WORD];
static lt_tinst_t I_T;
static lt_tlw_t   TLW;

static uint32_t T_KERN, T_DEAD, T_INS, T_DEC, T_LOW, T_CLEAN, T_SIL, T_KID;
static uint32_t T_SFP, T_SFPL;
static uint32_t TTK[LT_T_COUNT], TTC[LT_T_COUNT];

static lt_tarch_t ARCH = LT_T_WORMHOLE;

static const char *const TARN[LT_T_COUNT] = {
    "unknown", "wormhole", "blackhole"
};

static void tally_t(const lt_wrec_t *r)
{
    uint32_t key = (r->what == NULL) ? r->a : 0u;

    assert(r != NULL);
    assert(NBKT_T <= SC_MAX_BKT);

    for (uint32_t k = 0; k < NBKT_T; k++) {
        if (BKT_T[k].code != r->code || BKT_T[k].key != key) continue;
        if ((BKT_T[k].what == NULL) != (r->what == NULL)) continue;
        if (r->what != NULL && strcmp(BKT_T[k].what, r->what) != 0) continue;
        BKT_T[k].n++;
        if (BKT_T[k].last != T_KID) { BKT_T[k].k++; BKT_T[k].last = T_KID; }
        return;
    }
    if (NBKT_T >= SC_MAX_BKT) return;

    BKT_T[NBKT_T].code = r->code;
    BKT_T[NBKT_T].what = keep(BKT_T[NBKT_T].name, r->what);
    BKT_T[NBKT_T].key  = key;
    BKT_T[NBKT_T].a    = r->a;
    BKT_T[NBKT_T].b    = r->b;
    BKT_T[NBKT_T].n    = 1u;
    BKT_T[NBKT_T].k    = 1u;
    BKT_T[NBKT_T].last = T_KID;
    NBKT_T++;
}

static void note_t(void)
{
    uint32_t n = lt_wn();

    assert(n <= LT_MAX_WHY);
    assert(NBKT_T <= SC_MAX_BKT);

    if (n == 0u) { T_SIL++; return; }
    for (uint32_t k = 0; k < n; k++) {
        const lt_wrec_t *r = lt_wat(k);

        if (r != NULL) tally_t(r);
    }
}

static void walk_t(uint32_t nw)
{
    uint32_t bad = 0u;

    assert(nw <= SC_MAX_WORD);
    assert(ARCH < LT_T_COUNT);

    lt_bini(&B);
    lt_vini(&VM);
    lt_tlini(&TLW, &B, &VM, ARCH);

    for (uint32_t at = 0; at < nw && at < SC_MAX_WORD; at++) {
        int sfp;

        T_INS++;
        lt_wclr();
        if (lt_tdec(&I_T, WRD[at], ARCH) != LT_OK) { note_t(); bad++; continue; }
        T_DEC++;
        sfp = I_T.mnem != NULL && strncmp(I_T.mnem, "SFP", 3u) == 0;
        T_SFP += sfp ? 1u : 0u;
        if (lt_tlem(&TLW, &I_T, at) != LT_OK) { note_t(); bad++; continue; }
        T_LOW++;
        T_SFPL += sfp ? 1u : 0u;
    }
    if (bad == 0u) { T_CLEAN++; TTC[ARCH]++; }
}

static void file1_t(const char *path)
{
    FILE    *f = fopen(path, "rb");
    uint32_t n;

    assert(path != NULL);
    assert(sizeof WRD == SC_MAX_WORD * 4u);

    if (f == NULL) { fprintf(stderr, "scan: cannot read %s\n", path); return; }
    n = (uint32_t)fread(WRD, 1u, sizeof WRD, f);
    fclose(f);

    T_KID++;
    if (n < 4u) { T_DEAD++; return; }
    T_KERN++;
    TTK[ARCH]++;
    walk_t(n / 4u);
}

static void byarch(void)
{
    assert(T_KERN >= T_CLEAN);
    assert(LT_T_COUNT > 1);

    printf("\n%-10s %8s %8s\n", "arch", "kernels", "clean");
    for (uint32_t t = 1; t < (uint32_t)LT_T_COUNT; t++) {
        if (TTK[t] == 0u) continue;
        printf("%-10s %8u %8u\n", TARN[t] != NULL ? TARN[t] : "?", TTK[t], TTC[t]);
    }
}

static void pick_t(void)
{
    uint32_t bk = 0u, bn = 0u, at = SC_MAX_BKT;

    assert(NBKT_T <= SC_MAX_BKT);
    assert(SC_MAX_BKT > 0u);

    for (uint32_t k = 0; k < NBKT_T; k++) {
        if (BKT_T[k].k == 0u) continue;
        if (BKT_T[k].k < bk) continue;
        if (BKT_T[k].k == bk && BKT_T[k].n <= bn) continue;
        bk = BKT_T[k].k; bn = BKT_T[k].n; at = k;
    }
    if (at == SC_MAX_BKT) return;

    printf("%7u %7u  W%03u %-9s ", BKT_T[at].k, BKT_T[at].n, BKT_T[at].code,
           lt_wname(BKT_T[at].code));
    if (BKT_T[at].what != NULL) printf("%s", BKT_T[at].what);
    else                        printf("%#x", BKT_T[at].a);
    if (BKT_T[at].b != 0u) printf("  (got %u wanted %u)", BKT_T[at].a, BKT_T[at].b);
    printf("\n");
    BKT_T[at].k = 0u;
}

static void report_t(void)
{
    assert(T_DEC <= T_INS);
    assert(T_LOW <= T_DEC);

    printf("\nscan: %u kernels (%u held no word), %u instructions\n",
           T_KERN, T_DEAD, T_INS);
    printf("scan: %u decoded (%u short), %u lowered (%u short)\n",
           T_DEC, T_INS - T_DEC, T_LOW, T_INS - T_LOW);
    printf("scan: %u of %u are the SFPU, %u of those lowered\n",
           T_SFP, T_DEC, T_SFPL);
    printf("scan: %u kernels refused nothing\n", T_CLEAN);
    if (T_SIL != 0u) printf("scan: %u refusals recorded no reason\n", T_SIL);
    byarch();
    if (NBKT_T == 0u) { printf("\nscan: nothing refused\n"); return; }

    printf("\n%7s %7s  %-4s %-9s %s\n", "kernels", "count", "code", "name", "what");
    for (uint32_t k = 0; k < NBKT_T; k++) pick_t();
}

static int setarch(const char *s)
{
    assert(s != NULL);
    assert(LT_T_COUNT > 1);

    for (uint32_t t = 1; t < (uint32_t)LT_T_COUNT; t++) {
        if (TARN[t] == NULL || strcmp(TARN[t], s) != 0) continue;
        ARCH = (lt_tarch_t)t;
        return 0;
    }
    fprintf(stderr, "scan: no arch called %s\n", s);
    return 1;
}

/* ============================ Driving ============================= */

static guest_t sniff(const char *path)
{
    FILE    *f = fopen(path, "rb");
    uint32_t n;

    if (f == NULL) { fprintf(stderr, "scan: cannot read %s\n", path); return G_NONE; }
    n = (uint32_t)fread(IMG, 1u, sizeof IMG, f);
    if (n == sizeof IMG && fgetc(f) != EOF) {
        fprintf(stderr, "scan: %s is over %u MB, raise LT_MAX_IMG\n",
                path, LT_MAX_IMG >> 20);
        fclose(f);
        return G_NONE;
    }
    fclose(f);
    if (n == 0u) return G_NONE;

    if (n >= 4u && IMG[0] == 0x7Fu && IMG[1] == 'E'
        && IMG[2] == 'L' && IMG[3] == 'F') {
        lt_wclr();
        if (lt_load(&M, IMG, n) != LT_OK) return G_NONE;
        if (M.isa == LT_ISA_SASS) return G_SASS;
        if (M.isa == LT_ISA_GCN)  return G_GCN;
        return G_NONE;
    }
    return G_PTX;
}

/* SASS and GCN reload M in sniff; PTX must read its own text buffer. */
static int loadp(const char *path)
{
    FILE    *f = fopen(path, "rb");
    uint32_t n;

    if (f == NULL) { fprintf(stderr, "scan: cannot read %s\n", path); return -1; }
    n = (uint32_t)fread(TXT, 1u, sizeof TXT, f);
    fclose(f);

    P_KID++;
    lt_wclr();
    if (n == 0u || lt_pmod(&PM, TXT, n) != LT_OK) { note_p(); P_DEAD++; return -1; }
    return 0;
}

static void one(const char *path)
{
    guest_t g;

    if (RUNG == G_TTX) { file1_t(path); return; }

    g = sniff(path);
    if (RUNG == G_NONE) {
        if (g == G_NONE) {
            fprintf(stderr, "scan: cannot tell what %s is; it is not a "
                    "cubin, an hsaco or PTX\n", path);
            return;
        }
        RUNG = g;
    } else if (g != G_NONE && g != RUNG) {
        fprintf(stderr, "scan: %s is %s, this run is scanning %s; skipped\n",
                path, gname(g), gname(RUNG));
        return;
    }

    switch (RUNG) {
    case G_SASS:
        if (g == G_SASS) proc_s();
        else { G_DEAD++; fprintf(stderr, "scan: %s did not load\n", path); }
        break;
    case G_GCN:
        if (g == G_GCN) proc_g();
        else { G_DEAD++; fprintf(stderr, "scan: %s did not load\n", path); }
        break;
    case G_PTX:
        if (loadp(path) == 0) proc_p();
        break;
    case G_TTX:
    case G_NONE:
        break;
    }
}

static void list(const char *path)
{
    char  ln[SC_MAX_PATH];
    FILE *f = fopen(path, "r");

    assert(path != NULL);
    assert(sizeof ln == SC_MAX_PATH);

    if (f == NULL) { fprintf(stderr, "scan: cannot read %s\n", path); return; }
    while (fgets(ln, (int)sizeof ln, f) != NULL) {
        size_t n = strlen(ln);

        while (n > 0u && (ln[n - 1u] == '\n' || ln[n - 1u] == '\r')) ln[--n] = '\0';
        if (n != 0u) one(ln);
    }
    fclose(f);
}

static void report(void)
{
    switch (RUNG) {
    case G_SASS: report_s(); break;
    case G_GCN:  report_g(); break;
    case G_PTX:  report_p(); break;
    case G_TTX:  report_t(); break;
    case G_NONE: fprintf(stderr, "scan: nothing to scan\n"); break;
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: scan [-f list.txt] [-d abend.dump] "
                "kernel.cubin | kernel.hsaco | kernel.ptx ...\n"
                "       scan [-f list.txt] -a wormhole|blackhole kernel.bin ...\n");
        return 2;
    }

    for (int k = 1; k < argc; k++) {
        if (strcmp(argv[k], "-a") == 0 && k + 1 < argc) {
            if (setarch(argv[++k]) != 0) return 2;
            RUNG = G_TTX;
        } else if (strcmp(argv[k], "-d") == 0 && k + 1 < argc) {
            ABP = argv[++k];
        } else if (strcmp(argv[k], "-f") == 0 && k + 1 < argc) {
            list(argv[++k]);
        } else {
            one(argv[k]);
        }
    }
    report();
    return 0;
}
