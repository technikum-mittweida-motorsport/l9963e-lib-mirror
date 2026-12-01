/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Simulator tests: dual access ring (second L9963T at the top of the chain, l9963e_ring.h).
 */
#include "sim_fixture.h"

void setUp(void) {}
void tearDown(void) {}

#define N_DEV (4u)
#define ALL_DEV (0xFu)

/* port variants of BOTH transceivers: 0 none, 1 TXEN, 2 TXEN + BNE */
static void ring_setup(uint8_t n, uint8_t variant)
{
    fx_setup(n, L9963E_PHY_L9963T, variant >= 1u, variant == 2u);
    l9963e_sim_ring_init(&g_sim, variant >= 1u, variant == 2u);
    g_cfg.chain.dual_ring = true;
}

static void ring_attach(void)
{
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_ring_attach(&g_h, l9963e_sim_port_top(&g_sim)));
}

static void ring_start(uint8_t n, uint8_t variant)
{
    ring_setup(n, variant);
    ring_attach();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    TEST_ASSERT_EQUAL(L9963E_CHAIN_READY, l9963e_chain_state(&g_h));
}

/* cable between device k and k+1 (0 = bottom transceiver, n = top transceiver) */
static void open_cable(uint8_t k)
{
    g_sim.link_open |= 1u << k;
}

/* one conversion of all devices; returns the devices whose data is NOT fresh */
static uint32_t convert_and_read(void)
{
    uint8_t d;
    uint32_t stale = 0u;
    l9963e_cells_t c;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_start(&g_h, 0u, NULL));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_wait(&g_h, 0u));
    for (d = 1u; d <= g_cfg.chain.n_devices; d++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_cells(&g_h, d, &c));
        if (c.ready == 0u) {
            stale |= 1u << (d - 1u);
        }
    }
    return stale;
}

static void read_all_cells(void)
{
    TEST_ASSERT_EQUAL_HEX32(0u, convert_and_read()); /* fresh data of every device */
}

/* first conversion after a cable opened: the start broadcast (not answered behind an L9963T)
 * reached only the devices below the break, so those above report stale data once */
static void read_all_cells_after_break(void)
{
    const uint32_t stale = convert_and_read();
    TEST_ASSERT_EQUAL_HEX32(0u, stale & ~l9963e_ring_get_status(&g_h).route_top);
    read_all_cells();
}

/* ---- attach --------------------------------------------------------------------- */

static void test_attach_checks_its_preconditions(void)
{
    /* dual_ring must be configured (top device keeps ISOH on) */
    fx_setup(2, L9963E_PHY_L9963T, true, true);
    l9963e_sim_ring_init(&g_sim, true, true);
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_ERR_CONFIG, l9963e_ring_attach(&g_h, l9963e_sim_port_top(&g_sim)));
    TEST_ASSERT_FALSE(l9963e_ring_attached(&g_h));
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_ring_check(&g_h, NULL));

    /* a master unit with direct SPI has no ring access */
    fx_setup(2, L9963E_PHY_DIRECT_SPI, false, false);
    l9963e_sim_ring_init(&g_sim, true, true);
    g_cfg.chain.dual_ring = true;
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_ring_attach(&g_h, l9963e_sim_port_top(&g_sim)));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_ring_attach(&g_h, NULL));

    /* only before the start, only once */
    ring_start(2, 2u);
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_ring_attach(&g_h, l9963e_sim_port_top(&g_sim)));
    TEST_ASSERT_TRUE(l9963e_ring_attached(&g_h));
}

/* ---- start-up --------------------------------------------------------------------- */

static void test_cold_start_closes_the_ring_all_port_variants(void)
{
    uint8_t v;
    for (v = 0u; v < 3u; v++) {
        l9963e_ring_status_t rs;
        uint32_t gen;
        ring_start(N_DEV, v);
        rs = l9963e_ring_get_status(&g_h);
        TEST_ASSERT_TRUE(rs.checked);
        TEST_ASSERT_TRUE(rs.intact);
        TEST_ASSERT_EQUAL_HEX32(ALL_DEV, rs.bottom_mask);
        TEST_ASSERT_EQUAL_HEX32(1u << (N_DEV - 1u), rs.top_mask);
        TEST_ASSERT_EQUAL_HEX32(0u, rs.route_top);
        TEST_ASSERT_EQUAL_HEX32(0u, rs.lost_mask);
        TEST_ASSERT_EQUAL_UINT8(L9963E_RING_NO_BREAK, rs.open_after);
        /* top device: ISOH stays on in a ring, still the farthest unit */
        gen = *l9963e_sim_reg(&g_sim, N_DEV, L9963E_REG_DEV_GEN_CFG);
        TEST_ASSERT_EQUAL_UINT32(1u, L9963E_FIELD_GET(gen, L9963E_DEV_GEN_CFG_ISOTX_EN_H));
        TEST_ASSERT_EQUAL_UINT32(1u, L9963E_FIELD_GET(gen, L9963E_DEV_GEN_CFG_FARTHEST_UNIT));
        TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
        TEST_ASSERT_EQUAL_UINT32(0u, g_sim.pin_setup_violations);
        /* normal traffic stays on the bottom transceiver */
        {
            const uint32_t top_cmds = g_sim.x[1].commands;
            read_all_cells();
            TEST_ASSERT_EQUAL_UINT32(top_cmds, g_sim.x[1].commands);
        }
    }
}

static void test_fast_link_switches_both_transceivers(void)
{
    ring_setup(N_DEV, 2u);
    g_cfg.chain.iso_freq = L9963E_ISO_FAST;
    ring_attach();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    TEST_ASSERT_TRUE(g_sim.x[0].isofreq_pin);
    TEST_ASSERT_TRUE(g_sim.x[1].isofreq_pin);
    TEST_ASSERT_TRUE(l9963e_ring_get_status(&g_h).intact);
    open_cable(2u);
    read_all_cells_after_break(); /* devices 3 and 4 now through the top transceiver, at 2.66 Mbit/s */
    TEST_ASSERT_EQUAL_HEX32(0xCu, l9963e_ring_get_status(&g_h).route_top);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_set_iso_freq(&g_h, L9963E_ISO_SLOW));
    TEST_ASSERT_FALSE(g_sim.x[0].isofreq_pin);
    TEST_ASSERT_FALSE(g_sim.x[1].isofreq_pin);
    read_all_cells();
}

/* ---- open cable during operation ---------------------------------------------------- */

static void test_failover_at_every_cable_position(void)
{
    uint8_t v;
    uint8_t k;
    for (v = 0u; v < 3u; v++) {
        for (k = 0u; k < N_DEV; k++) { /* cable above device k; 0 = bottom transceiver - device 1 */
            l9963e_ring_status_t rs;
            const uint32_t above = ALL_DEV & ~((1u << k) - 1u);
            ring_start(N_DEV, v);
            open_cable(k);
            read_all_cells_after_break(); /* no error visible to the application */
            rs = l9963e_ring_get_status(&g_h);
            TEST_ASSERT_FALSE(rs.intact);
            TEST_ASSERT_EQUAL_UINT8(k, rs.open_after);
            TEST_ASSERT_EQUAL_HEX32(above, rs.route_top);
            TEST_ASSERT_EQUAL_HEX32(0u, rs.lost_mask);
            TEST_ASSERT_EQUAL_UINT32(1u, l9963e_get_stats(&g_h)->ring_failovers);
            /* a second round needs no further failover */
            read_all_cells();
            TEST_ASSERT_EQUAL_UINT32(1u, l9963e_get_stats(&g_h)->ring_failovers);
            TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
        }
    }
}

static void test_open_top_cable_needs_no_failover(void)
{
    l9963e_ring_status_t rs;
    ring_start(N_DEV, 2u);
    open_cable(N_DEV); /* device n - top transceiver */
    read_all_cells();
    TEST_ASSERT_EQUAL_UINT32(0u, l9963e_get_stats(&g_h)->ring_failovers);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_ring_check(&g_h, &rs));
    TEST_ASSERT_FALSE(rs.intact); /* redundancy lost, everything still reachable */
    TEST_ASSERT_EQUAL_UINT8(N_DEV, rs.open_after);
    TEST_ASSERT_EQUAL_HEX32(0u, rs.route_top);
}

static void test_split_transactions_and_broadcasts(void)
{
    l9963e_txn_t t;
    uint32_t v[N_DEV];
    uint8_t d;
    ring_start(N_DEV, 1u);
    open_cable(1u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_ring_check(&g_h, NULL));
    /* one transaction with devices on both sides plus a broadcast */
    l9963e_txn_begin(&g_h, &t);
    l9963e_txn_write(&t, 0u, L9963E_REG_VCELLS_EN, 0x00FFu);
    for (d = 1u; d <= N_DEV; d++) {
        l9963e_txn_read(&t, d, L9963E_REG_VCELLS_EN, &v[d - 1u]);
    }
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_txn_run(&t));
    for (d = 1u; d <= N_DEV; d++) {
        TEST_ASSERT_EQUAL_HEX32(0x00FFu, v[d - 1u]);
        TEST_ASSERT_EQUAL_HEX32(0x00FFu, *l9963e_sim_reg(&g_sim, d, L9963E_REG_VCELLS_EN));
    }
    /* the complete configuration (broadcasts + read-back of every device) */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_apply(&g_h));
}

static void test_repaired_cable_moves_routing_back(void)
{
    l9963e_ring_status_t rs;
    ring_start(N_DEV, 2u);
    open_cable(2u);
    read_all_cells_after_break();
    TEST_ASSERT_EQUAL_HEX32(0xCu, l9963e_ring_get_status(&g_h).route_top);
    g_sim.link_open = 0u;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_ring_check(&g_h, &rs));
    TEST_ASSERT_TRUE(rs.intact);
    TEST_ASSERT_EQUAL_HEX32(0u, rs.route_top);
    read_all_cells();
}

static void test_two_open_cables_lose_the_middle(void)
{
    l9963e_ring_status_t rs;
    l9963e_cells_t c;
    ring_start(N_DEV, 2u);
    open_cable(1u);
    open_cable(3u); /* devices 2 and 3 unreachable */
    TEST_ASSERT_EQUAL(L9963E_ERR_TIMEOUT, l9963e_ring_check(&g_h, &rs));
    TEST_ASSERT_EQUAL_HEX32(0x1u, rs.bottom_mask);
    TEST_ASSERT_EQUAL_HEX32(0x8u, rs.route_top);
    TEST_ASSERT_EQUAL_HEX32(0x6u, rs.lost_mask);
    TEST_ASSERT_EQUAL_UINT8(1u, rs.open_after);
    TEST_ASSERT_EQUAL_UINT8(2u, l9963e_last_error(&g_h).dev);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_cells(&g_h, 1u, &c));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_cells(&g_h, 4u, &c));
    TEST_ASSERT_NOT_EQUAL(L9963E_OK, l9963e_meas_read_cells(&g_h, 2u, &c));
}

static void test_failover_can_be_switched_off(void)
{
    uint32_t v = 0u;
    ring_setup(N_DEV, 2u);
    g_cfg.chain.ring_failover = false;
    ring_attach();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    open_cable(2u);
    TEST_ASSERT_EQUAL(L9963E_ERR_TIMEOUT, l9963e_reg_read(&g_h, 4u, L9963E_REG_DEV_GEN_CFG, &v));
    TEST_ASSERT_EQUAL_UINT32(0u, l9963e_get_stats(&g_h)->ring_failovers);
    /* the application decides: check the ring, then it works */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_ring_check(&g_h, NULL));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_read(&g_h, 4u, L9963E_REG_DEV_GEN_CFG, &v));
}

static void test_keepalive_reaches_both_halves(void)
{
    uint8_t i;
    uint8_t d;
    ring_setup(N_DEV, 2u);
    g_cfg.chain.comm_timeout = L9963E_COMM_TIMEOUT_32MS;
    ring_attach();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    open_cable(2u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_ring_check(&g_h, NULL));
    for (i = 0u; i < 10u; i++) {
        l9963e_sim_advance(&g_sim, 20000u);
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_keepalive(&g_h));
    }
    for (d = 1u; d <= N_DEV; d++) {
        TEST_ASSERT_EQUAL(L9963E_SIM_NORMAL, g_sim.dev[d - 1u].state);
    }
}

/* ---- restart ---------------------------------------------------------------------------- */

static void test_mcu_reset_with_open_ring_keeps_the_awake_chain(void)
{
    l9963e_ring_status_t rs;
    ring_start(N_DEV, 2u);
    open_cable(1u);
    /* MCU reset: new handle, chain still awake and numbered */
    g_cfg.chain.reset_on_init = false;
    ring_attach();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    rs = l9963e_ring_get_status(&g_h);
    TEST_ASSERT_EQUAL_HEX32(0x1u, rs.bottom_mask);
    TEST_ASSERT_EQUAL_HEX32(0xEu, rs.route_top);
    TEST_ASSERT_EQUAL_HEX32(ALL_DEV, l9963e_chain_found_mask(&g_h));
    read_all_cells();
}

static void test_cold_start_with_open_ring_fails_above_the_break(void)
{
    /* documented limit: unaddressed devices have port H off, so the top cannot number them */
    ring_setup(N_DEV, 2u);
    g_cfg.timing.startup_timeout_ms = 200u;
    open_cable(2u);
    ring_attach();
    TEST_ASSERT_EQUAL(L9963E_ERR_TIMEOUT, l9963e_chain_start_blocking(&g_h));
    TEST_ASSERT_EQUAL_HEX32(0x3u, l9963e_chain_found_mask(&g_h));
}

static void test_sleep_and_restart_with_ring(void)
{
    ring_start(N_DEV, 2u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_sleep(&g_h));
    TEST_ASSERT_EQUAL(L9963E_SIM_SLEEP, g_sim.dev[N_DEV - 1u].state);
    l9963e_sim_advance(&g_sim, 10000u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    TEST_ASSERT_TRUE(l9963e_ring_get_status(&g_h).intact);
    read_all_cells();
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_attach_checks_its_preconditions);
    RUN_TEST(test_cold_start_closes_the_ring_all_port_variants);
    RUN_TEST(test_fast_link_switches_both_transceivers);
    RUN_TEST(test_failover_at_every_cable_position);
    RUN_TEST(test_open_top_cable_needs_no_failover);
    RUN_TEST(test_split_transactions_and_broadcasts);
    RUN_TEST(test_repaired_cable_moves_routing_back);
    RUN_TEST(test_two_open_cables_lose_the_middle);
    RUN_TEST(test_failover_can_be_switched_off);
    RUN_TEST(test_keepalive_reaches_both_halves);
    RUN_TEST(test_mcu_reset_with_open_ring_keeps_the_awake_chain);
    RUN_TEST(test_cold_start_with_open_ring_fails_above_the_break);
    RUN_TEST(test_sleep_and_restart_with_ring);
    return UNITY_END();
}
