# Test matrix

One row per public function. SW = automated software test, HW = hardware test
(R = readback/compare, O = optical/manual observation). A function is done when both are ✔.

First bench run 2026-11-17: AMS master V6 + 2 slaves, HIL tests (`test/hil`, 14 tests) and the AMS
unplug tests. Scope/analyser checks, current draw and the multimeter comparison are still open.

| Module | Function | Unit | Sim | Py model | Fuzz | HW | Notes |
|---|---|---|---|---|---|---|---|
| frame | `l9963e_crc6` | ✔ | – | ✔ | ✔ | ✔ R | DS Table 30 vectors |
| frame | `l9963e_frame_crc_ok` | ✔ | – | ✔ | ✔ | ✔ R | |
| frame | `l9963e_frame_encode` / `_decode` | ✔ | – | ✔ | ✔ | ✔ R | |
| frame | `l9963e_frame_cmd_read` / `_write` / `_burst` / `_dummy` | ✔ | – | ✔ | – | ✔ R | |
| frame | `l9963e_frame_special` | ✔ | – | ✔ | ✔ | ✔ R | |
| frame | `l9963e_frame_check_answer` | ✔ | – | ✔ | ✔ | ✔ R | thousands of frames, 0 CRC/echo errors (bench 2026-11-17) |
| frame | `l9963e_frame_check_broadcast_echo` | ✔ | – | – | ✔ | ✔ R | |
| frame | `l9963e_frame_check_burst` / `l9963e_burst_frame_count` | ✔ | – | ✔ | ✔ | ✔ R | |
| timing | `l9963e_timing_compute` / `_inter_frame_min_ns` | ✔ | – | ✔ | – | ☐ O | measure gap with logic analyser |
| timing | `l9963e_isqrt64` | ✔ | – | ✔ | – | – | pure math |
| regs | generated map / `l9963e_reg_meta_find` | ✔ | – | – | – | ☐ R | reset values vs. register dump |
| common | `l9963e_status_str` | ✔ | – | – | – | – | |
| core | `l9963e_init` / `l9963e_get_config` / `l9963e_get_timing` / `l9963e_link_mode` | – | ✔ test_cold_start_all_port_variants | – | – | ✔ R | link mode in the log matches the wiring (TXEN/BNE); AMS master V6: L9963T with TXEN, BNE unused (bench 2026-11-17) |
| core | `l9963e_get_stats` / `l9963e_last_error` / `l9963e_gsw_faults` | – | ✔ test_failure_reports_device_and_register, test_gsw_fault_is_reported_but_read_succeeds | – | – | ✔ R | counters stay 0 in a 1 h run; errTotal 0 for minutes; unplugged slave counted (bench 2026-11-17) |
| core | `l9963e_txn_begin` / `_read` / `_write` / `_run` / `_op_status` | – | ✔ test_pipelined_txen_needs_n_plus_1_frames, test_transaction_overflow | – | – | ✔ R ☐ O | n reads = n+1 frames on the logic analyser; R: bench 2026-11-17; analyser still open |
| core | `l9963e_reg_read` / `_read_multi` | – | ✔ test_pipelined_*, test_corrupted_answer_is_retried | – | – | ✔ R | register dump vs. ST driver dump |
| core | `l9963e_reg_write` / `_update` | – | ✔ test_write_is_verified_and_shadowed, test_update_uses_shadow_without_read, test_read_only_bits_are_refused | – | – | ✔ R | write, read back, compare; configuration written and verified (bench 2026-11-17) |
| core | `l9963e_shadow_get` / `_invalidate` / `_verify` | – | ✔ test_shadow_verify_detects_unexpected_reset | – | – | ✔ R | power-cycle one slave, verify reports it; HIL configuration_read_back; power-cycling one slave still open |
| core | `l9963e_burst_read` | – | ✔ test_burst_0x78_matches_registers, test_missing_burst_frame_is_detected_and_retried, test_burst_bne_mode | – | ✔ fuzz_frame | ✔ R ☐ O | burst values = single reads; frame count on the analyser; burst = single reads (HIL); frame count on the analyser still open |
| core | `l9963e_link_resync` | – | ✔ test_stale_queue_after_mcu_reset_is_resynchronised | – | – | ✔ R | MCU reset during traffic, next read is correct; MCU reset with the chain awake, start 0.17 s (bench 2026-11-17) |
| core | `l9963e_link_set_freq` / `l9963e_link_send_raw` | – | ✔ test_link_frequency_mismatch_breaks_communication, test_sleep_and_wake_again | – | – | ✔ R ☐ O | ISOFREQ pin level on the scope; speed switch and wake frames (bench 2026-11-17); scope still open |
| core | inter-frame timing (all of the above) | ✔ test_timing | ✔ test_respects_inter_frame_delay_at_every_size, test_wait_is_only_the_remaining_gap, test_too_short_override_is_detected | ✔ | – | ☐ O | measure the gap NCS to NCS, slow and fast |
| core | rolling counter | – | ✔ test_rolling_counter_detects_repeated_answers | – | – | ✔ R | `stats.rolling` stays 0; if it rises on every frame set `cfg.chain.rolling_counter = false`; the L9963E mirrors it: no warning, 0 errors (bench 2026-11-17) |
| chain | `l9963e_chain_start` / `_poll` / `_start_blocking` / `_state` / `_found_mask` | – | ✔ test_cold_start_all_port_variants, test_start_with_31_devices_fast, test_start_is_non_blocking, test_start_times_out_with_missing_device | – | – | ✔ R O | all slaves found; unplug the top slave and the mask shows it; both slaves found; unplugged isoSPI detected, comes back after plugging (bench 2026-11-17) |
| chain | recovery after MCU reset (probe both speeds) | – | ✔ test_recovery_after_mcu_reset_with_fast_chain, test_recovery_without_reset_keeps_running_chain | – | – | ✔ R | reset the MCU while running fast, chain comes back; tested in slow (LV); fast still open |
| chain | `l9963e_config_apply` / `l9963e_config_update` | – | ✔ test_config_is_written_and_verified, test_config_update_at_runtime | – | – | ✔ R | register dump = configuration |
| chain | `l9963e_chain_probe` | – | ✔ test_recovery_* | – | – | ✔ R |  |
| chain | `l9963e_set_iso_freq` | – | ✔ test_runtime_speed_switch_both_directions, test_speed_switch_refused_when_locked | – | – | ✔ R ☐ O | LV/HV switch without errors; bit rate on the scope; slow -> fast -> slow without errors (HIL); bit rate on the scope still open |
| chain | `l9963e_set_comm_timeout` / `l9963e_keepalive` | – | ✔ test_fsm_status_and_comm_timeout_setter, test_restart_after_comm_timeout_sleep | – | – | ✔ R | stop polling: slaves sleep after the configured time (current draw); HIL: 256 ms -> chain asleep, wake by isoSPI (bench 2026-11-17); current draw not measured |
| chain | `l9963e_chain_sleep` / `l9963e_go_to_sleep` | – | ✔ test_sleep_and_wake_again, test_go_to_sleep_single_device | – | – | ✔ R | slave supply current drops; HIL sleep_and_restart; current draw not measured |
| chain | `l9963e_soft_reset` / `l9963e_fsm_status` | – | ✔ test_soft_reset_single_and_all, test_fsm_status_and_comm_timeout_setter | – | – | ✔ R | chip ID 0 after reset, wake-up source; FSM Normal, wake source isoline after wake-up (bench 2026-11-17) |
| chain | fault line settings (FAULTH, heartbeat) | – | ✔ test_fault_line_settings_per_position | – | – | ✔ R | FAULT pin on the scope (heartbeat period); HIL: 4 ms heartbeat at the MCU input, 10 edges / 50 ms (bench 2026-11-17) |
| ring | `l9963e_ring_attach` / `_attached` | – | ✔ test_attach_checks_its_preconditions | – | – | ☐ R | second L9963T at the top (dual ring, docs/ring.md) |
| ring | start-up with `dual_ring` (top keeps ISOH on, check at the end) | – | ✔ test_cold_start_closes_the_ring_all_port_variants, test_fast_link_switches_both_transceivers, test_sleep_and_restart_with_ring | – | – | ☐ R | ring intact after the start; top BNE rises with bottom traffic on the scope |
| ring | `l9963e_ring_check` / `_get_status` | – | ✔ test_open_top_cable_needs_no_failover, test_two_open_cables_lose_the_middle, test_repaired_cable_moves_routing_back | – | – | ☐ R | open each cable in turn: `open_after` names it; two cables: `lost_mask` |
| ring | routing, split transactions, automatic failover | – | ✔ test_failover_at_every_cable_position, test_split_transactions_and_broadcasts, test_failover_can_be_switched_off, test_dual_ring (C++) | – | – | ☐ R | pull a cable while measuring: no error at the application, `ring_failovers` + 1 |
| ring | keep-alive / restart with an open ring | – | ✔ test_keepalive_reaches_both_halves, test_mcu_reset_with_open_ring_keeps_the_awake_chain, test_cold_start_with_open_ring_fails_above_the_break | – | – | ☐ R | both halves stay awake; MCU reset with open ring and `reset_on_init = false` |
| meas | `l9963e_meas_start` / `_wait_us` / `_poll` / `_wait` | – | ✔ test_cells_after_broadcast_conversion, test_poll_reports_busy_during_conversion, test_wait_time_includes_current_sync, test_conversion_refused_in_cyclic_mode | – | – | ✔ R | conversion time vs. DS Table 38 |
| meas | `l9963e_meas_read_cells` / `l9963e_decode_burst_78` | – | ✔ test_cells_after_broadcast_conversion, test_burst_0x78_matches_registers | – | ✔ | ✔ R | cell voltages vs. multimeter (2 mV); 22 cells 3.27-3.29 V, VSUM within 0.5 % (bench 2026-11-17); multimeter still open |
| meas | `l9963e_meas_read_gpios` | – | ✔ test_gpio_ratiometric_and_absolute | – | – | ✔ R | NTC temperatures vs. thermometer; VTREF 4.97 V, NTCs plausible (10-14 degC room); thermometer still open |
| meas | `l9963e_meas_read_aux` / `l9963e_decode_burst_7b` | – | ✔ test_aux_burst_and_coulomb_counter | – | ✔ | ✔ R | chip temperature plausible, GPIO = single reads |
| meas | `l9963e_meas_convert_and_read` | – | ✔ test_convert_and_read_helper | – | – | ☐ R |  |
| bal | `l9963e_bal_set_mode` / `_set_cells` / `_start` / `_stop` / `_info` / `_balance` | – | ✔ test_manual_balancing_start_change_stop, test_other_bal1_changes_do_not_restart_balancing, test_balancing_parameter_checks | – | – | ✔ R O | balancing LEDs / resistor temperature of exactly the selected cells; exactly the selected cells (LEDs), resistor 14 -> 36 degC in 70 s (bench 2026-11-17) |
| bal | `l9963e_bal_set_time` / `_set_times` (timed) | ✔ test_conv | ✔ test_timed_balancing_runs_to_end | – | – | ✔ R O | cell stops after the programmed time (stopwatch); cell stops after 8 s; found + fixed: resolution of the device (273cc43) |
| bal | `l9963e_bal_set_silent` | – | ✔ test_timed_balancing_runs_to_end | – | – | ✔ R O | balancing continues while the chain sleeps; balancing on for 20 s while asleep (LEDs), wake-up ends it (DS 4.1.5); found + fixed: mode of the device (c4ffa49) |
| gpio | `l9963e_gpio_set_mode` / `_write` / `_read_inputs` | – | ✔ test_gpio_modes_outputs_inputs | – | – | ☐ O | output level with a multimeter, input with a jumper |
| gpio | `l9963e_gpio_set_limits` / `_faults` | ✔ test_conv | ✔ test_gpio_limits_and_faults | – | – | ☐ R | heat/cool an NTC (or resistor decade) past the limit |
| current | `l9963e_cc_enable` / `_reset` / `_read` / `l9963e_current_read` | ✔ test_conv | ✔ test_current_and_coulomb_counter, test_negative_current | ✔ | – | ☐ R | only if a shunt is fitted on the slave |
| current | `l9963e_current_set_limits` | ✔ test_conv | ✔ test_overcurrent_limits | – | – | ☐ R | only with shunt |
| limits | `l9963e_limits_set_vcell` / `_vsum` / `_bal_uv` | ✔ test_conv | ✔ test_runtime_limits, test_thresholds_trigger_flags | ✔ | – | ☐ R | lab supply on one cell input past the limit sets the flag |
| diag | `l9963e_diag_read` / `l9963e_decode_burst_7a` / `l9963e_faults_any` | – | ✔ test_burst_7a_decodes_every_frame | – | ✔ | ✔ R | no faults on a healthy stack |
| diag | `l9963e_diag_clear` | – | ✔ test_clear_and_no_faults | – | – | ✔ R |  |
| diag | `l9963e_diag_open_wire` | – | ✔ test_open_wire | – | – | ✔ R ☐ O | pull one sense wire, the pin is reported; healthy stack: 0 (HIL); pulling one sense wire still open |
| diag | `l9963e_diag_hwsc` | – | ✔ test_hwsc | – | – | ✔ R | all BIST results 0 |
| diag | `l9963e_diag_pcb_open` | – | ✔ test_pcb_open_procedure | – | – | ☐ R | series resistor in one sense line, drop visible |
| diag | `l9963e_diag_fault_line` | – | ✔ test_fault_line_continuity, test_fault_line_needs_faulth | – | – | ✔ R | FAULT pin follows the forced fault; forced fault of the top device seen at the MCU and released (bench 2026-11-17; master V6 input is inverted, handled in the AMS port) |
| diag | `l9963e_diag_trim_status` / `l9963e_trimming_retrigger` | – | ✔ test_trim_status_and_retrigger | – | – | ✔ R | trim status ok (HIL); retrigger not tested |
| diag | `l9963e_nvm_read` / `l9963e_nvm_write` | – | ✔ test_nvm_write_and_read_back, test_nvm_write_refused_when_counter_used_up | – | – | ✔ R | write only on a spare slave (max. 32 writes!); read only: write counter 5 on both slaves; write deliberately not tested |
| config | `l9963e_config_default` / `l9963e_config_validate` | ✔ test_config | – | – | – | – | pure software |
| conv | `l9963e_conv_*` (all conversions) | ✔ test_conv | – | ✔ | – | – | pure math, checked against DS tables |

## AMS integration (repository ams-master)

`test/test_bms/test_l9963e_lib.cpp` (GoogleTest, host) runs the AMS facade `BMS63EN_lib.cpp` with
the central configuration against the simulator: start-up, configuration in the chip, voltages,
temperatures, balancing, fault registers, speed switch, error counting, MCU-reset recovery,
missing slave. The HW column above is filled in during the bench tests with the AMS
(`USE_L9963E_LIB true`).
