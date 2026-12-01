/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_frame.h
 * @brief 40-bit SPI/isoSPI frame encoding, decoding, CRC and validation (DS §4.2.4).
 *
 * Pure functions without any I/O: safe to call from anywhere, fully testable.
 *
 * Frame layout, MSB first on the wire (byte 0 = bits 39..32):
 *
 * | bits   | MOSI (command)           | MISO (answer)                         |
 * |--------|--------------------------|---------------------------------------|
 * | 39     | P.A. = 1                 | P.A. = 0 (broadcast write echo: 1)    |
 * | 38     | R/W (1 = write)          | Burst flag (1 = burst frame)          |
 * | 37..33 | Dev ID (0 = broadcast)   | Dev ID feedback                       |
 * | 32..26 | Address / burst command  | Address feedback / burst frame index  |
 * | 25..24 | GSW (MOSI: 0)            | GSW: bit 25 failure, bit 24 rolling counter |
 * | 23..6  | DATA WRITE               | DATA READ                             |
 * | 5..0   | CRC6 over bits 39..6     | CRC6 over bits 39..6                  |
 *
 * CRC: x^6 + x^4 + x^3 + 1, seed 0b111000 (DS Table 32).
 */
#ifndef L9963E_FRAME_H
#define L9963E_FRAME_H

#include "l9963e_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Bytes per frame (40 bit). */
#define L9963E_FRAME_LEN (5u)

/** GSW bit 25: the device detected an internal failure (DS Table 31). */
#define L9963E_GSW_FAULT (0x2u)
/** GSW bit 24: rolling counter (DS §4.11.24). */
#define L9963E_GSW_ROLLING (0x1u)

/** Burst commands (DS Table 23). */
#define L9963E_BURST_CMD_0X78 (0x78u) /**< cells, sums, current, balancing status: 18 frames */
#define L9963E_BURST_CMD_0X7A (0x7Au) /**< fault / diagnostic registers: 13 frames */
#define L9963E_BURST_CMD_0X7B (0x7Bu) /**< coulomb counter, GPIOs, VTREF: 14 frames */

/** Decoded frame fields. */
typedef struct {
    bool pa;       /**< P.A. bit: 1 = command from master */
    bool rw_burst; /**< MOSI: 1 = write; MISO: 1 = burst frame */
    uint8_t dev;   /**< device ID (5 bit) */
    uint8_t addr;  /**< address / command / burst index field (7 bit) */
    uint8_t gsw;   /**< Global Status Word (2 bit) */
    uint32_t data; /**< payload (18 bit) */
    uint8_t crc;   /**< CRC field (6 bit) */
} l9963e_frame_fields_t;

/** Special frames issued by the master unit instead of a regular answer (DS Table 30). */
typedef enum {
    L9963E_SPECIAL_NONE = 0,     /**< regular frame */
    L9963E_SPECIAL_DEFAULT,      /**< 0x0000000016: first frame after a wake-up */
    L9963E_SPECIAL_NOT_EXPECTED, /**< 0xC1FCFFFC6C: more burst frames clocked than available */
    L9963E_SPECIAL_TIMEOUT,      /**< 0xC1FCFFFC87: no answer within TSPI_ERR */
    L9963E_SPECIAL_BUSY,         /**< 0xC1FCFFFCDE: master still transmitting / waiting */
    L9963E_SPECIAL_CRC_ERROR     /**< 0xC1FCFFFD08: corrupted command received (SPI mode) */
} l9963e_special_t;

/**
 * @brief CRC6 of a frame over bits 39..6. The CRC field (bits 5..0) is ignored.
 * @param frame 5 bytes, MSB first
 * @return 6-bit CRC
 */
uint8_t l9963e_crc6(const uint8_t frame[L9963E_FRAME_LEN]);

/** True if the CRC field of @p frame matches its content. */
bool l9963e_frame_crc_ok(const uint8_t frame[L9963E_FRAME_LEN]);

/** Encode @p f into @p out and append the CRC (f->crc is ignored). */
void l9963e_frame_encode(const l9963e_frame_fields_t *f, uint8_t out[L9963E_FRAME_LEN]);

/** Decode @p in into its fields (no validation). */
void l9963e_frame_decode(const uint8_t in[L9963E_FRAME_LEN], l9963e_frame_fields_t *f);

/** Build a single-register read command for device @p dev (1..31). */
void l9963e_frame_cmd_read(uint8_t out[L9963E_FRAME_LEN], uint8_t dev, uint8_t addr);

/** Build a write command; @p dev = 0 is a broadcast write. */
void l9963e_frame_cmd_write(uint8_t out[L9963E_FRAME_LEN], uint8_t dev, uint8_t addr, uint32_t data);

/** Build a burst command (0x78, 0x7A, 0x7B) for device @p dev. */
void l9963e_frame_cmd_burst(uint8_t out[L9963E_FRAME_LEN], uint8_t dev, uint8_t cmd);

/**
 * @brief Set the GSW field of a command frame and recompute its CRC.
 *
 * Used for the rolling counter (DS §4.11.24): the MCU toggles GSW bit 24 in
 * every command and the device mirrors it in the answer.
 */
void l9963e_frame_set_gsw(uint8_t frame[L9963E_FRAME_LEN], uint8_t gsw);

/** The all-zero dummy frame clocked while downloading a burst answer (DS §4.2.4.2). */
void l9963e_frame_dummy(uint8_t out[L9963E_FRAME_LEN]);

/** Classify a received frame as one of the special frames of DS Table 30. */
l9963e_special_t l9963e_frame_special(const uint8_t in[L9963E_FRAME_LEN]);

/** Number of answer frames of a burst command, 0 if @p cmd is not a burst command. */
uint8_t l9963e_burst_frame_count(uint8_t cmd);

/**
 * @brief Validate the answer to a single read or write.
 *
 * Checks, in this order: special frame, CRC, P.A. = 0 and burst flag = 0,
 * device-ID feedback, address feedback, GSW failure bit.
 *
 * @param in        received frame
 * @param dev       device the command was sent to (1..31)
 * @param addr      register the command addressed
 * @param[out] data payload (may be NULL); written even if only the GSW check fails
 * @param[out] gsw  GSW bits (may be NULL)
 * @retval L9963E_OK, L9963E_ERR_SPECIAL, L9963E_ERR_CRC, L9963E_ERR_ECHO, L9963E_ERR_GSW
 */
l9963e_status_t l9963e_frame_check_answer(const uint8_t in[L9963E_FRAME_LEN], uint8_t dev, uint8_t addr,
                                          uint32_t *data, uint8_t *gsw);

/**
 * @brief Validate the echo of a broadcast write (DS Table 27).
 * @param in     received frame
 * @param addr   register written
 * @param data   value written (the echo must contain it)
 */
l9963e_status_t l9963e_frame_check_broadcast_echo(const uint8_t in[L9963E_FRAME_LEN], uint8_t addr,
                                                  uint32_t data);

/**
 * @brief Validate frame @p index (0-based) of a burst answer (DS Table 21).
 *
 * Frame 0 carries the command feedback, frame k >= 1 carries "11" + frame
 * number k + 1 in the address field.
 */
l9963e_status_t l9963e_frame_check_burst(const uint8_t in[L9963E_FRAME_LEN], uint8_t dev, uint8_t cmd,
                                         uint8_t index, uint32_t *data, uint8_t *gsw);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_FRAME_H */
