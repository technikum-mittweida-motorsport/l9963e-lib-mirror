# Test matrix

One row per public function. SW = automated software test, HW = hardware test
(R = readback/compare, O = optical/manual observation). A function is done when both are ✔.

| Module | Function | Unit | Sim | Py model | Fuzz | HW | Notes |
|---|---|---|---|---|---|---|---|
| frame | `l9963e_crc6` | ✔ | – | ✔ | ✔ | ☐ R | DS Table 30 vectors |
| frame | `l9963e_frame_crc_ok` | ✔ | – | ✔ | ✔ | ☐ R | |
| frame | `l9963e_frame_encode` / `_decode` | ✔ | – | ✔ | ✔ | ☐ R | |
| frame | `l9963e_frame_cmd_read` / `_write` / `_burst` / `_dummy` | ✔ | – | ✔ | – | ☐ R | |
| frame | `l9963e_frame_special` | ✔ | – | ✔ | ✔ | ☐ R | |
| frame | `l9963e_frame_check_answer` | ✔ | – | ✔ | ✔ | ☐ R | |
| frame | `l9963e_frame_check_broadcast_echo` | ✔ | – | – | ✔ | ☐ R | |
| frame | `l9963e_frame_check_burst` / `l9963e_burst_frame_count` | ✔ | – | ✔ | ✔ | ☐ R | |
| timing | `l9963e_timing_compute` / `_inter_frame_min_ns` | ✔ | – | ✔ | – | ☐ O | measure gap with logic analyser |
| timing | `l9963e_isqrt64` | ✔ | – | ✔ | – | – | pure math |
| regs | generated map / `l9963e_reg_meta_find` | ✔ | – | – | – | ☐ R | reset values vs. register dump |
| common | `l9963e_status_str` | ✔ | – | – | – | – | |
