/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_timing.h
 * @brief Timing model of the vertical (isoSPI) interface, derived from the datasheet.
 *
 * Instead of magic delays, all waiting times are computed from the chain
 * geometry with DS13636 §6.11.5, equation (20):
 *
 * @verbatim
 *   T_INTER_FRAME_min = 2 * [ N * (T_wire + T_insertion) + 41 * T_bit ] + T_answer
 *   T_wire       = 3.335 ns/m * sqrt(eps_r) * L        (per segment between two nodes)
 *   T_insertion  = T_bit / 3
 *   T_bit        = 375 ns (iso_freq_sel = 11, 2.66 Mbps) | 3 us (iso_freq_sel = 00, 333.3 kbps)
 *   T_answer     = 4.5 us (fast) | 9 us (slow)          (DS p.26)
 * @endverbatim
 *
 * ST recommends at least 1.5 x the minimum (safety_permille = 1500).
 * Everything is integer arithmetic (picoseconds), no floating point.
 */
#ifndef L9963E_TIMING_H
#define L9963E_TIMING_H

#include "l9963e_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** isoSPI carrier frequency, value of DEV_GEN_CFG.iso_freq_sel (DS Table 18). */
typedef enum {
    L9963E_ISO_SLOW = 0u, /**< 333.3 kbps */
    L9963E_ISO_FAST = 3u  /**< 2.66 Mbps */
} l9963e_iso_freq_t;

/** Burst answer wait after the burst command, DS §4.2.4.2. */
#define L9963E_BURST_WAIT_FAST_US (400u)
#define L9963E_BURST_WAIT_SLOW_US (3000u)

/** Default safety factor recommended by ST (x1.5). */
#define L9963E_TIMING_SAFETY_DEFAULT (1500u)

/** Chain geometry used by the timing model. */
typedef struct {
    uint8_t n_devices;          /**< devices in the chain (1..31) */
    l9963e_iso_freq_t iso_freq; /**< carrier frequency */
    uint16_t wire_length_cm;    /**< longest twisted-pair segment between two neighbouring nodes [cm] */
    uint16_t eps_r_x100;        /**< relative permittivity of the insulation x100 (PE 225, PVC 400) */
    uint16_t safety_permille;   /**< safety factor x1000 (>= 1000), 0 = default 1500 */
} l9963e_timing_input_t;

/** Derived timing. */
typedef struct {
    uint32_t inter_frame_min_ns; /**< equation (20), without safety factor */
    uint32_t inter_frame_us;     /**< recommended minimum gap between two frames (with safety factor) */
    uint32_t answer_ready_us;    /**< time after a command until its answer is buffered in the master */
    uint32_t burst_wait_us;      /**< wait between burst command and first answer frame (DS §4.2.4.2) */
} l9963e_timing_t;

/**
 * @brief Minimum inter-frame delay of equation (20) in nanoseconds (rounded up).
 */
uint32_t l9963e_timing_inter_frame_min_ns(uint8_t n_devices, l9963e_iso_freq_t iso_freq, uint16_t wire_length_cm,
                                          uint16_t eps_r_x100);

/**
 * @brief Compute all timing values for a chain.
 * @retval L9963E_ERR_PARAM n_devices out of 1..31, eps_r < 1, safety < 1.0 or invalid frequency
 */
l9963e_status_t l9963e_timing_compute(const l9963e_timing_input_t *in, l9963e_timing_t *out);

/** Integer square root (floor). Exposed for testing. */
uint64_t l9963e_isqrt64(uint64_t x);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_TIMING_H */
