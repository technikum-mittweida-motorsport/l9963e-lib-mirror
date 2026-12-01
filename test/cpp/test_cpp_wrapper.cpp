/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Tests of the header-only C++11 wrapper (cpp/l9963e.hpp) against the simulator.
 * Built with -std=c++11 -fno-exceptions -fno-rtti (like an embedded target).
 */
#include "l9963e.hpp"
#include "l9963e_sim.h"
#include "unity.h"

static l9963e_sim_t sim;

void setUp(void) { l9963e_sim_init(&sim, 3u, L9963E_PHY_L9963T, true, false); }
void tearDown(void) {}

static L9963E::Config amsLikeConfig()
{
    L9963E::Config cfg;
    cfg.devices(3).isoFast().cells(0x38FFu).vcellLimits(2600, 4200).vsumLimits(28000, 46200).wire(200, 400).retries(2);
    for (uint8_t g = 3; g <= 9; g++) cfg.ntcRatio(g, 9766, 98);
    return cfg;
}

static void test_builder_fills_the_c_struct(void)
{
    L9963E::Config cfg = amsLikeConfig();
    const l9963e_config_t &c = cfg.raw();
    TEST_ASSERT_EQUAL_UINT8(3u, c.chain.n_devices);
    TEST_ASSERT_EQUAL(L9963E_ISO_FAST, c.chain.iso_freq);
    TEST_ASSERT_EQUAL_HEX16(0x38FFu, c.cells.enable_mask);
    TEST_ASSERT_EQUAL_UINT16(4200u, c.vcell.ov_mv);
    TEST_ASSERT_EQUAL_UINT16(9766u, c.gpio.pin[6].ut_limit);
    TEST_ASSERT_EQUAL(L9963E_OK, cfg.validate());

    l9963e_config_error_t err = { nullptr, nullptr };
    cfg.cells(0x0007u); /* fewer than 4 cells */
    TEST_ASSERT_EQUAL(L9963E_ERR_CONFIG, cfg.validate(&err));
    TEST_ASSERT_NOT_NULL(err.field);

    cfg.ntcRatio(2, 1, 1); /* invalid GPIO number: ignored */
    TEST_ASSERT_EQUAL_UINT16(9766u, cfg.raw().gpio.pin[0].ut_limit);
}

static void test_start_measure_and_balance(void)
{
    L9963E::Chain chain(*l9963e_sim_port(&sim), amsLikeConfig());
    TEST_ASSERT_EQUAL(L9963E_OK, chain.initStatus());
    TEST_ASSERT_EQUAL(L9963E_OK, chain.start());
    TEST_ASSERT_EQUAL(L9963E_CHAIN_READY, chain.state());
    TEST_ASSERT_EQUAL_HEX32(0x7u, chain.foundMask());
    const uint32_t crc_after_start = chain.stats().crc; /* probing the sleeping chain fails by design */

    l9963e_sim_set_cell_mv(&sim, 2, 1, 3712);
    TEST_ASSERT_EQUAL(L9963E_OK, chain.convert());
    l9963e_cells_t cells;
    TEST_ASSERT_EQUAL(L9963E_OK, chain.device(2).readCells(cells));
    TEST_ASSERT_UINT32_WITHIN(100u, 3712000u, cells.uv[0]);

    L9963E::Device d3 = chain.device(3);
    TEST_ASSERT_EQUAL(L9963E_OK, d3.balance(0x0003u));
    l9963e_bal_info_t info;
    TEST_ASSERT_EQUAL(L9963E_OK, d3.balancingInfo(info));
    TEST_ASSERT_EQUAL(L9963E_BAL_ONGOING, info.state);
    TEST_ASSERT_EQUAL_HEX16(0x0003u, info.selected);
    TEST_ASSERT_EQUAL(L9963E_OK, d3.stopBalancing());

    TEST_ASSERT_EQUAL_UINT32(crc_after_start, chain.stats().crc);
    TEST_ASSERT_EQUAL_UINT32(0u, sim.gap_violations);
}

static void test_fields_and_transactions(void)
{
    L9963E::Chain chain(*l9963e_sim_port(&sim), amsLikeConfig());
    TEST_ASSERT_EQUAL(L9963E_OK, chain.start());
    L9963E::Device d1 = chain.device(1);

    uint32_t id = 0u;
    TEST_ASSERT_EQUAL(L9963E_OK, d1.readField(L9963E_REG_DEV_GEN_CFG, L9963E_DEV_GEN_CFG_CHIP_ID_MSK, id));
    TEST_ASSERT_EQUAL_UINT32(1u, id);

    TEST_ASSERT_EQUAL(L9963E_OK, d1.writeField(L9963E_REG_CSA_GPIO_MSK, 0x7Fu, 0x15u));
    TEST_ASSERT_EQUAL_HEX32(0x15u, *l9963e_sim_reg(&sim, 1u, L9963E_REG_CSA_GPIO_MSK) & 0x7Fu);
    TEST_ASSERT_EQUAL(L9963E_ERR_PARAM, d1.writeField(L9963E_REG_CSA_GPIO_MSK, 0u, 1u));

    uint32_t a = 0u, b = 0u, c = 0u;
    L9963E::Transaction t(chain);
    t.read(1, L9963E_REG_DEV_GEN_CFG, &a).read(2, L9963E_REG_DEV_GEN_CFG, &b).read(3, L9963E_REG_DEV_GEN_CFG, &c);
    TEST_ASSERT_EQUAL(L9963E_OK, t.run());
    TEST_ASSERT_EQUAL(L9963E_OK, t.status(2));
    TEST_ASSERT_EQUAL_UINT32(2u, L9963E_FIELD_GET(b, L9963E_DEV_GEN_CFG_CHIP_ID));
    TEST_ASSERT_EQUAL_UINT32(3u, L9963E_FIELD_GET(c, L9963E_DEV_GEN_CFG_CHIP_ID));
}

static void test_speed_switch_and_sleep(void)
{
    L9963E::Chain chain(*l9963e_sim_port(&sim), amsLikeConfig().isoSlow());
    TEST_ASSERT_EQUAL(L9963E_OK, chain.start());
    TEST_ASSERT_EQUAL(L9963E_OK, chain.setIsoFreq(L9963E::IsoFreq::Fast));
    TEST_ASSERT_TRUE(sim.x[0].isofreq_pin);
    uint32_t responding = 0u;
    TEST_ASSERT_EQUAL(L9963E_OK, chain.probe(responding));
    TEST_ASSERT_EQUAL_HEX32(0x7u, responding);
    TEST_ASSERT_EQUAL(L9963E_OK, chain.sleep());
    TEST_ASSERT_TRUE(sim.dev[0].state == L9963E_SIM_SLEEP);
    TEST_ASSERT_EQUAL_STRING("OK", L9963E::toString(L9963E_OK));
}

static void test_bad_port_is_reported(void)
{
    l9963e_port_t broken = *l9963e_sim_port(&sim);
    broken.spi_xfer = nullptr;
    L9963E::Chain chain(broken, amsLikeConfig());
    TEST_ASSERT_NOT_EQUAL(L9963E_OK, chain.initStatus());
    TEST_ASSERT_EQUAL(chain.initStatus(), chain.start());
}

static void test_dual_ring(void)
{
    l9963e_sim_ring_init(&sim, true, true);
    L9963E::Chain chain(*l9963e_sim_port(&sim), amsLikeConfig().dualRing());
    TEST_ASSERT_EQUAL(L9963E_OK, chain.ringAttach(*l9963e_sim_port_top(&sim)));
    TEST_ASSERT_TRUE(chain.ringAttached());
    TEST_ASSERT_EQUAL(L9963E_OK, chain.start());
    TEST_ASSERT_TRUE(chain.ringStatus().intact);

    sim.link_open = 1u << 1; /* cable between device 1 and 2 */
    l9963e_ring_status_t rs;
    TEST_ASSERT_EQUAL(L9963E_OK, chain.ringCheck(rs));
    TEST_ASSERT_FALSE(rs.intact);
    TEST_ASSERT_EQUAL_UINT8(1u, rs.open_after);
    TEST_ASSERT_EQUAL_HEX32(0x6u, rs.route_top);
    TEST_ASSERT_EQUAL(L9963E_OK, chain.convert());
    l9963e_cells_t cells;
    TEST_ASSERT_EQUAL(L9963E_OK, chain.device(3).readCells(cells));
    TEST_ASSERT_TRUE(cells.ready != 0u);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_builder_fills_the_c_struct);
    RUN_TEST(test_start_measure_and_balance);
    RUN_TEST(test_fields_and_transactions);
    RUN_TEST(test_speed_switch_and_sleep);
    RUN_TEST(test_bad_port_is_reported);
    RUN_TEST(test_dual_ring);
    return UNITY_END();
}
