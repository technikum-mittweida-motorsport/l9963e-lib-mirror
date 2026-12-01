/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_conv.h
 * @brief Conversion between register codes and physical values (integer only).
 *
 * Resolutions (DS13636 Rev 12):
 * | Quantity                    | LSB              | Source        |
 * |-----------------------------|------------------|---------------|
 * | cell voltage, VTREF, GPIO abs | 89 uV          | Tables 39, 48 |
 * | sum of cells (20 bit)       | 89 uV            | Table 40      |
 * | VBATT divider               | 1.33 mV          | Table 40      |
 * | GPIO ratiometric            | 2^-16 of VTREF   | Table 48      |
 * | ISENSE (18 bit, 2's compl.) | 1.33 uV          | Table 41      |
 * | chip temperature            | Tj = 1.3828 * code + 99.733 degC | eq. (10) |
 * | cell OV/UV/bal-UV threshold | 22.784 mV (8 bit) | Table 39     |
 * | stack OV/UV threshold       | 364.544 mV (8 bit)| Table 40     |
 * | GPIO OT/UT threshold        | 11.392 mV / 2^-9 (9 bit) | Table 48 |
 * | GPIO fast-charge OT delta   | 22.784 mV / 2^-8 (8 bit) | Table 48 |
 * | OVC threshold normal        | 1.33 uV (18 bit) | Table 41      |
 * | OVC threshold sleep         | 340.48 uV (5 bit)| Table 41      |
 * | timed balancing             | 4 s (fine) / 512 s (coarse), 7 bit | Table 43 |
 *
 * Physical -> code functions round to the nearest code and saturate; use the
 * code -> physical function to see the value actually programmed.
 */
#ifndef L9963E_CONV_H
#define L9963E_CONV_H

#include "l9963e_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- measurements: code -> physical ---------------------------------------- */

/** Cell / VTREF / absolute GPIO code (16 bit) to microvolt. */
uint32_t l9963e_conv_cell_uv(uint16_t code);
/** Sum-of-cells code (20 bit) to microvolt. */
uint32_t l9963e_conv_vsum_uv(uint32_t code20);
/** VBATT_DIV code (16 bit) to microvolt. */
uint32_t l9963e_conv_vbattdiv_uv(uint16_t code);
/** Ratiometric GPIO code to 1/10000 of VTREF (0..9999). */
uint16_t l9963e_conv_gpio_ratio_x10000(uint16_t code);
/** Sign-extend an 18-bit two's complement value. */
int32_t l9963e_conv_sign18(uint32_t code18);
/** ISENSE code (18 bit, 2's complement) to nanovolt across the shunt. */
int32_t l9963e_conv_isense_nv(uint32_t code18);
/** ISENSE code to milliampere for a shunt of @p shunt_uohm micro-ohm (0 -> 0). */
int32_t l9963e_conv_current_ma(uint32_t code18, uint32_t shunt_uohm);
/** TempChip code (8 bit, 2's complement) to milli-degree Celsius. */
int32_t l9963e_conv_tempchip_mdegc(uint8_t code);
/**
 * Coulomb counter: average shunt voltage in nanovolt over @p samples samples.
 * @p acc is the 32-bit accumulator (CoulombCounter_msb << 16 | _lsb), 2's complement.
 * Returns 0 if samples == 0.
 */
int32_t l9963e_conv_cc_avg_nv(uint32_t acc, uint16_t samples);
/** Charge in micro-coulomb represented by accumulator @p acc (DeltaT = 328.25 us per sample). */
int64_t l9963e_conv_cc_charge_uc(uint32_t acc, uint32_t shunt_uohm);

/* ---- thresholds: physical -> code and back ------------------------------- */

/** Cell OV/UV/bal-UV threshold, mV -> 8-bit code (22.784 mV / LSB). */
uint8_t l9963e_conv_vcell_thr_code(uint16_t mv);
uint16_t l9963e_conv_vcell_thr_mv(uint8_t code);
/** Stack threshold, mV -> 8-bit code (364.544 mV / LSB). */
uint8_t l9963e_conv_vsum_thr_code(uint32_t mv);
uint32_t l9963e_conv_vsum_thr_mv(uint8_t code);
/** GPIO OT/UT threshold, absolute mV -> 9-bit code (11.392 mV / LSB). */
uint16_t l9963e_conv_gpio_thr_code_abs(uint16_t mv);
/** GPIO OT/UT threshold, ratio x10000 -> 9-bit code (2^-9 / LSB). */
uint16_t l9963e_conv_gpio_thr_code_ratio(uint16_t ratio_x10000);
/** GPIO fast-charge OT delta, absolute mV -> 8-bit code (22.784 mV). */
uint8_t l9963e_conv_fastchg_code_abs(uint16_t mv);
/** GPIO fast-charge OT delta, ratio x10000 -> 8-bit code (2^-8). */
uint8_t l9963e_conv_fastchg_code_ratio(uint16_t ratio_x10000);
/** Over-current threshold in Normal state, mA -> 18-bit code; 0 mA = maximum. */
uint32_t l9963e_conv_ovc_norm_code(uint32_t ma, uint32_t shunt_uohm);
/** Over-current threshold in cyclic wake-up, mA -> 5-bit code; 0 mA = maximum. */
uint8_t l9963e_conv_ovc_sleep_code(uint32_t ma, uint32_t shunt_uohm);
/** Timed-balancing duration in seconds -> 7-bit code, rounded UP (never shorter than asked). */
uint8_t l9963e_conv_bal_time_code(uint32_t seconds, bool fine);
/** Timed-balancing code -> seconds. */
uint32_t l9963e_conv_bal_time_s(uint8_t code, bool fine);

/** Recommended wait after a conversion start (TDATA_READY, DS Table 38) in us for filter code 0..7. */
uint32_t l9963e_conv_data_ready_us(uint8_t filter);
/** Minimum time between two conversion starts (TSAMPLE_MIN, DS Table 38) in us. */
uint32_t l9963e_conv_sample_min_us(uint8_t filter);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_CONV_H */
