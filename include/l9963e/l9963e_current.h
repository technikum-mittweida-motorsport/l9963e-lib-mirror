/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_current.h
 * @brief Current sense, coulomb counter and over-current limits (DS §4.6, §4.13).
 *
 * Coulomb counting: enable once, then read periodically (at least every 1 s
 * to avoid overflow, DS §4.13.1). Every read returns the charge since the
 * previous read and resets the counter:
 * @code
 *   l9963e_cc_enable(&h, 1u, true);
 *   l9963e_cc_reset(&h, 1u);
 *   every second:  l9963e_cc_read(&h, 1u, &aux);   q += aux.cc_charge_uc;
 * @endcode
 */
#ifndef L9963E_CURRENT_H
#define L9963E_CURRENT_H

#include "l9963e_core.h"
#include "l9963e_meas.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Enable or disable the coulomb counter (does not reset it, DS 4.13.1). dev 0 = all. */
l9963e_status_t l9963e_cc_enable(l9963e_t *h, uint8_t dev, bool enable);

/** Reset accumulator and sample counter (burst 0x7B, data discarded). */
l9963e_status_t l9963e_cc_reset(l9963e_t *h, uint8_t dev);

/** Read and reset the coulomb counter; @p out also contains currents and GPIOs. */
l9963e_status_t l9963e_cc_read(l9963e_t *h, uint8_t dev, l9963e_aux_t *out);

/**
 * @brief Read the current.
 * @param synchronous true: sample of the last voltage conversion (CUR_INST_Synch),
 *                    false: latest continuous sample (CUR_INST_calib)
 */
l9963e_status_t l9963e_current_read(l9963e_t *h, uint8_t dev, bool synchronous, int32_t *ma);

/**
 * @brief Over-current limits in mA (0 = maximum) for Normal state and cyclic wake-up.
 * Converted with cfg.current.shunt_uohm. dev 0 = all.
 */
l9963e_status_t l9963e_current_set_limits(l9963e_t *h, uint8_t dev, uint32_t normal_ma, uint32_t sleep_ma);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_CURRENT_H */
