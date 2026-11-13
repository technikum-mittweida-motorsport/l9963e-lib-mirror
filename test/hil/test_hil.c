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
    seen = hil_confirm("look at the balancing LEDs / resistor of device 1",
                       "only cell 1 balances (LED on / resistor gets warm)");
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
    return UNITY_END();
}
