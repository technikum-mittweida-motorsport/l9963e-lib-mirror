# Timing: frames, gaps and why nothing is sent twice

This page explains how the library talks to the chain and where every waiting time comes
from. You do not need it to use the library, but it helps when you look at the bus with an
oscilloscope.

## Frames and the out-of-frame answer

Every message is one 40-bit frame (5 bytes, CRC6 at the end). A command travels up the chain
to its device; the answer comes back down. Because the frame is already finished when the
answer is ready, **the answer to command N arrives while the MCU sends frame N+1**
(DS §4.2.4, *out-of-frame*).

Older drivers solve this by sending every read twice ("flush" + "answer"). The library instead
treats the bus as a pipeline: a transaction of n accesses costs n + 1 frames, and the extra
frame is avoided altogether when TXEN is available.

```mermaid
sequenceDiagram
    participant MCU
    participant Chain as L9963T + chain
    Note over MCU,Chain: transaction: read A, read B, write C
    MCU->>Chain: frame 1: READ A
    MCU->>Chain: frame 2: READ B
    Chain-->>MCU: (during frame 2) answer A
    MCU->>Chain: frame 3: WRITE C
    Chain-->>MCU: (during frame 3) answer B
    MCU->>Chain: frame 4: fetch only (TXEN low, nothing transmitted)
    Chain-->>MCU: answer C (write echo, checked)
```

Each answer is checked against the command it belongs to: CRC, device number, register
address, written value (write echo), and the **rolling counter** (bit 24 of the global status
word mirrors the toggling bit of its command, DS §4.11.24). A shifted or stale answer is
therefore detected, never silently used.

## How the last answer is collected

| Port | How | Cost |
|---|---|---|
| L9963T with TXEN | one SPI frame with TXEN = 0: the L9963T returns the next queued answer and transmits nothing | no extra isoSPI frame |
| L9963T with TXEN and BNE | as above, but the library waits for BNE (answer arrived) instead of the worst-case time | fastest |
| L9963T without TXEN | a frame with a deliberately wrong CRC: the chain ignores it, the L9963T returns the queued answer | one frame without effect |
| direct SPI (SPIEN = 1) | a harmless read (NOP) as required by the datasheet | one extra read |

## The inter-frame gap (DS §6.11.5, equation 20)

Two commands must be far enough apart that the first answer has travelled through the whole
chain before the next command starts:

```
T_IF,min = 2 · [ N · (T_wire + T_bit/3) + 41 · T_bit ] + T_answer

  N        devices in the chain
  T_bit    bit time: 375 ns (fast, 2.66 Mbit/s) or 3 µs (slow, 333 kbit/s)
  T_wire   3.335 ns · sqrt(eps_r) · length[m]   (longest cable between two nodes)
  T_answer answer delay of a device: 4.5 µs (fast) or 9 µs (slow)
```

ST recommends a factor of 1.5 on top (`cfg.timing.safety_permille = 1500`). The library
computes this once in integer picoseconds (`l9963e_timing_compute()`, `l9963e_get_timing()`).

| Chain (2 m cable, PE) | slow: formula / used | fast: formula / used |
|---|---|---|
| 1 device | 257.0 µs / 386 µs | 35.5 µs / 54 µs |
| 10 devices | 275.2 µs / 413 µs | 38.0 µs / 57 µs |
| 14 devices (datasheet example) | 283.3 µs / 425 µs | 39.0 µs / 59 µs |
| 31 devices | 317.6 µs / 477 µs | 43.6 µs / 66 µs |

The datasheet's own example states 282 µs / 38.25 µs for 14 devices; equation (20) evaluated
literally gives 283.28 µs / 39.03 µs (see [errata.md](errata.md), E1). The library uses the
equation, i.e. the slightly longer value.

**The gap is a deadline, not a sleep.** The library remembers when the last command left and
waits only for the *remaining* time before the next one. If your application did something
else in between, it does not wait at all. Frames that only read the L9963T queue (TXEN = 0)
do not travel through the chain and need no gap.

## Bursts

Burst commands return a whole block of registers (DS §4.2.4.2):

| Command | Frames | Content |
|---|---|---|
| 0x78 | 18 | all cell voltages, stack voltage, flags (`l9963e_meas_read_cells`) |
| 0x7A | 13 | all fault and diagnostic flags (`l9963e_diag_read`) |
| 0x7B | 14 | GPIO/NTC, VTREF, current, coulomb counter, chip temperature (`l9963e_meas_read_aux`) |

After the burst command the chain needs 400 µs (fast) / 3 ms (slow) before the answer is
complete; the L9963T stores up to 20 frames, so all of them are then read in a row. Every
frame carries its index; a missing or repeated frame is reported as `L9963E_ERR_BURST`
(and the burst repeated) instead of shifting the data by one.

## Changing the speed

The chain always starts slow. `l9963e_set_iso_freq()` switches at run time in the order the
datasheets require (L9963T §4.4, L9963E §4.1.2.2):

```mermaid
sequenceDiagram
    participant MCU
    participant T as L9963T
    participant E as all L9963E
    MCU->>T: 1. ISOFREQ pin to the new speed
    Note over T: next transmitted frame still uses the old speed,<br/>received answers already the new one
    MCU->>E: 2. broadcast DEV_GEN_CFG iso_freq_sel (old speed, old gap)
    Note over MCU: 3. timing switches to the new gap
    MCU->>E: 4. per-device DEV_GEN_CFG (top unit: farthest unit, ISOH off)
```

After an MCU reset the L9963T pin falls back to slow while the chain may still run fast.
The start-up therefore probes both speeds before it decides to reset and re-address.

## Wake-up and addressing

1. A frame wakes the first device; it needs TWAKEUP = 2 ms (`cfg.timing.wakeup_us`).
2. For X = 1..N: broadcast `chip_ID = X`, `isotx_en_h = 1`. Only the first unaddressed
   device takes the ID and opens its upper port, which wakes the next one.
3. Read back device X to confirm.
4. Switch to the configured speed, configure the top unit, write and verify the configuration.

`l9963e_chain_start()` does this as a state machine (`l9963e_chain_poll()` in your loop);
`l9963e_chain_start_blocking()` is the same in one call.
