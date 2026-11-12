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
