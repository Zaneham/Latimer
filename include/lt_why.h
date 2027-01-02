/*
 * lt_why.h — why a translation stopped. Kinda good to know if you know what I mean.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_WHY_H
#define LT_WHY_H

#include "lt.h"
#include "why_ids.h"
#include <stdio.h>

/* ---- Ceilings ---- */

#define LT_MAX_WHY  16u

/* ---- Generated messages ---- */

typedef struct {
    uint16_t    code;
    const char *name;
    const char *text;
} lt_wmsg_t;

extern const lt_wmsg_t   lt_why_msg[];
extern const uint32_t    lt_why_msgn;
extern const char *const lt_why_src;

/* ---- Record ---- */

typedef struct {
    uint16_t    code;
    int16_t     res;
    uint32_t    at;
    uint32_t    a;
    uint32_t    b;
    const char *what;
} lt_wrec_t;

/* ---- src/why ---- */

void             lt_wclr(void);
void             lt_wput(uint16_t code, lt_res_t res, const char *what,
                         uint32_t at, uint32_t a, uint32_t b);
void             lt_whush(int on);
uint32_t         lt_wn(void);
uint32_t         lt_wlost(void);
const lt_wrec_t *lt_wat(uint32_t k);
const char      *lt_wname(uint16_t code);
const char      *lt_wtext(uint16_t code);
void             lt_wdump(FILE *f);

#define LT_WHY(c, r, w, at, a, b) (lt_wput((c), (r), (w), (at), (a), (b)), (r))
#define LT_W0(c, r)               LT_WHY((c), (r), NULL, 0u, 0u, 0u)
#define LT_W1(c, r, w)            LT_WHY((c), (r), (w), 0u, 0u, 0u)
#define LT_WA(c, r, w, at)        LT_WHY((c), (r), (w), (at), 0u, 0u)

#endif /* LT_WHY_H */
