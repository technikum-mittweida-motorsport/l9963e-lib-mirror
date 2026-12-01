/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Unit tests: frame encoding/decoding, CRC6 and answer validation.
 * Expected values come from the independent Python model (golden_vectors.h)
 * and from the datasheet (special frames, DS Table 30).
 */
#include <string.h>

#include "unity.h"
#include "l9963e/l9963e_frame.h"
#include "golden_vectors.h"

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

void setUp(void) {}
void tearDown(void) {}

static void make_answer(uint8_t f[5], uint8_t dev, uint8_t addr, uint32_t data, uint8_t gsw)
{
    l9963e_frame_fields_t x = { false, false, dev, addr, gsw, data, 0u };
    l9963e_frame_encode(&x, f);
}

/* ---- CRC ---------------------------------------------------------------- */

static void test_crc_matches_reference_model(void)
{
    size_t i;
    for (i = 0; i < ARRAY_LEN(golden_crc); i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(golden_crc[i].crc, l9963e_crc6(golden_crc[i].frame), "golden CRC");
    }
}

static void test_crc_ignores_crc_field(void)
{
    uint8_t f[5] = { 0x12u, 0x34u, 0x56u, 0x78u, 0x80u };
    const uint8_t c = l9963e_crc6(f);
    f[4] = (uint8_t)(f[4] | 0x3Fu);
    TEST_ASSERT_EQUAL_HEX8(c, l9963e_crc6(f));
}

static void test_special_frames_have_valid_crc_and_are_classified(void)
{
    static const uint8_t def[5] = { 0x00u, 0x00u, 0x00u, 0x00u, 0x16u };
    static const uint8_t nexp[5] = { 0xC1u, 0xFCu, 0xFFu, 0xFCu, 0x6Cu };
    static const uint8_t tmo[5] = { 0xC1u, 0xFCu, 0xFFu, 0xFCu, 0x87u };
    static const uint8_t busy[5] = { 0xC1u, 0xFCu, 0xFFu, 0xFCu, 0xDEu };
    static const uint8_t crce[5] = { 0xC1u, 0xFCu, 0xFFu, 0xFDu, 0x08u };
    TEST_ASSERT_TRUE(l9963e_frame_crc_ok(def));
    TEST_ASSERT_TRUE(l9963e_frame_crc_ok(nexp));
    TEST_ASSERT_TRUE(l9963e_frame_crc_ok(tmo));
    TEST_ASSERT_TRUE(l9963e_frame_crc_ok(busy));
    TEST_ASSERT_TRUE(l9963e_frame_crc_ok(crce));
    TEST_ASSERT_EQUAL(L9963E_SPECIAL_DEFAULT, l9963e_frame_special(def));
    TEST_ASSERT_EQUAL(L9963E_SPECIAL_NOT_EXPECTED, l9963e_frame_special(nexp));
    TEST_ASSERT_EQUAL(L9963E_SPECIAL_TIMEOUT, l9963e_frame_special(tmo));
    TEST_ASSERT_EQUAL(L9963E_SPECIAL_BUSY, l9963e_frame_special(busy));
    TEST_ASSERT_EQUAL(L9963E_SPECIAL_CRC_ERROR, l9963e_frame_special(crce));
}

/* ---- encode / decode ------------------------------------------------------ */

static void test_commands_match_reference_model(void)
{
    size_t i;
    uint8_t out[5];
    for (i = 0; i < ARRAY_LEN(golden_cmd); i++) {
        const golden_cmd_t *g = &golden_cmd[i];
        if (g->write) {
            l9963e_frame_cmd_write(out, g->dev, g->addr, g->data);
        } else {
            l9963e_frame_cmd_read(out, g->dev, g->addr);
        }
        TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(g->frame, out, 5, "command frame");
    }
}

static void test_encode_decode_roundtrip_all_field_boundaries(void)
{
    static const uint32_t datas[] = { 0u, 1u, 0x2AAAAu, 0x15555u, 0x3FFFFu, 0x20000u };
    uint8_t dev, addr, gsw, pa, rw;
    size_t d;
    for (pa = 0; pa < 2; pa++) {
        for (rw = 0; rw < 2; rw++) {
            for (dev = 0; dev < 32; dev += 31u) {
                for (addr = 0; addr < 128; addr += 0x3Fu) {
                    for (gsw = 0; gsw < 4; gsw++) {
                        for (d = 0; d < ARRAY_LEN(datas); d++) {
                            l9963e_frame_fields_t in = { pa != 0u, rw != 0u, dev, addr, gsw, datas[d], 0u };
                            l9963e_frame_fields_t out;
                            uint8_t f[5];
                            l9963e_frame_encode(&in, f);
                            TEST_ASSERT_TRUE(l9963e_frame_crc_ok(f));
                            l9963e_frame_decode(f, &out);
                            TEST_ASSERT_EQUAL(in.pa, out.pa);
                            TEST_ASSERT_EQUAL(in.rw_burst, out.rw_burst);
                            TEST_ASSERT_EQUAL_UINT8(in.dev, out.dev);
                            TEST_ASSERT_EQUAL_UINT8(in.addr, out.addr);
                            TEST_ASSERT_EQUAL_UINT8(in.gsw, out.gsw);
                            TEST_ASSERT_EQUAL_HEX32(in.data, out.data);
                        }
                    }
                }
            }
        }
    }
}

static void test_encode_truncates_oversized_fields(void)
{
    l9963e_frame_fields_t in = { true, false, 0xFFu, 0xFFu, 0xFFu, 0xFFFFFFFFuL, 0u };
    l9963e_frame_fields_t out;
    uint8_t f[5];
    l9963e_frame_encode(&in, f);
    l9963e_frame_decode(f, &out);
    TEST_ASSERT_EQUAL_UINT8(0x1Fu, out.dev);
    TEST_ASSERT_EQUAL_UINT8(0x7Fu, out.addr);
    TEST_ASSERT_EQUAL_UINT8(0x3u, out.gsw);
    TEST_ASSERT_EQUAL_HEX32(0x3FFFFu, out.data);
    TEST_ASSERT_FALSE(out.rw_burst);
    TEST_ASSERT_TRUE(out.pa);
}

static void test_read_command_framing(void)
{
    uint8_t f[5], b[5];
    l9963e_frame_cmd_burst(b, 3u, 0x78u);
    l9963e_frame_cmd_read(f, 3u, 0x78u);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(f, b, 5); /* burst command = read frame with command code */
    l9963e_frame_cmd_read(f, 3u, 0x11u);
    TEST_ASSERT_EQUAL_HEX8(0x80u, f[0] & 0x80u); /* PA = 1 */
    TEST_ASSERT_EQUAL_HEX8(0x00u, f[0] & 0x40u); /* R/W = 0 */
    TEST_ASSERT_TRUE(l9963e_frame_crc_ok(f));
    l9963e_frame_cmd_write(f, 3u, 0x11u, 0x1u);
    TEST_ASSERT_EQUAL_HEX8(0x40u, f[0] & 0x40u); /* R/W = 1 */
}

static void test_dummy_frame_is_zero(void)
{
    uint8_t f[5] = { 1, 2, 3, 4, 5 };
    static const uint8_t z[5] = { 0 };
    l9963e_frame_dummy(f);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(z, f, 5);
}

/* ---- validation ------------------------------------------------------------ */

static void test_answer_ok_returns_data_and_gsw(void)
{
    uint8_t f[5];
    uint32_t data = 0;
    uint8_t gsw = 0xFF;
    make_answer(f, 3u, 0x11u, 0x1AB55u, L9963E_GSW_ROLLING);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_frame_check_answer(f, 3u, 0x11u, &data, &gsw));
    TEST_ASSERT_EQUAL_HEX32(0x1AB55u, data);
    TEST_ASSERT_EQUAL_UINT8(L9963E_GSW_ROLLING, gsw);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_frame_check_answer(f, 3u, 0x11u, NULL, NULL));
}

static void test_every_single_bit_flip_is_detected(void)
{
    uint8_t ok[5], f[5];
    int byte, bit;
    make_answer(ok, 3u, 0x11u, 0x1AB55u, 0u);
    for (byte = 0; byte < 5; byte++) {
        for (bit = 0; bit < 8; bit++) {
            memcpy(f, ok, 5);
            f[byte] = (uint8_t)(f[byte] ^ (1u << bit));
            TEST_ASSERT_NOT_EQUAL(L9963E_OK, l9963e_frame_check_answer(f, 3u, 0x11u, NULL, NULL));
            TEST_ASSERT_FALSE(l9963e_frame_crc_ok(f));
        }
    }
}

static void test_echo_mismatch_is_detected(void)
{
    uint8_t f[5];
    make_answer(f, 3u, 0x11u, 0u, 0u);
    TEST_ASSERT_EQUAL(L9963E_ERR_ECHO, l9963e_frame_check_answer(f, 4u, 0x11u, NULL, NULL));
    TEST_ASSERT_EQUAL(L9963E_ERR_ECHO, l9963e_frame_check_answer(f, 3u, 0x12u, NULL, NULL));
    /* answer that looks like a command (PA=1) */
    l9963e_frame_cmd_read(f, 3u, 0x11u);
    TEST_ASSERT_EQUAL(L9963E_ERR_ECHO, l9963e_frame_check_answer(f, 3u, 0x11u, NULL, NULL));
    /* burst frame where a single answer is expected */
    {
        l9963e_frame_fields_t x = { false, true, 3u, 0x11u, 0u, 0u, 0u };
        l9963e_frame_encode(&x, f);
        TEST_ASSERT_EQUAL(L9963E_ERR_ECHO, l9963e_frame_check_answer(f, 3u, 0x11u, NULL, NULL));
    }
}

static void test_gsw_fault_reported_but_data_delivered(void)
{
    uint8_t f[5];
    uint32_t data = 0;
    make_answer(f, 2u, 0x3Cu, 0x123u, L9963E_GSW_FAULT);
    TEST_ASSERT_EQUAL(L9963E_ERR_GSW, l9963e_frame_check_answer(f, 2u, 0x3Cu, &data, NULL));
    TEST_ASSERT_EQUAL_HEX32(0x123u, data);
}

static void test_special_frame_as_answer(void)
{
    static const uint8_t busy[5] = { 0xC1u, 0xFCu, 0xFFu, 0xFCu, 0xDEu };
    TEST_ASSERT_EQUAL(L9963E_ERR_SPECIAL, l9963e_frame_check_answer(busy, 1u, 0x01u, NULL, NULL));
    TEST_ASSERT_EQUAL(L9963E_ERR_SPECIAL, l9963e_frame_check_burst(busy, 1u, 0x78u, 0u, NULL, NULL));
}

static void test_null_frame_is_param_error(void)
{
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_frame_check_answer(NULL, 1u, 1u, NULL, NULL));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_frame_check_broadcast_echo(NULL, 1u, 0u));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_frame_check_burst(NULL, 1u, 0x78u, 0u, NULL, NULL));
}

static void test_broadcast_echo(void)
{
    uint8_t f[5];
    l9963e_frame_fields_t x = { true, true, 0u, 0x01u, 0u, 0x2345u, 0u };
    l9963e_frame_encode(&x, f);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_frame_check_broadcast_echo(f, 0x01u, 0x2345u));
    TEST_ASSERT_EQUAL(L9963E_ERR_READBACK, l9963e_frame_check_broadcast_echo(f, 0x01u, 0x2346u));
    TEST_ASSERT_EQUAL(L9963E_ERR_ECHO, l9963e_frame_check_broadcast_echo(f, 0x02u, 0x2345u));
    x.dev = 1u;
    l9963e_frame_encode(&x, f);
    TEST_ASSERT_EQUAL(L9963E_ERR_ECHO, l9963e_frame_check_broadcast_echo(f, 0x01u, 0x2345u));
    f[2] ^= 1u;
    TEST_ASSERT_EQUAL(L9963E_ERR_CRC, l9963e_frame_check_broadcast_echo(f, 0x01u, 0x2345u));
}

static void test_burst_frame_counts(void)
{
    TEST_ASSERT_EQUAL_UINT8(18u, l9963e_burst_frame_count(0x78u));
    TEST_ASSERT_EQUAL_UINT8(13u, l9963e_burst_frame_count(0x7Au));
    TEST_ASSERT_EQUAL_UINT8(14u, l9963e_burst_frame_count(0x7Bu));
    TEST_ASSERT_EQUAL_UINT8(0u, l9963e_burst_frame_count(0x79u));
    TEST_ASSERT_EQUAL_UINT8(0u, l9963e_burst_frame_count(0x01u));
}

static void make_burst(uint8_t f[5], uint8_t dev, uint8_t addr_field, uint32_t data)
{
    l9963e_frame_fields_t x = { false, true, dev, addr_field, 0u, data, 0u };
    l9963e_frame_encode(&x, f);
}

static void test_burst_frame_indices(void)
{
    uint8_t f[5];
    uint32_t data = 0;
    uint8_t k;
    make_burst(f, 5u, 0x78u, 0x111u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_frame_check_burst(f, 5u, 0x78u, 0u, &data, NULL));
    TEST_ASSERT_EQUAL_HEX32(0x111u, data);
    for (k = 1u; k < 18u; k++) {
        make_burst(f, 5u, (uint8_t)(0x60u | (k + 1u)), k);
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_frame_check_burst(f, 5u, 0x78u, k, &data, NULL));
        TEST_ASSERT_EQUAL_UINT32(k, data);
        /* the same frame at the wrong position (missing frame -> shifted) */
        TEST_ASSERT_EQUAL(L9963E_ERR_BURST, l9963e_frame_check_burst(f, 5u, 0x78u, (uint8_t)(k - 1u), NULL, NULL));
    }
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_frame_check_burst(f, 5u, 0x78u, 18u, NULL, NULL));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_frame_check_burst(f, 5u, 0x01u, 0u, NULL, NULL));
    /* wrong device / non-burst frame */
    make_burst(f, 4u, 0x78u, 0u);
    TEST_ASSERT_EQUAL(L9963E_ERR_ECHO, l9963e_frame_check_burst(f, 5u, 0x78u, 0u, NULL, NULL));
    make_answer(f, 5u, 0x78u, 0u, 0u);
    TEST_ASSERT_EQUAL(L9963E_ERR_ECHO, l9963e_frame_check_burst(f, 5u, 0x78u, 0u, NULL, NULL));
}

static void test_status_strings(void)
{
    TEST_ASSERT_EQUAL_STRING("OK", l9963e_status_str(L9963E_OK));
    TEST_ASSERT_EQUAL_STRING("ERR_ACCESS", l9963e_status_str(L9963E_ERR_ACCESS));
    TEST_ASSERT_EQUAL_STRING("ERR_UNKNOWN", l9963e_status_str(L9963E_STATUS_COUNT));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc_matches_reference_model);
    RUN_TEST(test_crc_ignores_crc_field);
    RUN_TEST(test_special_frames_have_valid_crc_and_are_classified);
    RUN_TEST(test_commands_match_reference_model);
    RUN_TEST(test_encode_decode_roundtrip_all_field_boundaries);
    RUN_TEST(test_encode_truncates_oversized_fields);
    RUN_TEST(test_read_command_framing);
    RUN_TEST(test_dummy_frame_is_zero);
    RUN_TEST(test_answer_ok_returns_data_and_gsw);
    RUN_TEST(test_every_single_bit_flip_is_detected);
    RUN_TEST(test_echo_mismatch_is_detected);
    RUN_TEST(test_gsw_fault_reported_but_data_delivered);
    RUN_TEST(test_special_frame_as_answer);
    RUN_TEST(test_null_frame_is_param_error);
    RUN_TEST(test_broadcast_echo);
    RUN_TEST(test_burst_frame_counts);
    RUN_TEST(test_burst_frame_indices);
    RUN_TEST(test_status_strings);
    return UNITY_END();
}
