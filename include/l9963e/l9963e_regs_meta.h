/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_regs_meta.h
 * @brief Register metadata table (names, access rights, reset values).
 *
 * Generated data lives in src/l9963e_regs_meta.c. Used for register dumps,
 * write protection of read-only bits and by the simulator. Can be compiled out
 * with L9963E_ENABLE_REG_META = 0 to save flash.
 */
#ifndef L9963E_REGS_META_H
#define L9963E_REGS_META_H

#include "l9963e_types.h"
#include "l9963e_regs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Access type of a field as given in DS Table 71. */
typedef enum {
    L9963E_ACCESS_RO = 0, /**< read only */
    L9963E_ACCESS_RW,     /**< read / write */
    L9963E_ACCESS_WO,     /**< write only (reads back 0) */
    L9963E_ACCESS_RLR     /**< latched, cleared on read */
} l9963e_access_t;

/** One bit field of a register. */
typedef struct {
    const char *name;       /**< datasheet field name */
    uint8_t pos;            /**< LSB position */
    uint8_t width;          /**< number of bits */
    l9963e_access_t access; /**< access type */
} l9963e_field_meta_t;

/** One register. */
typedef struct {
    const char *name;                  /**< datasheet register name */
    uint8_t addr;                      /**< 7-bit address */
    uint32_t reset;                    /**< reset value */
    uint32_t writable_msk;             /**< bits with access RW or WO */
    uint32_t rlr_msk;                  /**< latched bits cleared on read */
    uint32_t undefined_msk;            /**< bits with undefined reset value */
    uint32_t main_por_msk;             /**< bits reset by POR main (reset source B, e.g. on wake-up) */
    const l9963e_field_meta_t *fields; /**< field list, MSB first */
    uint8_t n_fields;                  /**< number of entries in @ref fields */
    uint8_t ds_page;                   /**< page in DS13636 Rev 12 */
} l9963e_reg_meta_t;

/** Access masks of one register (always available, independent of L9963E_ENABLE_REG_META). */
typedef struct {
    uint32_t rw_msk;  /**< read/write bits (persistent configuration) */
    uint32_t wo_msk;  /**< write-only bits (commands such as SOC, SW_RST) */
    uint32_t rlr_msk; /**< latched bits cleared on read */
} l9963e_reg_access_t;

/** Access masks indexed by register address (index 0 is unused). */
extern const l9963e_reg_access_t l9963e_reg_access[L9963E_REG_ADDR_MAX + 1u];

#if L9963E_ENABLE_REG_META
/** Metadata of all registers, ordered by address. */
extern const l9963e_reg_meta_t l9963e_reg_meta[L9963E_REG_COUNT];

/** Metadata of register @p addr, or NULL if the address does not exist. */
const l9963e_reg_meta_t *l9963e_reg_meta_find(uint8_t addr);
#endif

#ifdef __cplusplus
}
#endif

#endif /* L9963E_REGS_META_H */
