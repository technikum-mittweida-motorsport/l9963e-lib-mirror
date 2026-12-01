# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
"""Property-based comparison of the C timing model with equation (20) evaluated in floating point."""
from __future__ import annotations

import math

from hypothesis import given, settings
from hypothesis import strategies as st

import l9963e_ref as ref


@settings(max_examples=3000)
@given(st.integers(1, 31), st.sampled_from(["fast", "slow"]), st.integers(0, 10000), st.integers(100, 2000))
def test_inter_frame_min_matches_equation_20(clib, n, freq, len_cm, eps_x100):
    expected_ns = ref.inter_frame_min_us(n, freq, len_cm / 100, eps_x100 / 100) * 1000
    got = clib.l9963e_timing_inter_frame_min_ns(n, 3 if freq == "fast" else 0, len_cm, eps_x100)
    # C: ceil to ns, sqrt truncated at 1e-5 -> never more than 1 ns below the exact value
    assert math.ceil(expected_ns) - 1 <= got <= math.ceil(expected_ns) + 1


@given(st.integers(0, (1 << 64) - 1))
def test_isqrt64(clib, x):
    r = clib.l9963e_isqrt64(x)
    assert r == math.isqrt(x)


def test_datasheet_example_values():
    # DS §6.11.5: 14 devices, 2 m, eps 2.25 -> DS states 38.25 / 282 us; eq. (20) gives 39.03 / 283.28 us
    fast = ref.inter_frame_min_us(14, "fast", 2.0, 2.25)
    slow = ref.inter_frame_min_us(14, "slow", 2.0, 2.25)
    assert abs(fast - 38.25) / 38.25 < 0.03
    assert abs(slow - 282.0) / 282.0 < 0.01
    assert math.ceil(ref.recommended_inter_frame_us(14, "slow", 2.0, 2.25)) == 425
