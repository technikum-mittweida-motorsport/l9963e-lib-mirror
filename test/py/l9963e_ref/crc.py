# SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport)
# SPDX-License-Identifier: GPL-3.0-or-later
"""CRC6 of DS13636 Table 32: polynomial x^6 + x^4 + x^3 + 1, seed 0b111000, over frame bits 39..6."""

POLY = 0b1011001  # x^6 + x^4 + x^3 + 1 (7 bit incl. x^6)
SEED = 0b111000
MSG_BITS = 34      # frame bits 39..6


def crc6(frame40: int) -> int:
    """Textbook polynomial long division (augmented message, seed XORed into the top bits)."""
    msg = (frame40 >> 6) & ((1 << MSG_BITS) - 1)
    msg ^= SEED << (MSG_BITS - 6)                 # seed preloaded into the first 6 message bits
    dividend = msg << 6                           # append 6 zero bits
    for bit in range(MSG_BITS + 6 - 1, 5, -1):    # from MSB down to x^6
        if dividend & (1 << bit):
            dividend ^= POLY << (bit - 6)
    return dividend & 0x3F


def crc6_st_algorithm(frame: bytes) -> int:
    """Port of the CRC loop used by ST's AutoDevKit driver (SetUpSPIData), as a third opinion."""
    seed_byte = frame[0] ^ (0x70 << 1) & 0xFF
    word = ((seed_byte << 24) | (frame[1] << 16) | (frame[2] << 8) | frame[3]) & 0xFFFFFFFF
    gen, mask_all, length = 0x2C, 0xFF, 6
    for i in range(31, 23, -1):
        if word & (1 << i):
            poly = (((gen << 1) | 1) << (i - length)) & 0xFFFFFFFF
            mask = (mask_all << (i - length)) & 0xFFFFFFFF
            word = (word & ~mask) | ((word & mask) ^ poly)
    word = ((word << 8) | (frame[4] & 0xC0)) & 0xFFFFFFFF
    for i in range(31, length - 1, -1):
        if word & (1 << i):
            poly = (((gen << 1) | 1) << (i - length)) & 0xFFFFFFFF
            mask = (mask_all << (i - length)) & 0xFFFFFFFF
            word = (word & ~mask) | ((word & mask) ^ poly)
    return word & 0x3F
