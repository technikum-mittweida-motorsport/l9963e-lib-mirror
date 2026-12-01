/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_limits.h
 * @brief Change protection limits at run time (cell, stack, balancing under-voltage).
 *
 * The initial values come from ::l9963e_config_t; these setters change single
 * limits later (e.g. different limits while charging) and keep the stored
 * configuration consistent. GPIO limits: l9963e_gpio_set_limits(),
 * over-current: l9963e_current_set_limits().
 */
#ifndef L9963E_LIMITS_H
#define L9963E_LIMITS_H

#include "l9963e_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Cell over-/under-voltage limits in mV (22.784 mV steps). dev 0 = all. */
l9963e_status_t l9963e_limits_set_vcell(l9963e_t *h, uint8_t dev, uint16_t ov_mv, uint16_t uv_mv);

/** Stack (sum of cells) limits in mV (364.544 mV steps). dev 0 = all. */
l9963e_status_t l9963e_limits_set_vsum(l9963e_t *h, uint8_t dev, uint32_t ov_mv, uint32_t uv_mv);

/** Balancing stops on cells below @p mv (Vcell_bal_UV_delta_thr). dev 0 = all. */
l9963e_status_t l9963e_limits_set_bal_uv(l9963e_t *h, uint8_t dev, uint16_t mv);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_LIMITS_H */
