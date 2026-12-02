## What happens

<!-- What did you do, what did you expect, what happened instead? -->

## Setup

| | |
|---|---|
| Library version / commit | |
| MCU and port | <!-- e.g. ESP32-S3 + l9963e-esp32 v0.2.1, STM32G4 own port --> |
| Chain | <!-- number of devices, L9963E silicon revision, ring yes/no --> |
| Transceiver / link | <!-- L9963T, BNE / TXEN / hardwired, isoSPI slow / fast --> |
| Configuration | <!-- relevant fields of l9963e_config_t --> |

## Evidence

<!-- Status codes returned, log output, a trace (trace/l9963e_trace_rec.c), scope shots.
     A failing unit or simulator test is the best bug report. -->

## Safety

- [ ] This can lead to wrong cell voltages / temperatures or a missed fault (please say so, we prioritise it).

/label ~bug
