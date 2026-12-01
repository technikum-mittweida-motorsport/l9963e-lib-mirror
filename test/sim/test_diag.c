/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Simulator tests: diagnostics, self tests, trimming, NVM.
 */
#include "sim_fixture.h"

void setUp(void) {}
void tearDown(void) {}

static void ready_chain(uint8_t n)
{
    fx_setup(n, L9963E_PHY_L9963T, true, false);
    g_cfg.fault_line.faulth_enable = true;
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
}

static uint32_t *reg(uint8_t dev, uint8_t addr)
{
    return l9963e_sim_reg(&g_sim, dev, addr);
}

static void test_burst_7a_decodes_every_frame(void)
{
    l9963e_faults_t f;
    ready_chain(2);
    *reg(2, L9963E_REG_FAULTS1) = (1u << 13) | (1u << 8) | (1u << 0);  /* VANA_OV, VREG_OV, comm timeout */
    *reg(2, L9963E_REG_FAULTS2) = (1u << 8) | (1u << 2);              /* loss_agnd, EoBtimeerror */
    *reg(2, L9963E_REG_VCELL_UV) = (1u << 0) | (1u << 16);            /* cell 1, VBATT_WRN_UV */
    *reg(2, L9963E_REG_VCELL_OV) = (1u << 13) | (1u << 15);           /* cell 14, VBATTCRIT_OV */
    *reg(2, L9963E_REG_VGPIO_OT_UT) = (1u << 7) | (1u << 6);          /* GPIO3_OT, GPIO9_UT */
    *reg(2, L9963E_REG_BAL_OPEN) = 1u << 2;                            /* BAL1_OPEN */
    *reg(2, L9963E_REG_BAL_SHORT) = 1u << 15;                          /* BAL14_SHORT */
    *reg(2, L9963E_REG_CELL_OPEN) = (1u << 0) | (1u << 14);            /* C0, C14 */
    *reg(2, L9963E_REG_GPIO_FASTCHG_OT) = (1u << 13) | (1u << 7) | 1u; /* GPIO9_OPEN, GPIO3_OPEN, GPIO3 fastchg */
    *reg(2, L9963E_REG_BIST_COMP) = (1u << 17) | (1u << 7);
    *reg(2, L9963E_REG_GPIO_BIST_FAIL) = (1u << 11) | 1u;              /* GPO3short, GPIO_BIST bit0 */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_read(&g_h, 2u, &f));
    TEST_ASSERT_TRUE(f.vana_ov && f.vreg_ov && !f.vreg_uv && f.comm_timeout);
    TEST_ASSERT_TRUE(f.loss_agnd && !f.loss_dgnd && f.eob_time_error && f.trim_ok);
    TEST_ASSERT_EQUAL_HEX16(0x0001u, f.cell_uv);
    TEST_ASSERT_TRUE(f.vbatt_wrn_uv && f.vbattcrit_ov);
    TEST_ASSERT_EQUAL_HEX16(0x2000u, f.cell_ov);
    TEST_ASSERT_EQUAL_HEX8(0x01u, f.gpio_ot);
    TEST_ASSERT_EQUAL_HEX8(0x40u, f.gpio_ut);
    TEST_ASSERT_EQUAL_HEX16(0x0001u, f.bal_open);
    TEST_ASSERT_EQUAL_HEX16(0x2000u, f.bal_short);
    TEST_ASSERT_EQUAL_HEX16(0x4001u, f.cell_open);
    TEST_ASSERT_EQUAL_HEX8(0x41u, f.gpio_open);
    TEST_ASSERT_EQUAL_HEX8(0x01u, f.gpio_fastchg_ot);
    TEST_ASSERT_TRUE(f.vbat_comp_bist_fail);
    TEST_ASSERT_EQUAL_HEX8(0x01u, f.bal_comp_hs_fail);
    TEST_ASSERT_EQUAL_HEX8(0x01u, f.gpo_short);
    TEST_ASSERT_EQUAL_HEX8(0x01u, f.gpio_bist_fail);
    TEST_ASSERT_TRUE(f.faulth_en == false); /* top unit: no FAULTH receiver */
    TEST_ASSERT_TRUE(l9963e_faults_any(&f));
    /* 0x7A does not clear latches */
    TEST_ASSERT_EQUAL_HEX32((1u << 13) | (1u << 8) | 1u, *reg(2, L9963E_REG_FAULTS1));
}

static void test_clear_and_no_faults(void)
{
    l9963e_faults_t f;
    ready_chain(2);
    *reg(1, L9963E_REG_VCELL_OV) = 0x3u;
    *reg(2, L9963E_REG_FAULTS2) = 1u << 10;
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_clear(&g_h, 0u));
    TEST_ASSERT_EQUAL_HEX32(0u, *reg(1, L9963E_REG_VCELL_OV));
    TEST_ASSERT_EQUAL_HEX32(0u, *reg(2, L9963E_REG_FAULTS2));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_read(&g_h, 1u, &f));
    TEST_ASSERT_FALSE(l9963e_faults_any(&f));
}

static void test_open_wire(void)
{
    uint16_t open = 0xFFFFu;
    ready_chain(2);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_open_wire(&g_h, 2u, &open));
    TEST_ASSERT_EQUAL_HEX16(0u, open);
    g_sim.dev[1].cell_open_mask = 1u << 5; /* pin C5 */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_open_wire(&g_h, 2u, &open));
    TEST_ASSERT_EQUAL_HEX16(1u << 5, open);
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, l9963e_diag_open_wire(&g_h, 0u, &open));
}

static void test_hwsc(void)
{
    l9963e_bist_t b;
    ready_chain(1);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_hwsc(&g_h, 1u, &b));
    TEST_ASSERT_TRUE(b.done);
    TEST_ASSERT_EQUAL_HEX16(0u, b.mux_fail);
    TEST_ASSERT_FALSE(b.vtref_fail);
}

static void test_pcb_open_procedure(void)
{
    int32_t drop[14];
    uint8_t c;
    ready_chain(1);
    g_sim.dev[0].pcb_drop_uv[3] = 60000;  /* cell 4 (even): degraded connector */
    g_sim.dev[0].pcb_drop_uv[6] = 45000;  /* cell 7 (odd) */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_pcb_open(&g_h, 1u, 200u, drop));
    for (c = 0; c < 14; c++) {
        if (c == 3u) {
            TEST_ASSERT_INT32_WITHIN(200, 60000, drop[c]);
        } else if (c == 6u) {
            TEST_ASSERT_INT32_WITHIN(200, 45000, drop[c]);
        } else {
            TEST_ASSERT_INT32_WITHIN(200, 0, drop[c]);
        }
    }
    /* diagnostic currents are switched off afterwards */
    TEST_ASSERT_EQUAL_HEX32(0u, *reg(1, L9963E_REG_NCYCLE_PROG_1) & 0x6u);
}

static void test_fault_line_continuity(void)
{
    bool ok = false;
    ready_chain(3);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_fault_line(&g_h, &ok));
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_UINT32(0u, *reg(3, L9963E_REG_DEV_GEN_CFG) & 1u); /* force released */
    g_sim.port.pin_read = NULL; /* without FAULT pin: Fault_L_line_status of device 1 */
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_fault_line(&g_h, &ok));
    TEST_ASSERT_TRUE(ok);
}

static void test_fault_line_needs_faulth(void)
{
    bool ok;
    fx_setup(2, L9963E_PHY_L9963T, true, false);
    fx_init();
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_chain_start_blocking(&g_h));
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_diag_fault_line(&g_h, &ok));
}

static void test_trim_status_and_retrigger(void)
{
    l9963e_trim_status_t s;
    ready_chain(1);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_diag_trim_status(&g_h, 1u, &s));
    TEST_ASSERT_TRUE(s.first_powerup_done && s.download_done && s.trim_ok && !s.crc_err_sect0);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_trimming_retrigger(&g_h, 1u));
    TEST_ASSERT_EQUAL_UINT32(0u, (*reg(1, L9963E_REG_BAL_3) >> 16) & 1u); /* set back to 0 */
}

static void test_nvm_write_and_read_back(void)
{
    static const uint16_t data[7] = { 0x1234u, 0xBEEFu, 0x0F0Fu, 0x0000u, 0xFFFFu, 0x5A5Au, 0x0001u };
    uint16_t back[7];
    uint8_t cnt = 0xFFu;
    ready_chain(2);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_nvm_read(&g_h, 2u, back, &cnt));
    TEST_ASSERT_EQUAL_UINT8(0u, cnt);
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_nvm_write(&g_h, 2u, data));
    TEST_ASSERT_EQUAL(L9963E_OK, l9963e_nvm_read(&g_h, 2u, back, &cnt));
    TEST_ASSERT_EQUAL_HEX16_ARRAY(data, back, 7);
    TEST_ASSERT_EQUAL_UINT8(1u, cnt);
    TEST_ASSERT_EQUAL_HEX16(0u, g_sim.dev[0].nvm[0]); /* other device untouched */
}

static void test_nvm_write_refused_when_counter_used_up(void)
{
    static const uint16_t data[7] = { 1u, 2u, 3u, 4u, 5u, 6u, 7u };
    ready_chain(1);
    g_sim.dev[0].nvm_cntr = 32u;
    TEST_ASSERT_EQUAL(L9963E_ERR_STATE, l9963e_nvm_write(&g_h, 1u, data));
    TEST_ASSERT_EQUAL_UINT8(32u, g_sim.dev[0].nvm_cntr);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_burst_7a_decodes_every_frame);
    RUN_TEST(test_clear_and_no_faults);
    RUN_TEST(test_open_wire);
    RUN_TEST(test_hwsc);
    RUN_TEST(test_pcb_open_procedure);
    RUN_TEST(test_fault_line_continuity);
    RUN_TEST(test_fault_line_needs_faulth);
    RUN_TEST(test_trim_status_and_retrigger);
    RUN_TEST(test_nvm_write_and_read_back);
    RUN_TEST(test_nvm_write_refused_when_counter_used_up);
    return UNITY_END();
}
