/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_port.h
 * @brief Platform interface: the only thing you implement to run the library on a new MCU.
 *
 * The library never touches hardware directly. It calls the functions in
 * ::l9963e_port_t, each with your @c ctx pointer, so several chains on several
 * SPI buses can coexist without global state.
 *
 * Minimum port: @ref l9963e_port_t::spi_xfer and @ref l9963e_port_t::time_us.
 * Everything else is optional; leave it NULL and set the matching capability to
 * false. The library then adapts its strategy (see docs/timing.md):
 *
 * | You provide                    | Answer strategy used                                      |
 * |--------------------------------|-----------------------------------------------------------|
 * | spi_xfer + time_us             | pipelined out-of-frame (n reads cost n + 1 frames)        |
 * | + TXEN pin (L9963T)            | pipelined, final answer fetched without a new command      |
 * | + TXEN and BNE pins (L9963T)   | event driven: wait for BNE instead of worst-case delays   |
 *
 * See docs/porting.md for a step-by-step guide and examples/ for ports.
 */
#ifndef L9963E_PORT_H
#define L9963E_PORT_H

#include "l9963e_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Physical layer between MCU and the first L9963E. */
typedef enum {
    L9963E_PHY_L9963T = 0, /**< MCU SPI -> L9963T transceiver (slave mode) -> isoSPI chain (default) */
    L9963E_PHY_DIRECT_SPI  /**< MCU SPI -> first L9963E with SPIEN = 1 (master unit) */
} l9963e_phy_t;

/** Pins the library may drive or sample. All are optional. */
typedef enum {
    L9963E_PIN_TXEN = 0, /**< out, L9963T TXEN: 1 = frames on SDI are transmitted, 0 = only read the RX queue */
    L9963E_PIN_ISOFREQ,  /**< out, L9963T ISOFREQ: 1 = fast (2.66 Mbps), 0 = slow (333 kbps) */
    L9963E_PIN_TXAMP,    /**< out, L9963T TXAMP: 1 = high amplitude */
    L9963E_PIN_DIS,      /**< out, L9963T DIS: 1 = transceiver in low-power mode, 0 = enabled */
    L9963E_PIN_BNE,      /**< in,  L9963T BNE: 1 = RX queue holds at least one answer */
    L9963E_PIN_FAULT,    /**< in,  FAULT line from the bottom L9963E (1 = fault) */
    L9963E_PIN_COUNT
} l9963e_pin_t;

/** Log levels passed to l9963e_port_t::log. */
typedef enum {
    L9963E_LOG_ERROR = 0,
    L9963E_LOG_WARN,
    L9963E_LOG_INFO,
    L9963E_LOG_DEBUG
} l9963e_log_level_t;

/** What the platform can do. */
typedef struct {
    l9963e_phy_t phy;    /**< physical layer */
    bool has_txen;       /**< pin_write(L9963E_PIN_TXEN) works */
    bool has_bne;        /**< pin_read(L9963E_PIN_BNE) works */
    bool has_isofreq;    /**< pin_write(L9963E_PIN_ISOFREQ) works */
    bool has_txamp;      /**< pin_write(L9963E_PIN_TXAMP) works */
    bool has_dis;        /**< pin_write(L9963E_PIN_DIS) works */
    bool hw_inter_frame; /**< the SPI peripheral already guarantees the inter-frame gap: library does not wait */
    /** Resolution of time_us() in microseconds (0 or 1 = exact). Every wait is extended by it,
     *  so a coarse counter never shortens a datasheet minimum (e.g. 20 for a 50 kHz timer). */
    uint16_t time_res_us;
    /** Time between a level change of TXEN/ISOFREQ/TXAMP/DIS and the next chip select.
     *  0 = default 2000 ns (L9963T: TTXEN_DEGLITCH 687.5 ns + RC filter 700 ns, DS13590 3.2.1.6).
     *  Increase it if your GPIO needs longer to settle. */
    uint16_t pin_setup_ns;
} l9963e_port_caps_t;

/**
 * @brief Platform functions. Keep the instance alive as long as the handle uses it.
 */
typedef struct {
    void *ctx; /**< passed unchanged as first argument of every callback */

    /**
     * Full-duplex transfer of @p len bytes inside ONE chip-select window:
     * assert CS, clock tx out while clocking rx in, release CS.
     * @p len is always a multiple of 5 (one or more 40-bit frames).
     * Return L9963E_OK or L9963E_ERR_PORT. Required.
     */
    l9963e_status_t (*spi_xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len);

    /** Free-running microsecond counter (wrap-around allowed). Required. */
    uint32_t (*time_us)(void *ctx);

    /** Busy or sleeping wait. Optional: if NULL the library spins on time_us(). */
    void (*delay_us)(void *ctx, uint32_t us);

    /** Drive an output pin (see ::l9963e_pin_t). Optional. */
    void (*pin_write)(void *ctx, l9963e_pin_t pin, bool level);

    /** Sample an input pin (see ::l9963e_pin_t). Optional. */
    bool (*pin_read)(void *ctx, l9963e_pin_t pin);

    /** Mutual exclusion around a transaction (RTOS / multi-core). Optional, both or none. */
    void (*lock)(void *ctx);
    void (*unlock)(void *ctx); /**< see lock */

    /** Diagnostic text output. Optional. */
    void (*log)(void *ctx, l9963e_log_level_t level, const char *msg);

    l9963e_port_caps_t caps; /**< capabilities of this port */
} l9963e_port_t;

#ifdef __cplusplus
}
#endif

#endif /* L9963E_PORT_H */
