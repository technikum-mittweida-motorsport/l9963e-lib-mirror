/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_config.c
 * @brief Configuration defaults and validation.
 */
#include <string.h>

#include "l9963e/l9963e_config.h"

void l9963e_config_default(l9963e_config_t *cfg)
{
    uint8_t i;

    L9963E_ASSERT(cfg != NULL);
    (void)memset(cfg, 0, sizeof(*cfg));

    cfg->chain.n_devices = 1u;
    cfg->chain.iso_freq = L9963E_ISO_SLOW;
    cfg->chain.iso_amplitude = 0u;
    cfg->chain.dual_ring = false;
    cfg->chain.ring_failover = true;
    cfg->chain.lock_isofreq = false;
    cfg->chain.comm_timeout = L9963E_COMM_TIMEOUT_2048MS;
    cfg->chain.comm_timeout_disable = false;
    cfg->chain.wire_length_cm = 50u;
    cfg->chain.wire_eps_r_x100 = 400u;
    cfg->chain.reset_on_init = true;
    cfg->chain.rolling_counter = true;

    cfg->timing.inter_frame_us = 0u;
    cfg->timing.safety_permille = (uint16_t)L9963E_TIMING_SAFETY_DEFAULT;
    cfg->timing.burst_wait_us = 0u;
    cfg->timing.wakeup_us = 2000u; /* TWAKEUP, DS Table 11 */
    cfg->timing.retries = 2u;
    cfg->timing.startup_timeout_ms = 2000u;

    cfg->fault_line.faulth_enable = false;
    cfg->fault_line.heartbeat_enable = false;
    cfg->fault_line.heartbeat = L9963E_HEARTBEAT_4MS;

    cfg->cells.enable_mask = 0x3FFFu;

    cfg->adc.filter_on_demand = L9963E_ADC_FILTER_1_16MS;
    cfg->adc.filter_cyclic = L9963E_ADC_FILTER_1_16MS;
    cfg->adc.filter_sleep = L9963E_ADC_FILTER_290US;
    cfg->adc.cyclic_enable = false;
    cfg->adc.cyclic_continuous = false;
    cfg->adc.cyclic_update = true;
    cfg->adc.tcycle = L9963E_TCYCLE_100MS;
    cfg->adc.tcycle_sleep = L9963E_TCYCLE_1_6S;
    cfg->adc.ncycle_gpio = L9963E_NCYCLE_EVERY_1;
    cfg->adc.ncycle_hwsc = L9963E_NCYCLE_OFF;
    cfg->adc.ncycle_gpio_term = L9963E_NCYCLE_OFF;
    cfg->adc.ncycle_cell_term = L9963E_NCYCLE_OFF;
    cfg->adc.ncycle_bal_term = L9963E_NCYCLE_OFF;
    cfg->adc.t_cell_set = L9963E_TCELL_SET_0;
    cfg->adc.bal_auto_pause = false;
    cfg->adc.bal_timer_auto_pause = false;
    cfg->adc.adc_swap = false;
    cfg->adc.adc_cross_check = false;
    cfg->adc.vtref = L9963E_VTREF_ON;

    /* thresholds "out of the way": the application MUST set real limits */
    cfg->vcell.ov_mv = 5000u;
    cfg->vcell.uv_mv = 0u;
    cfg->vcell.bal_uv_mv = 0u;
    cfg->vcell.bal_uv_mask = 0u;
    cfg->vsum.ov_mv = 92000u;
    cfg->vsum.uv_mv = 0u;

    for (i = 0u; i < L9963E_GPIOS; i++) {
        cfg->gpio.pin[i].mode = L9963E_GPIO_ANALOG_RATIO;
        cfg->gpio.pin[i].ut_limit = 10000u; /* never: voltage cannot exceed VTREF */
        cfg->gpio.pin[i].ot_limit = 0u;     /* never: voltage cannot go below 0 */
        cfg->gpio.pin[i].mask_ot_ut = false;
        cfg->gpio.pin[i].mask_fastchg_ot = true;
        cfg->gpio.pin[i].output_high = false;
    }
    cfg->gpio.gpio7_wakeup = false;
    cfg->gpio.fastchg_ot_delta = 0u;

    cfg->current.shunt_uohm = 100u; /* 0.1 mOhm, DS typical application */
    cfg->current.coulomb_counter_enable = false;
    cfg->current.ovc_normal_ma = 0u;
    cfg->current.ovc_sleep_ma = 0u;
    cfg->current.ovc_normal_mask = false;
    cfg->current.ovc_sleep_mask = false;

    cfg->balancing.mode = L9963E_BAL_MANUAL;
    cfg->balancing.timer_fine = true;
    cfg->balancing.silent_balancing = false;

    cfg->safety.clock_monitor = false;
    cfg->safety.faultmask2_extra = 0u;
}

static l9963e_status_t fail(l9963e_config_error_t *err, const char *field, const char *reason)
{
    if (err != NULL) {
        err->field = field;
        err->reason = reason;
    }
    return L9963E_ERR_CONFIG;
}

static uint8_t popcount16(uint16_t v)
{
    uint8_t n = 0u;
    uint16_t rest = v;
    while (rest != 0u) {
        n = (uint8_t)(n + (uint8_t)(rest & 1u));
        rest = (uint16_t)(rest >> 1);
    }
    return n;
}

static l9963e_status_t validate_gpio(const l9963e_config_t *cfg, l9963e_config_error_t *err)
{
    uint8_t i;
    for (i = 0u; i < L9963E_GPIOS; i++) {
        const l9963e_gpio_config_t *g = &cfg->gpio.pin[i];
        if ((uint32_t)g->mode > (uint32_t)L9963E_GPIO_DIGITAL_OUT) {
            return fail(err, "gpio.pin[].mode", "unknown GPIO mode");
        }
        if (g->mode == L9963E_GPIO_ANALOG_RATIO) {
            if ((g->ut_limit > 10000u) || (g->ot_limit > 10000u)) {
                return fail(err, "gpio.pin[].ut_limit/ot_limit", "ratiometric limits are 0..10000 (x 1/10000 VTREF)");
            }
        } else if (g->mode == L9963E_GPIO_ANALOG_ABS) {
            if ((g->ut_limit > 5821u) || (g->ot_limit > 5821u)) {
                return fail(err, "gpio.pin[].ut_limit/ot_limit", "absolute limits are 0..5821 mV (9 bit x 11.392 mV)");
            }
        } else {
            /* digital: limits unused */
        }
        if (((g->mode == L9963E_GPIO_ANALOG_RATIO) || (g->mode == L9963E_GPIO_ANALOG_ABS)) &&
            (g->ot_limit > g->ut_limit)) {
            return fail(err, "gpio.pin[].ot_limit",
                        "OT limit (low voltage = hot NTC) must not be above the UT limit (high voltage = cold NTC)");
        }
    }
    if (cfg->gpio.gpio7_wakeup && (cfg->gpio.pin[4].mode != L9963E_GPIO_DIGITAL_IN)) {
        return fail(err, "gpio.gpio7_wakeup", "GPIO7 must be DIGITAL_IN to be a wake-up source (DS 4.9.4)");
    }
    return L9963E_OK;
}

l9963e_status_t l9963e_config_validate(const l9963e_config_t *cfg, l9963e_config_error_t *err)
{
    if (cfg == NULL) {
        return fail(err, "cfg", "NULL pointer");
    }
    if ((cfg->chain.n_devices < 1u) || (cfg->chain.n_devices > L9963E_MAX_DEVICES)) {
        return fail(err, "chain.n_devices", "must be 1..L9963E_MAX_DEVICES");
    }
    if ((cfg->chain.iso_freq != L9963E_ISO_SLOW) && (cfg->chain.iso_freq != L9963E_ISO_FAST)) {
        return fail(err, "chain.iso_freq", "use L9963E_ISO_SLOW or L9963E_ISO_FAST");
    }
    if (cfg->chain.iso_amplitude > 3u) {
        return fail(err, "chain.iso_amplitude", "out_res_tx_iso is 0..3");
    }
    if ((uint32_t)cfg->chain.comm_timeout > 3u) {
        return fail(err, "chain.comm_timeout", "unknown value");
    }
    if (cfg->chain.wire_eps_r_x100 < 100u) {
        return fail(err, "chain.wire_eps_r_x100", "relative permittivity must be >= 1.00 (100)");
    }
    if ((cfg->timing.safety_permille != 0u) && (cfg->timing.safety_permille < 1000u)) {
        return fail(err, "timing.safety_permille", "safety factor below 1.0 violates DS equation (20)");
    }
    if ((uint32_t)cfg->fault_line.heartbeat > 3u) {
        return fail(err, "fault_line.heartbeat", "unknown value");
    }
    if ((cfg->cells.enable_mask & ~0x3FFFu) != 0u) {
        return fail(err, "cells.enable_mask", "only bits 0..13 (cells 1..14) exist");
    }
    if (popcount16(cfg->cells.enable_mask) < 4u) {
        return fail(err, "cells.enable_mask", "L9963E needs at least 4 enabled cells (DS 1)");
    }
    if (((uint32_t)cfg->adc.filter_on_demand > 7u) || ((uint32_t)cfg->adc.filter_cyclic > 7u)) {
        return fail(err, "adc.filter_*", "filter code is 0..7");
    }
    if ((uint32_t)cfg->adc.filter_sleep > 3u) {
        return fail(err, "adc.filter_sleep", "only the first 4 filter values are allowed in cyclic wake-up (DS 4.4)");
    }
    if (((uint32_t)cfg->adc.tcycle > 7u) || ((uint32_t)cfg->adc.tcycle_sleep > 7u)) {
        return fail(err, "adc.tcycle*", "TCYCLE code is 0..7");
    }
    if (((uint32_t)cfg->adc.ncycle_gpio > 7u) || ((uint32_t)cfg->adc.ncycle_hwsc > 7u) ||
        ((uint32_t)cfg->adc.ncycle_gpio_term > 7u) || ((uint32_t)cfg->adc.ncycle_cell_term > 7u) ||
        ((uint32_t)cfg->adc.ncycle_bal_term > 7u)) {
        return fail(err, "adc.ncycle_*", "NCYCLE code is 0..7");
    }
    if ((uint32_t)cfg->adc.t_cell_set > 3u) {
        return fail(err, "adc.t_cell_set", "unknown value");
    }
    if ((uint32_t)cfg->adc.vtref > (uint32_t)L9963E_VTREF_DYNAMIC) {
        return fail(err, "adc.vtref", "unknown value");
    }
    if ((cfg->vcell.ov_mv > 5809u) || (cfg->vcell.uv_mv > 5809u) || (cfg->vcell.bal_uv_mv > 5809u)) {
        return fail(err, "vcell.*_mv", "cell thresholds are 0..5809 mV (8 bit x 22.784 mV)");
    }
    if ((cfg->vcell.ov_mv != 0u) && (cfg->vcell.uv_mv >= cfg->vcell.ov_mv)) {
        return fail(err, "vcell.uv_mv", "under-voltage limit must be below the over-voltage limit");
    }
    if ((cfg->vcell.bal_uv_mask & ~0x3FFFu) != 0u) {
        return fail(err, "vcell.bal_uv_mask", "only bits 0..13 exist");
    }
    if ((cfg->vsum.ov_mv > 92959u) || (cfg->vsum.uv_mv > 92959u)) {
        return fail(err, "vsum.*_mv", "stack thresholds are 0..92959 mV (8 bit x 364.544 mV)");
    }
    if ((cfg->vsum.ov_mv != 0u) && (cfg->vsum.uv_mv >= cfg->vsum.ov_mv)) {
        return fail(err, "vsum.uv_mv", "under-voltage limit must be below the over-voltage limit");
    }
    if (validate_gpio(cfg, err) != L9963E_OK) {
        return L9963E_ERR_CONFIG;
    }
    if ((cfg->current.shunt_uohm == 0u) &&
        (cfg->current.coulomb_counter_enable || (cfg->current.ovc_normal_ma != 0u) ||
         (cfg->current.ovc_sleep_ma != 0u))) {
        return fail(err, "current.shunt_uohm", "shunt resistance needed for current functions");
    }
    if ((cfg->balancing.mode != L9963E_BAL_MANUAL) && (cfg->balancing.mode != L9963E_BAL_TIMED)) {
        return fail(err, "balancing.mode", "use L9963E_BAL_MANUAL or L9963E_BAL_TIMED");
    }
    if (cfg->balancing.silent_balancing && (cfg->balancing.mode != L9963E_BAL_TIMED)) {
        return fail(err, "balancing.silent_balancing", "silent balancing only works with timed balancing (DS 4.7.4)");
    }
    return L9963E_OK;
}
