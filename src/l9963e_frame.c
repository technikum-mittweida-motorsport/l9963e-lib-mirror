/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_frame.c
 * @brief Frame encoding/decoding, CRC6 and answer validation (DS §4.2.4).
 */
#include "l9963e/l9963e_frame.h"

/* ---- CRC6 ---------------------------------------------------------------
 * x^6 + x^4 + x^3 + 1, seed 0b111000, over frame bits 39..6 (34 bits).
 * The 6-bit CRC register is kept left-aligned in a byte, so a standard
 * byte-wise table can process frame bytes 0..3; the last two message bits
 * (frame[4] bits 7..6) are processed bitwise.
 * Table: poly8 = 0x19 << 2 = 0x64. Verified against the textbook division in
 * test/py (l9963e_ref.crc6) and the five special frames of DS Table 30.
 */
#define CRC_POLY8 (0x64u)
#define CRC_SEED8 (0xE0u) /* 0b111000 << 2 */

uint8_t l9963e_crc6(const uint8_t frame[L9963E_FRAME_LEN])
{
    static const uint8_t s_crc_table[256] = {
        0x00u, 0x64u, 0xC8u, 0xACu, 0xF4u, 0x90u, 0x3Cu, 0x58u, 0x8Cu, 0xE8u, 0x44u, 0x20u, 0x78u, 0x1Cu, 0xB0u, 0xD4u,
        0x7Cu, 0x18u, 0xB4u, 0xD0u, 0x88u, 0xECu, 0x40u, 0x24u, 0xF0u, 0x94u, 0x38u, 0x5Cu, 0x04u, 0x60u, 0xCCu, 0xA8u,
        0xF8u, 0x9Cu, 0x30u, 0x54u, 0x0Cu, 0x68u, 0xC4u, 0xA0u, 0x74u, 0x10u, 0xBCu, 0xD8u, 0x80u, 0xE4u, 0x48u, 0x2Cu,
        0x84u, 0xE0u, 0x4Cu, 0x28u, 0x70u, 0x14u, 0xB8u, 0xDCu, 0x08u, 0x6Cu, 0xC0u, 0xA4u, 0xFCu, 0x98u, 0x34u, 0x50u,
        0x94u, 0xF0u, 0x5Cu, 0x38u, 0x60u, 0x04u, 0xA8u, 0xCCu, 0x18u, 0x7Cu, 0xD0u, 0xB4u, 0xECu, 0x88u, 0x24u, 0x40u,
        0xE8u, 0x8Cu, 0x20u, 0x44u, 0x1Cu, 0x78u, 0xD4u, 0xB0u, 0x64u, 0x00u, 0xACu, 0xC8u, 0x90u, 0xF4u, 0x58u, 0x3Cu,
        0x6Cu, 0x08u, 0xA4u, 0xC0u, 0x98u, 0xFCu, 0x50u, 0x34u, 0xE0u, 0x84u, 0x28u, 0x4Cu, 0x14u, 0x70u, 0xDCu, 0xB8u,
        0x10u, 0x74u, 0xD8u, 0xBCu, 0xE4u, 0x80u, 0x2Cu, 0x48u, 0x9Cu, 0xF8u, 0x54u, 0x30u, 0x68u, 0x0Cu, 0xA0u, 0xC4u,
        0x4Cu, 0x28u, 0x84u, 0xE0u, 0xB8u, 0xDCu, 0x70u, 0x14u, 0xC0u, 0xA4u, 0x08u, 0x6Cu, 0x34u, 0x50u, 0xFCu, 0x98u,
        0x30u, 0x54u, 0xF8u, 0x9Cu, 0xC4u, 0xA0u, 0x0Cu, 0x68u, 0xBCu, 0xD8u, 0x74u, 0x10u, 0x48u, 0x2Cu, 0x80u, 0xE4u,
        0xB4u, 0xD0u, 0x7Cu, 0x18u, 0x40u, 0x24u, 0x88u, 0xECu, 0x38u, 0x5Cu, 0xF0u, 0x94u, 0xCCu, 0xA8u, 0x04u, 0x60u,
        0xC8u, 0xACu, 0x00u, 0x64u, 0x3Cu, 0x58u, 0xF4u, 0x90u, 0x44u, 0x20u, 0x8Cu, 0xE8u, 0xB0u, 0xD4u, 0x78u, 0x1Cu,
        0xD8u, 0xBCu, 0x10u, 0x74u, 0x2Cu, 0x48u, 0xE4u, 0x80u, 0x54u, 0x30u, 0x9Cu, 0xF8u, 0xA0u, 0xC4u, 0x68u, 0x0Cu,
        0xA4u, 0xC0u, 0x6Cu, 0x08u, 0x50u, 0x34u, 0x98u, 0xFCu, 0x28u, 0x4Cu, 0xE0u, 0x84u, 0xDCu, 0xB8u, 0x14u, 0x70u,
        0x20u, 0x44u, 0xE8u, 0x8Cu, 0xD4u, 0xB0u, 0x1Cu, 0x78u, 0xACu, 0xC8u, 0x64u, 0x00u, 0x58u, 0x3Cu, 0x90u, 0xF4u,
        0x5Cu, 0x38u, 0x94u, 0xF0u, 0xA8u, 0xCCu, 0x60u, 0x04u, 0xD0u, 0xB4u, 0x18u, 0x7Cu, 0x24u, 0x40u, 0xECu, 0x88u,
    };
    uint8_t c = CRC_SEED8;
    uint8_t i;

    L9963E_ASSERT(frame != NULL);
    for (i = 0u; i < 4u; i++) {
        c = s_crc_table[(uint8_t)(c ^ frame[i])];
    }
    /* message bits 7 and 6 of the last byte */
    for (i = 0u; i < 2u; i++) {
        const uint32_t bit = ((uint32_t)frame[4] >> (7u - (uint32_t)i)) & 1u;
        const uint32_t fb = (((uint32_t)c >> 7) ^ bit) & 1u;
        c = (uint8_t)(c << 1);
        if (fb != 0u) {
            c ^= CRC_POLY8;
        }
    }
    return (uint8_t)((c >> 2) & 0x3Fu);
}

bool l9963e_frame_crc_ok(const uint8_t frame[L9963E_FRAME_LEN])
{
    return l9963e_crc6(frame) == (uint8_t)(frame[4] & 0x3Fu);
}

/* ---- encode / decode ---------------------------------------------------- */

void l9963e_frame_encode(const l9963e_frame_fields_t *f, uint8_t out[L9963E_FRAME_LEN])
{
    const uint32_t data = f->data & L9963E_DATA_MSK;

    L9963E_ASSERT((f != NULL) && (out != NULL));
    out[0] = (uint8_t)(((f->pa ? 1u : 0u) << 7) | ((f->rw_burst ? 1u : 0u) << 6) | ((uint32_t)(f->dev & 0x1Fu) << 1) |
                       ((uint32_t)(f->addr >> 6) & 1u));
    out[1] = (uint8_t)(((uint32_t)(f->addr & 0x3Fu) << 2) | (uint32_t)(f->gsw & 0x3u));
    out[2] = (uint8_t)(data >> 10);
    out[3] = (uint8_t)(data >> 2);
    out[4] = (uint8_t)((data & 0x3u) << 6);
    out[4] = (uint8_t)(out[4] | l9963e_crc6(out));
}

void l9963e_frame_decode(const uint8_t in[L9963E_FRAME_LEN], l9963e_frame_fields_t *f)
{
    L9963E_ASSERT((in != NULL) && (f != NULL));
    f->pa = ((in[0] & 0x80u) != 0u);
    f->rw_burst = ((in[0] & 0x40u) != 0u);
    f->dev = (uint8_t)((in[0] >> 1) & 0x1Fu);
    f->addr = (uint8_t)(((uint32_t)(in[0] & 1u) << 6) | ((uint32_t)in[1] >> 2));
    f->gsw = (uint8_t)(in[1] & 0x3u);
    f->data = ((uint32_t)in[2] << 10) | ((uint32_t)in[3] << 2) | ((uint32_t)in[4] >> 6);
    f->crc = (uint8_t)(in[4] & 0x3Fu);
}

static void encode_cmd(uint8_t out[L9963E_FRAME_LEN], bool write, uint8_t dev, uint8_t addr, uint32_t data)
{
    l9963e_frame_fields_t f;
    f.pa = true;
    f.rw_burst = write;
    f.dev = dev;
    f.addr = addr;
    f.gsw = 0u;
    f.data = data;
    f.crc = 0u;
    l9963e_frame_encode(&f, out);
}

void l9963e_frame_cmd_read(uint8_t out[L9963E_FRAME_LEN], uint8_t dev, uint8_t addr)
{
    encode_cmd(out, false, dev, addr, 0u);
}

void l9963e_frame_cmd_write(uint8_t out[L9963E_FRAME_LEN], uint8_t dev, uint8_t addr, uint32_t data)
{
    encode_cmd(out, true, dev, addr, data);
}

void l9963e_frame_cmd_burst(uint8_t out[L9963E_FRAME_LEN], uint8_t dev, uint8_t cmd)
{
    encode_cmd(out, false, dev, cmd, 0u);
}

void l9963e_frame_set_gsw(uint8_t frame[L9963E_FRAME_LEN], uint8_t gsw)
{
    frame[1] = (uint8_t)((frame[1] & 0xFCu) | (gsw & 0x3u));
    frame[4] = (uint8_t)((frame[4] & 0xC0u) | l9963e_crc6(frame));
}

void l9963e_frame_dummy(uint8_t out[L9963E_FRAME_LEN])
{
    uint8_t i;
    for (i = 0u; i < L9963E_FRAME_LEN; i++) {
        out[i] = 0u;
    }
}

/* ---- special frames (DS Table 30) --------------------------------------- */

typedef struct {
    uint8_t bytes[L9963E_FRAME_LEN];
    l9963e_special_t kind;
} special_def_t;

l9963e_special_t l9963e_frame_special(const uint8_t in[L9963E_FRAME_LEN])
{
    static const special_def_t s_special[] = {
        { { 0x00u, 0x00u, 0x00u, 0x00u, 0x16u }, L9963E_SPECIAL_DEFAULT },
        { { 0xC1u, 0xFCu, 0xFFu, 0xFCu, 0x6Cu }, L9963E_SPECIAL_NOT_EXPECTED },
        { { 0xC1u, 0xFCu, 0xFFu, 0xFCu, 0x87u }, L9963E_SPECIAL_TIMEOUT },
        { { 0xC1u, 0xFCu, 0xFFu, 0xFCu, 0xDEu }, L9963E_SPECIAL_BUSY },
        { { 0xC1u, 0xFCu, 0xFFu, 0xFDu, 0x08u }, L9963E_SPECIAL_CRC_ERROR },
    };
    size_t k;
    uint8_t i;
    for (k = 0u; k < (sizeof(s_special) / sizeof(s_special[0])); k++) {
        bool eq = true;
        for (i = 0u; i < L9963E_FRAME_LEN; i++) {
            if (in[i] != s_special[k].bytes[i]) {
                eq = false;
            }
        }
        if (eq) {
            return s_special[k].kind;
        }
    }
    return L9963E_SPECIAL_NONE;
}

uint8_t l9963e_burst_frame_count(uint8_t cmd)
{
    uint8_t n;
    switch (cmd) {
    case L9963E_BURST_CMD_0X78:
        n = 18u;
        break;
    case L9963E_BURST_CMD_0X7A:
        n = 13u;
        break;
    case L9963E_BURST_CMD_0X7B:
        n = 14u;
        break;
    default:
        n = 0u;
        break;
    }
    return n;
}

/* ---- validation ---------------------------------------------------------- */

static l9963e_status_t check_common(const uint8_t in[L9963E_FRAME_LEN], l9963e_frame_fields_t *f)
{
    if (l9963e_frame_special(in) != L9963E_SPECIAL_NONE) {
        return L9963E_ERR_SPECIAL;
    }
    if (!l9963e_frame_crc_ok(in)) {
        return L9963E_ERR_CRC;
    }
    l9963e_frame_decode(in, f);
    return L9963E_OK;
}

static l9963e_status_t finish(const l9963e_frame_fields_t *f, uint32_t *data, uint8_t *gsw)
{
    if (data != NULL) {
        *data = f->data;
    }
    if (gsw != NULL) {
        *gsw = f->gsw;
    }
    return ((f->gsw & L9963E_GSW_FAULT) != 0u) ? L9963E_ERR_GSW : L9963E_OK;
}

l9963e_status_t l9963e_frame_check_answer(const uint8_t in[L9963E_FRAME_LEN], uint8_t dev, uint8_t addr,
                                          uint32_t *data, uint8_t *gsw)
{
    l9963e_frame_fields_t f;
    l9963e_status_t st;

    if (in == NULL) {
        return L9963E_ERR_PARAM;
    }
    st = check_common(in, &f);
    if (st != L9963E_OK) {
        return st;
    }
    if (f.pa || f.rw_burst || (f.dev != dev) || (f.addr != addr)) {
        return L9963E_ERR_ECHO;
    }
    return finish(&f, data, gsw);
}

l9963e_status_t l9963e_frame_check_broadcast_echo(const uint8_t in[L9963E_FRAME_LEN], uint8_t addr, uint32_t data)
{
    l9963e_frame_fields_t f;
    l9963e_status_t st;

    if (in == NULL) {
        return L9963E_ERR_PARAM;
    }
    st = check_common(in, &f);
    if (st != L9963E_OK) {
        return st;
    }
    /* DS Table 27: P.A. = 1, bit 38 = 1, special answer 0, address echo, data echo */
    if (!f.pa || !f.rw_burst || (f.dev != 0u) || (f.addr != addr)) {
        return L9963E_ERR_ECHO;
    }
    if (f.data != (data & L9963E_DATA_MSK)) {
        return L9963E_ERR_READBACK;
    }
    return L9963E_OK;
}

l9963e_status_t l9963e_frame_check_burst(const uint8_t in[L9963E_FRAME_LEN], uint8_t dev, uint8_t cmd,
                                         uint8_t index, uint32_t *data, uint8_t *gsw)
{
    l9963e_frame_fields_t f;
    l9963e_status_t st;
    uint8_t expect_addr;

    if (in == NULL) {
        return L9963E_ERR_PARAM;
    }
    if (index >= l9963e_burst_frame_count(cmd)) {
        return L9963E_ERR_PARAM;
    }
    st = check_common(in, &f);
    if (st != L9963E_OK) {
        return st;
    }
    /* frame 0: command feedback; frame k: "11" + frame number k+1 (DS Table 21/22) */
    expect_addr = (index == 0u) ? cmd : (uint8_t)(0x60u | ((uint32_t)index + 1u));
    if (f.pa || !f.rw_burst || (f.dev != dev)) {
        return L9963E_ERR_ECHO;
    }
    if (f.addr != expect_addr) {
        return L9963E_ERR_BURST;
    }
    return finish(&f, data, gsw);
}
