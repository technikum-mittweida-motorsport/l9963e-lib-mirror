/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_link.c
 * @brief Link layer: transactions over the out-of-frame protocol, timing, resync.
 *
 * How answers are collected
 * -------------------------
 * The L9963E answers a command in the NEXT frame (DS §4.2.4). Instead of
 * sending every command twice, a transaction is executed as a pipeline:
 *
 *     frame:   cmd0      cmd1      cmd2      fetch/NOP
 *     answer:  (stale)   ans(0)    ans(1)    ans(2)
 *
 * n operations therefore need n + 1 frames. The last answer is fetched
 *   - with TXEN = 0 (L9963T reads its RX queue without sending anything), or
 *   - with a harmless NOP read whose own answer is discarded next time.
 *
 * With the BNE pin (L9963T "buffer not empty") the library does not wait the
 * worst-case inter-frame delay at all: it sends a command, waits until BNE
 * rises and fetches the answer with TXEN = 0 (L9963E_LINK_BNE).
 *
 * Inter-frame delay
 * -----------------
 * Every command frame stores the gap it requires (from the timing model of the
 * frequency it was sent with). Before the next command the remaining part of
 * that gap is waited - if the application did other work meanwhile, nothing is
 * waited at all. Because the gap belongs to the frame already sent, the
 * datasheet rule "after a frequency change the next frame still uses the old
 * delay" (DS §6.11.5) holds automatically.
 */
#include <string.h>

#include "l9963e_internal.h"

#define NOP_ADDR L9963E_REG_DEV_GEN_CFG
#define RX_QUEUE_DEPTH (20u) /* L9963T MAX_RX_QUEUE_FRAME_NUMBER */
#define PIN_SETUP_NS_DEFAULT (2000u) /* L9963T TTXEN_DEGLITCH + RC filter, DS13590 3.2.1.6 */
/* Rolling counter self check (DS 4.11.24 says the devices mirror bit 24, Table 31 marks it
 * "don't care"): enforced only after RC_HITS_TO_VERIFY mirrored answers in a row; switched
 * off with a warning if, before that, at least RC_MISSES_TO_DISABLE otherwise valid answers
 * did not mirror it AND they are at least half of all answers. A device that does not mirror
 * answers with a constant bit and misses every second command (50 %); single stale answers -
 * what the check is for - are much rarer and never switch it off. */
#define RC_HITS_TO_VERIFY (8u)
#define RC_MISSES_TO_DISABLE (4u)

/* ---- small helpers -------------------------------------------------------- */

void l9963e_delay(l9963e_t *h, uint32_t us)
{
    const uint32_t t0 = h->port->time_us(h->port->ctx);
    l9963e_wait_since(h, t0, us);
}

void l9963e_wait_since(l9963e_t *h, uint32_t t0, uint32_t gap_us)
{
    /* a coarse time base may report "gap elapsed" up to one step early */
    const uint32_t need = gap_us + (uint32_t)h->port->caps.time_res_us;
    uint32_t el = l9963e_elapsed_us(h, t0);
    while (el < need) {
        if (h->port->delay_us != NULL) {
            h->port->delay_us(h->port->ctx, need - el);
        }
        el = l9963e_elapsed_us(h, t0);
    }
}

l9963e_status_t l9963e_fail(l9963e_t *h, l9963e_status_t st, uint8_t dev, uint8_t addr)
{
    if (st != L9963E_OK) {
        h->last_error.status = st;
        h->last_error.dev = dev;
        h->last_error.addr = addr;
    }
    return st;
}

void l9963e_log(const l9963e_t *h, l9963e_log_level_t lvl, const char *msg)
{
    if ((h->port_main != NULL) && (h->port_main->log != NULL)) {
        h->port_main->log(h->port_main->ctx, lvl, msg);
    }
}

void l9963e_pin(l9963e_t *h, l9963e_pin_t pin, bool level)
{
    if (h->port->pin_write != NULL) {
        h->port->pin_write(h->port->ctx, pin, level);
        /* TXEN, ISOFREQ, TXAMP and DIS are sampled by the L9963T at the next NCS edge */
        h->t_pin_us = h->port->time_us(h->port->ctx);
        h->pin_pending = true;
    }
}

static bool port_has_pin(const l9963e_port_t *p, l9963e_pin_t pin)
{
    switch (pin) {
    case L9963E_PIN_TXEN:
        return p->caps.has_txen;
    case L9963E_PIN_ISOFREQ:
        return p->caps.has_isofreq;
    case L9963E_PIN_TXAMP:
        return p->caps.has_txamp;
    case L9963E_PIN_DIS:
        return p->caps.has_dis;
    default:
        return false;
    }
}

void l9963e_pin_all(l9963e_t *h, l9963e_pin_t pin, bool level)
{
    if (port_has_pin(h->port, pin)) {
        l9963e_pin(h, pin, level);
    }
    if (h->ring.attached) {
        const l9963e_port_t *o = h->ring.other.port;
        if (port_has_pin(o, pin) && (o->pin_write != NULL)) {
            o->pin_write(o->ctx, pin, level);
            h->ring.other.t_pin_us = o->time_us(o->ctx);
            h->ring.other.pin_pending = true;
        }
    }
}

/* the lock of the port given to l9963e_init() protects both transceivers of a ring */
void l9963e_lock(l9963e_t *h)
{
    if (h->port_main->lock != NULL) {
        h->port_main->lock(h->port_main->ctx);
    }
}

void l9963e_unlock(l9963e_t *h)
{
    if (h->port_main->unlock != NULL) {
        h->port_main->unlock(h->port_main->ctx);
    }
}

bool l9963e_dev_ok(const l9963e_t *h, uint8_t dev, bool allow_bcast)
{
    if (dev == L9963E_DEV_BROADCAST) {
        return allow_bcast;
    }
    return dev <= h->cfg.chain.n_devices;
}

uint32_t l9963e_verify_mask(uint8_t addr)
{
    uint32_t m;
    if ((addr == 0u) || (addr > L9963E_REG_ADDR_MAX)) {
        return 0u;
    }
    m = l9963e_reg_access[addr].rw_msk;
    /* RW fields that act as commands and need not read back as written */
    if (addr == L9963E_REG_BAL_1) {
        m &= ~(L9963E_BAL_1_BAL_START_MSK | L9963E_BAL_1_BAL_STOP_MSK);
    } else if (addr == L9963E_REG_BAL_3) {
        m &= ~L9963E_BAL_3_TRIMMING_RETRIGGER_MSK;
    } else if (addr == L9963E_REG_NVM_CMD_CNTR) {
        m &= ~(L9963E_NVM_CMD_CNTR_NVM_OPER_MSK | L9963E_NVM_CMD_CNTR_NVM_PROGRAM_MSK);
    } else {
        /* no command-like RW fields */
    }
    return m;
}

void l9963e_shadow_store(l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t value)
{
    uint8_t d;
    uint8_t first;
    uint8_t last;
    if ((addr < L9963E_SHADOW_FIRST) || (addr > L9963E_SHADOW_LAST)) {
        return;
    }
    first = (dev == L9963E_DEV_BROADCAST) ? 1u : dev;
    last = (dev == L9963E_DEV_BROADCAST) ? h->cfg.chain.n_devices : dev;
    for (d = first; d <= last; d++) {
        h->shadow[d - 1u][addr - L9963E_SHADOW_FIRST] = value & l9963e_reg_access[addr].rw_msk;
        h->shadow_valid[d - 1u] |= 1u << (addr - L9963E_SHADOW_FIRST);
    }
}

/* ---- init / getters ------------------------------------------------------- */

static void apply_timing(l9963e_t *h, l9963e_iso_freq_t f)
{
    l9963e_timing_input_t in;
    in.n_devices = h->cfg.chain.n_devices;
    in.iso_freq = f;
    in.wire_length_cm = h->cfg.chain.wire_length_cm;
    in.eps_r_x100 = h->cfg.chain.wire_eps_r_x100;
    in.safety_permille = h->cfg.timing.safety_permille;
    (void)l9963e_timing_compute(&in, &h->timing);
    if (h->cfg.timing.inter_frame_us != 0u) {
        h->timing.inter_frame_us = h->cfg.timing.inter_frame_us;
        h->timing.answer_ready_us = h->cfg.timing.inter_frame_us;
    }
    if (h->cfg.timing.burst_wait_us != 0u) {
        h->timing.burst_wait_us = h->cfg.timing.burst_wait_us;
    }
    h->iso_freq = f;
}

l9963e_status_t l9963e_init(l9963e_t *h, const l9963e_port_t *port, const l9963e_config_t *cfg)
{
    l9963e_status_t st;
    if ((h == NULL) || (port == NULL) || (cfg == NULL) || (port->spi_xfer == NULL) || (port->time_us == NULL)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_config_validate(cfg, NULL);
    if (st != L9963E_OK) {
        return st;
    }
    (void)memset(h, 0, sizeof(*h));
    h->port = port;
    h->port_main = port;
    h->cfg = *cfg;
    h->ring.status.open_after = L9963E_RING_NO_BREAK;
    h->link_mode = (port->caps.has_bne && port->caps.has_txen) ? L9963E_LINK_BNE : L9963E_LINK_PIPELINED;
    h->chain_state = L9963E_CHAIN_OFF;
    apply_timing(h, L9963E_ISO_SLOW); /* addressing always starts slow (DS 4.1.2.2) */
    /* drive the pins to the state the handle assumes (the port may have left them anywhere) */
    h->txen_level = true;
    if (port->caps.has_txen) {
        l9963e_pin(h, L9963E_PIN_TXEN, true);
    }
    if (port->caps.has_isofreq) {
        l9963e_pin(h, L9963E_PIN_ISOFREQ, false);
    }
    return L9963E_OK;
}

const l9963e_config_t *l9963e_get_config(const l9963e_t *h)
{
    return &h->cfg;
}

const l9963e_timing_t *l9963e_get_timing(const l9963e_t *h)
{
    return &h->timing;
}

const l9963e_stats_t *l9963e_get_stats(const l9963e_t *h)
{
    return &h->stats;
}

l9963e_error_info_t l9963e_last_error(const l9963e_t *h)
{
    return h->last_error;
}

uint32_t l9963e_gsw_faults(const l9963e_t *h)
{
    return h->gsw_fault_mask;
}

l9963e_link_mode_t l9963e_link_mode(const l9963e_t *h)
{
    return h->link_mode;
}

void l9963e_link_set_freq(l9963e_t *h, l9963e_iso_freq_t freq)
{
    l9963e_pin_all(h, L9963E_PIN_ISOFREQ, freq == L9963E_ISO_FAST); /* both ends of a ring */
    /* gap_after_last_us keeps the old value for the frame already sent */
    apply_timing(h, freq);
}

/* ---- frame primitives ----------------------------------------------------- */

static void set_txen(l9963e_t *h, bool level)
{
    if (h->port->caps.has_txen && (h->txen_level != level)) {
        l9963e_pin(h, L9963E_PIN_TXEN, level);
        h->txen_level = level;
    }
}

static l9963e_status_t xfer(l9963e_t *h, const uint8_t *tx, uint8_t *rx, size_t len)
{
    l9963e_status_t st;
    if (h->pin_pending) {
        /* setup time of the pins latched at NCS assertion (L9963T DS13590 3.2.1.6) */
        const uint32_t ns = (h->port->caps.pin_setup_ns != 0u) ? h->port->caps.pin_setup_ns : PIN_SETUP_NS_DEFAULT;
        l9963e_wait_since(h, h->t_pin_us, (ns + 999u) / 1000u);
        h->pin_pending = false;
    }
    st = h->port->spi_xfer(h->port->ctx, tx, rx, len);
    h->stats.frames += (uint32_t)(len / L9963E_FRAME_LEN);
    return (st == L9963E_OK) ? L9963E_OK : L9963E_ERR_PORT;
}

/* send a command frame; rx receives whatever the queue/master returns */
static l9963e_status_t send_cmd(l9963e_t *h, const uint8_t cmd[L9963E_FRAME_LEN], uint8_t rx[L9963E_FRAME_LEN])
{
    l9963e_status_t st;
    set_txen(h, true); /* before the gap: the gap then also covers the TXEN setup time */
    if (h->any_cmd && !h->port->caps.hw_inter_frame) {
        l9963e_wait_since(h, h->t_last_cmd_us, h->gap_after_last_us);
    }
    st = xfer(h, cmd, rx, L9963E_FRAME_LEN);
    h->t_last_cmd_us = h->port->time_us(h->port->ctx);
    h->gap_after_last_us = h->timing.inter_frame_us;
    h->any_cmd = true;
    return st;
}

/* read one frame from the L9963T RX queue without transmitting (TXEN = 0) */
static l9963e_status_t fetch(l9963e_t *h, uint8_t rx[L9963E_FRAME_LEN], bool wait_answer)
{
    static const uint8_t dummy[L9963E_FRAME_LEN] = { 0u, 0u, 0u, 0u, 0u };
    set_txen(h, false); /* before waiting: the wait then also covers the TXEN setup time */
    if (wait_answer) {
        if (h->link_mode == L9963E_LINK_BNE) {
            const uint32_t limit = (2u * h->gap_after_last_us) + 50u;
            while (!h->port->pin_read(h->port->ctx, L9963E_PIN_BNE)) {
                if (l9963e_passed(h, h->t_last_cmd_us, limit)) {
                    h->stats.timeout++;
                    return L9963E_ERR_TIMEOUT;
                }
            }
        } else if (!h->port->caps.hw_inter_frame) {
            l9963e_wait_since(h, h->t_last_cmd_us, h->gap_after_last_us);
        } else {
            /* hardware guarantees the gap */
        }
    }
    return xfer(h, dummy, rx, L9963E_FRAME_LEN);
}

/* L9963T without TXEN: clock out the RX queue head with an all-zero frame. The
 * frame is transmitted but has an invalid CRC, so no device answers it. */
static l9963e_status_t flush_dummy(l9963e_t *h, uint8_t rx[L9963E_FRAME_LEN])
{
    static const uint8_t dummy[L9963E_FRAME_LEN] = { 0u, 0u, 0u, 0u, 0u };
    if (!h->port->caps.hw_inter_frame) {
        l9963e_wait_since(h, h->t_last_cmd_us, h->gap_after_last_us);
    }
    return xfer(h, dummy, rx, L9963E_FRAME_LEN);
}

l9963e_status_t l9963e_link_send_raw(l9963e_t *h, const uint8_t frame[L9963E_FRAME_LEN])
{
    uint8_t rx[L9963E_FRAME_LEN];
    l9963e_status_t st;
    l9963e_lock(h);
    l9963e_ring_use(h, 0u); /* wake-up pulses of the start-up come from the bottom */
    st = send_cmd(h, frame, rx);
    h->pending.valid = false; /* whatever comes back is not of interest */
    l9963e_unlock(h);
    return st;
}

/* ---- answer evaluation ---------------------------------------------------- */

static bool frame_is_idle(const uint8_t rx[L9963E_FRAME_LEN])
{
    /* SDO in HiZ (empty L9963T queue) reads all zeros or all ones */
    uint8_t i;
    bool zeros = true;
    bool ones = true;
    for (i = 0u; i < L9963E_FRAME_LEN; i++) {
        zeros = zeros && (rx[i] == 0x00u);
        ones = ones && (rx[i] == 0xFFu);
    }
    return zeros || ones;
}

static void note_gsw(l9963e_t *h, uint8_t dev, uint8_t gsw)
{
    if ((dev == 0u) || (dev > 31u)) {
        return;
    }
    if ((gsw & L9963E_GSW_FAULT) != 0u) {
        h->gsw_fault_mask |= L9963E_DEVBIT(dev);
        h->stats.gsw_fault++;
    } else {
        h->gsw_fault_mask &= ~L9963E_DEVBIT(dev);
    }
}

static void count_error(l9963e_t *h, l9963e_status_t st)
{
    switch (st) {
    case L9963E_ERR_CRC:
        h->stats.crc++;
        break;
    case L9963E_ERR_ECHO:
        h->stats.echo++;
        break;
    case L9963E_ERR_SPECIAL:
        h->stats.special++;
        break;
    case L9963E_ERR_READBACK:
        h->stats.readback++;
        break;
    case L9963E_ERR_BURST:
        h->stats.burst++;
        break;
    case L9963E_ERR_TIMEOUT:
        h->stats.timeout++;
        break;
    default:
        break;
    }
}

static l9963e_status_t eval_answer(l9963e_t *h, l9963e_txn_op_t *op, const uint8_t rx[L9963E_FRAME_LEN])
{
    l9963e_status_t st;
    uint32_t data = 0u;
    uint8_t gsw = 0u;

    if ((op->flags & L9963E_OPF_IGNORE) != 0u) {
        return L9963E_OK;
    }
    if (op->dev == L9963E_DEV_BROADCAST) {
        st = l9963e_frame_check_broadcast_echo(rx, op->addr, op->data);
        if ((st != L9963E_OK) && (h->port->caps.phy == L9963E_PHY_L9963T) &&
            (frame_is_idle(rx) || (st == L9963E_ERR_CRC))) {
            /* behind an L9963T no master unit generates the broadcast echo: the empty queue
             * reads idle, or - if SDO floats - anything with a wrong CRC. Accepted on purpose;
             * every broadcast write is verified by reading the devices back afterwards. */
            st = L9963E_OK;
        }
        return st;
    }
    st = l9963e_frame_check_answer(rx, op->dev, op->addr, &data, &gsw);
    if (st == L9963E_ERR_GSW) {
        st = L9963E_OK; /* device status, not a communication error */
    }
    if (st != L9963E_OK) {
        return st;
    }
    if (h->cfg.chain.rolling_counter) {
        if ((gsw & L9963E_GSW_ROLLING) != op->rc) {
            h->stats.rolling++;
            if (!h->rc_verified) {
                h->rc_hits = 0u;
                if (h->rc_misses < 255u) {
                    h->rc_misses++;
                }
                if ((h->rc_misses >= RC_MISSES_TO_DISABLE) && (h->rc_misses >= h->rc_good)) {
                    /* CRC, device and address right, only the counter not mirrored, in at
                     * least half of the answers before it ever worked: not supported */
                    h->cfg.chain.rolling_counter = false;
                    h->stats.rc_disabled = 1u;
                    l9963e_log(h, L9963E_LOG_WARN, "l9963e: devices do not mirror the rolling counter, check disabled");
                }
            }
            return L9963E_ERR_ECHO; /* answer belongs to another (older) command */
        }
        if (!h->rc_verified) {
            if (h->rc_good < 255u) {
                h->rc_good++;
            }
            h->rc_hits++;
            h->rc_verified = (h->rc_hits >= RC_HITS_TO_VERIFY);
        }
    }
    note_gsw(h, op->dev, gsw);
    if ((op->flags & L9963E_OPF_WRITE) != 0u) {
        if ((op->flags & L9963E_OPF_NOVERIFY) == 0u) {
            const uint32_t vm = l9963e_verify_mask(op->addr);
            if ((data & vm) != (op->data & vm)) {
                return L9963E_ERR_READBACK;
            }
        }
    } else if (op->out != NULL) {
        *op->out = data;
    } else {
        /* read without destination */
    }
    return L9963E_OK;
}

/* ---- transactions --------------------------------------------------------- */

void l9963e_txn_begin(l9963e_t *h, l9963e_txn_t *t)
{
    t->h = h;
    t->n = 0u;
    t->overflow = false;
}

void l9963e_txn_add(l9963e_txn_t *t, uint8_t dev, uint8_t addr, uint32_t data, uint32_t *out, uint8_t flags)
{
    if (t->n >= L9963E_TXN_MAX_OPS) {
        t->overflow = true;
        return;
    }
    t->ops[t->n].dev = dev;
    t->ops[t->n].addr = addr;
    t->ops[t->n].data = data & L9963E_DATA_MSK;
    t->ops[t->n].out = out;
    t->ops[t->n].flags = flags;
    t->ops[t->n].st = L9963E_ERR_STATE;
    t->n++;
}

void l9963e_txn_read(l9963e_txn_t *t, uint8_t dev, uint8_t addr, uint32_t *out)
{
    l9963e_txn_add(t, dev, addr, 0u, out, 0u);
}

void l9963e_txn_write(l9963e_txn_t *t, uint8_t dev, uint8_t addr, uint32_t data)
{
    l9963e_txn_add(t, dev, addr, data, NULL, L9963E_OPF_WRITE);
}

l9963e_status_t l9963e_txn_op_status(const l9963e_txn_t *t, uint8_t index)
{
    return (index < t->n) ? t->ops[index].st : L9963E_ERR_PARAM;
}

static void build_cmd(l9963e_t *h, l9963e_txn_op_t *op, uint8_t frame[L9963E_FRAME_LEN])
{
    if ((op->flags & L9963E_OPF_WRITE) != 0u) {
        l9963e_frame_cmd_write(frame, op->dev, op->addr, op->data);
    } else {
        l9963e_frame_cmd_read(frame, op->dev, op->addr);
    }
    if (h->cfg.chain.rolling_counter) {
        h->rc ^= 1u;
        op->rc = h->rc;
        l9963e_frame_set_gsw(frame, h->rc);
    }
}

/* NOP target: device 1 always exists once addressed; an unaddressed device
 * (chip_ID 0) never answers it, so it is harmless during start-up too */
static uint8_t nop_dev(const l9963e_t *h)
{
    (void)h;
    return 1u;
}

/* answer to the previous frame arrived in rx: hand it to its op */
static void settle(l9963e_t *h, l9963e_txn_t *t, const uint8_t rx[L9963E_FRAME_LEN])
{
    if (h->pending.valid && !h->pending.nop) {
        l9963e_txn_op_t *op = &t->ops[h->pending.op];
        op->st = eval_answer(h, op, rx);
        count_error(h, op->st);
    }
    h->pending.valid = false;
    h->pending.nop = false;
}

static l9963e_status_t run_once_pipelined(l9963e_t *h, l9963e_txn_t *t)
{
    uint8_t i;
    uint8_t tx[L9963E_FRAME_LEN];
    uint8_t rx[L9963E_FRAME_LEN];
    l9963e_status_t st;

    /* an answer still owed from before belongs to nobody in this transaction */
    h->pending.valid = false;
    for (i = 0u; i < t->n; i++) {
        build_cmd(h, &t->ops[i], tx);
        st = send_cmd(h, tx, rx);
        if (st != L9963E_OK) {
            return st;
        }
        settle(h, t, rx);
        h->pending.valid = true;
        h->pending.op = i;
        h->pending.dev = t->ops[i].dev;
        h->pending.addr = t->ops[i].addr;
    }
    /* collect the last answer:
     *  - L9963T + TXEN: read the RX queue with TXEN = 0 (nothing transmitted)
     *  - L9963T without TXEN: clock a CRC-invalid dummy frame; the devices drop
     *    it without answering, so no extra answer is left in the queue
     *  - direct SPI master unit: the last MOSI must be a valid command (DS 4.2.4.2) -> NOP */
    if (h->port->caps.phy == L9963E_PHY_L9963T) {
        st = h->port->caps.has_txen ? fetch(h, rx, true) : flush_dummy(h, rx);
    } else {
        l9963e_frame_cmd_read(tx, nop_dev(h), NOP_ADDR);
        st = send_cmd(h, tx, rx);
    }
    if (st != L9963E_OK) {
        return st;
    }
    settle(h, t, rx);
    if (h->port->caps.phy == L9963E_PHY_DIRECT_SPI) {
        h->pending.valid = true; /* the NOP itself will be answered next time */
        h->pending.nop = true;
    }
    return L9963E_OK;
}

static l9963e_status_t run_once_bne(l9963e_t *h, l9963e_txn_t *t)
{
    uint8_t i;
    uint8_t tx[L9963E_FRAME_LEN];
    uint8_t rx[L9963E_FRAME_LEN];

    h->pending.valid = false;
    for (i = 0u; i < t->n; i++) {
        l9963e_txn_op_t *op = &t->ops[i];
        l9963e_status_t st;
        build_cmd(h, op, tx);
        st = send_cmd(h, tx, rx);
        if (st != L9963E_OK) {
            return st;
        }
        if (op->dev == L9963E_DEV_BROADCAST) {
            /* behind an L9963T a broadcast is normally not answered: wait the full
             * round trip, then drop an echo if one arrived anyway */
            uint8_t k;
            l9963e_wait_since(h, h->t_last_cmd_us, h->gap_after_last_us);
            for (k = 0u; (k < RX_QUEUE_DEPTH) && h->port->pin_read(h->port->ctx, L9963E_PIN_BNE); k++) {
                st = fetch(h, rx, false);
                if (st != L9963E_OK) {
                    return st;
                }
            }
            h->gap_after_last_us = 0u;
            op->st = L9963E_OK;
            continue;
        }
        if ((op->flags & L9963E_OPF_IGNORE) != 0u) {
            op->st = L9963E_OK;
            continue;
        }
        st = fetch(h, rx, true);
        if (st == L9963E_ERR_TIMEOUT) {
            op->st = st;
            return L9963E_OK; /* evaluated below like any other op failure */
        }
        if (st != L9963E_OK) {
            return st;
        }
        op->st = eval_answer(h, op, rx);
        count_error(h, op->st);
        /* answer received: the bus is free, next command may follow immediately */
        h->gap_after_last_us = 0u;
    }
    return L9963E_OK;
}

static l9963e_status_t first_failure(const l9963e_txn_t *t, uint8_t *idx)
{
    uint8_t i;
    for (i = 0u; i < t->n; i++) {
        if (t->ops[i].st != L9963E_OK) {
            *idx = i;
            return t->ops[i].st;
        }
    }
    return L9963E_OK;
}

/* one transaction through the transceiver in use, with retries */
static l9963e_status_t run_path(l9963e_txn_t *t)
{
    l9963e_t *h = t->h;
    uint8_t attempt;
    uint8_t idx = 0u;
    uint8_t i;
    l9963e_status_t st = L9963E_OK;

    if (t->overflow) {
        return l9963e_fail(h, L9963E_ERR_PARAM, 0u, 0u);
    }
    if (t->n == 0u) {
        return L9963E_OK;
    }
    h->stats.txn++;
    for (attempt = 0u; attempt <= h->cfg.timing.retries; attempt++) {
        for (i = 0u; i < t->n; i++) {
            t->ops[i].st = L9963E_ERR_STATE;
        }
        if (attempt > 0u) {
            h->stats.retries++;
            (void)l9963e_link_resync(h);
        }
        st = (h->link_mode == L9963E_LINK_BNE) ? run_once_bne(h, t) : run_once_pipelined(h, t);
        if (st != L9963E_OK) {
            continue; /* port error: retry */
        }
        st = first_failure(t, &idx);
        if (st == L9963E_OK) {
            break;
        }
    }
    if (st != L9963E_OK) {
        const uint8_t dev = (t->n > 0u) ? t->ops[idx].dev : 0u;
        const uint8_t addr = (t->n > 0u) ? t->ops[idx].addr : 0u;
        l9963e_log(h, L9963E_LOG_WARN, "l9963e: transaction failed");
        return l9963e_fail(h, st, dev, addr);
    }
    for (i = 0u; i < t->n; i++) {
        if ((t->ops[i].flags & (L9963E_OPF_WRITE | L9963E_OPF_IGNORE)) == L9963E_OPF_WRITE) {
            l9963e_shadow_store(h, t->ops[i].dev, t->ops[i].addr, t->ops[i].data);
        }
    }
    return L9963E_OK;
}

/* ---- dual ring: routing and failover ------------------------------------------ */

/* errors that an open cable (or a dead transceiver) produces */
static bool link_failure(l9963e_status_t st)
{
    return (st == L9963E_ERR_TIMEOUT) || (st == L9963E_ERR_CRC) || (st == L9963E_ERR_ECHO) ||
           (st == L9963E_ERR_SPECIAL) || (st == L9963E_ERR_BURST) || (st == L9963E_ERR_PORT);
}

static bool failover_allowed(const l9963e_t *h)
{
    return h->ring.attached && h->cfg.chain.ring_failover && !h->ring.in_check &&
           (h->chain_state == L9963E_CHAIN_READY);
}

/* transceiver that reaches device dev (0 = bottom, 1 = top) */
static uint8_t dev_path(const l9963e_t *h, uint8_t dev)
{
    return ((dev != L9963E_DEV_BROADCAST) && ((h->ring.route_top & L9963E_DEVBIT(dev)) != 0u)) ? 1u : 0u;
}

void l9963e_ring_use(l9963e_t *h, uint8_t path)
{
    l9963e_xcvr_state_t cur;
    if (!h->ring.attached || (path == h->ring.active)) {
        return;
    }
    /* answers still on their way (the copy of the last answer travels the other way round) */
    if (h->any_cmd) {
        l9963e_wait_since(h, h->t_last_cmd_us, h->timing.inter_frame_us);
    }
    cur.port = h->port;
    cur.link_mode = h->link_mode;
    cur.txen_level = h->txen_level;
    cur.pin_pending = h->pin_pending;
    cur.t_pin_us = h->t_pin_us;
    h->port = h->ring.other.port;
    h->link_mode = h->ring.other.link_mode;
    h->txen_level = h->ring.other.txen_level;
    h->pin_pending = h->ring.other.pin_pending;
    h->t_pin_us = h->ring.other.t_pin_us;
    h->ring.other = cur;
    h->ring.active = path;
    h->pending.valid = false;
    h->stats.ring_switches++;
    /* with a closed ring this transceiver also received the frames sent by the other one
     * (they pass the whole chain) and the second copy of every answer: drain its queue */
    if (l9963e_link_resync(h) == L9963E_ERR_TIMEOUT) {
        (void)l9963e_link_resync(h);
    }
}

l9963e_status_t l9963e_txn_run_path_locked(l9963e_txn_t *t, uint8_t path)
{
    l9963e_ring_use(t->h, path);
    return run_path(t);
}

/* devices on both sides of an open cable: one sub-transaction per transceiver,
 * broadcasts on both (keeps the order of the operations of each side) */
static l9963e_status_t run_split(l9963e_txn_t *t)
{
    l9963e_t *h = t->h;
    l9963e_txn_t sub;
    uint8_t idx[L9963E_TXN_MAX_OPS];
    uint8_t path;
    uint8_t i;
    l9963e_status_t st = L9963E_OK;

    for (path = 0u; path < 2u; path++) {
        l9963e_status_t pst;
        l9963e_txn_begin(h, &sub);
        for (i = 0u; i < t->n; i++) {
            if ((t->ops[i].dev == L9963E_DEV_BROADCAST) || (dev_path(h, t->ops[i].dev) == path)) {
                sub.ops[sub.n] = t->ops[i];
                idx[sub.n] = i;
                sub.n++;
            }
        }
        pst = l9963e_txn_run_path_locked(&sub, path);
        for (i = 0u; i < sub.n; i++) {
            l9963e_txn_op_t *op = &t->ops[idx[i]];
            /* a broadcast is good only if it worked on both ends */
            if ((path == 0u) || (op->dev != L9963E_DEV_BROADCAST) || (sub.ops[i].st != L9963E_OK)) {
                op->st = sub.ops[i].st;
            }
        }
        if (st == L9963E_OK) {
            st = pst;
        }
    }
    return st;
}

static l9963e_status_t run_routed(l9963e_txn_t *t)
{
    const l9963e_t *h = t->h;
    const uint32_t all = l9963e_all_mask(h->cfg.chain.n_devices);
    uint8_t need = 0u; /* bit 0: bottom, bit 1: top transceiver */
    uint8_t i;

    for (i = 0u; i < t->n; i++) {
        if (t->ops[i].dev == L9963E_DEV_BROADCAST) {
            if ((h->ring.route_top & all) != all) {
                need |= 1u;
            }
            if (h->ring.route_top != 0u) {
                need |= 2u;
            }
        } else {
            need |= (uint8_t)(1u << dev_path(h, t->ops[i].dev));
        }
    }
    if (need == 3u) {
        return run_split(t);
    }
    return l9963e_txn_run_path_locked(t, (need == 2u) ? 1u : 0u);
}

l9963e_status_t l9963e_txn_run_locked(l9963e_txn_t *t)
{
    l9963e_t *h = t->h;
    l9963e_status_t st;

    if (!h->ring.attached || t->overflow) {
        return run_path(t);
    }
    st = run_routed(t);
    if (link_failure(st) && failover_allowed(h)) {
        const uint32_t before = h->ring.route_top;
        (void)l9963e_ring_check_locked(h, NULL);
        if (h->ring.route_top != before) {
            h->stats.ring_failovers++;
            l9963e_log(h, L9963E_LOG_WARN,
                       (h->ring.route_top != 0u) ? "l9963e: ring open, devices above the break via the top transceiver"
                                                 : "l9963e: ring closed again, all devices via the bottom transceiver");
            st = run_routed(t);
        }
    }
    return st;
}

l9963e_status_t l9963e_txn_run(l9963e_txn_t *t)
{
    l9963e_status_t st;
    if ((t == NULL) || (t->h == NULL)) {
        return L9963E_ERR_PARAM;
    }
    l9963e_lock(t->h);
    st = l9963e_txn_run_locked(t);
    l9963e_unlock(t->h);
    return st;
}

/* ---- resync --------------------------------------------------------------- */

l9963e_status_t l9963e_link_resync(l9963e_t *h)
{
    uint8_t rx[L9963E_FRAME_LEN];
    uint8_t i;
    l9963e_status_t st;

    h->stats.resyncs++;
    h->pending.valid = false;
    if (h->port->caps.phy == L9963E_PHY_L9963T) {
        /* Drain the L9963T RX queue with frames that cause no new answer: TXEN = 0
         * reads, or CRC-invalid dummies without TXEN. Every command produces
         * exactly one answer, so sending commands could never remove an offset. */
        for (i = 0u; i <= RX_QUEUE_DEPTH; i++) {
            if (h->link_mode == L9963E_LINK_BNE) {
                if (i == 0u) {
                    l9963e_wait_since(h, h->t_last_cmd_us, h->gap_after_last_us);
                }
                if (!h->port->pin_read(h->port->ctx, L9963E_PIN_BNE)) {
                    return L9963E_OK;
                }
                st = fetch(h, rx, false);
            } else if (h->port->caps.has_txen) {
                st = fetch(h, rx, i == 0u);
            } else {
                st = flush_dummy(h, rx);
            }
            if (st != L9963E_OK) {
                return st;
            }
            if ((h->link_mode != L9963E_LINK_BNE) && frame_is_idle(rx)) {
                return L9963E_OK;
            }
        }
        return L9963E_ERR_TIMEOUT;
    }
    /* Direct SPI master unit: it buffers only the last answer. Send NOP reads of
     * different registers until two answers in a row carry exactly the address
     * of the NOP sent one slot earlier. */
    {
        uint8_t tx[L9963E_FRAME_LEN];
        uint8_t good = 0u;
        uint8_t prev_addr = 0u;
        for (i = 0u; i <= (2u * RX_QUEUE_DEPTH); i++) {
            const uint8_t addr = (uint8_t)(1u + (i % 31u));
            l9963e_frame_cmd_read(tx, nop_dev(h), addr);
            st = send_cmd(h, tx, rx);
            if (st != L9963E_OK) {
                return st;
            }
            if (i > 0u) {
                const l9963e_status_t a = l9963e_frame_check_answer(rx, nop_dev(h), prev_addr, NULL, NULL);
                good = ((a == L9963E_OK) || (a == L9963E_ERR_GSW)) ? (uint8_t)(good + 1u) : 0u;
                if ((good >= 2u) || (h->chain_state != L9963E_CHAIN_READY)) {
                    h->pending.valid = true;
                    h->pending.nop = true;
                    return L9963E_OK;
                }
            }
            prev_addr = addr;
        }
    }
    return L9963E_ERR_TIMEOUT;
}

/* ---- burst ---------------------------------------------------------------- */

/* one frame from the L9963T RX queue during a burst (TXEN = 0, or a dummy without TXEN) */
static l9963e_status_t burst_fetch(l9963e_t *h, uint8_t rx[L9963E_FRAME_LEN])
{
    static const uint8_t dummy[L9963E_FRAME_LEN] = { 0u, 0u, 0u, 0u, 0u };
    if (h->port->caps.has_txen) {
        return fetch(h, rx, false);
    }
    return xfer(h, dummy, rx, L9963E_FRAME_LEN);
}

/* time of one 40-bit frame on isoSPI */
static uint32_t frame_time_us(const l9963e_t *h)
{
    uint32_t us = 123u;
    if (h->iso_freq == L9963E_ISO_FAST) {
        us = 16u;
    }
    return us;
}

static l9963e_status_t burst_once(l9963e_t *h, uint8_t dev, uint8_t cmd, uint32_t *frames, uint8_t n)
{
    /* time of one 40-bit frame on isoSPI, and how long late frames are waited for in total */
    const uint32_t frame_us = frame_time_us(h);
    const uint32_t budget = h->timing.burst_wait_us + ((h->iso_freq == L9963E_ISO_FAST) ? 400u : 3000u) +
                            h->timing.inter_frame_us;
    uint8_t tx[L9963E_FRAME_LEN];
    uint8_t rx[L9963E_FRAME_LEN];
    uint8_t buf[18u * L9963E_FRAME_LEN];
    uint8_t k;
    l9963e_status_t st;
    uint32_t t_cmd;

    /* 1st frame: burst command (its MISO is the answer to the previous command) */
    l9963e_frame_cmd_burst(tx, dev, cmd);
    h->pending.valid = false;
    st = send_cmd(h, tx, rx);
    if (st != L9963E_OK) {
        return st;
    }
    t_cmd = h->t_last_cmd_us;
    if (h->port->caps.phy == L9963E_PHY_DIRECT_SPI) {
        /* DS 4.2.4.2: wait, then all answer frames in ONE chip-select window;
         * the last MOSI must be a valid command -> NOP read */
        (void)memset(buf, 0, sizeof(buf));
        l9963e_frame_cmd_read(&buf[((uint32_t)n - 1u) * L9963E_FRAME_LEN], nop_dev(h), NOP_ADDR);
        if (!h->port->caps.hw_inter_frame) {
            l9963e_wait_since(h, t_cmd, h->timing.burst_wait_us);
        }
        st = xfer(h, buf, buf, (size_t)n * L9963E_FRAME_LEN);
        h->t_last_cmd_us = h->port->time_us(h->port->ctx);
        h->gap_after_last_us = h->timing.inter_frame_us;
        h->pending.valid = true;
        h->pending.nop = true;
        if (st != L9963E_OK) {
            return st;
        }
    } else {
        /* L9963T: the answers queue up in its RX FIFO (20 frames) */
        if (h->link_mode != L9963E_LINK_BNE) {
            l9963e_wait_since(h, t_cmd, h->timing.burst_wait_us);
        }
        for (k = 0u; k < n; k++) {
            if (h->link_mode == L9963E_LINK_BNE) {
                const uint32_t limit = h->timing.burst_wait_us + h->timing.inter_frame_us;
                while (!h->port->pin_read(h->port->ctx, L9963E_PIN_BNE)) {
                    if (l9963e_passed(h, t_cmd, limit)) {
                        return L9963E_ERR_TIMEOUT;
                    }
                }
            }
            st = burst_fetch(h, &buf[(uint32_t)k * L9963E_FRAME_LEN]);
            /* without BNE a frame may still be on its way (long chain, slow cable):
             * the queue then reads idle - read again instead of failing the burst */
            while ((st == L9963E_OK) && (h->link_mode != L9963E_LINK_BNE) &&
                   frame_is_idle(&buf[(uint32_t)k * L9963E_FRAME_LEN]) && !l9963e_passed(h, t_cmd, budget)) {
                l9963e_delay(h, frame_us);
                st = burst_fetch(h, &buf[(uint32_t)k * L9963E_FRAME_LEN]);
            }
            if (st != L9963E_OK) {
                return st;
            }
        }
        h->gap_after_last_us = h->timing.inter_frame_us;
        h->t_last_cmd_us = h->port->time_us(h->port->ctx);
    }
    for (k = 0u; k < n; k++) {
        uint8_t gsw = 0u;
        st = l9963e_frame_check_burst(&buf[(uint32_t)k * L9963E_FRAME_LEN], dev, cmd, k, &frames[k], &gsw);
        if (st == L9963E_ERR_GSW) {
            st = L9963E_OK;
        }
        if (st != L9963E_OK) {
            count_error(h, (st == L9963E_ERR_ECHO) ? L9963E_ERR_BURST : st);
            return (st == L9963E_ERR_ECHO) ? L9963E_ERR_BURST : st;
        }
        note_gsw(h, dev, gsw);
    }
    return L9963E_OK;
}

static l9963e_status_t burst_attempts(l9963e_t *h, uint8_t dev, uint8_t cmd, uint32_t *frames, uint8_t n)
{
    uint8_t attempt;
    l9963e_status_t st = L9963E_ERR_PARAM;
    l9963e_ring_use(h, dev_path(h, dev));
    for (attempt = 0u; attempt <= h->cfg.timing.retries; attempt++) {
        if (attempt > 0u) {
            h->stats.retries++;
            (void)l9963e_link_resync(h);
        }
        st = burst_once(h, dev, cmd, frames, n);
        if (st == L9963E_OK) {
            break;
        }
    }
    return st;
}

l9963e_status_t l9963e_burst_read(l9963e_t *h, uint8_t dev, uint8_t cmd, uint32_t *frames)
{
    const uint8_t n = l9963e_burst_frame_count(cmd);
    l9963e_status_t st;

    if ((h == NULL) || (frames == NULL) || (n == 0u) || (dev == 0u) || !l9963e_dev_ok(h, dev, false)) {
        return L9963E_ERR_PARAM;
    }
    l9963e_lock(h);
    h->stats.txn++;
    st = burst_attempts(h, dev, cmd, frames, n);
    if (link_failure(st) && failover_allowed(h)) {
        const uint32_t before = h->ring.route_top;
        (void)l9963e_ring_check_locked(h, NULL);
        if (h->ring.route_top != before) {
            h->stats.ring_failovers++;
            l9963e_log(h, L9963E_LOG_WARN, "l9963e: ring open, burst repeated through the other transceiver");
            st = burst_attempts(h, dev, cmd, frames, n);
        }
    }
    l9963e_unlock(h);
    return l9963e_fail(h, st, dev, cmd);
}
