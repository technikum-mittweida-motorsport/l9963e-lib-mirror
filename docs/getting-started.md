# Getting started

This page takes you from zero to your first cell voltage. No prior knowledge of the L9963E is
assumed; the terms are explained on the way.

## 1. What the parts do

```
 MCU ──SPI──► L9963T ══isoSPI══► L9963E #1 ══isoSPI══► L9963E #2 ══ ... ══► L9963E #N
             (transceiver)       (bottom device)                          (top device)
```

- **L9963E**: battery monitor for 4–14 cells in series. It measures every cell voltage, 7 GPIO
  inputs (usually NTC temperature sensors), the stack voltage and a current. It can discharge
  single cells through a resistor (*passive balancing*) and checks itself and the wiring.
- **isoSPI**: a two-wire differential link through a transformer. It isolates the high-voltage
  battery from the MCU. Several L9963E are connected one after the other: a **chain**.
- **L9963T**: turns the MCU's normal SPI into isoSPI. Optional: an L9963E can also talk SPI
  directly (`L9963E_PHY_DIRECT_SPI`).
- **Device number**: every L9963E in the chain gets a number 1..N during start-up (1 = closest
  to the MCU). Number **0 means "all devices"** (broadcast).
- **Frame**: every message is exactly 40 bits (5 bytes). The answer to a command comes back
  with the **next** frame (*out-of-frame*). You never have to deal with that: the library does.

## 2. What you provide: the port

The library never touches hardware itself. You give it a small struct of functions, the
**port** (`include/l9963e/l9963e_port.h`). Minimum:

```c
static l9963e_status_t my_spi(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    /* chip select low, send len bytes from tx while receiving into rx, chip select high */
    return L9963E_OK;
}

static uint32_t my_time_us(void *ctx) { return micros(); /* free-running microseconds */ }

static const l9963e_port_t port = {
    .spi_xfer = my_spi,
    .time_us = my_time_us,
    .caps = { .phy = L9963E_PHY_L9963T },
};
```

Pins (TXEN, ISOFREQ, BNE, ...), delays, locking and logging are optional and make it better.
Step-by-step guide: [porting.md](porting.md). Complete ports: [`examples/`](../examples).

## 3. Configure, start, measure

```c
#include "l9963e/l9963e.h"

static l9963e_t chain;      /* the library handle: one per chain, keep it alive */

void bms_init(void)
{
    l9963e_config_t cfg;
    l9963e_config_default(&cfg);          /* safe defaults, then change what you need */
    cfg.chain.n_devices = 4;              /* 4 L9963E in the chain */
    cfg.cells.enable_mask = 0x3FFF;       /* all 14 cells connected (bit n = cell n+1) */
    cfg.vcell.ov_mv = 4200;               /* chip-side cell limits */
    cfg.vcell.uv_mv = 2800;

    l9963e_config_error_t err;
    if (l9963e_config_validate(&cfg, &err) != L9963E_OK) {
        printf("config: %s: %s\n", err.field, err.reason);   /* e.g. "cells.enable_mask: ..." */
        return;
    }
    l9963e_init(&chain, &port, &cfg);

    /* wake up, number the devices, write + verify the configuration */
    l9963e_status_t st = l9963e_chain_start_blocking(&chain);
    if (st != L9963E_OK) {
        printf("start failed: %s, found mask 0x%lx\n", l9963e_status_str(st),
               (unsigned long)l9963e_chain_found_mask(&chain));
    }
}

void bms_cycle(void)
{
    l9963e_cells_t cells;
    l9963e_meas_start(&chain, 0, NULL);   /* 0 = all devices convert at the same time */
    l9963e_meas_wait(&chain, 0);          /* until the conversion is done */
    for (uint8_t dev = 1; dev <= 4; dev++) {
        if (l9963e_meas_read_cells(&chain, dev, &cells) == L9963E_OK) {
            printf("dev %u cell 1: %lu uV\n", dev, (unsigned long)cells.uv[0]);
        }
    }
}
```

The same in C++ ([`cpp/l9963e.hpp`](../cpp/l9963e.hpp)):

```cpp
L9963E::Config cfg;
cfg.devices(4).cells(0x3FFF).vcellLimits(2800, 4200);
L9963E::Chain chain(port, cfg);
chain.start();
chain.convert();
l9963e_cells_t cells;
chain.device(1).readCells(cells);
```

## 4. Every call returns a status

`L9963E_OK` means the answer arrived and was checked (CRC, device and register echo, rolling
counter). Anything else tells you what went wrong: `l9963e_status_str(st)` gives the text,
`l9963e_last_error(&chain)` the device and register. Failed transactions are already repeated
`cfg.timing.retries` times before you see an error. Details: [diagnostics.md](diagnostics.md).

## 5. Try it without hardware

The repository contains a chip simulator. The host example runs the code above against it:

```sh
make example        # builds and runs examples/host-sim
```

## Where to go next

| I want to ... | read |
|---|---|
| write the port for my MCU | [porting.md](porting.md) |
| understand every configuration field | [configuration.md](configuration.md) |
| understand frames, delays and why nothing is sent twice | [timing.md](timing.md) |
| read faults, run self tests, handle errors | [diagnostics.md](diagnostics.md) |
| replace the ST AutoDevKit driver | [migration-from-st.md](migration-from-st.md) |
| look up a register | [registers.md](registers.md) |
| run or extend the tests | [testing.md](testing.md) |
