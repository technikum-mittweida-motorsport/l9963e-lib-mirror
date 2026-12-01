/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Host example: the complete flow of docs/getting-started.md against the chip simulator.
 *
 *   make example
 *
 * Replace l9963e_sim_port() by your own port (docs/porting.md) and the same code runs on
 * real hardware.
 */
#include <stdio.h>

#include "l9963e/l9963e.h"
#include "l9963e_sim.h"

#define N_DEVICES 3u

static void check(const char *what, l9963e_status_t st)
{
    printf("%-28s %s\n", what, l9963e_status_str(st));
}

int main(void)
{
    static l9963e_sim_t sim; /* stands in for MCU SPI + L9963T + 3 x L9963E */
    l9963e_t chain;
    l9963e_config_t cfg;
    l9963e_config_error_t err;
    l9963e_cells_t cells;
    l9963e_gpios_t gpios;
    l9963e_faults_t faults;
    l9963e_bal_info_t bal;
    uint8_t dev;
    uint8_t c;

    l9963e_sim_init(&sim, N_DEVICES, L9963E_PHY_L9963T, true, false);
    for (dev = 1u; dev <= N_DEVICES; dev++) {
        for (c = 1u; c <= 14u; c++) {
            l9963e_sim_set_cell_mv(&sim, dev, c, 3600u + 10u * c + dev);
        }
    }

    /* 1. configuration: defaults + what differs */
    l9963e_config_default(&cfg);
    cfg.chain.n_devices = N_DEVICES;
    cfg.chain.iso_freq = L9963E_ISO_FAST;
    cfg.cells.enable_mask = 0x3FFFu;
    cfg.vcell.ov_mv = 4200u;
    cfg.vcell.uv_mv = 2800u;
    if (l9963e_config_validate(&cfg, &err) != L9963E_OK) {
        printf("config error: %s: %s\n", err.field, err.reason);
        return 1;
    }

    /* 2. start: wake-up, addressing, speed, configuration + read-back */
    check("l9963e_init", l9963e_init(&chain, l9963e_sim_port(&sim), &cfg));
    check("l9963e_chain_start_blocking", l9963e_chain_start_blocking(&chain));
    printf("devices found: mask 0x%lx, inter-frame gap %lu us\n", (unsigned long)l9963e_chain_found_mask(&chain),
           (unsigned long)l9963e_get_timing(&chain)->inter_frame_us);

    /* 3. measure all devices at once, then read them */
    {
        l9963e_conv_opts_t opts = { true, false, false, false, false }; /* with GPIOs (NTCs) */
        check("l9963e_meas_start (all)", l9963e_meas_start(&chain, 0u, &opts));
        check("l9963e_meas_wait", l9963e_meas_wait(&chain, 0u));
    }
    for (dev = 1u; dev <= N_DEVICES; dev++) {
        if (l9963e_meas_read_cells(&chain, dev, &cells) != L9963E_OK) {
            continue;
        }
        printf("device %u: cell1 %lu uV, cell14 %lu uV, sum %lu mV\n", dev, (unsigned long)cells.uv[0],
               (unsigned long)cells.uv[13], (unsigned long)(cells.vsum_uv / 1000u));
    }
    if (l9963e_meas_read_gpios(&chain, 1u, &gpios) == L9963E_OK) {
        printf("device 1: GPIO3 %lu/10000 of VTREF, VTREF %lu uV, die %ld mdegC\n", (unsigned long)gpios.value[0],
               (unsigned long)gpios.vtref_uv, (long)gpios.chip_temp_mdegc);
    }

    /* 4. balance cells 1 and 3 of device 2 */
    check("l9963e_bal_balance", l9963e_bal_balance(&chain, 2u, 0x0005u));
    if (l9963e_bal_info(&chain, 2u, &bal) == L9963E_OK) {
        printf("device 2 balancing: state %d, cells 0x%04x\n", (int)bal.state, bal.selected);
    }
    check("l9963e_bal_stop", l9963e_bal_stop(&chain, 2u));

    /* 5. faults */
    if (l9963e_diag_read(&chain, 1u, &faults) == L9963E_OK) {
        printf("device 1 faults: %s\n", l9963e_faults_any(&faults) ? "yes" : "none");
    }

    /* 6. communication statistics */
    {
        const l9963e_stats_t *s = l9963e_get_stats(&chain);
        printf("frames %lu, transactions %lu, retries %lu\n", (unsigned long)s->frames, (unsigned long)s->txn,
               (unsigned long)s->retries);
    }

    check("l9963e_chain_sleep", l9963e_chain_sleep(&chain));
    return 0;
}
