/*
 * lt_cfg.h — the environment, read once and then never again.
 *
 * A level says which optimisations are on and what each of them owes. At
 * level two that is a memory model or the differential runners, never both.
 * The knobs beside them change what runs and promise nothing at all.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_CFG_H
#define LT_CFG_H

#include "lt.h"
#include "cfg_ids.h"
#include <stdio.h>

/* ---- Ceilings ---- */

#define LT_CFG_NLVL  4u
#define LT_MAX_COPT  256u
#define LT_MAX_CVAL  1024u

/* ---- What a level promises ---- */

typedef struct {
    uint16_t    id;
    const char *name;
    uint32_t    lvl;
    uint32_t    bit;
    uint32_t    need;
    uint8_t     optin;
    const char *model;
    const char *bound;
    const char *runs;
    const char *text;
} lt_cflg_t;

typedef struct {
    uint16_t    id;
    const char *name;
    const char *text;
} lt_cknb_t;

extern const lt_cflg_t   lt_cfg_opt[];
extern const uint32_t    lt_cfg_optn;
extern const uint32_t    lt_cfg_all;
extern const uint32_t    lt_cfg_lvl[LT_CFG_NLVL];
extern const char *const lt_cfg_lvlt[LT_CFG_NLVL];
extern const lt_cknb_t   lt_cfg_knb[];
extern const uint32_t    lt_cfg_knbn;
extern const char *const lt_cfg_src;

/* ---- src/core ---- */

lt_res_t    lt_cfini(void);
/*
 * lt_cfset — parse and apply an LT_OPT specification string in memory.
 *
 * @opt: NUL-terminated LT_OPT specification (or NULL / "" to reset to level 0).
 * Returns LT_OK on success, LT_EFULL if @opt exceeds LT_MAX_COPT, LT_EBAD on
 * syntax error, or LT_EHOLE if an unknown optimisation switch is named.
 */
lt_res_t    lt_cfset(const char *opt);
/*
 * lt_cfput — set or clear a runtime configuration knob in memory.
 *
 * @v: knob index in [0, LT_CV_COUNT).
 * @s: NUL-terminated knob value, or NULL to clear the knob.
 * Returns LT_OK on success, LT_EBAD if @v >= LT_CV_COUNT, or LT_EFULL if @s
 * exceeds LT_MAX_CVAL - 1 bytes.
 */
lt_res_t    lt_cfput(uint32_t v, const char *s);
uint32_t    lt_copt(void);
uint32_t    lt_clvl(void);
const char *lt_cval(uint32_t v);
const char *lt_cwant(void);
void        lt_chelp(FILE *f);

#endif /* LT_CFG_H */
