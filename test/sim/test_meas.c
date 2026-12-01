/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Simulator tests: conversions and measurement read-out.
 */
#include "sim_fixture.h"

void setUp(void) {}
void tearDown(void) {}

static void ready_chain(uint8_t n)
{
    fx_setup(n, L9963E_PHY_L9963T, true, false);
    g_cfg.cells.enable_mask = 0x38FFu; /* cells 1-8, 12-14 like the AMS */
    g_cfg.gpio.pin[5].mode = L9963E_GPIO_ANALOG_ABS;
    g_cfg.gpio.pin[5].ut_limit = 5000u; /* mV in absolute mode */
    g_cfg.gpio.pin[5].ot_limit = 0u;
    g_cfg.current.coulomb_counter_enable = true;
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
}

static void test_cells_after_broadcast_conversion(void)
{
    l9963e_cells_t c;
    uint8_t d;
    ready_chain(3);
    l9963e_sim_set_cell_mv(&g_sim, 2u, 1u, 3301u);
    l9963e_sim_set_cell_mv(&g_sim, 2u, 14u, 4123u);
    l9963e_sim_set_cell_mv(&g_sim, 2u, 10u, 3000u); /* disabled cell */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_start(&g_h, 0u, NULL));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_wait(&g_h, 0u));
    for (d = 1; d <= 3; d++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_cells(&g_h, d, &c));
        TEST_ASSERT_EQUAL_HEX16(0x38FFu, c.ready);
        TEST_ASSERT_EQUAL_HEX16(0x38FFu, c.enabled);
    }
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_cells(&g_h, 2u, &c));
    TEST_ASSERT_EQUAL_HEX16(0u, c.ready); /* the 0x78 burst cleared d_rdy */
    TEST_ASSERT_UINT32_WITHIN(89u, 3301000u, c.uv[0]);
    TEST_ASSERT_UINT32_WITHIN(89u, 4123000u, c.uv[13]);
    TEST_ASSERT_EQUAL_UINT32(0u, c.uv[9]);
    TEST_ASSERT_TRUE(c.vsum_uv > 30000000u);
    TEST_ASSERT_UINT32_WITHIN(20000u, c.vsum_uv, c.vbatt_uv);
    TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
}

static void test_poll_reports_busy_during_conversion(void)
{
    bool busy = false;
    ready_chain(2);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_start(&g_h, 2u, NULL));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_poll(&g_h, 2u, &busy));
    TEST_ASSERT_TRUE(busy);
    l9963e_sim_advance(&g_sim, l9963e_meas_wait_us(&g_h));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_poll(&g_h, 0u, &busy));
    TEST_ASSERT_FALSE(busy);
}

static void test_wait_time_includes_current_sync(void)
{
    ready_chain(1);
    TEST_ASSERT_EQUAL_UINT32(1340u + 329u, l9963e_meas_wait_us(&g_h)); /* filter 1.16 ms + TCYCLEADC_CUR */
}

static void test_gpio_ratiometric_and_absolute(void)
{
    l9963e_gpios_t g;
    l9963e_conv_opts_t o = { true, false, false, false, false };
    ready_chain(2);
    l9963e_sim_set_gpio_mv(&g_sim, 1u, 0u, 5000u);  /* VTREF */
    l9963e_sim_set_gpio_mv(&g_sim, 1u, 3u, 2500u);  /* ratio 0.5 */
    l9963e_sim_set_gpio_mv(&g_sim, 1u, 8u, 1234u);  /* absolute */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_start(&g_h, 0u, &o));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_wait(&g_h, 0u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_gpios(&g_h, 1u, &g));
    TEST_ASSERT_TRUE(g.ratiometric[0]);
    TEST_ASSERT_UINT32_WITHIN(2u, 5000u, g.value[0]);
    TEST_ASSERT_FALSE(g.ratiometric[5]);
    TEST_ASSERT_UINT32_WITHIN(100u, 1234000u, g.value[5]);
    TEST_ASSERT_UINT32_WITHIN(100u, 5000000u, g.vtref_uv);
    TEST_ASSERT_EQUAL_HEX8(0x7Fu, g.ready);
    TEST_ASSERT_INT32_WITHIN(2000, 55000, g.chip_temp_mdegc);
}

static void test_aux_burst_and_coulomb_counter(void)
{
    l9963e_aux_t a;
    ready_chain(2);
    l9963e_sim_set_isense_nv(&g_sim, 2u, 5000000); /* 5 mV -> 50 A at 0.1 mOhm */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_aux(&g_h, 2u, &a)); /* resets the counter */
    l9963e_sim_advance(&g_sim, 1000000u);                            /* 1 s */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_aux(&g_h, 2u, &a));
    TEST_ASSERT_TRUE(a.cc_enabled);
    /* 1 s / 328.25 us = 3046 samples, plus the few ms the bursts themselves take */
    TEST_ASSERT_UINT32_WITHIN(20u, 3046u, a.cc_samples);
    TEST_ASSERT_INT32_WITHIN(100, 50000, a.cc_avg_ma);
    TEST_ASSERT_TRUE(a.cc_charge_uc > 49000000LL && a.cc_charge_uc < 51000000LL); /* ~50 C */
    TEST_ASSERT_INT32_WITHIN(100, 50000, a.current_ma);
    TEST_ASSERT_TRUE(a.trim_ok);
}

static void test_negative_current(void)
{
    l9963e_cells_t c;
    ready_chain(1);
    l9963e_sim_set_isense_nv(&g_sim, 1u, -2660000); /* -2.66 mV -> -26.6 A */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_cells(&g_h, 1u, &c));
    TEST_ASSERT_INT32_WITHIN(20, -26600, c.current_ma);
}

static void test_thresholds_trigger_flags(void)
{
    uint32_t ov;
    ready_chain(1);
    g_cfg.vcell.ov_mv = 4200u;
    g_cfg.vcell.uv_mv = 2500u;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_update(&g_h, &g_cfg));
    l9963e_sim_set_cell_mv(&g_sim, 1u, 3u, 4300u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_start(&g_h, 1u, NULL));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_wait(&g_h, 1u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_read(&g_h, 1u, L9963E_REG_VCELL_OV, &ov));
    TEST_ASSERT_EQUAL_HEX32(1u << 2, ov);
}

static void test_conversion_refused_in_cyclic_mode(void)
{
    ready_chain(1);
    g_cfg.adc.cyclic_enable = true;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_update(&g_h, &g_cfg));
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_meas_start(&g_h, 0u, NULL));
}

static void test_convert_and_read_helper(void)
{
    l9963e_cells_t c;
    ready_chain(2);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_convert_and_read(&g_h, 2u, &c));
    TEST_ASSERT_EQUAL_HEX16(0x38FFu, c.ready);
}

static void test_parameter_errors(void)
{
    l9963e_cells_t c;
    l9963e_gpios_t g;
    bool b;
    ready_chain(1);
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_meas_read_cells(&g_h, 2u, &c));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_meas_read_cells(&g_h, 1u, NULL));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_meas_read_gpios(&g_h, 0u, &g));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_meas_poll(&g_h, 1u, NULL));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_meas_poll(&g_h, 5u, &b));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_meas_start(&g_h, 5u, NULL));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_cells_after_broadcast_conversion);
    RUN_TEST(test_poll_reports_busy_during_conversion);
    RUN_TEST(test_wait_time_includes_current_sync);
    RUN_TEST(test_gpio_ratiometric_and_absolute);
    RUN_TEST(test_aux_burst_and_coulomb_counter);
    RUN_TEST(test_negative_current);
    RUN_TEST(test_thresholds_trigger_flags);
    RUN_TEST(test_conversion_refused_in_cyclic_mode);
    RUN_TEST(test_convert_and_read_helper);
    RUN_TEST(test_parameter_errors);
    return UNITY_END();
}
