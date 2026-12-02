/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_reg.c
 * @brief Register access and shadow copy of the configuration registers.
 */
#include "l9963e_internal.h"

static bool addr_ok(uint8_t addr)
{
    return (addr >= 1u) && (addr <= L9963E_REG_ADDR_MAX);
}

l9963e_status_t l9963e_reg_read(l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t *value)
{
    l9963e_txn_t t;
    if ((h == NULL) || (value == NULL) || !addr_ok(addr) || (dev == 0u) || !l9963e_dev_ok(h, dev, false)) {
        return L9963E_ERR_PARAM;
    }
    l9963e_txn_begin(h, &t);
    l9963e_txn_read(&t, dev, addr, value);
    return l9963e_txn_run(&t);
}

l9963e_status_t l9963e_reg_read_multi(l9963e_t *h, uint8_t dev, const uint8_t *addrs, uint32_t *values, uint8_t n)
{
    l9963e_txn_t t;
    uint8_t i;
    if ((h == NULL) || (addrs == NULL) || (values == NULL) || (n > L9963E_TXN_MAX_OPS) || (dev == 0u) ||
        !l9963e_dev_ok(h, dev, false)) {
        return L9963E_ERR_PARAM;
    }
    l9963e_txn_begin(h, &t);
    for (i = 0u; i < n; i++) {
        if (!addr_ok(addrs[i])) {
            return L9963E_ERR_PARAM;
        }
        l9963e_txn_read(&t, dev, addrs[i], &values[i]);
    }
    return l9963e_txn_run(&t);
}

l9963e_status_t l9963e_reg_write(l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t value)
{
    l9963e_txn_t t;
    if ((h == NULL) || !addr_ok(addr) || !l9963e_dev_ok(h, dev, true)) {
        return L9963E_ERR_PARAM;
    }
    if ((value & ~(l9963e_reg_access[addr].rw_msk | l9963e_reg_access[addr].wo_msk) & L9963E_DATA_MSK) != 0u) {
        /* read-only bits are ignored by the device; refuse so mistakes show up */
        return l9963e_fail(h, L9963E_ERR_ACCESS, dev, addr);
    }
    l9963e_txn_begin(h, &t);
    l9963e_txn_write(&t, dev, addr, value);
    return l9963e_txn_run(&t);
}

bool l9963e_shadow_get(const l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t *value)
{
    if ((h == NULL) || (value == NULL) || (dev == 0u) || (dev > h->cfg.chain.n_devices) ||
        (addr < L9963E_SHADOW_FIRST) || (addr > L9963E_SHADOW_LAST)) {
        return false;
    }
    if ((h->shadow_valid[dev - 1u] & ((uint32_t)1u << ((uint32_t)addr - (uint32_t)L9963E_SHADOW_FIRST))) == 0u) {
        return false;
    }
    *value = h->shadow[dev - 1u][addr - L9963E_SHADOW_FIRST];
    return true;
}

void l9963e_shadow_invalidate(l9963e_t *h)
{
    uint8_t d;
    for (d = 0u; d < L9963E_MAX_DEVICES; d++) {
        h->shadow_valid[d] = 0u;
    }
}

/* base value for a read-modify-write of one device */
static l9963e_status_t current_value(l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t *v)
{
    if (l9963e_shadow_get(h, dev, addr, v)) {
        return L9963E_OK;
    }
    return l9963e_reg_read(h, dev, addr, v);
}

l9963e_status_t l9963e_reg_update(l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t mask, uint32_t value)
{
    l9963e_txn_t t;
    uint8_t d;
    uint32_t base;
    uint32_t first_base = 0u;
    bool all_equal = true;
    l9963e_status_t st;
    /* bits carried over from the current value: configuration only - never
     * write-only commands nor command-like RW fields such as bal_start/bal_stop */
    const uint32_t keep = l9963e_verify_mask(addr) & ~mask;

    if ((h == NULL) || !addr_ok(addr) || !l9963e_dev_ok(h, dev, true)) {
        return L9963E_ERR_PARAM;
    }
    if (((mask & value) & ~(l9963e_reg_access[addr].rw_msk | l9963e_reg_access[addr].wo_msk)) != 0u) {
        return l9963e_fail(h, L9963E_ERR_ACCESS, dev, addr);
    }
    if (dev != L9963E_DEV_BROADCAST) {
        st = current_value(h, dev, addr, &base);
        if (st != L9963E_OK) {
            return st;
        }
        return l9963e_reg_write(h, dev, addr, (base & keep) | (value & mask));
    }
    /* all devices: one broadcast if they agree, otherwise one pipelined transaction */
    for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
        st = current_value(h, d, addr, &base);
        if (st != L9963E_OK) {
            return st;
        }
        if (d == 1u) {
            first_base = base & keep;
        } else if ((base & keep) != first_base) {
            all_equal = false;
        } else {
            /* same as device 1 */
        }
    }
    if (all_equal && (addr != L9963E_REG_DEV_GEN_CFG)) {
        return l9963e_reg_write(h, L9963E_DEV_BROADCAST, addr, first_base | (value & mask));
    }
    l9963e_txn_begin(h, &t);
    for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
        (void)current_value(h, d, addr, &base); /* now served from the shadow */
        l9963e_txn_write(&t, d, addr, (base & keep) | (value & mask));
    }
    return l9963e_txn_run(&t);
}

l9963e_status_t l9963e_shadow_verify(l9963e_t *h, uint8_t *mismatch_dev, uint8_t *mismatch_addr)
{
    uint8_t d;
    uint8_t a;
    uint32_t vals[L9963E_SHADOW_COUNT];
    uint8_t addrs[L9963E_SHADOW_COUNT];

    if (mismatch_dev != NULL) {
        *mismatch_dev = 0u;
    }
    if (mismatch_addr != NULL) {
        *mismatch_addr = 0u;
    }
    for (a = 0u; a < L9963E_SHADOW_COUNT; a++) {
        addrs[a] = (uint8_t)(L9963E_SHADOW_FIRST + a);
    }
    for (d = 1u; d <= h->cfg.chain.n_devices; d++) {
        const l9963e_status_t st = l9963e_reg_read_multi(h, d, addrs, vals, (uint8_t)L9963E_SHADOW_COUNT);
        if (st != L9963E_OK) {
            return st;
        }
        for (a = 0u; a < L9963E_SHADOW_COUNT; a++) {
            uint32_t sh;
            const uint8_t addr = addrs[a];
            if (l9963e_shadow_get(h, d, addr, &sh)) {
                const uint32_t vm = l9963e_verify_mask(addr);
                if ((vals[a] & vm) != (sh & vm)) {
                    if (mismatch_dev != NULL) {
                        *mismatch_dev = d;
                    }
                    if (mismatch_addr != NULL) {
                        *mismatch_addr = addr;
                    }
                    return l9963e_fail(h, L9963E_ERR_READBACK, d, addr);
                }
            }
        }
    }
    return L9963E_OK;
}
