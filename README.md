# l9963e-lib

Hardware-independent C99 driver for the **ST L9963E** battery monitoring IC and the
**L9963T** isoSPI transceiver, with an optional header-only C++11 wrapper.

All L9963E functions are implemented and tested in software (chip simulator, Python
reference model, fuzzing); hardware tests per function are tracked in
[docs/test-matrix.md](docs/test-matrix.md). First user: the TMM AMS (SPC58, branch
`feat/l9963e-lib`, flag `USE_L9963E_LIB`).

## Why another L9963E driver?

| | ST AutoDevKit driver | this library |
|---|---|---|
| Platform | SPC5 only (`spi_lld`, `pal`, `osal`) | any MCU: you provide `spi_xfer` + `time_us` |
| Answer validation | none (CRC, echo, GSW ignored) | CRC, device/address echo, rolling counter, GSW, special frames, burst index |
| Inter-frame delay | hidden in SPI clock dividers / fixed waits | computed from the chain geometry (DS eq. 20), waited only as long as needed |
| Out-of-frame protocol | "send everything twice" | pipelined transactions: n reads in n+1 frames, no extra frame with TXEN |
| Configuration | per-device structs, partly hard-coded | one struct in physical units, validated, written by broadcast and read back |
| Errors | `void` functions | every call returns `l9963e_status_t` |
| Endianness | – | no C bit-fields, built warning-free for big-endian PowerPC (GCC 4.9.4) |
| Dual access ring | – | second L9963T at the top, per-device routing, automatic failover on an open cable |
| Tests | – | Unity + simulator, C++ wrapper tests, Python/Hypothesis model, fuzzing, MISRA, mutation testing |

## Quick start

```c
#include "l9963e/l9963e.h"

l9963e_t chain;
l9963e_config_t cfg;
l9963e_config_default(&cfg);
cfg.chain.n_devices = 4;
cfg.cells.enable_mask = 0x3FFF;

l9963e_init(&chain, &my_port, &cfg);         /* my_port: docs/porting.md */
l9963e_chain_start_blocking(&chain);         /* wake-up, addressing, config + read-back */

l9963e_meas_start(&chain, 0, NULL);          /* all devices convert at once */
l9963e_meas_wait(&chain, 0);
l9963e_cells_t cells;
l9963e_meas_read_cells(&chain, 1, &cells);   /* cells.uv[0] = cell 1 of device 1 in uV */
```

Without hardware: `make example` runs this against the simulator. Step by step:
[docs/getting-started.md](docs/getting-started.md).

## Documentation

| Document | For |
|---|---|
| [getting-started.md](docs/getting-started.md) | first steps, terms, first measurement |
| [porting.md](docs/porting.md) | writing the port for a new MCU |
| [configuration.md](docs/configuration.md) | every configuration field with unit and default |
| [timing.md](docs/timing.md) | frames, inter-frame delay, answer strategies, bursts, speed change |
| [diagnostics.md](docs/diagnostics.md) | status codes, counters, faults, self tests, NVM |
| [ring.md](docs/ring.md) | dual access ring: second L9963T at the top, failover on an open cable |
| [migration-from-st.md](docs/migration-from-st.md) | replacing the ST AutoDevKit driver |
| [registers.md](docs/registers.md) | register reference (generated) |
| [errata.md](docs/errata.md) | datasheet inconsistencies, bugs found in other drivers |
| [testing.md](docs/testing.md), [test-matrix.md](docs/test-matrix.md) | test strategy, SW/HW status per function |
| [plan.md](docs/plan.md), [status.md](docs/status.md) | project plan and progress (German) |

## Layout

```
include/l9963e/   public C99 headers (l9963e.h includes everything)
src/              implementation
cpp/l9963e.hpp    header-only C++11 wrapper (no heap, exceptions, RTTI)
sim/              chip + L9963T simulator (used by the tests, usable as a port)
examples/         ports and example programs (host simulator, SPC5, STM32, Linux spidev)
tools/regsgen/    registers.yaml (source of truth) -> l9963e_regs.h, docs/registers.md
test/             unit, sim, cpp, py, fuzz, hil, traces
docs/             documentation
```

## PlatformIO

The repository is a PlatformIO library (`library.json`; only `src/` and `include/` are compiled).
For the ESP32 use the port library [l9963e-esp32](https://git.hs-mittweida.de/tmm-racedeveloping/software/accumulator-management-system/l9963e-esp32),
which pulls this library in and provides SPI, timer and pins:

```ini
lib_deps = https://git.hs-mittweida.de/tmm-racedeveloping/software/accumulator-management-system/l9963e-esp32.git#v0.1.0
```

On other MCUs depend on this repository directly and write the port yourself
([porting.md](docs/porting.md)):

```ini
lib_deps = https://git.hs-mittweida.de/tmm-racedeveloping/software/accumulator-management-system/l9963e-lib.git#v0.10.0
; optional: compile-time options in the project's include/ (-I include: PlatformIO does not
; pass the project include/ to libraries)
build_flags = -I include -DL9963E_USER_CFG_FILE=\"l9963e_user_cfg.h\"
```

C++ wrapper: `#include "l9963e/l9963e.hpp"`. Ready-made ESP32 project:
[l9963e-esp32-example](https://git.hs-mittweida.de/tmm-racedeveloping/software/accumulator-management-system/l9963e-esp32-example).

## Build and test

Requirements: GCC/G++ (or Clang), GNU make, Python 3.10+ for generators and model tests.

```sh
python -m venv .venv && .venv/bin/pip install pypdf pyyaml pytest hypothesis cffi jinja2 gcovr
make            # strict library build + all unit, simulator and C++ tests
make example    # run the host example against the simulator
make py         # Python reference-model tests (Hypothesis)
make fuzz       # standalone fuzzer (libFuzzer variant: make fuzz-libfuzzer)
make coverage   # line coverage
make misra      # MISRA C:2012 (cppcheck addon)
make cross PPC_GCC=/path/to/ppc-freevle-eabi-gcc   # big-endian target build check (C + C++ wrapper)
```

On Windows use `mingw32-make` from Git Bash.

## Using the register map directly

```c
uint32_t v = L9963E_DEV_GEN_CFG_RESET;
v = L9963E_FIELD_SET(v, L9963E_DEV_GEN_CFG_ISO_FREQ_SEL, 3u);   /* fast isoSPI */
uint32_t id = L9963E_FIELD_GET(v, L9963E_DEV_GEN_CFG_CHIP_ID);
```

All 92 registers and 600 fields are generated from `tools/regsgen/registers.yaml`, extracted
from DS13636 Rev 12 and cross-checked against two independent register descriptions.

## Roadmap

| Milestone | Content | State |
|---|---|---|
| M1 | frame/CRC, timing model, register map, test infrastructure | done |
| M2 | chain simulator, link layer, register access with shadow copy | done |
| M3 | configuration, wake-up/addressing, recovery, measurements, bursts | done |
| M4 | balancing, GPIO/NTC, coulomb counter, thresholds | done |
| M5 | diagnostics, BIST, open-wire, NVM | done |
| M6 | C++ wrapper, documentation, examples, trace recorder, HIL runner | done |
| M7 | AMS migration (feature flag) | done, hardware tests pending |
| M8 | dual access ring (second L9963T at the top, failover) | done in the simulator, hardware test pending |

## License

GPL-3.0-or-later, see [LICENSE](LICENSE) and [LICENSE-TMM.md](LICENSE-TMM.md).
Use it freely in your own car, bench or product; if you pass it on, do that under
the GPL. Written by Moritz Kockert for Formula Student Team TMM; `LICENSE-TMM.md`
requires keeping that attribution (GPLv3 section 7b) and grants one additional
permission, the TMM Beer Tribute.

The Unity test framework in `test/vendor/unity` is © Mike Karlesky, Mark VanderVoord
and Greg Williams under the MIT License (`test/vendor/unity/LICENSE.txt`).
