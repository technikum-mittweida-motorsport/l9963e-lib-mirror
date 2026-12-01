/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Shared fixture for simulator-based tests: a library handle connected to a
 * simulated chain.
 */
#ifndef SIM_FIXTURE_H
#define SIM_FIXTURE_H

#include "unity.h"
#include "l9963e/l9963e.h"
#include "l9963e_sim.h"

static l9963e_sim_t g_sim;
static l9963e_t g_h;
static l9963e_config_t g_cfg;

/** New chain of @p n devices with the given port capabilities and default config. */
static inline void fx_setup(uint8_t n, l9963e_phy_t phy, bool txen, bool bne)
{
    l9963e_sim_init(&g_sim, n, phy, txen, bne);
    l9963e_config_default(&g_cfg);
    g_cfg.chain.n_devices = n;
}

/** Init the handle with g_cfg (call after adapting g_cfg). */
static inline void fx_init(void)
{
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_init(&g_h, l9963e_sim_port(&g_sim), &g_cfg));
}

/** Skip the start-up: chain addressed at @p f, handle READY and in sync. */
static inline void fx_addressed(l9963e_iso_freq_t f)
{
    l9963e_sim_force_addressed(&g_sim, f);
    fx_init();
    l9963e_link_set_freq(&g_h, f);
    g_h.chain_state = L9963E_CHAIN_READY;
}

#endif
