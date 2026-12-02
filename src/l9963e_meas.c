/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_meas.c
 * @brief On-demand conversions and measurement read-out.
 */
#include "l9963e_internal.h"
#include "l9963e/l9963e_meas.h"
#include "l9963e/l9963e_conv.h"

#define BIT(v, n) ((((uint32_t)(v)) >> (n)) & 1u)
#define CC_SYNC_US (329u) /* TCYCLEADC_CUR = 328.25 us, DS Table 41 */

#define TBAL_OL_US (11000u)     /* TBAL_OL, balance open-load filter time */
#define TCXOPEN_SET_US (700u)   /* TCxOPEN_SET, cell open settling time */

/* DS 4.12: TROUTINEMAX = 4 TCYCLEADC + 5 TCYCLEADC_000 + 2 TBAL_OL + 2 TCxOPEN_SET, the longest
 * conversion routine (all optional diagnostic steps). meas_wait never gives up before it: with a
 * short filter, 3 x the plain data-ready time is shorter than a cell open-wire conversion. */
static uint32_t routine_max_us(const l9963e_t *h)
{
    const uint32_t tc = l9963e_conv_data_ready_us((uint8_t)h->cfg.adc.filter_on_demand);
    return (4u * tc) + (5u * l9963e_conv_data_ready_us(0u)) + (2u * TBAL_OL_US) + (2u * TCXOPEN_SET_US);
}

l9963e_status_t l9963e_meas_start(l9963e_t *h, uint8_t dev, const l9963e_conv_opts_t *opts)
{
    uint32_t v = L9963E_ADCV_CONV_SOC_MSK;
    const uint32_t mask = l9963e_reg_access[L9963E_REG_ADCV_CONV].wo_msk;

    if ((h == NULL) || !l9963e_dev_ok(h, dev, true)) {
        return L9963E_ERR_PARAM;
    }
    if (h->cfg.adc.cyclic_enable) {
        return l9963e_fail(h, L9963E_ERR_STATE, dev, L9963E_REG_ADCV_CONV);
    }
    if (opts != NULL) {
        v |= opts->gpio ? L9963E_ADCV_CONV_GPIO_CONV_MSK : 0u;
        v |= opts->gpio_open ? L9963E_ADCV_CONV_GPIO_TERM_CONV_MSK : 0u;
        v |= opts->cell_open ? L9963E_ADCV_CONV_CELL_TERM_CONV_MSK : 0u;
        v |= opts->bal_open ? L9963E_ADCV_CONV_BAL_TERM_CONV_MSK : 0u;
        v |= opts->hwsc ? L9963E_ADCV_CONV_HWSC_MSK : 0u;
    }
    /* RW part from the shadow, command bits set: one broadcast frame for dev 0 */
    return l9963e_reg_update(h, dev, L9963E_REG_ADCV_CONV, mask, v);
}

uint32_t l9963e_meas_wait_us(const l9963e_t *h)
{
    static const uint32_t s_tcell_set_us[4] = { 0u, 175u, 350u, 700u };
    uint32_t t = l9963e_conv_data_ready_us((uint8_t)h->cfg.adc.filter_on_demand);
    if (h->cfg.current.coulomb_counter_enable) {
        t += CC_SYNC_US; /* DS 4.4 note: voltage start waits for the current sample */
    }
    if (h->cfg.adc.bal_auto_pause) {
        t += s_tcell_set_us[(uint32_t)h->cfg.adc.t_cell_set & 3u];
    }
    return t;
}

l9963e_status_t l9963e_meas_poll(l9963e_t *h, uint8_t dev, bool *busy)
{
    l9963e_txn_t t;
    uint32_t v[L9963E_MAX_DEVICES];
    uint8_t d;
    uint8_t first;
    uint8_t last;
    l9963e_status_t st;

    if ((h == NULL) || (busy == NULL) || !l9963e_dev_ok(h, dev, true)) {
        return L9963E_ERR_PARAM;
    }
    first = (dev == 0u) ? 1u : dev;
    last = (dev == 0u) ? h->cfg.chain.n_devices : dev;
    l9963e_txn_begin(h, &t);
    for (d = first; d <= last; d++) {
        l9963e_txn_read(&t, d, L9963E_REG_ADCV_CONV, &v[d - 1u]);
    }
    st = l9963e_txn_run(&t);
    if (st != L9963E_OK) {
        return st;
    }
    *busy = false;
    for (d = first; d <= last; d++) {
        if ((v[d - 1u] & (L9963E_ADCV_CONV_SOC_MSK | L9963E_ADCV_CONV_DUTY_ON_MSK)) != 0u) {
            *busy = true;
        }
    }
    return L9963E_OK;
}

l9963e_status_t l9963e_meas_wait(l9963e_t *h, uint8_t dev)
{
    uint32_t wait;
    uint32_t limit;
    uint32_t t0;
    bool busy = true;

    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    wait = l9963e_meas_wait_us(h);
    limit = routine_max_us(h);
    if (limit < (3u * wait)) {
        limit = 3u * wait;
    }
    l9963e_delay(h, wait);
    t0 = h->port->time_us(h->port->ctx);
    for (;;) {
        const l9963e_status_t st = l9963e_meas_poll(h, dev, &busy);
        if ((st != L9963E_OK) || !busy) {
            return st;
        }
        if (l9963e_passed(h, t0, limit)) {
            return l9963e_fail(h, L9963E_ERR_TIMEOUT, dev, L9963E_REG_ADCV_CONV);
        }
        l9963e_delay(h, (wait / 8u) + 50u);
    }
}

/* ---- burst decoders (DS Tables 24 and 26) ---------------------------------- */

void l9963e_decode_burst_78(const l9963e_t *h, const uint32_t f[18], l9963e_cells_t *o)
{
    uint8_t c;
    uint32_t vsum;
    o->ready = 0u;
    o->enabled = 0u;
    for (c = 0u; c < L9963E_CELLS; c++) {
        o->raw[c] = (uint16_t)(f[c] & 0xFFFFu);
        o->uv[c] = l9963e_conv_cell_uv(o->raw[c]);
        o->ready |= (uint16_t)(BIT(f[c], 16) << c);
        o->enabled |= (uint16_t)(BIT(f[c], 17) << c);
    }
    /* frame 15: vsum_batt19_2, frame 16: vsum_batt1_0 [17:16] | VBATT_DIV [15:0] */
    vsum = ((f[14] & 0x3FFFFu) << 2) | ((f[15] >> 16) & 3u);
    o->vsum_uv = l9963e_conv_vsum_uv(vsum);
    o->vbatt_uv = l9963e_conv_vbattdiv_uv((uint16_t)(f[15] & 0xFFFFu));
    /* frame 17 */
    o->vsum_ready = BIT(f[16], 17) != 0u;
    o->vbatt_ready = BIT(f[16], 16) != 0u;
    o->soc = BIT(f[16], 15) != 0u;
    o->ovr_latch = BIT(f[16], 14) != 0u;
    o->cyclic_enabled = BIT(f[16], 13) != 0u;
    o->duty_on = BIT(f[16], 12) != 0u;
    o->vsum_ov = BIT(f[16], 11) != 0u;
    o->vsum_uv_flag = BIT(f[16], 10) != 0u;
    o->bal_timer_fine = BIT(f[16], 9) != 0u;
    o->bal_timer = (uint8_t)((f[16] >> 2) & 0x7Fu);
    o->bal_on = BIT(f[16], 1) != 0u;
    o->eof_bal = BIT(f[16], 0) != 0u;
    /* frame 18 */
    o->current_raw = f[17] & 0x3FFFFu;
    o->current_ma = l9963e_conv_current_ma(o->current_raw, h->cfg.current.shunt_uohm);
}

static void gpio_value(const l9963e_t *h, uint8_t g, uint16_t raw, l9963e_gpios_t *o)
{
    o->raw[g] = raw;
    o->ratiometric[g] = (h->cfg.gpio.pin[g].mode == L9963E_GPIO_ANALOG_RATIO);
    o->value[g] = o->ratiometric[g] ? l9963e_conv_gpio_ratio_x10000(raw) : l9963e_conv_cell_uv(raw);
}

void l9963e_decode_burst_7b(const l9963e_t *h, const uint32_t f[14], l9963e_aux_t *o)
{
    uint8_t g;
    const uint32_t shunt = h->cfg.current.shunt_uohm;
    o->cc_enabled = BIT(f[0], 17) != 0u;
    o->cc_overflow = BIT(f[0], 16) != 0u;
    o->cc_samples = (uint16_t)(f[0] & 0xFFFFu);
    o->sense_plus_open = BIT(f[1], 17) != 0u;
    o->sense_minus_open = BIT(f[1], 16) != 0u;
    o->ovc_sleep = BIT(f[2], 17) != 0u;
    o->ovc_norm = BIT(f[2], 16) != 0u;
    o->cc_acc = ((f[1] & 0xFFFFu) << 16) | (f[2] & 0xFFFFu);
    o->cc_charge_uc = l9963e_conv_cc_charge_uc(o->cc_acc, shunt);
    o->cc_avg_ma = (shunt == 0u) ? 0 : (int32_t)(l9963e_conv_cc_avg_nv(o->cc_acc, o->cc_samples) / (int32_t)shunt);
    o->current_sync_ma = l9963e_conv_current_ma(f[3], shunt);
    o->current_ma = l9963e_conv_current_ma(f[4], shunt);
    o->gpio_ot = 0u;
    o->gpio.ready = 0u;
    for (g = 0u; g < L9963E_GPIOS; g++) {
        gpio_value(h, g, (uint16_t)(f[5u + g] & 0xFFFFu), &o->gpio);
        o->gpio.ready |= (uint8_t)(BIT(f[5u + g], 16) << g);
        o->gpio_ot |= (uint8_t)(BIT(f[5u + g], 17) << g);
    }
    o->trim_ok = BIT(f[12], 17) != 0u;
    o->gpio.vtref_ready = BIT(f[12], 16) != 0u;
    o->gpio.vtref_raw = (uint16_t)(f[12] & 0xFFFFu);
    o->gpio.vtref_uv = l9963e_conv_cell_uv(o->gpio.vtref_raw);
    /* frame 14: GPIO3_UT at bit 17 down to GPIO9_UT at bit 11 */
    o->gpio_ut = 0u;
    for (g = 0u; g < L9963E_GPIOS; g++) {
        o->gpio_ut |= (uint8_t)(BIT(f[13], 17u - (uint32_t)g) << g);
    }
    o->bal_on = BIT(f[13], 10) != 0u;
    o->eof_bal = BIT(f[13], 9) != 0u;
    o->gpio.chip_overtemp = BIT(f[13], 8) != 0u;
    o->gpio.chip_temp_mdegc = l9963e_conv_tempchip_mdegc((uint8_t)(f[13] & 0xFFu));
}

/* ---- read-out ------------------------------------------------------------------ */

l9963e_status_t l9963e_meas_read_cells(l9963e_t *h, uint8_t dev, l9963e_cells_t *out)
{
    uint32_t f[18];
    l9963e_status_t st;
    if ((h == NULL) || (out == NULL)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_burst_read(h, dev, L9963E_BURST_CMD_0X78, f);
    if (st == L9963E_OK) {
        l9963e_decode_burst_78(h, f, out);
    }
    return st;
}

l9963e_status_t l9963e_meas_read_gpios(l9963e_t *h, uint8_t dev, l9963e_gpios_t *out)
{
    l9963e_txn_t t;
    uint32_t v[L9963E_GPIOS + 2u];
    uint8_t g;
    l9963e_status_t st;

    if ((h == NULL) || (out == NULL) || (dev == 0u) || !l9963e_dev_ok(h, dev, false)) {
        return L9963E_ERR_PARAM;
    }
    l9963e_txn_begin(h, &t);
    for (g = 0u; g < L9963E_GPIOS; g++) {
        l9963e_txn_read(&t, dev, (uint8_t)(L9963E_REG_GPIO3_MEAS + g), &v[g]);
    }
    l9963e_txn_read(&t, dev, L9963E_REG_VTREF, &v[L9963E_GPIOS]);
    l9963e_txn_read(&t, dev, L9963E_REG_TEMPCHIP, &v[L9963E_GPIOS + 1u]);
    st = l9963e_txn_run(&t);
    if (st != L9963E_OK) {
        return st;
    }
    out->ready = 0u;
    for (g = 0u; g < L9963E_GPIOS; g++) {
        gpio_value(h, g, (uint16_t)(v[g] & 0xFFFFu), out);
        out->ready |= (uint8_t)(BIT(v[g], 16) << g);
    }
    out->vtref_raw = (uint16_t)(v[L9963E_GPIOS] & 0xFFFFu);
    out->vtref_uv = l9963e_conv_cell_uv(out->vtref_raw);
    out->vtref_ready = BIT(v[L9963E_GPIOS], 16) != 0u;
    out->chip_temp_mdegc = l9963e_conv_tempchip_mdegc((uint8_t)(v[L9963E_GPIOS + 1u] & 0xFFu));
    out->chip_overtemp = BIT(v[L9963E_GPIOS + 1u], 8) != 0u;
    return L9963E_OK;
}

l9963e_status_t l9963e_meas_read_aux(l9963e_t *h, uint8_t dev, l9963e_aux_t *out)
{
    uint32_t f[18];
    l9963e_status_t st;
    if ((h == NULL) || (out == NULL)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_burst_read(h, dev, L9963E_BURST_CMD_0X7B, f);
    if (st == L9963E_OK) {
        l9963e_decode_burst_7b(h, f, out);
    }
    return st;
}

l9963e_status_t l9963e_meas_convert_and_read(l9963e_t *h, uint8_t dev, l9963e_cells_t *out)
{
    l9963e_conv_opts_t o = { true, false, false, false, false };
    l9963e_status_t st = l9963e_meas_start(h, 0u, &o);
    if (st == L9963E_OK) {
        st = l9963e_meas_wait(h, 0u);
    }
    if (st == L9963E_OK) {
        st = l9963e_meas_read_cells(h, dev, out);
    }
    return st;
}
