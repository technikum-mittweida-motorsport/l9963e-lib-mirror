/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Trace replay: a port that answers from a recorded trace and checks that the library
 * sends exactly the recorded frames and pin levels. Host only (uses snprintf).
 */
#include <stdio.h>
#include <string.h>

#include "l9963e_trace.h"

/* ---- line reader -------------------------------------------------------------------- */

typedef struct {
    const char *s; /* start of the line */
    size_t n;      /* length without newline */
} line_t;

static bool next_line(l9963e_trace_replay_t *p, line_t *l)
{
    while (p->pos < p->len) {
        const char *s = &p->text[p->pos];
        size_t n = 0u;
        while ((p->pos + n < p->len) && (s[n] != '\n')) {
            n++;
        }
        p->pos += n + ((p->pos + n < p->len) ? 1u : 0u);
        p->line_no++;
        while ((n > 0u) && ((s[n - 1u] == '\r') || (s[n - 1u] == ' '))) {
            n--;
        }
        if ((n == 0u) || (s[0] == '#')) {
            continue;
        }
        l->s = s;
        l->n = n;
        return true;
    }
    return false;
}

static int hex_val(char c)
{
    if ((c >= '0') && (c <= '9')) {
        return c - '0';
    }
    if ((c >= 'a') && (c <= 'f')) {
        return c - 'a' + 10;
    }
    if ((c >= 'A') && (c <= 'F')) {
        return c - 'A' + 10;
    }
    return -1;
}

/* parse an unsigned number at *i, skip one following blank */
static bool parse_u32(const line_t *l, size_t *i, uint32_t *out)
{
    uint32_t v = 0u;
    size_t k = *i;
    if ((k >= l->n) || (l->s[k] < '0') || (l->s[k] > '9')) {
        return false;
    }
    while ((k < l->n) && (l->s[k] >= '0') && (l->s[k] <= '9')) {
        v = (v * 10u) + (uint32_t)(l->s[k] - '0');
        k++;
    }
    if ((k < l->n) && (l->s[k] == ' ')) {
        k++;
    }
    *i = k;
    *out = v;
    return true;
}

/* parse len bytes of hex at *i into out (NULL: compare only), skip one following blank */
static bool parse_hex(const line_t *l, size_t *i, uint8_t *out, size_t len)
{
    size_t k = *i;
    size_t b;
    for (b = 0u; b < len; b++) {
        int hi;
        int lo;
        if (k + 1u >= l->n + 1u) {
            return false;
        }
        hi = hex_val(l->s[k]);
        lo = (k + 1u < l->n) ? hex_val(l->s[k + 1u]) : -1;
        if ((hi < 0) || (lo < 0)) {
            return false;
        }
        out[b] = (uint8_t)((hi << 4) | lo);
        k += 2u;
    }
    if ((k < l->n) && (l->s[k] == ' ')) {
        k++;
    }
    *i = k;
    return true;
}

static void fail(l9963e_trace_replay_t *p, const char *what)
{
    if (!p->failed) {
        p->failed = true;
        (void)snprintf(p->error, sizeof(p->error), "trace line %lu: %s", (unsigned long)p->line_no, what);
    }
}

/* next event of one of the kinds in @p kinds; delays ('D') are skipped */
static bool next_event(l9963e_trace_replay_t *p, const char *kinds, line_t *l)
{
    while (next_line(p, l)) {
        if (l->s[0] == 'D' || l->s[0] == 'C') {
            continue;
        }
        if (strchr(kinds, l->s[0]) == NULL) {
            char msg[64];
            (void)snprintf(msg, sizeof(msg), "expected one of '%s', trace has '%c'", kinds, l->s[0]);
            fail(p, msg);
            return false;
        }
        p->events++;
        return true;
    }
    fail(p, "trace ended, the library sent more");
    return false;
}

/* ---- the replaying port ------------------------------------------------------------- */

static l9963e_status_t rp_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    l9963e_trace_replay_t *p = (l9963e_trace_replay_t *)ctx;
    uint8_t want[18u * L9963E_FRAME_LEN];
    line_t l;
    size_t i = 2u;
    uint32_t t = 0u;

    if (p->failed || (len > sizeof(want)) || !next_event(p, "XE", &l)) {
        return L9963E_ERR_PORT;
    }
    if (l.s[0] == 'E') {
        return L9963E_ERR_PORT; /* the recorded transfer failed as well */
    }
    if (!parse_u32(&l, &i, &t) || !parse_hex(&l, &i, want, len)) {
        fail(p, "bad X line or different transfer length");
        return L9963E_ERR_PORT;
    }
    if (memcmp(want, tx, len) != 0) {
        fail(p, "the library sent a different frame than recorded");
        return L9963E_ERR_PORT;
    }
    if (!parse_hex(&l, &i, rx, len) || (i != l.n)) {
        fail(p, "bad answer data or different transfer length");
        return L9963E_ERR_PORT;
    }
    p->now_us = t;
    return L9963E_OK;
}

static uint32_t rp_time(void *ctx)
{
    l9963e_trace_replay_t *p = (l9963e_trace_replay_t *)ctx;
    p->now_us++; /* time passes slowly between recorded transfers: no busy loop hangs */
    return p->now_us;
}

static void rp_delay(void *ctx, uint32_t us)
{
    l9963e_trace_replay_t *p = (l9963e_trace_replay_t *)ctx;
    p->now_us += us;
}

static void rp_pin_write(void *ctx, l9963e_pin_t pin, bool level)
{
    l9963e_trace_replay_t *p = (l9963e_trace_replay_t *)ctx;
    line_t l;
    size_t i = 2u;
    uint32_t rpin = 0u;
    uint32_t rlevel = 0u;
    if (p->failed || !next_event(p, "W", &l)) {
        return;
    }
    if (!parse_u32(&l, &i, &rpin) || !parse_u32(&l, &i, &rlevel) || (rpin != (uint32_t)pin) ||
        (rlevel != (level ? 1u : 0u))) {
        fail(p, "different pin write than recorded");
    }
}

static bool rp_pin_read(void *ctx, l9963e_pin_t pin)
{
    l9963e_trace_replay_t *p = (l9963e_trace_replay_t *)ctx;
    line_t l;
    size_t i = 2u;
    uint32_t rpin = 0u;
    uint32_t rlevel = 0u;
    if (p->failed || !next_event(p, "R", &l)) {
        return false;
    }
    if (!parse_u32(&l, &i, &rpin) || !parse_u32(&l, &i, &rlevel) || (rpin != (uint32_t)pin)) {
        fail(p, "different pin read than recorded");
        return false;
    }
    return rlevel != 0u;
}

l9963e_status_t l9963e_trace_replay_init(l9963e_trace_replay_t *p, const char *text, size_t len)
{
    line_t l;
    size_t i = 2u;
    uint32_t v[7];
    uint8_t k;

    (void)memset(p, 0, sizeof(*p));
    p->text = text;
    p->len = len;
    if ((len < 20u) || (strncmp(text, "# l9963e trace v1", 17u) != 0) || !next_line(p, &l) || (l.s[0] != 'C')) {
        (void)snprintf(p->error, sizeof(p->error), "not an l9963e trace v1");
        p->failed = true;
        return L9963E_ERR_PARAM;
    }
    for (k = 0u; k < 7u; k++) {
        if (!parse_u32(&l, &i, &v[k])) {
            fail(p, "bad capability line");
            return L9963E_ERR_PARAM;
        }
    }
    p->port.ctx = p;
    p->port.spi_xfer = rp_xfer;
    p->port.time_us = rp_time;
    p->port.delay_us = rp_delay;
    p->port.pin_write = rp_pin_write;
    p->port.pin_read = rp_pin_read;
    p->port.caps.phy = (l9963e_phy_t)v[0];
    p->port.caps.has_txen = v[1] != 0u;
    p->port.caps.has_bne = v[2] != 0u;
    p->port.caps.has_isofreq = v[3] != 0u;
    p->port.caps.has_txamp = v[4] != 0u;
    p->port.caps.has_dis = v[5] != 0u;
    p->port.caps.hw_inter_frame = v[6] != 0u;
    return L9963E_OK;
}

const l9963e_port_t *l9963e_trace_replay_port(l9963e_trace_replay_t *p)
{
    return &p->port;
}

bool l9963e_trace_replay_complete(const l9963e_trace_replay_t *p)
{
    l9963e_trace_replay_t copy = *p;
    line_t l;
    if (p->failed) {
        return false;
    }
    while (next_line(&copy, &l)) {
        if ((l.s[0] == 'X') || (l.s[0] == 'E')) {
            return false; /* recorded transfers left over */
        }
    }
    return true;
}
