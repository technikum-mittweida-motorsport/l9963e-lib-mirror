/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * HIL target implementation for the host: the "hardware" is the simulator and the
 * operator always answers yes. Keeps test_hil.c compiling and passing on every push.
 */
#include <stdio.h>

#include "hil.h"
#include "l9963e_sim.h"

static l9963e_sim_t s_sim;

const l9963e_port_t *hil_port(void)
{
    return l9963e_sim_port(&s_sim);
}

void hil_prepare(void)
{
    /* every test starts with a freshly powered, sleeping chain */
    l9963e_sim_init(&s_sim, HIL_N_DEVICES, L9963E_PHY_L9963T, true, false);
}

void hil_putc(int c)
{
    (void)putchar(c);
}

int hil_getc(void)
{
    return 'y';
}

#if defined(HIL_APP_CONFIG) && HIL_APP_CONFIG
/* an application configuration far from the defaults (like the TMM AMS): checks that the
 * HIL tests also pass with what a product really uses */
void hil_app_config(l9963e_config_t *cfg)
{
    uint8_t i;
    l9963e_config_default(cfg);
    cfg->chain.n_devices = HIL_N_DEVICES;
    cfg->chain.iso_amplitude = 3u;
    cfg->chain.wire_length_cm = 200u;
    cfg->cells.enable_mask = HIL_CELL_MASK;
    cfg->vcell.ov_mv = 4193u;
    cfg->vcell.uv_mv = 2607u;
    cfg->adc.filter_on_demand = L9963E_ADC_FILTER_9_28MS;
    cfg->adc.vtref = L9963E_VTREF_ON;
    for (i = 0u; i < L9963E_GPIOS; i++) {
        cfg->gpio.pin[i].mode = L9963E_GPIO_ANALOG_RATIO;
        cfg->gpio.pin[i].ut_limit = 9766u; /* 500/512 VTREF */
        cfg->gpio.pin[i].ot_limit = 98u;   /* 5/512 VTREF */
        cfg->gpio.pin[i].mask_fastchg_ot = true;
    }
}
#endif

int hil_run(void);

int main(void)
{
    return hil_run();
}
