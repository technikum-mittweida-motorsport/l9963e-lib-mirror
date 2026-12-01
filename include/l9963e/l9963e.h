/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e.h
 * @brief Umbrella header of the L9963E library - include only this one.
 *
 * Start with docs/getting-started.md. Short version:
 * @code
 *   #include "l9963e/l9963e.h"
 *
 *   static l9963e_t chain;
 *   l9963e_config_t cfg;
 *   l9963e_config_default(&cfg);
 *   cfg.chain.n_devices = 2u;
 *   l9963e_init(&chain, &my_port, &cfg);
 *   l9963e_chain_start(&chain);
 *   while (l9963e_chain_poll(&chain) == L9963E_ERR_BUSY) { }   // or call from your main loop
 *   l9963e_cells_t cells;
 *   l9963e_meas_convert_and_read(&chain, 1u, &cells);
 * @endcode
 */
#ifndef L9963E_H
#define L9963E_H

#include "l9963e_types.h"
#include "l9963e_cfg.h"
#include "l9963e_regs.h"
#include "l9963e_frame.h"
#include "l9963e_timing.h"
#include "l9963e_conv.h"
#include "l9963e_port.h"
#include "l9963e_config.h"
#include "l9963e_core.h"
#include "l9963e_chain.h"
#include "l9963e_ring.h"
#include "l9963e_meas.h"
#include "l9963e_bal.h"
#include "l9963e_gpio.h"
#include "l9963e_current.h"
#include "l9963e_limits.h"
#include "l9963e_diag.h"

#endif /* L9963E_H */
