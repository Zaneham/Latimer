/*
 * lt_scub.c — the cubin container.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_sass.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- Section names ---- */

#define ST_FUNC  2u
#define ST_ENTRY 0x10u

static const char TEXT[] = ".text.";
static const char NVI[]  = ".nv.info";

#define NV_FMT4  4u
#define NV_FRAME 0x11u
#define NV_STACK 0x12u

static const lt_sect_t *pref(const lt_img_t *img, const char *pfx,
                             const char *name)
{
    size_t p;

    assert(img != NULL);
    assert(pfx != NULL && name != NULL);

    p = strlen(pfx);
    for (uint32_t i = 0; i < img->nsect && i < LT_MAX_SECT; i++) {
        const char *nm = lt_snam(img, &img->sects[i]);

        if (strncmp(nm, pfx, p) == 0 && strcmp(nm + p, name) == 0)
            return &img->sects[i];
    }
    return NULL;
}

static int isfn(const lt_img_t *img, const lt_sym_t *s)
{
    assert(img != NULL && s != NULL);

    if ((s->info & 0x0Fu) != ST_FUNC) return 0;
    if (s->sect == 0u || s->sect >= img->nsect) return 0;
    if (lt_ynam(img, s)[0] == '\0') return 0;
    return strncmp(lt_snam(img, &img->sects[s->sect]), TEXT,
                   sizeof TEXT - 1u) == 0;
}

static int iskrn(const lt_img_t *img, const lt_sym_t *s)
{
    assert(img != NULL && s != NULL);

    return isfn(img, s) && (s->other & ST_ENTRY) != 0u;
}

/* ---- .nv.info ---- */

static uint32_t rd32(const uint8_t *p)
{
    assert(p != NULL);

    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int frame(const lt_img_t *img, uint32_t sym, uint32_t *out)
{
    const lt_sect_t *s = lt_sect(img, NVI);
    const uint8_t   *b;
    uint64_t         n, p = 0;
    int              got = 0;

    assert(img != NULL && out != NULL);
    assert(img->data != NULL || img->size == 0u);

    if (s == NULL || s->size < 4u) return 0;
    if (s->off > img->size || s->size > (uint64_t)img->size - s->off) return 0;

    b = img->data + s->off;
    n = s->size;

    while (p + 4u <= n) {
        uint8_t  fmt = b[p];
        uint8_t  att = b[p + 1u];
        uint64_t len = (uint64_t)b[p + 2u] | ((uint64_t)b[p + 3u] << 8);

        p += 4u;
        if (fmt != NV_FMT4) continue;
        if (len > n - p) return got;
        if ((att == NV_STACK || (att == NV_FRAME && got == 0))
            && len == 8u && rd32(b + p) == sym) {
            *out = rd32(b + p + 4u);
            got  = 1;
            if (att == NV_STACK) return 1;
        }
        p += len;
    }
    return got;
}

/* ---- Kernels ---- */

uint32_t
lt_snkr(const lt_img_t *img)
{
    uint32_t n = 0;

    assert(img != NULL);
    assert(img->nsym <= LT_MAX_SYM);

    for (uint32_t i = 0; i < img->nsym; i++)
        if (iskrn(img, &img->syms[i])) n++;
    return n;
}

const char *
lt_sknm(const lt_img_t *img, uint32_t n)
{
    uint32_t k = 0;

    assert(img != NULL);
    assert(img->nsym <= LT_MAX_SYM);

    for (uint32_t i = 0; i < img->nsym; i++) {
        if (!iskrn(img, &img->syms[i])) continue;
        if (k == n) return lt_ynam(img, &img->syms[i]);
        k++;
    }
    return NULL;
}

/* ---- Descriptor ---- */

lt_res_t
lt_skd(lt_skd_t *kd, const lt_img_t *img, const char *name, uint32_t cbase)
{
    const lt_sym_t  *k;
    const lt_sect_t *t;
    const lt_sect_t *c;
    int64_t          off;

    assert(kd != NULL && img != NULL);
    assert(name != NULL);

    memset(kd, 0, sizeof *kd);
    if (img->isa != LT_ISA_SASS)
        return LT_WHY(LT_W_BADISA, LT_EISA, NULL, 0u, img->machine, 190u);

    k = lt_symb(img, name, "");
    t = pref(img, TEXT, name);
    if (k == NULL || t == NULL) return LT_W1(LT_W_NOKERN, LT_EBAD, name);
    if (!iskrn(img, k) || &img->sects[k->sect] != t)
        return LT_W1(LT_W_NOKERN, LT_EBAD, name);
    if (k->size == 0u || k->size > LT_MAX_IMG || (k->size & 15u) != 0u)
        return LT_WHY(LT_W_BADBODY, LT_EBAD, name, 0u, (uint32_t)k->size, 16u);

    off = lt_foff(img, k, k->val, k->size);
    if (off < 0) return LT_W1(LT_W_SECTRUNC, LT_ETRUNC, name);

    kd->sect = k->sect;
    kd->code = (uint32_t)off;
    kd->size = (uint32_t)k->size;

    c = pref(img, ".nv.constant0.", name);
    if (c != NULL) {
        if (c->size > LT_MAX_IMG || c->size < (uint64_t)cbase)
            return LT_WHY(LT_W_CBSMALL, LT_EBAD, name, 0u,
                          (uint32_t)c->size, cbase);
        kd->cbase = cbase;
        kd->psize = (uint32_t)(c->size - cbase);
    }

    c = pref(img, ".nv.shared.", name);
    if (c != NULL) {
        if (c->size > LT_MAX_IMG) return LT_EBAD;
        kd->smem = (uint32_t)c->size;
    }

    if (!frame(img, (uint32_t)(k - img->syms), &kd->lmem))
        return LT_WHY(LT_W_NOKDESC, LT_EBAD, name, 0u, NV_STACK, 0u);
    if (kd->lmem > LT_MAX_IMG)
        return LT_WHY(LT_W_NOKDESC, LT_EBAD, name, 0u, kd->lmem, LT_MAX_IMG);
    return LT_OK;
}

/* ---- A function the kernel calls ---- */

lt_res_t
lt_scal(lt_sfn_t *fn, const lt_img_t *img, uint32_t sym)
{
    const lt_sym_t *k;
    int64_t         off;

    assert(fn != NULL && img != NULL);
    assert(img->nsym <= LT_MAX_SYM);

    memset(fn, 0, sizeof *fn);
    if (sym >= img->nsym)
        return LT_WHY(LT_W_NOCALLEE, LT_EBAD, NULL, 0u, sym, img->nsym);

    k = &img->syms[sym];
    if (!isfn(img, k))
        return LT_W1(LT_W_NOCALLEE, LT_EBAD, lt_ynam(img, k));
    if (k->size == 0u || k->size > LT_MAX_IMG || (k->size & 15u) != 0u)
        return LT_WHY(LT_W_BADBODY, LT_EBAD, lt_ynam(img, k), 0u,
                      (uint32_t)k->size, 16u);

    off = lt_foff(img, k, k->val, k->size);
    if (off < 0) return LT_W1(LT_W_SECTRUNC, LT_ETRUNC, lt_ynam(img, k));

    fn->p    = img->data + off;
    fn->sect = k->sect;
    fn->base = (uint32_t)k->val;
    fn->size = (uint32_t)k->size;
    fn->sym  = sym;
    return LT_OK;
}

/* ---- Kernel parameters ---- */

#define NV_KPRM  0x17u
#define NV_PCB   0x0Au
#define NV_ZSHFT 18u
#define NV_ZMASK 0x3FFFu

static uint32_t rd16(const uint8_t *p)
{
    assert(p != NULL);

    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static lt_res_t kprm(lt_prms_t *pr, const uint8_t *b, uint64_t *seen)
{
    uint32_t k, o, z;

    assert(pr != NULL && b != NULL && seen != NULL);
    assert(LT_MAX_SPRM <= 64u);

    k = rd16(b + 4u);
    o = rd16(b + 6u);
    z = (rd32(b + 8u) >> NV_ZSHFT) & NV_ZMASK;
    if (k >= LT_MAX_SPRM) return LT_EFULL;
    if (((*seen >> k) & 1u) != 0u) return LT_EBAD;

    *seen   |= (uint64_t)1u << k;
    pr->off[k] = (uint16_t)o;
    pr->siz[k] = (uint16_t)z;
    if (k + 1u > pr->n) pr->n = k + 1u;
    return LT_OK;
}

static lt_res_t walkin(lt_prms_t *pr, const uint8_t *b, uint64_t n,
                       uint64_t *seen)
{
    uint64_t p = 0;

    assert(pr != NULL && b != NULL);
    assert(seen != NULL);

    while (p + 4u <= n) {
        uint8_t  fmt = b[p];
        uint8_t  att = b[p + 1u];
        uint64_t len = (uint64_t)b[p + 2u] | ((uint64_t)b[p + 3u] << 8);

        p += 4u;
        if (fmt != NV_FMT4) continue;
        if (len > n - p) return LT_ETRUNC;
        if (att == NV_KPRM && len >= 12u) {
            lt_res_t rc = kprm(pr, b + p, seen);

            if (rc != LT_OK) return rc;
        }
        if (att == NV_PCB && len >= 8u) {
            pr->cbase = rd16(b + p + 4u);
            pr->psize = rd16(b + p + 6u);
        }
        p += len;
    }
    return LT_OK;
}

static lt_res_t bnd(const lt_prms_t *pr, const char *name, uint64_t seen)
{
    assert(pr != NULL && name != NULL);
    assert(pr->n <= LT_MAX_SPRM);

    if (pr->n != 0u && seen != ((uint64_t)1u << pr->n) - 1u)
        return LT_WHY(LT_W_NOKDESC, LT_EBAD, name, 0u, (uint32_t)seen, pr->n);
    for (uint32_t k = 0; k < pr->n; k++) {
        uint32_t e = (uint32_t)pr->off[k] + pr->siz[k];

        if (pr->siz[k] == 0u || e > pr->psize)
            return LT_WHY(LT_W_NOKDESC, LT_EBAD, name, k, e, pr->psize);
    }
    return LT_OK;
}

lt_res_t
lt_sprm(lt_prms_t *pr, const lt_img_t *img, const char *name)
{
    const lt_sect_t *s;
    uint64_t         seen = 0u;
    lt_res_t         rc;

    assert(pr != NULL && img != NULL);
    assert(name != NULL);

    memset(pr, 0, sizeof *pr);
    if (img->isa != LT_ISA_SASS)
        return LT_WHY(LT_W_BADISA, LT_EISA, NULL, 0u, img->machine, 190u);

    s = pref(img, ".nv.constant0.", name);
    if (s != NULL && s->size <= LT_MAX_IMG) pr->cbase = (uint32_t)s->size;

    s = pref(img, ".nv.info.", name);
    if (s == NULL) return LT_OK;
    if (s->off > img->size || s->size > (uint64_t)img->size - s->off)
        return LT_W1(LT_W_SECTRUNC, LT_ETRUNC, name);

    rc = walkin(pr, img->data + s->off, s->size, &seen);
    if (rc != LT_OK)
        return LT_WHY(LT_W_NOKDESC, rc, name, 0u, (uint32_t)seen, pr->n);
    return bnd(pr, name, seen);
}

/* ---- The launch shape ---- */

lt_res_t
lt_sshp(lt_kprm_t *kp, const lt_img_t *img, const char *name, uint32_t cbase)
{
    const lt_sect_t *c;
    lt_prms_t        pr;
    lt_res_t         rc;

    assert(kp != NULL && img != NULL);
    assert(name != NULL);

    memset(kp, 0, sizeof *kp);
    rc = lt_sprm(&pr, img, name);
    if (rc != LT_OK) return rc;

    c = pref(img, ".nv.constant0.", name);
    if (pr.n == 0u) {
        if (c != NULL && c->size > (uint64_t)cbase)
            return LT_WHY(LT_W_NOPRM, LT_EBAD, name, 0u,
                          (uint32_t)c->size, cbase);
        kp->base = cbase;
        return LT_OK;
    }
    if (pr.n > LT_MAX_KPRM)
        return LT_WHY(LT_W_PRMFULL, LT_EFULL, name, 0u, pr.n, LT_MAX_KPRM);

    kp->base = pr.cbase;
    kp->size = pr.psize;
    kp->n    = pr.n;
    for (uint32_t k = 0; k < pr.n && k < LT_MAX_KPRM; k++) {
        kp->a[k].off  = pr.off[k];
        kp->a[k].siz  = pr.siz[k];
        kp->a[k].kind = (pr.siz[k] == 8u) ? LT_KK_WORD : LT_KK_VAL;
    }
    return lt_kchk(kp, name);
}

/* ---- What a kernel says about itself ---- */

#define NV_MTHR  0x05u
#define NV_REGS  0x2Fu
#define NV_CUV   ".note.nv.cuver"
#define NV_CUI   ".note.nv.cuinfo"
#define NV_CONST ".nv.constant3"

static const uint8_t *irec(const lt_img_t *img, const lt_sect_t *s,
                           uint8_t att, uint32_t sym, uint32_t need)
{
    const uint8_t *b;
    uint64_t       n, p = 0;

    assert(img != NULL);
    assert(need >= 4u);

    if (s == NULL || s->size < 4u) return NULL;
    if (s->off > img->size || s->size > (uint64_t)img->size - s->off)
        return NULL;
    b = img->data + s->off;
    n = s->size;

    while (p + 4u <= n) {
        uint8_t  fmt = b[p];
        uint8_t  got = b[p + 1u];
        uint64_t len = (uint64_t)b[p + 2u] | ((uint64_t)b[p + 3u] << 8);

        p += 4u;
        if (fmt != NV_FMT4) continue;
        if (len > n - p) return NULL;
        if (got == att && len == need
            && (sym == UINT32_MAX || rd32(b + p) == sym))
            return b + p;
        p += len;
    }
    return NULL;
}

static uint32_t nptx(const lt_img_t *img)
{
    assert(img != NULL);
    assert(img->nsect <= LT_MAX_SECT);

    for (uint32_t i = 0; i < img->nsect && i < LT_MAX_SECT; i++) {
        const lt_sect_t *s = &img->sects[i];
        const char      *nm = lt_snam(img, s);
        const uint8_t   *b;
        uint64_t         d;

        if (strcmp(nm, NV_CUV) != 0 && strcmp(nm, NV_CUI) != 0) continue;
        if (s->size < 12u || s->off > img->size
            || s->size > (uint64_t)img->size - s->off) continue;
        b = img->data + s->off;
        d = 12u + (((uint64_t)rd32(b) + 3u) & ~(uint64_t)3u);
        if (d + 4u > s->size || rd32(b + 4u) < 4u) continue;
        return rd16(b + d + 2u); /* per probe obj/crt/func.jrnl */
    }
    return 0u;
}

static void kver(lt_skat_t *ka, const lt_img_t *img)
{
    assert(ka != NULL);
    assert(img != NULL);

    /* per probe obj/crt/eflags.jrnl */
    ka->bin = (img->abi >= 8u) ? ((img->eflags >> 8) & 0xFFu)
                               : (img->eflags & 0xFFu);
    /* per probe obj/crt/func.jrnl */
    ka->ptx = (img->abi >= 8u) ? nptx(img) : ((img->eflags >> 16) & 0xFFu);
    if (ka->ptx != 0u) ka->have |= LT_KA_PTX;
}

lt_res_t
lt_skat(lt_skat_t *ka, const lt_img_t *img, const char *name)
{
    const lt_sym_t  *k;
    const lt_sect_t *c;
    const uint8_t   *r;
    uint32_t         sym;

    assert(ka != NULL && img != NULL);
    assert(name != NULL);

    memset(ka, 0, sizeof *ka);
    if (img->isa != LT_ISA_SASS)
        return LT_WHY(LT_W_BADISA, LT_EISA, NULL, 0u, img->machine, 190u);
    k = lt_symb(img, name, "");
    if (k == NULL || !iskrn(img, k)) return LT_W1(LT_W_NOKERN, LT_EBAD, name);
    sym = (uint32_t)(k - img->syms);

    c = pref(img, ".nv.shared.", name);
    if (c != NULL && c->size <= LT_MAX_IMG) ka->smem = (uint32_t)c->size;
    c = lt_sect(img, NV_CONST); /* per probe obj/crt/func.jrnl */
    if (c != NULL && c->size <= LT_MAX_IMG) ka->cmem = (uint32_t)c->size;
    if (frame(img, sym, &ka->lmem)) ka->have |= LT_KA_LMEM;

    r = irec(img, lt_sect(img, NVI), NV_REGS, sym, 8u);
    if (r != NULL) { ka->regs = rd32(r + 4u); ka->have |= LT_KA_REGS; }
    r = irec(img, pref(img, ".nv.info.", name), NV_MTHR, UINT32_MAX, 12u);
    if (r != NULL) {
        uint64_t m = (uint64_t)rd32(r) * rd32(r + 4u);

        if (m <= UINT32_MAX) m *= rd32(r + 8u);
        ka->mthr  = (m > UINT32_MAX) ? UINT32_MAX : (uint32_t)m;
        ka->have |= LT_KA_MTHR;
    }
    kver(ka, img);
    return LT_OK;
}
