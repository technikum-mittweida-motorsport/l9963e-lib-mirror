/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Unit tests: configuration defaults and validation.
 */
#include <string.h>

#include "unity.h"
#include "l9963e/l9963e_config.h"

static l9963e_config_t c;
static l9963e_config_error_t e;

void setUp(void)
{
    l9963e_config_default(&c);
    e.field = NULL;
    e.reason = NULL;
}
void tearDown(void) {}

static void expect_error(const char *field_prefix)
{
    TEST_ASSERT_EQUAL(L9963E_ERR_CONFIG, l9963e_config_validate(&c, &e));
    TEST_ASSERT_NOT_NULL(e.field);
    TEST_ASSERT_NOT_NULL(e.reason);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, strncmp(e.field, field_prefix, strlen(field_prefix)), e.field);
}

static void test_defaults_are_valid(void)
{
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_validate(&c, &e));
    TEST_ASSERT_EQUAL(L9963E_ISO_SLOW, c.chain.iso_freq);
    TEST_ASSERT_EQUAL_UINT16(0x3FFFu, c.cells.enable_mask);
    TEST_ASSERT_TRUE(c.chain.rolling_counter);
    TEST_ASSERT_EQUAL_UINT16(1500u, c.timing.safety_permille);
}

static void test_null(void)
{
    TEST_ASSERT_EQUAL(L9963E_ERR_CONFIG, l9963e_config_validate(NULL, &e));
    TEST_ASSERT_EQUAL(L9963E_ERR_CONFIG, l9963e_config_validate(NULL, NULL));
}

static void test_chain(void)
{
    c.chain.n_devices = 0u;
    expect_error("chain.n_devices");
    setUp();
    c.chain.n_devices = (uint8_t)(L9963E_MAX_DEVICES + 1u);
    expect_error("chain.n_devices");
    setUp();
    c.chain.iso_freq = (l9963e_iso_freq_t)2;
    expect_error("chain.iso_freq");
    setUp();
    c.chain.iso_amplitude = 4u;
    expect_error("chain.iso_amplitude");
    setUp();
    c.chain.comm_timeout = (l9963e_comm_timeout_t)4;
    expect_error("chain.comm_timeout");
    setUp();
    c.chain.wire_eps_r_x100 = 99u;
    expect_error("chain.wire_eps_r_x100");
    setUp();
    c.timing.safety_permille = 900u;
    expect_error("timing.safety_permille");
    setUp();
    c.fault_line.heartbeat = (l9963e_heartbeat_t)4;
    expect_error("fault_line.heartbeat");
}

static void test_cells(void)
{
    c.cells.enable_mask = 0x4000u;
    expect_error("cells.enable_mask");
    setUp();
    c.cells.enable_mask = 0x0007u; /* only 3 cells */
    expect_error("cells.enable_mask");
    setUp();
    c.cells.enable_mask = 0x380Fu; /* 4 + 3 cells: fine */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_validate(&c, &e));
}

static void test_adc(void)
{
    c.adc.filter_sleep = L9963E_ADC_FILTER_9_28MS; /* 4th value allowed */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_validate(&c, &e));
    c.adc.filter_sleep = L9963E_ADC_FILTER_18_56MS;
    expect_error("adc.filter_sleep");
    setUp();
    c.adc.filter_on_demand = (l9963e_adc_filter_t)8;
    expect_error("adc.filter_");
    setUp();
    c.adc.tcycle = (l9963e_tcycle_t)8;
    expect_error("adc.tcycle");
    setUp();
    c.adc.ncycle_hwsc = (l9963e_ncycle_t)8;
    expect_error("adc.ncycle_");
    setUp();
    c.adc.t_cell_set = (l9963e_tcell_set_t)4;
    expect_error("adc.t_cell_set");
    setUp();
    c.adc.vtref = (l9963e_vtref_mode_t)3;
    expect_error("adc.vtref");
}

static void test_thresholds(void)
{
    c.vcell.ov_mv = 6000u;
    expect_error("vcell.");
    setUp();
    c.vcell.ov_mv = 4000u;
    c.vcell.uv_mv = 4000u;
    expect_error("vcell.uv_mv");
    setUp();
    c.vcell.bal_uv_mask = 0x4000u;
    expect_error("vcell.bal_uv_mask");
    setUp();
    c.vsum.ov_mv = 100000u;
    expect_error("vsum.");
    setUp();
    c.vsum.ov_mv = 40000u;
    c.vsum.uv_mv = 45000u;
    expect_error("vsum.uv_mv");
}

static void test_gpio(void)
{
    c.gpio.pin[0].ut_limit = 10001u;
    expect_error("gpio.pin[]");
    setUp();
    c.gpio.pin[1].mode = L9963E_GPIO_ANALOG_ABS;
    c.gpio.pin[1].ut_limit = 6000u;
    expect_error("gpio.pin[]");
    setUp();
    c.gpio.pin[2].ut_limit = 1000u;
    c.gpio.pin[2].ot_limit = 2000u; /* OT (hot, low V) above UT (cold, high V) */
    expect_error("gpio.pin[].ot_limit");
    setUp();
    c.gpio.pin[3].mode = (l9963e_gpio_mode_t)7;
    expect_error("gpio.pin[].mode");
    setUp();
    c.gpio.gpio7_wakeup = true;
    expect_error("gpio.gpio7_wakeup");
    c.gpio.pin[4].mode = L9963E_GPIO_DIGITAL_IN;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_validate(&c, &e));
}

static void test_current_and_balancing(void)
{
    c.current.shunt_uohm = 0u;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_validate(&c, &e)); /* fine without current functions */
    c.current.coulomb_counter_enable = true;
    expect_error("current.shunt_uohm");
    setUp();
    c.balancing.mode = (l9963e_bal_mode_t)3;
    expect_error("balancing.mode");
    setUp();
    c.balancing.silent_balancing = true; /* needs timed */
    expect_error("balancing.silent_balancing");
    c.balancing.mode = L9963E_BAL_TIMED;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_validate(&c, &e));
}

static void test_error_pointer_optional(void)
{
    c.chain.n_devices = 0u;
    TEST_ASSERT_EQUAL(L9963E_ERR_CONFIG, l9963e_config_validate(&c, NULL));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_defaults_are_valid);
    RUN_TEST(test_null);
    RUN_TEST(test_chain);
    RUN_TEST(test_cells);
    RUN_TEST(test_adc);
    RUN_TEST(test_thresholds);
    RUN_TEST(test_gpio);
    RUN_TEST(test_current_and_balancing);
    RUN_TEST(test_error_pointer_optional);
    return UNITY_END();
}
