/* Generated from spec/ttx/late.spec by gen/ltgen.ml. Do not edit. */

#include "lt_ttx.h"

const lt_tlate_t lt_ttx_late[] = {
    { "SFPADD",      0x0000u, LT_T_WORMHOLE,   LT_T_BLACKHOLE },
    { "SFPADDI",     0x0000u, LT_T_WORMHOLE,   LT_T_BLACKHOLE },
    { "SFPMAD",      0x0000u, LT_T_WORMHOLE,   LT_T_BLACKHOLE },
    { "SFPMUL",      0x0000u, LT_T_WORMHOLE,   LT_T_BLACKHOLE },
    { "SFPMULI",     0x0000u, LT_T_WORMHOLE,   LT_T_BLACKHOLE },
    { "SFPLUT",      0x0000u, LT_T_WORMHOLE,   LT_T_BLACKHOLE },
    { "SFPLUTFP32",  0x0000u, LT_T_WORMHOLE,   LT_T_BLACKHOLE },
    { "SFPMUL24",    0x0000u, LT_T_BLACKHOLE,  LT_T_BLACKHOLE },
    { "SFPSHFT2",    0x001Cu, LT_T_WORMHOLE,   LT_T_WORMHOLE },
};

const uint32_t lt_ttx_laten =
    (uint32_t)(sizeof lt_ttx_late / sizeof lt_ttx_late[0]);

const lt_tspan_t lt_ttx_stall[] = {
    { LT_T_BLACKHOLE,  LT_T_BLACKHOLE },
};

const uint32_t lt_ttx_stalln =
    (uint32_t)(sizeof lt_ttx_stall / sizeof lt_ttx_stall[0]);

const lt_tblind_t lt_ttx_blind[] = {
    { "SFPAND",      15u, 12u, 0x1u, LT_T_BLACKHOLE,  LT_T_BLACKHOLE },
    { "SFPOR",       15u, 12u, 0x1u, LT_T_BLACKHOLE,  LT_T_BLACKHOLE },
    { "SFPIADD",      7u,  4u, 0x0u, LT_T_BLACKHOLE,  LT_T_BLACKHOLE },
};

const uint32_t lt_ttx_blindn =
    (uint32_t)(sizeof lt_ttx_blind / sizeof lt_ttx_blind[0]);

