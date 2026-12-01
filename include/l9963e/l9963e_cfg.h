/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_cfg.h
 * @brief Compile-time options of the L9963E library.
 *
 * All options have safe defaults. To change them, create your own header
 * (copy l9963e_user_cfg.h.template) and pass its name to the compiler:
 *
 * @code
 *   -DL9963E_USER_CFG_FILE=\"my_l9963e_cfg.h\"
 * @endcode
 *
 * Runtime behaviour (chain size, thresholds, timing ...) is NOT configured
 * here but through ::l9963e_config_t (see l9963e_config.h).
 */
#ifndef L9963E_CFG_H
#define L9963E_CFG_H

#if defined(L9963E_USER_CFG_FILE)
#include L9963E_USER_CFG_FILE
#endif

/** Maximum number of L9963E devices in one chain (1..31). Sizes the handle. */
#ifndef L9963E_MAX_DEVICES
#define L9963E_MAX_DEVICES (31u)
#endif

/** Maximum number of commands in one transaction (l9963e_txn_t). */
#ifndef L9963E_TXN_MAX_OPS
#define L9963E_TXN_MAX_OPS (32u)
#endif

/** 1 = keep register/field names and masks in flash (dumps, RO-write protection). */
#ifndef L9963E_ENABLE_REG_META
#define L9963E_ENABLE_REG_META (1)
#endif

/** 1 = allow NVM erase/program (DANGEROUS: changes trimming data). Off by default. */
#ifndef L9963E_ENABLE_NVM_WRITE
#define L9963E_ENABLE_NVM_WRITE (0)
#endif

/** Assertion hook for programming errors (NULL pointers, out-of-range indices). */
#ifndef L9963E_ASSERT
#define L9963E_ASSERT(cond) ((void)0)
#endif

#if (L9963E_MAX_DEVICES < 1u) || (L9963E_MAX_DEVICES > 31u)
#error "L9963E_MAX_DEVICES must be within 1..31"
#endif

#endif /* L9963E_CFG_H */
