/* Generated from spec/gcn/wait.spec by gen/ltgen.ml. Do not edit. */

#include "lt_gcn.h"

const lt_gctr_t lt_gcn_ctr[] = {
    { "vm",      LT_G_GFX900,   LT_G_GFX1151 },
    { "vs",      LT_G_GFX1030,  LT_G_GFX1151 },
    { "lgkm",    LT_G_GFX900,   LT_G_GFX1151 },
    { "exp",     LT_G_GFX900,   LT_G_GFX1200 },
    { "load",    LT_G_GFX1200,  LT_G_GFX1200 },
    { "store",   LT_G_GFX1200,  LT_G_GFX1200 },
    { "sample",  LT_G_GFX1200,  LT_G_GFX1200 },
    { "bvh",     LT_G_GFX1200,  LT_G_GFX1200 },
    { "ds",      LT_G_GFX1200,  LT_G_GFX1200 },
    { "km",      LT_G_GFX1200,  LT_G_GFX1200 },
};

const uint32_t lt_gcn_ctrn =
    (uint32_t)(sizeof lt_gcn_ctr / sizeof lt_gcn_ctr[0]);

const lt_gfeed_t lt_gcn_feed[] = {
    { "smem",    LT_GW_RET,    2u, 1u, 1u, LT_G_GFX900,   LT_G_GFX1151 },
    { "smem",    LT_GW_RET,    9u, 1u, 1u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "ds",      LT_GW_ANY,    2u, 0u, 0u, LT_G_GFX900,   LT_G_GFX1151 },
    { "ds",      LT_GW_ANY,    8u, 0u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "flat",    LT_GW_ANY,    0u, 0u, 0u, LT_G_GFX900,   LT_G_GFX942 },
    { "global",  LT_GW_ANY,    0u, 0u, 0u, LT_G_GFX900,   LT_G_GFX942 },
    { "scratch", LT_GW_ANY,    0u, 0u, 0u, LT_G_GFX900,   LT_G_GFX942 },
    { "mubuf",   LT_GW_ANY,    0u, 0u, 0u, LT_G_GFX900,   LT_G_GFX942 },
    { "flat",    LT_GW_RET,    0u, 0u, 0u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "flat",    LT_GW_NORET,  1u, 0u, 0u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "flat",    LT_GW_ANY,    2u, 0u, 0u, LT_G_GFX1100,  LT_G_GFX1151 },
    { "global",  LT_GW_RET,    0u, 0u, 0u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "global",  LT_GW_NORET,  1u, 0u, 0u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "scratch", LT_GW_RET,    0u, 0u, 0u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "scratch", LT_GW_NORET,  1u, 0u, 0u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "mubuf",   LT_GW_RET,    0u, 0u, 0u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "mubuf",   LT_GW_NORET,  1u, 0u, 0u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "flat",    LT_GW_RET,    4u, 0u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "flat",    LT_GW_NORET,  5u, 0u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "flat",    LT_GW_ANY,    8u, 0u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "global",  LT_GW_RET,    4u, 0u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "global",  LT_GW_NORET,  5u, 0u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "scratch", LT_GW_RET,    4u, 0u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "scratch", LT_GW_NORET,  5u, 0u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
};

const uint32_t lt_gcn_feedn =
    (uint32_t)(sizeof lt_gcn_feed / sizeof lt_gcn_feed[0]);

const lt_gwait_t lt_gcn_wait[] = {
    { "s_waitcnt",               0u,  0u,  3u,  14u,  15u, 0u, LT_G_GFX900,   LT_G_GFX1030 },
    { "s_waitcnt",               3u,  4u,  6u, 255u, 255u, 0u, LT_G_GFX900,   LT_G_GFX1030 },
    { "s_waitcnt",               2u,  8u, 11u, 255u, 255u, 0u, LT_G_GFX900,   LT_G_GFX942 },
    { "s_waitcnt",               2u,  8u, 13u, 255u, 255u, 0u, LT_G_GFX1030,  LT_G_GFX1030 },
    { "s_waitcnt",               0u, 10u, 15u, 255u, 255u, 0u, LT_G_GFX1100,  LT_G_GFX1151 },
    { "s_waitcnt",               3u,  0u,  2u, 255u, 255u, 0u, LT_G_GFX1100,  LT_G_GFX1151 },
    { "s_waitcnt",               2u,  4u,  9u, 255u, 255u, 0u, LT_G_GFX1100,  LT_G_GFX1151 },
    { "s_waitcnt_vmcnt",         0u,  0u,  5u, 255u, 255u, 1u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "s_waitcnt_vscnt",         1u,  0u,  5u, 255u, 255u, 1u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "s_waitcnt_lgkmcnt",       2u,  0u,  5u, 255u, 255u, 1u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "s_waitcnt_expcnt",        3u,  0u,  2u, 255u, 255u, 1u, LT_G_GFX1030,  LT_G_GFX1151 },
    { "s_wait_loadcnt",          4u,  0u,  5u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "s_wait_storecnt",         5u,  0u,  5u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "s_wait_samplecnt",        6u,  0u,  5u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "s_wait_bvhcnt",           7u,  0u,  2u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "s_wait_dscnt",            8u,  0u,  5u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "s_wait_kmcnt",            9u,  0u,  4u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "s_wait_expcnt",           3u,  0u,  2u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "s_wait_loadcnt_dscnt",    4u,  8u, 15u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "s_wait_loadcnt_dscnt",    8u,  0u,  7u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "s_wait_storecnt_dscnt",   5u,  8u, 15u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
    { "s_wait_storecnt_dscnt",   8u,  0u,  7u, 255u, 255u, 0u, LT_G_GFX1200,  LT_G_GFX1200 },
};

const uint32_t lt_gcn_waitn =
    (uint32_t)(sizeof lt_gcn_wait / sizeof lt_gcn_wait[0]);
