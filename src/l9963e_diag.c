/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_diag.c
 * @brief Diagnostics, self tests, trimming and NVM.
 */
#include "l9963e_internal.h"
#include "l9963e/l9963e_diag.h"
#include "l9963e/l9963e_meas.h"

#define BIT(v, n) ((((uint32_t)(v)) >> (n)) & 1u)
#define B(v, n) (BIT((v), (n)) != 0u)

#define T_NVM_OP_US (10000u)       /* TNVM_OP, DS Table 52 */
#define T_VCOM_UP_FIRST_US (8000u) /* timeout_VCOM_UP_first, DS Table 11 */
#define T_FIL_H_SHORT_US (300u)    /* FAULTH filter per device, DS Table 37 */
#define NVM_KEY1 (0x1572Fu)
#define NVM_KEY2 (0x1602Fu)
#define NVM_MAX_WRITES (32u)

/* ---- burst 0x7A (DS Table 25) ---------------------------------------------- */

void l9963e_decode_burst_7a(const uint32_t f[13], l9963e_faults_t *o)
{
    o->ovr_latch = B(f[0], 17);
    o->tcycle_ovf = B(f[0], 16);
    o->sense_plus_open = B(f[0], 15);
    o->sense_minus_open = B(f[0], 14);
    o->ot_chip = B(f[0], 13);
    o->vana_ov = B(f[0], 12);
    o->vdig_ov = B(f[0], 11);
    o->vtref_uv = B(f[0], 10);
    o->vtref_ov = B(f[0], 9);
    o->vreg_uv = B(f[0], 8);
    o->vreg_ov = B(f[0], 7);
    o->vcom_ov = B(f[0], 6);
    o->vcom_uv = B(f[0], 5);
    o->wake_source = (uint8_t)(f[0] & 0x1Fu);

    o->loss_agnd = B(f[1], 17);
    o->loss_dgnd = B(f[1], 16);
    o->loss_cgnd = B(f[1], 15);
    o->loss_gndref = B(f[1], 14);
    o->trim_ok = B(f[1], 13);
    o->cc_overflow = B(f[1], 12);
    o->eob_time_error = B(f[1], 11);
    o->gpio_fastchg_ot = (uint8_t)((f[1] >> 4) & 0x7Fu);                 /* GPIO3 at bit 4 */
    o->gpio_open = (uint8_t)(((f[1] & 0xFu) << 3) |                     /* GPIO6..9 at bits 0..3 */
                             (BIT(f[2], 15) | (BIT(f[2], 16) << 1) | (BIT(f[2], 17) << 2))); /* GPIO3..5 */

    o->eeprom_dwnld_done = B(f[2], 14);
    o->bal_open = (uint16_t)(f[2] & 0x3FFFu);

    o->vbat_comp_bist_fail = B(f[3], 17);
    o->vreg_comp_bist_fail = B(f[3], 16);
    o->vcom_comp_bist_fail = B(f[3], 15);
    o->vtref_comp_bist_fail = B(f[3], 14);
    o->bal_short = (uint16_t)(f[3] & 0x3FFFu);

    o->eeprom_crc_err_cal_ff = B(f[4], 17);
    o->hwsc_done = B(f[4], 16);
    o->vbat_open = B(f[4], 15);
    o->cell_open = (uint16_t)(f[4] & 0x7FFFu);

    o->eeprom_crc_err_sect0 = B(f[5], 17);
    o->comm_timeout = B(f[5], 16);
    o->eeprom_crc_err_cal_ram = B(f[5], 15);
    o->ram_crc_err = B(f[5], 14);
    o->cell_uv = (uint16_t)(f[5] & 0x3FFFu);

    o->vbatt_wrn_ov = B(f[6], 17);
    o->vbatt_wrn_uv = B(f[6], 16);
    o->vbattcrit_uv = B(f[6], 15);
    o->vsum_uv = B(f[6], 14);
    o->cell_ov = (uint16_t)(f[6] & 0x3FFFu);

    o->bal_on = B(f[7], 17);
    o->eof_bal = B(f[7], 16);
    o->vbattcrit_ov = B(f[7], 15);
    o->vsum_ov = B(f[7], 14);
    o->gpio_ot = (uint8_t)((f[7] >> 7) & 0x7Fu);
    o->gpio_ut = (uint8_t)(f[7] & 0x7Fu);

    o->gpo_on = (uint8_t)(((f[8] >> 14) & 0xFu) | (((f[9] >> 14) & 0x7u) << 4));
    o->cell_bal_uv = (uint16_t)(f[8] & 0x3FFFu);

    o->fault_l_line = B(f[9], 17);
    o->gpo_short = (uint8_t)((f[9] >> 7) & 0x7Fu);
    o->gpio_bist_fail = (uint8_t)(f[9] & 0x7Fu);

    o->heartbeat_fault = B(f[10], 17);
    o->faulth_line_fault = B(f[10], 16);
    o->faulth_en = B(f[10], 15);
    o->heartbeat_en = B(f[10], 14);
    o->mux_bist_fail = (uint16_t)(f[10] & 0x3FFFu);

    o->ovc_sleep = B(f[11], 17);
    o->heartbeat_cycle = (uint8_t)((f[11] >> 14) & 0x7u);
    o->bal_comp_hs_fail = (uint8_t)((f[11] >> 7) & 0x7Fu);
    o->bal_comp_ls_fail = (uint8_t)(f[11] & 0x7Fu);

    o->ovc_norm = B(f[12], 17);
    o->osc_fail = B(f[12], 16);
    o->clk_mon_en = B(f[12], 15);
    o->clk_mon_init_done = B(f[12], 14);
    o->open_bist_fail = (uint16_t)(f[12] & 0x3FFFu);
}

bool l9963e_faults_any(const l9963e_faults_t *f)
{
    const bool regulator = f->vana_ov || f->vdig_ov || f->vtref_uv || f->vtref_ov || f->vreg_uv || f->vreg_ov ||
                           f->vcom_ov || f->vcom_uv;
    const bool ground = f->loss_agnd || f->loss_dgnd || f->loss_cgnd || f->loss_gndref;
    const bool memory = !f->trim_ok || f->eeprom_crc_err_cal_ff || f->eeprom_crc_err_sect0 ||
                        f->eeprom_crc_err_cal_ram || f->ram_crc_err;
    const bool bist = f->vbat_comp_bist_fail || f->vreg_comp_bist_fail || f->vcom_comp_bist_fail ||
                      f->vtref_comp_bist_fail || (f->mux_bist_fail != 0u) || (f->open_bist_fail != 0u) ||
                      (f->gpio_bist_fail != 0u) || (f->bal_comp_hs_fail != 0u) || (f->bal_comp_ls_fail != 0u);
    const bool cells = (f->cell_uv != 0u) || (f->cell_ov != 0u) || (f->cell_open != 0u) || (f->cell_bal_uv != 0u) ||
                       f->vbat_open || f->vsum_uv || f->vsum_ov || f->vbattcrit_uv || f->vbattcrit_ov ||
                       f->vbatt_wrn_uv || f->vbatt_wrn_ov;
    const bool balancing = (f->bal_open != 0u) || (f->bal_short != 0u) || f->eob_time_error;
    const bool gpio = (f->gpio_ot != 0u) || (f->gpio_ut != 0u) || (f->gpio_open != 0u) || (f->gpio_fastchg_ot != 0u) ||
                      (f->gpo_short != 0u);
    const bool current = f->sense_plus_open || f->sense_minus_open || f->ovc_norm || f->ovc_sleep || f->cc_overflow;
    const bool other = f->ovr_latch || f->tcycle_ovf || f->ot_chip || f->comm_timeout || f->heartbeat_fault ||
                       f->faulth_line_fault || f->osc_fail;
    return regulator || ground || memory || bist || cells || balancing || gpio || current || other;
}

l9963e_status_t l9963e_diag_read(l9963e_t *h, uint8_t dev, l9963e_faults_t *f)
{
    uint32_t fr[18];
    l9963e_status_t st;
    if ((h == NULL) || (f == NULL)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_burst_read(h, dev, L9963E_BURST_CMD_0X7A, fr);
    if (st == L9963E_OK) {
        l9963e_decode_burst_7a(fr, f);
    }
    return st;
}

l9963e_status_t l9963e_diag_clear(l9963e_t *h, uint8_t dev)
{
    /* latched (clear-on-read) fault registers; measurement registers are left alone */
    static const uint8_t s_latched[] = {
        L9963E_REG_ADCV_CONV,     L9963E_REG_FAULTMASK2,      L9963E_REG_CSA_GPIO_MSK,   L9963E_REG_TEMPCHIP,
        L9963E_REG_FAULTS1,       L9963E_REG_FAULTS2,         L9963E_REG_BAL_OPEN,       L9963E_REG_BAL_SHORT,
        L9963E_REG_CELL_OPEN,     L9963E_REG_VCELL_UV,        L9963E_REG_VCELL_OV,       L9963E_REG_VGPIO_OT_UT,
        L9963E_REG_VCELL_BAL_UV,  L9963E_REG_GPIO_FASTCHG_OT, L9963E_REG_MUX_BIST_FAIL,  L9963E_REG_BIST_COMP,
        L9963E_REG_OPEN_BIST_FAIL, L9963E_REG_GPIO_BIST_FAIL,
    };
    uint32_t v[sizeof(s_latched)];
    uint8_t d;
    uint8_t first;
    uint8_t last;
    l9963e_status_t st = L9963E_OK;
    if ((h == NULL) || !l9963e_dev_ok(h, dev, true)) {
        return L9963E_ERR_PARAM;
    }
    first = (dev == 0u) ? 1u : dev;
    last = (dev == 0u) ? h->cfg.chain.n_devices : dev;
    for (d = first; (d <= last) && (st == L9963E_OK); d++) {
        st = l9963e_reg_read_multi(h, d, s_latched, v, (uint8_t)sizeof(s_latched));
    }
    return st;
}

/* ---- active tests --------------------------------------------------------- */

static l9963e_status_t convert(l9963e_t *h, uint8_t dev, const l9963e_conv_opts_t *o)
{
    l9963e_status_t st = l9963e_meas_start(h, dev, o);
    if (st == L9963E_OK) {
        st = l9963e_meas_wait(h, dev);
    }
    return st;
}

l9963e_status_t l9963e_diag_open_wire(l9963e_t *h, uint8_t dev, uint16_t *open_mask)
{
    static const l9963e_conv_opts_t o = { false, false, true, false, false };
    static const uint8_t regs[2] = { L9963E_REG_CELL_OPEN, L9963E_REG_ADCV_CONV };
    uint32_t v[2];
    l9963e_status_t st;
    if ((h == NULL) || (open_mask == NULL) || (dev == 0u)) {
        return L9963E_ERR_PARAM;
    }
    st = convert(h, dev, &o);
    if (st == L9963E_OK) {
        /* reading ADCV_CONV also releases a configuration override (OVR_LATCH) */
        st = l9963e_reg_read_multi(h, dev, regs, v, 2u);
    }
    if (st == L9963E_OK) {
        *open_mask = (uint16_t)(v[0] & 0x7FFFu);
    }
    return st;
}

l9963e_status_t l9963e_diag_hwsc(l9963e_t *h, uint8_t dev, l9963e_bist_t *out)
{
    static const l9963e_conv_opts_t o = { true, false, false, false, true };
    static const uint8_t regs[5] = { L9963E_REG_MUX_BIST_FAIL, L9963E_REG_BIST_COMP, L9963E_REG_OPEN_BIST_FAIL,
                                     L9963E_REG_GPIO_BIST_FAIL, L9963E_REG_ADCV_CONV };
    uint32_t v[5];
    l9963e_status_t st;
    if ((h == NULL) || (out == NULL) || (dev == 0u)) {
        return L9963E_ERR_PARAM;
    }
    st = convert(h, dev, &o);
    if (st == L9963E_OK) {
        st = l9963e_reg_read_multi(h, dev, regs, v, 5u);
    }
    if (st == L9963E_OK) {
        out->done = L9963E_FIELD_GET(v[0], L9963E_MUX_BIST_FAIL_HWSC_DONE) != 0u;
        out->mux_fail = (uint16_t)L9963E_FIELD_GET(v[0], L9963E_MUX_BIST_FAIL_MUX_BIST_FAIL);
        out->comp_fail = v[1];
        out->open_fail = (uint16_t)L9963E_FIELD_GET(v[2], L9963E_OPEN_BIST_FAIL_OPEN_BIST_FAIL);
        out->gpio_fail = (uint8_t)L9963E_FIELD_GET(v[3], L9963E_GPIO_BIST_FAIL_GPIO_BIST_FAIL);
        out->vtref_fail = L9963E_FIELD_GET(v[3], L9963E_GPIO_BIST_FAIL_VTREF_BIST_FAIL) != 0u;
    }
    return st;
}

/* one pass of the PCB open procedure for even (@p even) or odd cells */
static l9963e_status_t pcb_pass(l9963e_t *h, uint8_t dev, bool even, uint32_t settle_us, int32_t drop[L9963E_CELLS])
{
    uint32_t cur = L9963E_NCYCLE_PROG_1_PCB_OPEN_EN_ODD_CURR_MSK;
    l9963e_cells_t a;
    l9963e_cells_t b;
    l9963e_status_t st;

    if (even) {
        cur = L9963E_NCYCLE_PROG_1_PCB_OPEN_EN_EVEN_CURR_MSK;
    }
    st = convert(h, dev, NULL); /* 1. without current */
    if (st == L9963E_OK) {
        st = l9963e_meas_read_cells(h, dev, &a);
    }
    if (st == L9963E_OK) { /* 2. diagnostic current on */
        st = l9963e_reg_update(h, dev, L9963E_REG_NCYCLE_PROG_1, cur, cur);
    }
    if (st == L9963E_OK) { /* 3. settle, 4. convert again */
        l9963e_delay(h, settle_us);
        st = convert(h, dev, NULL);
    }
    if (st == L9963E_OK) {
        st = l9963e_meas_read_cells(h, dev, &b);
    }
    /* 5. current off - always */
    {
        const l9963e_status_t off = l9963e_reg_update(h, dev, L9963E_REG_NCYCLE_PROG_1, cur, 0u);
        if (st == L9963E_OK) {
            st = off;
        }
    }
    if (st == L9963E_OK) { /* 6. evaluate: cell n+1 is even when n is odd */
        uint8_t c;
        for (c = 0u; c < L9963E_CELLS; c++) {
            const bool odd_index = ((c & 1u) != 0u);
            if ((odd_index && even) || (!odd_index && !even)) {
                drop[c] = (int32_t)a.uv[c] - (int32_t)b.uv[c];
            }
        }
    }
    return st;
}

l9963e_status_t l9963e_diag_pcb_open(l9963e_t *h, uint8_t dev, uint32_t settle_us, int32_t drop_uv[L9963E_CELLS])
{
    l9963e_status_t st;
    if ((h == NULL) || (drop_uv == NULL) || (dev == 0u)) {
        return L9963E_ERR_PARAM;
    }
    st = pcb_pass(h, dev, true, settle_us, drop_uv);
    if (st == L9963E_OK) {
        st = pcb_pass(h, dev, false, settle_us, drop_uv); /* 7. repeat for odd cells */
    }
    return st;
}

static l9963e_status_t fault_seen(l9963e_t *h, bool *seen)
{
    uint32_t v = 0u;
    l9963e_status_t st = L9963E_OK;
    if (h->port_main->pin_read != NULL) { /* FAULT comes from the bottom device */
        *seen = h->port_main->pin_read(h->port_main->ctx, L9963E_PIN_FAULT);
    } else {
        st = l9963e_reg_read(h, 1u, L9963E_REG_FAULTS1, &v);
        *seen = L9963E_FIELD_GET(v, L9963E_FAULTS1_FAULT_L_LINE_STATUS) != 0u;
    }
    return st;
}

l9963e_status_t l9963e_diag_fault_line(l9963e_t *h, bool *ok)
{
    const uint8_t top = (h != NULL) ? h->cfg.chain.n_devices : 0u;
    const uint32_t wait = (uint32_t)top * (T_FIL_H_SHORT_US + 100u) + 1000u;
    bool on = false;
    bool off = true;
    l9963e_status_t st;

    if ((h == NULL) || (ok == NULL)) {
        return L9963E_ERR_PARAM;
    }
    if ((top > 1u) && !h->cfg.fault_line.faulth_enable) {
        return l9963e_fail(h, L9963E_ERR_STATE, 0u, L9963E_REG_DEV_GEN_CFG); /* nothing would propagate */
    }
    st = l9963e_reg_update(h, top, L9963E_REG_DEV_GEN_CFG, L9963E_DEV_GEN_CFG_FAULTL_FORCE_MSK,
                           L9963E_DEV_GEN_CFG_FAULTL_FORCE_MSK);
    if (st == L9963E_OK) {
        l9963e_delay(h, wait);
        st = fault_seen(h, &on);
    }
    {
        const l9963e_status_t rel = l9963e_reg_update(h, top, L9963E_REG_DEV_GEN_CFG, L9963E_DEV_GEN_CFG_FAULTL_FORCE_MSK, 0u);
        if (st == L9963E_OK) {
            st = rel;
        }
    }
    if (st == L9963E_OK) {
        l9963e_delay(h, wait);
        st = l9963e_diag_clear(h, 0u); /* FaultHline_fault latches of the units in between */
    }
    if (st == L9963E_OK) {
        st = fault_seen(h, &off);
    }
    *ok = (st == L9963E_OK) && on && !off;
    return st;
}

/* ---- trimming / NVM ------------------------------------------------------- */

l9963e_status_t l9963e_diag_trim_status(l9963e_t *h, uint8_t dev, l9963e_trim_status_t *s)
{
    static const uint8_t regs[2] = { L9963E_REG_FAULTMASK2, L9963E_REG_BAL_3 };
    uint32_t v[2];
    l9963e_status_t st;
    if ((h == NULL) || (s == NULL)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_read_multi(h, dev, regs, v, 2u);
    if (st == L9963E_OK) {
        s->download_done = L9963E_FIELD_GET(v[0], L9963E_FAULTMASK2_EEPROM_DWNLD_DONE) != 0u;
        s->download_tried = L9963E_FIELD_GET(v[0], L9963E_FAULTMASK2_TRIM_DWNL_TRIED) != 0u;
        s->trim_ok = L9963E_FIELD_GET(v[0], L9963E_FAULTMASK2_TRIMMCALOK) != 0u;
        s->crc_err_sect0 = L9963E_FIELD_GET(v[0], L9963E_FAULTMASK2_EEPROM_CRC_ERR_SECT_0) != 0u;
        s->crc_err_cal_ram = L9963E_FIELD_GET(v[0], L9963E_FAULTMASK2_EEPROM_CRC_ERR_CAL_RAM) != 0u;
        s->crc_err_cal_ff = L9963E_FIELD_GET(v[0], L9963E_FAULTMASK2_EEPROM_CRC_ERR_CAL_FF) != 0u;
        s->ram_crc_err = L9963E_FIELD_GET(v[0], L9963E_FAULTMASK2_RAM_CRC_ERR) != 0u;
        s->first_powerup_done = L9963E_FIELD_GET(v[1], L9963E_BAL_3_FIRST_WUP_DONE) != 0u;
    }
    return st;
}

l9963e_status_t l9963e_trimming_retrigger(l9963e_t *h, uint8_t dev)
{
    const uint32_t m = L9963E_BAL_3_TRIMMING_RETRIGGER_MSK;
    l9963e_status_t st;
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_update(h, dev, L9963E_REG_BAL_3, m, m);
    if (st == L9963E_OK) {
        l9963e_delay(h, T_NVM_OP_US);
        st = l9963e_reg_update(h, dev, L9963E_REG_BAL_3, m, 0u);
    }
    if (st == L9963E_OK) {
        l9963e_delay(h, T_VCOM_UP_FIRST_US); /* no conversion before this (DS 4.11.25) */
    }
    return st;
}

l9963e_status_t l9963e_nvm_read(l9963e_t *h, uint8_t dev, uint16_t data[7], uint8_t *write_count)
{
    static const uint8_t regs[8] = { L9963E_REG_NVM_RD_1, L9963E_REG_NVM_RD_2, L9963E_REG_NVM_RD_3,
                                     L9963E_REG_NVM_RD_4, L9963E_REG_NVM_RD_5, L9963E_REG_NVM_RD_6,
                                     L9963E_REG_NVM_RD_7, L9963E_REG_NVM_CMD_CNTR };
    uint32_t v[8];
    l9963e_status_t st;
    if ((h == NULL) || (data == NULL) || (dev == 0u)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_trimming_retrigger(h, dev);
    if (st == L9963E_OK) {
        st = l9963e_reg_read_multi(h, dev, regs, v, 8u);
    }
    if (st == L9963E_OK) {
        uint8_t i;
        for (i = 0u; i < 7u; i++) {
            data[i] = (uint16_t)(v[i] & 0xFFFFu);
        }
        if (write_count != NULL) {
            *write_count = (uint8_t)L9963E_FIELD_GET(v[7], L9963E_NVM_CMD_CNTR_NVM_CNTR);
        }
    }
    return st;
}

#if L9963E_ENABLE_NVM_WRITE
static l9963e_status_t nvm_operation(l9963e_t *h, uint8_t dev, uint32_t oper)
{
    l9963e_txn_t t;
    uint32_t v = 0u;
    l9963e_status_t st;

    l9963e_txn_begin(h, &t);
    l9963e_txn_write(&t, dev, L9963E_REG_NVM_CMD_CNTR,
                     L9963E_FIELD_VAL(L9963E_NVM_CMD_CNTR_NVM_OPER, oper) | L9963E_NVM_CMD_CNTR_NVM_PROGRAM_MSK);
    l9963e_txn_write(&t, dev, L9963E_REG_NVM_UNLCK_PRG, NVM_KEY1);
    l9963e_txn_write(&t, dev, L9963E_REG_NVM_UNLCK_PRG, NVM_KEY2);
    st = l9963e_txn_run(&t);
    if (st != L9963E_OK) {
        return st;
    }
    l9963e_delay(h, T_NVM_OP_US);
    {
        bool done = false;
        uint32_t waited = 0u;
        while (!done) {
            st = l9963e_reg_read(h, dev, L9963E_REG_NVM_CMD_CNTR, &v);
            if ((st != L9963E_OK) || (L9963E_FIELD_GET(v, L9963E_NVM_CMD_CNTR_NVM_WR_BUSY) == 0u)) {
                done = true;
            } else if (waited > (2u * T_NVM_OP_US)) {
                st = l9963e_fail(h, L9963E_ERR_TIMEOUT, dev, L9963E_REG_NVM_CMD_CNTR);
                done = true;
            } else {
                l9963e_delay(h, 1000u);
                waited += 1000u;
            }
        }
    }
    {
        const l9963e_status_t off = l9963e_reg_write(h, dev, L9963E_REG_NVM_CMD_CNTR, 0u); /* NVM_PROGRAM = 0 */
        if (st == L9963E_OK) {
            st = off;
        }
    }
    return st;
}

l9963e_status_t l9963e_nvm_write(l9963e_t *h, uint8_t dev, const uint16_t data[7])
{
    l9963e_txn_t t;
    uint16_t old[7];
    uint8_t count = NVM_MAX_WRITES;
    uint8_t i;
    l9963e_status_t st;
    if ((h == NULL) || (data == NULL) || (dev == 0u) || !l9963e_dev_ok(h, dev, false)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_nvm_read(h, dev, old, &count);
    if (st != L9963E_OK) {
        return st;
    }
    if (count >= NVM_MAX_WRITES) {
        /* DS 4.10.3: never erase again once the counter is used up */
        return l9963e_fail(h, L9963E_ERR_STATE, dev, L9963E_REG_NVM_CMD_CNTR);
    }
    st = nvm_operation(h, dev, 2u); /* erase */
    if (st != L9963E_OK) {
        return st;
    }
    l9963e_txn_begin(h, &t);
    for (i = 0u; i < 7u; i++) {
        l9963e_txn_write(&t, dev, (uint8_t)(L9963E_REG_NVM_WR_1 + i), data[i]); /* echo verified */
    }
    st = l9963e_txn_run(&t);
    if (st == L9963E_OK) {
        st = nvm_operation(h, dev, 3u); /* write */
    }
    if (st == L9963E_OK) {
        uint16_t back[7];
        st = l9963e_nvm_read(h, dev, back, NULL);
        for (i = 0u; (i < 7u) && (st == L9963E_OK); i++) {
            if (back[i] != data[i]) {
                st = l9963e_fail(h, L9963E_ERR_READBACK, dev, (uint8_t)(L9963E_REG_NVM_RD_1 + i));
            }
        }
    }
    return st;
}
#endif /* L9963E_ENABLE_NVM_WRITE */
