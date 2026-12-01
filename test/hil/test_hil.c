/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Hardware-in-the-loop tests: the same kind of checks as the simulator tests, but against a
 * real chain. Non-destructive (no NVM write). Steps that software cannot prove ask the
 * operator (hil_confirm). Each test names the row of docs/test-matrix.md it covers.
 *
 * Host: built against the simulator by `make hil-sim` (part of `make test`).
 * Target: see README.md.
 */
#include <stdio.h>

#include "hil.h"
#include "unity.h"

static l9963e_t h;
static l9963e_config_t cfg;

static void configure(void)
{
#if defined(HIL_APP_CONFIG) && HIL_APP_CONFIG
    /* the product's own configuration: the tests prove what really runs */
    hil_app_config(&cfg);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(HIL_N_DEVICES, cfg.chain.n_devices, "hil_app_config: n_devices");
    TEST_ASSERT_EQUAL_HEX16_MESSAGE(HIL_CELL_MASK, cfg.cells.enable_mask, "hil_app_config: cell mask");
    TEST_ASSERT_TRUE_MESSAGE(cfg.adc.vtref != L9963E_VTREF_OFF, "hil_app_config: GPIO tests need VTREF");
#else
    l9963e_config_default(&cfg);
    cfg.chain.n_devices = HIL_N_DEVICES;
    cfg.cells.enable_mask = HIL_CELL_MASK;
    cfg.vcell.ov_mv = HIL_CELL_MAX_MV;
    cfg.vcell.uv_mv = HIL_CELL_MIN_MV;
    cfg.adc.vtref = L9963E_VTREF_ON;
#endif
}

static void say(const char *fmt, unsigned long a, unsigned long b)
{
    char line[120];
    (void)snprintf(line, sizeof(line), fmt, a, b);
    hil_print(line);
}

void setUp(void)
{
    hil_prepare();
    configure();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_init(&h, hil_port(), &cfg));
}

void tearDown(void) {}

static void start_ok(void)
{
    const l9963e_status_t st = l9963e_chain_start_blocking(&h);
    if (st != L9963E_OK) {
        say("start failed, found mask 0x%lx, status %lu", (unsigned long)l9963e_chain_found_mask(&h), (unsigned long)st);
    }
    TEST_ASSERT_EQUAL(L9963E_OK, st);
}

static uint32_t comm_errors(void)
{
    const l9963e_stats_t *s = l9963e_get_stats(&h);
    return s->crc + s->echo + s->special + s->timeout + s->burst + s->readback + s->rolling;
}

/* matrix: chain start, config_apply, chain_found_mask */
static void test_hil_start_finds_every_device(void)
{
    start_ok();
    TEST_ASSERT_EQUAL_HEX32((1u << HIL_N_DEVICES) - 1u, l9963e_chain_found_mask(&h));
}

/* matrix: shadow_verify, reg_read: the configuration in every device equals the shadow copy */
static void test_hil_configuration_read_back(void)
{
    uint8_t dev = 0u;
    uint8_t addr = 0u;
    start_ok();
    TEST_ASSERT_EQUAL_MESSAGE(L9963E_OK, l9963e_shadow_verify(&h, &dev, &addr), "a device differs from the configuration");
}

/* matrix: meas_start/wait, meas_read_cells, burst 0x78 vs. single reads */
static void test_hil_cell_voltages_plausible_and_burst_equals_registers(void)
{
    l9963e_cells_t c;
    uint8_t dev;
    uint8_t i;
    uint32_t errors;
    start_ok();
    errors = comm_errors();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_start(&h, 0u, NULL));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_wait(&h, 0u));
    for (dev = 1u; dev <= HIL_N_DEVICES; dev++) {
        uint64_t sum = 0u;
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_cells(&h, dev, &c));
        for (i = 0u; i < L9963E_CELLS; i++) {
            uint32_t reg = 0u;
            if (((HIL_CELL_MASK >> i) & 1u) == 0u) {
                continue;
            }
            TEST_ASSERT_UINT32_WITHIN((HIL_CELL_MAX_MV - HIL_CELL_MIN_MV) * 500u, (HIL_CELL_MAX_MV + HIL_CELL_MIN_MV) * 500u,
                                      c.uv[i]);
            TEST_ASSERT_EQUAL(L9963E_OK, l9963e_reg_read(&h, dev, (uint8_t)(L9963E_REG_VCELL1 + i), &reg));
            TEST_ASSERT_EQUAL_HEX16(c.raw[i], (uint16_t)L9963E_FIELD_GET(reg, L9963E_VCELL1_VCELL1));
            sum += c.uv[i];
        }
        /* VSUM is converted with its own ADC path: within 0.5 % of the sum of cells */
        TEST_ASSERT_UINT32_WITHIN((uint32_t)(sum / 200u) + 1000u, (uint32_t)sum, c.vsum_uv);
        say("device %lu: sum of cells %lu mV", dev, (unsigned long)(sum / 1000u));
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(errors, comm_errors(), "communication errors during the measurement");
}

/* matrix: meas_read_gpios / read_aux: VTREF and NTCs plausible */
static void test_hil_vtref_and_gpios(void)
{
    l9963e_conv_opts_t o = { true, false, false, false, false };
    l9963e_gpios_t g;
    l9963e_aux_t a;
    start_ok();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_start(&h, 0u, &o));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_wait(&h, 0u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_gpios(&h, 1u, &g));
    TEST_ASSERT_UINT32_WITHIN(300000u, 4900000u, g.vtref_uv); /* VTREF 4.9 V nominal */
    TEST_ASSERT_INT32_WITHIN(60000, 40000, g.chip_temp_mdegc); /* -20..100 degC */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_meas_read_aux(&h, 1u, &a));
    TEST_ASSERT_EQUAL_HEX16_ARRAY(g.raw, a.gpio.raw, L9963E_GPIOS); /* burst 0x7B = registers */
    say("device 1: VTREF %lu uV, GPIO3 %lu/10000", (unsigned long)g.vtref_uv, (unsigned long)g.value[0]);
}

/* matrix: diag_hwsc, diag_open_wire, diag_read, diag_clear */
static void test_hil_self_test_and_wiring(void)
{
    l9963e_bist_t b;
    uint16_t open = 0xFFFFu;
    l9963e_faults_t f;
    uint8_t dev;
    start_ok();
    for (dev = 1u; dev <= HIL_N_DEVICES; dev++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_hwsc(&h, dev, &b));
        TEST_ASSERT_TRUE(b.done);
        TEST_ASSERT_EQUAL_HEX16(0u, b.mux_fail);
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_open_wire(&h, dev, &open));
        TEST_ASSERT_EQUAL_HEX16_MESSAGE(0u, open, "open cell sense wire");
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_clear(&h, dev));
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_read(&h, dev, &f));
        TEST_ASSERT_EQUAL_HEX16_MESSAGE(0u, f.cell_ov | f.cell_uv, "cell limit flags after clear");
    }
}

/* matrix: set_iso_freq (needs the ISOFREQ pin) */
static void test_hil_speed_switch_without_errors(void)
{
    uint32_t before;
    uint32_t responding = 0u;
    if (!hil_port()->caps.has_isofreq) {
        TEST_IGNORE_MESSAGE("no ISOFREQ pin");
    }
    start_ok();
    before = comm_errors();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_set_iso_freq(&h, L9963E_ISO_FAST));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_probe(&h, &responding));
    TEST_ASSERT_EQUAL_HEX32((1u << HIL_N_DEVICES) - 1u, responding);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_set_iso_freq(&h, L9963E_ISO_SLOW));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_probe(&h, &responding));
    TEST_ASSERT_EQUAL_UINT32(before, comm_errors());
}

/* matrix: bal_* (readback + optical) */
static void test_hil_balancing_cell_1_of_device_1(void)
{
    l9963e_bal_info_t info;
    bool seen;
    start_ok();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_balance(&h, 1u, 0x0001u));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&h, 1u, &info));
    TEST_ASSERT_EQUAL(L9963E_BAL_ONGOING, info.state);
    TEST_ASSERT_EQUAL_HEX16(0x0001u, info.selected);
    /* no frames while the operator looks: without this the chain falls asleep after the
     * communication timeout (2 s) and balancing stops before anyone sees it */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_set_comm_timeout(&h, h.cfg.chain.comm_timeout, true));
    seen = hil_confirm("look at the balancing LEDs / resistor of device 1",
                       "only cell 1 balances (LED on / resistor gets warm)");
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_set_comm_timeout(&h, h.cfg.chain.comm_timeout, false));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_stop(&h, 1u));
    TEST_ASSERT_TRUE_MESSAGE(seen, "operator did not see balancing of cell 1 only");
}

/* matrix: chain_sleep + restart, comm statistics */
static void test_hil_sleep_and_restart(void)
{
    start_ok();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_sleep(&h));
    TEST_ASSERT_EQUAL(L9963E_CHAIN_OFF, l9963e_chain_state(&h));
    start_ok();
    TEST_ASSERT_EQUAL_HEX32((1u << HIL_N_DEVICES) - 1u, l9963e_chain_found_mask(&h));
}

/* ---- longer tests: timed balancing, silent balancing, communication timeout, NVM ---- */

static uint32_t all_devices(void)
{
    return (1u << HIL_N_DEVICES) - 1u;
}

static void wait_ms(uint32_t ms)
{
    const l9963e_port_t *p = hil_port();
    if (p->delay_us != NULL) {
        while (ms > 0u) {
            const uint32_t step = (ms > 100u) ? 100u : ms;
            p->delay_us(p->ctx, step * 1000u);
            ms -= step;
        }
    } else {
        const uint32_t t0 = p->time_us(p->ctx);
        while ((uint32_t)(p->time_us(p->ctx) - t0) < (ms * 1000u)) {
        }
    }
}

/* Wake a sleeping chain WITHOUT soft reset or new configuration (that would stop a running
 * balancing): every probe wakes the next unit, the units keep their chip ID while asleep. */
static void wake_without_reset(void)
{
    uint32_t responding = 0u;
    uint8_t frame[L9963E_FRAME_LEN];
    uint8_t i;
    /* like the start-up (DS Figure 7): one wake frame per unit, TWAKEUP after each, the
     * frame is not interpreted (DS 4.1.1) */
    l9963e_link_set_freq(&h, L9963E_ISO_SLOW); /* a woken unit restarts slow */
    l9963e_frame_cmd_read(frame, 2u, L9963E_REG_DEV_GEN_CFG);
    for (i = 0u; i < HIL_N_DEVICES; i++) {
        (void)l9963e_link_send_raw(&h, frame);
        wait_ms(3u); /* TWAKEUP 2 ms, DS 4.1.4 */
    }
    if ((l9963e_chain_probe(&h, &responding) == L9963E_OK) && (responding == all_devices())) {
        return;
    }
    say("wake: responding 0x%lx of 0x%lx", (unsigned long)responding, (unsigned long)all_devices());
    TEST_FAIL_MESSAGE("chain did not wake up without reset");
}

/* matrix: bal_set_mode(timed), bal_set_time, bal_info: a cell stops after its programmed time */
static void test_hil_timed_balancing_stops_by_itself(void)
{
    l9963e_bal_info_t info;
    uint8_t dev;
    uint32_t waited = 0u;
    start_ok();
    for (dev = 1u; dev <= HIL_N_DEVICES; dev++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_mode(&h, dev, L9963E_BAL_TIMED, true)); /* 4 s steps */
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_time(&h, dev, 1u, 8u));
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_cells(&h, dev, 0x0001u));
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_start(&h, dev));
    }
    wait_ms(2000u);
    for (dev = 1u; dev <= HIL_N_DEVICES; dev++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&h, dev, &info));
        TEST_ASSERT_EQUAL_MESSAGE(L9963E_BAL_ONGOING, info.state, "timed balancing did not start");
    }
    hil_print(">>> timed balancing: cell 1 of every device for 8 s");
    /* programmed 8 s; the device counts in 4 s steps: done within 8..12 s */
    do {
        bool ongoing = false;
        wait_ms(500u);
        waited += 500u;
        for (dev = 1u; dev <= HIL_N_DEVICES; dev++) {
            TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&h, dev, &info));
            ongoing = ongoing || (info.state == L9963E_BAL_ONGOING);
        }
        if (!ongoing) {
            break;
        }
    } while (waited < 20000u);
    say("timed balancing over after %lu ms (+2000 ms), timer %lu", (unsigned long)waited, (unsigned long)info.timer);
    for (dev = 1u; dev <= HIL_N_DEVICES; dev++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&h, dev, &info));
        TEST_ASSERT_EQUAL_MESSAGE(L9963E_BAL_OVER, info.state, "timed balancing did not stop by itself");
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_stop(&h, dev));
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_mode(&h, dev, cfg.balancing.mode, cfg.balancing.timer_fine));
    }
    /* 8 s in 4 s steps: over between 8 and 12 s after the start (poll every 0.5 s) */
    TEST_ASSERT_UINT32_WITHIN(2500u, 10000u, waited + 2000u);
}

/* matrix: bal_set_silent: timed balancing continues while the chain sleeps (DS 4.7.4) */
static void test_hil_silent_balancing_continues_in_sleep(void)
{
    l9963e_bal_info_t info;
    uint8_t dev;
    bool seen;
    start_ok();
    for (dev = 1u; dev <= HIL_N_DEVICES; dev++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_mode(&h, dev, L9963E_BAL_TIMED, true));
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_time(&h, dev, 2u, 60u));
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_cells(&h, dev, 0x0002u));
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_set_silent(&h, dev, true));
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_start(&h, dev));
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&h, dev, &info));
        TEST_ASSERT_TRUE(info.silent_enabled);
        TEST_ASSERT_EQUAL(L9963E_BAL_ONGOING, info.state);
    }
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_sleep(&h));
    /* only the operator can see it: while asleep nothing can be read without waking the chain */
    seen = hil_confirm("chain ASLEEP for 20 s: look at cell 2 of every device",
                       "cell 2 keeps balancing (LED on) the whole time");
    wait_ms(20000u);
    /* DS 4.1.5: any wake-up frame stops Silent Balancing, the device returns to Normal */
    wake_without_reset();
    for (dev = 1u; dev <= HIL_N_DEVICES; dev++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&h, dev, &info));
        say("device %lu after wake-up: balancing state %lu", (unsigned long)dev, (unsigned long)info.state);
        TEST_ASSERT_TRUE_MESSAGE(info.state != L9963E_BAL_ONGOING, "wake-up did not stop silent balancing");
    }
    TEST_ASSERT_TRUE_MESSAGE(seen, "operator did not see balancing while the chain slept");
    start_ok(); /* soft reset + configuration: stops the balancing, normal state again */
    for (dev = 1u; dev <= HIL_N_DEVICES; dev++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_bal_info(&h, dev, &info));
        TEST_ASSERT_TRUE(info.state != L9963E_BAL_ONGOING);
    }
}

/* matrix: set_comm_timeout, fsm_status: without frames the chain sleeps, wake source isoSPI */
static void test_hil_comm_timeout_puts_chain_to_sleep(void)
{
    uint32_t responding = 0u;
    l9963e_fsm_t fsm = L9963E_FSM_SLEEP;
    l9963e_wake_source_t wake;
    start_ok();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_set_comm_timeout(&h, L9963E_COMM_TIMEOUT_256MS, false));
    wait_ms(100u);
    TEST_ASSERT_EQUAL_MESSAGE(L9963E_OK, l9963e_chain_probe(&h, &responding), "chain asleep before the timeout");
    wait_ms(600u); /* > 256 ms without a frame */
    TEST_ASSERT_TRUE_MESSAGE(l9963e_chain_probe(&h, &responding) != L9963E_OK, "chain still awake after the timeout");
    wake_without_reset();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_fsm_status(&h, 1u, &fsm, &wake));
    say("after wake: FSM %lu, wake by isoline %lu", (unsigned long)fsm, (unsigned long)wake.isoline);
    TEST_ASSERT_EQUAL(L9963E_FSM_NORMAL, fsm);
    start_ok(); /* configured timeout again */
}

/* matrix: diag_trim_status, nvm_read: trimming loaded, NVM readable (read only, never written) */
static void test_hil_trimming_and_nvm_read(void)
{
    l9963e_trim_status_t t;
    uint16_t nvm[7];
    uint8_t count = 0xFFu;
    uint8_t dev;
    start_ok();
    for (dev = 1u; dev <= HIL_N_DEVICES; dev++) {
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_trim_status(&h, dev, &t));
        TEST_ASSERT_TRUE_MESSAGE(t.download_done, "trimming download not done");
        TEST_ASSERT_TRUE_MESSAGE(t.trim_ok, "trimming not ok");
        TEST_ASSERT_FALSE(t.crc_err_sect0 || t.crc_err_cal_ram || t.crc_err_cal_ff || t.ram_crc_err);
        TEST_ASSERT_EQUAL(L9963E_OK, l9963e_nvm_read(&h, dev, nvm, &count));
        TEST_ASSERT_TRUE_MESSAGE(count <= 32u, "NVM write counter out of range");
        say("device %lu: NVM write counter %lu", (unsigned long)dev, (unsigned long)count);
    }
}

/* ---- FAULT line (DS 4.3): needs FAULTL of device 1 wired to the MCU fault input ---- */

static void enable_fault_line(bool heartbeat)
{
    cfg.fault_line.faulth_enable = true; /* every device but the top one listens to FAULTH */
    cfg.fault_line.heartbeat_enable = heartbeat;
    cfg.fault_line.heartbeat = L9963E_HEARTBEAT_4MS;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_config_update(&h, &cfg));
}

/* matrix: diag_fault_line: FaultL_force of the top device reaches the MCU and is released */
static void test_hil_fault_line_force_reaches_the_mcu(void)
{
    bool ok = false;
    const l9963e_port_t *p = hil_port();
    start_ok();
    enable_fault_line(false);
    if (p->pin_read != NULL) {
        say("fault pin idle level %lu (expected 0)", (unsigned long)p->pin_read(p->ctx, L9963E_PIN_FAULT), 0u);
    }
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_fault_line(&h, &ok));
    TEST_ASSERT_TRUE_MESSAGE(ok, "forced fault of the top device not seen at the MCU, or not released");
}

/* matrix: heartbeat (DS 4.3.2): the PWM of device 1 arrives at the MCU fault input */
static void test_hil_heartbeat_arrives_at_the_mcu(void)
{
#if defined(HIL_SIMULATOR) && HIL_SIMULATOR
    TEST_IGNORE_MESSAGE("the simulator has no heartbeat PWM");
#else
    const l9963e_port_t *p = hil_port();
    uint32_t edges = 0u;
    uint32_t high = 0u;
    uint32_t n;
    bool last;
    l9963e_faults_t f;
    if (p->pin_read == NULL) {
        TEST_IGNORE_MESSAGE("no FAULT pin");
    }
    start_ok();
    enable_fault_line(true);
    wait_ms(50u);
    last = p->pin_read(p->ctx, L9963E_PIN_FAULT);
    for (n = 0u; n < 2000u; n++) { /* 2000 x 25 us = 50 ms = about 12 periods of 4 ms */
        const bool lvl = p->pin_read(p->ctx, L9963E_PIN_FAULT);
        if (lvl && !last) {
            edges++;
        }
        if (lvl) {
            high++;
        }
        last = lvl;
        if (p->delay_us != NULL) {
            p->delay_us(p->ctx, 25u);
        }
    }
    say("heartbeat: %lu rising edges, high in %lu of 2000 samples", (unsigned long)edges, (unsigned long)high);
    TEST_ASSERT_UINT32_WITHIN_MESSAGE(4u, 12u, edges, "no 4 ms heartbeat at the MCU fault input");
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_clear(&h, 0u));
    wait_ms(20u);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_read(&h, 1u, &f));
    TEST_ASSERT_FALSE_MESSAGE(f.heartbeat_fault, "device 1 reports a heartbeat fault from device 2");
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_sleep(&h)); /* DS 4.3.2 sequence: heartbeat off first */
#endif
}

int hil_run(void);
int hil_run(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_hil_start_finds_every_device);
    RUN_TEST(test_hil_configuration_read_back);
    RUN_TEST(test_hil_cell_voltages_plausible_and_burst_equals_registers);
    RUN_TEST(test_hil_vtref_and_gpios);
    RUN_TEST(test_hil_self_test_and_wiring);
    RUN_TEST(test_hil_speed_switch_without_errors);
    RUN_TEST(test_hil_balancing_cell_1_of_device_1);
    RUN_TEST(test_hil_sleep_and_restart);
    RUN_TEST(test_hil_trimming_and_nvm_read);
    RUN_TEST(test_hil_comm_timeout_puts_chain_to_sleep);
    RUN_TEST(test_hil_timed_balancing_stops_by_itself);
    RUN_TEST(test_hil_silent_balancing_continues_in_sleep);
    RUN_TEST(test_hil_fault_line_force_reaches_the_mcu);
    RUN_TEST(test_hil_heartbeat_arrives_at_the_mcu);
    return UNITY_END();
}
