/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file hil.h
 * @brief Interface between the hardware-in-the-loop tests and the target.
 *
 * The HIL tests (test_hil.c) are ordinary Unity tests that talk to a real chain. To run
 * them on a new target, implement these functions (see README.md) and build
 * test_hil.c + unity.c + the library for the target. On the host, hil_sim.c implements
 * them with the simulator, so the tests themselves are checked on every push.
 */
#ifndef L9963E_HIL_H
#define L9963E_HIL_H

#include "l9963e/l9963e.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Chain under test: -D... on the command line, or -DHIL_EXTERN_CONFIG=1 and define the
 *  two constants below in the target code (e.g. from the application's own configuration). */
#if defined(HIL_EXTERN_CONFIG) && HIL_EXTERN_CONFIG
extern const uint8_t hil_n_devices;
extern const uint16_t hil_cell_mask;
#define HIL_N_DEVICES (hil_n_devices)
#define HIL_CELL_MASK (hil_cell_mask)
#endif
#ifndef HIL_N_DEVICES
#define HIL_N_DEVICES (2u)
#endif
#ifndef HIL_CELL_MASK
#define HIL_CELL_MASK (0x3FFFu) /* bit n = cell n+1 connected */
#endif
#ifndef HIL_CELL_MIN_MV
#define HIL_CELL_MIN_MV (2000u) /* plausible cell voltage range of the test setup */
#endif
#ifndef HIL_CELL_MAX_MV
#define HIL_CELL_MAX_MV (4500u)
#endif

/**
 * Optional, with -DHIL_APP_CONFIG=1: fill @p cfg with the configuration the product really
 * uses (e.g. the application's central configuration). The tests then check exactly that
 * configuration instead of the library defaults; its chain.n_devices and cells.enable_mask
 * must match HIL_N_DEVICES and HIL_CELL_MASK. Without it the tests use l9963e_config_default().
 */
#if defined(HIL_APP_CONFIG) && HIL_APP_CONFIG
void hil_app_config(l9963e_config_t *cfg);
#endif

/** Port of the real hardware (prepared: SPI started, static pins set). */
const l9963e_port_t *hil_port(void);

/** Called before every test: e.g. power-cycle the stack if the setup allows it. Optional work. */
void hil_prepare(void);

/** Character output for the test protocol (UART). */
void hil_putc(int c);

/** Blocking character input for interactive steps ('y' / 'n'). */
int hil_getc(void);

/** Print a line (helper on top of hil_putc). */
void hil_print(const char *s);

/**
 * @brief Optical/manual check: print @p action and @p expected, wait for y/n.
 * @return true if the operator confirmed the expected observation
 */
bool hil_confirm(const char *action, const char *expected);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_HIL_H */
