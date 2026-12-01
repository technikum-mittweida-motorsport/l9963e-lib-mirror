# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
"""Independent Python reference model of the L9963E protocol (DS13636 Rev 12).

Written directly from the datasheet, deliberately WITHOUT looking at the C
implementation's algorithms, so that both can be compared (tests/py) and a
shared misunderstanding becomes visible as a disagreement with the datasheet
examples instead of silently passing.
"""
from .crc import crc6, crc6_st_algorithm
from .frame import (FRAME_LEN, Frame, BURST_FRAMES, SPECIAL_FRAMES, encode, decode, cmd_read, cmd_write,
                    cmd_burst, special_of)
from .timing import inter_frame_min_us, recommended_inter_frame_us, T_BIT_US, T_ANSWER_US

__all__ = [
    "crc6", "crc6_st_algorithm", "FRAME_LEN", "Frame", "BURST_FRAMES", "SPECIAL_FRAMES", "encode", "decode",
    "cmd_read", "cmd_write", "cmd_burst", "special_of", "inter_frame_min_us", "recommended_inter_frame_us",
    "T_BIT_US", "T_ANSWER_US",
]
