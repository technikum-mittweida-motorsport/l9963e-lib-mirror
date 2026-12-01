/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_meas.h
 * @brief Voltage conversion routine and measurement read-out (DS §4.4-4.6, §4.12).
 *
 * Typical cycle:
 * @code
 *   l9963e_conv_opts_t o = { true, false, false, false, false }; // with GPIOs (NTCs)
 *   l9963e_meas_start(&h, 0u, &o);            // 0 = all devices at once (broadcast)
 *   wait l9963e_meas_wait_us(&h) or call l9963e_meas_poll()
 *   l9963e_meas_read_cells(&h, dev, &cells);  // burst 0x78, one transaction per device
 *   l9963e_meas_read_gpios(&h, dev, &gpios);  // register reads (does not touch the coulomb counter)
 * @endcode
 */
#ifndef L9963E_MEAS_H
#define L9963E_MEAS_H

#include "l9963e_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Optional steps of an on-demand conversion (ADCV_CONV write-only bits). */
typedef struct {
    bool gpio;      /**< GPIO_CONV: convert GPIO3..9 (NTCs) and VTREF */
    bool gpio_open; /**< GPIO_TERM_CONV: GPIO open check */
    bool cell_open; /**< CELL_TERM_CONV: cell open check (or ADC cross check, see cfg.adc.adc_cross_check) */
    bool bal_open;  /**< BAL_TERM_CONV: balancing path open check */
    bool hwsc;      /**< HWSC: hardware self check of comparators/ADC */
} l9963e_conv_opts_t;

/** Cell measurement of one device (burst 0x78, DS Table 24). */
typedef struct {
    uint16_t raw[L9963E_CELLS]; /**< ADC codes, 89 uV per LSB */
    uint32_t uv[L9963E_CELLS];  /**< cell voltages in microvolt */
    uint16_t ready;             /**< bit n: cell n+1 has fresh data (d_rdy) */
    uint16_t enabled;           /**< bit n: cell n+1 enabled (VCELLx_EN) */
    uint32_t vsum_uv;           /**< sum of cells (digital), microvolt */
    bool vsum_ready;
    uint32_t vbatt_uv;          /**< VBAT pin through the divider (analog), microvolt */
    bool vbatt_ready;
    uint32_t current_raw;       /**< CUR_INST_calib, 18 bit two's complement */
    int32_t current_ma;         /**< converted with cfg.current.shunt_uohm */
    bool soc;                   /**< conversion running (SOC readback) */
    bool ovr_latch;             /**< configuration override happened (fault validation) */
    bool cyclic_enabled;
    bool duty_on;
    bool vsum_ov;
    bool vsum_uv_flag;
    bool bal_timer_fine;
    uint8_t bal_timer;          /**< TimedBalTimer */
    bool bal_on;
    bool eof_bal;
} l9963e_cells_t;

/** GPIO / VTREF / chip temperature of one device (register reads). */
typedef struct {
    uint16_t raw[L9963E_GPIOS];   /**< GPIO3..9 codes */
    uint32_t value[L9963E_GPIOS]; /**< microvolt (ANALOG_ABS) or 1/10000 of VTREF (ANALOG_RATIO) */
    bool ratiometric[L9963E_GPIOS];
    uint8_t ready;                /**< bit n: GPIO n+3 fresh */
    uint16_t vtref_raw;
    uint32_t vtref_uv;
    bool vtref_ready;
    int32_t chip_temp_mdegc;      /**< die temperature, milli-degC */
    bool chip_overtemp;           /**< OTchip latch (cleared by reading) */
} l9963e_gpios_t;

/** Everything of burst 0x7B (DS Table 26). NOTE: the burst RESETS the coulomb counter. */
typedef struct {
    bool cc_enabled;
    bool cc_overflow;
    uint16_t cc_samples;          /**< CoulombCntTime */
    uint32_t cc_acc;              /**< accumulator msb:lsb, two's complement */
    int64_t cc_charge_uc;         /**< charge since the last 0x7B burst, micro-coulomb */
    int32_t cc_avg_ma;            /**< average current over the counted samples */
    bool sense_plus_open;
    bool sense_minus_open;
    bool ovc_sleep;
    bool ovc_norm;
    int32_t current_sync_ma;      /**< CUR_INST_synch: sample synchronous to the last conversion */
    int32_t current_ma;           /**< CUR_INST_calib: latest sample */
    l9963e_gpios_t gpio;          /**< GPIO values, VTREF and chip temperature */
    uint8_t gpio_ot;              /**< bit n: GPIO n+3 over-temperature */
    uint8_t gpio_ut;              /**< bit n: GPIO n+3 under-temperature */
    bool trim_ok;                 /**< TrimmCalOk */
    bool bal_on;
    bool eof_bal;
} l9963e_aux_t;

/**
 * @brief Start an on-demand conversion (SOC).
 * @param dev 1..n, or 0 for all devices with one broadcast frame
 * @param opts optional steps, NULL = cells only
 * @retval L9963E_ERR_STATE cyclic conversions are enabled (DS 4.12.2: not combinable)
 */
l9963e_status_t l9963e_meas_start(l9963e_t *h, uint8_t dev, const l9963e_conv_opts_t *opts);

/** Recommended wait between start and read (TDATA_READY + current sync + settling) in us. */
uint32_t l9963e_meas_wait_us(const l9963e_t *h);

/**
 * @brief Check whether a conversion is still running.
 * @param dev 1..n, or 0 = any device
 * @param[out] busy true while SOC/DUTY_ON is set
 */
l9963e_status_t l9963e_meas_poll(l9963e_t *h, uint8_t dev, bool *busy);

/** Blocking helper: wait the recommended time, then poll until done (max. 4 x the wait). */
l9963e_status_t l9963e_meas_wait(l9963e_t *h, uint8_t dev);

/** Read cell voltages, sums, current and balancing status of one device (burst 0x78). */
l9963e_status_t l9963e_meas_read_cells(l9963e_t *h, uint8_t dev, l9963e_cells_t *out);

/** Read GPIO measurements, VTREF and chip temperature (pipelined register reads). */
l9963e_status_t l9963e_meas_read_gpios(l9963e_t *h, uint8_t dev, l9963e_gpios_t *out);

/** Read burst 0x7B: coulomb counter (and reset it), currents, GPIOs, VTREF, temperatures. */
l9963e_status_t l9963e_meas_read_aux(l9963e_t *h, uint8_t dev, l9963e_aux_t *out);

/** Convenience: start (cells + GPIOs) on all devices, wait, read cells of @p dev. */
l9963e_status_t l9963e_meas_convert_and_read(l9963e_t *h, uint8_t dev, l9963e_cells_t *out);

/** Decode raw 0x78 burst payloads (exposed for tests and custom transports). */
void l9963e_decode_burst_78(const l9963e_t *h, const uint32_t frames[18], l9963e_cells_t *out);

/** Decode raw 0x7B burst payloads. */
void l9963e_decode_burst_7b(const l9963e_t *h, const uint32_t frames[14], l9963e_aux_t *out);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_MEAS_H */
