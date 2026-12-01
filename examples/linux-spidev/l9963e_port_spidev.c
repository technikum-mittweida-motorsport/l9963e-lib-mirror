/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Linux port: /dev/spidevX.Y + CLOCK_MONOTONIC. For a Raspberry Pi or any Linux board with
 * an L9963T (or an L9963E with SPIEN = 1) on SPI.
 *
 * Pins (TXEN, ISOFREQ, ...) are left out to keep the example small: the library then uses
 * the pipelined strategy with a dummy frame and the slow link speed. Add pin_write with
 * libgpiod if your board routes them to GPIOs and set the caps flags.
 *
 * Build and run (Linux): make examples-linux && ./build/example/spidev /dev/spidev0.0
 */
#define _POSIX_C_SOURCE 200809L

#include <fcntl.h>
#include <linux/spi/spidev.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "l9963e/l9963e.h"

typedef struct {
    int fd;
} spidev_ctx_t;

static l9963e_status_t spidev_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    const spidev_ctx_t *c = (const spidev_ctx_t *)ctx;
    struct spi_ioc_transfer t;
    (void)memset(&t, 0, sizeof(t));
    t.tx_buf = (unsigned long)tx;
    t.rx_buf = (unsigned long)rx;
    t.len = (unsigned int)len;
    t.cs_change = 0; /* one chip-select window for the whole transfer */
    return (ioctl(c->fd, SPI_IOC_MESSAGE(1), &t) < 0) ? L9963E_ERR_PORT : L9963E_OK;
}

static uint32_t spidev_time_us(void *ctx)
{
    struct timespec ts;
    (void)ctx;
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u);
}

static void spidev_delay_us(void *ctx, uint32_t us)
{
    struct timespec ts;
    (void)ctx;
    ts.tv_sec = (time_t)(us / 1000000u);
    ts.tv_nsec = (long)(us % 1000000u) * 1000L;
    (void)nanosleep(&ts, NULL); /* may sleep longer, never shorter: fine for the library */
}

static void spidev_log(void *ctx, l9963e_log_level_t level, const char *msg)
{
    (void)ctx;
    fprintf(stderr, "l9963e[%d]: %s\n", (int)level, msg);
}

int main(int argc, char **argv)
{
    static spidev_ctx_t ctx;
    static l9963e_t chain;
    l9963e_port_t port;
    l9963e_config_t cfg;
    l9963e_cells_t cells;
    const char *dev = (argc > 1) ? argv[1] : "/dev/spidev0.0";
    uint8_t mode = SPI_MODE_1;
    uint32_t speed = 1000000u;
    uint8_t bits = 8u;
    uint8_t d;

    ctx.fd = open(dev, O_RDWR);
    if (ctx.fd < 0) {
        perror(dev);
        return 1;
    }
    (void)ioctl(ctx.fd, SPI_IOC_WR_MODE, &mode);
    (void)ioctl(ctx.fd, SPI_IOC_WR_BITS_PER_WORD, &bits);
    (void)ioctl(ctx.fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed);

    (void)memset(&port, 0, sizeof(port));
    port.ctx = &ctx;
    port.spi_xfer = spidev_xfer;
    port.time_us = spidev_time_us;
    port.delay_us = spidev_delay_us;
    port.log = spidev_log;
    port.caps.phy = L9963E_PHY_L9963T;

    l9963e_config_default(&cfg);
    cfg.chain.n_devices = 1u;           /* adapt to your chain */
    cfg.cells.enable_mask = 0x3FFFu;

    if (l9963e_init(&chain, &port, &cfg) != L9963E_OK || l9963e_chain_start_blocking(&chain) != L9963E_OK) {
        fprintf(stderr, "start failed: %s\n", l9963e_status_str(l9963e_last_error(&chain).status));
        return 1;
    }
    (void)l9963e_meas_start(&chain, 0u, NULL);
    (void)l9963e_meas_wait(&chain, 0u);
    for (d = 1u; d <= cfg.chain.n_devices; d++) {
        if (l9963e_meas_read_cells(&chain, d, &cells) == L9963E_OK) {
            printf("device %u cell 1: %lu uV\n", d, (unsigned long)cells.uv[0]);
        }
    }
    (void)l9963e_chain_sleep(&chain);
    (void)close(ctx.fd);
    return 0;
}
