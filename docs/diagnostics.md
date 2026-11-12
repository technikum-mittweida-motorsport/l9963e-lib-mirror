# Diagnostics and error handling

Two different things can go wrong:

1. **Communication**: a frame was corrupted, lost or answered by the wrong device. The library
   detects this, repeats the transaction and only then returns an error.
2. **The battery or the chip** reports a problem: over-voltage, open wire, broken self test...
   These are *data*, read with the functions below, not error codes.

## Status codes

| Status | Meaning | Typical cause / what to do |
|---|---|---|
| `L9963E_OK` | success | – |
| `L9963E_ERR_PARAM` | invalid argument | device number 0 where a single device is needed, NULL pointer, value out of range |
| `L9963E_ERR_STATE` | not allowed now | chain not started (`l9963e_chain_start`), speed locked, conversion while cyclic mode is on |
| `L9963E_ERR_PORT` | your `spi_xfer` returned an error | SPI driver not started, DMA error |
| `L9963E_ERR_TIMEOUT` | no answer | device asleep or not connected, wrong speed, BNE never rose |
| `L9963E_ERR_CRC` | answer with wrong CRC | noise, cable, wrong SPI mode |
| `L9963E_ERR_ECHO` | answer from the wrong device/register, or wrong rolling counter (`stats.rolling`) | queue shifted (resynchronised automatically), device numbering lost |
| `L9963E_ERR_GSW` | status word reports an internal device failure | returned only by the frame-level checks (`l9963e_frame_check_*`); register functions succeed and record it, see "GSW" below |
| `L9963E_ERR_READBACK` | written value not echoed | register is partly read-only, device reset in between |
| `L9963E_ERR_BURST` | burst frame missing or out of order | noise during a long burst |
| `L9963E_ERR_SPECIAL` | device answered with a special frame (busy, timeout, CRC error) | see DS Table 30 |
| `L9963E_ERR_BUSY` | still running | conversion, NVM write, start-up (`l9963e_chain_poll`) |
| `L9963E_ERR_NOT_READY` | data-ready flag not set | reserved; stale values are reported in the `ready` masks of the result structs (`l9963e_cells_t.ready` ...) |
| `L9963E_ERR_CONFIG` | configuration rejected | see `err.field` from `l9963e_config_validate()` |
| `L9963E_ERR_UNSUPPORTED` | not possible with this port | reserved, currently not returned |
| `L9963E_ERR_ACCESS` | write to a read-only register or field | check [registers.md](registers.md) |

`l9963e_status_str(st)` returns the name, `l9963e_last_error(&h)` the device and register of
the last failure.

## Counters

`l9963e_get_stats(&h)` counts since `l9963e_init()`:

| Counter | Counts | Healthy chain |
|---|---|---|
| `frames`, `txn` | SPI frames, transactions | grows |
| `crc`, `echo`, `special`, `timeout`, `burst`, `readback`, `rolling` | failed checks (each attempt) | 0 in normal operation |
| `retries`, `resyncs` | repeated transactions, queue re-synchronisations | 0 or very rare |
| `gsw_fault` | answers whose status word reports an internal device failure | 0 |

Note: probing a chain that is still asleep at start-up produces a few `crc`/`timeout` counts
by design. Compare the counters after `l9963e_chain_start()`, not from zero.

The **GSW fault bit** is a device status, not a communication error: the read succeeds, and
`l9963e_gsw_faults(&h)` shows which devices reported it. Read their faults then.

## Reading faults

```c
l9963e_faults_t f;
if (l9963e_diag_read(&h, dev, &f) == L9963E_OK && l9963e_faults_any(&f)) {
    if (f.cell_ov)  { /* bit n = cell n+1 above vcell.ov_mv */ }
    if (f.cell_open) { /* bit n = pin Cn open */ }
    ...
    l9963e_diag_clear(&h, dev);   /* latched flags are kept until cleared */
}
```

`l9963e_diag_read()` uses burst 0x7A: every fault and diagnostic flag of one device in one
transaction (13 frames). The fields of `l9963e_faults_t` are documented in
`include/l9963e/l9963e_diag.h`.

## Self tests and wiring checks

| Function | What it checks | Notes |
|---|---|---|
| `l9963e_diag_open_wire(&h, dev, &mask)` | open cell sense wires (DS §4.10) | runs a conversion with the diagnostic currents |
| `l9963e_diag_hwsc(&h, dev, &bist)` | hardware self check of comparators, MUX, ADC | result in `l9963e_bist_t` |
| `l9963e_diag_pcb_open(&h, dev, settle_us, drop_uv)` | degraded connector / PCB track: voltage drop per cell with test current | compare with your own limit |
| `l9963e_diag_fault_line(&h, &ok)` | FAULT line continuity through the whole chain | needs `fault_line.faulth_enable` |
| `l9963e_diag_trim_status(&h, dev, &s)` | trimming/EEPROM download and CRC | `l9963e_trimming_retrigger()` reloads |
| `l9963e_fsm_status(&h, dev, &state, &wake)` | state machine and last wake-up source | e.g. woke by GPIO7 or FAULTH |
| `l9963e_shadow_verify(&h, &dev, &addr)` | did a device lose its configuration (unexpected reset)? | compares every config register with the copy the library wrote |

## NVM (user data in the chip)

`l9963e_nvm_read()` reads 7 × 16 bit and the write counter. `l9963e_nvm_write()` is compiled
only with `L9963E_ENABLE_NVM_WRITE=1`: the NVM allows **32 writes in total**, so use a spare
device for experiments.

## Recommended cyclic checks

| Every ... | Do |
|---|---|
| measurement cycle | check the return value of every read; count failures per device |
| 1 s | `l9963e_diag_read()` of all devices, or only of devices whose GSW bit is set |
| 10 s | `l9963e_shadow_verify()` to detect a device that reset itself |
| start-up | `l9963e_diag_hwsc()`, `l9963e_diag_open_wire()`, `l9963e_diag_fault_line()` |
