/*
 * lt_gprm.c — the parameter block an hsaco declares.
 *
 * NT_AMDGPU_METADATA is a msgpack map, and amdhsa.kernels[].args[] says
 * where every argument sits, how wide it is and what it is for. Read it
 * back rather than assume, since src/be/amd writes the same note.
 *
 * (c) 2026 Zane Hambly.
 */

#include "lt_gcn.h"
#include "lt_why.h"
#include <string.h>
#include <assert.h>

/* ---- The note ---- */

#define NT_AMDMETA  32u
#define MP_STEPS    65536u

static const char NOTES[] = ".note";
static const char VENDOR[] = "AMDGPU";

/* ---- Msgpack ---- */

typedef enum {
    MP_BAD = 0,
    MP_SKIP,
    MP_NEG,
    MP_INT,
    MP_STR,
    MP_BIN,
    MP_ARR,
    MP_MAP
} mpc_t;

static const uint8_t CLS[32] = {
    MP_SKIP, MP_BAD,  MP_SKIP, MP_SKIP, MP_BIN,  MP_BIN,  MP_BIN,  MP_BAD,
    MP_BAD,  MP_BAD,  MP_SKIP, MP_SKIP, MP_INT,  MP_INT,  MP_INT,  MP_INT,
    MP_INT,  MP_INT,  MP_INT,  MP_INT,  MP_BAD,  MP_BAD,  MP_BAD,  MP_BAD,
    MP_BAD,  MP_STR,  MP_STR,  MP_STR,  MP_ARR,  MP_ARR,  MP_MAP,  MP_MAP
};

static const uint8_t SGN[32] = {
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    1u, 1u, 1u, 1u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u
};

static const uint8_t WID[32] = {
    0u, 0u, 0u, 0u, 1u, 2u, 4u, 0u,
    0u, 0u, 4u, 8u, 1u, 2u, 4u, 8u,
    1u, 2u, 4u, 8u, 0u, 0u, 0u, 0u,
    0u, 1u, 2u, 4u, 2u, 4u, 2u, 4u
};

typedef struct {
    const uint8_t *b;
    uint32_t       n;
    uint32_t       p;
} mp_t;

typedef struct {
    mpc_t    cls;
    uint64_t v;
    uint32_t cnt;
    uint32_t at;
    uint32_t len;
} mel_t;

typedef struct {
    uint32_t bs;
    uint32_t cnt;
} mmap_t;

static int mbe(const mp_t *m, uint32_t w, uint64_t *out)
{
    uint64_t v = 0u;

    assert(m != NULL && out != NULL);
    assert(w <= 8u);

    if (w > m->n - m->p) return 0;
    for (uint32_t i = 0; i < w; i++) v = (v << 8) | m->b[m->p + i];
    *out = v;
    return 1;
}

static int mfix(mp_t *m, mel_t *e, uint8_t c)
{
    assert(m != NULL && e != NULL);
    assert(c < 0xC0u);

    if (c < 0x80u)  { e->cls = MP_INT; e->v = c; return 1; }
    if (c < 0x90u)  { e->cls = MP_MAP; e->cnt = c & 0x0Fu; return 1; }
    if (c < 0xA0u)  { e->cls = MP_ARR; e->cnt = c & 0x0Fu; return 1; }
    e->cls = MP_STR;
    e->len = c & 0x1Fu;
    e->at  = m->p;
    if (e->len > m->n - m->p) return 0;
    m->p += e->len;
    return 1;
}

static int mhd(mp_t *m, mel_t *e)
{
    uint8_t  c;
    uint32_t w;
    uint64_t v = 0u;

    assert(m != NULL && e != NULL);
    assert(m->p <= m->n);

    memset(e, 0, sizeof *e);
    if (m->p >= m->n) return 0;
    c = m->b[m->p++];
    if (c >= 0xE0u) { e->cls = MP_NEG; return 1; }
    if (c < 0xC0u)  return mfix(m, e, c);

    w      = WID[c - 0xC0u];
    e->cls = (mpc_t)CLS[c - 0xC0u];
    if (e->cls == MP_BAD || !mbe(m, w, &v)) return 0;
    m->p += w;
    if (SGN[c - 0xC0u] != 0u && (v >> (w * 8u - 1u)) != 0u) e->cls = MP_NEG;

    switch (e->cls) {
    case MP_INT:  e->v = v; return 1;
    case MP_NEG:  return 1;
    case MP_SKIP: return 1;
    case MP_ARR:
    case MP_MAP:  e->cnt = (uint32_t)v; return 1;
    case MP_STR:
    case MP_BIN:
        if (v > (uint64_t)(m->n - m->p)) return 0;
        e->len = (uint32_t)v;
        e->at  = m->p;
        m->p  += e->len;
        return 1;
    case MP_BAD:
    default:      return 0;
    }
}

static int msk(mp_t *m)
{
    uint64_t left = 1u;
    mel_t    e;

    assert(m != NULL);
    assert(m->p <= m->n);

    for (uint32_t step = 0; step < MP_STEPS; step++) {
        if (left == 0u) return 1;
        if (!mhd(m, &e)) return 0;
        left--;
        if (e.cls == MP_ARR) left += e.cnt;
        if (e.cls == MP_MAP) left += (uint64_t)e.cnt * 2u;
        if (left > MP_STEPS) return 0;
    }
    return left == 0u;
}

static int meq(const mp_t *m, const mel_t *e, const char *s)
{
    size_t n;

    assert(m != NULL && e != NULL && s != NULL);
    assert(e->at <= m->n);

    n = strlen(s);
    if (e->cls != MP_STR || (size_t)e->len != n) return 0;
    return memcmp(m->b + e->at, s, n) == 0;
}

/* ---- Maps ---- */

static int mopen(mp_t *m, mmap_t *o)
{
    mel_t e;

    assert(m != NULL && o != NULL);
    assert(m->p <= m->n);

    if (!mhd(m, &e) || e.cls != MP_MAP || e.cnt > MP_STEPS) return 0;
    o->bs  = m->p;
    o->cnt = e.cnt;
    return 1;
}

static int mfld(mp_t *m, const mmap_t *o, const char *key, mel_t *e)
{
    mel_t k;

    assert(m != NULL && o != NULL);
    assert(key != NULL && e != NULL);

    m->p = o->bs;
    for (uint32_t i = 0; i < o->cnt && i < MP_STEPS; i++) {
        if (!mhd(m, &k)) return 0;
        if (meq(m, &k, key)) return mhd(m, e);
        if (!msk(m)) return 0;
    }
    return 0;
}

static int mend(mp_t *m, const mmap_t *o)
{
    assert(m != NULL && o != NULL);
    assert(o->cnt <= MP_STEPS);

    m->p = o->bs;
    for (uint32_t i = 0; i < o->cnt * 2u; i++)
        if (!msk(m)) return 0;
    return 1;
}

/* ---- One argument ---- */

static lt_kkind_t kindof(const mp_t *m, const mel_t *e)
{
    assert(m != NULL && e != NULL);
    assert(lt_gcn_kindn != 0u);

    for (uint32_t i = 0; i < lt_gcn_kindn; i++)
        if (meq(m, e, lt_gcn_kind[i].name)) return lt_gcn_kind[i].kind;
    return LT_KK_NONE;
}

static lt_khid_t hidof(const mp_t *m, const mel_t *e)
{
    static const char *const HN[LT_KH_COUNT] = {
        "hidden_block_count_x", "hidden_block_count_y", "hidden_block_count_z",
        "hidden_group_size_x", "hidden_group_size_y", "hidden_group_size_z"
    };

    assert(m != NULL && e != NULL);
    assert(HN[LT_KH_GSZ] != NULL);

    for (uint32_t i = 0; i < (uint32_t)LT_KH_COUNT; i++)
        if (meq(m, e, HN[i])) return (lt_khid_t)i;
    return LT_KH_COUNT;
}

static lt_res_t onearg(mp_t *m, lt_karg_t *a, const char *nm, uint32_t k)
{
    mmap_t o;
    mel_t  e;

    assert(m != NULL && a != NULL);
    assert(nm != NULL);

    memset(a, 0, sizeof *a);
    if (!mopen(m, &o)) return LT_W1(LT_W_BADPRM, LT_EBAD, nm);
    if (!mfld(m, &o, ".offset", &e) || e.cls != MP_INT || e.v > LT_MAX_KBLK)
        return LT_WHY(LT_W_BADPRM, LT_EBAD, nm, k, 0u, 0u);
    a->off = (uint32_t)e.v;
    if (!mfld(m, &o, ".size", &e) || e.cls != MP_INT || e.v > LT_MAX_KBLK)
        return LT_WHY(LT_W_BADPRM, LT_EBAD, nm, k, 1u, 0u);
    a->siz = (uint32_t)e.v;
    if (!mfld(m, &o, ".value_kind", &e) || e.cls != MP_STR)
        return LT_WHY(LT_W_BADPRM, LT_EBAD, nm, k, 2u, 0u);
    a->kind = kindof(m, &e);
    a->hid  = hidof(m, &e);
    if (a->kind == LT_KK_NONE)
        return LT_WHY(LT_W_PRMKIND, LT_EHOLE, nm, k, e.len, lt_gcn_kindn);
    return mend(m, &o) ? LT_OK : LT_W1(LT_W_BADPRM, LT_EBAD, nm);
}

/* ---- One kernel ---- */

static lt_res_t theargs(mp_t *m, const mmap_t *o, lt_kprm_t *kp,
                        const char *nm)
{
    mel_t    e;
    lt_res_t rc;

    assert(m != NULL && o != NULL);
    assert(kp != NULL && nm != NULL);

    if (!mfld(m, o, ".kernarg_segment_size", &e) || e.cls != MP_INT
        || e.v > LT_MAX_KBLK)
        return LT_W1(LT_W_NOPRM, LT_EBAD, nm);
    kp->size = (uint32_t)e.v;

    if (!mfld(m, o, ".args", &e)) return LT_W1(LT_W_NOPRM, LT_EBAD, nm);
    if (e.cls != MP_ARR) return LT_W1(LT_W_BADPRM, LT_EBAD, nm);
    if (e.cnt > LT_MAX_KPRM)
        return LT_WHY(LT_W_PRMFULL, LT_EFULL, nm, 0u, e.cnt, LT_MAX_KPRM);

    for (uint32_t k = 0; k < e.cnt && k < LT_MAX_KPRM; k++) {
        rc = onearg(m, &kp->a[k], nm, k);
        if (rc != LT_OK) return rc;
        kp->n = k + 1u;
    }
    return lt_kchk(kp, nm);
}

static lt_res_t onekern(mp_t *m, uint32_t cnt, lt_kprm_t *kp, const char *nm)
{
    mmap_t o;
    mel_t  e;

    assert(m != NULL && kp != NULL);
    assert(nm != NULL);

    for (uint32_t k = 0; k < cnt && k < MP_STEPS; k++) {
        if (!mopen(m, &o)) return LT_W1(LT_W_BADPRM, LT_EBAD, nm);
        if (mfld(m, &o, ".name", &e) && meq(m, &e, nm))
            return theargs(m, &o, kp, nm);
        if (!mend(m, &o)) return LT_W1(LT_W_BADPRM, LT_EBAD, nm);
    }
    return LT_W1(LT_W_NOKERN, LT_EBAD, nm);
}

/* ---- The note ---- */

static int themeta(const lt_img_t *img, mp_t *m)
{
    const lt_sect_t *s = lt_sect(img, NOTES);
    uint64_t         p, n;

    assert(img != NULL && m != NULL);
    assert(img->data != NULL || img->size == 0u);

    if (s == NULL || s->size < 12u) return 0;
    if (s->off > img->size || s->size > (uint64_t)img->size - s->off) return 0;

    n = s->size;
    for (p = 0u; p + 12u <= n; ) {
        const uint8_t *b  = img->data + s->off + p;
        uint64_t       ns = (uint64_t)b[0] | ((uint64_t)b[1] << 8)
                          | ((uint64_t)b[2] << 16) | ((uint64_t)b[3] << 24);
        uint64_t       ds = (uint64_t)b[4] | ((uint64_t)b[5] << 8)
                          | ((uint64_t)b[6] << 16) | ((uint64_t)b[7] << 24);
        uint64_t       ty = (uint64_t)b[8] | ((uint64_t)b[9] << 8)
                          | ((uint64_t)b[10] << 16) | ((uint64_t)b[11] << 24);
        uint64_t       na = (ns + 3u) & ~3u;
        uint64_t       da = (ds + 3u) & ~3u;

        if (na > n - p - 12u || da > n - p - 12u - na) return 0;
        p += 12u;
        if (ty == NT_AMDMETA && ns == sizeof VENDOR
            && memcmp(b + 12, VENDOR, sizeof VENDOR) == 0) {
            m->b = img->data + s->off + p + na;
            m->n = (uint32_t)ds;
            m->p = 0u;
            return 1;
        }
        p += na + da;
    }
    return 0;
}

lt_res_t
lt_gprm(lt_kprm_t *kp, const lt_img_t *img, const char *name)
{
    mmap_t o;
    mel_t  e;
    mp_t   m;

    assert(kp != NULL && img != NULL);
    assert(name != NULL);

    memset(kp, 0, sizeof *kp);
    if (img->isa != LT_ISA_GCN)
        return LT_WHY(LT_W_BADISA, LT_EISA, name, 0u, img->machine, 224u);
    if (!themeta(img, &m)) return LT_W1(LT_W_NOPRM, LT_EBAD, name);
    if (!mopen(&m, &o))    return LT_W1(LT_W_BADPRM, LT_EBAD, name);
    if (!mfld(&m, &o, "amdhsa.kernels", &e) || e.cls != MP_ARR)
        return LT_W1(LT_W_NOPRM, LT_EBAD, name);
    return onekern(&m, e.cnt, kp, name);
}
