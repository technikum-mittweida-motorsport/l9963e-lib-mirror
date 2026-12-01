/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * SPC5 port (SPC5Studio / AutoDevKit low-level drivers), reference implementation in C.
 *
 * The production version for the TMM AMS (SPC58EC80) is C++:
 * ams-master/source/wrapper/L9963Port.cpp. This file shows the same in plain C.
 *
 * - SPI: spi_lld_exchange() on a DSPI with hardware chip select. The DSPI keeps PCS
 *   asserted between the bytes (PUSHR CONT) and releases it after the last byte (EOQ),
 *   so one call = one chip-select window, as the library requires.
 *   The CTAR "delay after transfer" (DT) can stay small: the library waits the
 *   datasheet inter-frame time itself.
 * - time: osalThreadGetMicroseconds() or an STM channel at 1 MHz
 * - pins: pal_lld_setpad/clearpad/readpad
 *
 * Not compiled in CI (needs the SPC5 component headers).
 */
#include "components.h" /* SPC5Studio: spi_lld, pal_lld, osal */

#include "l9963e/l9963e.h"

/* ---- adapt to your board (AMS master: board.h AEK_COM_ISOSPI1Board0_CN2_*) -------- */
#define L9963_SPI (&SPID6)
extern SPIConfig spi_config_l9963;           /* DSPI config: master, 8 bit, mode 1, PCS0 */
#define L9963_TXEN_PORT PORT_A
#define L9963_TXEN_PAD 4u
#define L9963_FREQ_PORT PORT_E
#define L9963_FREQ_PAD 11u
#define L9963_DIS_PORT PORT_A
#define L9963_DIS_PAD 1u
#define L9963_FAULT_PORT PORT_A
#define L9963_FAULT_PAD 0u
/* ------------------------------------------------------------------------------------ */

static l9963e_status_t spc5_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    (void)ctx;
    spi_lld_exchange(L9963_SPI, len, (void *)tx, rx);
    return L9963E_OK;
}

static uint32_t spc5_time_us(void *ctx)
{
    (void)ctx;
    return osalThreadGetMicroseconds();
}

static void spc5_delay_us(void *ctx, uint32_t us)
{
    (void)ctx;
    osalThreadDelayMicroseconds(us);
}

static void spc5_pad(uint8_t port, uint8_t pad, bool level)
{
    if (level) {
        pal_lld_setpad(port, pad);
    } else {
        pal_lld_clearpad(port, pad);
    }
}

static void spc5_pin_write(void *ctx, l9963e_pin_t pin, bool level)
{
    (void)ctx;
    switch (pin) {
    case L9963E_PIN_TXEN: spc5_pad(L9963_TXEN_PORT, L9963_TXEN_PAD, level); break;
    case L9963E_PIN_ISOFREQ: spc5_pad(L9963_FREQ_PORT, L9963_FREQ_PAD, level); break;
    case L9963E_PIN_DIS: spc5_pad(L9963_DIS_PORT, L9963_DIS_PAD, level); break;
    default: break;
    }
}

static bool spc5_pin_read(void *ctx, l9963e_pin_t pin)
{
    (void)ctx;
    return (pin == L9963E_PIN_FAULT) && (pal_lld_readpad(L9963_FAULT_PORT, L9963_FAULT_PAD) != 0u);
}

const l9963e_port_t l9963e_port_spc5 = {
    NULL,
    spc5_xfer,
    spc5_time_us,
    spc5_delay_us,
    spc5_pin_write,
    spc5_pin_read,
    NULL, NULL,
    NULL,
    /* BNE not used: on the AMS master PCB the BNE pad is configured as an output */
    { L9963E_PHY_L9963T, true, false, true, false, true, false },
};

/** Start the DSPI and set the static L9963T levels; call before l9963e_init(). */
void l9963e_port_spc5_init(void)
{
    spc5_pad(L9963_DIS_PORT, L9963_DIS_PAD, false);   /* transceiver on */
    spc5_pad(L9963_TXEN_PORT, L9963_TXEN_PAD, true);  /* transmit */
    spc5_pad(L9963_FREQ_PORT, L9963_FREQ_PAD, false); /* slow */
    spi_lld_start(L9963_SPI, &spi_config_l9963);
}
