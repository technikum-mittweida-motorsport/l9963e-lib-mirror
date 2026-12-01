/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Trace recorder: a pass-through port that writes every event as one text line.
 * No stdio, no heap: usable on the target.
 */
#include "l9963e_trace.h"

static const char s_hex[] = "0123456789abcdef";

/* ---- tiny formatting helpers (no printf on the target) ----------------------------- */

static size_t put_char(char *buf, size_t pos, char c)
{
    if (pos + 1u < L9963E_TRACE_LINE_MAX) {
        buf[pos] = c;
        pos++;
    }
    return pos;
}

static size_t put_str(char *buf, size_t pos, const char *s)
{
    while (*s != '\0') {
        pos = put_char(buf, pos, *s);
        s++;
    }
    return pos;
}

static size_t put_u32(char *buf, size_t pos, uint32_t v)
{
    char tmp[10];
    size_t n = 0u;
    do {
        tmp[n] = (char)('0' + (char)(v % 10u));
        v /= 10u;
        n++;
    } while ((v != 0u) && (n < sizeof(tmp)));
    while (n > 0u) {
        n--;
        pos = put_char(buf, pos, tmp[n]);
    }
    return pos;
}

static size_t put_hex(char *buf, size_t pos, const uint8_t *data, size_t len)
{
    size_t i;
    for (i = 0u; i < len; i++) {
        pos = put_char(buf, pos, s_hex[(data[i] >> 4) & 0x0Fu]);
        pos = put_char(buf, pos, s_hex[data[i] & 0x0Fu]);
    }
    return pos;
}

static void emit(l9963e_trace_rec_t *r, size_t pos)
{
    r->line[pos] = '\0';
    r->sink(r->user, r->line);
    r->events++;
}

/* ---- the recording port ------------------------------------------------------------- */

static l9963e_status_t rec_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    l9963e_trace_rec_t *r = (l9963e_trace_rec_t *)ctx;
    const l9963e_status_t st = r->inner->spi_xfer(r->inner->ctx, tx, rx, len);
    size_t pos;
    if (st != L9963E_OK) {
        pos = put_str(r->line, 0u, "E ");
        pos = put_u32(r->line, pos, (uint32_t)st);
        emit(r, pos);
        return st;
    }
    pos = put_str(r->line, 0u, "X ");
    pos = put_u32(r->line, pos, r->inner->time_us(r->inner->ctx));
    pos = put_char(r->line, pos, ' ');
    pos = put_hex(r->line, pos, tx, len);
    pos = put_char(r->line, pos, ' ');
    pos = put_hex(r->line, pos, rx, len);
    emit(r, pos);
    return st;
}

static uint32_t rec_time(void *ctx)
{
    const l9963e_trace_rec_t *r = (const l9963e_trace_rec_t *)ctx;
    return r->inner->time_us(r->inner->ctx);
}

static void rec_delay(void *ctx, uint32_t us)
{
    l9963e_trace_rec_t *r = (l9963e_trace_rec_t *)ctx;
    size_t pos = put_str(r->line, 0u, "D ");
    pos = put_u32(r->line, pos, us);
    emit(r, pos);
    if (r->inner->delay_us != NULL) {
        r->inner->delay_us(r->inner->ctx, us);
    } else {
        const uint32_t t0 = r->inner->time_us(r->inner->ctx);
        while ((uint32_t)(r->inner->time_us(r->inner->ctx) - t0) < us) {
        }
    }
}

static void rec_pin_write(void *ctx, l9963e_pin_t pin, bool level)
{
    l9963e_trace_rec_t *r = (l9963e_trace_rec_t *)ctx;
    size_t pos = put_str(r->line, 0u, "W ");
    pos = put_u32(r->line, pos, (uint32_t)pin);
    pos = put_str(r->line, pos, level ? " 1" : " 0");
    emit(r, pos);
    if (r->inner->pin_write != NULL) {
        r->inner->pin_write(r->inner->ctx, pin, level);
    }
}

static bool rec_pin_read(void *ctx, l9963e_pin_t pin)
{
    l9963e_trace_rec_t *r = (l9963e_trace_rec_t *)ctx;
    const bool level = (r->inner->pin_read != NULL) && r->inner->pin_read(r->inner->ctx, pin);
    size_t pos = put_str(r->line, 0u, "R ");
    pos = put_u32(r->line, pos, (uint32_t)pin);
    pos = put_str(r->line, pos, level ? " 1" : " 0");
    emit(r, pos);
    return level;
}

static void rec_lock(void *ctx)
{
    const l9963e_trace_rec_t *r = (const l9963e_trace_rec_t *)ctx;
    r->inner->lock(r->inner->ctx);
}

static void rec_unlock(void *ctx)
{
    const l9963e_trace_rec_t *r = (const l9963e_trace_rec_t *)ctx;
    r->inner->unlock(r->inner->ctx);
}

static void rec_log(void *ctx, l9963e_log_level_t level, const char *msg)
{
    const l9963e_trace_rec_t *r = (const l9963e_trace_rec_t *)ctx;
    r->inner->log(r->inner->ctx, level, msg);
}

void l9963e_trace_rec_init(l9963e_trace_rec_t *r, const l9963e_port_t *inner, l9963e_trace_sink_t sink, void *user)
{
    const l9963e_port_caps_t *c = &inner->caps;
    size_t pos;

    r->inner = inner;
    r->sink = sink;
    r->user = user;
    r->events = 0u;

    r->port.ctx = r;
    r->port.spi_xfer = rec_xfer;
    r->port.time_us = rec_time;
    r->port.delay_us = rec_delay; /* recorded even if the inner port spins */
    r->port.pin_write = (inner->pin_write != NULL) ? rec_pin_write : NULL;
    r->port.pin_read = (inner->pin_read != NULL) ? rec_pin_read : NULL;
    r->port.lock = (inner->lock != NULL) ? rec_lock : NULL;
    r->port.unlock = (inner->unlock != NULL) ? rec_unlock : NULL;
    r->port.log = (inner->log != NULL) ? rec_log : NULL;
    r->port.caps = inner->caps;

    sink(user, "# l9963e trace v1");
    pos = put_str(r->line, 0u, "C ");
    pos = put_u32(r->line, pos, (uint32_t)c->phy);
    pos = put_str(r->line, pos, c->has_txen ? " 1" : " 0");
    pos = put_str(r->line, pos, c->has_bne ? " 1" : " 0");
    pos = put_str(r->line, pos, c->has_isofreq ? " 1" : " 0");
    pos = put_str(r->line, pos, c->has_txamp ? " 1" : " 0");
    pos = put_str(r->line, pos, c->has_dis ? " 1" : " 0");
    pos = put_str(r->line, pos, c->hw_inter_frame ? " 1" : " 0");
    r->line[pos] = '\0';
    sink(user, r->line);
}

const l9963e_port_t *l9963e_trace_rec_port(l9963e_trace_rec_t *r)
{
    return &r->port;
}
