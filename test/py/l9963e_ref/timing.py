# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
"""Inter-frame delay model, DS13636 §6.11.5 equation (20) and Table (p.26) values."""
from __future__ import annotations

import math

# iso_freq_sel = 11 (fast, 2.66 Mbps) / 00 (slow, 333.3 kbps)
T_BIT_US = {"fast": 0.375, "slow": 3.0}
# T_ANSWER_DELAY_FAST / _SLOW, DS p.26
T_ANSWER_US = {"fast": 4.5, "slow": 9.0}
FRAME_BITS_IN_FORMULA = 41


def wire_delay_us(length_m: float, eps_r: float) -> float:
    return 3.335e-3 * math.sqrt(eps_r) * length_m


def inter_frame_min_us(n_devices: int, freq: str, length_m: float, eps_r: float) -> float:
    t_bit = T_BIT_US[freq]
    t_ins = t_bit / 3.0
    return 2.0 * (n_devices * (wire_delay_us(length_m, eps_r) + t_ins) + FRAME_BITS_IN_FORMULA * t_bit) \
        + T_ANSWER_US[freq]


def recommended_inter_frame_us(n_devices: int, freq: str, length_m: float, eps_r: float,
                               safety: float = 1.5) -> float:
    return inter_frame_min_us(n_devices, freq, length_m, eps_r) * safety
