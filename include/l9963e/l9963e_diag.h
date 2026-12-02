/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_diag.h
 * @brief Diagnostics and safety mechanisms (DS §4.11), NVM (DS §4.10).
 *
 * Reading faults:
 *  - l9963e_diag_read(): one burst (0x7A) with every fault flag of a device;
 *    does NOT clear the latches - ideal for cyclic monitoring.
 *  - l9963e_diag_clear(): reads all latched (clear-on-read) registers once,
 *    which releases the FAULT line after the cause is gone.
 * Active tests (each starts its own conversion, blocking for a few ms):
 *  - l9963e_diag_open_wire(): cell input open / ADC cross check (§4.11.3)
 *  - l9963e_diag_hwsc():      hardware self check of ADC, MUX, comparators (§4.11.6)
 *  - l9963e_diag_pcb_open():  cell wire lost at the PCB connector (§4.11.5)
 *  - l9963e_diag_fault_line(): FAULT line continuity via FaultL_force (§4.3.2)
 *
 * Cell masks: bit n = cell n+1. Open masks: bit n = pin Cn (C0..C14).
 */
#ifndef L9963E_DIAG_H
#define L9963E_DIAG_H

#include "l9963e_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** All fault and status flags of one device (burst 0x7A, DS Table 25). */
typedef struct {
    /* frame 1 */
    bool ovr_latch;
    bool tcycle_ovf;
    bool sense_plus_open;
    bool sense_minus_open;
    bool ot_chip;
    bool vana_ov;
    bool vdig_ov;
    bool vtref_uv;
    bool vtref_ov;
    bool vreg_uv;
    bool vreg_ov;
    bool vcom_ov;
    bool vcom_uv;
    uint8_t wake_source; /**< bit 4 gpio7, 3 spi, 2 isoline, 1 faulth, 0 cyclic */
    /* frame 2 */
    bool loss_agnd;
    bool loss_dgnd;
    bool loss_cgnd;
    bool loss_gndref;
    bool trim_ok;
    bool cc_overflow;
    bool eob_time_error;
    uint8_t gpio_fastchg_ot; /**< bit n = GPIO n+3 */
    /* frames 2-3 */
    uint8_t gpio_open;       /**< bit n = GPIO n+3 */
    bool eeprom_dwnld_done;
    uint16_t bal_open;       /**< bit n = cell n+1 */
    /* frame 4 */
    bool vbat_comp_bist_fail;
    bool vreg_comp_bist_fail;
    bool vcom_comp_bist_fail;
    bool vtref_comp_bist_fail;
    uint16_t bal_short;
    /* frame 5 */
    bool eeprom_crc_err_cal_ff;
    bool hwsc_done;
    bool vbat_open;
    uint16_t cell_open;      /**< bit n = pin Cn (C0..C14) */
    /* frame 6 */
    bool eeprom_crc_err_sect0;
    bool comm_timeout;
    bool eeprom_crc_err_cal_ram;
    bool ram_crc_err;
    uint16_t cell_uv;
    /* frame 7 */
    bool vbatt_wrn_ov;
    bool vbatt_wrn_uv;
    bool vbattcrit_uv;
    bool vsum_uv;
    uint16_t cell_ov;
    /* frame 8 */
    bool bal_on;
    bool eof_bal;
    bool vbattcrit_ov;
    bool vsum_ov;
    uint8_t gpio_ot;
    uint8_t gpio_ut;
    /* frame 9-10 */
    uint8_t gpo_on;          /**< bit n = GPIO n+3 driven high */
    uint16_t cell_bal_uv;
    bool fault_l_line;       /**< FAULTL pin level of this device */
    uint8_t gpo_short;
    uint8_t gpio_bist_fail;
    /* frame 11 */
    bool heartbeat_fault;
    bool faulth_line_fault;
    bool faulth_en;
    bool heartbeat_en;
    uint16_t mux_bist_fail;
    /* frame 12 */
    bool ovc_sleep;
    uint8_t heartbeat_cycle;
    uint8_t bal_comp_hs_fail;
    uint8_t bal_comp_ls_fail;
    /* frame 13 */
    bool ovc_norm;
    bool osc_fail;
    bool clk_mon_en;
    bool clk_mon_init_done;
    uint16_t open_bist_fail;
} l9963e_faults_t;

/** Results of a hardware self check. */
typedef struct {
    bool done;               /**< HWSC_DONE */
    uint16_t mux_fail;       /**< MUX_BIST_FAIL */
    uint32_t comp_fail;      /**< BIST_COMP (comparator BIST, raw) */
    uint16_t open_fail;      /**< OPEN_BIST_FAIL */
    uint8_t gpio_fail;       /**< GPIO_BIST_FAIL */
    bool vtref_fail;         /**< VTREF comparator BIST (DS name VTREF_BIST_FAIL, see errata E3) */
} l9963e_bist_t;

/** NVM / trimming status (Faultmask2, Bal_3). */
typedef struct {
    bool first_powerup_done;
    bool download_done;
    bool download_tried;
    bool trim_ok;
    bool crc_err_sect0;
    bool crc_err_cal_ram;
    bool crc_err_cal_ff;
    bool ram_crc_err;
} l9963e_trim_status_t;

/** Read all fault flags of one device (burst 0x7A, latches stay set). */
l9963e_status_t l9963e_diag_read(l9963e_t *h, uint8_t dev, l9963e_faults_t *f);

/** Decode raw 0x7A payloads (exposed for tests). */
void l9963e_decode_burst_7a(const uint32_t f[13], l9963e_faults_t *o);

/** True if any failure flag is set (status-only flags such as trim_ok are ignored). */
bool l9963e_faults_any(const l9963e_faults_t *f);

/** Clear all latched fault registers of one device (dev 0 = every device). */
l9963e_status_t l9963e_diag_clear(l9963e_t *h, uint8_t dev);

/**
 * @brief Cell open-wire check: on-demand conversion with CELL_TERM_CONV.
 * @param dev 1..n
 * @param[out] open_mask bit n = pin Cn open (or ADC cross-check mismatch if cfg.adc.adc_cross_check)
 */
l9963e_status_t l9963e_diag_open_wire(l9963e_t *h, uint8_t dev, uint16_t *open_mask);

/** Hardware self check (conversion with HWSC) and read of all BIST registers. */
l9963e_status_t l9963e_diag_hwsc(l9963e_t *h, uint8_t dev, l9963e_bist_t *out);

/**
 * @brief PCB open diagnostic (DS §4.11.5): measures each cell with and without the
 *        balancing pull-down current and returns the voltage drop.
 * @param settle_us wait after enabling the current (DS example: 200 us for 10 nF)
 * @param[out] drop_uv per cell: voltage without current minus voltage with current.
 *             A drop above your threshold (DS example 40 mV) means a degraded connection.
 */
l9963e_status_t l9963e_diag_pcb_open(l9963e_t *h, uint8_t dev, uint32_t settle_us, int32_t drop_uv[L9963E_CELLS]);

/**
 * @brief FAULT line continuity test: the top device forces FAULTL high, the
 *        bottom must see it (port FAULT pin, or Fault_L_line_status of device 1).
 * @param[out] ok true if the fault was seen while forced and gone after release
 */
l9963e_status_t l9963e_diag_fault_line(l9963e_t *h, bool *ok);

/** NVM download / trimming status of one device. */
l9963e_status_t l9963e_diag_trim_status(l9963e_t *h, uint8_t dev, l9963e_trim_status_t *s);

/**
 * @brief Re-download trimming and NVM data (DS §4.11.25 / §4.10.1).
 * Blocks about 10 ms (TNVM_OP) plus 8 ms settling (timeout_VCOM_UP_first).
 */
l9963e_status_t l9963e_trimming_retrigger(l9963e_t *h, uint8_t dev);

/** Read the 112-bit user NVM (7 words) and the write counter of one device. */
l9963e_status_t l9963e_nvm_read(l9963e_t *h, uint8_t dev, uint16_t data[7], uint8_t *write_count);

#if L9963E_ENABLE_NVM_WRITE
/**
 * @brief Erase and program the user NVM (DS §4.10.2/4.10.3), then read it back.
 * At most 32 write cycles per device are possible - refused when the counter is used up.
 */
l9963e_status_t l9963e_nvm_write(l9963e_t *h, uint8_t dev, const uint16_t data[7]);
#endif

#ifdef __cplusplus
}
#endif

#endif /* L9963E_DIAG_H */
