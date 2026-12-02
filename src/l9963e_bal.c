/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_bal.c
 * @brief Passive cell balancing.
 */
#include "l9963e_internal.h"
#include "l9963e/l9963e_bal.h"
#include "l9963e/l9963e_conv.h"

#define BAL_ON_CODE (2u) /* BALx = 10 -> balancing enabled */

/* BalCell14_7act: BAL(7+k) at bit 2k; BalCell6_1act: BAL(1+k) at bit 4+2k */
static void cell_mask_to_regs(uint16_t mask, uint32_t *r14_7, uint32_t *r6_1)
{
    uint8_t c;
    *r14_7 = 0u;
    *r6_1 = 0u;
    for (c = 0u; c < L9963E_CELLS; c++) {
        if ((mask & ((uint32_t)1u << c)) != 0u) {
            if (c >= 6u) {
                *r14_7 |= (uint32_t)BAL_ON_CODE << (2u * ((uint32_t)c - 6u));
            } else {
                *r6_1 |= (uint32_t)BAL_ON_CODE << (4u + (2u * (uint32_t)c));
            }
        }
    }
}

static uint16_t regs_to_cell_mask(uint32_t r14_7, uint32_t r6_1)
{
    uint8_t c;
    uint16_t m = 0u;
    for (c = 0u; c < L9963E_CELLS; c++) {
        const uint32_t code = (c >= 6u) ? ((r14_7 >> (2u * ((uint32_t)c - 6u))) & 3u)
                                        : ((r6_1 >> (4u + (2u * (uint32_t)c))) & 3u);
        if (code == BAL_ON_CODE) {
            m |= (uint16_t)((uint32_t)1u << c);
        }
    }
    return m;
}

/* Balancing mode and timer resolution of one device: l9963e_bal_set_mode() may set them per
 * device, so the shadow copy of BAL_2 decides; the configuration only for dev 0 or when the
 * shadow is unknown. */
static void dev_bal_mode(const l9963e_t *h, uint8_t dev, l9963e_bal_mode_t *mode, bool *fine)
{
    uint32_t bal2 = 0u;
    *mode = h->cfg.balancing.mode;
    *fine = h->cfg.balancing.timer_fine;
    if ((dev != 0u) && l9963e_shadow_get(h, dev, L9963E_REG_BAL_2, &bal2)) {
        *mode = (l9963e_bal_mode_t)L9963E_FIELD_GET(bal2, L9963E_BAL_2_BALMODE);
        *fine = L9963E_FIELD_GET(bal2, L9963E_BAL_2_TIMEDBALACC) != 0u;
    }
}

l9963e_status_t l9963e_bal_set_mode(l9963e_t *h, uint8_t dev, l9963e_bal_mode_t mode, bool fine)
{
    const uint32_t mask = L9963E_BAL_2_BALMODE_MSK | L9963E_BAL_2_TIMEDBALACC_MSK;
    l9963e_status_t st;
    if ((h == NULL) || ((mode != L9963E_BAL_MANUAL) && (mode != L9963E_BAL_TIMED))) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_update(h, dev, L9963E_REG_BAL_2, mask,
                           L9963E_FIELD_VAL(L9963E_BAL_2_BALMODE, (uint32_t)mode) |
                               L9963E_FIELD_VAL(L9963E_BAL_2_TIMEDBALACC, fine ? 1u : 0u));
    if ((st == L9963E_OK) && (dev == 0u)) {
        h->cfg.balancing.mode = mode;
        h->cfg.balancing.timer_fine = fine;
    }
    return st;
}

l9963e_status_t l9963e_bal_set_cells(l9963e_t *h, uint8_t dev, uint16_t mask)
{
    l9963e_txn_t t;
    uint32_t r14_7;
    uint32_t r6_1;
    if ((h == NULL) || ((mask & ~0x3FFFu) != 0u) || !l9963e_dev_ok(h, dev, true)) {
        return L9963E_ERR_PARAM;
    }
    cell_mask_to_regs(mask, &r14_7, &r6_1);
    l9963e_txn_begin(h, &t);
    l9963e_txn_write(&t, dev, L9963E_REG_BALCELL14_7ACT, r14_7);
    l9963e_txn_write(&t, dev, L9963E_REG_BALCELL6_1ACT, r6_1);
    return l9963e_txn_run(&t);
}

/* ThrTimedBalCell: cells 13/14 in Bal_2 ... cells 1/2 in Bal_8; even cell at bit 8, odd at bit 0 */
static uint8_t thr_reg(uint8_t cell)
{
    return (uint8_t)((uint32_t)L9963E_REG_BAL_8 - (((uint32_t)cell - 1u) / 2u));
}

static uint8_t thr_pos(uint8_t cell)
{
    return ((cell & 1u) == 0u) ? 8u : 0u;
}

l9963e_status_t l9963e_bal_set_time(l9963e_t *h, uint8_t dev, uint8_t cell, uint32_t seconds)
{
    uint32_t code;
    l9963e_bal_mode_t mode;
    bool fine;
    if ((h == NULL) || (cell < 1u) || (cell > L9963E_CELLS)) {
        return L9963E_ERR_PARAM;
    }
    dev_bal_mode(h, dev, &mode, &fine); /* the step (4 s / 512 s) the device really uses */
    code = l9963e_conv_bal_time_code(seconds, fine);
    return l9963e_reg_update(h, dev, thr_reg(cell), 0x7Fu << thr_pos(cell), code << thr_pos(cell));
}

l9963e_status_t l9963e_bal_set_times(l9963e_t *h, uint8_t dev, const uint32_t seconds[L9963E_CELLS])
{
    uint8_t c;
    l9963e_status_t st = L9963E_OK;
    if ((h == NULL) || (seconds == NULL)) {
        return L9963E_ERR_PARAM;
    }
    for (c = 1u; (c <= L9963E_CELLS) && (st == L9963E_OK); c++) {
        st = l9963e_bal_set_time(h, dev, c, seconds[c - 1u]);
    }
    return st;
}

static l9963e_status_t write_start_stop(l9963e_t *h, uint8_t dev, bool start)
{
    const uint32_t mask = L9963E_BAL_1_BAL_START_MSK | L9963E_BAL_1_BAL_STOP_MSK;
    uint32_t v = L9963E_BAL_1_BAL_STOP_MSK;
    if (start) {
        v = L9963E_BAL_1_BAL_START_MSK;
    }
    return l9963e_reg_update(h, dev, L9963E_REG_BAL_1, mask, v);
}

l9963e_status_t l9963e_bal_stop(l9963e_t *h, uint8_t dev)
{
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    return write_start_stop(h, dev, false);
}

l9963e_status_t l9963e_bal_start(l9963e_t *h, uint8_t dev)
{
    l9963e_status_t st;
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    /* DS 4.7.3: a finished task must be reset with bal_stop before a new start */
    st = write_start_stop(h, dev, false);
    if (st == L9963E_OK) {
        st = write_start_stop(h, dev, true);
    }
    return st;
}

l9963e_status_t l9963e_bal_set_silent(l9963e_t *h, uint8_t dev, bool enable)
{
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    if (enable) {
        l9963e_bal_mode_t mode;
        bool fine;
        dev_bal_mode(h, dev, &mode, &fine);
        if (mode != L9963E_BAL_TIMED) {
            return l9963e_fail(h, L9963E_ERR_STATE, dev, L9963E_REG_BAL_1); /* DS 4.7.4 */
        }
    }
    return l9963e_reg_update(h, dev, L9963E_REG_BAL_1, L9963E_BAL_1_SLP_BAL_CONF_MSK,
                             L9963E_FIELD_VAL(L9963E_BAL_1_SLP_BAL_CONF, enable ? 1u : 0u));
}

l9963e_status_t l9963e_bal_info(l9963e_t *h, uint8_t dev, l9963e_bal_info_t *info)
{
    static const uint8_t regs[3] = { L9963E_REG_BAL_1, L9963E_REG_BALCELL14_7ACT, L9963E_REG_BALCELL6_1ACT };
    uint32_t v[3];
    l9963e_status_t st;
    if ((h == NULL) || (info == NULL)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_read_multi(h, dev, regs, v, 3u);
    if (st != L9963E_OK) {
        return st;
    }
    {
        const uint32_t state = ((L9963E_FIELD_GET(v[2], L9963E_BALCELL6_1ACT_BAL_ON) << 1) |
                                L9963E_FIELD_GET(v[2], L9963E_BALCELL6_1ACT_EOF_BAL)) & 3u;
        info->state = (l9963e_bal_status_t)state;
    }
    info->selected = regs_to_cell_mask(v[1], v[2]);
    info->timer = (uint8_t)L9963E_FIELD_GET(v[0], L9963E_BAL_1_TIMEDBALTIMER);
    info->wd_timer = (uint8_t)L9963E_FIELD_GET(v[0], L9963E_BAL_1_WDTIMEDBALTIMER);
    info->silent_enabled = L9963E_FIELD_GET(v[0], L9963E_BAL_1_SLP_BAL_CONF) != 0u;
    return L9963E_OK;
}

l9963e_status_t l9963e_bal_balance(l9963e_t *h, uint8_t dev, uint16_t mask)
{
    l9963e_status_t st;
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    st = write_start_stop(h, dev, false);
    if ((st == L9963E_OK) && (mask != 0u)) {
        st = l9963e_bal_set_cells(h, dev, mask);
        if (st == L9963E_OK) {
            st = write_start_stop(h, dev, true);
        }
    }
    return st;
}
