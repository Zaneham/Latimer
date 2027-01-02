/*
 * lt_why.c — why a translation stopped.
 *
 * There are 257 of these. Each one is somewhere the tree could have guessed
 * and didn't, which is more effort than returning -1 and means whoever hits
 * one gets told what stopped rather than a number to go and look up. Which is a pain
 * Because I'm dogshit at writing proper docs.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_why.h"
#include "lt_obs.h"
#include <assert.h>

/* ---- State ---- */

static lt_wrec_t REC[LT_MAX_WHY];
static uint32_t  NREC;
static uint32_t  LOST;
static int       HUSH;

void
lt_wclr(void)
{
    NREC = 0u;
    LOST = 0u;
}

/* A lowering that has a second way to go tries the first one hushed, so a
   kernel that goes through does not also carry a refusal. */
void
lt_whush(int on)
{
    assert(on == 0 || on == 1);
    assert(NREC <= LT_MAX_WHY);

    HUSH = on;
}

void
lt_wput(uint16_t code, lt_res_t res, const char *what, uint32_t at,
        uint32_t a, uint32_t b)
{
    lt_wrec_t *r;

    assert(NREC <= LT_MAX_WHY);

    if (HUSH != 0) return;

    lt_oput(LT_O_REFUSE, at, (uint64_t)code, (uint64_t)(uint16_t)res);

    if (NREC >= LT_MAX_WHY) { LOST++; return; }

    r = &REC[NREC++];
    r->code = code;
    r->res  = (int16_t)res;
    r->at   = at;
    r->a    = a;
    r->b    = b;
    r->what = what;
}

uint32_t
lt_wn(void)
{
    assert(NREC <= LT_MAX_WHY);

    return NREC;
}

uint32_t
lt_wlost(void)
{
    return LOST;
}

const lt_wrec_t *
lt_wat(uint32_t k)
{
    assert(NREC <= LT_MAX_WHY);

    return k < NREC ? &REC[k] : NULL;
}

/* ---- Messages ---- */

static const lt_wmsg_t *find(uint16_t code)
{
    assert(lt_why_msgn > 0u);

    for (uint32_t k = 0; k < lt_why_msgn; k++)
        if (lt_why_msg[k].code == code) return &lt_why_msg[k];
    return NULL;
}

const char *
lt_wname(uint16_t code)
{
    const lt_wmsg_t *m = find(code);

    return m != NULL ? m->name : "?";
}

const char *
lt_wtext(uint16_t code)
{
    const lt_wmsg_t *m = find(code);

    return m != NULL ? m->text : "no such code";
}

/* ---- Dump ---- */

void
lt_wdump(FILE *f)
{
    assert(f != NULL);
    assert(NREC <= LT_MAX_WHY);

    if (NREC == 0u) { fprintf(f, "why: nothing refused\n"); return; }

    for (uint32_t k = 0; k < NREC; k++) {
        const lt_wrec_t *r = &REC[k];

        fprintf(f, "why: W%03u %-9s %s", r->code, lt_wname(r->code),
                lt_wtext(r->code));
        if (r->what != NULL) fprintf(f, ", %s", r->what);
        if (r->b != 0u)      fprintf(f, ", got %u wanted %u", r->a, r->b);
        else if (r->a != 0u) fprintf(f, ", got %u", r->a);
        fprintf(f, " [at %#x, rc %d]\n", r->at, r->res);
    }
    if (LOST != 0u) fprintf(f, "why: %u more not kept\n", LOST);
}
