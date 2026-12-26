/* Generated from spec/gcn/opmod.spec by gen/ltgen.ml. Do not edit. */
/* Written by something that does not take feedback. */

#include "lt_gcn.h"

const lt_gdpp_t lt_gcn_dpp[] = {
    { LT_GF_DPPCTL,    0x000000u, 0x0000FFu, 0x000000u, LT_LP_QUAD,    0u,             255u },
    { LT_GF_DPPCTL,    0x000101u, 0x00010Fu, 0x000100u, LT_LP_ROWSHL,  0u,             255u },
    { LT_GF_DPPCTL,    0x000111u, 0x00011Fu, 0x000110u, LT_LP_ROWSHR,  0u,             255u },
    { LT_GF_DPPCTL,    0x000121u, 0x00012Fu, 0x000120u, LT_LP_ROWROR,  0u,             255u },
    { LT_GF_DPPCTL,    0x000130u, 0x000130u, 0x000130u, LT_LP_WVSHL,   LT_G_GFX900,    LT_G_GFX942 },
    { LT_GF_DPPCTL,    0x000134u, 0x000134u, 0x000134u, LT_LP_WVROL,   LT_G_GFX900,    LT_G_GFX942 },
    { LT_GF_DPPCTL,    0x000138u, 0x000138u, 0x000138u, LT_LP_WVSHR,   LT_G_GFX900,    LT_G_GFX942 },
    { LT_GF_DPPCTL,    0x00013Cu, 0x00013Cu, 0x00013Cu, LT_LP_WVROR,   LT_G_GFX900,    LT_G_GFX942 },
    { LT_GF_DPPCTL,    0x000140u, 0x000140u, 0x000140u, LT_LP_ROWMIR,  0u,             255u },
    { LT_GF_DPPCTL,    0x000141u, 0x000141u, 0x000141u, LT_LP_HLFMIR,  0u,             255u },
    { LT_GF_DPPCTL,    0x000142u, 0x000142u, 0x000142u, LT_LP_BCAST15, LT_G_GFX900,    LT_G_GFX942 },
    { LT_GF_DPPCTL,    0x000143u, 0x000143u, 0x000143u, LT_LP_BCAST31, LT_G_GFX900,    LT_G_GFX942 },
    { LT_GF_DPPCTL,    0x000150u, 0x00015Fu, 0x000150u, LT_LP_ROWSHAR, LT_G_GFX1010,   LT_G_GFX1200 },
    { LT_GF_DPPCTL,    0x000160u, 0x00016Fu, 0x000160u, LT_LP_ROWXMSK, LT_G_GFX1010,   LT_G_GFX1200 },
    { LT_GF_DPPSEL,    0x000000u, 0xFFFFFFu, 0x000000u, LT_LP_SEL8,    0u,             255u },
};

const uint32_t lt_gcn_dppn =
    (uint32_t)(sizeof lt_gcn_dpp / sizeof lt_gcn_dpp[0]);

const lt_gsel_t lt_gcn_sel[] = {
    { "byte0",   0u,  0u,  8u },
    { "byte1",   1u,  8u,  8u },
    { "byte2",   2u, 16u,  8u },
    { "byte3",   3u, 24u,  8u },
    { "word0",   4u,  0u, 16u },
    { "word1",   5u, 16u, 16u },
    { "dword",   6u,  0u, 32u },
};

const uint32_t lt_gcn_seln =
    (uint32_t)(sizeof lt_gcn_sel / sizeof lt_gcn_sel[0]);

const char *const lt_gcn_dsrc = "llvm-mc";
