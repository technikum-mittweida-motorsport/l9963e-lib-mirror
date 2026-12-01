/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Unit tests: generated register map and metadata table.
 */
#include "unity.h"
#include "l9963e/l9963e_regs_meta.h"

void setUp(void) {}
void tearDown(void) {}

static void test_table_is_ordered_and_gap_free(void)
{
    uint8_t i;
    for (i = 0u; i < L9963E_REG_COUNT; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)(i + 1u), l9963e_reg_meta[i].addr);
        TEST_ASSERT_EQUAL_PTR(&l9963e_reg_meta[i], l9963e_reg_meta_find(l9963e_reg_meta[i].addr));
    }
    TEST_ASSERT_NULL(l9963e_reg_meta_find(0x00u));
    TEST_ASSERT_NULL(l9963e_reg_meta_find((uint8_t)(L9963E_REG_ADDR_MAX + 1u)));
    TEST_ASSERT_NULL(l9963e_reg_meta_find(0x78u)); /* burst command, not a register */
}

static void test_fields_are_consistent_with_masks(void)
{
    uint8_t i, k;
    for (i = 0u; i < L9963E_REG_COUNT; i++) {
        const l9963e_reg_meta_t *r = &l9963e_reg_meta[i];
        uint32_t used = 0u, writable = 0u, rlr = 0u;
        TEST_ASSERT_TRUE(r->n_fields > 0u);
        for (k = 0u; k < r->n_fields; k++) {
            const l9963e_field_meta_t *f = &r->fields[k];
            const uint32_t msk = ((1uL << f->width) - 1uL) << f->pos;
            TEST_ASSERT_TRUE_MESSAGE((f->pos + f->width) <= 18u, r->name);
            TEST_ASSERT_EQUAL_HEX32_MESSAGE(0u, used & msk, r->name); /* no overlap */
            used |= msk;
            if ((f->access == L9963E_ACCESS_RW) || (f->access == L9963E_ACCESS_WO)) {
                writable |= msk;
            }
            if (f->access == L9963E_ACCESS_RLR) {
                rlr |= msk;
            }
        }
        TEST_ASSERT_EQUAL_HEX32_MESSAGE(writable, r->writable_msk, r->name);
        TEST_ASSERT_EQUAL_HEX32_MESSAGE(rlr, r->rlr_msk, r->name);
        TEST_ASSERT_EQUAL_HEX32_MESSAGE(0u, r->reset & ~L9963E_DATA_MSK, r->name);
    }
}

/* spot checks against the datasheet pages */
static void test_datasheet_spot_checks(void)
{
    /* DEV_GEN_CFG p.102: HeartBeatCycle reset 0x4 at bit 4 */
    TEST_ASSERT_EQUAL_HEX32(0x40u, L9963E_DEV_GEN_CFG_RESET);
    TEST_ASSERT_EQUAL_HEX32(0x3E000u, L9963E_DEV_GEN_CFG_CHIP_ID_MSK);
    TEST_ASSERT_EQUAL_HEX32(0x00300u, L9963E_DEV_GEN_CFG_ISO_FREQ_SEL_MSK);
    /* Bal_2 p.103: Balmode reset 0x1 at bit 16 */
    TEST_ASSERT_EQUAL_HEX32(0x10000u, L9963E_BAL_2_RESET);
    /* fastch_baluv p.103: CommTimeout is 2 bits wide (4 values) */
    TEST_ASSERT_EQUAL_UINT32(2u, L9963E_FASTCH_BALUV_COMMTIMEOUT_WIDTH);
    /* Bal_1 p.103: TimedBalTimer / WDTimedBalTimer are READ ONLY */
    TEST_ASSERT_EQUAL_HEX32(0u, L9963E_BAL_1_WRITABLE_MSK & L9963E_BAL_1_TIMEDBALTIMER_MSK);
    TEST_ASSERT_EQUAL_HEX32(0u, L9963E_BAL_1_WRITABLE_MSK & L9963E_BAL_1_WDTIMEDBALTIMER_MSK);
    /* addresses */
    TEST_ASSERT_EQUAL_HEX8(0x21u, L9963E_REG_VCELL1);
    TEST_ASSERT_EQUAL_HEX8(0x2Eu, L9963E_REG_VCELL14);
    TEST_ASSERT_EQUAL_HEX8(0x3Bu, L9963E_REG_TEMPCHIP);
    TEST_ASSERT_EQUAL_HEX8(0x4Cu, L9963E_REG_VTREF);
    TEST_ASSERT_EQUAL_HEX8(0x5Cu, L9963E_REG_NVM_UNLCK_PRG);
    /* VCELL_UV: latched, clear on read */
    TEST_ASSERT_EQUAL_HEX32(0x1FFFFu, L9963E_VCELL_UV_RLR_MSK);
}

static void test_field_macros(void)
{
    uint32_t v = L9963E_DEV_GEN_CFG_RESET;
    v = L9963E_FIELD_SET(v, L9963E_DEV_GEN_CFG_CHIP_ID, 5u);
    TEST_ASSERT_EQUAL_UINT32(5u, L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_CHIP_ID));
    TEST_ASSERT_EQUAL_UINT32(4u, L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_HEARTBEATCYCLE)); /* untouched */
    v = L9963E_FIELD_SET(v, L9963E_DEV_GEN_CFG_CHIP_ID, 0xFFu); /* truncated to 5 bits */
    TEST_ASSERT_EQUAL_UINT32(31u, L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_CHIP_ID));
    TEST_ASSERT_EQUAL_HEX32(0x300u, L9963E_FIELD_VAL(L9963E_DEV_GEN_CFG_ISO_FREQ_SEL, 3u));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_table_is_ordered_and_gap_free);
    RUN_TEST(test_fields_are_consistent_with_masks);
    RUN_TEST(test_datasheet_spot_checks);
    RUN_TEST(test_field_macros);
    return UNITY_END();
}
