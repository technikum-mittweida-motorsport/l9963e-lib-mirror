# Examples

| Folder | What | Built in CI |
|---|---|---|
| [`host-sim/`](host-sim/main.c) | complete flow (configure, start, measure, balance, faults) against the chip simulator. Start here. | yes: `make example` |
| [`linux-spidev/`](linux-spidev/l9963e_port_spidev.c) | port + small program for Linux `/dev/spidevX.Y` (e.g. Raspberry Pi) | yes (Linux): `make examples-linux` |
| [`stm32/`](stm32/l9963e_port_stm32.c) | port for STM32Cube HAL with TXEN/BNE/ISOFREQ/DIS pins | no (needs the Cube headers) |
| ESP32 (Arduino / ESP-IDF, PlatformIO) | separate port library [l9963e-esp32](https://git.hs-mittweida.de/tmm-racedeveloping/software/accumulator-management-system/l9963e-esp32), example project [l9963e-esp32-example](https://git.hs-mittweida.de/tmm-racedeveloping/software/accumulator-management-system/l9963e-esp32-example) | in their own CI (`pio ci`) |
| [`spc5/`](spc5/l9963e_port_spc5.c) | port for SPC5 low-level drivers in C | no (needs the SPC5 components) |

The production port of the TMM AMS (SPC58EC80, C++) is
`ams-master/source/wrapper/L9963Port.cpp`, its use of the library
`ams-master/source/wrapper/BMS63EN_lib.cpp`.

How to write your own port: [docs/porting.md](../docs/porting.md).
