/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_gpio.h
 * @brief GPIO3..GPIO9: mode, digital I/O, temperature limits and faults (DS §4.9).
 *
 * GPIOs are addressed by their datasheet number 3..9. In all masks bit n means
 * GPIO n+3 (bit 0 = GPIO3).
 */
#ifndef L9963E_GPIO_H
#define L9963E_GPIO_H

#include "l9963e_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** GPIO fault latches of one device (cleared by reading). */
typedef struct {
    uint8_t ot;          /**< over-temperature: voltage below the OT limit */
    uint8_t ut;          /**< under-temperature: voltage above the UT limit */
    uint8_t open;        /**< open input (GPIO open check) */
    uint8_t fastchg_ot;  /**< fast-charge over-temperature */
    uint8_t short_gpo;   /**< output shorted (GPOxshort) */
} l9963e_gpio_faults_t;

/** Change the use of one GPIO (also switches ratiometric/absolute measurement). dev 0 = all. */
l9963e_status_t l9963e_gpio_set_mode(l9963e_t *h, uint8_t dev, uint8_t gpio, l9963e_gpio_mode_t mode);

/** Drive a GPIO configured as DIGITAL_OUT. dev 0 = all. */
l9963e_status_t l9963e_gpio_write(l9963e_t *h, uint8_t dev, uint8_t gpio, bool level);

/** Read the digital input levels of GPIO3..9 (bit n = GPIO n+3). */
l9963e_status_t l9963e_gpio_read_inputs(l9963e_t *h, uint8_t dev, uint8_t *levels);

/**
 * @brief Set the temperature limits of one analog GPIO. dev 0 = all.
 * Units as in ::l9963e_gpio_config_t: mV (absolute) or 1/10000 of VTREF (ratiometric).
 */
l9963e_status_t l9963e_gpio_set_limits(l9963e_t *h, uint8_t dev, uint8_t gpio, uint16_t ut_limit, uint16_t ot_limit);

/** Read (and thereby clear) the GPIO fault latches of one device. */
l9963e_status_t l9963e_gpio_faults(l9963e_t *h, uint8_t dev, l9963e_gpio_faults_t *f);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_GPIO_H */
