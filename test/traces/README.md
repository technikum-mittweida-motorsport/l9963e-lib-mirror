# Recorded traces

A trace is the complete bus traffic of one session (every SPI transfer with its answer,
every pin access, every delay), written by the recorder in `trace/l9963e_trace.h`.
Replayed on the host, the library must send exactly the recorded frames. Traces taken on
real hardware - including disturbed frames - thus become permanent regression tests.

## Recording on the target

```c
#include "l9963e_trace.h"

static l9963e_trace_rec_t rec;

static void to_uart(void *user, const char *line)   /* or SD card, RAM buffer, ... */
{
    (void)user;
    uart_write_line(line);                             /* your output, one line + newline */
}

l9963e_trace_rec_init(&rec, &my_port, to_uart, NULL);
l9963e_init(&chain, l9963e_trace_rec_port(&rec), &cfg); /* instead of &my_port */
```

The recorder is plain C99 without stdio or heap (`trace/l9963e_trace_rec.c`); add it to the
target build. In the AMS: wrap `L9963Port::get()` in `BMS63EN_lib.cpp` and print the lines with
the log/serial output. A full start-up with 10 devices is a few thousand lines; record only
the part you want to keep.

## Turning a trace into a test

1. Save the log as `test/traces/<what>.trace` (lines starting with `#`, `C`, `X`, `W`, `R`,
   `D`, `E`; other lines are not allowed).
2. Write a test in `test/sim/` that loads the file, calls `l9963e_trace_replay_init()` and runs
   **the same library calls with the same configuration** as on the target
   (`test/sim/test_trace.c` shows the pattern).
3. Assert the results (cell voltages, faults, status codes) and
   `l9963e_trace_replay_complete()`.

If a library change alters the traffic, the replay stops at the first different frame and
`rp.error` names the trace line.

## Format

```
# l9963e trace v1
C <phy> <txen> <bne> <isofreq> <txamp> <dis> <hw_inter_frame>
X <t_us> <tx hex> <rx hex>       one spi_xfer (one chip-select window)
W <pin> <level>                  pin_write  (pin numbers: l9963e_pin_t)
R <pin> <level>                  pin_read result
D <us>                           delay
E <status>                       spi_xfer failed
```
