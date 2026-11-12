# Migrating from the ST AutoDevKit driver (AEK_POW_BMS63EN)

The AutoDevKit components `aek_pow_bms63en_component_rla` (L9963E) and
`aek_com_isospi1_component_rla` (L9963T) are generated code for SPC5 only. This page maps
their functions to the library and lists what behaves differently.

A complete real migration is the AMS (`ams-master`, branch `feat/l9963e-lib`):
`source/wrapper/BMS63EN_lib.cpp` keeps the old wrapper API and implements it with this
library behind the flag `USE_L9963E_LIB`, so the application code did not change.

## Concepts that change

| ST driver | Library |
|---|---|
| global `AEK_POW_BMS63EN_Drv`, `param_conf[]` per device | one handle `l9963e_t` per chain + one `l9963e_config_t` (same values for all devices, written by broadcast and read back) |
| `spi_lld_*`, `pal_*`, `osal*` inside the driver | your port: `spi_xfer`, `time_us`, optional pins ([porting.md](porting.md)) |
| every read sent twice ("flush" + "answer") | pipelined transactions: n reads = n + 1 frames ([timing.md](timing.md)) |
| inter-frame delay hidden in the DSPI `DT` divider | computed from the chain (DS eq. 20), enforced by the library |
| functions return `void` or the raw value | every function returns `l9963e_status_t`, values via pointer |
| answers not checked | CRC, device/register echo, rolling counter, burst index, write echo |
| devices numbered from 1 (`AEK_POW_BMS63EN_DEVICE_ID(n)`) | same: 1..N, 0 = broadcast |
| raw register values + macros | generated `L9963E_<REG>_<FIELD>_MSK/_POS`, `L9963E_FIELD_GET/SET/VAL` |

## Function map

| ST function | Library |
|---|---|
| `AEK_POW_BMS63EN_cfg_objects_init`, `AEK_POW_BMS63EN_Start` | `l9963e_init(&h, &port, &cfg)` |
| `AEK_POW_BMS63EN_StartUpWKUP` + `AEK_POW_BMS63EN_ParameterConfiguration` | `l9963e_chain_start_blocking(&h)` (or `l9963e_chain_start` + `l9963e_chain_poll`) |
| `AEK_POW_BMS63EN_Stop` | `l9963e_chain_sleep(&h)` or `l9963e_soft_reset(&h, 0, true)` |
| `AEK_POW_BMS63EN_SPIReadRegister(drv, dev, reg)` | `l9963e_reg_read(&h, dev, reg, &value)` |
| several reads in a row | `l9963e_reg_read_multi()` or `l9963e_txn_*` |
| `AEK_POW_BMS63EN_SPIWriteRegister` | `l9963e_reg_write()`; read-modify-write: `l9963e_reg_update(&h, dev, reg, mask, value)` |
| `AEK_POW_BMS63EN_SPIBroadcastAccess` | `l9963e_reg_write(&h, 0, reg, value)` |
| `AEK_POW_BMS63EN_SPIBurstAccess` (0x78 / 0x7A / 0x7B) | `l9963e_meas_read_cells` / `l9963e_diag_read` / `l9963e_meas_read_aux` (decoded), raw: `l9963e_burst_read` |
| `AEK_POW_BMS63EN_SWReset` | `l9963e_soft_reset(&h, dev, true)` |
| `AEK_POW_BMS63EN_EnterSleepMode(dev)` | `l9963e_go_to_sleep(&h, dev)`; whole chain: `l9963e_chain_sleep` |
| `AEK_POW_BMS63EN_SetVCellOVThreshold` / `UV` | `cfg.vcell.ov_mv/uv_mv`, at run time `l9963e_limits_set_vcell` |
| `AEK_POW_BMS63EN_SetVBattOVThreshold` / `UV` | `cfg.vsum`, `l9963e_limits_set_vsum` |
| `AEK_POW_BMS63EN_SetVBattOVCThreshold` | `cfg.current.ovc_*`, `l9963e_current_set_limits` |
| `AEK_POW_BMS63EN_ConfigGPIO`, `SetGPIOModeAbsolute/Ratiometric` | `cfg.gpio.pin[].mode`, `l9963e_gpio_set_mode` |
| `AEK_POW_BMS63EN_SetGPIOOVThreshold` / `UV` | `cfg.gpio.pin[].ut_limit/ot_limit`, `l9963e_gpio_set_limits` (note the naming below) |
| `AEK_POW_BMS63EN_SetVTREF*` | `cfg.adc.vtref` |
| `AEK_POW_BMS63EN_EnableCommTimeout` / `Disable` | `cfg.chain.comm_timeout(_disable)`, `l9963e_set_comm_timeout` |
| `AEK_POW_BMS63EN_SetBalancingMode` | `cfg.balancing.mode`, `l9963e_bal_set_mode` |
| `AEK_POW_BMS63EN_Enable/DisableCellBalancing` | `l9963e_bal_set_cells(&h, dev, mask)` |
| `AEK_POW_BMS63EN_StartCellBalancing` / `Stop` | `l9963e_bal_start` / `l9963e_bal_stop`; all in one: `l9963e_bal_balance(&h, dev, mask)` |
| `AEK_POW_BMS63EN_GetBalancingStatus` | `l9963e_bal_info(&h, dev, &info)` (`info.state`, `info.selected`, timers) |
| `AEK_POW_BMS63EN_GetCellVoltMeasurement` | `l9963e_meas_read_cells` (`cells.uv[]`, microvolt) |
| `AEK_POW_BMS63EN_GetBatteryPackVoltMeasurement` | `cells.vsum_uv` (sum of cells) or `cells.vbatt_uv` (VBAT pin) |
| `AEK_POW_BMS63EN_GetVTREFVoltMeasurement` | `l9963e_meas_read_gpios` / `_aux` → `gpio.vtref_uv` |
| `AEK_POW_BMS63EN_GetNTCMeasurement` | `gpio.value[]` (1/10000 of VTREF) or `gpio.raw[]`; the NTC table stays in your application |
| `AEK_POW_BMS63EN_GetFaults1/2`, `GetVCELLOV/UVFaults`, `GetGPIOOTUTFaults`, `GetBALUVFaults` | `l9963e_diag_read(&h, dev, &faults)` (all at once, decoded) or the raw registers |
| `AEK_POW_BMS63EN_Get_Conf_OVL` | `cells.ovr_latch` or `faults.ovr_latch` |
| `AEK_COM_ISOSPI_EnableTransceiver` / `Comm` / `ConfigISOFreq` / `GetFault` | port pins: `pin_write(DIS/TXEN/ISOFREQ)`, `pin_read(FAULT)`; the library drives them itself |

## Things that behave differently on purpose

- **Units.** Voltages are integers in µV/mV, not floats in V. Temperatures of the die in m°C.
- **GPIO limit names.** ST calls the limits "over-voltage" (= cold NTC, *under*-temperature)
  and "under-voltage" (= hot NTC, *over*-temperature). The library names them by temperature:
  `ut_limit`, `ot_limit`.
- **Speed change.** ST needed `ConfigSlaveSpeedAll` + a manual SPI restart + pin change in the
  right order. `l9963e_set_iso_freq()` does all of it in the datasheet order.
- **Read-modify-write never re-sends command bits.** Changing one field of `BAL_1` does not
  restart balancing; changing `ADCV_CONV` does not start a conversion.
- **Errors are not swallowed.** A burst with a missing frame returns `L9963E_ERR_BURST`; the ST
  driver kept the old values.

## ST driver bugs you no longer have

Found while cross-checking (details: [errata.md](errata.md)):

- inverted "zero" masks OR-ed into DEV_GEN_CFG / FASTCH_BALUV (sets almost all bits),
- `SPIQueuedAccess` sends only the first frame,
- pack current two's complement computed as `~x - 1`,
- CELL12 timed-balancing threshold written into the CELL11 field,
- NSLAVE and TXAMP swapped in the ISOSPI pad list,
- `ADC_FILTER_SLEEP` and `ADC_FILTER_CYCLE` defined at the same bit position,
- no check of CRC, GSW, address echo; burst mismatches skipped silently.
