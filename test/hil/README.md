# Hardware-in-the-loop tests

`test_hil.c` contains Unity tests that run against a **real** chain: start-up, configuration
read-back, cell voltages (burst = single registers), VTREF/GPIO, self test and open-wire,
speed switch, balancing (with an operator question), sleep/restart, communication timeout, timed and silent
balancing, trimming/NVM read and the FAULT line. They do not write the NVM and leave the chain
asleep. A full run takes about 2.5 minutes.

The same file is built for the host against the simulator (`make hil-sim`, part of
`make test`), so the test code is checked on every push.

## Running on a target

1. Implement the functions of [`hil.h`](hil.h) for your board:
   `hil_port()` (your port, SPI started), `hil_prepare()` (before each test),
   `hil_putc()` / `hil_getc()` (UART).
2. Set the chain under test: `-DHIL_N_DEVICES=4 -DHIL_CELL_MASK=0x3FFF`, or
   `-DHIL_EXTERN_CONFIG=1` and define `const uint8_t hil_n_devices` and
   `const uint16_t hil_cell_mask` in your code.
   Recommended: also `-DHIL_APP_CONFIG=1` and implement `hil_app_config(l9963e_config_t *)`
   with the configuration your product really uses. Without it the tests run with
   `l9963e_config_default()` (amplitude, filters, GPIO limits … then differ from the product).
3. Build `test_hil.c`, `hil_common.c`, `test/vendor/unity/unity.c` (with
   `UNITY_OUTPUT_CHAR(c)` = `hil_putc(c)`) and the library for the target, call `hil_run()`.
4. Read the protocol on the UART. Interactive steps print `>>> ACTION`, `>>> EXPECTED` and
   wait for `y` / `n`.

**TMM AMS:** already integrated. Set `USE_L9963E_LIB true`, start the LV test menu (debug1
pin) and press `4`. Files: `ams-master/source/test/lv/lv_test_l9963e_hil.c` and
`lv_test_l9963e.cpp`. The AMS uses `HIL_APP_CONFIG`: the tests run with
`L9963Config::fill()`, i.e. exactly the configuration of the firmware.

## What each test proves

| Test | Proves | Matrix rows |
|---|---|---|
| `start_finds_every_device` | wake-up, addressing, configuration with read-back | chain start, config_apply |
| `configuration_read_back` | every configuration register equals what the library wrote | shadow_verify, reg_read |
| `cell_voltages_plausible_and_burst_equals_registers` | cell voltages in range, burst 0x78 = single reads, VSUM within 0.5 %, no communication error | meas_*, burst_read |
| `vtref_and_gpios` | VTREF ≈ 4.9 V, die temperature plausible, burst 0x7B = registers | meas_read_gpios/aux |
| `self_test_and_wiring` | HWSC passes, no open cell wire, no cell limit flag | diag_hwsc, diag_open_wire, diag_read, diag_clear |
| `speed_switch_without_errors` | slow → fast → slow without a single communication error | set_iso_freq, chain_probe |
| `balancing_cell_1_of_device_1` | readback of the balancing state + **operator confirms** only cell 1 balances | bal_* |
| `sleep_and_restart` | chain sleeps and starts again | chain_sleep, chain_start |
| `trimming_and_nvm_read` | trimming loaded without CRC error, NVM readable (never written) | diag_trim_status, nvm_read |
| `comm_timeout_puts_chain_to_sleep` | 256 ms without a frame puts the chain to sleep, wake-up by isoSPI, FSM Normal | set_comm_timeout, fsm_status |
| `timed_balancing_stops_by_itself` | cell 1 of every device stops after 8 s (4 s steps) | bal_set_mode (timed), bal_set_time |
| `silent_balancing_continues_in_sleep` | **operator confirms** cell 2 keeps balancing while asleep; a wake-up ends it (DS 4.1.5) | bal_set_silent |
| `fault_line_force_reaches_the_mcu` | FaultL_force of the top device reaches the MCU fault input and is released | diag_fault_line |
| `heartbeat_arrives_at_the_mcu` | 4 ms heartbeat at the MCU fault input, no heartbeat fault (ignored in the simulator) | fault line settings |

The fault line tests need FAULTL of device 1 wired to the MCU fault input and FAULTL of each
device to FAULTH of the one below. The port must return 1 = fault (invert there if the board
inverts, e.g. an optocoupler).

Results go into the HW column of [docs/test-matrix.md](../../docs/test-matrix.md). Checks that
need an oscilloscope (inter-frame gap, bit rate) are listed there as well.
