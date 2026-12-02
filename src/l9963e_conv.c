/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_conv.c
 * @brief Integer conversions between register codes and physical values.
 */
#include "l9963e/l9963e_conv.h"

#define CELL_LSB_UV (89u)          /* Table 39 */
#define VBATTDIV_LSB_NUM (133u)    /* 1.33 mV = 133/100 mV = 1330 uV */
#define ISENSE_LSB_NV (1330)        /* 1.33 uV */
#define VCELL_THR_LSB_UV (22784u)  /* 22.784 mV */
#define VSUM_THR_LSB_UV (364544u)  /* 364.544 mV */
#define GPIO_THR_LSB_UV (11392u)   /* 11.392 mV */
#define FASTCHG_LSB_UV (22784u)    /* 22.784 mV */
#define OVC_SLEEP_LSB_NV (340480u) /* 340.48 uV */
#define CC_SAMPLE_NS (328250uLL)    /* TCYCLEADC_CUR = 328.25 us */

static uint32_t div_round(uint32_t num, uint32_t den)
{
    return (num + (den / 2u)) / den;
}

static uint32_t sat(uint32_t v, uint32_t max)
{
    return (v > max) ? max : v;
}

uint32_t l9963e_conv_cell_uv(uint16_t code)
{
    return (uint32_t)code * CELL_LSB_UV;
}

uint32_t l9963e_conv_vsum_uv(uint32_t code20)
{
    return (code20 & 0xFFFFFu) * CELL_LSB_UV;
}

uint32_t l9963e_conv_vbattdiv_uv(uint16_t code)
{
    return ((uint32_t)code * VBATTDIV_LSB_NUM * 10u);
}

uint16_t l9963e_conv_gpio_ratio_x10000(uint16_t code)
{
    return (uint16_t)(((uint32_t)code * 10000u) >> 16);
}

int32_t l9963e_conv_sign18(uint32_t code18)
{
    const uint32_t v = code18 & 0x3FFFFu;
    return ((v & 0x20000u) != 0u) ? ((int32_t)v - 0x40000) : (int32_t)v;
}

int32_t l9963e_conv_isense_nv(uint32_t code18)
{
    return l9963e_conv_sign18(code18) * ISENSE_LSB_NV;
}

int32_t l9963e_conv_current_ma(uint32_t code18, uint32_t shunt_uohm)
{
    if (shunt_uohm == 0u) {
        return 0;
    }
    /* nV / uOhm = mA */
    return (int32_t)((int64_t)l9963e_conv_isense_nv(code18) / (int64_t)shunt_uohm);
}

int32_t l9963e_conv_tempchip_mdegc(uint8_t code)
{
    const int32_t c = (code >= 128u) ? ((int32_t)code - 256) : (int32_t)code;
    /* 1.3828 degC = 13828 / 10 mdegC */
    return ((c * 13828) / 10) + 99733;
}

int32_t l9963e_conv_cc_avg_nv(uint32_t acc, uint16_t samples)
{
    if (samples == 0u) {
        return 0;
    }
    return (int32_t)(((int64_t)(int32_t)acc * ISENSE_LSB_NV) / (int64_t)samples);
}

int64_t l9963e_conv_cc_charge_uc(uint32_t acc, uint32_t shunt_uohm)
{
    /* Q = dT * sum(V) / R = 328.25us * acc * 1.33uV / R[uOhm] ; in uC:
     * (acc * 1330 nV / R uOhm) = mA per sample ; * 328.25 us = mA*us = nC -> / 1000 = uC */
    int64_t sum_ma_x;
    if (shunt_uohm == 0u) {
        return 0;
    }
    sum_ma_x = ((int64_t)(int32_t)acc * (int64_t)ISENSE_LSB_NV * (int64_t)CC_SAMPLE_NS) / (int64_t)shunt_uohm;
    /* sum_ma_x = mA * ns = pC -> uC: / 1e6 */
    return sum_ma_x / 1000000LL;
}

uint8_t l9963e_conv_vcell_thr_code(uint16_t mv)
{
    return (uint8_t)sat(div_round((uint32_t)mv * 1000u, VCELL_THR_LSB_UV), 255u);
}

uint16_t l9963e_conv_vcell_thr_mv(uint8_t code)
{
    return (uint16_t)div_round((uint32_t)code * VCELL_THR_LSB_UV, 1000u);
}

uint8_t l9963e_conv_vsum_thr_code(uint32_t mv)
{
    const uint64_t uv = (uint64_t)mv * 1000uLL;
    const uint64_t code = (uv + (VSUM_THR_LSB_UV / 2u)) / VSUM_THR_LSB_UV;
    return (uint8_t)((code > 255uLL) ? 255u : (uint32_t)code);
}

uint32_t l9963e_conv_vsum_thr_mv(uint8_t code)
{
    return div_round((uint32_t)code * VSUM_THR_LSB_UV, 1000u);
}

uint16_t l9963e_conv_gpio_thr_code_abs(uint16_t mv)
{
    return (uint16_t)sat(div_round((uint32_t)mv * 1000u, GPIO_THR_LSB_UV), 511u);
}

uint16_t l9963e_conv_gpio_thr_code_ratio(uint16_t ratio_x10000)
{
    return (uint16_t)sat(div_round((uint32_t)ratio_x10000 * 512u, 10000u), 511u);
}

uint8_t l9963e_conv_fastchg_code_abs(uint16_t mv)
{
    return (uint8_t)sat(div_round((uint32_t)mv * 1000u, FASTCHG_LSB_UV), 255u);
}

uint8_t l9963e_conv_fastchg_code_ratio(uint16_t ratio_x10000)
{
    return (uint8_t)sat(div_round((uint32_t)ratio_x10000 * 256u, 10000u), 255u);
}

uint32_t l9963e_conv_ovc_norm_code(uint32_t ma, uint32_t shunt_uohm)
{
    uint64_t nv;
    uint64_t code;
    if ((ma == 0u) || (shunt_uohm == 0u)) {
        return 0x1FFFFu; /* maximum positive threshold (175 mV) */
    }
    nv = (uint64_t)ma * (uint64_t)shunt_uohm;
    code = (nv + ((uint64_t)ISENSE_LSB_NV / 2u)) / (uint64_t)ISENSE_LSB_NV;
    return (code > 0x1FFFFuLL) ? 0x1FFFFu : (uint32_t)code;
}

uint8_t l9963e_conv_ovc_sleep_code(uint32_t ma, uint32_t shunt_uohm)
{
    uint64_t nv;
    uint64_t code;
    if ((ma == 0u) || (shunt_uohm == 0u)) {
        return 31u;
    }
    nv = (uint64_t)ma * (uint64_t)shunt_uohm;
    code = (nv + (OVC_SLEEP_LSB_NV / 2u)) / OVC_SLEEP_LSB_NV;
    return (uint8_t)((code > 31uLL) ? 31u : (uint32_t)code);
}

uint8_t l9963e_conv_bal_time_code(uint32_t seconds, bool fine)
{
    uint32_t step = 512u;
    uint32_t code;
    if (fine) {
        step = 4u;
    }
    code = (seconds + step - 1u) / step;
    return (uint8_t)sat(code, 127u);
}

uint32_t l9963e_conv_bal_time_s(uint8_t code, bool fine)
{
    uint32_t step = 512u;
    if (fine) {
        step = 4u;
    }
    return ((uint32_t)code & 0x7Fu) * step;
}

uint32_t l9963e_conv_data_ready_us(uint8_t filter)
{
    /* DS Table 38 */
    static const uint32_t s_data_ready_us[8] = { 380u, 1340u, 2610u, 10270u, 20480u, 40890u, 81720u, 163400u };
    return s_data_ready_us[filter & 7u];
}

uint32_t l9963e_conv_sample_min_us(uint8_t filter)
{
    /* DS Table 38 */
    static const uint32_t s_sample_min_us[8] = { 760u, 2680u, 5220u, 20540u, 40960u, 81780u, 163440u, 326800u };
    return s_sample_min_us[filter & 7u];
}
