/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Simulator tests: balancing, GPIO, current / coulomb counter, run-time limits.
 */
#include "sim_fixture.h"

void setUp(void) {}
void tearDown(void) {}

static void ready_chain(uint8_t n)
{
    fx_setup(n, L9963E_PHY_L9963T, true, false);
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
}

static uint32_t reg(uint8_t dev, uint8_t addr)
{
    return *l9963e_sim_reg(&g_sim, dev, addr);
}

/* ---- balancing ------------------------------------------------------------- */

static void test_manual_balancing_start_change_stop(void)
{
    l9963e_bal_info_t i;
    ready_chain(2);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_balance(&g_h, 2u, 0x2005u)); /* cells 1, 3, 14 */
    TEST_ASSERT_EQUAL_HEX32(2u << 14, reg(2u, L9963E_REG_BALCELL14_7ACT));                  /* BAL14 = 10 */
    TEST_ASSERT_EQUAL_HEX32((2u << 4) | (2u << 8) | 2u, reg(2u, L9963E_REG_BALCELL6_1ACT)); /* BAL1, BAL3, bal_on */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&g_h, 2u, &i));
    TEST_ASSERT_EQUAL(L9963E_BAL_ONGOING, i.state);
    TEST_ASSERT_EQUAL_HEX16(0x2005u, i.selected);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_balance(&g_h, 2u, 0x0010u)); /* change: stop + new start */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&g_h, 2u, &i));
    TEST_ASSERT_EQUAL_HEX16(0x0010u, i.selected);
    TEST_ASSERT_EQUAL(L9963E_BAL_ONGOING, i.state);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_balance(&g_h, 2u, 0u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&g_h, 2u, &i));
    TEST_ASSERT_EQUAL(L9963E_BAL_IDLE, i.state);
    TEST_ASSERT_EQUAL(L9963E_BAL_IDLE, (l9963e_bal_status_t)(reg(1u, L9963E_REG_BALCELL6_1ACT) & 3u)); /* dev 1 untouched */
}

static void test_other_bal1_changes_do_not_restart_balancing(void)
{
    ready_chain(1);
    g_cfg.balancing.mode = L9963E_BAL_TIMED;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_update(&g_h, &g_cfg));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_balance(&g_h, 1u, 0x1u));
    TEST_ASSERT_EQUAL_HEX32(2u << 14, reg(1u, L9963E_REG_BAL_1) & (3u << 14)); /* start command written */
    /* changing slp_bal_conf must not carry bal_start = 1 over from the shadow */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_silent(&g_h, 1u, true));
    TEST_ASSERT_EQUAL_HEX32(0u, reg(1u, L9963E_REG_BAL_1) & (3u << 14));
    TEST_ASSERT_EQUAL_UINT32(1u, (reg(1u, L9963E_REG_BAL_1) >> 16) & 1u);
}

static void test_timed_balancing_runs_to_end(void)
{
    l9963e_bal_info_t i;
    ready_chain(2);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_mode(&g_h, 0u, L9963E_BAL_TIMED, true));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_time(&g_h, 1u, 3u, 9u));   /* -> 12 s (code 3, cell 3 odd) */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_time(&g_h, 1u, 14u, 4u));  /* code 1, cell 14 even */
    TEST_ASSERT_EQUAL_HEX32(3u, reg(1u, L9963E_REG_BAL_7) & 0x7Fu);      /* cells 3/4 live in Bal_7 */
    TEST_ASSERT_EQUAL_HEX32(1u << 8, reg(1u, L9963E_REG_BAL_2) & (0x7Fu << 8));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_cells(&g_h, 1u, (1u << 2) | (1u << 13)));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_start(&g_h, 1u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&g_h, 1u, &i));
    TEST_ASSERT_EQUAL(L9963E_BAL_ONGOING, i.state);
    l9963e_sim_advance(&g_sim, 13000000u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&g_h, 1u, &i));
    TEST_ASSERT_EQUAL(L9963E_BAL_OVER, i.state);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_start(&g_h, 1u)); /* restart resets the FSM first */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&g_h, 1u, &i));
    TEST_ASSERT_EQUAL(L9963E_BAL_ONGOING, i.state);
}

/* found on the bench 2026-11-17: timed mode set for one device only, silent balancing refused */
static void test_silent_balancing_follows_the_mode_of_the_device(void)
{
    ready_chain(2);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_mode(&g_h, 1u, L9963E_BAL_TIMED, true));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_silent(&g_h, 1u, true));
    TEST_ASSERT_EQUAL_UINT32(1u, (reg(1u, L9963E_REG_BAL_1) >> 16) & 1u);
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_bal_set_silent(&g_h, 2u, true)); /* still manual */
}

/* found on the bench 2026-11-17: coarse resolution configured, fine set for one device:
 * 8 s became code 1 (512 s step) and the device balanced 1 x 4 s */
static void test_balancing_time_uses_the_resolution_of_the_device(void)
{
    ready_chain(1);
    g_cfg.balancing.timer_fine = false;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_update(&g_h, &g_cfg));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_mode(&g_h, 1u, L9963E_BAL_TIMED, true));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_time(&g_h, 1u, 1u, 8u));
    TEST_ASSERT_EQUAL_HEX32(2u, reg(1u, L9963E_REG_BAL_8) & 0x7Fu); /* 8 s / 4 s = code 2 */
    /* no frames for seconds: keep the device awake (otherwise the communication timeout ends it) */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_set_comm_timeout(&g_h, L9963E_COMM_TIMEOUT_2048MS, true));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_cells(&g_h, 1u, 0x1u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_start(&g_h, 1u));
    l9963e_sim_advance(&g_sim, 6000000u);
    TEST_ASSERT_TRUE_MESSAGE(g_sim.dev[0].bal_running, "8 s programmed, over after 6 s");
    l9963e_sim_advance(&g_sim, 3000000u);
    TEST_ASSERT_FALSE(g_sim.dev[0].bal_running);
}

/* DS 4.7.4: with slp_bal_conf, timed balancing continues while the device sleeps */
static void test_silent_balancing_survives_sleep(void)
{
    ready_chain(1);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_mode(&g_h, 1u, L9963E_BAL_TIMED, true));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_time(&g_h, 1u, 2u, 60u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_cells(&g_h, 1u, 0x2u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_silent(&g_h, 1u, true));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_start(&g_h, 1u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_sleep(&g_h));
    l9963e_sim_advance(&g_sim, 10000000u);
    TEST_ASSERT_TRUE(g_sim.dev[0].bal_running);
    l9963e_sim_advance(&g_sim, 60000000u); /* the timer still ends the balancing */
    TEST_ASSERT_FALSE(g_sim.dev[0].bal_running);
}

static void test_balancing_parameter_checks(void)
{
    uint32_t t[14] = { 0 };
    ready_chain(1);
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_bal_set_cells(&g_h, 1u, 0x4000u));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_bal_set_time(&g_h, 1u, 0u, 4u));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_bal_set_time(&g_h, 1u, 15u, 4u));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_bal_set_mode(&g_h, 1u, (l9963e_bal_mode_t)3, true));
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_bal_set_silent(&g_h, 1u, true)); /* manual mode */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_times(&g_h, 1u, t));
}

/* ---- GPIO --------------------------------------------------------------- */

static void test_gpio_modes_outputs_inputs(void)
{
    uint8_t in = 0;
    ready_chain(2);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_gpio_set_mode(&g_h, 0u, 9u, L9963E_GPIO_DIGITAL_OUT));
    TEST_ASSERT_EQUAL_UINT32(3u, (reg(2u, L9963E_REG_GPIO9_3_CONF) >> 16) & 3u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_gpio_write(&g_h, 2u, 9u, true));
    TEST_ASSERT_EQUAL_UINT32(1u, (reg(2u, L9963E_REG_GPOXON_AND_GPI93) >> 17) & 1u);
    TEST_ASSERT_EQUAL_UINT32(0u, (reg(1u, L9963E_REG_GPOXON_AND_GPI93) >> 17) & 1u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_gpio_set_mode(&g_h, 0u, 4u, L9963E_GPIO_ANALOG_ABS));
    TEST_ASSERT_EQUAL_UINT32(0u, (reg(1u, L9963E_REG_GPIO4_MEAS) >> 17) & 1u);
    g_sim.dev[0].gpi[4] = true; /* GPIO7 */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_gpio_read_inputs(&g_h, 1u, &in));
    TEST_ASSERT_EQUAL_HEX8(1u << 4, in);
}

static void test_gpio_limits_and_faults(void)
{
    l9963e_gpio_faults_t f;
    l9963e_conv_opts_t o = { true, false, false, false, false };
    ready_chain(1);
    /* ratiometric: UT above 0.8, OT below 0.3 */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_gpio_set_limits(&g_h, 0u, 3u, 8000u, 3000u));
    TEST_ASSERT_EQUAL_HEX32((154u << 9) | 410u, reg(1u, L9963E_REG_GPIO3_THR));
    l9963e_sim_set_gpio_mv(&g_sim, 1u, 0u, 5000u);
    l9963e_sim_set_gpio_mv(&g_sim, 1u, 3u, 1000u); /* ratio 0.2 -> hot */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_start(&g_h, 1u, &o));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_wait(&g_h, 1u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_gpio_faults(&g_h, 1u, &f));
    TEST_ASSERT_EQUAL_HEX8(0x01u, f.ot);
    TEST_ASSERT_EQUAL_HEX8(0x00u, f.ut);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_gpio_faults(&g_h, 1u, &f));
    TEST_ASSERT_EQUAL_HEX8(0x00u, f.ot); /* latch cleared by the first read */
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_gpio_set_limits(&g_h, 0u, 3u, 1000u, 2000u));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_gpio_set_limits(&g_h, 0u, 2u, 1000u, 0u));
}

/* ---- current ------------------------------------------------------------ */

static void test_current_and_coulomb_counter(void)
{
    int32_t ma = 0;
    l9963e_aux_t a;
    ready_chain(1);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_cc_enable(&g_h, 0u, true));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_cc_reset(&g_h, 1u));
    l9963e_sim_set_isense_nv(&g_sim, 1u, -1330000); /* -1.33 mV -> -13.3 A */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_current_read(&g_h, 1u, false, &ma));
    TEST_ASSERT_INT32_WITHIN(5, -13300, ma);
    l9963e_sim_advance(&g_sim, 500000u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_cc_read(&g_h, 1u, &a));
    TEST_ASSERT_INT32_WITHIN(50, -13300, a.cc_avg_ma);
    TEST_ASSERT_TRUE(a.cc_charge_uc < -6000000LL && a.cc_charge_uc > -7000000LL); /* ~ -6.65 C */
}

static void test_overcurrent_limits(void)
{
    ready_chain(2);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_current_set_limits(&g_h, 0u, 500000u, 10000u));
    TEST_ASSERT_EQUAL_HEX32(37594u, reg(2u, L9963E_REG_CSA_THRESH_NORM));
    TEST_ASSERT_EQUAL_UINT32(3u, (reg(2u, L9963E_REG_CSA_GPIO_MSK) >> 13) & 0x1Fu);
}

/* ---- limits --------------------------------------------------------------- */

static void test_runtime_limits(void)
{
    ready_chain(2);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_limits_set_vcell(&g_h, 0u, 4150u, 3000u));
    TEST_ASSERT_EQUAL_HEX32((182u << 8) | 132u, reg(2u, L9963E_REG_VCELL_THRESH_UV_OV));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_limits_set_vsum(&g_h, 1u, 58100u, 33000u));
    TEST_ASSERT_EQUAL_HEX32((159u << 8) | 91u, reg(1u, L9963E_REG_VBATT_SUM_TH));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_limits_set_bal_uv(&g_h, 0u, 3200u));
    TEST_ASSERT_EQUAL_UINT32(140u, reg(2u, L9963E_REG_FASTCH_BALUV) & 0xFFu);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)g_cfg.chain.comm_timeout, (reg(2u, L9963E_REG_FASTCH_BALUV) >> 16) & 3u);
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_limits_set_vcell(&g_h, 0u, 3000u, 3000u));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_limits_set_vsum(&g_h, 0u, 100000u, 0u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_shadow_verify(&g_h, NULL, NULL));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_manual_balancing_start_change_stop);
    RUN_TEST(test_other_bal1_changes_do_not_restart_balancing);
    RUN_TEST(test_timed_balancing_runs_to_end);
    RUN_TEST(test_silent_balancing_follows_the_mode_of_the_device);
    RUN_TEST(test_silent_balancing_survives_sleep);
    RUN_TEST(test_balancing_time_uses_the_resolution_of_the_device);
    RUN_TEST(test_balancing_parameter_checks);
    RUN_TEST(test_gpio_modes_outputs_inputs);
    RUN_TEST(test_gpio_limits_and_faults);
    RUN_TEST(test_current_and_coulomb_counter);
    RUN_TEST(test_overcurrent_limits);
    RUN_TEST(test_runtime_limits);
    return UNITY_END();
}
