/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_gpio.c
 * @brief GPIO configuration, digital I/O, limits and faults.
 */
#include "l9963e_internal.h"
#include "l9963e/l9963e_gpio.h"
#include "l9963e/l9963e_conv.h"

#define GPIO_FIRST (3u)
#define GPIO_LAST (9u)

static bool gpio_ok(uint8_t gpio)
{
    return (gpio >= GPIO_FIRST) && (gpio <= GPIO_LAST);
}

static uint32_t conf_code(l9963e_gpio_mode_t m)
{
    if (m == L9963E_GPIO_DIGITAL_IN) {
        return 2u;
    }
    if (m == L9963E_GPIO_DIGITAL_OUT) {
        return 3u;
    }
    return 0u;
}

l9963e_status_t l9963e_gpio_set_mode(l9963e_t *h, uint8_t dev, uint8_t gpio, l9963e_gpio_mode_t mode)
{
    const uint8_t i = (uint8_t)(gpio - GPIO_FIRST);
    const uint8_t pos = (uint8_t)((uint32_t)L9963E_GPIO9_3_CONF_GPIO3_CONFIG_POS + (2u * (uint32_t)i));
    l9963e_status_t st;
    if ((h == NULL) || !gpio_ok(gpio) || ((uint32_t)mode > (uint32_t)L9963E_GPIO_DIGITAL_OUT)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_update(h, dev, L9963E_REG_GPIO9_3_CONF, 3u << pos, conf_code(mode) << pos);
    if (st == L9963E_OK) {
        st = l9963e_reg_update(h, dev, (uint8_t)(L9963E_REG_GPIO3_MEAS + i), L9963E_GPIO3_MEAS_RATIO_ABS_3_SEL_MSK,
                               (mode == L9963E_GPIO_ANALOG_RATIO) ? L9963E_GPIO3_MEAS_RATIO_ABS_3_SEL_MSK : 0u);
    }
    if ((st == L9963E_OK) && (dev == 0u)) {
        h->cfg.gpio.pin[i].mode = mode;
    }
    return st;
}

l9963e_status_t l9963e_gpio_write(l9963e_t *h, uint8_t dev, uint8_t gpio, bool level)
{
    /* GPO3on is bit 11 ... GPO9on bit 17 */
    const uint8_t pos = (uint8_t)(L9963E_GPOXON_AND_GPI93_GPO3ON_POS + (gpio - GPIO_FIRST));
    if ((h == NULL) || !gpio_ok(gpio)) {
        return L9963E_ERR_PARAM;
    }
    return l9963e_reg_update(h, dev, L9963E_REG_GPOXON_AND_GPI93, 1u << pos, level ? (1u << pos) : 0u);
}

l9963e_status_t l9963e_gpio_read_inputs(l9963e_t *h, uint8_t dev, uint8_t *levels)
{
    uint32_t v = 0u;
    l9963e_status_t st;
    if ((h == NULL) || (levels == NULL)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_read(h, dev, L9963E_REG_GPOXON_AND_GPI93, &v);
    if (st == L9963E_OK) {
        *levels = (uint8_t)((v >> L9963E_GPOXON_AND_GPI93_GPI3_POS) & 0x7Fu); /* GPI3 bit 2 .. GPI9 bit 8 */
    }
    return st;
}

l9963e_status_t l9963e_gpio_set_limits(l9963e_t *h, uint8_t dev, uint8_t gpio, uint16_t ut_limit, uint16_t ot_limit)
{
    const uint8_t i = (uint8_t)(gpio - GPIO_FIRST);
    uint32_t ut;
    uint32_t ot;
    l9963e_status_t st;
    if ((h == NULL) || !gpio_ok(gpio) || (ot_limit > ut_limit)) {
        return L9963E_ERR_PARAM;
    }
    if (h->cfg.gpio.pin[i].mode == L9963E_GPIO_ANALOG_ABS) {
        ut = l9963e_conv_gpio_thr_code_abs(ut_limit);
        ot = l9963e_conv_gpio_thr_code_abs(ot_limit);
    } else if (h->cfg.gpio.pin[i].mode == L9963E_GPIO_ANALOG_RATIO) {
        if ((ut_limit > 10000u) || (ot_limit > 10000u)) {
            return L9963E_ERR_PARAM;
        }
        ut = l9963e_conv_gpio_thr_code_ratio(ut_limit);
        ot = l9963e_conv_gpio_thr_code_ratio(ot_limit);
    } else {
        return l9963e_fail(h, L9963E_ERR_STATE, dev, (uint8_t)(L9963E_REG_GPIO3_THR + i)); /* digital pin */
    }
    st = l9963e_reg_write(h, dev, (uint8_t)(L9963E_REG_GPIO3_THR + i), (ot << 9) | ut);
    if ((st == L9963E_OK) && (dev == 0u)) {
        h->cfg.gpio.pin[i].ut_limit = ut_limit;
        h->cfg.gpio.pin[i].ot_limit = ot_limit;
    }
    return st;
}

l9963e_status_t l9963e_gpio_faults(l9963e_t *h, uint8_t dev, l9963e_gpio_faults_t *f)
{
    static const uint8_t regs[3] = { L9963E_REG_VGPIO_OT_UT, L9963E_REG_GPIO_FASTCHG_OT, L9963E_REG_GPIO_BIST_FAIL };
    uint32_t v[3];
    l9963e_status_t st;
    if ((h == NULL) || (f == NULL)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_read_multi(h, dev, regs, v, 3u);
    if (st != L9963E_OK) {
        return st;
    }
    f->ut = (uint8_t)(v[0] & 0x7Fu);              /* GPIO3_UT bit 0 .. GPIO9_UT bit 6 */
    f->ot = (uint8_t)((v[0] >> 7) & 0x7Fu);       /* GPIO3_OT bit 7 .. GPIO9_OT bit 13 */
    f->fastchg_ot = (uint8_t)(v[1] & 0x7Fu);
    f->open = (uint8_t)((v[1] >> 7) & 0x7Fu);
    f->short_gpo = (uint8_t)((v[2] >> 11) & 0x7Fu); /* GPO3short bit 11 .. GPO9short bit 17 */
    return L9963E_OK;
}
