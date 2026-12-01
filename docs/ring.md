# Dual access ring

A second L9963T at the **top** of the chain makes the isoSPI link survive one open cable
(DS13636 §4.2.3 "Dual access ring", §6.11.3). API: [`l9963e_ring.h`](../include/l9963e/l9963e_ring.h),
C++: `Chain::ringAttach()` / `ringCheck()` / `ringStatus()`, configuration: `cfg.chain.dual_ring`,
`cfg.chain.ring_failover` ([configuration.md](configuration.md)).

```
        MCU SPI ──┬── NCS_B ── L9963T (bottom) ── ISOL  device 1  ISOH ── ... ── ISOL  device n  ISOH ─┐
                  └── NCS_T ── L9963T (top) ──────────────────────────────────────────────────────────┘
   cable k = between device k and k+1:  0 = bottom L9963T - device 1,  n = device n - top L9963T
```

Both transceivers may share SCK/SDI/SDO: the L9963T drives SDO only while its NCS is low
(DS13590 §3.2.1.3). Each needs its own NCS; TXEN, BNE, ISOFREQ, DIS as for a single chain.

## What the datasheet guarantees, what the library assumes

| Behaviour | Source |
|---|---|
| Every L9963E accepts commands on ISOL and ISOH and answers in both directions; cannot be disabled | DS §4.2.3 |
| Port H (ISOH) is enabled by `isotx_en_h`; the top device keeps it on in a ring (Figure 7) | DS §4.1.2.2, §4.2.1 |
| "In case the access to a Slave is performed exploiting the bottom Master, the corresponding answer must be retrieved through the bottom Master itself" | DS §4.2.3 |
| Addressing follows the normal procedure from the bottom | DS §4.2.3 |
| A device with `isotx_en_h = 0` neither forwards nor receives on ISOH | **assumption** (the DS only says "port H disabled"); consequence: devices above an open cable cannot be numbered from the top after a power-up |
| With a closed ring, frames from one transceiver pass the whole chain and land in the RX queue of the other | follows from the forwarding rules; the library drains the queue before it uses a transceiver |

The simulator (`sim/l9963e_sim.c`, `l9963e_sim_ring_init`, `link_open`) implements exactly this
model. **Nothing of the ring has run on hardware yet** (test-matrix rows "ring").

## How the library uses the ring

1. **Start-up** addresses from the bottom as usual. The top device keeps `isotx_en_h = 1`
   (`dual_ring`). At the end the ring is checked once; an open ring is logged as a warning.
2. **Routing.** `status.route_top` holds the devices reached through the top transceiver.
   Normally it is 0: everything runs through the bottom one and the top transceiver idles.
   A transaction with devices on both sides is split into one sub-transaction per transceiver;
   a broadcast goes out at both ends.
3. **Check** (`l9963e_ring_check`): device 1, 2, ... through the bottom until one is silent,
   then n, n-1, ... through the top until one is silent or the bottom part is reached. With an
   intact ring this is n + 1 register reads. Result: `bottom_mask`, `top_mask`, `route_top`,
   `lost_mask`, `intact`, `open_after` (the lowest open cable).
4. **Failover** (`ring_failover`, default on): a transaction or burst that fails with a link
   error (timeout, CRC, echo, special frame, burst, port) runs a check; if the routing changed,
   it is repeated once. `stats.ring_failovers` counts these. The application normally sees
   no error when a cable opens during operation.
5. **Switching** transceivers waits the inter-frame time (copies of answers still travelling)
   and drains the RX queue of the transceiver taken into use (`stats.ring_switches`).
6. **Keep-alive** with an open ring reads the highest device of the bottom part and the lowest
   of the top part, so the comm timeout of both halves is refreshed.

## Using it

```c
cfg.chain.dual_ring = true;                    /* + ring_failover (default true) */
l9963e_init(&h, &bottom_port, &cfg);
l9963e_ring_attach(&h, &top_port);             /* before the start */
l9963e_chain_start_blocking(&h);

/* main loop, e.g. once per second */
l9963e_ring_status_t rs;
if (l9963e_ring_check(&h, &rs) != L9963E_OK) {
    /* rs.lost_mask: devices reachable from neither end - safety reaction */
} else if (!rs.intact) {
    /* redundancy lost: rs.open_after tells which cable; report, keep running */
}
```

Call the check cyclically: it notices a lost redundancy even when nothing fails (open cable at
the top end, cable `n`), and it moves the routing back after a repaired cable.

## Limits

- **No numbering from the top.** After a power-up with an open cable the devices above it are
  not addressed: the start-up fails as without ring (found mask = devices below the break).
  After an MCU reset with the chain still awake and `reset_on_init = false` the start-up finds
  the devices on both sides and keeps them.
- **Broadcasts are not answered** behind an L9963T. A broadcast sent just before a cable opens
  reaches only the devices below the break without any error: the first conversion afterwards
  has `cells.ready = 0` for the devices above it, the next one is complete. Configuration writes
  are always read back and therefore not affected.
- The FAULT line is read only on the bottom port.
- Both ports must use the same time base; lock/unlock and log of the bottom port serve both.
- A ring needs the L9963T PHY at both ends (`ERR_PARAM` for direct SPI).

## Bench test

1. Ring closed: start, `l9963e_ring_check` → `intact`, `open_after = 0xFF`.
2. Open each cable in turn (bottom transceiver, between the slaves, top transceiver) while
   measuring: no error at the application, `open_after` names the cable, `ring_failovers` + 1.
3. Close it again, check → `intact`, `route_top = 0`.
4. Open two cables: `lost_mask` shows the devices between them.
5. Scope: with a closed ring, the top transceiver's BNE rises with the traffic of the bottom one
   (confirms "answers in both directions").

The ESP32 example project has a `ring` app for steps 1–4 (l9963e-esp32-example).
