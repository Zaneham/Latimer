/*
 * lt_dvc.h — what the device is.
 *
 * Identity, an address space, queues with rings and doorbells, events,
 * and the translations the device is holding. The surfaces above are ways
 * of reaching this state; an ioctl and a register write that mean the same
 * thing meet here or they do not meet at all.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_DVC_H
#define LT_DVC_H

#include "lt.h"
#include "lt_blk.h"
#include "lt_abd.h"
#include "aql_ids.h"
#include "sig_ids.h"
#include "lt_dvat.h"
#include "devp_ids.h"

/* ---- Ceilings ---- */

#define LT_MAX_DEV   4u
#define LT_MAX_DBO   256u
#define LT_MAX_DSVM 1024u
#define LT_MAX_DQ    8u
#define LT_MAX_DEVT  512u
#define LT_MAX_DKRN  256u
#define LT_MAX_DIBW  1024u
#define LT_MAX_DPKT  4096u
#define LT_MAX_DDIM  65535u
#define LT_MAX_DPRP  64u
#define LT_MAX_DSPEC 32u
#define LT_MAX_DKNM  24u
#define LT_MAX_VRAM  (32u * 1024u * 1024u)
#define LT_MAX_DSYS  16u
#define LT_MAX_DVM   16u
#define LT_MAX_DWALK 8u
#define LT_MAX_DISA  40u

/* ---- What actually runs a device, as against what it presents as ---- */

typedef enum {
    LT_LAENE_HOST = 0,
    LT_LAENE_CARD = 1,
    LT_LAENE_EMU  = 2
} lt_laene_eng_t;

/* ---- Region flags, as the runtime asked for them ---- */

#define LT_DB_VRAM   0x0001u
#define LT_DB_GTT    0x0002u
#define LT_DB_USER   0x0004u
#define LT_DB_DBELL  0x0008u
#define LT_DB_WRITE  0x0010u
#define LT_DB_EXEC   0x0020u
#define LT_DB_MMIO   0x0040u
#define LT_DB_MAPPED 0x1000u

/* ---- What one allocation is ---- */

typedef struct {
    uint64_t va;
    uint64_t size;
    uint64_t handle;
    uint64_t moff;
    uint32_t flags;
    uint32_t gpu;
    uint8_t  live;
    uint8_t  mapped;
    uint16_t pad;
} lt_dbo_t;

/* ---- What one queue is ---- */

typedef struct {
    uint64_t ring;
    uint64_t rptr;
    uint64_t wptr;
    uint64_t dbell;
    uint64_t csa;
    uint64_t nread;
    uint64_t npkt;
    uint32_t rsize;
    uint32_t nslot;
    uint32_t id;
    uint32_t type;
    uint32_t gpu;
    uint32_t vmid;
    uint16_t why;
    uint8_t  live;
    uint8_t  dead;
    uint8_t  last[64];
} lt_dq_t;

/* ---- What one event is ---- */

typedef struct {
    uint32_t id;
    uint32_t type;
    uint32_t trig;
    uint32_t slot;
    uint8_t  live;
    uint8_t  autor;
    uint8_t  set;
    uint8_t  pad;
} lt_devt_t;

/* ---- What one translated kernel is: a descriptor the device was handed ---- */

typedef struct {
    uint64_t kd;
    uint64_t bo;
    uint64_t entry;
    uint32_t size;
    uint32_t span;    /* size, and what its calls reach after it */
    uint32_t vmid;
    uint32_t kprop;
    uint32_t rsrc1;
    uint32_t rsrc2;
    uint32_t gsz;
    uint32_t psz;
    uint32_t ksz;
    uint8_t  live;
    char     name[LT_MAX_DKNM];
} lt_dkr_t;

/* ---- A window of memory the device may reach by physical address ---- */

typedef struct {
    uint64_t pa;
    uint64_t len;
    uint8_t *p;
    uint8_t  live;
} lt_dsys_t;

/* ---- One address space, as the page table registers describe it ---- */

typedef struct {
    uint64_t pdb;
    uint64_t start;
    uint64_t end;
    uint32_t depth;
    uint32_t bsz;
    uint8_t  on;
} lt_dvm_t;

/* ---- What the runtime may ask about the node ---- */

typedef struct {
    uint32_t    gpu;
    uint32_t    node;
    uint32_t    vend;
    uint32_t    devi;
    uint32_t    gfxver;
    uint32_t    tgt;
    uint32_t    kmaj;
    uint32_t    kmin;
    uint64_t    tick;
    const char *isa;
    const char *name;
} lt_dnod_t;

/* ---- One line of the node's properties, and where it came from ---- */

typedef struct {
    const char *name;
    const char *doc;
    const char *src;
    uint64_t    val;
    uint8_t     kind;
    uint8_t     known;
    uint8_t     pad[6];
} lt_dprp_t;

/* ---- The host the device sits in, as the CPU node reports it ---- */

typedef struct {
    uint64_t mem;
    uint32_t ncpu;
    uint32_t apic;
    uint32_t mhz;
    uint32_t pad;
} lt_dhst_t;

/* ---- src/dev/core: how many there are, and which one is meant ---- */

typedef struct lt_dvst lt_dvst_t;

lt_res_t          lt_dvini(void);
lt_res_t          lt_dvup(const char *set);
lt_res_t          lt_dvcfg(uint32_t gpu0, const char *set);
lt_res_t          lt_dvadb(uint32_t gpu, uint32_t tgt, lt_laene_eng_t eng,
                           lt_dvst_t **out);
void              lt_dvrst(void);
void              lt_dvzap(void);
uint32_t          lt_dvn(void);
uint32_t          lt_dvidx(const lt_dvst_t *d);
lt_dvst_t        *lt_dvix(uint32_t i);
lt_dvst_t        *lt_dvsel(uint32_t gpu);

/* ---- src/dev/core: the device ---- */

int               lt_dvon(const lt_dvst_t *d);
lt_laene_eng_t    lt_dveng(const lt_dvst_t *d);
const char       *lt_dvenm(lt_laene_eng_t eng);
const lt_dnod_t  *lt_dvnod(const lt_dvst_t *d);
lt_res_t          lt_dvrun(lt_dvst_t *d, uint32_t mode);
lt_res_t          lt_dvacq(lt_dvst_t *d, uint32_t fid);
int               lt_dvvm(const lt_dvst_t *d);
const char       *lt_dvsrc(void);
const char       *lt_dvhnm(void);
lt_res_t          lt_dvpol(lt_dvst_t *d, uint32_t dflt, uint32_t alt,
                           uint64_t base, uint64_t size);
lt_res_t          lt_dvscr(lt_dvst_t *d, uint64_t va);
lt_res_t          lt_dvtrap(lt_dvst_t *d, uint64_t tba, uint64_t tma);
void              lt_dvtick(lt_dvst_t *d);
uint64_t          lt_dvclk(const lt_dvst_t *d);
void              lt_dvirq(lt_dvst_t *d);
uint32_t          lt_dvirt(lt_dvst_t *d);
void              lt_dvbm(lt_dvst_t *d, uint32_t fn, uint32_t on);
int               lt_dvmst(const lt_dvst_t *d);
uint64_t          lt_dvfree(const lt_dvst_t *d);
uint64_t          lt_dvdbas(const lt_dvst_t *d);
uint64_t          lt_dvpool(void);
uint64_t          lt_dvmbas(const lt_dvst_t *d);

/* ---- src/dev/core: the video BIOS the device presents ---- */

typedef struct {
    const char *pn;
    const char *date;
    uint32_t    scratch;
    uint32_t    sclk;
    uint32_t    mclk;
    uint32_t    fwcap;
    uint32_t    fwrev;
    uint16_t    subvend;
    uint16_t    subid;
} lt_vbp_t;

uint32_t          lt_vbsz(void);
lt_res_t          lt_vbimg(uint8_t *buf, uint32_t max, const lt_vbp_t *p,
                           uint32_t *nout);
lt_res_t          lt_vbdev(uint8_t *buf, uint32_t max, uint32_t sv,
                           uint32_t sid, uint32_t *nout);
uint32_t          lt_vbdsp(uint32_t kind, uint32_t slot, uint16_t *why,
                           const char **want);
int32_t           lt_vbat(const uint8_t *img, uint32_t n, uint32_t slot);

uint32_t          lt_dvg32(const uint8_t *p, uint32_t f);
uint64_t          lt_dvg64(const uint8_t *p, uint32_t f);
void              lt_dvp64(uint8_t *p, uint32_t f, uint64_t v);
uint64_t          lt_dvag(const uint8_t *p, uint32_t f);
void              lt_dvas(uint8_t *p, uint32_t f, uint64_t v);
uint64_t          lt_dvaa(uint8_t *p, uint32_t f, int64_t by);
uint32_t          lt_dvbits(uint32_t w, uint32_t b);

/* ---- src/dev/core: the node and the host around it ---- */

lt_res_t          lt_dvhst(uint32_t ncpu, uint32_t apic, uint64_t mem,
                           uint32_t mhz);
const lt_dhst_t  *lt_dvhs(void);
uint32_t          lt_dvnprp(const lt_dvst_t *d);
const lt_dprp_t  *lt_dvprp(const lt_dvst_t *d, uint32_t i);
lt_res_t          lt_dvpset(lt_dvst_t *d, const char *name, uint64_t v);
uint32_t          lt_dvtpf(lt_dprp_t *out, uint32_t max, uint32_t vend,
                           uint32_t tgt);

/* ---- src/dev/core: the address space ---- */

lt_res_t          lt_dvnew(lt_dvst_t *d, uint64_t size, uint32_t flags,
                           uint64_t *hout, uint64_t *vout);
lt_res_t          lt_dvcpy(lt_dvst_t *s, uint64_t sva, lt_dvst_t *t,
                           uint64_t tva, uint64_t n);
lt_res_t          lt_dvalc(lt_dvst_t *d, uint64_t va, uint64_t size,
                           uint32_t flags, uint64_t *hout, uint64_t *mout);
lt_res_t          lt_dvfre(lt_dvst_t *d, uint64_t handle);
lt_res_t          lt_dvmap(lt_dvst_t *d, uint64_t handle);
lt_res_t          lt_dvunm(lt_dvst_t *d, uint64_t handle);
const lt_dbo_t   *lt_dvbo(const lt_dvst_t *d, uint64_t handle);
const lt_dbo_t   *lt_dvat(const lt_dvst_t *d, uint64_t va, uint64_t len);
const lt_dbo_t   *lt_dvmof(const lt_dvst_t *d, uint64_t moff, uint64_t len);
uint32_t          lt_dvnbo(const lt_dvst_t *d);

/* ---- src/dev/core: the memory the device owns and the tables in it ---- */

uint8_t          *lt_dvram(lt_dvst_t *d);
uint64_t          lt_dvvsz(void);
uint8_t          *lt_dvpa(lt_dvst_t *d, uint64_t pa, uint32_t sys,
                          uint64_t len);
lt_res_t          lt_dvsys(lt_dvst_t *d, uint64_t pa, void *p, uint64_t len);
lt_res_t          lt_dvvmr(lt_dvst_t *d, uint32_t vmid, uint64_t pdb,
                           uint64_t start, uint64_t end, uint32_t depth,
                           uint32_t bsz, uint32_t on);
const lt_dvm_t   *lt_dvvmc(const lt_dvst_t *d, uint32_t vmid);
lt_res_t          lt_dvapt(lt_dvst_t *d, uint64_t lo, uint64_t hi, uint64_t fb);
lt_res_t          lt_dvwlk(lt_dvst_t *d, uint32_t vmid, uint64_t va,
                           uint64_t *pa, uint32_t *sys);
uint8_t          *lt_dvptr(lt_dvst_t *d, uint32_t vmid, uint64_t va,
                           uint64_t len);

lt_res_t          lt_dvsva(lt_dvst_t *d, uint64_t lo, uint64_t hi);

/* ---- src/dev/core: queues ---- */

lt_res_t          lt_dvqn(lt_dvst_t *d, uint32_t type, uint64_t ring,
                          uint32_t rsize, uint64_t rptr, uint64_t wptr,
                          uint32_t *idout, uint64_t *dbout);
lt_res_t          lt_dvqad(lt_dvst_t *d, uint32_t vmid, uint64_t ring,
                           uint32_t rsize, uint64_t rptr, uint64_t wptr,
                           uint32_t *idout);
lt_res_t          lt_dvqd(lt_dvst_t *d, uint32_t id);
lt_res_t          lt_dvqcs(lt_dvst_t *d, uint32_t id, uint64_t csa);
const lt_dq_t    *lt_dvq(const lt_dvst_t *d, uint32_t id);
lt_res_t          lt_dvqdb(lt_dvst_t *d, uint64_t dbell, uint64_t widx);
lt_res_t          lt_dvqwp(lt_dvst_t *d, uint64_t dbell, uint64_t *widx);
uint32_t          lt_dvnq(const lt_dvst_t *d);

/* ---- src/dev/core: events ---- */

lt_res_t          lt_dven(lt_dvst_t *d, uint32_t type, uint32_t autor,
                          uint32_t *idout, uint32_t *trout, uint32_t *slout);
lt_res_t          lt_dved(lt_dvst_t *d, uint32_t id);
lt_res_t          lt_dves(lt_dvst_t *d, uint32_t id);
lt_res_t          lt_dver(lt_dvst_t *d, uint32_t id);
lt_res_t          lt_dvew(lt_dvst_t *d, const uint32_t *ids, uint32_t n,
                          uint32_t all, uint32_t *out);
const lt_devt_t  *lt_dvev(const lt_dvst_t *d, uint32_t id);

/* ---- src/dev/core: what the device is holding ---- */

lt_res_t          lt_dvkf(lt_dvst_t *d, uint32_t vmid, uint64_t kd,
                          const lt_dkr_t **out);
const lt_dkr_t   *lt_dvkat(const lt_dvst_t *d, uint64_t kd);
uint32_t          lt_dvnkr(const lt_dvst_t *d);
lt_res_t          lt_dvpkt(lt_dvst_t *d, uint32_t qid, const uint8_t *p);
int               lt_dvabd(lt_dvst_t *d, uint32_t qid, lt_abd_t *A);

#endif /* LT_DVC_H */
