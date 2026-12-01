/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Simulator tests: link layer (transactions, strategies, timing, error recovery),
 * register access and bursts.
 */
#include <string.h>

#include "sim_fixture.h"

void setUp(void) {}
void tearDown(void) {}

/* read DEV_GEN_CFG of every device: chip ID must match */
static void read_ids(uint8_t n)
{
    uint32_t v[31];
    uint8_t d;
    l9963e_txn_t t;
    l9963e_txn_begin(&g_h, &t);
    for (d = 1; d <= n; d++) {
        l9963e_txn_read(&t, d, L9963E_REG_DEV_GEN_CFG, &v[d - 1]);
    }
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_txn_run(&t));
    for (d = 1; d <= n; d++) {
        TEST_ASSERT_EQUAL_UINT32(d, L9963E_FIELD_GET(v[d - 1], L9963E_DEV_GEN_CFG_CHIP_ID));
    }
}

/* ---- strategies ------------------------------------------------------------------ */

static void test_pipelined_txen_needs_n_plus_1_frames(void)
{
    fx_setup(4, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    TEST_ASSERT_EQUAL(L9963E_LINK_PIPELINED, l9963e_link_mode(&g_h));
    read_ids(4);
    TEST_ASSERT_EQUAL_UINT32(5u, g_sim.frames);   /* 4 commands + 1 TXEN=0 fetch */
    TEST_ASSERT_EQUAL_UINT32(4u, g_sim.commands); /* nothing sent twice */
    TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
    TEST_ASSERT_TRUE((g_sim.rc_seen[0] > 0u) && (g_sim.rc_seen[1] > 0u)); /* rolling counter toggles */
}

static void test_pipelined_without_txen_uses_one_dummy_frame(void)
{
    fx_setup(3, L9963E_PHY_L9963T, false, false);
    fx_addressed(L9963E_ISO_FAST);
    read_ids(3);
    TEST_ASSERT_EQUAL_UINT32(4u, g_sim.frames);   /* 3 commands + 1 CRC-invalid dummy */
    TEST_ASSERT_EQUAL_UINT32(3u, g_sim.commands); /* the dummy is not a command */
    read_ids(3);
    TEST_ASSERT_EQUAL_UINT32(0u, g_h.stats.retries);
    TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
}

static void test_bne_mode_is_event_driven_and_faster(void)
{
    uint32_t t_pipe, t_bne;
    fx_setup(10, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    t_pipe = g_sim.now_us;
    read_ids(10);
    t_pipe = g_sim.now_us - t_pipe;

    fx_setup(10, L9963E_PHY_L9963T, true, true);
    fx_addressed(L9963E_ISO_SLOW);
    TEST_ASSERT_EQUAL(L9963E_LINK_BNE, l9963e_link_mode(&g_h));
    t_bne = g_sim.now_us;
    read_ids(10);
    t_bne = g_sim.now_us - t_bne;
    TEST_ASSERT_EQUAL_UINT32(10u, g_sim.commands);
    TEST_ASSERT_EQUAL_UINT32(20u, g_sim.frames); /* command + fetch per read */
    TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
    TEST_ASSERT_TRUE_MESSAGE(t_bne < t_pipe, "BNE should beat the worst-case inter-frame wait");
}

static void test_direct_spi_master_unit(void)
{
    fx_setup(3, L9963E_PHY_DIRECT_SPI, false, false);
    fx_addressed(L9963E_ISO_SLOW);
    read_ids(3);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_write(&g_h, 0u, L9963E_REG_VCELL_THRESH_UV_OV, 0xB466u));
    TEST_ASSERT_EQUAL_HEX32(0xB466u, *l9963e_sim_reg(&g_sim, 3u, L9963E_REG_VCELL_THRESH_UV_OV));
    TEST_ASSERT_EQUAL_UINT32(0u, g_h.stats.retries);
}

/* ---- inter-frame timing -------------------------------------------------------- */

static void test_respects_inter_frame_delay_at_every_size(void)
{
    uint8_t n;
    for (n = 1u; n <= 31u; n += 6u) {
        fx_setup(n, L9963E_PHY_L9963T, true, false);
        fx_addressed(L9963E_ISO_FAST);
        read_ids(n);
        TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
    }
}

static void test_too_short_override_is_detected(void)
{
    fx_setup(8, L9963E_PHY_L9963T, true, false);
    g_cfg.timing.inter_frame_us = 5u; /* far below equation (20) */
    g_cfg.timing.retries = 0u;
    fx_addressed(L9963E_ISO_SLOW);
    {
        uint32_t v[8];
        uint8_t d;
        l9963e_txn_t t;
        l9963e_txn_begin(&g_h, &t);
        for (d = 1; d <= 8; d++) {
            l9963e_txn_read(&t, d, L9963E_REG_DEV_GEN_CFG, &v[d - 1]);
        }
        TEST_ASSERT_NOT_EQUAL(L9963E_OK, l9963e_txn_run(&t));
    }
    TEST_ASSERT_TRUE(g_sim.gap_violations > 0u);
}

static void test_wait_is_only_the_remaining_gap(void)
{
    uint32_t before, back_to_back, after_idle;
    /* direct SPI: the trailing NOP leaves a command "in flight": an immediate
     * next transaction has to wait for it, one after idle time does not */
    fx_setup(2, L9963E_PHY_DIRECT_SPI, false, false);
    fx_addressed(L9963E_ISO_SLOW);
    read_ids(2);
    before = g_sim.now_us;
    read_ids(2); /* immediately again: first command has to wait the full gap */
    back_to_back = g_sim.now_us - before;
    l9963e_sim_advance(&g_sim, 10000u); /* application worked 10 ms meanwhile */
    before = g_sim.now_us;
    read_ids(2);
    after_idle = g_sim.now_us - before;
    /* the idle time already covered the first gap: one gap less */
    TEST_ASSERT_UINT32_WITHIN(g_h.timing.inter_frame_us / 10u, back_to_back - g_h.timing.inter_frame_us, after_idle);
}

/* ---- error recovery ----------------------------------------------------------- */

static void test_corrupted_answer_is_retried(void)
{
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    g_sim.inject_corrupt = 1u;
    read_ids(3);
    TEST_ASSERT_EQUAL_UINT32(1u, g_h.stats.crc);
    TEST_ASSERT_EQUAL_UINT32(1u, g_h.stats.retries);
}

static void test_dropped_answer_is_retried(void)
{
    fx_setup(3, L9963E_PHY_L9963T, false, false);
    fx_addressed(L9963E_ISO_SLOW);
    g_sim.inject_drop = 1u;
    read_ids(3);
    TEST_ASSERT_TRUE(g_h.stats.retries >= 1u);
}

static void test_stale_queue_after_mcu_reset_is_resynchronised(void)
{
    uint8_t txen;
    for (txen = 0u; txen < 2u; txen++) {
        fx_setup(4, L9963E_PHY_L9963T, txen != 0u, false);
        fx_addressed(L9963E_ISO_SLOW);
        g_sim.inject_stale = 3u;
        read_ids(4);
        TEST_ASSERT_TRUE(g_h.stats.resyncs >= 1u);
    }
}

static void test_rolling_counter_detects_repeated_answers(void)
{
    uint32_t v = 0;
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_cfg.timing.retries = 0u;
    fx_addressed(L9963E_ISO_SLOW);
    g_sim.rc_broken = true; /* device keeps answering with rc = 0 */
    TEST_ASSERT_EQUAL(L9963E_ERR_ECHO, l9963e_reg_read(&g_h, 1u, L9963E_REG_DEV_GEN_CFG, &v));
    TEST_ASSERT_TRUE(g_h.stats.rolling >= 1u);
    g_h.cfg.chain.rolling_counter = false; /* can be switched off */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_read(&g_h, 1u, L9963E_REG_DEV_GEN_CFG, &v));
}

static void test_failure_reports_device_and_register(void)
{
    uint32_t v = 0;
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_cfg.timing.retries = 1u;
    fx_addressed(L9963E_ISO_SLOW);
    g_sim.inject_drop = 10u;
    TEST_ASSERT_NOT_EQUAL(L9963E_OK, l9963e_reg_read(&g_h, 2u, L9963E_REG_VCELL3, &v));
    TEST_ASSERT_EQUAL_UINT8(2u, l9963e_last_error(&g_h).dev);
    TEST_ASSERT_EQUAL_UINT8(L9963E_REG_VCELL3, l9963e_last_error(&g_h).addr);
}

static void test_gsw_fault_is_reported_but_read_succeeds(void)
{
    uint32_t v = 0;
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    g_sim.dev[1].gsw_fault = true;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_read(&g_h, 2u, L9963E_REG_DEV_GEN_CFG, &v));
    TEST_ASSERT_EQUAL_HEX32(0x2u, l9963e_gsw_faults(&g_h));
}

/* ---- register layer --------------------------------------------------------------- */

static void test_write_is_verified_and_shadowed(void)
{
    uint32_t sh = 0;
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_write(&g_h, 2u, L9963E_REG_VBATT_SUM_TH, 0xC020u));
    TEST_ASSERT_TRUE(l9963e_shadow_get(&g_h, 2u, L9963E_REG_VBATT_SUM_TH, &sh));
    TEST_ASSERT_EQUAL_HEX32(0xC020u, sh);
    TEST_ASSERT_FALSE(l9963e_shadow_get(&g_h, 1u, L9963E_REG_VBATT_SUM_TH, &sh));
}

static void test_read_only_bits_are_refused(void)
{
    fx_setup(1, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    /* TimedBalTimer is read-only (the AMS used to write it) */
    TEST_ASSERT_EQUAL(L9963E_ERR_ACCESS, l9963e_reg_write(&g_h, 1u, L9963E_REG_BAL_1, 0x7Fu));
    TEST_ASSERT_EQUAL(L9963E_ERR_ACCESS, l9963e_reg_write(&g_h, 1u, L9963E_REG_VCELL1, 1u));
}

static void test_update_uses_shadow_without_read(void)
{
    uint32_t cmds;
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_write(&g_h, 0u, L9963E_REG_FASTCH_BALUV, 0x30000u));
    cmds = g_sim.commands;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_update(&g_h, 0u, L9963E_REG_FASTCH_BALUV, 0xFFu, 0x22u));
    TEST_ASSERT_EQUAL_UINT32(cmds + 1u, g_sim.commands); /* exactly one broadcast, no reads */
    TEST_ASSERT_EQUAL_HEX32(0x30022u, *l9963e_sim_reg(&g_sim, 3u, L9963E_REG_FASTCH_BALUV));
    /* per device: shadow unknown -> one read + one write (VCELLS_EN resets to 0, DS p.111) */
    *l9963e_sim_reg(&g_sim, 2u, L9963E_REG_VCELLS_EN) = 0x3FFFu;
    cmds = g_sim.commands;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_update(&g_h, 2u, L9963E_REG_VCELLS_EN, 0x1u, 0x0u));
    TEST_ASSERT_EQUAL_UINT32(cmds + 2u, g_sim.commands);
    TEST_ASSERT_EQUAL_HEX32(0x3FFEu, *l9963e_sim_reg(&g_sim, 2u, L9963E_REG_VCELLS_EN));
}

static void test_update_all_devices_with_different_values(void)
{
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_write(&g_h, 1u, L9963E_REG_VCELLS_EN, 0x00FFu));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_write(&g_h, 2u, L9963E_REG_VCELLS_EN, 0x3F00u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_write(&g_h, 3u, L9963E_REG_VCELLS_EN, 0x3FFFu));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_update(&g_h, 0u, L9963E_REG_VCELLS_EN, 0x2000u, 0x0u));
    TEST_ASSERT_EQUAL_HEX32(0x00FFu, *l9963e_sim_reg(&g_sim, 1u, L9963E_REG_VCELLS_EN));
    TEST_ASSERT_EQUAL_HEX32(0x1F00u, *l9963e_sim_reg(&g_sim, 2u, L9963E_REG_VCELLS_EN));
    TEST_ASSERT_EQUAL_HEX32(0x1FFFu, *l9963e_sim_reg(&g_sim, 3u, L9963E_REG_VCELLS_EN));
}

static void test_shadow_verify_detects_unexpected_reset(void)
{
    uint8_t dev = 0, addr = 0;
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_write(&g_h, 0u, L9963E_REG_VBATT_SUM_TH, 0x1234u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_shadow_verify(&g_h, &dev, &addr));
    *l9963e_sim_reg(&g_sim, 2u, L9963E_REG_VBATT_SUM_TH) = 0u; /* device lost its configuration */
    TEST_ASSERT_EQUAL(L9963E_ERR_READBACK, l9963e_shadow_verify(&g_h, &dev, &addr));
    TEST_ASSERT_EQUAL_UINT8(2u, dev);
    TEST_ASSERT_EQUAL_UINT8(L9963E_REG_VBATT_SUM_TH, addr);
}

static void test_parameter_checks(void)
{
    uint32_t v;
    uint8_t a[2] = { 1u, 0x99u };
    uint32_t vals[2];
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_reg_read(&g_h, 0u, 1u, &v));   /* broadcast read */
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_reg_read(&g_h, 3u, 1u, &v));   /* no device 3 */
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_reg_read(&g_h, 1u, 0x5Du, &v));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_reg_read_multi(&g_h, 1u, a, vals, 2u));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_reg_write(&g_h, 4u, 1u, 0u));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_burst_read(&g_h, 1u, 0x79u, vals));
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_init(&g_h, NULL, &g_cfg));
}

static void test_transaction_overflow(void)
{
    l9963e_txn_t t;
    uint8_t i;
    uint32_t v;
    fx_setup(1, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_SLOW);
    l9963e_txn_begin(&g_h, &t);
    for (i = 0; i < L9963E_TXN_MAX_OPS + 1u; i++) {
        l9963e_txn_read(&t, 1u, 1u, &v);
    }
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_txn_run(&t));
}

/* ---- bursts ----------------------------------------------------------------------- */

static void test_burst_0x78_matches_registers(void)
{
    uint32_t fr[18];
    uint8_t txen;
    for (txen = 0u; txen < 3u; txen++) {
        fx_setup(3, (txen == 2u) ? L9963E_PHY_DIRECT_SPI : L9963E_PHY_L9963T, txen == 1u, false);
        fx_addressed(L9963E_ISO_FAST);
        *l9963e_sim_reg(&g_sim, 2u, L9963E_REG_VCELL5) = 0x1ABCDu;
        *l9963e_sim_reg(&g_sim, 2u, L9963E_REG_VCELLS_EN) = 0x3FFFu;
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_burst_read(&g_h, 2u, L9963E_BURST_CMD_0X78, fr));
        TEST_ASSERT_EQUAL_HEX32(0x3ABCDu, fr[4]); /* VCELL5_EN | d_rdy | code */
        TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
        /* data-ready is cleared by the burst */
        TEST_ASSERT_EQUAL_HEX32(0x0ABCDu, *l9963e_sim_reg(&g_sim, 2u, L9963E_REG_VCELL5));
        read_ids(3); /* link still in sync afterwards */
    }
}

static void test_missing_burst_frame_is_detected_and_retried(void)
{
    uint32_t fr[18];
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    fx_addressed(L9963E_ISO_FAST);
    g_sim.inject_burst_drop_index = 5u;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_burst_read(&g_h, 1u, L9963E_BURST_CMD_0X78, fr));
    TEST_ASSERT_TRUE(g_h.stats.burst >= 1u);
    TEST_ASSERT_TRUE(g_h.stats.retries >= 1u);
}

static void test_burst_bne_mode(void)
{
    uint32_t fr[18];
    fx_setup(5, L9963E_PHY_L9963T, true, true);
    fx_addressed(L9963E_ISO_SLOW);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_burst_read(&g_h, 5u, L9963E_BURST_CMD_0X7B, fr));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_burst_read(&g_h, 1u, L9963E_BURST_CMD_0X7A, fr));
    read_ids(5);
}

/* ---- frequency switching ------------------------------------------------------------ */

static void test_link_frequency_mismatch_breaks_communication(void)
{
    uint32_t v;
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_cfg.timing.retries = 0u;
    fx_addressed(L9963E_ISO_FAST);
    l9963e_link_set_freq(&g_h, L9963E_ISO_SLOW); /* MCU side slow, chain fast */
    TEST_ASSERT_NOT_EQUAL(L9963E_OK, l9963e_reg_read(&g_h, 1u, L9963E_REG_DEV_GEN_CFG, &v));
}

/* ---- review findings: pin setup, coarse time base, rolling counter, init, late bursts ---- */

static void test_txen_setup_time_before_chip_select(void)
{
    uint8_t i;
    fx_setup(3, L9963E_PHY_L9963T, true, false);
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    for (i = 0u; i < 20u; i++) {
        read_ids(3);
    }
    TEST_ASSERT_EQUAL_UINT32(0u, g_sim.pin_setup_violations);
}

static void test_slower_pin_needs_longer_setup_setting(void)
{
    /* GPIO path of the board needs 5 us: with the 2 us default the L9963T sees the old
     * TXEN level and the communication breaks; the port setting fixes it */
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_sim.pin_setup_ns = 5000u;
    fx_init();
    (void)l9963e_chain_start_blocking(&g_h);
    TEST_ASSERT_TRUE(g_sim.pin_setup_violations > 0u);

    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_sim.pin_setup_ns = 5000u;
    g_sim.port.caps.pin_setup_ns = 6000u;
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    read_ids(2);
    TEST_ASSERT_EQUAL_UINT32(0u, g_sim.pin_setup_violations);
}

static void test_coarse_time_base_keeps_the_inter_frame_gap(void)
{
    uint8_t i;
    fx_setup(1, L9963E_PHY_L9963T, true, false);
    g_cfg.chain.iso_freq = L9963E_ISO_FAST;
    g_sim.time_res_us = 20u;           /* like the AMS: 50 kHz system timer */
    g_sim.port.caps.time_res_us = 20u; /* the port tells the library */
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    for (i = 0u; i < 30u; i++) {
        read_ids(1);
    }
    TEST_ASSERT_EQUAL_UINT32(0u, g_sim.gap_violations);
    TEST_ASSERT_TRUE(g_sim.min_cmd_gap_us >= l9963e_get_timing(&g_h)->inter_frame_us);
}

static void test_coarse_time_base_keeps_twakeup(void)
{
    /* review R3: with a 20 us time base the wake-up wait must still last TWAKEUP in real
     * time before the addressing broadcast (DS 4.1.4); every phase of the timer is tried */
    uint32_t phase;
    for (phase = 0u; phase < 20u; phase++) {
        fx_setup(3, L9963E_PHY_L9963T, true, false);
        g_sim.now_us += phase;
        g_sim.time_res_us = 20u;
        g_sim.port.caps.time_res_us = 20u;
        fx_init();
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
        TEST_ASSERT_EQUAL_UINT32(0u, g_sim.bcast_while_waking);
    }
}

static void test_rolling_counter_is_verified_on_mirroring_devices(void)
{
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    TEST_ASSERT_TRUE(g_h.rc_verified);
    TEST_ASSERT_TRUE(l9963e_get_config(&g_h)->chain.rolling_counter);
}

static void test_rolling_counter_check_switches_off_if_never_mirrored(void)
{
    /* devices that do not mirror bit 24 at all: the start-up still succeeds, the
     * check is disabled with a warning instead of failing every answer */
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_sim.rc_broken = true;
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    TEST_ASSERT_FALSE(l9963e_get_config(&g_h)->chain.rolling_counter);
    TEST_ASSERT_TRUE(g_h.stats.rolling >= 4u);
    TEST_ASSERT_EQUAL_UINT32(1u, g_h.stats.rc_disabled);
    read_ids(2);
}

static void test_scattered_stale_answers_keep_the_rolling_counter_check(void)
{
    /* review R2: single stale answers between mirrored ones are what the check is for;
     * they must not switch it off, even before it was verified (never 8 good in a row here) */
    uint32_t v = 0;
    uint8_t i;
    uint8_t k;
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_cfg.timing.retries = 0u;
    fx_addressed(L9963E_ISO_SLOW);
    for (i = 0u; i < 6u; i++) {
        for (k = 0u; k < 3u; k++) {
            TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_read(&g_h, 1u, L9963E_REG_DEV_GEN_CFG, &v));
        }
        /* one answer with the wrong counter (the simulator answers bit 24 = 0; the
         * library alternates it, so the next odd command is the one that misses) */
        g_sim.rc_broken = true;
        while (l9963e_reg_read(&g_h, 1u, L9963E_REG_DEV_GEN_CFG, &v) == L9963E_OK) {
        }
        g_sim.rc_broken = false;
    }
    TEST_ASSERT_FALSE(g_h.rc_verified);
    TEST_ASSERT_TRUE(l9963e_get_config(&g_h)->chain.rolling_counter);
    TEST_ASSERT_EQUAL_UINT32(0u, g_h.stats.rc_disabled);
    TEST_ASSERT_EQUAL_UINT32(6u, g_h.stats.rolling);
}

static void test_config_update_keeps_a_disabled_rolling_counter_off(void)
{
    /* review R2: a new configuration (rolling_counter = true) cannot make the hardware mirror it */
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_sim.rc_broken = true;
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    TEST_ASSERT_EQUAL_UINT32(1u, g_h.stats.rc_disabled);
    g_cfg.chain.rolling_counter = true;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_update(&g_h, &g_cfg));
    TEST_ASSERT_FALSE(l9963e_get_config(&g_h)->chain.rolling_counter);
    read_ids(2);
}

static void test_init_drives_txen_and_isofreq(void)
{
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    g_sim.x[0].txen = false; /* left low by a previous handle */
    g_sim.x[0].isofreq_pin = true;
    fx_init();
    TEST_ASSERT_TRUE(g_sim.x[0].txen);
    TEST_ASSERT_FALSE(g_sim.x[0].isofreq_pin);
}

static void test_late_burst_frames_are_read_again(void)
{
    uint32_t fr[18];
    uint8_t txen;
    for (txen = 0u; txen < 2u; txen++) {
        fx_setup(4, L9963E_PHY_L9963T, txen == 1u, false);
        g_cfg.timing.burst_wait_us = 20u; /* far too short: the answer frames are still on their way */
        g_cfg.timing.retries = 0u;
        fx_addressed(L9963E_ISO_SLOW);
        *l9963e_sim_reg(&g_sim, 4u, L9963E_REG_VCELL5) = 0x1ABCDu;
        *l9963e_sim_reg(&g_sim, 4u, L9963E_REG_VCELLS_EN) = 0x3FFFu;
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_burst_read(&g_h, 4u, L9963E_BURST_CMD_0X78, fr));
        TEST_ASSERT_EQUAL_HEX32(0x3ABCDu, fr[4]);
        TEST_ASSERT_EQUAL_UINT32(0u, g_h.stats.burst);
        read_ids(4);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_pipelined_txen_needs_n_plus_1_frames);
    RUN_TEST(test_pipelined_without_txen_uses_one_dummy_frame);
    RUN_TEST(test_bne_mode_is_event_driven_and_faster);
    RUN_TEST(test_direct_spi_master_unit);
    RUN_TEST(test_respects_inter_frame_delay_at_every_size);
    RUN_TEST(test_too_short_override_is_detected);
    RUN_TEST(test_wait_is_only_the_remaining_gap);
    RUN_TEST(test_corrupted_answer_is_retried);
    RUN_TEST(test_dropped_answer_is_retried);
    RUN_TEST(test_stale_queue_after_mcu_reset_is_resynchronised);
    RUN_TEST(test_rolling_counter_detects_repeated_answers);
    RUN_TEST(test_failure_reports_device_and_register);
    RUN_TEST(test_gsw_fault_is_reported_but_read_succeeds);
    RUN_TEST(test_write_is_verified_and_shadowed);
    RUN_TEST(test_read_only_bits_are_refused);
    RUN_TEST(test_update_uses_shadow_without_read);
    RUN_TEST(test_update_all_devices_with_different_values);
    RUN_TEST(test_shadow_verify_detects_unexpected_reset);
    RUN_TEST(test_parameter_checks);
    RUN_TEST(test_transaction_overflow);
    RUN_TEST(test_burst_0x78_matches_registers);
    RUN_TEST(test_missing_burst_frame_is_detected_and_retried);
    RUN_TEST(test_burst_bne_mode);
    RUN_TEST(test_link_frequency_mismatch_breaks_communication);
    RUN_TEST(test_txen_setup_time_before_chip_select);
    RUN_TEST(test_slower_pin_needs_longer_setup_setting);
    RUN_TEST(test_coarse_time_base_keeps_the_inter_frame_gap);
    RUN_TEST(test_coarse_time_base_keeps_twakeup);
    RUN_TEST(test_rolling_counter_is_verified_on_mirroring_devices);
    RUN_TEST(test_rolling_counter_check_switches_off_if_never_mirrored);
    RUN_TEST(test_scattered_stale_answers_keep_the_rolling_counter_check);
    RUN_TEST(test_config_update_keeps_a_disabled_rolling_counter_off);
    RUN_TEST(test_init_drives_txen_and_isofreq);
    RUN_TEST(test_late_burst_frames_are_read_again);
    return UNITY_END();
}
