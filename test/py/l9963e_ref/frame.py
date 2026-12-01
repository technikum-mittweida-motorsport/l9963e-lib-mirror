# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
"""Frame model of DS13636 §4.2.4 (Tables 19-30)."""
from __future__ import annotations

from dataclasses import dataclass

from .crc import crc6

FRAME_LEN = 5

# DS Table 23 / ST driver: answer frames per burst command
BURST_FRAMES = {0x78: 18, 0x7A: 13, 0x7B: 14}

# DS Table 30 (full 40-bit values incl. CRC)
SPECIAL_FRAMES = {
    "DEFAULT": 0x0000000016,
    "NOT_EXPECTED": 0xC1FCFFFC6C,
    "TIMEOUT": 0xC1FCFFFC87,
    "BUSY": 0xC1FCFFFCDE,
    "CRC_ERROR": 0xC1FCFFFD08,
}


@dataclass(frozen=True)
class Frame:
    pa: int
    rw_burst: int
    dev: int
    addr: int
    gsw: int
    data: int
    crc: int = 0


def _pack(f: Frame) -> int:
    v = ((f.pa & 1) << 39) | ((f.rw_burst & 1) << 38) | ((f.dev & 0x1F) << 33) | ((f.addr & 0x7F) << 26)
    v |= ((f.gsw & 3) << 24) | ((f.data & 0x3FFFF) << 6)
    return v


def encode(f: Frame) -> bytes:
    v = _pack(f)
    v |= crc6(v)
    return v.to_bytes(5, "big")


def decode(b: bytes) -> Frame:
    v = int.from_bytes(b, "big")
    return Frame(pa=(v >> 39) & 1, rw_burst=(v >> 38) & 1, dev=(v >> 33) & 0x1F, addr=(v >> 26) & 0x7F,
                 gsw=(v >> 24) & 3, data=(v >> 6) & 0x3FFFF, crc=v & 0x3F)


def cmd_read(dev: int, addr: int) -> bytes:
    return encode(Frame(1, 0, dev, addr, 0, 0))


def cmd_write(dev: int, addr: int, data: int) -> bytes:
    return encode(Frame(1, 1, dev, addr, 0, data))


def cmd_burst(dev: int, cmd: int) -> bytes:
    return encode(Frame(1, 0, dev, cmd, 0, 0))


def special_of(b: bytes) -> str | None:
    v = int.from_bytes(b, "big")
    for name, code in SPECIAL_FRAMES.items():
        if v == code:
            return name
    return None
