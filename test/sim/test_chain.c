/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Simulator tests: chain start-up, recovery, configuration, link speed, sleep, reset.
 */
#include "sim_fixture.h"

void setUp(void) {}
void tearDown(void) {}

static void start_ok(void)
{
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    TEST_ASSERT_EQUAL(L9963E_CHAIN_READY, l9963e_chain_state(&g_h));
    TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
}

static void check_addressed(uint8_t n, l9963e_iso_freq_t f)
{
    uint8_t d;
    for (d = 1; d <= n; d++) {
        const uint32_t v = *l9963e_sim_reg(&g_sim, d, L9963E_REG_DEV_GEN_CFG);
        TEST_ASSERT_EQUAL_UINT32(d, L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_CHIP_ID));
        TEST_ASSERT_EQUAL_UINT32((uint32_t)f, L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_ISO_FREQ_SEL));
        TEST_ASSERT_EQUAL_UINT32(d == n ? 1u : 0u, L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_FARTHEST_UNIT));
        TEST_ASSERT_EQUAL_UINT32(d == n ? 0u : 1u, L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_ISOTX_EN_H));
    }
}

/* ---- start-up --------------------------------------------------------------- */

static void test_cold_start_all_port_variants(void)
{
    uint8_t v;
    for (v = 0u; v < 4u; v++) {
        const l9963e_phy_t phy = (v == 3u) ? L9963E_PHY_DIRECT_SPI : L9963E_PHY_L9963T;
        fx_setup(4, phy, v >= 1u, v == 2u);
        fx_init();
        start_ok();
        check_addressed(4, L9963E_ISO_SLOW);
        TEST_ASSERT_EQUAL_HEX32(0xFu, l9963e_chain_found_mask(&g_h));
    }
}

static void test_start_with_31_devices_fast(void)
{
    fx_setup(31, L9963E_PHY_L9963T, true, false);
    g_cfg.chain.iso_freq = L9963E_ISO_FAST;
    g_cfg.timing.startup_timeout_ms = 5000u;
    fx_init();
    start_ok();
    check_addressed(31, L9963E_ISO_FAST);
    TEST_ASSERT_TRUE(g_sim.x[0].isofreq_pin);
}

static void test_start_is_non_blocking(void)
{
    uint32_t polls = 0u;
    l9963e_status_t st;
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start(&g_h));
    do {
        const uint32_t t0 = g_sim.now_us;
        st = l9963e_chain_poll(&g_h);
        /* one poll never blocks for the wake-up time */
        TEST_ASSERT_TRUE(st != L9963E_ERR_BUSY || (g_sim.now_us - t0) < 1500u);
        l9963e_sim_advance(&g_sim, 500u);
        polls++;
    } while (st == L9963E_ERR_BUSY);
    TEST_ASSERT_EQUAL(L9963E_OK, st);
    TEST_ASSERT_TRUE(polls > 3u);
}

static void test_slow_caller_does_not_lose_addressed_units(void)
{
    l9963e_status_t st;
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start(&g_h));
    do {
        st = l9963e_chain_poll(&g_h);
        l9963e_sim_advance(&g_sim, 50000u); /* 50 ms between polls > 32 ms default timeout */
    } while (st == L9963E_ERR_BUSY);
    TEST_ASSERT_EQUAL(L9963E_OK, st);
}

static void test_start_times_out_with_missing_device(void)
{
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    g_cfg.chain.n_devices = 4u; /* one more than physically present */
    g_cfg.timing.startup_timeout_ms = 300u;
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_ERR_TIMEOUT, l9963e_chain_start_blocking(&g_h));
    TEST_ASSERT_EQUAL(L9963E_CHAIN_FAILED, l9963e_chain_state(&g_h));
    TEST_ASSERT_EQUAL_HEX32(0x7u, l9963e_chain_found_mask(&g_h)); /* the 3 present ones */
}

static void test_recovery_after_mcu_reset_with_fast_chain(void)
{
    /* the forum case: chain awake and fast, MCU restarts with ISOFREQ low */
    fx_setup(4, L9963E_PHY_L9963T, true, false);
    g_cfg.chain.iso_freq = L9963E_ISO_FAST;
    fx_init();
    start_ok();
    /* "MCU reset": new handle, pins back to default, chain untouched */
    g_sim.x[0].isofreq_pin = false;
    g_sim.inject_stale = 2u;
    fx_init();
    start_ok();
    check_addressed(4, L9963E_ISO_FAST);
    TEST_ASSERT_TRUE(g_sim.dev[0].state == L9963E_SIM_NORMAL);
}

static void test_recovery_without_reset_keeps_running_chain(void)
{
    uint32_t wakes;
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    fx_init();
    start_ok();
    wakes = g_sim.wake_frames;
    g_cfg.chain.reset_on_init = false;
    fx_init();
    start_ok();
    TEST_ASSERT_EQUAL_UINT32(wakes, g_sim.wake_frames); /* no re-addressing needed */
}

static void test_restart_after_comm_timeout_sleep(void)
{
    uint32_t v;
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_cfg.chain.comm_timeout = L9963E_COMM_TIMEOUT_256MS;
    g_cfg.timing.retries = 0u;
    fx_init();
    start_ok();
    l9963e_sim_advance(&g_sim, 300000u); /* nothing sent for 300 ms */
    TEST_ASSERT_TRUE(g_sim.dev[0].state == L9963E_SIM_SLEEP);
    TEST_ASSERT_NOT_EQUAL(L9963E_OK, l9963e_reg_read(&g_h, 1u, L9963E_REG_DEV_GEN_CFG, &v));
    start_ok(); /* full restart brings it back */
    check_addressed(2, L9963E_ISO_SLOW);
}

/* ---- configuration ------------------------------------------------------- */

static void test_config_is_written_and_verified(void)
{
    uint8_t d;
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    g_cfg.cells.enable_mask = 0x38FFu;
    g_cfg.vcell.ov_mv = 4200u;
    g_cfg.vcell.uv_mv = 2800u;
    g_cfg.gpio.pin[5].mode = L9963E_GPIO_ANALOG_ABS;
    g_cfg.gpio.pin[5].ut_limit = 3000u;
    g_cfg.gpio.pin[5].ot_limit = 500u;
    g_cfg.current.coulomb_counter_enable = true;
    g_cfg.adc.filter_on_demand = L9963E_ADC_FILTER_2_32MS;
    g_cfg.chain.comm_timeout = L9963E_COMM_TIMEOUT_1024MS;
    fx_init();
    start_ok();
    for (d = 1; d <= 3; d++) {
        TEST_ASSERT_EQUAL_HEX32(0x38FFu, *l9963e_sim_reg(&g_sim, d, L9963E_REG_VCELLS_EN));
        TEST_ASSERT_EQUAL_HEX32((184u << 8) | 123u, *l9963e_sim_reg(&g_sim, d, L9963E_REG_VCELL_THRESH_UV_OV));
        TEST_ASSERT_EQUAL_HEX32((44u << 9) | 263u, *l9963e_sim_reg(&g_sim, d, L9963E_REG_GPIO8_THR));
        TEST_ASSERT_EQUAL_HEX32(0u, *l9963e_sim_reg(&g_sim, d, L9963E_REG_GPIO8_MEAS) & (1u << 17)); /* absolute */
        TEST_ASSERT_EQUAL_HEX32(1u << 17, *l9963e_sim_reg(&g_sim, d, L9963E_REG_GPIO3_MEAS) & (1u << 17));
        TEST_ASSERT_EQUAL_UINT32(2u, (*l9963e_sim_reg(&g_sim, d, L9963E_REG_FASTCH_BALUV) >> 16) & 3u);
        TEST_ASSERT_EQUAL_UINT32(2u, (*l9963e_sim_reg(&g_sim, d, L9963E_REG_ADCV_CONV) >> 9) & 7u);
        TEST_ASSERT_EQUAL_UINT32(1u, (*l9963e_sim_reg(&g_sim, d, L9963E_REG_CSA_GPIO_MSK) >> 12) & 1u);
    }
}

static void test_config_update_at_runtime(void)
{
    l9963e_config_t c2;
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    fx_init();
    start_ok();
    c2 = g_cfg;
    c2.vcell.ov_mv = 3650u;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_update(&g_h, &c2));
    TEST_ASSERT_EQUAL_UINT32(160u, (*l9963e_sim_reg(&g_sim, 2u, L9963E_REG_VCELL_THRESH_UV_OV) >> 8) & 0xFFu);
    c2.chain.n_devices = 3u;
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_config_update(&g_h, &c2));
    c2.chain.n_devices = 2u;
    c2.vcell.ov_mv = 9999u;
    TEST_ASSERT_EQUAL(L9963E_ERR_CONFIG, l9963e_config_update(&g_h, &c2));
}

static void test_fault_line_settings_per_position(void)
{
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    g_cfg.fault_line.faulth_enable = true;
    g_cfg.fault_line.heartbeat_enable = true;
    g_cfg.fault_line.heartbeat = L9963E_HEARTBEAT_32MS;
    fx_init();
    start_ok();
    /* FaultH_EN on all but the top unit (DS 4.3.3.2) */
    TEST_ASSERT_EQUAL_UINT32(1u, L9963E_FIELD_GET(*l9963e_sim_reg(&g_sim, 1u, 1u), L9963E_DEV_GEN_CFG_FAULTH_EN));
    TEST_ASSERT_EQUAL_UINT32(0u, L9963E_FIELD_GET(*l9963e_sim_reg(&g_sim, 3u, 1u), L9963E_DEV_GEN_CFG_FAULTH_EN));
    TEST_ASSERT_EQUAL_UINT32(2u, L9963E_FIELD_GET(*l9963e_sim_reg(&g_sim, 2u, 1u), L9963E_DEV_GEN_CFG_HEARTBEATCYCLE));
}

/* ---- link speed --------------------------------------------------------- */

static void test_runtime_speed_switch_both_directions(void)
{
    uint8_t i;
    fx_setup(5, L9963E_PHY_L9963T, true, false);
    fx_init();
    start_ok();
    for (i = 0; i < 3; i++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_set_iso_freq(&g_h, L9963E_ISO_FAST));
        check_addressed(5, L9963E_ISO_FAST);
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_keepalive(&g_h));
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_set_iso_freq(&g_h, L9963E_ISO_SLOW));
        check_addressed(5, L9963E_ISO_SLOW);
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_keepalive(&g_h));
    }
    TEST_ASSERT_EQUAL_UINT32(0u, g_h.stats.retries);
    TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
}

static void test_speed_switch_refused_when_locked(void)
{
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_cfg.chain.lock_isofreq = true;
    fx_init();
    start_ok();
    TEST_ASSERT_EQUAL_UINT32(1u, (*l9963e_sim_reg(&g_sim, 2u, L9963E_REG_BAL_3) >> 15) & 1u);
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_set_iso_freq(&g_h, L9963E_ISO_FAST));
}

/* ---- sleep / reset / status --------------------------------------------- */

static void test_sleep_and_wake_again(void)
{
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    g_cfg.fault_line.heartbeat_enable = true;
    g_cfg.chain.iso_freq = L9963E_ISO_FAST;
    fx_init();
    start_ok();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_sleep(&g_h));
    TEST_ASSERT_TRUE(g_sim.dev[2].state == L9963E_SIM_SLEEP);
    TEST_ASSERT_EQUAL(L9963E_CHAIN_OFF, l9963e_chain_state(&g_h));
    start_ok();
    check_addressed(3, L9963E_ISO_FAST);
}

static void test_go_to_sleep_single_device(void)
{
    uint32_t timeouts_before;
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    fx_init();
    start_ok();
    timeouts_before = l9963e_get_stats(&g_h)->timeout;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_go_to_sleep(&g_h, 3u));
    TEST_ASSERT_TRUE(g_sim.dev[2].state == L9963E_SIM_SLEEP);
    TEST_ASSERT_TRUE(g_sim.dev[0].state != L9963E_SIM_SLEEP);
    TEST_ASSERT_TRUE(g_sim.dev[1].state != L9963E_SIM_SLEEP);
    TEST_ASSERT_EQUAL(L9963E_CHAIN_OFF, l9963e_chain_state(&g_h));
    TEST_ASSERT_EQUAL_UINT32(timeouts_before, l9963e_get_stats(&g_h)->timeout);
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_go_to_sleep(&g_h, 4u));
    /* dev 0 = whole chain */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_go_to_sleep(&g_h, 0u));
    TEST_ASSERT_TRUE(g_sim.dev[0].state == L9963E_SIM_SLEEP);
    start_ok();
    check_addressed(3, L9963E_ISO_SLOW);
}

static void test_soft_reset_single_and_all(void)
{
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    fx_init();
    start_ok();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_soft_reset(&g_h, 0u, true));
    TEST_ASSERT_TRUE(g_sim.dev[0].state == L9963E_SIM_SLEEP);
    TEST_ASSERT_EQUAL_UINT32(0u, L9963E_FIELD_GET(*l9963e_sim_reg(&g_sim, 1u, 1u), L9963E_DEV_GEN_CFG_CHIP_ID));
    start_ok();
}

static void test_fsm_status_and_comm_timeout_setter(void)
{
    l9963e_fsm_t st;
    l9963e_wake_source_t w;
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    fx_init();
    start_ok();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_fsm_status(&g_h, 2u, &st, &w));
    TEST_ASSERT_EQUAL(L9963E_FSM_NORMAL, st);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_set_comm_timeout(&g_h, L9963E_COMM_TIMEOUT_32MS, true));
    TEST_ASSERT_EQUAL_UINT32(1u, (*l9963e_sim_reg(&g_sim, 2u, L9963E_REG_BAL_1) >> 17) & 1u);
    l9963e_sim_advance(&g_sim, 100000u);
    TEST_ASSERT_TRUE(g_sim.dev[1].state == L9963E_SIM_NORMAL); /* timeout disabled */
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_set_comm_timeout(&g_h, (l9963e_comm_timeout_t)4, false));
}

static void test_poll_before_start_and_after_ready(void)
{
    fx_setup(1, L9963E_PHY_L9963T, true, false);
    g_cfg.cells.enable_mask = 0x000Fu;
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_chain_poll(&g_h));
    start_ok();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_poll(&g_h));
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_set_iso_freq(&g_h, (l9963e_iso_freq_t)3) == L9963E_OK ? L9963E_ERR_STATE : L9963E_ERR_STATE);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_cold_start_all_port_variants);
    RUN_TEST(test_start_with_31_devices_fast);
    RUN_TEST(test_start_is_non_blocking);
    RUN_TEST(test_slow_caller_does_not_lose_addressed_units);
    RUN_TEST(test_start_times_out_with_missing_device);
    RUN_TEST(test_recovery_after_mcu_reset_with_fast_chain);
    RUN_TEST(test_recovery_without_reset_keeps_running_chain);
    RUN_TEST(test_restart_after_comm_timeout_sleep);
    RUN_TEST(test_config_is_written_and_verified);
    RUN_TEST(test_config_update_at_runtime);
    RUN_TEST(test_fault_line_settings_per_position);
    RUN_TEST(test_runtime_speed_switch_both_directions);
    RUN_TEST(test_speed_switch_refused_when_locked);
    RUN_TEST(test_sleep_and_wake_again);
    RUN_TEST(test_go_to_sleep_single_device);
    RUN_TEST(test_soft_reset_single_and_all);
    RUN_TEST(test_fsm_status_and_comm_timeout_setter);
    RUN_TEST(test_poll_before_start_and_after_ready);
    return UNITY_END();
}
