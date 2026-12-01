/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_ring.h
 * @brief Dual access ring: a second L9963T at the top of the chain (DS 4.2.3, 6.11.3).
 *
 * Wiring: the bottom L9963T (the port of l9963e_init()) goes to ISOL of device 1 as
 * usual, a second L9963T on its own chip select goes to ISOH of device n. Every
 * L9963E accepts commands on both ports and answers in both directions, so with one
 * open cable each device is still reachable from one of the two ends.
 *
 * @code
 *   cfg.chain.dual_ring = true;              // top device keeps ISOH on
 *   l9963e_init(&h, &bottom_port, &cfg);
 *   l9963e_ring_attach(&h, &top_port);       // before l9963e_chain_start()
 *   l9963e_chain_start_blocking(&h);         // addresses from the bottom, then checks the ring
 *
 *   // cyclically (e.g. 1 Hz) or after an error:
 *   l9963e_ring_status_t rs;
 *   l9963e_ring_check(&h, &rs);
 *   if (!rs.intact) { ... redundancy lost: rs.open_after tells where ... }
 * @endcode
 *
 * What the library does:
 *  - Start-up addresses the chain from the bottom transceiver (DS Figure 7), with
 *    isotx_en_h = 1 on the top device, and checks the ring at the end.
 *  - Every access is routed per device: normally everything goes through the bottom
 *    transceiver; devices above an open cable go through the top one (status.route_top).
 *    Transactions with devices on both sides are split, broadcasts go out on both ends.
 *  - With cfg.chain.ring_failover (default on) a transaction that fails with a link error
 *    triggers l9963e_ring_check() and is repeated once if the routing changed - the
 *    application sees no error when a cable opens during operation.
 *  - Switching between the transceivers drains the RX queue of the one taken into use:
 *    with an intact ring each transceiver also receives the frames of the other.
 *  - Keep-alive (l9963e_keepalive) reaches both halves of an open ring.
 *
 * Limits:
 *  - Addressing works only from the bottom: an unaddressed device has port H off, so
 *    devices above an open cable cannot be numbered after a power-up. Start-up with an
 *    open ring fails like without ring; after an MCU reset with the chain still awake
 *    (cfg.chain.reset_on_init = false) the devices on both sides are found and kept.
 *  - Broadcasts are not answered behind an L9963T, so a broadcast sent just before a
 *    cable opens reaches only the devices below the break without any error. Example:
 *    the first conversion after the break returns data that is not fresh
 *    (l9963e_cells_t::ready = 0) for the devices above it; the next one is complete.
 *    Configuration writes are always read back, so they are not affected.
 *  - The FAULT line is read on the bottom port only.
 *  - Both ports must use the same time base (time_us); lock/unlock and log of the
 *    bottom port are used for both.
 */
#ifndef L9963E_RING_H
#define L9963E_RING_H

#include "l9963e_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Attach the top transceiver. Call after l9963e_init() and before l9963e_chain_start().
 *
 * Drives TXEN high and ISOFREQ low on the top transceiver (start-up levels).
 * @param top port of the second L9963T (L9963E_PHY_L9963T), must stay valid
 * @retval L9963E_OK
 * @retval L9963E_ERR_PARAM  NULL, missing spi_xfer/time_us, or a port that is not an L9963T
 * @retval L9963E_ERR_CONFIG cfg.chain.dual_ring is false
 * @retval L9963E_ERR_STATE  the chain was already started
 */
l9963e_status_t l9963e_ring_attach(l9963e_t *h, const l9963e_port_t *top);

/** true once l9963e_ring_attach() succeeded. */
bool l9963e_ring_attached(const l9963e_t *h);

/**
 * @brief Probe the ring from both ends and update the routing.
 *
 * Reads the chip ID of device 1, 2, ... through the bottom transceiver until one does not
 * answer, then n, n-1, ... through the top transceiver until one does not answer or the
 * bottom part is reached (only device n if the bottom reached everything). Costs about
 * n + 1 register reads with an intact ring. Call it cyclically to notice a lost redundancy
 * and to move the routing back after a repaired cable.
 *
 * @param[out] status result (may be NULL); also kept in l9963e_ring_get_status()
 * @retval L9963E_OK        every device is reachable (ring intact or open at one point)
 * @retval L9963E_ERR_TIMEOUT some device is reachable from neither end (status.lost_mask)
 * @retval L9963E_ERR_STATE  no ring attached
 */
l9963e_status_t l9963e_ring_check(l9963e_t *h, l9963e_ring_status_t *status);

/** Result of the last l9963e_ring_check() (also run by the start-up and by the failover). */
l9963e_ring_status_t l9963e_ring_get_status(const l9963e_t *h);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_RING_H */
