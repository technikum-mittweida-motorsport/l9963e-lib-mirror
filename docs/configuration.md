# Configuration

Everything you can set lives in **one struct**, `l9963e_config_t`
(`include/l9963e/l9963e_config.h`), in physical units (mV, µs, cm, µΩ) instead of register codes.

```c
l9963e_config_t cfg;
l9963e_config_default(&cfg);   /* 1. start from safe defaults           */
cfg.chain.n_devices = 10;      /* 2. change only what differs            */
l9963e_config_validate(&cfg, &err);  /* 3. check (field name + reason)  */
l9963e_init(&h, &port, &cfg);  /* 4. the handle keeps its own copy       */
l9963e_chain_start_blocking(&h);    /* 5. written to every device, then read back */
```

At run time: change a copy and call `l9963e_config_update(&h, &new_cfg)`; it writes the
difference and verifies it. Single settings have their own functions (`l9963e_limits_set_vcell`,
`l9963e_set_comm_timeout`, `l9963e_gpio_set_limits`, ...), which keep configuration, shadow
copy and chip consistent. The chain length (`n_devices`) needs a new start-up.

Compile-time options (array sizes, optional code) are in
[`l9963e_cfg.h`](../include/l9963e/l9963e_cfg.h); override them with `-D` or a file named by
`-DL9963E_USER_CFG_FILE=...` (template: `l9963e_user_cfg.h.template`).

In C++ the same struct is filled by `L9963E::Config` (`cfg.devices(10).isoFast()...`).

## `chain` – daisy chain and isoSPI

| Field | Default | Meaning |
|---|---|---|
| `n_devices` | 1 | L9963E in the chain, 1..`L9963E_MAX_DEVICES` |
| `iso_freq` | `L9963E_ISO_SLOW` | link speed after the start-up (addressing always runs slow). `FAST` needs the ISOFREQ pin. |
| `iso_amplitude` | 0 | `out_res_tx_iso` 0..3 (isoSPI transmit strength, DS Table 18) |
| `dual_ring` | false | true: the top device keeps its upper port on (ring topology, second L9963T at the top: [ring.md](ring.md)) |
| `ring_failover` | true | dual ring: a transaction that fails with a link error checks the ring and is repeated through the other end ([ring.md](ring.md)) |
| `lock_isofreq` | false | write-protect the speed after start-up. Then `l9963e_set_iso_freq()` is refused. |
| `comm_timeout` | 2048 ms | a device goes to sleep after this time without a frame (32/256/1024/2048 ms) |
| `comm_timeout_disable` | false | never sleep because of silence (not recommended: a crashed MCU leaves the chain awake) |
| `wire_length_cm` | 50 | longest cable between two neighbours, for the inter-frame time |
| `wire_eps_r_x100` | 400 | cable insulation permittivity ×100 (PE 225, PVC 400) |
| `reset_on_init` | true | a chain that is still awake (MCU reset) is soft-reset before numbering |
| `rolling_counter` | true | check that every answer belongs to its command (DS §4.11.24). Enforced after 8 mirrored answers; if the devices do not mirror it, the library switches the check off itself and logs a warning ([errata.md](errata.md) E7). |

## `timing` – communication timing

All values 0 = computed from the datasheet model ([timing.md](timing.md)).

| Field | Default | Meaning |
|---|---|---|
| `inter_frame_us` | 0 (auto) | minimum gap between two commands. Override only after measuring. |
| `safety_permille` | 1500 | factor on the datasheet formula (×1.5, ST recommendation) |
| `burst_wait_us` | 0 (auto: 400 µs fast / 3 ms slow) | wait after a burst command |
| `wakeup_us` | 2000 | wait after a wake-up frame (TWAKEUP) |
| `retries` | 2 | repetitions of a failed transaction |
| `startup_timeout_ms` | 2000 | give up the start-up after this time |

## `fault_line` – FAULT daisy chain

| Field | Default | Meaning |
|---|---|---|
| `faulth_enable` | false | each device listens to the FAULT output of the device above. Only if the line is wired: an open FAULTH input can keep a device awake. |
| `heartbeat_enable` | false | periodic pulse on the fault line, so a broken line is detected |
| `heartbeat` | 4 ms | heartbeat period (4/8/32/128 ms) |

## `cells`

| Field | Default | Meaning |
|---|---|---|
| `enable_mask` | `0x3FFF` | bit n = cell n+1 connected. At least 4 cells (DS §1). Unused inputs must be wired as in the datasheet. |

## `adc` – conversions

| Field | Default | Meaning |
|---|---|---|
| `filter_on_demand` | 1.16 ms | ADC averaging window of `l9963e_meas_start()`: longer = less noise, slower (290 µs … 148 ms, DS Table 38) |
| `filter_cyclic` / `filter_sleep` | 1.16 ms / 290 µs | the same for cyclic conversions in Normal / Sleep |
| `cyclic_enable` | false | the chip converts on its own every `tcycle` (then `l9963e_meas_start()` is refused) |
| `cyclic_continuous` | false | back-to-back cyclic conversions |
| `cyclic_update` | true | cyclic results update the measurement registers |
| `tcycle` / `tcycle_sleep` | 100 ms / 1.6 s | cyclic period in Normal / Sleep |
| `ncycle_gpio`, `ncycle_hwsc`, `ncycle_gpio_term`, `ncycle_cell_term`, `ncycle_bal_term` | every 1 / off / off / off / off | how often optional steps run during cyclic conversions |
| `t_cell_set` | 0 | settling time before measuring (needs `bal_auto_pause`) |
| `bal_auto_pause` | false | pause balancing during conversions (more accurate cell voltages) |
| `bal_timer_auto_pause` | false | freeze the balancing timer during that pause |
| `adc_swap` | false | swap the two ADCs between odd/even cells (latent fault coverage) |
| `adc_cross_check` | false | ADC cross check instead of the cell open check |
| `vtref` | on | NTC bias voltage VTREF: off / on / only during conversions |

## `vcell`, `vsum` – voltage limits in the chip

Resolution 22.784 mV (cells) and 364.544 mV (stack); values are rounded to the next code.

| Field | Default | Meaning |
|---|---|---|
| `vcell.ov_mv` / `vcell.uv_mv` | 5000 / 0 | cell over/under-voltage flag (0 = disabled) |
| `vcell.bal_uv_mv` | 0 | balancing of a cell stops below this voltage |
| `vcell.bal_uv_mask` | 0 | bit n: ignore balancing-UV of cell n+1 |
| `vsum.ov_mv` / `vsum.uv_mv` | 92000 / 0 | stack (sum of cells) limits |

## `gpio` – GPIO3..GPIO9 (`pin[0]` = GPIO3)

| Field | Default | Meaning |
|---|---|---|
| `pin[i].mode` | analog ratiometric | `ANALOG_RATIO` (NTC divider from VTREF), `ANALOG_ABS` (voltage), `DIGITAL_IN`, `DIGITAL_OUT` |
| `pin[i].ut_limit` | 10000 (never) | under-temperature: fault if the voltage is **above** (cold NTC = high resistance). Unit: 1/10000 of VTREF (ratio) or mV (abs). |
| `pin[i].ot_limit` | 0 (never) | over-temperature: fault if the voltage is **below** |
| `pin[i].mask_ot_ut` | false | do not report OT/UT of this pin |
| `pin[i].mask_fastchg_ot` | true | do not report fast-charge OT |
| `pin[i].output_high` | false | initial level of a digital output |
| `gpio7_wakeup` | false | GPIO7 as wake-up input (needs `DIGITAL_IN`) |
| `fastchg_ot_delta` | 0 | fast-charge over-temperature delta |

Example: NTC 10 kΩ with 10 kΩ pull-up to VTREF, OT at 60 °C (NTC ≈ 2.5 kΩ):
ratio = 2.5 / (10 + 2.5) = 0.2 → `ot_limit = 2000`.

## `current` – current sense and coulomb counter

| Field | Default | Meaning |
|---|---|---|
| `shunt_uohm` | 100 | shunt resistance in µΩ (100 = 0.1 mΩ) |
| `coulomb_counter_enable` | false | integrate the current |
| `ovc_normal_ma` / `ovc_sleep_ma` | 0 (maximum) | over-current thresholds in Normal / cyclic wake-up |
| `ovc_normal_mask` / `ovc_sleep_mask` | false | do not report these over-currents |

## `balancing`

| Field | Default | Meaning |
|---|---|---|
| `mode` | manual | `MANUAL`: you start/stop, a watchdog stops it if the MCU goes silent. `TIMED`: each cell stops after its own time (`l9963e_bal_set_time`). |
| `timer_fine` | false | timed balancing resolution: 4 s steps (true) or 8 min 32 s steps |
| `silent_balancing` | false | continue timed balancing while the chain sleeps |

## `safety`

| Field | Default | Meaning |
|---|---|---|
| `clock_monitor` | false | clock monitor (`clk_mon_en`) |
| `faultmask2_extra` | 0 | raw bits OR-ed into Faultmask2 (EEPROM/RAM CRC masks), expert setting |

## Typical validation errors

`l9963e_config_validate()` stops at the first problem and names the field:

| `err.field` | Reason |
|---|---|
| `chain.n_devices` | must be 1..`L9963E_MAX_DEVICES` |
| `chain.iso_amplitude` | `out_res_tx_iso` is 0..3 |
| `chain.wire_eps_r_x100` | relative permittivity must be >= 1.00 (100) |
| `timing.safety_permille` | a factor below 1.0 violates DS equation (20) |
| `cells.enable_mask` | only bits 0..13 exist / at least 4 cells (DS §1) |
| `adc.filter_sleep` | only the first 4 filter values are allowed in cyclic wake-up (DS §4.4) |
| `vcell.*_mv` | 0..5809 mV (8 bit × 22.784 mV) |
| `vcell.uv_mv` / `vsum.uv_mv` | under-voltage limit must be below the over-voltage limit |
| `vsum.*_mv` | 0..92959 mV (8 bit × 364.544 mV) |
| `gpio.pin[].ut_limit/ot_limit` | ratiometric 0..10000, absolute 0..5821 mV |
| `gpio.pin[].ot_limit` | OT limit (low voltage = hot) must not be above the UT limit |
| `gpio.gpio7_wakeup` | GPIO7 must be `DIGITAL_IN` to wake the device (DS §4.9.4) |
| `current.shunt_uohm` | a shunt value is needed for the current functions |
| `balancing.silent_balancing` | only with timed balancing (DS §4.7.4) |
