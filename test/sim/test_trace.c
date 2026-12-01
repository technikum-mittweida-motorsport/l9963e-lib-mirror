/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Trace record & replay: a recorded session must replay to the same frames and results,
 * and any deviation of the library must be reported.
 */
#include <string.h>

#include "l9963e_trace.h"
#include "sim_fixture.h"

static char s_trace[1u << 20];
static size_t s_len;

static void sink(void *user, const char *line)
{
    const size_t n = strlen(line);
    (void)user;
    TEST_ASSERT_TRUE(s_len + n + 1u < sizeof(s_trace));
    memcpy(&s_trace[s_len], line, n);
    s_len += n;
    s_trace[s_len++] = '\n';
}

void setUp(void) { s_len = 0u; }
void tearDown(void) {}

/* the "application": start, convert, read cells of every device, balance one cell */
static l9963e_status_t session(const l9963e_port_t *port, const l9963e_config_t *cfg, l9963e_cells_t cells[2])
{
    static l9963e_t h;
    l9963e_status_t st = l9963e_init(&h, port, cfg);
    uint8_t d;
    if (st == L9963E_OK) {
        st = l9963e_chain_start_blocking(&h);
    }
    if (st == L9963E_OK) {
        st = l9963e_meas_start(&h, 0u, NULL);
    }
    if (st == L9963E_OK) {
        st = l9963e_meas_wait(&h, 0u);
    }
    for (d = 1u; (d <= 2u) && (st == L9963E_OK); d++) {
        st = l9963e_meas_read_cells(&h, d, &cells[d - 1u]);
    }
    if (st == L9963E_OK) {
        st = l9963e_bal_balance(&h, 2u, 0x0001u);
    }
    return st;
}

static void record(bool txen, bool bne)
{
    static l9963e_trace_rec_t rec;
    l9963e_cells_t cells[2];
    fx_setup(2, L9963E_PHY_L9963T, txen, bne);
    l9963e_sim_set_cell_mv(&g_sim, 1u, 1u, 3333u);
    l9963e_sim_set_cell_mv(&g_sim, 2u, 14u, 4111u);
    l9963e_trace_rec_init(&rec, l9963e_sim_port(&g_sim), sink, NULL);
    TEST_ASSERT_EQUAL(L9963E_OK, session(l9963e_trace_rec_port(&rec), &g_cfg, cells));
    TEST_ASSERT_UINT32_WITHIN(100u, 3333000u, cells[0].uv[0]);
    TEST_ASSERT_GREATER_THAN_UINT32(50u, rec.events);
}

static void test_replay_reproduces_the_session(void)
{
    static l9963e_trace_replay_t rp;
    l9963e_cells_t cells[2];
    record(true, false);
    TEST_ASSERT_EQUAL(0, strncmp(s_trace, "# l9963e trace v1\nC 0 1 0 ", 26u)); /* L9963T, TXEN, no BNE */

    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_trace_replay_init(&rp, s_trace, s_len));
    TEST_ASSERT_EQUAL(L9963E_OK, session(l9963e_trace_replay_port(&rp), &g_cfg, cells));
    TEST_ASSERT_TRUE_MESSAGE(l9963e_trace_replay_complete(&rp), rp.error);
    TEST_ASSERT_UINT32_WITHIN(100u, 3333000u, cells[0].uv[0]);
    TEST_ASSERT_UINT32_WITHIN(100u, 4111000u, cells[1].uv[13]);
}

static void test_replay_with_bne_pin_reads(void)
{
    static l9963e_trace_replay_t rp;
    l9963e_cells_t cells[2];
    record(true, true);
    TEST_ASSERT_NOT_NULL(strstr(s_trace, "\nR 4 1\n")); /* BNE (pin 4) samples are recorded */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_trace_replay_init(&rp, s_trace, s_len));
    TEST_ASSERT_EQUAL(L9963E_OK, session(l9963e_trace_replay_port(&rp), &g_cfg, cells));
    TEST_ASSERT_TRUE_MESSAGE(l9963e_trace_replay_complete(&rp), rp.error);
}

static void test_changed_library_behaviour_is_detected(void)
{
    static l9963e_trace_replay_t rp;
    l9963e_cells_t cells[2];
    l9963e_config_t other;
    record(true, false);
    other = g_cfg;
    other.vcell.ov_mv = 4000u; /* different configuration -> different frames */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_trace_replay_init(&rp, s_trace, s_len));
    TEST_ASSERT_NOT_EQUAL(L9963E_OK, session(l9963e_trace_replay_port(&rp), &other, cells));
    TEST_ASSERT_TRUE(rp.failed);
    TEST_ASSERT_NOT_NULL(strstr(rp.error, "different frame"));
    TEST_ASSERT_FALSE(l9963e_trace_replay_complete(&rp));
}

static void test_truncated_trace_and_bad_header(void)
{
    static l9963e_trace_replay_t rp;
    l9963e_cells_t cells[2];
    record(true, false);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_trace_replay_init(&rp, s_trace, s_len / 2u));
    TEST_ASSERT_NOT_EQUAL(L9963E_OK, session(l9963e_trace_replay_port(&rp), &g_cfg, cells));
    TEST_ASSERT_NOT_NULL(strstr(rp.error, "trace ended"));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_trace_replay_init(&rp, "hello world, not a trace", 24u));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_replay_reproduces_the_session);
    RUN_TEST(test_replay_with_bne_pin_reads);
    RUN_TEST(test_changed_library_behaviour_is_detected);
    RUN_TEST(test_truncated_trace_and_bad_header);
    return UNITY_END();
}
