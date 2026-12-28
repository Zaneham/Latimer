/*
 * tspv.c — the SPIR-V back end.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef _WIN32
#define _GNU_SOURCE
#endif

#include "tharns.h"
#include "lt_why.h"
#include "lt_spv.h"
#include "lt_cfg.h"
#include "lt_ptx.h"
#include <string.h>
#include <stdlib.h>
#include <dirent.h>

static lt_blk_t  B;
static lt_kmod_t S;
static int32_t   GHOST;
static const uint32_t LSZ[3] = { 8u, 1u, 1u };

static int32_t kon(lt_blk_t *b, int64_t v, lt_itype_t t)
{
    int32_t d = lt_bval(b);

    if (lt_bemit(b, LT_IR_CONST, t, &d, 1u, v, 0u) != LT_OK) return LT_V_NONE;
    return d;
}

static int32_t un(lt_blk_t *b, uint32_t op, lt_itype_t t, int32_t s, int64_t im)
{
    int32_t a[2];

    a[0] = lt_bval(b);
    a[1] = s;
    if (lt_bemit(b, op, t, a, (s == LT_V_NONE) ? 1u : 2u, im, 0u) != LT_OK)
        return LT_V_NONE;
    return a[0];
}

static int32_t bin(lt_blk_t *b, uint32_t op, lt_itype_t t, int32_t p, int32_t q)
{
    int32_t a[3];

    a[0] = lt_bval(b);
    a[1] = p;
    a[2] = q;
    if (lt_bemit(b, op, t, a, 3u, 0, 0u) != LT_OK) return LT_V_NONE;
    return a[0];
}

static int32_t fkon(lt_blk_t *b, float v)
{
    union { float f; uint32_t u; } c;

    c.f = v;
    return kon(b, (int64_t)c.u, LT_IT_F32);
}

static void vadd(void)
{
    int32_t st[3];

    lt_bini(&B);
    B.wave = 32u;
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t pb = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 2, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t x = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t y = bin(&B, LT_IR_LOAD, LT_IT_I32, pb, off);
    int32_t z = bin(&B, LT_IR_IADD, LT_IT_I32, x, y);

    st[0] = po; st[1] = off; st[2] = z;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
}

static void cbr(void)
{
    int32_t st[3], br[2];

    lt_bini(&B);
    B.wave = 32u;
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t x  = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t c  = bin(&B, LT_IR_CMP, LT_IT_I32, x, kon(&B, 3, LT_IT_I32));
    int32_t hi = lt_bget(&B, "$hi", 3u);
    int32_t en = lt_bget(&B, "$en", 3u);

    B.ins[B.nins - 1u].imm = (int64_t)LT_CM_LT;
    br[0] = c; br[1] = hi;
    (void)lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    st[0] = po; st[1] = off; st[2] = kon(&B, 70, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_BR, LT_IT_NONE, &en, 1u, 0, 0u);
    (void)lt_bmark(&B, "$hi", 3u);
    st[2] = kon(&B, 7, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bmark(&B, "$en", 3u);
}

static void xlane(void)
{
    int32_t st[3];

    lt_bini(&B);
    B.wave = 32u;
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i0 = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i0, kon(&B, 4, LT_IT_U64));
    int32_t v = bin(&B, LT_IR_LOAD, LT_IT_I32, pa, off);
    int32_t z = kon(&B, 0, LT_IT_U64);

    st[0] = z; st[1] = off; st[2] = v;
    (void)lt_bemit(&B, LT_IR_SSTORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_BAR, LT_IT_NONE, NULL, 0u, 0, 0u);

    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t j  = bin(&B, LT_IR_IADD, LT_IT_U64, i, kon(&B, 1, LT_IT_U64));
    int32_t m  = bin(&B, LT_IR_BAND, LT_IT_U64, j, kon(&B, 3, LT_IT_U64));
    int32_t o2 = bin(&B, LT_IR_IMUL, LT_IT_U64, m, kon(&B, 4, LT_IT_U64));
    int32_t w  = bin(&B, LT_IR_SLOAD, LT_IT_I32, z, o2);

    st[0] = po; st[1] = off; st[2] = w;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    B.smem = 16u;
}

static void atoms(void)
{
    int32_t st[3], at[5];

    lt_bini(&B);
    B.wave = 32u;
    int32_t pc = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t pg = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t z  = kon(&B, 0, LT_IT_U64);

    at[0] = lt_bval(&B); at[1] = pc; at[2] = z; at[3] = kon(&B, 3, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_ATOMADD, LT_IT_I32, at, 4u, 0, 0u);
    at[0] = lt_bval(&B); at[3] = kon(&B, 5, LT_IT_I32); at[4] = kon(&B, 9, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_ATOMCAS, LT_IT_I32, at, 5u, 0, 0u);
    at[0] = lt_bval(&B); at[3] = kon(&B, 7, LT_IT_U64);
    (void)lt_bemit(&B, LT_IR_ATOMMAX, LT_IT_U64, at, 4u, 0, 0u);
    st[0] = pg; st[1] = z; st[2] = at[0];
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U64, st, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_FENCE, LT_IT_NONE, NULL, 0u,
                   LT_MPACK(LT_MO_ACQREL, LT_MS_AGENT), 0u);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
    st[2] = kon(&B, 99, LT_IT_U64);
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U64, st, 3u, 0, 0u);
}

static void launch(void)
{
    int32_t st[3], se[4];

    lt_bini(&B);
    B.wave = 32u;
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 1, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t n  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LSZ_X);
    int32_t g  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_GID_Y);
    int32_t gg = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_GSZ_Z);
    int32_t ln = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LANE);
    int32_t s1 = bin(&B, LT_IR_IADD, LT_IT_U64, i, n);
    int32_t s2 = bin(&B, LT_IR_IADD, LT_IT_U64, g, gg);
    int32_t s3 = bin(&B, LT_IR_IADD, LT_IT_U64, s1, s2);
    int32_t s4 = bin(&B, LT_IR_IADD, LT_IT_U64, s3, ln);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t v  = bin(&B, LT_IR_LOAD, LT_IT_F32, pa, off);
    int32_t f  = un(&B, LT_IR_CVT, LT_IT_F32, s4,
                    LT_CPACK(LT_RM_RNE, LT_IT_U64));
    int32_t w  = bin(&B, LT_IR_FMUL, LT_IT_F32, v, f);
    int32_t q  = un(&B, LT_IR_CVT, LT_IT_I32, w,
                    LT_CPACK(LT_RM_RNE, LT_IT_F32));
    int32_t r  = bin(&B, LT_IR_IADD, LT_IT_I32, q, kon(&B, 1, LT_IT_I32));
    int32_t c  = bin(&B, LT_IR_CMP, LT_IT_F32, w, fkon(&B, 2.0f));

    B.ins[B.nins - 1u].imm = (int64_t)LT_CM_GEU;
    se[0] = lt_bval(&B); se[1] = r; se[2] = q; se[3] = c;
    (void)lt_bemit(&B, LT_IR_SEL, LT_IT_I32, se, 4u, 0, 0u);
    st[0] = po; st[1] = off; st[2] = se[0];
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
}

static void maths(void)
{
    int32_t se[4];

    lt_bini(&B);
    B.wave = 32u;
    int32_t v = fkon(&B, 3.0f);
    int32_t a = un(&B, LT_IR_FSQRT, LT_IT_F32, v, 0);
    int32_t b = un(&B, LT_IR_FLOG2, LT_IT_F32, a, 0);
    int32_t c = bin(&B, LT_IR_FMIN, LT_IT_F32, b, v);
    int32_t d = un(&B, LT_IR_FROUND, LT_IT_F32, c, 0);
    int32_t i = un(&B, LT_IR_CVT, LT_IT_I32, d,
                   LT_CPACK(LT_RM_RNE, LT_IT_F32));
    int32_t h = bin(&B, LT_IR_IMULH, LT_IT_I32, i, i);
    int32_t q = bin(&B, LT_IR_IDIV, LT_IT_I32, h, i);
    int32_t r = bin(&B, LT_IR_IREM, LT_IT_U32, q, i);
    int32_t m = bin(&B, LT_IR_IMIN, LT_IT_I32, r, q);
    int32_t p = un(&B, LT_IR_BPOPC, LT_IT_B32, m, 0);
    int32_t l = un(&B, LT_IR_BCLZ, LT_IT_B32, p, 0);
    int32_t x = bin(&B, LT_IR_CMP, LT_IT_F32, d, v);
    int32_t y = un(&B, LT_IR_BNOT, LT_IT_PRED, x, 0);

    B.ins[B.nins - 2u].imm = (int64_t)LT_CM_NAN;
    se[0] = lt_bval(&B); se[1] = l; se[2] = p; se[3] = y;
    (void)lt_bemit(&B, LT_IR_SEL, LT_IT_B32, se, 4u, 0, 0u);
    (void)un(&B, LT_IR_CVT, LT_IT_F64, se[0], LT_CPACK(LT_RM_RNE, LT_IT_B32));
    (void)un(&B, LT_IR_CVT, LT_IT_U16, se[0], LT_CPACK(LT_RM_RNE, LT_IT_B32));
    (void)un(&B, LT_IR_MOV, LT_IT_F32, se[0], 0);
    (void)un(&B, LT_IR_MOV, LT_IT_I64, x, 0);
}

static void local(void)
{
    int32_t st[3];

    lt_bini(&B);
    B.wave = 32u;
    int32_t lm = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LMEM);
    int32_t p  = bin(&B, LT_IR_IADD, LT_IT_U64, lm, kon(&B, 8, LT_IT_U64));
    int32_t z  = kon(&B, 0, LT_IT_U64);

    st[0] = p; st[1] = z; st[2] = kon(&B, 42, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    int32_t v  = bin(&B, LT_IR_LOAD, LT_IT_I32, lm, kon(&B, 8, LT_IT_U64));
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    st[0] = po; st[1] = z; st[2] = v;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
    B.lmem = 16u;
}

static void wavek(void)
{
    int32_t st[3];

    lt_bini(&B);
    B.wave = 32u;
    int32_t po = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    int32_t i  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t ln = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LANE);
    int32_t off = bin(&B, LT_IR_IMUL, LT_IT_U64, i, kon(&B, 4, LT_IT_U64));
    int32_t c  = bin(&B, LT_IR_CMP, LT_IT_U32, ln, kon(&B, 4, LT_IT_U32));

    B.ins[B.nins - 1u].imm = (int64_t)LT_CM_LT;

    int32_t m = un(&B, LT_IR_BALLOT, LT_IT_U32, c, 0);
    int32_t w = un(&B, LT_IR_BALLOT, LT_IT_U64, c, 0);
    int32_t y = un(&B, LT_IR_VANY, LT_IT_PRED, c, 0);
    int32_t l = un(&B, LT_IR_VALL, LT_IT_PRED, c, 0);
    int32_t sh = bin(&B, LT_IR_SHUFFLE, LT_IT_U32, m, kon(&B, 0, LT_IT_U32));
    int32_t rl = bin(&B, LT_IR_READLANE, LT_IT_U32, ln, kon(&B, 1, LT_IT_U32));
    int32_t a = un(&B, LT_IR_CVT, LT_IT_U32, y, LT_CPACK(LT_RM_RNE, LT_IT_PRED));
    int32_t b = un(&B, LT_IR_CVT, LT_IT_U32, l, LT_CPACK(LT_RM_RNE, LT_IT_PRED));
    int32_t d = un(&B, LT_IR_CVT, LT_IT_U32, w, LT_CPACK(LT_RM_RNE, LT_IT_U64));
    int32_t e = bin(&B, LT_IR_IADD, LT_IT_U32, sh, rl);
    int32_t f = bin(&B, LT_IR_IADD, LT_IT_U32, a, b);
    int32_t g = bin(&B, LT_IR_IADD, LT_IT_U32, e, f);
    int32_t h = bin(&B, LT_IR_IADD, LT_IT_U32, g, d);

    st[0] = po; st[1] = off; st[2] = h;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);
}

/* ---- Validator ---- */

static int isexe(const char *p)
{
    FILE *f = fopen(p, "rb");

    if (f == NULL) return 0;
    (void)fclose(f);
    return 1;
}

static int indir(char *out, int max, const char *dir, const char *sub)
{
    DIR           *d = opendir(dir);
    struct dirent *e;
    int            hit = 0;

    if (d == NULL) return 0;
    for (int i = 0; i < 4096 && !hit && (e = readdir(d)) != NULL; i++) {
        if (e->d_name[0] == '.') continue;
        (void)snprintf(out, (size_t)max, "%s/%s/%s/spirv-val.exe", dir,
                       e->d_name, sub);
        if (isexe(out)) hit = 1;
    }
    (void)closedir(d);
    return hit;
}

static int onpath(char *out, int max)
{
    const char *path = getenv("PATH");
    const char *exe[2] = { "spirv-val.exe", "spirv-val" };

    for (int i = 0; path != NULL && i < 512; i++) {
        const char *sep = strpbrk(path, ";");
        size_t      n   = (sep != NULL) ? (size_t)(sep - path) : strlen(path);

        for (int k = 0; k < 2 && n > 0u && n < 512u; k++) {
            (void)snprintf(out, (size_t)max, "%.*s/%s", (int)n, path, exe[k]);
            if (isexe(out)) return 1;
        }
        if (sep == NULL) break;
        path = sep + 1;
    }
    return 0;
}

static int findval(char *out, int max)
{
    const char *env = getenv("SPIRV_VAL");

    if (env != NULL && isexe(env)) {
        (void)snprintf(out, (size_t)max, "%s", env);
        return 1;
    }
    if (onpath(out, max)) return 1;
    (void)snprintf(out, (size_t)max, "C:/LLVM/bin/spirv-val.exe");
    if (isexe(out)) return 1;
    if (indir(out, max, "C:/VulkanSDK", "Bin")) return 1;
    if (indir(out, max, "C:/Program Files", "bin")) return 1;
    if (indir(out, max, "C:/Program Files", "Bin")) return 1;
    return 0;
}

static int validate(const char *val, const char *name)
{
    static char cmd[2048];
    char        fn[128];
    FILE       *f;

    (void)snprintf(fn, sizeof fn, "obj/%s.spv", name);
    f = fopen(fn, "wb");
    if (f == NULL) return 0;
    if (fwrite(S.word, 4u, S.nword, f) != S.nword) { (void)fclose(f); return 0; }
    (void)fclose(f);
    (void)snprintf(cmd, sizeof cmd, "\"%s\" --target-env vulkan1.2 %s", val, fn);
    return system(cmd) == 0;
}

static int vchk(const lt_kmod_t *s)
{
    static char val[1024];
    static char cmd[2048];
    static int  got = -1;
    FILE       *f;

    if (got < 0) got = findval(val, sizeof val);
    if (got == 0) return 1;
    f = fopen("obj/spvchk.spv", "wb");
    if (f == NULL) return 0;
    if (fwrite(s->word, 4u, s->nword, f) != s->nword) { (void)fclose(f); return 0; }
    (void)fclose(f);
    (void)snprintf(cmd, sizeof cmd,
                   "\"%s\" --target-env vulkan1.2 obj/spvchk.spv", val);
    return system(cmd) == 0;
}

static int known(uint32_t opc)
{
    for (uint32_t i = 0; i < lt_spv_opn; i++)
        if (lt_spv_ops[i].num == opc) return 1;
    return 0;
}

static int gknown(uint32_t in)
{
    for (uint32_t i = 0; i < lt_spv_gln; i++)
        if (lt_spv_glsl[i].num == in) return 1;
    return 0;
}

static int walk(const lt_kmod_t *s)
{
    uint32_t at = 5u;

    while (at < s->nword) {
        uint32_t wc  = s->word[at] >> 16;
        uint32_t opc = s->word[at] & 0xFFFFu;

        if (wc == 0u || at + wc > s->nword) return 0;
        if (!known(opc)) { printf("  unknown opcode %u at %u\n", opc, at); return 0; }
        if (opc == LT_SO_EXTINST && !gknown(s->word[at + 4u])) {
            printf("  unknown extended instruction %u\n", s->word[at + 4u]);
            return 0;
        }
        at += wc;
    }
    return (at == s->nword) && vchk(s);
}

static uint32_t count(const lt_kmod_t *s, uint32_t opc)
{
    uint32_t at = 5u, n = 0u;

    while (at < s->nword) {
        uint32_t wc = s->word[at] >> 16;

        if (wc == 0u) break;
        if ((s->word[at] & 0xFFFFu) == opc) n++;
        at += wc;
    }
    return n;
}

static void spv01(void)
{
    vadd();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(S.nword > 5u);
    CHEQX(S.word[0], 0x07230203u);
    CHEQX(S.word[1], 0x00010500u);
    CHEQ(S.word[3], S.nid + 1u);
    CHEQ(S.word[4], 0u);
    PASS();
}
TH_REG("spv", 1, "the module opens with the magic and a sane bound", spv01)

static void spv02(void)
{
    vadd();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQX(S.cap, LT_SC_INT64);

    lt_bini(&B);
    B.wave = 32u;
    (void)un(&B, LT_IR_FSQRT, LT_IT_F64, kon(&B, 0x4010000000000000LL, LT_IT_F64), 0);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQX(S.cap, LT_SC_F64);

    lt_bini(&B);
    B.wave = 32u;
    int32_t pa = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    (void)bin(&B, LT_IR_LOAD, LT_IT_U8, pa, kon(&B, 0, LT_IT_U64));
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQX(S.cap, LT_SC_INT64 | LT_SC_INT8 | LT_SC_SB8);

    lt_bini(&B);
    B.wave = 32u;
    (void)bin(&B, LT_IR_FADD, LT_IT_F16, kon(&B, 0x3C00, LT_IT_F16),
              kon(&B, 0x4000, LT_IT_F16));
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQX(S.cap, LT_SC_F16);

    lt_bini(&B);
    B.wave = 32u;
    (void)un(&B, LT_IR_CVT, LT_IT_I32, kon(&B, 0x4200, LT_IT_F16),
             LT_CPACK(LT_RM_RNE, LT_IT_F16));
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQX(S.cap, LT_SC_F16 | LT_SC_INT16);
    PASS();
}
TH_REG("spv", 2, "capabilities follow the types the block touched", spv02)

static void spv03(void)
{
    vadd();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    cbr();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    xlane();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    maths();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    PASS();
}
TH_REG("spv", 3, "every opcode in the stream is one the grammar knows", spv03)

static uint32_t nest(void)
{
    return ((lt_copt() & LT_OF_SPVFLOW) != 0u) ? 1u : 0u;
}

static void spv04(void)
{
    vadd();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(S.nerr, 0u);
    CHEQ(count(&S, LT_SO_CONVERTUTOPTR), 3u);
    CHEQ(count(&S, LT_SO_IADD), 4u);
    CHEQ(count(&S, LT_SO_CONTROLBARRIER), 0u);
    CHEQ(count(&S, LT_SO_SWITCH), 1u - nest());
    CHEQ(S.narg, 3u);
    PASS();
}
TH_REG("spv", 4, "a vector add becomes a module", spv04)

static void spv05(void)
{
    cbr();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(S.nerr, 0u);
    CHEQ(S.nseg, 3u);
    CHEQ(count(&S, LT_SO_SLESSTHAN), 1u);
    CHEQ(count(&S, LT_SO_SELECT), 1u - nest());
    CHEQ(count(&S, LT_SO_LOOPMERGE), 1u - nest());
    CHEQ(count(&S, LT_SO_SELECTIONMERGE), 1u);
    PASS();
}
TH_REG("spv", 5, "a compare and branch becomes three states", spv05)

static void spv06(void)
{
    xlane();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(S.nerr, 0u);
    CHEQ(S.nbar, 1u);
    CHEQ(count(&S, LT_SO_CONTROLBARRIER), 2u);
    CHEQ(count(&S, LT_SO_ATOMICISUB), 1u);
    CHEQ(count(&S, LT_SO_ACCESSCHAIN), 6u);
    PASS();
}
TH_REG("spv", 6, "shared memory and a barrier become a round loop", spv06)

static void spv07(void)
{
    wavek();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    CHEQ(S.nerr, 0u);
    CHEQX(S.cap, LT_SC_INT64 | LT_SC_SUBGRP | LT_SC_VOTE | LT_SC_BALLOT
                 | LT_SC_SHUF);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMBALLOT), 2u);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMANY), 1u);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMALL), 1u);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMSHUFFLE), 2u);
    CHEQ(count(&S, LT_SO_TYPEVECTOR), 2u);
    PASS();
}
TH_REG("spv", 7, "the five cross-lane operations reach subgroup instructions", spv07)

static void spv08(void)
{
    int32_t st[3];

    lt_bini(&B);
    B.wave = 32u;
    int32_t z = kon(&B, 0, LT_IT_U64);
    st[0] = z; st[1] = z; st[2] = kon(&B, 1, LT_IT_U16);
    CHEQI(lt_bemit(&B, LT_IR_SSTORE, LT_IT_U16, st, 3u, 0, 0u), LT_OK);
    B.smem = 16u;
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    CHEQ(count(&S, LT_SO_ATOMICAND), 1u);
    CHEQ(count(&S, LT_SO_ATOMICOR), 1u);

    lt_bini(&B);
    B.wave = 32u;
    (void)un(&B, LT_IR_FNEG, LT_IT_BF16, kon(&B, 0x3F80, LT_IT_BF16), 0);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    CHEQ(count(&S, LT_SO_FNEGATE), 1u);
    CHEQ(count(&S, LT_SO_BITCAST), 2u);
    PASS();
}
TH_REG("spv", 8, "a narrow shared store packs into its word and bf16 widens", spv08)

static void spv09(void)
{
    atoms();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    CHEQX(S.cap, LT_SC_INT64 | LT_SC_ATOM64);
    CHEQ(count(&S, LT_SO_ATOMICIADD), 1u);
    CHEQ(count(&S, LT_SO_ATOMICCOMPAREEXCHANGE), 1u);
    CHEQ(count(&S, LT_SO_ATOMICUMAX), 1u);
    CHEQ(count(&S, LT_SO_MEMORYBARRIER), 1u);
    CHEQ(S.nseg, 2u);
    PASS();
}
TH_REG("spv", 9, "atomics reach Device scope and exit ends the invocation", spv09)

static void spv10(void)
{
    launch();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    CHEQX(S.cap, LT_SC_INT64 | LT_SC_SUBGRP);
    CHEQ(count(&S, LT_SO_COMPOSITEEXTRACT), 1u);
    CHEQ(count(&S, LT_SO_CONVERTUTOF), 1u);
    CHEQ(count(&S, LT_SO_CONVERTFTOS), 1u);
    CHEQ(count(&S, LT_SO_FUNORDGREATERTHANEQUAL), 1u);
    PASS();
}
TH_REG("spv", 10, "every launch register and both conversion directions", spv10)

static const char VADD[] =
    ".version 8.0\n"
    ".target sm_89\n"
    ".address_size 64\n"
    ".entry vadd (\n"
    "\t.param .u64 pa,\n"
    "\t.param .u64 pb,\n"
    "\t.param .u64 po\n"
    ")\n"
    "{\n"
    "\t.reg .u64 %rd<9>;\n"
    "\t.reg .f32 %f<4>;\n"
    "\tld.param.u64 %rd1, [pa];\n"
    "\tld.param.u64 %rd2, [pb];\n"
    "\tld.param.u64 %rd3, [po];\n"
    "\tmov.u64 %rd4, %tid.x;\n"
    "\tmul.lo.u64 %rd5, %rd4, 4;\n"
    "\tadd.u64 %rd6, %rd1, %rd5;\n"
    "\tld.global.f32 %f1, [%rd6];\n"
    "\tadd.u64 %rd7, %rd2, %rd5;\n"
    "\tld.global.f32 %f2, [%rd7];\n"
    "\tadd.f32 %f3, %f1, %f2;\n"
    "\tadd.u64 %rd8, %rd3, %rd5;\n"
    "\tst.global.f32 [%rd8], %f3;\n"
    "\texit;\n"
    "}\n";

static void spv11(void)
{
    static lt_pmod_t M;
    static lt_vmap_t VM;
    lt_plex_t lx;
    lt_pel_t  e;

    CHEQI(lt_pmod(&M, VADD, (uint32_t)(sizeof VADD - 1u)), LT_OK);
    CHEQI(lt_pseek(&M, 0u, &lx), LT_OK);
    lt_bini(&B);
    B.wave = 32u;
    lt_vini(&VM);
    for (;;) {
        CHEQI(lt_pel(&lx, &e), LT_OK);
        if (e.kind == LT_PE_END) break;
        CHEQI(lt_pemit(&B, &VM, &M.fns[0], &e), LT_OK);
    }
    CHEQI(lt_bfix(&B), LT_OK);

    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    CHEQ(count(&S, LT_SO_FADD), 1u);
    CHEQ(count(&S, LT_SO_CONVERTUTOPTR), 3u);
    PASS();
}
TH_REG("spv", 11, "a PTX kernel goes in and a module comes out", spv11)

static void spv12(void)
{
    local();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    CHEQ(count(&S, LT_SO_CONVERTUTOPTR), 1u);
    CHEQ(count(&S, LT_SO_ACCESSCHAIN), 3u);
    PASS();
}
TH_REG("spv", 12, "local memory stays in a Function array", spv12)

static void spv13(void)
{
    static char val[1024];

    if (!findval(val, sizeof val)) SKIP("no spirv-val on this machine");
    vadd();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(validate(val, "spv13a"));
    cbr();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(validate(val, "spv13b"));
    xlane();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(validate(val, "spv13c"));
    PASS();
}
TH_REG("spv", 13, "the three named blocks pass spirv-val", spv13)

static void spv14(void)
{
    static char val[1024];

    if (!findval(val, sizeof val)) SKIP("no spirv-val on this machine");
    atoms();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(validate(val, "spv14a"));
    maths();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(validate(val, "spv14b"));
    local();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(validate(val, "spv14c"));
    launch();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(validate(val, "spv14d"));
    wavek();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(validate(val, "spv14e"));
    PASS();
}
TH_REG("spv", 14, "atomics, maths, local memory, launch and wave validate", spv14)

static void spv15(void)
{
    int32_t a[3];

    lt_bini(&B);
    B.wave = 32u;
    a[1] = kon(&B, 0x3F800000, LT_IT_F32);
    a[2] = kon(&B, 0x40400000, LT_IT_F32);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_FDIV, LT_IT_F32, a, 3u, LT_RM_RTP, 0u), LT_OK);

    lt_wclr();
    lt_kini(&S);
    CHNE(lt_kemit(&S, &B, LSZ), LT_OK);
    CHNE(lt_wn(), 0u);
    CHNE(lt_wat(0), NULL);
    CHEQI(lt_wat(0)->code, LT_W_NORND);
    PASS();
}
TH_REG("spv", 15, "no rounding but nearest survives into a Vulkan module", spv15)

static void spv16(void)
{
    int32_t a[3];

    lt_bini(&B);
    B.wave = 32u;
    a[1] = kon(&B, 0x3F800000, LT_IT_F32);
    a[2] = kon(&B, 0x40400000, LT_IT_F32);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_FDIV, LT_IT_F32, a, 3u, LT_RM_RTZ, 0u), LT_OK);

    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK(walk(&S));
    CHEQX(S.cap, LT_SC_RTZ);
    CHEQ(count(&S, LT_SO_EXECUTIONMODE), 2u);
    PASS();
}
TH_REG("spv", 16, "round toward zero reaches an execution mode", spv16)

static void spv17(void)
{
    int32_t a[3];

    lt_bini(&B);
    B.wave = 32u;
    a[1] = kon(&B, 0x3F800000, LT_IT_F32);
    a[2] = kon(&B, 0x40400000, LT_IT_F32);
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_FDIV, LT_IT_F32, a, 3u, LT_RM_RTZ, 0u), LT_OK);
    a[1] = a[0];
    a[2] = a[0];
    a[0] = lt_bval(&B);
    CHEQI(lt_bemit(&B, LT_IR_FMUL, LT_IT_F32, a, 3u, LT_RM_RNE, 0u), LT_OK);

    lt_wclr();
    lt_kini(&S);
    CHNE(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQI(lt_wat(0)->code, LT_W_NORND);
    PASS();
}
TH_REG("spv", 17, "one width cannot hold two rounding modes at once", spv17)

static void spv18(void)
{
    int32_t v;

    lt_bini(&B);
    B.wave = 32u;
    v = kon(&B, 7, LT_IT_U32);
    (void)un(&B, LT_IR_REDADD, LT_IT_U32, v, 0);
    (void)un(&B, LT_IR_REDMIN, LT_IT_I32, v, 0);
    (void)un(&B, LT_IR_REDMAX, LT_IT_U32, v, 0);
    (void)un(&B, LT_IR_REDXOR, LT_IT_B32, v, 0);

    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHECK((S.cap & LT_SC_ARITH) != 0u);
    CHECK((S.cap & LT_SC_SUBGRP) != 0u);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMIADD), 1u);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMSMIN), 1u);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMUMAX), 1u);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMBITWISEXOR), 1u);
    PASS();
}
TH_REG("spv", 18, "each reduction picks its own opcode and asks for arithmetic", spv18)

static void spv19(void)
{
    int32_t v;

    lt_bini(&B);
    B.wave = 32u;
    v = kon(&B, 0x3F800000, LT_IT_F32);
    (void)un(&B, LT_IR_REDADD, LT_IT_F32, v, 0);

    lt_wclr();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(S.nerr, 0u);
    CHECK(walk(&S));
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMIADD), 1u);
    CHEQ(count(&S, LT_SO_BITCAST), 2u);
    PASS();
}
TH_REG("spv", 19, "a float reduction folds the bits through an integer group op", spv19)

static void votek(int narrow)
{
    int32_t c;

    lt_bini(&B);
    B.wave = 32u;
    c = bin(&B, LT_IR_CMP, LT_IT_U32, kon(&B, 0, LT_IT_U32),
            kon(&B, 1, LT_IT_U32));
    B.ins[B.nins - 1u].imm = (int64_t)LT_CM_LT;
    if (narrow) {
        (void)lt_bemit(&B, LT_IR_PUSHEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
        (void)lt_bemit(&B, LT_IR_ANDEXEC, LT_IT_PRED, &c, 1u, 0, 0u);
    }
    (void)un(&B, LT_IR_READEXEC, LT_IT_U32, LT_V_NONE, 0);
    (void)un(&B, LT_IR_BALLOT, LT_IT_U32, c, 0);
    (void)un(&B, LT_IR_VANY, LT_IT_PRED, c, 0);
    (void)un(&B, LT_IR_VALL, LT_IT_PRED, c, 0);
    if (narrow)
        (void)lt_bemit(&B, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void spv20(void)
{
    uint32_t wide;

    votek(0);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMBALLOT), 2u);
    wide = count(&S, LT_SO_SELECTIONMERGE);

    votek(1);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(S.nerr, 0u);
    CHECK(walk(&S));
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMBALLOT), 2u);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMANY), 1u);
    CHEQ(count(&S, LT_SO_GROUPNONUNIFORMALL), 1u);
    CHEQ(count(&S, LT_SO_SELECTIONMERGE), wide + 4u);
    PASS();
}
TH_REG("spv", 20, "a vote under a narrowed mask folds only the lanes that are on", spv20)

static void execk(int arm)
{
    int32_t c;

    lt_bini(&B);
    B.wave = 32u;
    c = kon(&B, 1, LT_IT_PRED);
    (void)lt_bemit(&B, LT_IR_PUSHEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_ANDEXEC, LT_IT_PRED, &c, 1u, 0, 0u);
    if (arm) (void)lt_bemit(&B, LT_IR_ELSEEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_POPEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void spv21(void)
{
    uint32_t eq, sel;

    execk(0);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    eq  = count(&S, LT_SO_IEQUAL);
    sel = count(&S, LT_SO_SELECT);

    execk(1);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(S.nerr, 0u);
    CHECK(walk(&S));
    CHEQ(count(&S, LT_SO_IEQUAL), eq + 1u);
    CHEQ(count(&S, LT_SO_SELECT), sel + 1u);

    lt_bini(&B);
    B.wave = 32u;
    (void)lt_bemit(&B, LT_IR_ELSEEXEC, LT_IT_NONE, NULL, 0u, 0, 0u);
    lt_wclr();
    lt_kini(&S);
    CHNE(lt_kemit(&S, &B, LSZ), LT_OK);
    CHNE(lt_wat(0), NULL);
    CHEQI(lt_wat(0)->code, LT_W_BADEXEC);
    PASS();
}
TH_REG("spv", 21, "the else arm reads the saved mask back off the stack", spv21)

static void ghostk(void)
{
    int32_t a[3];

    lt_bini(&B);
    B.wave = 32u;
    a[0] = lt_bval(&B);
    a[1] = kon(&B, 0, LT_IT_U32);
    (void)lt_bemit(&B, LT_IR_ARG, LT_IT_U64, a, 2u, 0, 0x10u);
    GHOST = lt_bval(&B);
    a[0] = lt_bval(&B);
    a[1] = GHOST;
    a[2] = kon(&B, 1, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_IADD, LT_IT_I32, a, 3u, 0, 0x20u);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0x30u);
}

static void spv22(void)
{
    const lt_wrec_t *w;

    ghostk();
    lt_wclr();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_EHOLE);
    CHEQ(lt_wn(), 1u);
    CHNE(w = lt_wat(0), NULL);
    CHEQI(w->code, LT_W_NOSLOT);
    CHNE(w->what, NULL);
    CHSTR(w->what, "iadd");
    CHEQ(w->at, 0x20u);
    CHEQ(w->a, (uint32_t)GHOST);
    CHEQ(w->b, B.nval);
    printf("  %s %s, %s, got %u wanted %u\n", lt_wname(w->code),
           lt_wtext(w->code), w->what, w->a, w->b);
    PASS();
}
TH_REG("spv", 22, "a value nothing defines refuses by name and by number", spv22)

static uint32_t kof(const lt_kmod_t *s, uint32_t id)
{
    uint32_t at = 5u;

    while (at < s->nword) {
        uint32_t wc = s->word[at] >> 16;

        if (wc == 0u) break;
        if ((s->word[at] & 0xFFFFu) == LT_SO_CONSTANT && wc == 4u
            && s->word[at + 2u] == id) return s->word[at + 3u];
        at += wc;
    }
    return 0xFFFFFFFFu;
}

static uint32_t mbscp(const lt_kmod_t *s)
{
    uint32_t at = 5u;

    while (at < s->nword) {
        uint32_t wc = s->word[at] >> 16;

        if (wc == 0u) break;
        if ((s->word[at] & 0xFFFFu) == LT_SO_MEMORYBARRIER)
            return kof(s, s->word[at + 1u]);
        at += wc;
    }
    return 0xFFFFFFFFu;
}

static void fenk(uint32_t ord, uint32_t scp)
{
    int32_t a[3];

    lt_bini(&B);
    a[0] = lt_bval(&B);
    a[1] = kon(&B, 0, LT_IT_U32);
    (void)lt_bemit(&B, LT_IR_ARG, LT_IT_U64, a, 2u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_FENCE, LT_IT_NONE, NULL, 0u,
                   LT_MPACK(ord, scp), 0u);
    a[2] = kon(&B, 7, LT_IT_U32);
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U32, a, 3u, 0, 0u);
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void spv23(void)
{
    fenk(LT_MO_ACQREL, LT_MS_GROUP);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(mbscp(&S), (uint32_t)LT_SV_SCOPE_WORKGROUP);

    fenk(LT_MO_ACQREL, LT_MS_AGENT);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(mbscp(&S), (uint32_t)LT_SV_SCOPE_DEVICE);

    fenk(LT_MO_ACQREL, LT_MS_SYSTEM);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(mbscp(&S), (uint32_t)LT_SV_SCOPE_CROSSDEVICE);
    PASS();
}
TH_REG("spv", 23, "a fence narrower than the device is emitted narrow", spv23)

static void kacc(uint32_t ord, uint32_t scp)
{
    int32_t a[3];

    lt_bini(&B);
    a[0] = lt_bval(&B);
    a[1] = kon(&B, 0, LT_IT_U32);
    (void)lt_bemit(&B, LT_IR_ARG, LT_IT_U64, a, 2u, 0, 0u);
    a[1] = a[0];
    a[0] = kon(&B, 0, LT_IT_U64);
    a[2] = kon(&B, 7, LT_IT_U32);
    {
        int32_t st[3] = { a[1], a[0], a[2] };
        (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u,
                       LT_MPACK(ord, scp), 0u);
    }
    (void)lt_bemit(&B, LT_IR_EXIT, LT_IT_NONE, NULL, 0u, 0, 0u);
}

static void spv24(void)
{
    kacc(LT_MO_RELAXED, LT_MS_AGENT);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(count(&S, LT_SO_MEMORYBARRIER), 0u);

    kacc(LT_MO_RELEASE, LT_MS_AGENT);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(count(&S, LT_SO_MEMORYBARRIER), 1u);
    CHEQ(mbscp(&S), (uint32_t)LT_SV_SCOPE_DEVICE);

    kacc(LT_MO_SC, LT_MS_SYSTEM);
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(count(&S, LT_SO_MEMORYBARRIER), 2u);
    PASS();
}
TH_REG("spv", 24, "a store that carries an ordering gets the barrier the ordering needs", spv24)

static void wob(int32_t p, int32_t o, int64_t v)
{
    int32_t st[3];

    st[0] = p;
    st[1] = o;
    st[2] = kon(&B, v, LT_IT_I32);
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_I32, st, 3u, 0, 0u);
}

static void jmp(const char *nm)
{
    int32_t l = lt_bget(&B, nm, (uint32_t)strlen(nm));

    (void)lt_bemit(&B, LT_IR_BR, LT_IT_NONE, &l, 1u, 0, 0u);
}

static int32_t wgate(void)
{
    int32_t i = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    int32_t c = bin(&B, LT_IR_CMP, LT_IT_U64, i, kon(&B, 3, LT_IT_U64));

    B.ins[B.nins - 1u].imm = (int64_t)LT_CM_LT;
    return c;
}

static void twoin(void)
{
    int32_t br[2], p, c;

    lt_bini(&B);
    B.wave = 32u;
    p = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    c = wgate();
    br[0] = c;
    br[1] = lt_bget(&B, "$b", 2u);
    (void)lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    wob(p, kon(&B, 0, LT_IT_U64), 1);
    jmp("$a");
    (void)lt_bmark(&B, "$a", 2u);
    wob(p, kon(&B, 4, LT_IT_U64), 2);
    jmp("$b");
    (void)lt_bmark(&B, "$b", 2u);
    wob(p, kon(&B, 8, LT_IT_U64), 3);
    jmp("$a");
}

static void cross(void)
{
    int32_t br[2], p, c;

    lt_bini(&B);
    B.wave = 32u;
    p = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    c = wgate();
    (void)lt_bmark(&B, "$a", 2u);
    wob(p, kon(&B, 0, LT_IT_U64), 1);
    (void)lt_bmark(&B, "$b", 2u);
    wob(p, kon(&B, 4, LT_IT_U64), 2);
    br[0] = c;
    br[1] = lt_bget(&B, "$a", 2u);
    (void)lt_bemit(&B, LT_IR_BRC, LT_IT_PRED, br, 2u, 0, 0u);
    wob(p, kon(&B, 8, LT_IT_U64), 3);
    jmp("$b");
}

static void spvopt(const char *v)
{
    static char b[32];

    (void)snprintf(b, sizeof b, "LT_OPT=%s", v);
    (void)putenv(b);
}

static uint32_t wflow(void)
{
    lt_res_t rc;

    spvopt("+spvflow");
    (void)lt_cfini();
    lt_kini(&S);
    rc = lt_kemit(&S, &B, LSZ);
    spvopt("");
    (void)lt_cfini();
    return (rc == LT_OK) ? 1u : 0u;
}

static void spv25(void)
{
    twoin();
    CHEQ(wflow(), 1u);
    CHEQ(S.sflow, 0u);
    CHEQI((int)S.sfwhy, (int)LT_SF_EDGE);
    CHEQ(count(&S, LT_SO_SWITCH), 1u);

    cross();
    CHEQ(wflow(), 1u);
    CHEQ(S.sflow, 0u);
    CHEQI((int)S.sfwhy, (int)LT_SF_CROSS);
    CHEQ(count(&S, LT_SO_SWITCH), 1u);
    PASS();
}
TH_REG("spv", 25, "an irreducible graph and a crossing pair keep the state machine", spv25)

static void spv26(void)
{
    cbr();
    CHEQ(wflow(), 1u);
    CHEQ(S.sflow, 1u);
    CHEQ(count(&S, LT_SO_SWITCH), 0u);
    CHEQ(count(&S, LT_SO_SELECTIONMERGE), 1u);

    xlane();
    CHEQ(wflow(), 1u);
    CHEQ(S.sflow, 0u);
    CHEQI((int)S.sfwhy, (int)LT_SF_BAR);
    PASS();
}
TH_REG("spv", 26, "a diamond nests and a barrier does not", spv26)

static void bput(uint32_t op, lt_itype_t t, int32_t d, int32_t p, int32_t q,
                 int64_t im)
{
    int32_t a[3];

    a[0] = d; a[1] = p; a[2] = q;
    (void)lt_bemit(&B, op, t, a, 3u, im, 0u);
}

static void sput(uint32_t op, int32_t v)
{
    (void)lt_bemit(&B, op, LT_IT_NONE, &v, (v == LT_V_NONE) ? 0u : 1u, 0, 0u);
}

static void offk(void)
{
    int32_t st[3], ac, n, p, c, il, one, lp, ou, en;

    lt_bini(&B);
    B.wave = 32u;
    st[0] = un(&B, LT_IR_ARG, LT_IT_U64, kon(&B, 0, LT_IT_U32), 0);
    il  = un(&B, LT_IR_SREG, LT_IT_U64, LT_V_NONE, LT_SR_LID_X);
    st[1] = bin(&B, LT_IR_IMUL, LT_IT_U64, il, kon(&B, 4, LT_IT_U64));
    il  = un(&B, LT_IR_SREG, LT_IT_U32, LT_V_NONE, LT_SR_LID_X);
    ac  = kon(&B, 100, LT_IT_U32);
    n   = kon(&B, 0, LT_IT_U32);
    one = kon(&B, 1, LT_IT_U32);
    p   = lt_bval(&B);
    c   = lt_bval(&B);
    lp  = lt_bget(&B, "$lp", 3u);
    ou  = lt_bget(&B, "$ou", 3u);
    en  = lt_bget(&B, "$en", 3u);
    bput(LT_IR_BAND, LT_IT_U32, p, il, kon(&B, 3, LT_IT_U32), 0);
    bput(LT_IR_CMP, LT_IT_U32, c, p, n, (int64_t)LT_CM_NE);
    sput(LT_IR_PUSHEXEC, LT_V_NONE);
    sput(LT_IR_ANDEXEC, c);
    sput(LT_IR_BRX, en);
    sput(LT_IR_PUSHEXEC, LT_V_NONE);
    (void)lt_bmark(&B, "$lp", 3u);
    bput(LT_IR_CMP, LT_IT_U32, c, n, il, (int64_t)LT_CM_LT);
    sput(LT_IR_ANDEXEC, c);
    sput(LT_IR_BRX, ou);
    bput(LT_IR_IADD, LT_IT_U32, ac, ac, n, 0);
    bput(LT_IR_IADD, LT_IT_U32, n, n, one, 0);
    sput(LT_IR_BR, lp);
    (void)lt_bmark(&B, "$ou", 3u);
    sput(LT_IR_POPEXEC, LT_V_NONE);
    bput(LT_IR_IADD, LT_IT_U32, ac, ac, kon(&B, 1000, LT_IT_U32), 0);
    (void)lt_bmark(&B, "$en", 3u);
    sput(LT_IR_POPEXEC, LT_V_NONE);
    st[2] = ac;
    (void)lt_bemit(&B, LT_IR_STORE, LT_IT_U32, st, 3u, 0, 0u);
    sput(LT_IR_EXIT, LT_V_NONE);
}

static void spv27(void)
{
    static char val[1024];
    uint32_t    eq;

    cbr();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    eq = count(&S, LT_SO_IEQUAL);

    offk();
    lt_wclr();
    lt_kini(&S);
    CHEQI(lt_kemit(&S, &B, LSZ), LT_OK);
    CHEQ(lt_wn(), 0u);
    CHECK(walk(&S));
    CHEQ(count(&S, LT_SO_IEQUAL), eq + 2u);
    CHEQ(count(&S, LT_SO_SWITCH), 1u);
    if (findval(val, sizeof val)) CHECK(validate(val, "spv27a"));

    cbr();
    CHEQ(wflow(), 1u);
    eq = count(&S, LT_SO_IEQUAL);

    offk();
    CHEQ(wflow(), 1u);
    CHEQ(S.sflow, 1u);
    CHEQ(count(&S, LT_SO_SWITCH), 0u);
    CHEQ(count(&S, LT_SO_IEQUAL), eq + 2u);
    if (findval(val, sizeof val)) CHECK(validate(val, "spv27b"));
    PASS();
}
TH_REG("spv", 27, "a branch on a clear EXEC bit tests the mask, switched or nested", spv27)
