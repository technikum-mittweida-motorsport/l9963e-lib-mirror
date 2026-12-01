/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Unit tests: timing model (DS13636 §6.11.5, equation 20).
 */
#include "unity.h"
#include "l9963e/l9963e_timing.h"
#include "golden_vectors.h"

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

void setUp(void) {}
void tearDown(void) {}

static l9963e_timing_input_t input(uint8_t n, l9963e_iso_freq_t f, uint16_t cm, uint16_t eps, uint16_t safety)
{
    l9963e_timing_input_t in;
    in.n_devices = n;
    in.iso_freq = f;
    in.wire_length_cm = cm;
    in.eps_r_x100 = eps;
    in.safety_permille = safety;
    return in;
}

/* C uses integer sqrt (floor, 1e-5 resolution) and integer ns/us ceiling: allow 1 LSB */
static void test_matches_reference_model(void)
{
    size_t i;
    for (i = 0; i < ARRAY_LEN(golden_timing); i++) {
        const golden_timing_t *g = &golden_timing[i];
        const l9963e_iso_freq_t f = g->fast ? L9963E_ISO_FAST : L9963E_ISO_SLOW;
        l9963e_timing_input_t in = input(g->n, f, g->len_cm, g->eps_x100, 0u);
        l9963e_timing_t t;
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_timing_compute(&in, &t));
        TEST_ASSERT_UINT32_WITHIN(1u, g->min_ns, t.inter_frame_min_ns);
        TEST_ASSERT_UINT32_WITHIN(1u, g->rec_us, t.inter_frame_us);
        TEST_ASSERT_UINT32_WITHIN(1u, g->min_ns, l9963e_timing_inter_frame_min_ns(g->n, f, g->len_cm, g->eps_x100));
    }
}

/* DS example: 14 devices, 2 m, PE (eps 2.25): 38.25 us fast / 282 us slow, recommended 60 / 425 us.
 * Equation (20) itself gives 39.03 / 283.28 us (see docs/errata.md); require agreement within 3 %. */
static void test_datasheet_example(void)
{
    l9963e_timing_input_t in = input(14u, L9963E_ISO_FAST, 200u, 225u, 0u);
    l9963e_timing_t t;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_timing_compute(&in, &t));
    TEST_ASSERT_UINT32_WITHIN(1150u, 38250u, t.inter_frame_min_ns);
    TEST_ASSERT_UINT32_WITHIN(2u, 60u, t.inter_frame_us);
    TEST_ASSERT_EQUAL_UINT32(400u, t.burst_wait_us);

    in.iso_freq = L9963E_ISO_SLOW;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_timing_compute(&in, &t));
    TEST_ASSERT_UINT32_WITHIN(8460u, 282000u, t.inter_frame_min_ns);
    TEST_ASSERT_UINT32_WITHIN(1u, 425u, t.inter_frame_us);
    TEST_ASSERT_EQUAL_UINT32(3000u, t.burst_wait_us);
}

static void test_exact_values_for_square_permittivity(void)
{
    /* eps 2.25 -> sqrt exactly 1.5: no rounding in T_wire. 14*(10.005+125) + 41*375 = 17265.07 ns
     * -> 2x + 4500 = 39030.14 ns -> ceil 39031 ns */
    TEST_ASSERT_EQUAL_UINT32(39031u, l9963e_timing_inter_frame_min_ns(14u, L9963E_ISO_FAST, 200u, 225u));
    /* single device, no wire: 2*(125 + 15375) + 4500 = 35500 ns */
    TEST_ASSERT_EQUAL_UINT32(35500u, l9963e_timing_inter_frame_min_ns(1u, L9963E_ISO_FAST, 0u, 100u));
    /* slow: 2*(1000 + 123000) + 9000 = 257000 ns */
    TEST_ASSERT_EQUAL_UINT32(257000u, l9963e_timing_inter_frame_min_ns(1u, L9963E_ISO_SLOW, 0u, 100u));
}

static void test_safety_factor(void)
{
    l9963e_timing_input_t in = input(1u, L9963E_ISO_SLOW, 0u, 100u, 1000u);
    l9963e_timing_t t;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_timing_compute(&in, &t));
    TEST_ASSERT_EQUAL_UINT32(257u, t.inter_frame_us); /* x1.0 */
    TEST_ASSERT_EQUAL_UINT32(t.inter_frame_us, t.answer_ready_us);
    in.safety_permille = 2000u;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_timing_compute(&in, &t));
    TEST_ASSERT_EQUAL_UINT32(514u, t.inter_frame_us);
    in.safety_permille = 0u; /* default x1.5 */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_timing_compute(&in, &t));
    TEST_ASSERT_EQUAL_UINT32(386u, t.inter_frame_us); /* 385.5 -> ceil */
}

static void test_monotonic_in_devices_and_length(void)
{
    uint8_t n;
    uint32_t prev = 0u;
    for (n = 1u; n <= 31u; n++) {
        const uint32_t v = l9963e_timing_inter_frame_min_ns(n, L9963E_ISO_FAST, 100u, 400u);
        TEST_ASSERT_TRUE(v > prev);
        prev = v;
    }
    TEST_ASSERT_TRUE(l9963e_timing_inter_frame_min_ns(5u, L9963E_ISO_FAST, 500u, 400u) >
                     l9963e_timing_inter_frame_min_ns(5u, L9963E_ISO_FAST, 100u, 400u));
    TEST_ASSERT_TRUE(l9963e_timing_inter_frame_min_ns(5u, L9963E_ISO_SLOW, 100u, 400u) >
                     l9963e_timing_inter_frame_min_ns(5u, L9963E_ISO_FAST, 100u, 400u));
}

static void test_invalid_input(void)
{
    l9963e_timing_input_t in = input(0u, L9963E_ISO_FAST, 0u, 100u, 0u);
    l9963e_timing_t t;
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_timing_compute(&in, &t));
    in.n_devices = 32u;
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_timing_compute(&in, &t));
    in.n_devices = 1u;
    in.eps_r_x100 = 99u;
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_timing_compute(&in, &t));
    in.eps_r_x100 = 100u;
    in.safety_permille = 999u;
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_timing_compute(&in, &t));
    in.safety_permille = 0u;
    in.iso_freq = (l9963e_iso_freq_t)1;
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_timing_compute(&in, &t));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_timing_compute(NULL, &t));
    in.iso_freq = L9963E_ISO_FAST;
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_timing_compute(&in, NULL));
}

static void test_isqrt(void)
{
    uint64_t x;
    for (x = 0u; x < 70000u; x++) {
        const uint64_t r = l9963e_isqrt64(x);
        TEST_ASSERT_TRUE(r * r <= x);
        TEST_ASSERT_TRUE((r + 1u) * (r + 1u) > x);
    }
    TEST_ASSERT_TRUE(l9963e_isqrt64(0xFFFFFFFFFFFFFFFFuLL) == 0xFFFFFFFFuLL);
    TEST_ASSERT_TRUE(l9963e_isqrt64(65535uLL * 100000000uLL) == 2559980uLL); /* max eps_x100 */
    TEST_ASSERT_TRUE(l9963e_isqrt64(225uLL * 100000000uLL) == 150000uLL);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_matches_reference_model);
    RUN_TEST(test_datasheet_example);
    RUN_TEST(test_exact_values_for_square_permittivity);
    RUN_TEST(test_safety_factor);
    RUN_TEST(test_monotonic_in_devices_and_length);
    RUN_TEST(test_invalid_input);
    RUN_TEST(test_isqrt);
    return UNITY_END();
}
