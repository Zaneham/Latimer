/*
 * dvhost.h — which host actually runs a dispatch. The same compile-time
 * choice src/dev/api makes, so the device does not grow a second answer.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_DVHOST_H
#define LT_DVHOST_H

#include "lt_dvc.h"
#include "lt_nvd.h"
#include "lt_emu.h"

#if defined(__riscv)
#include "lt_rv.h"
#define HMOD  lt_rmod_t
#define HINI  lt_rini
#define HEMIT lt_remit
#define HRUN  lt_rrun
#define HNAM  "riscv"
#elif defined(__aarch64__)
#include "lt_sve.h"
#define HMOD  lt_smod_t
#define HINI  lt_sini
#define HEMIT lt_semit
#define HRUN  lt_srun
#define HNAM  "aarch64"
#else
#include "lt_x86.h"
#define HMOD  lt_xmod_t
#define HINI  lt_xini
#define HEMIT lt_xemit
#define HRUN  lt_xrun
#define HNAM  "x86-64"
#endif

lt_res_t lt_dvemit(lt_dvst_t *d, const lt_dkr_t *k, HMOD **out);
lt_res_t lt_dveml(lt_dvst_t *d, const lt_dkr_t *k);
lt_res_t lt_dvemr(lt_lnch_t *l, uint64_t seed);
lt_res_t lt_dvcem(lt_dvst_t *d, const lt_dkr_t *k, lt_ndm_t **out);

#endif /* LT_DVHOST_H */
