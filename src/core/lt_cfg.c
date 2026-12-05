/*
 * lt_cfg.c — the environment, read once and answered from a struct after.
 *
 * The mask is nought until the environment has been read, which is the
 * same thing as no optimisation being on, so a caller that forgets is
 * slow rather than wrong.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_cfg.h"
#include "lt_why.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* ---- What the environment said ---- */

static char     WANT[LT_MAX_COPT];
static char     WORK[LT_MAX_COPT];
static char     VAL[LT_CV_COUNT][LT_MAX_CVAL];
static uint8_t  HAS[LT_CV_COUNT];
static uint32_t MASK, LVL;
static uint8_t  READY;

/* ---- The knobs ---- */

static lt_res_t grab(void)
{
    assert(lt_cfg_knbn == LT_CV_COUNT);
    assert(LT_MAX_CVAL > 1u);

    for (uint32_t i = 0; i < lt_cfg_knbn && i < LT_CV_COUNT; i++) {
        const char *s = getenv(lt_cfg_knb[i].name);
        size_t      n;

        HAS[i] = 0u;
        VAL[i][0] = '\0';
        if (s == NULL) continue;
        n = strlen(s);
        if (n >= (size_t)LT_MAX_CVAL)
            return LT_WHY(LT_W_VARLONG, LT_EFULL, lt_cfg_knb[i].name, i,
                          (uint32_t)n, LT_MAX_CVAL);
        memcpy(VAL[i], s, n + 1u);
        HAS[i] = 1u;
    }
    return LT_OK;
}

/* ---- One name, added or taken away ---- */

static lt_res_t one(const char *f, uint32_t k)
{
    char        sgn = f[0];
    const char *nm  = (sgn == '+' || sgn == '-') ? f + 1 : f;

    assert(f != NULL);
    assert(k < LT_MAX_COPT);

    if (nm[0] == '\0')
        return LT_WHY(LT_W_OPTSYN, LT_EBAD, "LT_OPT", k, 0u, 0u);
    for (uint32_t i = 0; i < lt_cfg_optn && i < 32u; i++) {
        if (strcmp(nm, lt_cfg_opt[i].name) != 0) continue;
        if (sgn == '-') MASK &= ~lt_cfg_opt[i].bit;
        else            MASK |= lt_cfg_opt[i].bit;
        return LT_OK;
    }
    return LT_WHY(LT_W_OPTNAME, LT_EHOLE, nm, k, 0u, lt_cfg_optn);
}

/* ---- What one switch drags on with it ---- */

static void deps(void)
{
    assert(lt_cfg_optn <= 32u);

    for (uint32_t p = 0u; p <= lt_cfg_optn; p++) {
        uint32_t was = MASK;

        for (uint32_t i = 0u; i < lt_cfg_optn && i < 32u; i++)
            if ((MASK & lt_cfg_opt[i].bit) != 0u)
                MASK |= lt_cfg_opt[i].need;
        if (MASK == was) return;
    }
}

/* ---- A level, then what to add to it and take off it ---- */

static lt_res_t parse(void)
{
    uint32_t at = 0u;

    assert(WORK[0] != '\0');
    assert(lt_cfg_optn <= 32u);

    for (uint32_t k = 0u; k < LT_MAX_COPT && WORK[at] != '\0'; k++) {
        char    *f = WORK + at;
        uint32_t n = 0u;
        lt_res_t rc;

        while (n < LT_MAX_COPT && f[n] != '\0' && f[n] != ',') n++;
        at += n;
        if (WORK[at] == ',') { WORK[at] = '\0'; at++; }
        if (n == 1u && f[0] >= '0' && f[0] <= '3') {
            if (k != 0u)
                return LT_WHY(LT_W_OPTSYN, LT_EBAD, "LT_OPT", k, 0u, 0u);
            LVL  = (uint32_t)(f[0] - '0');
            MASK = lt_cfg_lvl[LVL];
            continue;
        }
        rc = one(f, k);
        if (rc != LT_OK) return rc;
    }
    deps();
    return LT_OK;
}

/* ---- Reading it ---- */

lt_res_t
lt_cfini(void)
{
    const char *s = getenv("LT_OPT");
    size_t      n;
    lt_res_t    rc;

    assert(lt_cfg_optn <= 32u);
    assert(LT_CFG_NLVL == 4u);

    READY   = 1u;
    MASK    = 0u;
    LVL     = 0u;
    WANT[0] = '\0';
    rc = grab();
    if (rc != LT_OK) return rc;
    if (s == NULL || s[0] == '\0') return LT_OK;
    n = strlen(s);
    if (n >= (size_t)LT_MAX_COPT)
        return LT_WHY(LT_W_OPTLONG, LT_EFULL, "LT_OPT", 0u, (uint32_t)n,
                      LT_MAX_COPT);
    memcpy(WANT, s, n + 1u);
    memcpy(WORK, s, n + 1u);
    return parse();
}

/*
 * lt_cfset — parse and apply an LT_OPT specification string in memory.
 *
 * @opt: NUL-terminated LT_OPT specification (or NULL / "" to reset to level 0).
 * Returns LT_OK on success, or an error code from parse() / length check.
 */
lt_res_t
lt_cfset(const char *opt)
{
    size_t n;

    assert(lt_cfg_optn <= 32u);
    assert(LT_CFG_NLVL == 4u);

    READY   = 1u;
    MASK    = 0u;
    LVL     = 0u;
    WANT[0] = '\0';
    if (opt == NULL || opt[0] == '\0') return LT_OK;
    n = strlen(opt);
    if (n >= (size_t)LT_MAX_COPT)
        return LT_WHY(LT_W_OPTLONG, LT_EFULL, "LT_OPT", 0u, (uint32_t)n,
                      LT_MAX_COPT);
    memcpy(WANT, opt, n + 1u);
    memcpy(WORK, opt, n + 1u);
    return parse();
}

/*
 * lt_cfput — set or clear a runtime configuration knob in memory.
 *
 * @v: knob index in [0, LT_CV_COUNT).
 * @s: NUL-terminated knob value, or NULL to clear the knob.
 * Returns LT_OK on success, LT_EBAD if @v is out of range, or LT_EFULL if @s
 * is too long.
 */
lt_res_t
lt_cfput(uint32_t v, const char *s)
{
    size_t n;

    assert(lt_cfg_knbn == LT_CV_COUNT);
    assert(LT_MAX_CVAL > 1u);

    if (v >= LT_CV_COUNT) return LT_EBAD;
    READY     = 1u;
    HAS[v]    = 0u;
    VAL[v][0] = '\0';
    if (s == NULL) return LT_OK;
    n = strlen(s);
    if (n >= (size_t)LT_MAX_CVAL)
        return LT_WHY(LT_W_VARLONG, LT_EFULL, lt_cfg_knb[v].name, v,
                      (uint32_t)n, LT_MAX_CVAL);
    memcpy(VAL[v], s, n + 1u);
    HAS[v] = 1u;
    return LT_OK;
}

static void ready(void)
{
    assert(LT_MAX_COPT > 1u);
    assert(LT_CFG_NLVL == 4u);

    if (READY == 0u) (void)lt_cfini();
}

uint32_t
lt_copt(void)
{
    ready();

    assert((MASK & ~lt_cfg_all) == 0u);
    assert(lt_cfg_optn <= 32u);

    return MASK;
}

uint32_t
lt_clvl(void)
{
    ready();

    assert(LVL < LT_CFG_NLVL);
    assert(lt_cfg_optn <= 32u);

    return LVL;
}

const char *
lt_cval(uint32_t v)
{
    ready();

    assert(v < LT_CV_COUNT);
    assert(lt_cfg_knbn == LT_CV_COUNT);

    if (v >= LT_CV_COUNT || HAS[v] == 0u) return NULL;
    return VAL[v];
}

const char *
lt_cwant(void)
{
    ready();

    assert(lt_cfg_optn <= 32u);
    assert(LT_MAX_COPT > 1u);

    return WANT;
}

/* ---- Saying what there is ---- */

void
lt_chelp(FILE *f)
{
    assert(f != NULL);
    assert(lt_cfg_optn <= 32u);

    (void)fprintf(f, "LT_OPT is a level, and a level is a promise.\n\n");
    for (uint32_t l = 0; l < LT_CFG_NLVL; l++)
        (void)fprintf(f, "  %u  %s\n", l, lt_cfg_lvlt[l]);
    (void)fprintf(f, "\n  LT_OPT=2          level two\n"
                     "  LT_OPT=1,+name    level one and one more\n"
                     "  LT_OPT=2,-name    level two less one\n\n");
    (void)fprintf(f, "  %-9s %-5s %s\n", "optimise", "level", "what it does");
    for (uint32_t i = 0; i < lt_cfg_optn; i++) {
        const lt_cflg_t *o = &lt_cfg_opt[i];

        (void)fprintf(f, "  %-9s %-5u %s\n", o->name, o->lvl, o->text);
        if (o->model[0] != '\0')
            (void)fprintf(f, "  %-15s licensed by %s\n", "", o->model);
        if (o->runs[0] != '\0')
            (void)fprintf(f, "  %-15s checked by %s\n", "", o->runs);
        if (o->bound[0] != '\0')
            (void)fprintf(f, "  %-15s the bound is %s\n", "", o->bound);
    }
    (void)fprintf(f, "\n  %-9s %s\n", "knob", "what it changes");
    for (uint32_t i = 0; i < lt_cfg_knbn; i++)
        (void)fprintf(f, "  %-15s %s\n", lt_cfg_knb[i].name,
                      lt_cfg_knb[i].text);
    (void)fprintf(f, "\n  a path on this machine is not a switch, so "
                     "LATIMER_ROOT, LT_ATTEST, LT_CUDART,\n  LT_GGML and "
                     "SPIRV_VAL are deliberately not here. See make help.\n");
}
