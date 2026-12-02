/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_timing.c
 * @brief Inter-frame delay model, DS13636 §6.11.5 equation (20).
 */
#include "l9963e/l9963e_timing.h"

#define PS_PER_NS (1000uLL)
#define PS_PER_US (1000000uLL)

/* DS p.26 / Table 18 */
#define T_BIT_FAST_PS (375000uLL)     /* 2.66 Mbps -> 375 ns */
#define T_BIT_SLOW_PS (3000000uLL)    /* 333.3 kbps -> 3 us */
#define T_ANSWER_FAST_PS (4500000uLL) /* T_ANSWER_DELAY_FAST */
#define T_ANSWER_SLOW_PS (9000000uLL) /* T_ANSWER_DELAY_SLOW */
#define FORMULA_FRAME_BITS (41uLL)
/* T_wire = 3.335 ns/m * sqrt(eps_r) * L:  ps = 3335 * (sqrt(eps)*1e5) * L_cm / 1e7 */
#define WIRE_PS_NUM (3335uLL)
#define WIRE_PS_DEN (10000000uLL)
#define EPS_X100_TO_SQRT_E5 (100000000uLL) /* sqrt(eps_x100 * 1e8) = sqrt(eps) * 1e5 */

uint64_t l9963e_isqrt64(uint64_t x)
{
    uint64_t rem = x;
    uint64_t res = 0u;
    uint64_t bit = 1uLL << 62;

    while (bit > rem) {
        bit >>= 2;
    }
    while (bit != 0u) {
        if (rem >= (res + bit)) {
            rem -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

static uint64_t inter_frame_min_ps(uint8_t n, l9963e_iso_freq_t f, uint16_t len_cm, uint16_t eps_x100)
{
    const uint64_t t_bit = (f == L9963E_ISO_FAST) ? T_BIT_FAST_PS : T_BIT_SLOW_PS;
    const uint64_t t_answer = (f == L9963E_ISO_FAST) ? T_ANSWER_FAST_PS : T_ANSWER_SLOW_PS;
    const uint64_t sqrt_eps_e5 = l9963e_isqrt64((uint64_t)eps_x100 * EPS_X100_TO_SQRT_E5);
    const uint64_t t_wire = (WIRE_PS_NUM * sqrt_eps_e5 * (uint64_t)len_cm) / WIRE_PS_DEN;
    const uint64_t t_ins = t_bit / 3uLL;

    return (2uLL * (((uint64_t)n * (t_wire + t_ins)) + (FORMULA_FRAME_BITS * t_bit))) + t_answer;
}

static uint32_t div_ceil_u64(uint64_t num, uint64_t den)
{
    return (uint32_t)((num + den - 1uLL) / den);
}

uint32_t l9963e_timing_inter_frame_min_ns(uint8_t n_devices, l9963e_iso_freq_t iso_freq, uint16_t wire_length_cm,
                                          uint16_t eps_r_x100)
{
    return div_ceil_u64(inter_frame_min_ps(n_devices, iso_freq, wire_length_cm, eps_r_x100), PS_PER_NS);
}

l9963e_status_t l9963e_timing_compute(const l9963e_timing_input_t *in, l9963e_timing_t *out)
{
    uint64_t min_ps;
    uint16_t safety;

    if ((in == NULL) || (out == NULL)) {
        return L9963E_ERR_PARAM;
    }
    safety = (in->safety_permille == 0u) ? (uint16_t)L9963E_TIMING_SAFETY_DEFAULT : in->safety_permille;
    if ((in->n_devices < 1u) || (in->n_devices > L9963E_DEV_ID_MAX) || (in->eps_r_x100 < 100u) ||
        (safety < 1000u) || ((in->iso_freq != L9963E_ISO_FAST) && (in->iso_freq != L9963E_ISO_SLOW))) {
        return L9963E_ERR_PARAM;
    }
    min_ps = inter_frame_min_ps(in->n_devices, in->iso_freq, in->wire_length_cm, in->eps_r_x100);
    out->inter_frame_min_ns = div_ceil_u64(min_ps, PS_PER_NS);
    out->inter_frame_us = div_ceil_u64(min_ps * (uint64_t)safety, PS_PER_US * 1000uLL);
    /* the answer is buffered in the master after one full round trip: same bound */
    out->answer_ready_us = out->inter_frame_us;
    out->burst_wait_us = L9963E_BURST_WAIT_SLOW_US;
    if (in->iso_freq == L9963E_ISO_FAST) {
        out->burst_wait_us = L9963E_BURST_WAIT_FAST_US;
    }
    return L9963E_OK;
}
