/*
 * lt.h — core types for Latimer.
 *
 * Everything the layers share. Ceilings live here and nowhere else,
 * so there is exactly one place to argue about how big is too big.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_H
#define LT_H

#include <stdint.h>
#include <stddef.h>

/* ---- Which Latimer this is ---- */

#define LT_VER_MAJOR  0u
#define LT_VER_MINOR  1u
#define LT_VER_PATCH  0u
#define LT_VERSION    "0.1.5"

/* ---- Ceilings ---- */

#define LT_MAX_IMG    (64u * 1024u * 1024u)
#define LT_MAX_SECT   16384u
#define LT_MAX_SYM    16384u
#define LT_MAX_REL    4096u
#define LT_MAX_NAME   160u

/* ---- Result codes ---- */

typedef enum {
    LT_OK      =  0,
    LT_EBAD    = -1,
    LT_ETRUNC  = -2,
    LT_EFULL   = -3,
    LT_EISA    = -4,
    LT_EHOLE   = -5
} lt_res_t;

/* ---- Guest instruction set ---- */

typedef enum {
    LT_ISA_UNK = 0,
    LT_ISA_GCN,
    LT_ISA_SASS,
    LT_ISA_PTX,
    LT_ISA_TTX,
    LT_ISA_COUNT
} lt_isa_t;

/* ---- Container ---- */

typedef struct {
    uint32_t noff;
    uint32_t type;
    uint64_t flags;
    uint64_t addr;
    uint64_t off;
    uint64_t size;
    uint32_t link;
    uint64_t align;
} lt_sect_t;

typedef struct {
    uint32_t noff;
    uint64_t val;
    uint64_t size;
    uint8_t  info;
    uint8_t  other;
    uint16_t sect;
} lt_sym_t;

typedef struct {
    uint64_t sect;
    uint64_t off;
    int64_t  add;
    uint32_t type;
    uint32_t sym;
} lt_rel_t;

typedef struct {
    const uint8_t *data;
    uint32_t       size;
    lt_isa_t       isa;
    uint16_t       machine;
    uint32_t       eflags;
    uint8_t        abi;
    lt_sect_t      sects[LT_MAX_SECT];
    uint32_t       nsect;
    lt_sym_t       syms[LT_MAX_SYM];
    uint32_t       nsym;
    lt_rel_t       rels[LT_MAX_REL];
    uint32_t       nrel;
} lt_img_t;

/* ---- src/elf ---- */

lt_res_t         lt_load(lt_img_t *img, const uint8_t *data, uint32_t size);
const char      *lt_snam(const lt_img_t *img, const lt_sect_t *s);
const char      *lt_ynam(const lt_img_t *img, const lt_sym_t *y);
const lt_sect_t *lt_sect(const lt_img_t *img, const char *name);
const lt_sym_t  *lt_symb(const lt_img_t *img, const char *name,
                         const char *sfx);
int64_t          lt_foff(const lt_img_t *img, const lt_sym_t *s,
                         uint64_t addr, uint64_t len);
int32_t          lt_relat(const lt_img_t *img, uint64_t sect, uint64_t off,
                          int32_t from);

#endif
