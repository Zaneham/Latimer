/*
 * lt_xlat.h — translate a kernel whole, at load.
 *
 * The one place that knows every guest. A code object comes in and a
 * block of Lingua comes out, from the store if it is already there and
 * from the front end otherwise. Refusal happens here and not later.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_XLAT_H
#define LT_XLAT_H

#include "lt.h"
#include "lt_blk.h"
#include "lt_xsto.h"
#include "lt_ptx.h"
#include "lt_gcn.h"
#include "lt_ttx.h"

/* ---- What to translate ---- */

typedef struct {
    lt_isa_t         isa;
    uint32_t         tgt;
    uint32_t         host;
    uint32_t         opt;
    const lt_img_t  *img;
    const lt_pmod_t *mod;
    uint32_t         fn;
    const char      *name;
    const uint8_t   *code;
    uint32_t         n;
    const lt_gkd_t  *gkd;
    const lt_tcfg_t *tcfg;
} lt_xreq_t;

/* ---- src/xlat ---- */

lt_res_t lt_xkeyq(lt_xkey_t *k, const lt_xreq_t *q);
lt_res_t lt_xlate(lt_blk_t *b, const lt_xreq_t *q);
lt_res_t lt_xfrsh(lt_blk_t *b, const lt_xreq_t *q);
lt_res_t lt_xsay(const lt_xreq_t *q, uint16_t why);
lt_res_t lt_xdisp(lt_blk_t *b, const lt_xreq_t *q);

#endif /* LT_XLAT_H */
