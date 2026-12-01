/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_trace.h
 * @brief Record the complete bus traffic of a port and replay it later.
 *
 * Recorder (target and host, no stdio): wraps your real port and passes every call
 * through, writing one text line per event to a sink you provide (UART, SD card, RAM).
 *
 * Replay (host): a port that answers from a recorded trace. Running the same application
 * code against it must produce exactly the same frames; any difference is reported with
 * the line number. A trace taken on real hardware (including its glitches) thus becomes a
 * permanent regression test (test/traces/).
 *
 * Trace format, one event per line:
 * @code
 *   # l9963e trace v1
 *   C <phy> <txen> <bne> <isofreq> <txamp> <dis> <hw_inter_frame>   port capabilities
 *   X <t_us> <tx hex> <rx hex>                                      spi_xfer (time after the transfer)
 *   W <pin> <level>                                                 pin_write
 *   R <pin> <level>                                                 pin_read and its result
 *   D <us>                                                          delay_us
 *   E <status>                                                      spi_xfer returned an error
 * @endcode
 */
#ifndef L9963E_TRACE_H
#define L9963E_TRACE_H

#include <stddef.h>

#include "l9963e/l9963e.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Longest line the recorder writes (an 18-frame burst in one transfer), incl. terminator. */
#define L9963E_TRACE_LINE_MAX (16u + 2u * 2u * 18u * L9963E_FRAME_LEN + 8u)

/** Receives one line (without newline, NUL terminated). */
typedef void (*l9963e_trace_sink_t)(void *user, const char *line);

/** Recorder state. Use l9963e_trace_rec_port() as the port of l9963e_init(). */
typedef struct {
    l9963e_port_t port;          /**< the recording port (ctx = this struct) */
    const l9963e_port_t *inner;  /**< your real port */
    l9963e_trace_sink_t sink;
    void *user;
    uint32_t events;             /**< lines written (without header) */
    char line[L9963E_TRACE_LINE_MAX];
} l9963e_trace_rec_t;

/** Wrap @p inner; writes the header lines immediately. */
void l9963e_trace_rec_init(l9963e_trace_rec_t *r, const l9963e_port_t *inner, l9963e_trace_sink_t sink, void *user);

/** The recording port to pass to l9963e_init(). */
const l9963e_port_t *l9963e_trace_rec_port(l9963e_trace_rec_t *r);

/** Replay state. */
typedef struct {
    l9963e_port_t port;    /**< the replaying port (ctx = this struct) */
    const char *text;      /**< complete trace text */
    size_t len;
    size_t pos;            /**< read position */
    uint32_t line_no;      /**< line of the last event consumed */
    uint32_t now_us;       /**< virtual time */
    uint32_t events;       /**< events consumed */
    bool failed;           /**< a mismatch happened; every further transfer fails */
    char error[128];       /**< description of the first mismatch */
} l9963e_trace_replay_t;

/**
 * @brief Prepare a replay of @p text (not copied, must stay valid).
 * @retval L9963E_ERR_PARAM no valid header / capability line
 */
l9963e_status_t l9963e_trace_replay_init(l9963e_trace_replay_t *p, const char *text, size_t len);

/** The replaying port to pass to l9963e_init(). */
const l9963e_port_t *l9963e_trace_replay_port(l9963e_trace_replay_t *p);

/** true if every recorded transfer has been replayed and nothing differed. */
bool l9963e_trace_replay_complete(const l9963e_trace_replay_t *p);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_TRACE_H */
