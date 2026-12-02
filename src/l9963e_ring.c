/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_ring.c
 * @brief Dual access ring: second L9963T at the top of the chain, ring check and routing.
 *
 * The transceiver switching, the per-device routing of transactions and the automatic
 * failover live in the link layer (l9963e_link.c); this file finds out which device is
 * reachable from which end.
 */
#include <string.h>

#include "l9963e_internal.h"
#include "l9963e/l9963e_ring.h"

l9963e_status_t l9963e_ring_attach(l9963e_t *h, const l9963e_port_t *top)
{
    if ((h == NULL) || (top == NULL) || (top->spi_xfer == NULL) || (top->time_us == NULL)) {
        return L9963E_ERR_PARAM;
    }
    /* the ring needs an L9963T at both ends: a master unit (direct SPI) has no port H access */
    if ((h->port_main->caps.phy != L9963E_PHY_L9963T) || (top->caps.phy != L9963E_PHY_L9963T)) {
        return L9963E_ERR_PARAM;
    }
    if (!h->cfg.chain.dual_ring) {
        return L9963E_ERR_CONFIG;
    }
    if ((h->chain_state != L9963E_CHAIN_OFF) || h->ring.attached) {
        return L9963E_ERR_STATE;
    }
    h->ring.other.port = top;
    h->ring.other.link_mode = (top->caps.has_bne && top->caps.has_txen) ? L9963E_LINK_BNE : L9963E_LINK_PIPELINED;
    h->ring.other.txen_level = true;
    h->ring.other.pin_pending = false;
    h->ring.other.t_pin_us = top->time_us(top->ctx);
    h->ring.active = 0u;
    h->ring.route_top = 0u;
    h->ring.in_check = false;
    (void)memset(&h->ring.status, 0, sizeof(h->ring.status));
    h->ring.status.open_after = L9963E_RING_NO_BREAK;
    h->ring.attached = true;
    /* start-up levels like l9963e_init() does for the bottom transceiver */
    if (top->caps.has_txen && (top->pin_write != NULL)) {
        top->pin_write(top->ctx, L9963E_PIN_TXEN, true);
        h->ring.other.pin_pending = true;
    }
    if (top->caps.has_isofreq && (top->pin_write != NULL)) {
        top->pin_write(top->ctx, L9963E_PIN_ISOFREQ, h->iso_freq == L9963E_ISO_FAST);
        h->ring.other.pin_pending = true;
    }
    h->ring.other.t_pin_us = top->time_us(top->ctx);
    return L9963E_OK;
}

bool l9963e_ring_attached(const l9963e_t *h)
{
    return (h != NULL) && h->ring.attached;
}

/* read the chip ID of device d through one transceiver */
static bool answers(l9963e_t *h, uint8_t d, uint8_t path)
{
    l9963e_txn_t t;
    uint32_t v = 0u;
    l9963e_txn_begin(h, &t);
    l9963e_txn_read(&t, d, L9963E_REG_DEV_GEN_CFG, &v);
    return (l9963e_txn_run_path_locked(&t, path) == L9963E_OK) &&
           (L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_CHIP_ID) == d);
}

l9963e_status_t l9963e_ring_check_locked(l9963e_t *h, l9963e_ring_status_t *status)
{
    const uint8_t n = h->cfg.chain.n_devices;
    const uint32_t all = l9963e_all_mask(n);
    l9963e_ring_status_t rs;
    uint8_t d;

    (void)memset(&rs, 0, sizeof(rs));
    h->ring.in_check = true;
    /* from the bottom: 1, 2, ... until the first silent device (nothing above it answers) */
    for (d = 1u; d <= n; d++) {
        if (!answers(h, d, 0u)) {
            break;
        }
        rs.bottom_mask |= L9963E_DEVBIT(d);
    }
    /* from the top: n, n-1, ... until a silent device or the part the bottom reaches;
     * with the bottom reaching everything only device n (closes the loop) */
    for (d = n; d >= 1u; d--) {
        const bool reached = ((rs.bottom_mask & L9963E_DEVBIT(d)) != 0u) && ((rs.bottom_mask != all) || (d != n));
        if (reached || !answers(h, d, 1u)) {
            break;
        }
        rs.top_mask |= L9963E_DEVBIT(d);
    }
    h->ring.in_check = false;

    rs.checked = true;
    rs.route_top = rs.top_mask & ~rs.bottom_mask;
    rs.lost_mask = all & ~(rs.bottom_mask | rs.top_mask);
    rs.intact = (rs.bottom_mask == all) && ((rs.top_mask & L9963E_DEVBIT(n)) != 0u);
    if (rs.bottom_mask != all) {
        /* the bottom part is contiguous from device 1: the cable above its last device is open */
        uint8_t k = 0u;
        while ((k < n) && ((rs.bottom_mask & L9963E_DEVBIT((uint32_t)k + 1u)) != 0u)) {
            k++;
        }
        rs.open_after = k;
    } else if (!rs.intact) {
        rs.open_after = n; /* device n - top transceiver (or the top transceiver itself) */
    } else {
        rs.open_after = L9963E_RING_NO_BREAK;
    }
    h->ring.route_top = rs.route_top;
    h->ring.status = rs;
    if (status != NULL) {
        *status = rs;
    }
    if (rs.lost_mask != 0u) {
        uint8_t lowest_lost = 0u;
        while ((lowest_lost < n) && ((rs.lost_mask & L9963E_DEVBIT((uint32_t)lowest_lost + 1u)) == 0u)) {
            lowest_lost++;
        }
        return l9963e_fail(h, L9963E_ERR_TIMEOUT, (uint8_t)(lowest_lost + 1u), L9963E_REG_DEV_GEN_CFG);
    }
    return L9963E_OK;
}

l9963e_status_t l9963e_ring_check(l9963e_t *h, l9963e_ring_status_t *status)
{
    l9963e_status_t st;
    if (h == NULL) {
        return L9963E_ERR_PARAM;
    }
    if (!h->ring.attached) {
        return L9963E_ERR_STATE;
    }
    l9963e_lock(h);
    st = l9963e_ring_check_locked(h, status);
    l9963e_unlock(h);
    return st;
}

l9963e_ring_status_t l9963e_ring_get_status(const l9963e_t *h)
{
    return h->ring.status;
}
