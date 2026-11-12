# l9963e-lib

Hardware-independent C99 driver for the **ST L9963E** battery monitoring IC and the
**L9963T** isoSPI transceiver, with an optional header-only C++11 wrapper.

> Status: **M1 – foundation.** Frame/CRC layer, timing model and the complete register map
> are done and tested. Transport, chain management and all device features follow
> (see [Roadmap](#roadmap)).

## Why another L9963E driver?

| | ST AutoDevKit driver | this library |
|---|---|---|
| Platform | SPC5 only (`spi_lld`, `pal`, `osal`) | any MCU: you provide `spi_xfer` + `time_us` |
| Answer validation | none (CRC, echo, GSW ignored) | CRC, device/address echo, GSW, special frames, burst index |
| Inter-frame delay | hidden in SPI clock dividers / fixed waits | computed from the chain geometry (DS eq. 20) |
| Out-of-frame protocol | "send everything twice" | transaction queue: n reads in n+1 frames, or none extra with L9963T BNE |
| Errors | `void` functions | every call returns `l9963e_status_t` |
| Endianness | – | no C bit-fields, verified on big-endian PowerPC |
| Tests | – | Unity unit tests, Python reference model, fuzzing, MISRA, mutation testing |

## Layout

```
include/l9963e/   public headers (C99)
src/              implementation
tools/regsgen/    registers.yaml (source of truth) -> generated l9963e_regs.h, docs/registers.md
test/             independent test suite (unit, sim, hil, fuzz, py, traces)
docs/             documentation
```

## Build and test

Requirements: GCC (or Clang), GNU make, Python 3.10+ for generators and model tests.

```sh
python -m venv .venv && .venv/bin/pip install pypdf pyyaml pytest hypothesis cffi jinja2 gcovr
make            # strict library build + all unit tests
make py         # Python reference-model tests (Hypothesis)
make fuzz       # standalone fuzzer (libFuzzer variant: make fuzz-libfuzzer)
make coverage   # line coverage
make misra      # MISRA C:2012 (cppcheck addon)
make cross PPC_GCC=/path/to/ppc-freevle-eabi-gcc   # big-endian target build check
```

On Windows use `mingw32-make` from Git Bash.

## Using the register map

```c
#include "l9963e/l9963e_regs.h"
#include "l9963e/l9963e_types.h"

uint32_t v = L9963E_DEV_GEN_CFG_RESET;
v = L9963E_FIELD_SET(v, L9963E_DEV_GEN_CFG_ISO_FREQ_SEL, 3u);   /* fast isoSPI */
uint32_t id = L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_CHIP_ID);
```

All 92 registers and 600 fields are generated from `tools/regsgen/registers.yaml`, which was
extracted from DS13636 Rev 12 and cross-checked against two independent register descriptions.
See [docs/registers.md](docs/registers.md).

## Documentation

- [docs/registers.md](docs/registers.md) – register reference (generated)
- [docs/errata.md](docs/errata.md) – datasheet inconsistencies and field reports
- [docs/testing.md](docs/testing.md) – test strategy and how to run each test type
- [docs/test-matrix.md](docs/test-matrix.md) – SW/HW test status per public function

## Roadmap

| Milestone | Content | State |
|---|---|---|
| M1 | frame/CRC, timing model, register map, test infrastructure | done |
| M2 | chain simulator, link layer (3 strategies), register access with shadow cache | |
| M3 | configuration, wake-up/addressing, recovery, measurements, bursts | |
| M4 | balancing, GPIO/NTC, coulomb counter, thresholds | |
| M5 | diagnostics, BIST, open-wire, NVM | |
| M6 | C++ wrapper, full documentation, examples, HIL runner | |

## Licence

TBD by the TMM software team.
