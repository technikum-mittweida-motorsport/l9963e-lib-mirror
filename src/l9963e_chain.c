/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_chain.c
 * @brief Chain start-up, configuration, link speed, sleep and reset.
 */
#include "l9963e_internal.h"
#include "l9963e/l9963e_chain.h"
#include "l9963e/l9963e_conv.h"
#include "l9963e/l9963e_ring.h"

enum {
    SU_BEGIN = 0,
    SU_PROBE,
    SU_RESET_WAIT,
    SU_WAKE,
    SU_WAIT_WAKE,
    SU_ADDRESS,
    SU_FINALIZE
};

#define WAKE_DUMMY_DEV (2u) /* DS Figure 7: "READ command with chip_ID = 0x2" */
#define HB_OFF_WAIT_US (4000u) /* THB_CYCLE_000, DS 4.3.2 */

/* ---- register values derived from the configuration ---------------------- */

static uint32_t devgen_value(const l9963e_t *h, uint8_t dev, l9963e_iso_freq_t f)
{
    const l9963e_config_t *c = &h->cfg;
    const bool top = (dev == c->chain.n_devices);
    uint32_t v = 0u;
    v |= L9963E_FIELD_VAL(L9963E_DEV_GEN_CFG_CHIP_ID, dev);
    v |= L9963E_FIELD_VAL(L9963E_DEV_GEN_CFG_ISOTX_EN_H, (!top || c->chain.dual_ring) ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_DEV_GEN_CFG_OUT_RES_TX_ISO, c->chain.iso_amplitude);
    v |= L9963E_FIELD_VAL(L9963E_DEV_GEN_CFG_ISO_FREQ_SEL, (uint32_t)f);
    v |= L9963E_FIELD_VAL(L9963E_DEV_GEN_CFG_HEARTBEATCYCLE, (uint32_t)c->fault_line.heartbeat);
    v |= L9963E_FIELD_VAL(L9963E_DEV_GEN_CFG_FAULTH_EN, (c->fault_line.faulth_enable && !top) ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_DEV_GEN_CFG_HEARTBEAT_EN, c->fault_line.heartbeat_enable ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_DEV_GEN_CFG_FARTHEST_UNIT, top ? 1u : 0u);
    return v;
}

/* value for a DEV_GEN_CFG broadcast: correct for every device below the top one
 * (chip_ID is locked in Normal state and therefore not affected) */
static uint32_t devgen_broadcast(const l9963e_t *h, l9963e_iso_freq_t f)
{
    return devgen_value(h, 0u, f) & ~(L9963E_DEV_GEN_CFG_FARTHEST_UNIT_MSK);
}

static void store_devgen_shadows(l9963e_t *h, l9963e_iso_freq_t f)
{
    uint8_t d;
    for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
        l9963e_shadow_store(h, d, L9963E_REG_DEV_GEN_CFG, devgen_value(h, d, f));
    }
}

static uint32_t gpio_thr(const l9963e_gpio_config_t *g)
{
    uint32_t ot;
    uint32_t ut;
    if (g->mode == L9963E_GPIO_ANALOG_ABS) {
        ot = l9963e_conv_gpio_thr_code_abs(g->ot_limit);
        ut = l9963e_conv_gpio_thr_code_abs(g->ut_limit);
    } else if (g->mode == L9963E_GPIO_ANALOG_RATIO) {
        ot = l9963e_conv_gpio_thr_code_ratio(g->ot_limit);
        ut = l9963e_conv_gpio_thr_code_ratio(g->ut_limit);
    } else {
        ot = 0u;
        ut = 511u;
    }
    return ((ot & 0x1FFu) << 9) | (ut & 0x1FFu);
}

static uint32_t gpio_conf_code(l9963e_gpio_mode_t m)
{
    switch (m) {
    case L9963E_GPIO_DIGITAL_IN:
        return 2u;
    case L9963E_GPIO_DIGITAL_OUT:
        return 3u;
    default:
        return 0u; /* analog */
    }
}

/* Transaction that executes itself whenever it is full, so long write lists
 * (complete configuration, one entry per device) need no size planning. */
typedef struct {
    l9963e_txn_t t;
    l9963e_status_t st;
} batch_t;

static void batch_begin(l9963e_t *h, batch_t *b)
{
    l9963e_txn_begin(h, &b->t);
    b->st = L9963E_OK;
}

static void batch_write(batch_t *b, uint8_t dev, uint8_t addr, uint32_t data)
{
    if (b->t.n >= L9963E_TXN_MAX_OPS) {
        if (b->st == L9963E_OK) {
            b->st = l9963e_txn_run(&b->t);
        }
        l9963e_txn_begin(b->t.h, &b->t);
    }
    l9963e_txn_write(&b->t, dev, addr, data);
}

static l9963e_status_t batch_end(batch_t *b)
{
    if ((b->st == L9963E_OK) && (b->t.n > 0u)) {
        b->st = l9963e_txn_run(&b->t);
    }
    return b->st;
}

/* queue the broadcast writes of the complete configuration */
static void queue_config(l9963e_t *h, batch_t *t)
{
    const l9963e_config_t *c = &h->cfg;
    uint32_t v;
    uint8_t i;
    bool fastchg_ratio = false;

    /* 0x02 fastch_baluv */
    for (i = 0u; i < L9963E_GPIOS; i++) {
        if (c->gpio.pin[i].mode == L9963E_GPIO_ANALOG_RATIO) {
            fastchg_ratio = true;
        }
    }
    v = L9963E_FIELD_VAL(L9963E_FASTCH_BALUV_COMMTIMEOUT, (uint32_t)c->chain.comm_timeout);
    v |= L9963E_FIELD_VAL(L9963E_FASTCH_BALUV_GPIO_FASTCHG_OT_DELTA_THR,
                          fastchg_ratio ? l9963e_conv_fastchg_code_ratio(c->gpio.fastchg_ot_delta)
                                        : l9963e_conv_fastchg_code_abs(c->gpio.fastchg_ot_delta));
    v |= L9963E_FIELD_VAL(L9963E_FASTCH_BALUV_VCELL_BAL_UV_DELTA_THR, l9963e_conv_vcell_thr_code(c->vcell.bal_uv_mv));
    batch_write(t, 0u, L9963E_REG_FASTCH_BALUV, v);

    /* 0x03 Bal_1: bal_start/bal_stop = 00 -> no effect */
    v = L9963E_FIELD_VAL(L9963E_BAL_1_COMM_TIMEOUT_DIS, c->chain.comm_timeout_disable ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_BAL_1_SLP_BAL_CONF, c->balancing.silent_balancing ? 1u : 0u);
    batch_write(t, 0u, L9963E_REG_BAL_1, v);

    /* 0x04 Bal_2 .. 0x0A Bal_8: mode, resolution, timed thresholds 0 */
    v = L9963E_FIELD_VAL(L9963E_BAL_2_BALMODE, (uint32_t)c->balancing.mode);
    v |= L9963E_FIELD_VAL(L9963E_BAL_2_TIMEDBALACC, c->balancing.timer_fine ? 1u : 0u);
    batch_write(t, 0u, L9963E_REG_BAL_2, v);
    batch_write(t, 0u, L9963E_REG_BAL_3,
                     L9963E_FIELD_VAL(L9963E_BAL_3_LOCK_ISOH_ISOFREQ, c->chain.lock_isofreq ? 1u : 0u));
    batch_write(t, 0u, L9963E_REG_BAL_4, L9963E_FIELD_VAL(L9963E_BAL_4_CLK_MON_EN, c->safety.clock_monitor ? 1u : 0u));
    for (i = L9963E_REG_BAL_5; i <= L9963E_REG_BAL_8; i++) {
        batch_write(t, 0u, i, 0u);
    }

    /* 0x0B / 0x0C thresholds */
    v = L9963E_FIELD_VAL(L9963E_VCELL_THRESH_UV_OV_THRESHVCELLOV, l9963e_conv_vcell_thr_code(c->vcell.ov_mv));
    v |= L9963E_FIELD_VAL(L9963E_VCELL_THRESH_UV_OV_THRESHVCELLUV, l9963e_conv_vcell_thr_code(c->vcell.uv_mv));
    batch_write(t, 0u, L9963E_REG_VCELL_THRESH_UV_OV, v);
    v = L9963E_FIELD_VAL(L9963E_VBATT_SUM_TH_VBATT_SUM_OV_TH, l9963e_conv_vsum_thr_code(c->vsum.ov_mv));
    v |= L9963E_FIELD_VAL(L9963E_VBATT_SUM_TH_VBATT_SUM_UV_TH, l9963e_conv_vsum_thr_code(c->vsum.uv_mv));
    batch_write(t, 0u, L9963E_REG_VBATT_SUM_TH, v);

    /* 0x0D ADCV_CONV (RW part only; SOC & co. are commands) */
    v = L9963E_FIELD_VAL(L9963E_ADCV_CONV_ADC_CROSS_CHECK, c->adc.adc_cross_check ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_ADCV_CONV_CONF_CYCLIC_EN, c->adc.cyclic_enable ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_ADCV_CONV_ADC_FILTER_SOC, (uint32_t)c->adc.filter_on_demand);
    v |= L9963E_FIELD_VAL(L9963E_ADCV_CONV_TCYCLE, (uint32_t)c->adc.tcycle);
    v |= L9963E_FIELD_VAL(L9963E_ADCV_CONV_CYCLIC_CONTINOUS, c->adc.cyclic_continuous ? 1u : 0u);
    batch_write(t, 0u, L9963E_REG_ADCV_CONV, v);

    /* 0x0E NCYCLE_PROG_1 */
    v = L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_1_T_CELL_SET, (uint32_t)c->adc.t_cell_set);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_1_NCYCLE_GPIO_TERM, (uint32_t)c->adc.ncycle_gpio_term);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_1_NCYCLE_CELL_TERM, (uint32_t)c->adc.ncycle_cell_term);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_1_NCYCLE_BAL_TERM, (uint32_t)c->adc.ncycle_bal_term);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_1_BAL_TIM_AUTO_PAUSE, c->adc.bal_timer_auto_pause ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_1_BAL_AUTO_PAUSE, c->adc.bal_auto_pause ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_1_CYCLIC_UPDATE, c->adc.cyclic_update ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_1_CROSS_ODD_EVEN_CELL, c->adc.adc_swap ? 1u : 0u);
    batch_write(t, 0u, L9963E_REG_NCYCLE_PROG_1, v);

    /* 0x0F NCYCLE_PROG_2 */
    v = L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_2_VTREF_EN, (c->adc.vtref != L9963E_VTREF_OFF) ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_2_VTREF_DYN_EN, (c->adc.vtref == L9963E_VTREF_DYNAMIC) ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_2_NCYCLE_GPIO, (uint32_t)c->adc.ncycle_gpio);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_2_NCYCLE_HWSC, (uint32_t)c->adc.ncycle_hwsc);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_2_ADC_FILTER_CYCLE, (uint32_t)c->adc.filter_cyclic);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_2_TCYCLE_SLEEP, (uint32_t)c->adc.tcycle_sleep);
    v |= L9963E_FIELD_VAL(L9963E_NCYCLE_PROG_2_ADC_FILTER_SLEEP, (uint32_t)c->adc.filter_sleep);
    batch_write(t, 0u, L9963E_REG_NCYCLE_PROG_2, v);

    /* 0x10 / 0x11: no cell selected for balancing */
    batch_write(t, 0u, L9963E_REG_BALCELL14_7ACT, 0u);
    batch_write(t, 0u, L9963E_REG_BALCELL6_1ACT, 0u);

    /* 0x13 GPO levels, 0x14 GPIO configuration, 0x15..0x1B thresholds */
    v = 0u;
    for (i = 0u; i < L9963E_GPIOS; i++) {
        if ((c->gpio.pin[i].mode == L9963E_GPIO_DIGITAL_OUT) && c->gpio.pin[i].output_high) {
            v |= (uint32_t)1u << ((uint32_t)L9963E_GPOXON_AND_GPI93_GPO3ON_POS + (uint32_t)i);
        }
    }
    batch_write(t, 0u, L9963E_REG_GPOXON_AND_GPI93, v);
    v = L9963E_FIELD_VAL(L9963E_GPIO9_3_CONF_GPIO7_WUP_EN, c->gpio.gpio7_wakeup ? 1u : 0u);
    for (i = 0u; i < L9963E_GPIOS; i++) {
        v |= gpio_conf_code(c->gpio.pin[i].mode) << ((uint32_t)L9963E_GPIO9_3_CONF_GPIO3_CONFIG_POS + (2u * (uint32_t)i));
    }
    batch_write(t, 0u, L9963E_REG_GPIO9_3_CONF, v);
    for (i = 0u; i < L9963E_GPIOS; i++) {
        batch_write(t, 0u, (uint8_t)(L9963E_REG_GPIO3_THR + i), gpio_thr(&c->gpio.pin[i]));
    }

    /* 0x1C cells, 0x1D/0x1E fault masks */
    batch_write(t, 0u, L9963E_REG_VCELLS_EN, c->cells.enable_mask);
    batch_write(t, 0u, L9963E_REG_FAULTMASK, c->vcell.bal_uv_mask);
    v = c->safety.faultmask2_extra & l9963e_reg_access[L9963E_REG_FAULTMASK2].rw_msk;
    for (i = 0u; i < L9963E_GPIOS; i++) {
        if (c->gpio.pin[i].mask_fastchg_ot) {
            v |= (uint32_t)1u << ((uint32_t)L9963E_FAULTMASK2_GPIO3_FASTCHG_OT_MSK_POS + (uint32_t)i);
        }
    }
    batch_write(t, 0u, L9963E_REG_FAULTMASK2, v);

    /* 0x1F / 0x20 current sense */
    batch_write(t, 0u, L9963E_REG_CSA_THRESH_NORM,
                     l9963e_conv_ovc_norm_code(c->current.ovc_normal_ma, c->current.shunt_uohm));
    v = L9963E_FIELD_VAL(L9963E_CSA_GPIO_MSK_ADC_OVC_CURR_THRESHOLD_SLEEP,
                         l9963e_conv_ovc_sleep_code(c->current.ovc_sleep_ma, c->current.shunt_uohm));
    v |= L9963E_FIELD_VAL(L9963E_CSA_GPIO_MSK_COULOMBCOUNTER_EN, c->current.coulomb_counter_enable ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_CSA_GPIO_MSK_OVC_SLEEP_MSK, c->current.ovc_sleep_mask ? 1u : 0u);
    v |= L9963E_FIELD_VAL(L9963E_CSA_GPIO_MSK_OVC_NORM_MSK, c->current.ovc_normal_mask ? 1u : 0u);
    for (i = 0u; i < L9963E_GPIOS; i++) {
        if (c->gpio.pin[i].mask_ot_ut) {
            v |= (uint32_t)1u << ((uint32_t)L9963E_CSA_GPIO_MSK_GPIO3_OT_UT_MSK_POS + (uint32_t)i);
        }
    }
    batch_write(t, 0u, L9963E_REG_CSA_GPIO_MSK, v);

    /* 0x34..0x3A: ratiometric / absolute selection */
    for (i = 0u; i < L9963E_GPIOS; i++) {
        batch_write(t, 0u, (uint8_t)(L9963E_REG_GPIO3_MEAS + i),
                         (c->gpio.pin[i].mode == L9963E_GPIO_ANALOG_RATIO) ? L9963E_GPIO3_MEAS_RATIO_ABS_3_SEL_MSK : 0u);
    }
}

l9963e_status_t l9963e_config_apply(l9963e_t *h)
{
    l9963e_txn_t t;
    batch_t b;
    l9963e_status_t st;
    uint8_t d;
    uint8_t g;

    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    batch_begin(h, &b);
    queue_config(h, &b);
    for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
        batch_write(&b, d, L9963E_REG_DEV_GEN_CFG, devgen_value(h, d, h->iso_freq));
    }
    st = batch_end(&b);
    if (st != L9963E_OK) {
        return st;
    }
    /* broadcasts behind an L9963T are not echoed: verify everything by reading back */
    st = l9963e_shadow_verify(h, NULL, NULL);
    if (st != L9963E_OK) {
        return st;
    }
    for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
        uint32_t meas[L9963E_GPIOS];
        l9963e_txn_begin(h, &t);
        for (g = 0u; g < L9963E_GPIOS; g++) {
            l9963e_txn_read(&t, d, (uint8_t)(L9963E_REG_GPIO3_MEAS + g), &meas[g]);
        }
        st = l9963e_txn_run(&t);
        if (st != L9963E_OK) {
            return st;
        }
        for (g = 0u; g < L9963E_GPIOS; g++) {
            const bool want = (h->cfg.gpio.pin[g].mode == L9963E_GPIO_ANALOG_RATIO);
            const bool is = (meas[g] & L9963E_GPIO3_MEAS_RATIO_ABS_3_SEL_MSK) != 0u;
            if (want != is) {
                return l9963e_fail(h, L9963E_ERR_READBACK, d, (uint8_t)(L9963E_REG_GPIO3_MEAS + g));
            }
        }
    }
    return L9963E_OK;
}

l9963e_status_t l9963e_config_update(l9963e_t *h, const l9963e_config_t *cfg)
{
    l9963e_status_t st;
    if ((h == NULL) || (cfg == NULL)) {
        return L9963E_ERR_PARAM;
    }
    if (cfg->chain.n_devices != h->cfg.chain.n_devices) {
        return L9963E_ERR_STATE;
    }
    st = l9963e_config_validate(cfg, NULL);
    if (st != L9963E_OK) {
        return st;
    }
    h->cfg = *cfg;
    if (h->stats.rc_disabled != 0u) {
        /* the devices of this chain do not mirror the rolling counter (self check):
         * a new configuration cannot change the hardware, keep the check off */
        h->cfg.chain.rolling_counter = false;
    }
    return l9963e_config_apply(h);
}

/* ---- probe / reset ------------------------------------------------------- */

static l9963e_status_t probe_at(l9963e_t *h, l9963e_iso_freq_t f, uint32_t *responding)
{
    l9963e_txn_t t;
    uint32_t v[L9963E_MAX_DEVICES];
    uint8_t d;
    const uint8_t retries = h->cfg.timing.retries;

    l9963e_link_set_freq(h, f);
    (void)l9963e_link_resync(h);
    *responding = 0u;
    h->cfg.timing.retries = 0u;
    for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
        l9963e_status_t st;
        l9963e_txn_begin(h, &t);
        l9963e_txn_read(&t, d, L9963E_REG_DEV_GEN_CFG, &v[d - 1u]);
        st = l9963e_txn_run(&t);
        if ((st == L9963E_OK) && (L9963E_FIELD_GET(v[d - 1u], L9963E_DEV_GEN_CFG_CHIP_ID) == d)) {
            *responding |= L9963E_DEVBIT(d);
        } else {
            break; /* a device further up cannot answer through a silent one */
        }
    }
    h->cfg.timing.retries = retries;
    return (*responding != 0u) ? L9963E_OK : L9963E_ERR_TIMEOUT;
}

l9963e_status_t l9963e_chain_probe(l9963e_t *h, uint32_t *responding)
{
    l9963e_status_t st;
    uint32_t dummy;
    uint32_t *resp = &dummy;
    l9963e_iso_freq_t first;
    l9963e_iso_freq_t second;

    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    first = h->iso_freq;
    second = (first == L9963E_ISO_FAST) ? L9963E_ISO_SLOW : L9963E_ISO_FAST;
    if (responding != NULL) {
        resp = responding;
    }
    st = probe_at(h, first, resp);
    /* only an L9963T with ISOFREQ pin can change the MCU-side speed */
    if ((st != L9963E_OK) && h->port->caps.has_isofreq && (h->port->caps.phy == L9963E_PHY_L9963T)) {
        st = probe_at(h, second, resp);
    }
    if (st != L9963E_OK) {
        l9963e_link_set_freq(h, first);
    }
    return st;
}

l9963e_status_t l9963e_soft_reset(l9963e_t *h, uint8_t dev, bool go_to_sleep)
{
    l9963e_txn_t t;
    l9963e_status_t st;
    uint32_t v = L9963E_FIELD_VAL(L9963E_FSM_SW_RST, 2u);
    if ((h == NULL) || !l9963e_dev_ok(h, dev, true)) {
        return L9963E_ERR_PARAM;
    }
    if (go_to_sleep) {
        v |= L9963E_FIELD_VAL(L9963E_FSM_GO2SLP, 2u);
    }
    l9963e_txn_begin(h, &t);
    /* the device resets while answering: do not evaluate the answer */
    l9963e_txn_add(&t, dev, L9963E_REG_FSM, v, NULL, L9963E_OPF_WRITE | L9963E_OPF_IGNORE);
    st = l9963e_txn_run(&t);
    if (dev == L9963E_DEV_BROADCAST) {
        h->chain_state = L9963E_CHAIN_OFF;
    }
    l9963e_shadow_invalidate(h);
    return st;
}

l9963e_status_t l9963e_fsm_status(l9963e_t *h, uint8_t dev, l9963e_fsm_t *state, l9963e_wake_source_t *wake)
{
    uint32_t v = 0u;
    const l9963e_status_t st = l9963e_reg_read(h, dev, L9963E_REG_FSM, &v);
    if (st != L9963E_OK) {
        return st;
    }
    if (state != NULL) {
        *state = (l9963e_fsm_t)L9963E_FIELD_GET(v, L9963E_FSM_FSMSTATUS);
    }
    if (wake != NULL) {
        wake->gpio7 = L9963E_FIELD_GET(v, L9963E_FSM_WU_GPIO7) != 0u;
        wake->spi = L9963E_FIELD_GET(v, L9963E_FSM_WU_SPI) != 0u;
        wake->isoline = L9963E_FIELD_GET(v, L9963E_FSM_WU_ISOLINE) != 0u;
        wake->faulth = L9963E_FIELD_GET(v, L9963E_FSM_WU_FAULTH) != 0u;
        wake->cyclic = L9963E_FIELD_GET(v, L9963E_FSM_WU_CYC_WUP) != 0u;
    }
    return L9963E_OK;
}

l9963e_status_t l9963e_keepalive(l9963e_t *h)
{
    l9963e_txn_t t;
    uint32_t v[2];
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    l9963e_txn_begin(h, &t);
    if (h->ring.attached && (h->ring.route_top != 0u)) {
        /* open ring: the highest device of the bottom part and the lowest of the top part,
         * each frame passes every unit on its side */
        uint8_t d;
        uint8_t hi_bottom = 0u;
        uint8_t lo_top = 0u;
        for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
            if ((h->ring.route_top & L9963E_DEVBIT(d)) == 0u) {
                hi_bottom = d;
            } else if (lo_top == 0u) {
                lo_top = d;
            } else {
                /* further top devices */
            }
        }
        if (hi_bottom != 0u) {
            l9963e_txn_read(&t, hi_bottom, L9963E_REG_DEV_GEN_CFG, &v[0]);
        }
        l9963e_txn_read(&t, lo_top, L9963E_REG_DEV_GEN_CFG, &v[1]);
    } else {
        l9963e_txn_read(&t, h->cfg.chain.n_devices, L9963E_REG_DEV_GEN_CFG, &v[0]);
    }
    return l9963e_txn_run(&t);
}

l9963e_status_t l9963e_set_comm_timeout(l9963e_t *h, l9963e_comm_timeout_t timeout, bool disable)
{
    l9963e_status_t st;
    if ((h == NULL) || ((uint32_t)timeout > 3u)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_update(h, 0u, L9963E_REG_FASTCH_BALUV, L9963E_FASTCH_BALUV_COMMTIMEOUT_MSK,
                           L9963E_FIELD_VAL(L9963E_FASTCH_BALUV_COMMTIMEOUT, (uint32_t)timeout));
    if (st == L9963E_OK) {
        st = l9963e_reg_update(h, 0u, L9963E_REG_BAL_1, L9963E_BAL_1_COMM_TIMEOUT_DIS_MSK,
                               L9963E_FIELD_VAL(L9963E_BAL_1_COMM_TIMEOUT_DIS, disable ? 1u : 0u));
    }
    if (st == L9963E_OK) {
        h->cfg.chain.comm_timeout = timeout;
        h->cfg.chain.comm_timeout_disable = disable;
    }
    return st;
}

/* ---- link speed ------------------------------------------------------------ */

static l9963e_status_t switch_freq(l9963e_t *h, l9963e_iso_freq_t f)
{
    l9963e_txn_t t;
    l9963e_status_t st;

    /* 1. L9963T pins first (L9963T 4.4): the next frame still leaves at the old
     *    speed, the answers already come back at the new one */
    l9963e_pin_all(h, L9963E_PIN_ISOFREQ, f == L9963E_ISO_FAST);
    l9963e_pin_all(h, L9963E_PIN_TXAMP, h->cfg.chain.iso_amplitude >= 2u);
    /* 2. all devices switch at once (broadcast, sent with the OLD timing) */
    l9963e_txn_begin(h, &t);
    l9963e_txn_write(&t, 0u, L9963E_REG_DEV_GEN_CFG, devgen_broadcast(h, f));
    st = l9963e_txn_run(&t);
    /* 3. from now on the new timing; the gap after the broadcast stays the old one */
    l9963e_link_set_freq(h, f);
    if (st != L9963E_OK) {
        return st;
    }
    /* 4. per-device values (top unit: Farthest_Unit, ISOH off, no FAULTH) */
    {
        batch_t b;
        uint8_t d;
        batch_begin(h, &b);
        for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
            batch_write(&b, d, L9963E_REG_DEV_GEN_CFG, devgen_value(h, d, f));
        }
        st = batch_end(&b);
    }
    store_devgen_shadows(h, f);
    return st;
}

l9963e_status_t l9963e_set_iso_freq(l9963e_t *h, l9963e_iso_freq_t freq)
{
    l9963e_status_t st;
    if ((h == NULL) || ((freq != L9963E_ISO_FAST) && (freq != L9963E_ISO_SLOW))) {
        return L9963E_ERR_PARAM;
    }
    if (h->chain_state != L9963E_CHAIN_READY) {
        return L9963E_ERR_STATE;
    }
    if (h->cfg.chain.lock_isofreq) {
        return l9963e_fail(h, L9963E_ERR_STATE, 0u, L9963E_REG_DEV_GEN_CFG);
    }
    l9963e_lock(h);
    st = switch_freq(h, freq);
    l9963e_unlock(h);
    if (st == L9963E_OK) {
        h->cfg.chain.iso_freq = freq;
    }
    return st;
}

/* ---- sleep -------------------------------------------------------------------- */

l9963e_status_t l9963e_chain_sleep(l9963e_t *h)
{
    l9963e_txn_t t;
    l9963e_status_t st;

    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    if (h->cfg.fault_line.heartbeat_enable) {
        /* DS 4.3.2: heartbeat and FAULTH receiver off, wait 4 ms, receiver on */
        batch_t b;
        uint8_t d;
        batch_begin(h, &b);
        for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
            const uint32_t v = devgen_value(h, d, h->iso_freq) &
                               ~(L9963E_DEV_GEN_CFG_FAULTH_EN_MSK | L9963E_DEV_GEN_CFG_HEARTBEAT_EN_MSK);
            batch_write(&b, d, L9963E_REG_DEV_GEN_CFG, v);
        }
        st = batch_end(&b);
        if (st != L9963E_OK) {
            return st;
        }
        l9963e_delay(h, HB_OFF_WAIT_US);
        batch_begin(h, &b);
        for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
            const uint32_t v = devgen_value(h, d, h->iso_freq) & ~L9963E_DEV_GEN_CFG_HEARTBEAT_EN_MSK;
            batch_write(&b, d, L9963E_REG_DEV_GEN_CFG, v);
        }
        st = batch_end(&b);
        if (st != L9963E_OK) {
            return st;
        }
    }
    l9963e_txn_begin(h, &t);
    l9963e_txn_add(&t, 0u, L9963E_REG_FSM, L9963E_FIELD_VAL(L9963E_FSM_GO2SLP, 2u), NULL,
                   L9963E_OPF_WRITE | L9963E_OPF_IGNORE);
    st = l9963e_txn_run(&t);
    /* a woken device restarts slow (iso_freq_sel is reset by POR main) */
    h->chain_state = L9963E_CHAIN_OFF;
    l9963e_shadow_invalidate(h);
    l9963e_link_set_freq(h, L9963E_ISO_SLOW);
    return st;
}

l9963e_status_t l9963e_go_to_sleep(l9963e_t *h, uint8_t dev)
{
    l9963e_txn_t t;
    l9963e_status_t st;

    if ((h == NULL) || !l9963e_dev_ok(h, dev, true)) {
        return L9963E_ERR_PARAM;
    }
    if (dev == L9963E_DEV_BROADCAST) {
        return l9963e_chain_sleep(h);
    }
    l9963e_txn_begin(h, &t);
    /* the device may already sleep when its answer is due: do not evaluate it */
    l9963e_txn_add(&t, dev, L9963E_REG_FSM, L9963E_FIELD_VAL(L9963E_FSM_GO2SLP, 2u), NULL,
                   L9963E_OPF_WRITE | L9963E_OPF_IGNORE);
    st = l9963e_txn_run(&t);
    /* a sleeping unit interrupts the chain for every device above it */
    h->chain_state = L9963E_CHAIN_OFF;
    l9963e_shadow_invalidate(h);
    return st;
}

/* ---- start-up state machine ------------------------------------------------- */

l9963e_status_t l9963e_chain_start(l9963e_t *h)
{
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    h->chain_state = L9963E_CHAIN_STARTING;
    h->su.step = SU_BEGIN;
    h->su.x = 1u;
    h->su.tries = 0u;
    h->su.t_start_us = h->port->time_us(h->port->ctx);
    h->responding_mask = 0u;
    h->last_error.status = L9963E_OK;
    if (h->ring.attached) {
        /* addressing works from the bottom only; the ring is checked at the end */
        l9963e_lock(h);
        l9963e_ring_use(h, 0u);
        l9963e_unlock(h);
        h->ring.route_top = 0u;
        h->ring.status.checked = false;
    }
    return L9963E_OK;
}

static l9963e_status_t su_fail(l9963e_t *h, l9963e_status_t st)
{
    h->chain_state = L9963E_CHAIN_FAILED;
    l9963e_log(h, L9963E_LOG_ERROR, "l9963e: chain start-up failed");
    return l9963e_fail(h, st, h->su.x, L9963E_REG_DEV_GEN_CFG);
}

static void su_wake(l9963e_t *h)
{
    uint8_t f[L9963E_FRAME_LEN];
    /* any electrically valid frame wakes the next sleeping unit; it is not interpreted */
    l9963e_frame_cmd_read(f, WAKE_DUMMY_DEV, L9963E_REG_DEV_GEN_CFG);
    (void)l9963e_link_send_raw(h, f);
    h->su.t_mark_us = h->port->time_us(h->port->ctx);
    h->su.step = SU_WAIT_WAKE;
}

static l9963e_status_t su_address(l9963e_t *h)
{
    l9963e_txn_t t;
    uint32_t id = 0u;
    l9963e_status_t st;
    const uint8_t x = h->su.x;
    uint32_t v = L9963E_FIELD_VAL(L9963E_DEV_GEN_CFG_CHIP_ID, x) | L9963E_DEV_GEN_CFG_ISOTX_EN_H_MSK;

    l9963e_txn_begin(h, &t);
    l9963e_txn_write(&t, 0u, L9963E_REG_DEV_GEN_CFG, v); /* only the unit in Init takes the ID */
    /* communication timeout early, so addressed units survive a slow caller */
    l9963e_txn_write(&t, 0u, L9963E_REG_FASTCH_BALUV,
                     L9963E_FIELD_VAL(L9963E_FASTCH_BALUV_COMMTIMEOUT, (uint32_t)h->cfg.chain.comm_timeout));
    l9963e_txn_read(&t, x, L9963E_REG_DEV_GEN_CFG, &id);
    st = l9963e_txn_run(&t);
    if ((st == L9963E_OK) && (L9963E_FIELD_GET(id, L9963E_DEV_GEN_CFG_CHIP_ID) == x)) {
        h->responding_mask |= L9963E_DEVBIT(x);
        h->su.tries = 0u;
        if (x >= h->cfg.chain.n_devices) {
            h->su.step = SU_FINALIZE;
        } else {
            h->su.x = (uint8_t)(x + 1u);
            h->su.step = SU_WAKE;
        }
    } else {
        h->su.tries++;
        h->su.step = SU_WAKE; /* DS Figure 7: back to the wake-up read */
    }
    return L9963E_ERR_BUSY;
}

static l9963e_status_t su_finalize(l9963e_t *h)
{
    l9963e_status_t st;
    h->chain_state = L9963E_CHAIN_READY; /* register access needs READY for NOP validation */
    if ((h->cfg.chain.iso_freq != h->iso_freq) || (h->cfg.chain.iso_amplitude != 0u)) {
        st = switch_freq(h, h->cfg.chain.iso_freq);
    } else {
        batch_t b;
        uint8_t d;
        batch_begin(h, &b);
        for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
            batch_write(&b, d, L9963E_REG_DEV_GEN_CFG, devgen_value(h, d, h->iso_freq));
        }
        st = batch_end(&b);
    }
    if (st == L9963E_OK) {
        st = l9963e_config_apply(h);
    }
    if (st != L9963E_OK) {
        return su_fail(h, st);
    }
    if (h->ring.attached) {
        l9963e_ring_status_t rs;
        (void)l9963e_ring_check(h, &rs);
        if (!rs.intact) {
            l9963e_log(h, L9963E_LOG_WARN, "l9963e: dual ring is open (no redundancy), see l9963e_ring_get_status()");
        }
    }
    l9963e_log(h, L9963E_LOG_INFO, "l9963e: chain ready");
    return L9963E_OK;
}

l9963e_status_t l9963e_chain_poll(l9963e_t *h)
{
    uint32_t responding = 0u;
    l9963e_status_t st;

    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    if (h->chain_state == L9963E_CHAIN_READY) {
        return L9963E_OK;
    }
    if (h->chain_state != L9963E_CHAIN_STARTING) {
        return (h->last_error.status != L9963E_OK) ? h->last_error.status : L9963E_ERR_STATE;
    }
    if (l9963e_passed(h, h->su.t_start_us, h->cfg.timing.startup_timeout_ms * 1000u)) {
        return su_fail(h, L9963E_ERR_TIMEOUT);
    }
    switch (h->su.step) {
    case SU_BEGIN:
        l9963e_shadow_invalidate(h);
        l9963e_pin_all(h, L9963E_PIN_DIS, false); /* transceiver(s) enabled */
        l9963e_pin_all(h, L9963E_PIN_TXAMP, false);
        h->su.step = SU_PROBE;
        st = L9963E_ERR_BUSY;
        break;
    case SU_PROBE: {
        const uint32_t all = l9963e_all_mask(h->cfg.chain.n_devices);
        st = l9963e_chain_probe(h, &responding);
        if (h->ring.attached && (responding != all)) {
            /* awake chain with an open ring: the devices above the break answer at the top */
            l9963e_ring_status_t rs;
            (void)l9963e_ring_check(h, &rs);
            responding = rs.bottom_mask | rs.top_mask;
            if (responding != 0u) {
                st = L9963E_OK;
            }
        }
        if (st == L9963E_OK) {
            if (!h->cfg.chain.reset_on_init && (responding == all)) {
                h->responding_mask = responding;
                h->su.step = SU_FINALIZE; /* keep the running chain, just reconfigure */
            } else {
                /* broadcast; with an open ring it goes out at both ends (routing of the check) */
                (void)l9963e_soft_reset(h, 0u, true);
                h->ring.route_top = 0u;
                h->chain_state = L9963E_CHAIN_STARTING;
                h->su.t_mark_us = h->port->time_us(h->port->ctx);
                h->su.step = SU_RESET_WAIT;
            }
        } else {
            h->ring.route_top = 0u;
            l9963e_link_set_freq(h, L9963E_ISO_SLOW);
            h->su.step = SU_WAKE;
        }
        st = L9963E_ERR_BUSY;
        break;
    }
    case SU_RESET_WAIT:
        /* after SW_RST + GO2SLP the units restart slow (iso_freq_sel is cleared) */
        if (l9963e_passed(h, h->su.t_mark_us, h->cfg.timing.wakeup_us)) { /* TWAKEUP, DS 4.1.4 */
            l9963e_link_set_freq(h, L9963E_ISO_SLOW);
            h->su.step = SU_WAKE;
        }
        st = L9963E_ERR_BUSY;
        break;
    case SU_WAKE:
        su_wake(h);
        st = L9963E_ERR_BUSY;
        break;
    case SU_WAIT_WAKE:
        if (l9963e_passed(h, h->su.t_mark_us, h->cfg.timing.wakeup_us)) { /* TWAKEUP, DS 4.1.4 */
            h->su.step = SU_ADDRESS;
        }
        st = L9963E_ERR_BUSY;
        break;
    case SU_ADDRESS:
        st = su_address(h);
        break;
    case SU_FINALIZE:
        st = su_finalize(h);
        break;
    default:
        st = su_fail(h, L9963E_ERR_STATE);
        break;
    }
    return st;
}

l9963e_status_t l9963e_chain_start_blocking(l9963e_t *h)
{
    l9963e_status_t st = l9963e_chain_start(h);
    while (st == L9963E_OK) {
        st = l9963e_chain_poll(h);
        if (st == L9963E_ERR_BUSY) {
            l9963e_delay(h, 100u);
            st = L9963E_OK;
        } else {
            break;
        }
    }
    return st;
}

l9963e_chain_state_t l9963e_chain_state(const l9963e_t *h)
{
    return h->chain_state;
}

uint32_t l9963e_chain_found_mask(const l9963e_t *h)
{
    return h->responding_mask;
}
