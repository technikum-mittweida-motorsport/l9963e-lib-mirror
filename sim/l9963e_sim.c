/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_sim.c
 * @brief Behavioural L9963E chain model. See l9963e_sim.h.
 *
 * Written directly from DS13636 / DS13590 and deliberately WITHOUT using the
 * library's own decoding helpers (only its CRC and frame packing, which are
 * verified separately), so that library and simulator do not share mistakes
 * in the higher-level protocol.
 */
#include <string.h>

#include "l9963e_sim.h"

/* ---- helpers -------------------------------------------------------------- */

#define R(d, a) ((d)->reg[(a)])
#define BIT(v, n) ((((uint32_t)(v)) >> (n)) & 1u)

static l9963e_iso_freq_t dev_freq(const l9963e_sim_dev_t *d)
{
    return (((R(d, 0x01u) >> 8) & 3u) == 3u) ? L9963E_ISO_FAST : L9963E_ISO_SLOW;
}

static uint8_t chip_id(const l9963e_sim_dev_t *d)
{
    return (uint8_t)((R(d, 0x01u) >> 13) & 0x1Fu);
}

/* answer propagation delay for chain position pos (DS eq. 20 without wire, x1) */
static uint32_t latency_us(uint8_t pos, l9963e_iso_freq_t f)
{
    const uint32_t ns = (f == L9963E_ISO_FAST) ? (2u * ((uint32_t)pos * 125u + 41u * 375u) + 4500u)
                                               : (2u * ((uint32_t)pos * 1000u + 41u * 3000u) + 9000u);
    return (ns + 999u) / 1000u;
}

static uint32_t frame_time_us(l9963e_iso_freq_t f)
{
    return (f == L9963E_ISO_FAST) ? 16u : 123u; /* 41 bit times */
}

static void reset_regs(l9963e_sim_dev_t *d)
{
    uint8_t a;
    for (a = 0u; a <= L9963E_REG_ADDR_MAX; a++) {
        const l9963e_reg_meta_t *m = l9963e_reg_meta_find(a);
        d->reg[a] = (m != NULL) ? m->reset : 0u;
    }
    /* first power-up done, trimming OK, NVM content */
    d->reg[0x05] |= 1u << 17;            /* first_wup_done */
    d->reg[0x1E] |= (1u << 17) | (1u << 7); /* EEPROM_DWNLD_DONE, TrimmCalOk */
    for (a = 0x54u; a <= 0x5Au; a++) {
        d->reg[a] = 0x1234u + a;
    }
}

static void main_por(l9963e_sim_dev_t *d)
{
    uint8_t a;
    for (a = 1u; a <= L9963E_REG_ADDR_MAX; a++) {
        const l9963e_reg_meta_t *m = l9963e_reg_meta_find(a);
        if (m != NULL) {
            d->reg[a] = (d->reg[a] & ~m->main_por_msk) | (m->reset & m->main_por_msk);
        }
    }
}

/* DS 4.7.4: timed balancing with slp_bal_conf continues as Silent Balancing while asleep */
static bool silent_balancing(const l9963e_sim_dev_t *d)
{
    return d->bal_running && (((R(d, 0x04u) >> 16) & 3u) == 2u) && (BIT(R(d, 0x03u), 16) != 0u);
}

static uint32_t sleep_timeout_us(const l9963e_sim_dev_t *d)
{
    static const uint32_t t[4] = { 32000u, 256000u, 1024000u, 2048000u };
    return t[(R(d, 0x02u) >> 16) & 3u];
}

static void build_frame(uint8_t out[5], bool pa, bool burst, uint8_t dev, uint8_t addr, uint8_t gsw, uint32_t data)
{
    l9963e_frame_fields_t f;
    f.pa = pa;
    f.rw_burst = burst;
    f.dev = dev;
    f.addr = addr;
    f.gsw = gsw;
    f.data = data;
    f.crc = 0u;
    l9963e_frame_encode(&f, out);
}

/* a frame on its way to transceiver x; fault injection only hits the answers the
 * library waits for (primary = sent towards the transceiver that issued the command) */
static void queue_answer(l9963e_sim_t *s, l9963e_sim_xcvr_t *x, const uint8_t frame[5], uint32_t ready,
                         l9963e_iso_freq_t f, bool primary)
{
    uint8_t i;
    if (primary && (s->inject_drop > 0u)) {
        s->inject_drop--;
        return;
    }
    for (i = 0u; i < L9963E_SIM_QUEUE; i++) {
        if (!x->inflight[i].valid) {
            (void)memcpy(x->inflight[i].frame, frame, 5);
            if (primary && (s->inject_corrupt > 0u)) {
                s->inject_corrupt--;
                x->inflight[i].frame[2] ^= 0x10u;
            }
            x->inflight[i].ready_us = ready;
            x->inflight[i].freq = f;
            x->inflight[i].valid = true;
            return;
        }
    }
}

static void rxq_push(l9963e_sim_xcvr_t *x, const uint8_t frame[5])
{
    if (x->rxq_count < x->rxq_limit) {
        const uint8_t idx = (uint8_t)((x->rxq_head + x->rxq_count) % L9963E_SIM_QUEUE);
        (void)memcpy(x->rxq[idx], frame, 5);
        x->rxq_count++;
    }
}

static bool rxq_pop(l9963e_sim_xcvr_t *x, uint8_t out[5])
{
    if (x->rxq_count == 0u) {
        return false;
    }
    (void)memcpy(out, x->rxq[x->rxq_head], 5);
    x->rxq_head = (uint8_t)((x->rxq_head + 1u) % L9963E_SIM_QUEUE);
    x->rxq_count--;
    return true;
}

/* can a frame cross cable k (node k <-> node k+1; node 0 = bottom L9963T, n+1 = top L9963T)? */
static bool link_ok(const l9963e_sim_t *s, uint8_t k)
{
    return ((s->link_open >> k) & 1u) == 0u;
}

/* ---- device behaviour ----------------------------------------------------- */

static void finish_conversion(l9963e_sim_dev_t *d)
{
    uint8_t c;
    uint8_t g;
    uint32_t sum = 0u;
    const uint32_t en = R(d, 0x1Cu) & 0x3FFFu;
    const uint32_t ov_thr = (R(d, 0x0Bu) >> 8) & 0xFFu;
    const uint32_t uv_thr = R(d, 0x0Bu) & 0xFFu;

    for (c = 0u; c < 14u; c++) {
        uint32_t code = 0u;
        if (BIT(en, c) != 0u) {
            const bool even_cell = (c & 1u) != 0u; /* cell c+1 */
            const bool cur = even_cell ? (BIT(R(d, 0x0Eu), 1) != 0u) : (BIT(R(d, 0x0Eu), 2) != 0u);
            int32_t mv = (int32_t)d->cell_code[c];
            if (cur) {
                mv -= d->pcb_drop_uv[c] / 89;
            }
            code = (mv < 0) ? 0u : (uint32_t)mv;
            sum += code;
            if (code > (ov_thr << 8)) {
                R(d, 0x44u) |= 1u << c; /* VCELLx_OV */
            }
            if (code < (uv_thr << 8)) {
                R(d, 0x43u) |= 1u << c; /* VCELLx_UV */
            }
        }
        R(d, (uint8_t)(0x21u + c)) = (BIT(en, c) << 16) | code; /* d_rdy only for enabled cells */
    }
    R(d, 0x40u) = (sum >> 2) & 0x3FFFFu;                           /* vsum_batt19_2 */
    R(d, 0x41u) = ((sum & 3u) << 16) | (((sum * 89u) / 1330u) & 0xFFFFu); /* vsum_batt1_0, VBATT_DIV */
    R(d, 0x42u) |= (1u << 17) | (1u << 16);                       /* data_ready_vsum / vbattdiv */
    if (sum > (((R(d, 0x0Cu) >> 8) & 0xFFu) << 12)) {
        R(d, 0x44u) |= 1u << 14; /* VSUM_OV */
    }
    if (sum < ((R(d, 0x0Cu) & 0xFFu) << 12)) {
        R(d, 0x43u) |= 1u << 14; /* VSUM_UV */
    }
    R(d, 0x2Fu) = d->current_code & 0x3FFFFu; /* CUR_INST_Synch */
    if ((d->conv_flags & (1u << 8)) != 0u) {  /* GPIO_CONV */
        for (g = 0u; g < 7u; g++) {
            const uint8_t a = (uint8_t)(0x34u + g);
            const bool ratio = BIT(R(d, a), 17) != 0u;
            uint32_t v = d->gpio_code[g];
            const uint32_t thr = R(d, (uint8_t)(0x15u + g));
            if (ratio) {
                v = (d->vtref_code == 0u) ? 0u : ((uint32_t)d->gpio_code[g] * 65536u) / d->vtref_code;
                if (v > 0xFFFFu) {
                    v = 0xFFFFu;
                }
            }
            R(d, a) = (R(d, a) & (1u << 17)) | (1u << 16) | v;
            if (v < (((thr >> 9) & 0x1FFu) << 7)) {
                R(d, 0x45u) |= 1u << (7u + g); /* GPIOx_OT: voltage below OT threshold */
            }
            if (v > ((thr & 0x1FFu) << 7)) {
                R(d, 0x45u) |= 1u << g; /* GPIOx_UT: voltage above UT threshold */
            }
        }
        R(d, 0x4Cu) = (1u << 16) | d->vtref_code;
    }
    if ((d->conv_flags & (1u << 6)) != 0u) { /* CELL_TERM_CONV */
        R(d, 0x42u) |= d->cell_open_mask & 0x7FFFu;
    }
    if ((d->conv_flags & (1u << 4)) != 0u) { /* HWSC */
        R(d, 0x48u) |= 1u << 14;
    }
    d->converting = false;
}

static void dev_update(l9963e_sim_t *s, l9963e_sim_dev_t *d)
{
    if (d->waking && ((int32_t)(s->now_us - d->wake_at_us) >= 0)) {
        d->waking = false;
        if (d->bal_running) { /* DS 4.1.5: a wake-up stops Silent Balancing */
            d->bal_running = false;
            R(d, 0x11u) = (R(d, 0x11u) & ~3u) | 1u;
        }
        main_por(d);
        d->state = (chip_id(d) == 0u) ? L9963E_SIM_INIT : L9963E_SIM_NORMAL;
        d->last_rx_us = s->now_us;
    }
    if (d->converting && ((int32_t)(s->now_us - d->conv_done_us) >= 0)) {
        finish_conversion(d);
    }
    if (d->bal_running && ((R(d, 0x04u) >> 16) & 3u) == 2u && ((int32_t)(s->now_us - d->bal_end_us) >= 0)) {
        d->bal_running = false;
        R(d, 0x11u) = (R(d, 0x11u) & ~3u) | 1u; /* eof_bal */
    }
    if ((d->state == L9963E_SIM_NORMAL) && !d->waking && (BIT(R(d, 0x03u), 17) == 0u) &&
        ((s->now_us - d->last_rx_us) > sleep_timeout_us(d))) {
        d->state = L9963E_SIM_SLEEP;
        d->bal_running = silent_balancing(d);
        R(d, 0x3Cu) |= 1u; /* Comm_timeout_flt */
    }
}

static void sim_update(l9963e_sim_t *s)
{
    uint8_t i;
    uint8_t k;
    for (i = 0u; i < s->n_devices; i++) {
        dev_update(s, &s->dev[i]);
    }
    for (k = 0u; k < 2u; k++) {
        l9963e_sim_xcvr_t *x = &s->x[k];
        const bool l9963t = (k == 1u) || (s->port.caps.phy == L9963E_PHY_L9963T);
        for (i = 0u; i < L9963E_SIM_QUEUE; i++) {
            l9963e_sim_answer_t *a = &x->inflight[i];
            if (a->valid && ((int32_t)(s->now_us - a->ready_us) >= 0)) {
                const l9963e_iso_freq_t rx_freq = l9963t ? x->rx_freq : a->freq;
                if (a->freq == rx_freq) {
                    rxq_push(x, a->frame);
                }
                a->valid = false;
            }
        }
    }
}

static bool in_flight(const l9963e_sim_xcvr_t *x)
{
    uint8_t i;
    for (i = 0u; i < L9963E_SIM_QUEUE; i++) {
        if (x->inflight[i].valid) {
            return true;
        }
    }
    return false;
}

static void refresh_dynamic(l9963e_sim_t *s, l9963e_sim_dev_t *d)
{
    uint32_t samples = 0u;
    int32_t acc;
    /* ADCV_CONV: SOC and DUTY_ON read back as status (DS Table 56) */
    R(d, 0x0Du) &= ~((1u << 15) | (1u << 12));
    if (d->converting) {
        R(d, 0x0Du) |= (1u << 15) | (1u << 12);
    }
    /* FSM status: Normal */
    R(d, 0x12u) = (R(d, 0x12u) & ~(0xFu << 8)) | (4u << 8);
    /* coulomb counter */
    if (BIT(R(d, 0x20u), 12) != 0u) {
        samples = ((s->now_us - d->cc_t0_us) * 100u) / 32825u;
        if (samples > 0xFFFFu) {
            samples = 0xFFFFu;
        }
    }
    acc = (int32_t)samples * l9963e_conv_sign18(d->current_code);
    R(d, 0x31u) = samples;
    R(d, 0x32u) = ((uint32_t)acc >> 16) & 0xFFFFu;
    R(d, 0x33u) = (uint32_t)acc & 0xFFFFu;
    R(d, 0x30u) = d->current_code & 0x3FFFFu;
    R(d, 0x3Bu) = (R(d, 0x3Bu) & ~0xFFu) | d->temp_code;
    R(d, 0x5Bu) = (R(d, 0x5Bu) & ~(1u << 11)) | ((((int32_t)(s->now_us - d->nvm_busy_until_us)) < 0) ? (1u << 11) : 0u);
    if (d == &s->dev[0]) {
        uint8_t k;
        bool fault = false;
        for (k = 0u; k < s->n_devices; k++) {
            fault = fault || (BIT(s->dev[k].reg[0x01u], 0) != 0u); /* FaultL_force anywhere -> FAULTL low unit */
        }
        R(d, 0x3Cu) = (R(d, 0x3Cu) & ~(1u << 3)) | (fault ? (1u << 3) : 0u);
    }
    /* digital inputs GPI3..9 -> GPOxOn_and_GPI93 bits 2..8 */
    {
        uint8_t g;
        for (g = 0u; g < 7u; g++) {
            R(d, 0x13u) = (R(d, 0x13u) & ~(1u << (2u + g))) | ((d->gpi[g] ? 1u : 0u) << (2u + g));
        }
    }
}

static void do_write(l9963e_sim_t *s, l9963e_sim_dev_t *d, uint8_t addr, uint32_t data)
{
    const l9963e_reg_access_t *acc;
    if ((addr == 0u) || (addr > L9963E_REG_ADDR_MAX)) {
        return;
    }
    acc = &l9963e_reg_access[addr];
    if (d->state == L9963E_SIM_INIT) {
        /* DS 4.1.2: only chip_ID, isotx_en_h and iso_freq_sel are writable in Init */
        if (addr == 0x01u) {
            const uint32_t m = 0x3E000u | 0x1000u | 0x300u;
            R(d, 0x01u) = (R(d, 0x01u) & ~m) | (data & m);
            if (chip_id(d) != 0u) {
                d->state = L9963E_SIM_NORMAL;
            }
        }
        return;
    }
    if (addr == 0x01u) {
        data = (data & ~0x3E000u) | (R(d, 0x01u) & 0x3E000u); /* chip_ID locked */
    }
    if ((addr == 0x01u) && (BIT(R(d, 0x05u), 15) != 0u)) {
        data = (data & ~0x1300u) | (R(d, 0x01u) & 0x1300u); /* Lock_isoh_isofreq */
    }
    R(d, addr) = (R(d, addr) & ~acc->rw_msk) | (data & acc->rw_msk);

    /* write-only commands */
    if ((addr == 0x0Du) && (BIT(data, 15) != 0u) && !d->converting) {
        const uint8_t filt = (uint8_t)((R(d, 0x0Du) >> 9) & 7u);
        d->converting = true;
        d->conv_flags = data & acc->wo_msk;
        d->conv_done_us = s->now_us + l9963e_conv_data_ready_us(filt) - 50u;
    }
    if (addr == 0x12u) {
        const uint32_t rst = (data >> 14) & 3u;
        const uint32_t slp = (data >> 12) & 3u;
        if (rst == 2u) {
            const uint32_t ct = R(d, 0x02u) & (3u << 16);
            reset_regs(d);
            R(d, 0x02u) = (R(d, 0x02u) & ~(3u << 16)) | ct;
            d->state = L9963E_SIM_INIT;
            d->converting = false;
            d->bal_running = false;
        }
        if (slp == 2u) {
            d->state = L9963E_SIM_SLEEP;
            d->bal_running = silent_balancing(d);
        }
    }
    if (addr == 0x03u) {
        const uint32_t code = (data >> 14) & 3u;
        if (code == 2u) { /* start */
            uint8_t c;
            uint32_t max_thr = 0u;
            const bool fine = BIT(R(d, 0x04u), 15) != 0u;
            for (c = 0u; c < 14u; c++) {
                const uint32_t balx = (c < 6u) ? ((R(d, 0x11u) >> (4u + 2u * c)) & 3u)
                                               : ((R(d, 0x10u) >> (2u * (c - 6u))) & 3u);
                if (balx == 2u) {
                    const uint8_t reg = (uint8_t)(0x0Au - (c / 2u));
                    const uint32_t thr = ((c & 1u) == 0u) ? (R(d, reg) & 0x7Fu) : ((R(d, reg) >> 8) & 0x7Fu);
                    if (thr > max_thr) {
                        max_thr = thr;
                    }
                }
            }
            d->bal_running = true;
            d->bal_end_us = s->now_us + max_thr * (fine ? 4000000u : 512000000u);
            R(d, 0x11u) = (R(d, 0x11u) & ~3u) | 2u; /* bal_on */
        } else if (code == 1u) { /* stop */
            d->bal_running = false;
            R(d, 0x11u) &= ~3u;
        } else {
            /* no effect */
        }
    }
    if ((addr == 0x20u) && (BIT(data, 12) != 0u) && (d->cc_t0_us == 0u)) {
        d->cc_t0_us = s->now_us; /* coulomb counter starts counting */
    }
    if ((addr == 0x05u) && (BIT(data, 16) != 0u)) {
        uint8_t k;
        R(d, 0x1Eu) |= (1u << 17) | (1u << 7);
        for (k = 0u; k < 7u; k++) { /* NVM download */
            R(d, (uint8_t)(0x54u + k)) = d->nvm[k];
        }
        R(d, 0x5Bu) = (R(d, 0x5Bu) & ~0xFFu) | d->nvm_cntr;
    }
    if (addr == 0x5Cu) { /* NVM_UNLCK_PRG: two keys, then the operation programmed in NVM_CMD_CNTR */
        if (data == 0x1572Fu) {
            d->nvm_key1 = true;
        } else if ((data == 0x1602Fu) && d->nvm_key1 && (BIT(R(d, 0x5Bu), 8) != 0u)) {
            const uint32_t oper = (R(d, 0x5Bu) >> 9) & 3u;
            uint8_t k;
            for (k = 0u; k < 7u; k++) {
                if (oper == 2u) {
                    d->nvm[k] = 0u;
                } else if (oper == 3u) {
                    d->nvm[k] = (uint16_t)(d->nvm[k] | R(d, (uint8_t)(0x4Du + k)));
                } else {
                    /* no action */
                }
            }
            if (oper == 3u) {
                d->nvm_cntr++;
            }
            d->nvm_busy_until_us = s->now_us + 10000u;
            d->nvm_key1 = false;
        } else {
            d->nvm_key1 = false;
        }
    }
}

/* burst answer payloads, DS Tables 24-26 */
static uint8_t burst_payload(l9963e_sim_t *s, l9963e_sim_dev_t *d, uint8_t cmd, uint32_t *p)
{
    uint8_t k;
    refresh_dynamic(s, d);
    if (cmd == 0x78u) {
        for (k = 0u; k < 14u; k++) {
            p[k] = (BIT(R(d, 0x1Cu), k) << 17) | (R(d, (uint8_t)(0x21u + k)) & 0x1FFFFu);
        }
        p[14] = R(d, 0x40u) & 0x3FFFFu;
        p[15] = R(d, 0x41u) & 0x3FFFFu;
        p[16] = (BIT(R(d, 0x42u), 17) << 17) | (BIT(R(d, 0x42u), 16) << 16) | (BIT(R(d, 0x0Du), 15) << 15) |
                (BIT(R(d, 0x0Du), 14) << 14) | (BIT(R(d, 0x0Du), 13) << 13) | (BIT(R(d, 0x0Du), 12) << 12) |
                (BIT(R(d, 0x44u), 14) << 11) | (BIT(R(d, 0x43u), 14) << 10) | (BIT(R(d, 0x04u), 15) << 9) |
                (((R(d, 0x03u) >> 7) & 0x7Fu) << 2) | (BIT(R(d, 0x11u), 1) << 1) | BIT(R(d, 0x11u), 0);
        p[17] = R(d, 0x30u) & 0x3FFFFu;
        /* data_ready bits are cleared by this command */
        for (k = 0u; k < 14u; k++) {
            R(d, (uint8_t)(0x21u + k)) &= ~(1u << 16);
        }
        R(d, 0x42u) &= ~((1u << 17) | (1u << 16));
        return 18u;
    }
    if (cmd == 0x7Au) {
        const uint32_t f1 = R(d, 0x3Cu);
        const uint32_t f2 = R(d, 0x3Du);
        const uint32_t fm2 = R(d, 0x1Eu);
        const uint32_t fc = R(d, 0x47u);
        const uint32_t gen = R(d, 0x01u);
        p[0] = (BIT(R(d, 0x0Du), 14) << 17) | (BIT(R(d, 0x0Du), 16) << 16) | (BIT(R(d, 0x20u), 9) << 15) |
               (BIT(R(d, 0x20u), 8) << 14) | (BIT(R(d, 0x3Bu), 8) << 13) | (((f1 >> 6) & 0xFFu) << 5) |
               (R(d, 0x12u) & 0x1Fu);
        p[1] = (BIT(f2, 8) << 17) | (BIT(f2, 7) << 16) | (BIT(f2, 6) << 15) | (BIT(f2, 5) << 14) | (BIT(fm2, 7) << 13) |
               (BIT(f2, 3) << 12) | (BIT(f2, 2) << 11) | ((fc & 0x7Fu) << 4) | ((fc >> 10) & 0xFu);
        p[2] = (BIT(fc, 9) << 17) | (BIT(fc, 8) << 16) | (BIT(fc, 7) << 15) | (BIT(fm2, 17) << 14) |
               ((R(d, 0x3Eu) >> 2) & 0x3FFFu);
        p[3] = (((R(d, 0x49u) >> 14) & 0xFu) << 14) | ((R(d, 0x3Fu) >> 2) & 0x3FFFu);
        p[4] = (BIT(fm2, 12) << 17) | (BIT(R(d, 0x48u), 14) << 16) | (R(d, 0x42u) & 0x7FFFu);
        p[5] = (BIT(fm2, 16) << 17) | (BIT(f1, 0) << 16) | (BIT(fm2, 14) << 15) | (BIT(fm2, 10) << 14) |
               (R(d, 0x43u) & 0x3FFFu);
        p[6] = (BIT(R(d, 0x44u), 16) << 17) | (BIT(R(d, 0x43u), 16) << 16) | (BIT(R(d, 0x43u), 15) << 15) |
               (BIT(R(d, 0x43u), 14) << 14) | (R(d, 0x44u) & 0x3FFFu);
        p[7] = (BIT(R(d, 0x11u), 1) << 17) | (BIT(R(d, 0x11u), 0) << 16) | (BIT(R(d, 0x44u), 15) << 15) |
               (BIT(R(d, 0x44u), 14) << 14) | (R(d, 0x45u) & 0x3FFFu);
        p[8] = (BIT(R(d, 0x13u), 14) << 17) | (BIT(R(d, 0x13u), 13) << 16) | (BIT(R(d, 0x13u), 12) << 15) |
               (BIT(R(d, 0x13u), 11) << 14) | (R(d, 0x46u) & 0x3FFFu);
        p[9] = (BIT(f1, 3) << 17) | (BIT(R(d, 0x13u), 17) << 16) | (BIT(R(d, 0x13u), 16) << 15) |
               (BIT(R(d, 0x13u), 15) << 14) | (((R(d, 0x4Bu) >> 11) & 0x7Fu) << 7) | (R(d, 0x4Bu) & 0x7Fu);
        p[10] = (BIT(f1, 5) << 17) | (BIT(f1, 4) << 16) | (BIT(gen, 3) << 15) | (BIT(gen, 2) << 14) |
                (R(d, 0x48u) & 0x3FFFu);
        p[11] = (BIT(f2, 1) << 17) | (((gen >> 4) & 7u) << 14) | (R(d, 0x49u) & 0x3FFFu);
        p[12] = (BIT(f2, 0) << 17) | (BIT(f2, 10) << 16) | (BIT(R(d, 0x06u), 17) << 15) | (BIT(R(d, 0x06u), 15) << 14) |
                (R(d, 0x4Au) & 0x3FFFu);
        return 13u;
    }
    if (cmd == 0x7Bu) {
        p[0] = (BIT(R(d, 0x20u), 12) << 17) | (BIT(R(d, 0x3Du), 3) << 16) | R(d, 0x31u);
        p[1] = (BIT(R(d, 0x20u), 9) << 17) | (BIT(R(d, 0x20u), 8) << 16) | R(d, 0x32u);
        p[2] = (BIT(R(d, 0x3Du), 1) << 17) | (BIT(R(d, 0x3Du), 0) << 16) | R(d, 0x33u);
        p[3] = R(d, 0x2Fu) & 0x3FFFFu;
        p[4] = R(d, 0x30u) & 0x3FFFFu;
        for (k = 0u; k < 7u; k++) {
            p[5u + k] = (BIT(R(d, 0x45u), 7u + k) << 17) | (R(d, (uint8_t)(0x34u + k)) & 0x1FFFFu);
            R(d, (uint8_t)(0x34u + k)) &= ~(1u << 16);
        }
        p[12] = (BIT(R(d, 0x1Eu), 7) << 17) | (R(d, 0x4Cu) & 0x1FFFFu);
        p[13] = (BIT(R(d, 0x45u), 0) << 17) | (BIT(R(d, 0x45u), 1) << 16) | (BIT(R(d, 0x45u), 2) << 15) |
                (BIT(R(d, 0x45u), 3) << 14) | (BIT(R(d, 0x45u), 4) << 13) | (BIT(R(d, 0x45u), 5) << 12) |
                (BIT(R(d, 0x45u), 6) << 11) | (BIT(R(d, 0x11u), 1) << 10) | (BIT(R(d, 0x11u), 0) << 9) |
                (BIT(R(d, 0x3Bu), 8) << 8) | (R(d, 0x3Bu) & 0xFFu);
        R(d, 0x4Cu) &= ~(1u << 16);
        d->cc_t0_us = s->now_us; /* accumulator and sample counter reset */
        return 14u;
    }
    return 0u;
}

/* An answer of the device at chain position pos (1..n): DS 4.2.3 "generates answers in both
 * directions" - down to the bottom transceiver and, in a ring, up to the top one. */
static void send_answer(l9963e_sim_t *s, uint8_t side, uint8_t pos, const uint8_t frame[5], uint32_t extra_us,
                        l9963e_iso_freq_t f)
{
    uint8_t k;
    bool down = true;
    bool up = s->ring;
    for (k = 0u; k < pos; k++) {
        down = down && link_ok(s, k);
    }
    for (k = pos; k <= s->n_devices; k++) {
        /* cable above device k intact and its port H (isotx_en_h) enabled */
        up = up && link_ok(s, k) && (BIT(R(&s->dev[k - 1u], 0x01u), 12) != 0u);
    }
    if (down) {
        queue_answer(s, &s->x[0], frame, s->now_us + latency_us(pos, f) + extra_us, f, side == 0u);
    }
    if (up) {
        queue_answer(s, &s->x[1], frame, s->now_us + latency_us((uint8_t)(s->n_devices - pos + 1u), f) + extra_us, f,
                     side == 1u);
    }
}

/* one command frame enters the chain: from the bottom (side 0, travels up) or from the
 * top transceiver of a ring (side 1, travels down) */
static void process_command(l9963e_sim_t *s, const uint8_t frame[5], l9963e_iso_freq_t freq, uint8_t side)
{
    l9963e_frame_fields_t f;
    uint8_t step;
    const uint8_t n = s->n_devices;
    const uint8_t rc = (uint8_t)(frame[1] & 1u);

    l9963e_frame_decode(frame, &f);
    s->commands++;
    s->rc_seen[rc]++;
    if (f.dev == 0u) {
        s->broadcasts++;
    }
    for (step = 0u; step < n; step++) {
        const uint8_t j = (side == 0u) ? step : (uint8_t)(n - 1u - step); /* device index */
        const uint8_t cable = (side == 0u) ? j : (uint8_t)(j + 1u);         /* cable crossed to reach it */
        l9963e_sim_dev_t *d = &s->dev[j];
        const bool fwd = BIT(R(d, 0x01u), 12) != 0u; /* isotx_en_h before processing */
        if (!link_ok(s, cable)) {
            return;
        }
        if ((side == 1u) && !fwd) {
            return; /* port H disabled: the frame from above is not received */
        }
        if (d->state == L9963E_SIM_SLEEP) {
            if (!d->waking) {
                d->waking = true;
                d->wake_at_us = s->now_us + 2000u; /* TWAKEUP */
                s->wake_frames++;
            } else if ((f.dev == 0u) && f.rw_burst) {
                /* DS 4.1.4: a frame before TWAKEUP may be discarded - here the broadcast
                 * write of the addressing procedure, which must wait for the wake-up */
                s->bcast_while_waking++;
            } else {
                /* wake-up frames and probes may hit a waking unit by design */
            }
            return; /* frame only wakes, it is not interpreted or forwarded */
        }
        if (dev_freq(d) != freq) {
            return;
        }
        d->last_rx_us = s->now_us;
        d->frames_seen++;
        if ((f.dev == 0u) && f.rw_burst) {
            do_write(s, d, f.addr, f.data);
            if ((side == 0u) && (j == 0u) && ((s->port.caps.phy == L9963E_PHY_DIRECT_SPI) || s->bcast_echo)) {
                uint8_t ans[5];
                build_frame(ans, true, true, 0u, f.addr, (uint8_t)(f.gsw & 3u), f.data);
                queue_answer(s, &s->x[0], ans, s->now_us + latency_us(1u, dev_freq(d)), dev_freq(d), true);
            }
        } else if ((d->state == L9963E_SIM_NORMAL) && (f.dev != 0u) && (f.dev == chip_id(d))) {
            const uint8_t gsw = (uint8_t)((d->gsw_fault ? 2u : 0u) | (s->rc_broken ? 0u : rc));
            if (!f.rw_burst && (l9963e_burst_frame_count(f.addr) != 0u)) {
                uint32_t p[18];
                const uint8_t n = burst_payload(s, d, f.addr, p);
                uint8_t k;
                for (k = 0u; k < n; k++) {
                    uint8_t ans[5];
                    if (s->inject_burst_drop_index == k) {
                        s->inject_burst_drop_index = 0xFFu;
                        continue;
                    }
                    build_frame(ans, false, true, chip_id(d), (k == 0u) ? f.addr : (uint8_t)(0x60u | (k + 1u)), gsw,
                                p[k]);
                    send_answer(s, side, (uint8_t)(j + 1u), ans, (uint32_t)k * frame_time_us(dev_freq(d)),
                                dev_freq(d));
                }
            } else {
                uint8_t ans[5];
                uint32_t v;
                if (f.rw_burst) {
                    do_write(s, d, f.addr, f.data);
                }
                refresh_dynamic(s, d);
                v = ((f.addr >= 1u) && (f.addr <= L9963E_REG_ADDR_MAX)) ? R(d, f.addr) : 0u;
                build_frame(ans, false, false, chip_id(d), f.addr, gsw, v);
                if (!f.rw_burst && (f.addr >= 1u) && (f.addr <= L9963E_REG_ADDR_MAX)) {
                    R(d, f.addr) &= ~l9963e_reg_access[f.addr].rlr_msk; /* clear on read */
                }
                send_answer(s, side, (uint8_t)(j + 1u), ans, 0u, dev_freq(d));
            }
            return;
        } else {
            /* not addressed: pass on */
        }
        if ((side == 0u) && !fwd) {
            return; /* port H disabled: not forwarded upwards (port L always forwards) */
        }
    }
    /* the frame passed every device and leaves the chain at the far end */
    if ((side == 0u) && s->ring && link_ok(s, n)) {
        queue_answer(s, &s->x[1], frame, s->now_us + latency_us(n, freq), freq, false);
    } else if ((side == 1u) && link_ok(s, 0u)) {
        queue_answer(s, &s->x[0], frame, s->now_us + latency_us(n, freq), freq, false);
    } else {
        /* open end */
    }
}

/* ---- port callbacks ------------------------------------------------------- */

/* level the L9963T samples at NCS assertion: a change younger than the setup time is not seen */
static bool latch_pin(l9963e_sim_t *s, bool level, bool prev, bool *pending, uint32_t change_us)
{
    if (!*pending) {
        return level;
    }
    if ((uint64_t)(s->now_us - change_us) * 1000u >= s->pin_setup_ns) {
        *pending = false;
        return level;
    }
    s->pin_setup_violations++;
    return prev;
}

static l9963e_status_t sim_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    l9963e_sim_xcvr_t *x = (l9963e_sim_xcvr_t *)ctx;
    l9963e_sim_t *s = x->sim;
    const bool l9963t = (x->side == 1u) || (s->port.caps.phy == L9963E_PHY_L9963T);
    size_t off;
    const bool txen = latch_pin(s, x->txen, x->txen_prev, &x->txen_pending, x->txen_change_us);
    const bool isofreq = latch_pin(s, x->isofreq_pin, x->isofreq_prev, &x->isofreq_pending, x->isofreq_change_us);
    static const uint8_t idle[5] = { 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu };
    static const uint8_t busy[5] = { 0xC1u, 0xFCu, 0xFFu, 0xFCu, 0xDEu };
    static const uint8_t tmo[5] = { 0xC1u, 0xFCu, 0xFFu, 0xFCu, 0x87u };

    if ((len == 0u) || ((len % 5u) != 0u)) {
        return L9963E_ERR_PARAM;
    }
    for (off = 0u; off < len; off += 5u) {
        const uint8_t *mosi = &tx[off];
        bool is_cmd;
        /* L9963T Table 9: ISOFREQ is latched at NCS assertion; RX uses it at once,
         * TX only after the frame of this NCS window has been transmitted */
        const l9963e_iso_freq_t latched = isofreq ? L9963E_ISO_FAST : L9963E_ISO_SLOW;
        if (l9963t) {
            x->rx_freq = latched;
        }
        s->now_us += 5u * s->byte_time_us;
        sim_update(s);
        while ((x->side == 0u) && (s->inject_stale > 0u)) {
            uint8_t st[5];
            s->inject_stale--;
            build_frame(st, false, false, 1u, 0x01u, 0u, 0x2000u);
            rxq_push(x, st);
        }
        s->frames++;
        x->frames++;
        /* MISO */
        if (!rxq_pop(x, &rx[off])) {
            if (l9963t) {
                (void)memcpy(&rx[off], idle, 5);
            } else {
                (void)memcpy(&rx[off], in_flight(x) ? busy : tmo, 5);
            }
        }
        /* MOSI */
        is_cmd = l9963e_frame_crc_ok(mosi) && ((mosi[0] & 0x80u) != 0u);
        if (l9963t && !txen) {
            x->tx_freq = latched; /* nothing transmitted: TX takes the new rate at once */
            continue;
        }
        if (is_cmd) {
            const l9963e_iso_freq_t f = l9963t ? x->tx_freq : dev_freq(&s->dev[0]);
            if (in_flight(x)) {
                s->gap_violations++;
            }
            {
                /* gap from the END of the previous command frame to the START of this one,
                 * the quantity the inter-frame time of DS eq. (20) applies to */
                const uint32_t start = s->now_us - 5u * s->byte_time_us;
                if ((s->commands > 0u) && ((start - s->last_cmd_us) < s->min_cmd_gap_us)) {
                    s->min_cmd_gap_us = start - s->last_cmd_us;
                }
                s->last_cmd_us = s->now_us;
            }
            x->commands++;
            process_command(s, mosi, f, x->side);
        }
        if (l9963t) {
            x->tx_freq = latched; /* L9963T 4.4 / Table 9 */
        }
    }
    return L9963E_OK;
}

static uint32_t sim_time(void *ctx)
{
    l9963e_sim_t *s = ((l9963e_sim_xcvr_t *)ctx)->sim;
    const uint32_t t = s->now_us++;
    return (s->time_res_us > 1u) ? ((t / s->time_res_us) * s->time_res_us) : t;
}

static void sim_delay(void *ctx, uint32_t us)
{
    l9963e_sim_t *s = ((l9963e_sim_xcvr_t *)ctx)->sim;
    s->now_us += us;
}

static void sim_pin_write(void *ctx, l9963e_pin_t pin, bool level)
{
    l9963e_sim_xcvr_t *x = (l9963e_sim_xcvr_t *)ctx;
    l9963e_sim_t *s = x->sim;
    switch (pin) {
    case L9963E_PIN_TXEN:
        if (level != x->txen) {
            x->txen_prev = x->txen;
            x->txen_pending = true;
            x->txen_change_us = s->now_us;
        }
        x->txen = level;
        break;
    case L9963E_PIN_ISOFREQ:
        if (level != x->isofreq_pin) {
            x->isofreq_prev = x->isofreq_pin;
            x->isofreq_pending = true;
            x->isofreq_change_us = s->now_us;
        }
        x->isofreq_pin = level;
        break;
    case L9963E_PIN_TXAMP:
        x->txamp_pin = level;
        break;
    case L9963E_PIN_DIS:
        x->dis_pin = level;
        break;
    default:
        break;
    }
}

static bool sim_pin_read(void *ctx, l9963e_pin_t pin)
{
    l9963e_sim_xcvr_t *x = (l9963e_sim_xcvr_t *)ctx;
    l9963e_sim_t *s = x->sim;
    sim_update(s);
    if (pin == L9963E_PIN_BNE) {
        return x->rxq_count > 0u;
    }
    if ((pin == L9963E_PIN_FAULT) && (x->side == 0u)) {
        uint8_t k;
        for (k = 0u; k < s->n_devices; k++) {
            if (BIT(s->dev[k].reg[0x01u], 0) != 0u) {
                return true; /* FaultL_force propagates down the chain */
            }
        }
        return false;
    }
    return false;
}

/* ---- public ------------------------------------------------------------------ */

static void xcvr_init(l9963e_sim_t *s, uint8_t side)
{
    l9963e_sim_xcvr_t *x = &s->x[side];
    x->sim = s;
    x->side = side;
    x->txen = true;
    x->txen_prev = true;
    x->tx_freq = L9963E_ISO_SLOW;
    x->rx_freq = L9963E_ISO_SLOW;
    x->rxq_limit = (side == 0u) ? (uint8_t)L9963E_SIM_QUEUE : 20u; /* top: L9963T MAX_RX_QUEUE_FRAME_NUMBER */
}

static void port_fill(l9963e_sim_t *s, l9963e_port_t *p, uint8_t side, l9963e_phy_t phy, bool has_txen, bool has_bne)
{
    p->ctx = &s->x[side];
    p->spi_xfer = sim_xfer;
    p->time_us = sim_time;
    p->delay_us = sim_delay;
    p->pin_write = sim_pin_write;
    p->pin_read = sim_pin_read;
    p->caps.phy = phy;
    p->caps.has_txen = has_txen && (phy == L9963E_PHY_L9963T);
    p->caps.has_bne = has_bne && (phy == L9963E_PHY_L9963T);
    p->caps.has_isofreq = (phy == L9963E_PHY_L9963T);
    p->caps.has_txamp = (phy == L9963E_PHY_L9963T);
    p->caps.has_dis = (phy == L9963E_PHY_L9963T);
    p->caps.hw_inter_frame = false;
}

void l9963e_sim_init(l9963e_sim_t *s, uint8_t n, l9963e_phy_t phy, bool has_txen, bool has_bne)
{
    uint8_t i;
    uint8_t c;
    (void)memset(s, 0, sizeof(*s));
    s->n_devices = n;
    s->byte_time_us = 2u;
    xcvr_init(s, 0u);
    xcvr_init(s, 1u);
    s->pin_setup_ns = 1400u;
    s->time_res_us = 1u;
    s->min_cmd_gap_us = 0xFFFFFFFFu;
    s->inject_burst_drop_index = 0xFFu;
    for (i = 0u; i < n; i++) {
        reset_regs(&s->dev[i]);
        s->dev[i].state = L9963E_SIM_SLEEP;
        s->dev[i].vtref_code = (uint16_t)(4900000u / 89u);
        s->dev[i].temp_code = 0xE0u; /* about 55 degC */
        for (c = 0u; c < 14u; c++) {
            s->dev[i].cell_code[c] = (uint16_t)((3700000u + (uint32_t)i * 1000u + (uint32_t)c) / 89u);
        }
        for (c = 0u; c < 7u; c++) {
            s->dev[i].gpio_code[c] = (uint16_t)(2450000u / 89u);
        }
    }
    port_fill(s, &s->port, 0u, phy, has_txen, has_bne);
    s->now_us = 1000u;
}

void l9963e_sim_ring_init(l9963e_sim_t *s, bool has_txen, bool has_bne)
{
    s->ring = true;
    port_fill(s, &s->port_top, 1u, L9963E_PHY_L9963T, has_txen, has_bne);
}

const l9963e_port_t *l9963e_sim_port(l9963e_sim_t *s)
{
    return &s->port;
}

const l9963e_port_t *l9963e_sim_port_top(l9963e_sim_t *s)
{
    return &s->port_top;
}

void l9963e_sim_advance(l9963e_sim_t *s, uint32_t us)
{
    s->now_us += us;
    sim_update(s);
}

void l9963e_sim_set_cell_mv(l9963e_sim_t *s, uint8_t dev, uint8_t cell, uint32_t mv)
{
    s->dev[dev - 1u].cell_code[cell - 1u] = (uint16_t)((mv * 1000u) / 89u);
}

void l9963e_sim_set_gpio_mv(l9963e_sim_t *s, uint8_t dev, uint8_t gpio, uint32_t mv)
{
    if (gpio == 0u) {
        s->dev[dev - 1u].vtref_code = (uint16_t)((mv * 1000u) / 89u);
    } else {
        s->dev[dev - 1u].gpio_code[gpio - 3u] = (uint16_t)((mv * 1000u) / 89u);
    }
}

void l9963e_sim_set_isense_nv(l9963e_sim_t *s, uint8_t dev, int32_t nv)
{
    s->dev[dev - 1u].current_code = (uint32_t)(nv / 1330) & 0x3FFFFu;
}

uint32_t *l9963e_sim_reg(l9963e_sim_t *s, uint8_t dev, uint8_t addr)
{
    return &s->dev[dev - 1u].reg[addr];
}

void l9963e_sim_force_addressed(l9963e_sim_t *s, l9963e_iso_freq_t f)
{
    uint8_t i;
    for (i = 0u; i < s->n_devices; i++) {
        l9963e_sim_dev_t *d = &s->dev[i];
        const bool top = ((uint32_t)(i + 1u) == s->n_devices);
        uint32_t v = R(d, 0x01u) & ~(0x3E000u | 0x1000u | 0x300u | 0x2u);
        v |= ((uint32_t)(i + 1u) << 13) | ((uint32_t)f << 8);
        v |= (!top || s->ring) ? 0x1000u : 0u; /* isotx_en_h */
        v |= top ? 0x2u : 0u;                   /* Farthest_Unit */
        R(d, 0x01u) = v;
        d->state = L9963E_SIM_NORMAL;
        d->waking = false;
        d->last_rx_us = s->now_us;
    }
    for (i = 0u; i < 2u; i++) {
        l9963e_sim_xcvr_t *x = &s->x[i];
        x->isofreq_pin = (f == L9963E_ISO_FAST);
        x->isofreq_prev = x->isofreq_pin;
        x->isofreq_pending = false;
        x->tx_freq = f;
        x->rx_freq = f;
    }
}

void l9963e_sim_power_cycle(l9963e_sim_t *s)
{
    uint8_t i;
    for (i = 0u; i < s->n_devices; i++) {
        reset_regs(&s->dev[i]);
        s->dev[i].state = L9963E_SIM_SLEEP;
        s->dev[i].waking = false;
        s->dev[i].converting = false;
        s->dev[i].bal_running = false;
    }
    for (i = 0u; i < 2u; i++) {
        s->x[i].rxq_count = 0u;
        (void)memset(s->x[i].inflight, 0, sizeof(s->x[i].inflight));
    }
}
