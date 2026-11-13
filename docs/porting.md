# Porting the library to a new MCU

The library is plain C99 without hardware access. Everything platform specific goes through
one struct, `l9963e_port_t` (`include/l9963e/l9963e_port.h`). This page explains every field.

**Requirement:** `unsigned int` must have at least 32 bits (ARM, PowerPC, RISC-V, x86/x64).
Register values are 18 bits wide and handled as `unsigned int` constants; 16-bit targets
(MSP430, AVR) are rejected at compile time by `l9963e_types.h`.
Working ports: [`examples/`](../examples) and, for the SPC58 of the AMS,
`ams-master/source/wrapper/L9963Port.cpp`.

## Checklist

1. SPI peripheral in master mode, 8-bit words, MSB first, **mode 1** (CPOL 0, CPHA 1: data is
   sampled on the falling clock edge). With an L9963T, check its CPOL/CPHA strapping. Up to a few
   MHz SPI clock is fine; isoSPI itself runs at 333 kbit/s or 2.66 Mbit/s.
2. Implement `spi_xfer` and `time_us` (required).
3. Implement the optional functions your board supports and set the matching `caps` flags.
4. Fill a `l9963e_config_t`, call `l9963e_init()` and `l9963e_chain_start_blocking()`.
5. Check `l9963e_get_stats()` after a few minutes of operation: `crc`, `echo`, `timeout`,
   `rolling` must stay at 0.

## The fields

| Field | Required | What it must do |
|---|---|---|
| `ctx` | – | any pointer you like; passed back as first argument of every callback (e.g. your SPI handle) |
| `spi_xfer(ctx, tx, rx, len)` | **yes** | one full-duplex transfer of `len` bytes inside **one chip-select window**: CS low, clock out `tx`, store `rx`, CS high. `len` is always a multiple of 5. Return `L9963E_OK` or `L9963E_ERR_PORT`. |
| `time_us(ctx)` | **yes** | free-running microsecond counter. May wrap around at 2^32. Any resolution works if you set `caps.time_res_us` to it (e.g. 20 for a 50 kHz timer): every minimum time and timeout is extended by one step. |
| `delay_us(ctx, us)` | no | wait about `us`. If NULL the library spins on `time_us`. It may return early (e.g. a tick-based delay that rounds down): the library measures with `time_us` afterwards and waits the rest. |
| `pin_write(ctx, pin, level)` | no | drive `L9963E_PIN_TXEN`, `_ISOFREQ`, `_TXAMP`, `_DIS` (only the pins whose `caps` flag is set are used) |
| `pin_read(ctx, pin)` | no | sample `L9963E_PIN_BNE` and `L9963E_PIN_FAULT` |
| `lock(ctx)` / `unlock(ctx)` | no | only if several threads/cores use the same chain; both or none |
| `log(ctx, level, msg)` | no | diagnostic text (failed transactions, start-up progress) |
| `caps` | **yes** | what the board can do, see below |

### `caps`

| Flag | Set it when |
|---|---|
| `phy` | `L9963E_PHY_L9963T` (MCU → L9963T → isoSPI) or `L9963E_PHY_DIRECT_SPI` (MCU → first L9963E with SPIEN = 1) |
| `has_txen` | the MCU drives the L9963T **TXEN** pin. Lets the library read the last answer without sending a new command. |
| `has_bne` | the MCU can read the L9963T **BNE** pin (answer queue not empty). Fastest mode: the library waits for BNE instead of worst-case times. Requires `has_txen`. |
| `has_isofreq` | the MCU drives the L9963T **ISOFREQ** pin. Required to run the chain fast. |
| `has_txamp` | the MCU drives **TXAMP** (high isoSPI amplitude). |
| `has_dis` | the MCU drives **DIS** (transceiver sleep). |
| `hw_inter_frame` | your SPI hardware already guarantees the inter-frame gap (e.g. a delay-after-transfer register set for the slowest case). The library then does not wait. Normally `false`. |
| `time_res_us` | resolution of `time_us()` in µs, 0 = exact. A 50 kHz timer has 20. Every wait is extended by it, so a coarse counter never shortens a datasheet minimum. |
| `pin_setup_ns` | time between a level change of TXEN/ISOFREQ/TXAMP/DIS and the next chip select, 0 = 2000 ns. The L9963T samples TXEN at NCS and needs TTXEN_DEGLITCH + its RC filter (≈ 1.4 µs, DS13590 §3.2.1.6). Increase it if your GPIO path is slower. |

The library picks the answer strategy from these flags (see [timing.md](timing.md)):

| Port has | Strategy |
|---|---|
| `spi_xfer` + `time_us` | pipelined: n reads cost n + 1 frames; the last answer is fetched with a harmless dummy frame |
| + TXEN | pipelined; the last answer is read from the L9963T queue with TXEN low (nothing is sent) |
| + TXEN + BNE | event driven: answers are read as soon as BNE says they arrived |

## Pitfalls

- **One chip-select window per call.** Some HALs toggle CS per byte or need "keep CS" flags; a
  burst read sends up to 18 frames (90 bytes) in one call when the PHY is direct SPI.
- **CS must really go high between calls.** The L9963T and L9963E latch a frame at the rising
  edge of NCS.
- **Pin levels before start-up:** DIS low (enabled), TXEN high, ISOFREQ low (slow). NSLAVE low
  for slave mode (strap or GPIO).
- **Coarse time base:** if `time_us()` counts in steps (e.g. 20 µs), set `time_res_us`. Without
  it the library may start a frame up to one step too early. `delay_us()` must never return
  early; with a coarse timer round the ticks up.
- **Do not add your own delays** between frames; the library computes the datasheet minimum
  and waits only the remaining time. Extra delays only make it slower.
- **Watchdog:** `l9963e_chain_start_blocking()` can take up to `cfg.timing.startup_timeout_ms`.
  Use `l9963e_chain_start()` + `l9963e_chain_poll()` in your main loop if that is too long.

## Testing a new port

1. Run the library's own tests on the host: `make test`.
2. On the target, start with `cfg.chain.n_devices = 1` and one device.
3. Read `L9963E_REG_DEV_GEN_CFG` of device 1 and compare with the reset value in
   [registers.md](registers.md).
4. Look at NCS, SCK and the isoSPI lines with an oscilloscope: one 40-bit frame per NCS window,
   the gap between frames as computed (`l9963e_get_timing(&h)->inter_frame_us`).
5. Then follow the hardware column of [test-matrix.md](test-matrix.md).
