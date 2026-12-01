/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_current.c
 * @brief Current sense, coulomb counter and over-current limits.
 */
#include "l9963e_internal.h"
#include "l9963e/l9963e_current.h"
#include "l9963e/l9963e_conv.h"

l9963e_status_t l9963e_cc_enable(l9963e_t *h, uint8_t dev, bool enable)
{
    l9963e_status_t st;
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    if (enable && (h->cfg.current.shunt_uohm == 0u)) {
        return l9963e_fail(h, L9963E_ERR_CONFIG, dev, L9963E_REG_CSA_GPIO_MSK);
    }
    st = l9963e_reg_update(h, dev, L9963E_REG_CSA_GPIO_MSK, L9963E_CSA_GPIO_MSK_COULOMBCOUNTER_EN_MSK,
                           enable ? L9963E_CSA_GPIO_MSK_COULOMBCOUNTER_EN_MSK : 0u);
    if ((st == L9963E_OK) && (dev == 0u)) {
        h->cfg.current.coulomb_counter_enable = enable;
    }
    return st;
}

l9963e_status_t l9963e_cc_reset(l9963e_t *h, uint8_t dev)
{
    uint32_t f[18];
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    return l9963e_burst_read(h, dev, L9963E_BURST_CMD_0X7B, f);
}

l9963e_status_t l9963e_cc_read(l9963e_t *h, uint8_t dev, l9963e_aux_t *out)
{
    return l9963e_meas_read_aux(h, dev, out);
}

l9963e_status_t l9963e_current_read(l9963e_t *h, uint8_t dev, bool synchronous, int32_t *ma)
{
    uint32_t v = 0u;
    l9963e_status_t st;
    if ((h == NULL) || (ma == NULL)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_read(h, dev, synchronous ? L9963E_REG_IBATTERY_SYNCH : L9963E_REG_IBATTERY_CALIB, &v);
    if (st == L9963E_OK) {
        *ma = l9963e_conv_current_ma(v, h->cfg.current.shunt_uohm);
    }
    return st;
}

l9963e_status_t l9963e_current_set_limits(l9963e_t *h, uint8_t dev, uint32_t normal_ma, uint32_t sleep_ma)
{
    l9963e_status_t st;
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_write(h, dev, L9963E_REG_CSA_THRESH_NORM,
                          l9963e_conv_ovc_norm_code(normal_ma, h->cfg.current.shunt_uohm));
    if (st == L9963E_OK) {
        st = l9963e_reg_update(h, dev, L9963E_REG_CSA_GPIO_MSK, L9963E_CSA_GPIO_MSK_ADC_OVC_CURR_THRESHOLD_SLEEP_MSK,
                               L9963E_FIELD_VAL(L9963E_CSA_GPIO_MSK_ADC_OVC_CURR_THRESHOLD_SLEEP,
                                                l9963e_conv_ovc_sleep_code(sleep_ma, h->cfg.current.shunt_uohm)));
    }
    if ((st == L9963E_OK) && (dev == 0u)) {
        h->cfg.current.ovc_normal_ma = normal_ma;
        h->cfg.current.ovc_sleep_ma = sleep_ma;
    }
    return st;
}
