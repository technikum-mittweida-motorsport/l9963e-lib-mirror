/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_bal.h
 * @brief Passive cell balancing (DS §4.7).
 *
 * Manual balancing (MCU decides start and stop):
 * @code
 *   l9963e_bal_balance(&h, dev, 0x0005u);  // balance cells 1 and 3, start
 *   ...
 *   l9963e_bal_balance(&h, dev, 0u);       // stop
 * @endcode
 * Timed balancing (each cell stops by itself, can continue while sleeping):
 * @code
 *   l9963e_bal_set_mode(&h, 0u, L9963E_BAL_TIMED, true);  // 4 s resolution
 *   l9963e_bal_set_time(&h, dev, 3u, 120u);                // cell 3: 2 minutes
 *   l9963e_bal_set_cells(&h, dev, 1u << 2);
 *   l9963e_bal_start(&h, dev);
 * @endcode
 * Bits in all cell masks: bit n = cell n+1.
 */
#ifndef L9963E_BAL_H
#define L9963E_BAL_H

#include "l9963e_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Balancing state machine (DS Table 42). */
typedef enum {
    L9963E_BAL_IDLE = 0u,      /**< not balancing */
    L9963E_BAL_OVER = 1u,      /**< finished: call l9963e_bal_stop() to return to idle */
    L9963E_BAL_ONGOING = 2u,   /**< balancing */
    L9963E_BAL_IMPOSSIBLE = 3u /**< invalid combination reported by the device */
} l9963e_bal_status_t;

/** Status details of one device. */
typedef struct {
    l9963e_bal_status_t state;
    uint16_t selected;    /**< cells programmed for balancing (BALx = 10) */
    uint8_t timer;        /**< TimedBalTimer (read only) */
    uint8_t wd_timer;     /**< WDTimedBalTimer, watchdog of manual balancing (read only) */
    bool silent_enabled;  /**< slp_bal_conf */
} l9963e_bal_info_t;

/** Select manual/timed mode and the timer resolution (dev 0 = all). */
l9963e_status_t l9963e_bal_set_mode(l9963e_t *h, uint8_t dev, l9963e_bal_mode_t mode, bool fine);

/** Program which cells balance (BALx = 10 for set bits, others off). dev 0 = all. */
l9963e_status_t l9963e_bal_set_cells(l9963e_t *h, uint8_t dev, uint16_t mask);

/**
 * @brief Timed balancing duration of one cell (rounded UP to 4 s or 512 s steps).
 * @param cell 1..14
 */
l9963e_status_t l9963e_bal_set_time(l9963e_t *h, uint8_t dev, uint8_t cell, uint32_t seconds);

/** Timed balancing durations of all 14 cells in one transaction (seconds[0] = cell 1). */
l9963e_status_t l9963e_bal_set_times(l9963e_t *h, uint8_t dev, const uint32_t seconds[L9963E_CELLS]);

/** Start balancing (bal_start = 1, bal_stop = 0). Resets a finished FSM first. dev 0 = all. */
l9963e_status_t l9963e_bal_start(l9963e_t *h, uint8_t dev);

/** Stop balancing and return the FSM to idle (bal_start = 0, bal_stop = 1). dev 0 = all. */
l9963e_status_t l9963e_bal_stop(l9963e_t *h, uint8_t dev);

/**
 * @brief Allow timed balancing to continue in Silent Balancing when the device sleeps.
 *
 * DS 4.1.5: GO2SLP or the communication timeout then leads to Silent Balancing instead of
 * Sleep. Any wake-up frame (or the FAULT line) ends it: the balancing stops and the device
 * returns to Normal - so do not talk to the chain while it should keep balancing.
 * Verified on hardware 2026-11-17. Requires timed mode on this device (else L9963E_ERR_STATE).
 */
l9963e_status_t l9963e_bal_set_silent(l9963e_t *h, uint8_t dev, bool enable);

/** Read the balancing state of one device. */
l9963e_status_t l9963e_bal_info(l9963e_t *h, uint8_t dev, l9963e_bal_info_t *info);

/**
 * @brief Convenience for manual balancing: select @p mask and start, or stop if @p mask is 0.
 *
 * Changing the cell selection of a running balancing requires stop + start
 * (DS §4.7.3: BALx changes are ignored while balancing) - done automatically.
 */
l9963e_status_t l9963e_bal_balance(l9963e_t *h, uint8_t dev, uint16_t mask);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_BAL_H */
