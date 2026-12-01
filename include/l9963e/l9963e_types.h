/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_types.h
 * @brief Basic types, status codes and bit-field helpers shared by all modules.
 */
#ifndef L9963E_TYPES_H
#define L9963E_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <limits.h>

#include "l9963e_cfg.h"

/* The library uses unsigned int constants for 18-bit register values and shifts up to
 * bit 17 (e.g. 1u << 17). That needs an int of at least 32 bits (true for ARM, PowerPC,
 * RISC-V, x86/x64); 16-bit targets (MSP430, AVR) are not supported. */
#if UINT_MAX < 0xFFFFFFFFu
#error "l9963e: unsigned int must have at least 32 bits (see docs/porting.md)"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** Library version (SemVer). */
#define L9963E_VERSION_MAJOR (0u)
#define L9963E_VERSION_MINOR (1u)
#define L9963E_VERSION_PATCH (0u)

/** Mask of the 18 data bits every register carries. */
#define L9963E_DATA_MSK (0x3FFFFu)

/** Device ID used for broadcast writes (DS §4.2.4.3). */
#define L9963E_DEV_BROADCAST (0u)

/** Highest valid device ID in a chain (DS Table 20). */
#define L9963E_DEV_ID_MAX (31u)

/**
 * @brief Result of every library call. Never ignored silently.
 *
 * Communication errors carry details (device, register) in the handle's last
 * error record; see l9963e_last_error().
 */
typedef enum {
    L9963E_OK = 0,          /**< success */
    L9963E_ERR_PARAM,       /**< invalid argument (NULL, out of range) */
    L9963E_ERR_STATE,       /**< call not allowed in the current driver/chain state */
    L9963E_ERR_PORT,        /**< the platform port reported a transfer error */
    L9963E_ERR_TIMEOUT,     /**< no answer within the expected time (BNE / burst / wakeup) */
    L9963E_ERR_CRC,         /**< received frame has a wrong CRC */
    L9963E_ERR_ECHO,        /**< device-ID or address feedback does not match the command */
    L9963E_ERR_GSW,         /**< Global Status Word reports an internal device failure */
    L9963E_ERR_READBACK,    /**< written value differs from the echo / read back value */
    L9963E_ERR_BURST,       /**< burst answer frame missing or out of sequence */
    L9963E_ERR_SPECIAL,     /**< device answered with a special frame (busy, timeout, CRC error...) */
    L9963E_ERR_BUSY,        /**< operation still running (conversion, NVM, balancing) */
    L9963E_ERR_NOT_READY,   /**< data-ready flag not set: value is stale */
    L9963E_ERR_CONFIG,      /**< configuration rejected by l9963e_config_validate() */
    L9963E_ERR_UNSUPPORTED, /**< feature not available with this port / configuration */
    L9963E_ERR_ACCESS,      /**< write to a read-only register or field */
    L9963E_STATUS_COUNT
} l9963e_status_t;

/** Human readable name of a status code (never NULL). */
const char *l9963e_status_str(l9963e_status_t st);

/** Extract a field: value of FIELD in register value @p v (e.g. L9963E_FIELD_GET(v, L9963E_BAL_1_BAL_START)). */
#define L9963E_FIELD_GET(v, F) ((uint32_t)(((uint32_t)(v) & F##_MSK) >> F##_POS))

/** Return @p v with FIELD replaced by @p x (x is truncated to the field width). */
#define L9963E_FIELD_SET(v, F, x) \
    ((uint32_t)(((uint32_t)(v) & ~F##_MSK) | (((uint32_t)(x) << F##_POS) & F##_MSK)))

/** Value @p x placed into FIELD (all other bits 0). */
#define L9963E_FIELD_VAL(F, x) ((uint32_t)(((uint32_t)(x) << F##_POS) & F##_MSK))

#ifdef __cplusplus
}
#endif

#endif /* L9963E_TYPES_H */
