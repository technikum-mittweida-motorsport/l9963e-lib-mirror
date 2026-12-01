/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Unit tests: conversions between codes and physical values (DS Tables 38-48).
 */
#include "unity.h"
#include "l9963e/l9963e_conv.h"

void setUp(void) {}
void tearDown(void) {}

static void test_measurement_resolutions(void)
{
    TEST_ASSERT_EQUAL_UINT32(89u, l9963e_conv_cell_uv(1u));               /* VCELLRES 89 uV */
    TEST_ASSERT_EQUAL_UINT32(65535u * 89u, l9963e_conv_cell_uv(0xFFFFu));
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFu * 89u, l9963e_conv_vsum_uv(0xFFFFFu)); /* 20 bit, VBATRES 89 uV */
    TEST_ASSERT_EQUAL_UINT32(1330u, l9963e_conv_vbattdiv_uv(1u));          /* 1.33 mV */
    TEST_ASSERT_EQUAL_UINT16(5000u, l9963e_conv_gpio_ratio_x10000(32768u));   /* 2^-16 */
    TEST_ASSERT_EQUAL_UINT16(9999u, l9963e_conv_gpio_ratio_x10000(0xFFFFu));
}

static void test_current_twos_complement(void)
{
    TEST_ASSERT_EQUAL_INT32(1, l9963e_conv_sign18(1u));
    TEST_ASSERT_EQUAL_INT32(-1, l9963e_conv_sign18(0x3FFFFu));        /* ST driver got this wrong (~x-1) */
    TEST_ASSERT_EQUAL_INT32(-131072, l9963e_conv_sign18(0x20000u));
    TEST_ASSERT_EQUAL_INT32(131071, l9963e_conv_sign18(0x1FFFFu));
    TEST_ASSERT_EQUAL_INT32(-1330, l9963e_conv_isense_nv(0x3FFFFu));
    /* 100 A through 0.1 mOhm = 10 mV = 7519 LSB -> 100006 mA */
    TEST_ASSERT_INT32_WITHIN(20, 100000, l9963e_conv_current_ma(7519u, 100u));
    TEST_ASSERT_INT32_WITHIN(20, -100000, l9963e_conv_current_ma((uint32_t)(0x40000 - 7519), 100u));
    TEST_ASSERT_EQUAL_INT32(0, l9963e_conv_current_ma(7519u, 0u));
}

static void test_chip_temperature(void)
{
    TEST_ASSERT_EQUAL_INT32(99733, l9963e_conv_tempchip_mdegc(0u));        /* eq. (10) */
    TEST_ASSERT_EQUAL_INT32(99733 - 13828 / 10, l9963e_conv_tempchip_mdegc(0xFFu)); /* -1 */
    TEST_ASSERT_INT32_WITHIN(2, 99733 - 128 * 1382.8, l9963e_conv_tempchip_mdegc(0x80u));
    TEST_ASSERT_INT32_WITHIN(2, 25062, l9963e_conv_tempchip_mdegc((uint8_t)(256 - 54))); /* -54 * 1.3828 + 99.733 = 25.062 degC */
}

static void test_coulomb_counter(void)
{
    /* 1000 samples of +100 LSB -> acc 100000, avg 100 LSB = 133 uV */
    TEST_ASSERT_EQUAL_INT32(133000, l9963e_conv_cc_avg_nv(100000u, 1000u));
    TEST_ASSERT_EQUAL_INT32(-133000, l9963e_conv_cc_avg_nv((uint32_t)-100000, 1000u));
    TEST_ASSERT_EQUAL_INT32(0, l9963e_conv_cc_avg_nv(5u, 0u));
    /* 1 s of 100 A at 0.1 mOhm: 3046.4 samples of 7519 LSB -> 100 C = 1e8 uC */
    TEST_ASSERT_INT64_WITHIN(200000, 100000000LL, l9963e_conv_cc_charge_uc(7519u * 3046u, 100u));
    TEST_ASSERT_TRUE(l9963e_conv_cc_charge_uc(1000u, 0u) == 0);
}

static void test_cell_thresholds(void)
{
    TEST_ASSERT_EQUAL_UINT8(184u, l9963e_conv_vcell_thr_code(4200u)); /* 4200 / 22.784 = 184.3 */
    TEST_ASSERT_EQUAL_UINT16(4192u, l9963e_conv_vcell_thr_mv(184u));
    TEST_ASSERT_EQUAL_UINT8(255u, l9963e_conv_vcell_thr_code(9000u));  /* saturates */
    TEST_ASSERT_EQUAL_UINT8(0u, l9963e_conv_vcell_thr_code(0u));
    TEST_ASSERT_EQUAL_UINT16(5810u, l9963e_conv_vcell_thr_mv(255u));   /* DS max 5.80992 V */
}

static void test_stack_thresholds(void)
{
    TEST_ASSERT_EQUAL_UINT8(193u, l9963e_conv_vsum_thr_code(70350u)); /* 70.35 V / 364.544 mV */
    TEST_ASSERT_EQUAL_UINT8(27u, l9963e_conv_vsum_thr_code(10000u));
    TEST_ASSERT_EQUAL_UINT32(92959u, l9963e_conv_vsum_thr_mv(255u));
    TEST_ASSERT_EQUAL_UINT8(255u, l9963e_conv_vsum_thr_code(200000u));
}

static void test_gpio_thresholds(void)
{
    TEST_ASSERT_EQUAL_UINT16(215u, l9963e_conv_gpio_thr_code_abs(2450u)); /* 11.392 mV */
    TEST_ASSERT_EQUAL_UINT16(511u, l9963e_conv_gpio_thr_code_abs(9999u));
    TEST_ASSERT_EQUAL_UINT16(256u, l9963e_conv_gpio_thr_code_ratio(5000u)); /* 2^-9 */
    TEST_ASSERT_EQUAL_UINT16(511u, l9963e_conv_gpio_thr_code_ratio(10000u));
    TEST_ASSERT_EQUAL_UINT8(22u, l9963e_conv_fastchg_code_abs(500u));
    TEST_ASSERT_EQUAL_UINT8(26u, l9963e_conv_fastchg_code_ratio(1000u));    /* 2^-8 */
}

static void test_overcurrent_thresholds(void)
{
    /* 500 A * 0.1 mOhm = 50 mV / 1.33 uV = 37594 */
    TEST_ASSERT_EQUAL_UINT32(37594u, l9963e_conv_ovc_norm_code(500000u, 100u));
    TEST_ASSERT_EQUAL_UINT32(0x1FFFFu, l9963e_conv_ovc_norm_code(0u, 100u));
    TEST_ASSERT_EQUAL_UINT32(0x1FFFFu, l9963e_conv_ovc_norm_code(9000000u, 100u));
    /* 10 A * 0.1 mOhm = 1 mV / 340.48 uV = 2.94 -> 3 */
    TEST_ASSERT_EQUAL_UINT8(3u, l9963e_conv_ovc_sleep_code(10000u, 100u));
    TEST_ASSERT_EQUAL_UINT8(31u, l9963e_conv_ovc_sleep_code(0u, 100u));
}

static void test_balancing_time(void)
{
    TEST_ASSERT_EQUAL_UINT8(1u, l9963e_conv_bal_time_code(1u, true));      /* rounds UP */
    TEST_ASSERT_EQUAL_UINT8(15u, l9963e_conv_bal_time_code(60u, true));    /* 0:1:0 = code 15 (DS Table 43) */
    TEST_ASSERT_EQUAL_UINT8(127u, l9963e_conv_bal_time_code(100000u, true));
    TEST_ASSERT_EQUAL_UINT8(15u, l9963e_conv_bal_time_code(7680u, false)); /* 2:8:0 */
    TEST_ASSERT_EQUAL_UINT32(65024u, l9963e_conv_bal_time_s(127u, false)); /* 18:3:44 */
    TEST_ASSERT_EQUAL_UINT32(508u, l9963e_conv_bal_time_s(127u, true));    /* 0:8:28 */
}

static void test_adc_timing_tables(void)
{
    TEST_ASSERT_EQUAL_UINT32(380u, l9963e_conv_data_ready_us(0u));
    TEST_ASSERT_EQUAL_UINT32(163400u, l9963e_conv_data_ready_us(7u));
    TEST_ASSERT_EQUAL_UINT32(760u, l9963e_conv_sample_min_us(0u));
    TEST_ASSERT_EQUAL_UINT32(326800u, l9963e_conv_sample_min_us(7u));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_measurement_resolutions);
    RUN_TEST(test_current_twos_complement);
    RUN_TEST(test_chip_temperature);
    RUN_TEST(test_coulomb_counter);
    RUN_TEST(test_cell_thresholds);
    RUN_TEST(test_stack_thresholds);
    RUN_TEST(test_gpio_thresholds);
    RUN_TEST(test_overcurrent_thresholds);
    RUN_TEST(test_balancing_time);
    RUN_TEST(test_adc_timing_tables);
    return UNITY_END();
}
