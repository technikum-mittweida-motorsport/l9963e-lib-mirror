/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_chain.h
 * @brief Chain life cycle: start-up (wake-up + addressing), configuration,
 *        link speed, sleep and reset.
 *
 * Start-up is a non-blocking state machine so it fits into a cyclic main loop:
 * @code
 *   l9963e_chain_start(&h);
 *   // every loop iteration:
 *   st = l9963e_chain_poll(&h);   // L9963E_ERR_BUSY while running
 * @endcode
 * Sequence (DS §4.1.2.2, Figure 7, plus recovery):
 *  1. probe: is the chain still awake from before an MCU reset? (tries slow AND
 *     fast, because the L9963T ISOFREQ pin falls back to slow after a reset)
 *  2. if awake and cfg.chain.reset_on_init: soft reset + go-to-sleep (one frame)
 *  3. for X = 1..N: wake-up read to device 2, wait TWAKEUP, broadcast
 *     chip_ID = X / isotx_en_h = 1 / slow, read back device X
 *  4. switch to the configured speed, configure the top device, optional lock
 *  5. write the complete configuration (l9963e_config_apply) and verify it
 */
#ifndef L9963E_CHAIN_H
#define L9963E_CHAIN_H

#include "l9963e_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** FSMstatus field of the FSM register. */
typedef enum {
    L9963E_FSM_SLEEP = 1u,
    L9963E_FSM_INIT = 2u,
    L9963E_FSM_NORMAL = 4u,
    L9963E_FSM_CYCLIC_WAKEUP = 8u
} l9963e_fsm_t;

/** Last wake-up source (FSM register bits 4..0). */
typedef struct {
    bool gpio7;
    bool spi;
    bool isoline;
    bool faulth;
    bool cyclic;
} l9963e_wake_source_t;

/** Begin the start-up sequence (no blocking). */
l9963e_status_t l9963e_chain_start(l9963e_t *h);

/**
 * @brief Advance the start-up sequence. Call repeatedly.
 * @retval L9963E_ERR_BUSY still running
 * @retval L9963E_OK      chain addressed, configured and verified
 * @retval other          start-up failed (timeout etc.), see l9963e_last_error()
 */
l9963e_status_t l9963e_chain_poll(l9963e_t *h);

/** Start and poll until done (blocks up to cfg.timing.startup_timeout_ms). */
l9963e_status_t l9963e_chain_start_blocking(l9963e_t *h);

/** Current life-cycle state. */
l9963e_chain_state_t l9963e_chain_state(const l9963e_t *h);

/** Devices that answered with the right ID during the last start-up (bit n-1 = device n). */
uint32_t l9963e_chain_found_mask(const l9963e_t *h);

/**
 * @brief Write the complete configuration (h->cfg) into every device and verify it.
 *
 * Called by the start-up; call it yourself after l9963e_config_update() or to
 * restore a device that lost its configuration.
 */
l9963e_status_t l9963e_config_apply(l9963e_t *h);

/**
 * @brief Replace the configuration at run time and write it to the chain.
 * Chain geometry (n_devices) cannot change without a new start-up.
 */
l9963e_status_t l9963e_config_update(l9963e_t *h, const l9963e_config_t *cfg);

/**
 * @brief Find out whether (and at which speed) the chain answers, without changing it.
 * @param[out] responding bit mask of devices that answered with their own ID
 * @retval L9963E_OK at least device 1 answered; the link speed is set to the one that worked
 */
l9963e_status_t l9963e_chain_probe(l9963e_t *h, uint32_t *responding);

/**
 * @brief Change the isoSPI speed of the whole chain at run time.
 *
 * Datasheet order (L9963T §4.4, L9963E §4.1.2.2): set the L9963T pins first,
 * then switch all devices at once with a broadcast, then restore the
 * per-device settings of the top device. Fails with L9963E_ERR_STATE if
 * cfg.chain.lock_isofreq was set.
 */
l9963e_status_t l9963e_set_iso_freq(l9963e_t *h, l9963e_iso_freq_t freq);

/** Set the communication timeout (and whether it is disabled) on all devices. */
l9963e_status_t l9963e_set_comm_timeout(l9963e_t *h, l9963e_comm_timeout_t timeout, bool disable);

/**
 * @brief Send every device to sleep (GO2SLP broadcast).
 *
 * If the heartbeat is enabled, the datasheet procedure (§4.3.2) is followed to
 * avoid false FAULTH detections: heartbeat off, wait 4 ms, receiver on, sleep.
 * Balancing continues in Silent Balancing if configured.
 */
l9963e_status_t l9963e_chain_sleep(l9963e_t *h);

/**
 * @brief Send ONE device to sleep (GO2SLP to @p dev; 0 = all, same as l9963e_chain_sleep()).
 *
 * Note: a sleeping unit no longer forwards frames, so devices above it become
 * unreachable, and the next frame through it wakes it again. To put the whole
 * chain to sleep use l9963e_chain_sleep() (one broadcast) instead of a loop.
 * The chain state is set to OFF; a new l9963e_chain_start() is needed afterwards.
 */
l9963e_status_t l9963e_go_to_sleep(l9963e_t *h, uint8_t dev);

/**
 * @brief Soft reset (SW_RST). @p dev 0 = all devices.
 * Clears every register except CommTimeout, including the chip ID.
 * @param go_to_sleep also send GO2SLP in the same frame (recommended by DS §4.1.2)
 */
l9963e_status_t l9963e_soft_reset(l9963e_t *h, uint8_t dev, bool go_to_sleep);

/** Read the state machine status and last wake-up source of one device. */
l9963e_status_t l9963e_fsm_status(l9963e_t *h, uint8_t dev, l9963e_fsm_t *state, l9963e_wake_source_t *wake);

/**
 * @brief Refresh the communication timeout of the whole chain.
 * Reads the top device, so the frame passes every unit (DS §4.11.23).
 */
l9963e_status_t l9963e_keepalive(l9963e_t *h);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_CHAIN_H */
