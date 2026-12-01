/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_common.c
 * @brief Status strings and register metadata lookup.
 */
#include "l9963e/l9963e_types.h"
#include "l9963e/l9963e_regs_meta.h"

const char *l9963e_status_str(l9963e_status_t st)
{
    static const char *const names[L9963E_STATUS_COUNT] = {
        "OK",           "ERR_PARAM",   "ERR_STATE",     "ERR_PORT",   "ERR_TIMEOUT",     "ERR_CRC",
        "ERR_ECHO",     "ERR_GSW",     "ERR_READBACK",  "ERR_BURST",  "ERR_SPECIAL",     "ERR_BUSY",
        "ERR_NOT_READY", "ERR_CONFIG", "ERR_UNSUPPORTED", "ERR_ACCESS",
    };
    return ((unsigned)st < (unsigned)L9963E_STATUS_COUNT) ? names[st] : "ERR_UNKNOWN";
}

#if L9963E_ENABLE_REG_META
const l9963e_reg_meta_t *l9963e_reg_meta_find(uint8_t addr)
{
    /* table is ordered by address and gap-free from 0x01 (checked by test_regs) */
    if ((addr == 0u) || (addr > L9963E_REG_ADDR_MAX)) {
        return NULL;
    }
    return &l9963e_reg_meta[addr - 1u];
}
#endif
