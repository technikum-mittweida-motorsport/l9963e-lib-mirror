/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_internal.h
 * @brief Helpers shared by the library modules. Not part of the public API.
 */
#ifndef L9963E_INTERNAL_H
#define L9963E_INTERNAL_H

#include "l9963e/l9963e.h"
#include "l9963e/l9963e_regs.h"
#include "l9963e/l9963e_regs_meta.h"

/* transaction op flags */
#define L9963E_OPF_WRITE (0x01u)    /* write command */
#define L9963E_OPF_IGNORE (0x02u)   /* answer is not evaluated (wake-up frames) */
#define L9963E_OPF_NOVERIFY (0x04u) /* write: echo payload is not compared */

/* bit of device n in a device mask */
#define L9963E_DEVBIT(n) (1u << ((uint32_t)(n) - 1u))

/** Elapsed microseconds since @p t0 (wrap-around safe). */
static inline uint32_t l9963e_elapsed_us(const l9963e_t *h, uint32_t t0)
{
    return h->port->time_us(h->port->ctx) - t0;
}

/**
 * True once at least @p us have really passed since @p t0. A coarse time base
 * (caps.time_res_us) may report a time up to one step early, so the step is added:
 * use it for every datasheet minimum and every timeout.
 */
static inline bool l9963e_passed(const l9963e_t *h, uint32_t t0, uint32_t us)
{
    return l9963e_elapsed_us(h, t0) >= (us + (uint32_t)h->port->caps.time_res_us);
}

/** Wait until @p gap_us have passed since @p t0. */
void l9963e_wait_since(l9963e_t *h, uint32_t t0, uint32_t gap_us);

/** Plain delay. */
void l9963e_delay(l9963e_t *h, uint32_t us);

/** Record an error (last_error) and return @p st for convenient `return l9963e_fail(...)`. */
l9963e_status_t l9963e_fail(l9963e_t *h, l9963e_status_t st, uint8_t dev, uint8_t addr);

/** Optional diagnostic output. */
void l9963e_log(const l9963e_t *h, l9963e_log_level_t lvl, const char *msg);

/** Drive a pin if the port supports it. */
void l9963e_pin(l9963e_t *h, l9963e_pin_t pin, bool level);

/** Drive a pin on every transceiver that has it (both ends of a dual ring). */
void l9963e_pin_all(l9963e_t *h, l9963e_pin_t pin, bool level);

/** Dual ring: take transceiver @p path (0 = bottom, 1 = top) into use and drain its RX queue.
 *  No effect without a ring or if it is already in use. */
void l9963e_ring_use(l9963e_t *h, uint8_t path);

/** Run a transaction through one transceiver, without routing or failover (lock held). */
l9963e_status_t l9963e_txn_run_path_locked(l9963e_txn_t *t, uint8_t path);

/** l9963e_ring_check() with the port lock already held. */
l9963e_status_t l9963e_ring_check_locked(l9963e_t *h, l9963e_ring_status_t *status);

/** Mask with the bits of devices 1..n set. */
static inline uint32_t l9963e_all_mask(uint8_t n)
{
    return (n >= 32u) ? 0xFFFFFFFFu : (((uint32_t)1u << n) - 1u);
}

/** Bits of @p addr that must read back as written (RW minus command-like RW fields). */
uint32_t l9963e_verify_mask(uint8_t addr);

/** Store a successfully written value in the shadow copy (dev 0 = all devices). */
void l9963e_shadow_store(l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t value);

/** Queue an op with explicit flags. */
void l9963e_txn_add(l9963e_txn_t *t, uint8_t dev, uint8_t addr, uint32_t data, uint32_t *out, uint8_t flags);

/** Lock / unlock the port around a multi-step sequence. */
void l9963e_lock(l9963e_t *h);
void l9963e_unlock(l9963e_t *h);

/** Run a transaction while the port lock is already held. */
l9963e_status_t l9963e_txn_run_locked(l9963e_txn_t *t);

/** Valid device number for a register operation (1..n_devices, or 0 if @p allow_bcast). */
bool l9963e_dev_ok(const l9963e_t *h, uint8_t dev, bool allow_bcast);

#endif /* L9963E_INTERNAL_H */
