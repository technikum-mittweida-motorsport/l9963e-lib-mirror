# Datasheet notes and errata

Observations made while implementing the library against **DS13636 Rev 12 (L9963E)** and
**DS13590 Rev 4 (L9963T)**, plus field reports from the ST community. Each entry says what
the library does about it.

## Datasheet inconsistencies

| # | Where | Observation | Library behaviour |
|---|---|---|---|
| E1 | §6.11.5, eq. (20) | The worked example (14 devices, 2 m, ε<sub>r</sub> 2.25) states 38.25 µs (fast) / 282 µs (slow). Evaluating eq. (20) literally gives **39.03 µs / 283.28 µs** (≈ +2 % / +0.5 %). The fast value only matches if 40 instead of 41 bit times are used. | Implements eq. (20) literally (41 bits) and applies ST's ×1.5 safety factor on top; the tests accept the DS example within 3 %. Recommended values match the DS (59→60 µs, 425 µs). |
| E2 | Table 21 | Row "MISO20" shows frame number `10011` (19); Table 22 defines frame numbers 0x02…0x14 and MISO2 = `00010`, i.e. frame *k* (1-based) carries *k*. | Validates frame index *k* (0-based) as `0b11 ‖ (k+1)`, consistent with MISO2/MISO3 and with ST's own driver. |
| E3 | p.125, GPIO_BIST_FAIL | Field `VTREF_BIST_FAIL` is described like the VCOM comparator BIST. ST staff in the community state it refers to the **VTREF comparator** BIST. | Field kept under its datasheet name; API documents it as VTREF comparator BIST failure. |
| E4 | ADCV_CONV | Datasheet spells the field `CYCLIC_CONTINOUS`. | Generated macro keeps the datasheet spelling for traceability. |
| E5 | Register map text layer | Three field names are split by the PDF layout (`threshVcellUV`, `VCELL4_EN`, `GPI3`). | Corrected by explicit, checked fixups in `tools/regsgen/extract_from_datasheet.py`. |
| E6 | Tables 20/22/29 | "CRC calculated on the [39-7] field" (33 bits). The five special frames of Table 30 only have a valid CRC if bits 39..6 (34 bits, CRC field zero) are used. | CRC over bits 39..6; the Table 30 frames are unit-test vectors. |
| E7 | §4.11.24 vs. Table 31 | The text says the device answers with the same rolling counter value; Table 31 marks GSW bit 24 "X = don't care". | Check enabled by default, enforced only after 8 mirrored answers in a row; if 4 otherwise valid answers do not mirror it first, the check switches itself off with a warning (`cfg.chain.rolling_counter` turns false). |
| E8 | DS13590 §3.2.1.6 | TXEN is latched at NCS assertion and must be stable TTXEN_DEGLITCH (≤ 687.5 ns) + RC filter (≤ 700 ns) before. | After every change of TXEN/ISOFREQ/TXAMP/DIS the next chip select waits `caps.pin_setup_ns` (default 2 µs); the pin is changed before the inter-frame wait, so this is usually free. |

## Differences to the ST AutoDevKit driver (AEK_POW_BMS63EN)

Found while cross-checking. None of them are copied into this library.

- Inverted "zero" masks (`~(3U<<8)`, `~(3U<<16)`) ORed into DEV_GEN_CFG / FASTCH_BALUV → sets almost all bits for iso_freq low or 32 ms comm timeout.
- `SPIQueuedAccess` loop bound `n_bytes/5` with index step 5 → only the first frame is sent.
- Pack current: two's complement computed as `~x-1` instead of `~x+1`.
- Timed-balancing threshold of CELL12 written into the CELL11 field.
- ISOSPI pad list: NSLAVE and TXAMP swapped relative to the pin enum.
- Answers: CRC, GSW and address feedback never checked; burst mismatches silently skipped.
- `NCYCLE_PROG_2`: `ADC_FILTER_SLEEP` and `ADC_FILTER_CYCLE` both at bit 6 in the ST header (DS: bits 2..0 and 8..6).

## Field reports (ST community)

| Topic | Report | Library behaviour |
|---|---|---|
| Init after MCU reset | Chain still awake and configured at high isoSPI frequency, L9963T ISOFREQ pin back at low after reset → every read returns 0xFF… | Chain probe tries both frequencies and recovers (M3). |
| Burst 0x78 | 17 instead of 18 frames received, data shifted by one. | Every burst frame index is validated; a missing frame is reported as `L9963E_ERR_BURST`, no stale data is kept. |

## Special frames

DS Table 30 lists five fixed frames (default, not expected, timeout, busy, CRC error). All five
carry a CRC that is valid under the documented polynomial and seed, which makes them a
datasheet-provided test vector for the CRC implementation (`test_frame.c`, `test_frame_props.py`).

## Differences to the Squadra Corse L9963E_lib

Found while transcribing the burst layouts from DS Tables 24-26 (checked against the rendered pages):

- `L9963E_0x7ABurstTypeDef.Frame1`: bit order wrong from bit 7 upwards. DS: VREG_OV bit 7, VREG_UV 8,
  VTREF_OV 9, VTREF_UV 10, VDIG_OV 11, VANA_OV 12, Otchip 13, sense_minus_open 14, sense_plus_open 15,
  TCYCLE_OVF 16, OVR_LATCH 17. Squadra places VREG_OV at bit 16 and shifts the others down.
- `L9963E_0x7BBurstTypeDef.Frame14`: DS has GPIO3_UT at bit 17 down to GPIO9_UT at bit 11, then bal_on 10,
  eof_bal 9, OTchip 8, TempChip 7..0. Squadra has TempChip at 0..7 followed by GPIO3_UT at bit 8 (reversed).
- The register map itself (92 registers, 600 fields) matches ours exactly.

## Findings in the existing AMS code (ams-master)

- `SetWdTimeBalTimer` / `SetTimedBalTimer` write `TimedBalTimer` / `WDTimedBalTimer`, which are read-only (DS p.103).
- `commtimeout_t` lists 3 values; `CommTimeout` is 2 bits wide (32 ms / 256 ms / 1024 ms / 2048 ms, DS Table 11).
- `AMS_TranslateBalMask`: `mask & 0xff00 << 3` (precedence) - `CellMask2AMS` is correct.
- `AMS_BMS63EN_UpdateBalancing`: `if (!conv && false)` disables the check.
- `getSlaveID` reads once per retry although the protocol is out-of-frame.
- `EnableCommTimeout` / `DisableCommTimeout` pass `dev + DEV1` to the ST driver although the
  callers already use 1-based device numbers (wrong device, device N+1 does not exist).
- `StartSleepBalancing` starts MANUAL balancing and sets `slp_bal_conf`; DS §4.7.4 describes
  balancing during sleep for TIMED balancing only (`l9963e_bal_set_silent()` refuses it otherwise).
- `StartSleepBalancing` sends GO2SLP device by device from the bottom: a sleeping unit stops
  forwarding frames, the upper units then only fall asleep via the communication timeout.
  `l9963e_chain_sleep()` (one broadcast) avoids this.
- Board configuration (AutoDevKit `board.c`): MCU pad PA2, wired to L9963T BNE, is a push-pull
  output driven low. In slave mode BNE is an output of the L9963T, so both drive the line.
- Host tests: `test/targets.mak` concatenates the C and C++ source lists without a space.
- `BMSSlave::StartSleepBalancing` cannot balance during sleep: DS §4.7.3.1 *"Manual Balancing does
  not support the Silent Balancing state"*, and every frame to an upper unit wakes the lower units
  that already got GO2SLP (DS §4.1.5). Needs timed balancing with times per cell and one broadcast
  GO2SLP (`l9963e_chain_sleep`).
- The AMS system timer runs at 50 kHz: `System::getTimeUs()` has 20 µs steps and
  `System::delayUs()` rounds down to whole ticks (a delay below 20 µs returns at once). The AMS
  port passes delays through unchanged and sets `time_res_us = 20`; the library re-measures every
  wait with `time_us` and extends it by one step, so neither shortens a datasheet minimum.
- Board: if PA2 drives against the L9963T BNE output, the L9963T detects the short
  (DS13590 §3.2.1.5, TBNE_SHORT_DET) and sets BNE high-impedance until the next DIS toggle -
  no damage, but BNE is unusable until PA2 is an input.
