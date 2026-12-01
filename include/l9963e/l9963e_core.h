/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_core.h
 * @brief Driver handle, transactions and raw register access.
 *
 * Everything else (chain start-up, measurements, balancing, ...) is built on
 * the three primitives in this header:
 *
 *  - **Transactions** (l9963e_txn_*): queue reads and writes, run them in one go.
 *    The link layer pipelines them according to the out-of-frame protocol
 *    (DS §4.2.4) and validates every answer. A single read is simply a
 *    transaction with one entry - there is no "send it twice" anywhere.
 *  - **Register access** (l9963e_reg_*): convenience wrappers plus a shadow
 *    copy of the configuration registers, so read-modify-write needs no read.
 *  - **Bursts** (l9963e_burst_read): the 0x78/0x7A/0x7B multi-frame reads.
 *
 * Device numbers: 1..n_devices address one device, 0 is broadcast (writes only).
 */
#ifndef L9963E_CORE_H
#define L9963E_CORE_H

#include "l9963e_types.h"
#include "l9963e_config.h"
#include "l9963e_frame.h"
#include "l9963e_port.h"
#include "l9963e_timing.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Configuration registers 0x01..0x20 are mirrored in the shadow copy. */
#define L9963E_SHADOW_FIRST (0x01u)
#define L9963E_SHADOW_LAST (0x20u)
#define L9963E_SHADOW_COUNT (L9963E_SHADOW_LAST - L9963E_SHADOW_FIRST + 1u)

/** Communication statistics (monotonic counters, never reset by the library). */
typedef struct {
    uint32_t frames;    /**< SPI frames exchanged */
    uint32_t txn;       /**< transactions run */
    uint32_t crc;       /**< answers with CRC error */
    uint32_t echo;      /**< answers with wrong device/address feedback */
    uint32_t special;   /**< special frames received (busy, timeout, ...) */
    uint32_t timeout;   /**< answers that never arrived (BNE timeout) */
    uint32_t burst;     /**< burst frames missing or out of order */
    uint32_t readback;  /**< write echo different from the written value */
    uint32_t retries;   /**< transaction repetitions */
    uint32_t resyncs;   /**< answer-queue resynchronisations */
    uint32_t gsw_fault; /**< answers whose GSW reported an internal device failure */
    uint32_t rolling;   /**< answers with a wrong rolling counter (stale/repeated answer) */
    uint32_t rc_disabled; /**< 1 = the devices never mirrored the rolling counter, the check
                               switched itself off (DS 4.11.24 vs. Table 31, errata E7) */
    uint32_t ring_switches;  /**< dual ring: changes between the two transceivers */
    uint32_t ring_failovers; /**< dual ring: routing changed after a failed transaction */
} l9963e_stats_t;

/** Details of the last failed operation. */
typedef struct {
    l9963e_status_t status; /**< what went wrong */
    uint8_t dev;            /**< device involved (0 = broadcast / none) */
    uint8_t addr;           /**< register or burst command involved */
} l9963e_error_info_t;

/** How answers are collected (chosen automatically from the port capabilities). */
typedef enum {
    L9963E_LINK_PIPELINED = 0, /**< out-of-frame pipeline with computed waits */
    L9963E_LINK_BNE            /**< event driven via L9963T BNE + TXEN pins */
} l9963e_link_mode_t;

/** Life cycle of the chain (see l9963e_chain.h). */
typedef enum {
    L9963E_CHAIN_OFF = 0, /**< not started */
    L9963E_CHAIN_STARTING, /**< start-up state machine running */
    L9963E_CHAIN_READY,    /**< addressed and configured */
    L9963E_CHAIN_FAILED    /**< start-up failed, see l9963e_last_error() */
} l9963e_chain_state_t;

/** @cond INTERNAL */
typedef struct {
    bool valid;      /* an answer is expected in the next frame */
    bool nop;        /* the expected answer belongs to a library NOP (ignored) */
    uint8_t op;      /* index into the running transaction */
    uint8_t dev;
    uint8_t addr;
} l9963e_pending_t;

/* link state that belongs to one L9963T (dual ring: one per transceiver) */
typedef struct {
    const l9963e_port_t *port;
    l9963e_link_mode_t link_mode;
    bool txen_level;
    bool pin_pending;
    uint32_t t_pin_us;
} l9963e_xcvr_state_t;

typedef struct {
    uint8_t step;
    uint8_t x;            /* device being addressed */
    uint8_t tries;
    uint32_t t_mark_us;   /* start of current wait */
    uint32_t t_start_us;  /* start of the whole start-up */
    uint32_t elapsed_ms;  /* accumulated time (wrap safe) */
} l9963e_startup_t;
/** @endcond */

/** l9963e_ring_status_t::open_after when no open point was found. */
#define L9963E_RING_NO_BREAK (0xFFu)

/**
 * @brief Result of a dual-ring check (l9963e_ring_check(), see l9963e_ring.h).
 * Masks: bit n-1 = device n.
 */
typedef struct {
    bool checked;          /**< a check ran since the ring was attached / the chain started */
    bool intact;           /**< every device answers through the bottom AND the top transceiver reaches
                                device n: one open cable can be survived */
    uint32_t bottom_mask;  /**< devices that answered through the bottom transceiver */
    uint32_t top_mask;     /**< devices that answered through the top transceiver (probed only as far
                                as needed: device n when the bottom reaches everything) */
    uint32_t route_top;    /**< devices the library now reaches through the top transceiver */
    uint32_t lost_mask;    /**< devices reachable through neither transceiver */
    /** Lowest open point: the cable above device open_after is open (0 = bottom transceiver to
     *  device 1, n = device n to the top transceiver); L9963E_RING_NO_BREAK if none. */
    uint8_t open_after;
} l9963e_ring_status_t;

/**
 * @brief Driver handle. Allocate it statically; all members are private -
 *        use the accessor functions.
 */
typedef struct l9963e {
    const l9963e_port_t *port;    /* transceiver in use (dual ring: changes) */
    const l9963e_port_t *port_main; /* port of l9963e_init(): lock, log, FAULT pin */
    l9963e_config_t cfg;
    l9963e_link_mode_t link_mode;
    l9963e_chain_state_t chain_state;
    l9963e_iso_freq_t iso_freq;   /* frequency currently used on the link */
    l9963e_timing_t timing;       /* timing for iso_freq */
    uint32_t t_last_cmd_us;       /* end of the last command frame */
    uint32_t gap_after_last_us;   /* gap the last command frame requires */
    bool any_cmd;                 /* a command was sent since init */
    bool txen_level;              /* last level driven on TXEN */
    bool pin_pending;             /* a latched pin changed: wait the setup time before the next NCS */
    uint32_t t_pin_us;            /* time of that pin change */
    uint8_t rc;                   /* rolling counter (GSW bit 24) of the last command */
    bool rc_verified;             /* the devices mirrored the rolling counter often enough */
    uint8_t rc_hits;              /* consecutive mirrored answers before verification */
    uint8_t rc_misses;            /* not mirrored answers before verification */
    uint8_t rc_good;              /* mirrored answers before verification (total, saturating) */
    l9963e_pending_t pending;
    uint32_t shadow[L9963E_MAX_DEVICES][L9963E_SHADOW_COUNT];
    uint32_t shadow_valid[L9963E_MAX_DEVICES];
    uint32_t gsw_fault_mask;      /* bit n-1: device n reported GSW internal failure */
    uint32_t responding_mask;     /* bit n-1: device n answered during start-up */
    l9963e_stats_t stats;
    l9963e_error_info_t last_error;
    l9963e_startup_t su;
    struct {
        bool attached;              /* top transceiver attached (l9963e_ring_attach) */
        uint8_t active;             /* 0 = bottom, 1 = top transceiver in use */
        bool in_check;              /* l9963e_ring_check running: no automatic failover */
        l9963e_xcvr_state_t other;  /* saved state of the transceiver not in use */
        uint32_t route_top;         /* bit n-1: device n is reached through the top transceiver */
        l9963e_ring_status_t status;
    } ring;
} l9963e_t;

/** One queued operation of a transaction. @cond INTERNAL */
typedef struct {
    uint8_t dev;
    uint8_t addr;
    uint8_t flags;
    uint8_t rc; /* rolling counter value sent with this op */
    uint32_t data;
    uint32_t *out;
    l9963e_status_t st;
} l9963e_txn_op_t;
/** @endcond */

/** A batch of register accesses executed together (keep it on the stack). */
typedef struct {
    l9963e_t *h;
    uint8_t n;
    bool overflow;
    l9963e_txn_op_t ops[L9963E_TXN_MAX_OPS];
} l9963e_txn_t;

/* ---- life cycle ----------------------------------------------------------- */

/**
 * @brief Initialise a handle. No bus traffic.
 *
 * Validates @p cfg, copies it, derives the timing model and chooses the link
 * strategy from @p port->caps. Call l9963e_chain_start() afterwards.
 *
 * @param h    handle (static storage)
 * @param port platform port, must stay valid
 * @param cfg  configuration (copied)
 * @retval L9963E_OK, L9963E_ERR_PARAM (NULL / missing spi_xfer or time_us), L9963E_ERR_CONFIG
 */
l9963e_status_t l9963e_init(l9963e_t *h, const l9963e_port_t *port, const l9963e_config_t *cfg);

/** Read-only access to the active configuration. */
const l9963e_config_t *l9963e_get_config(const l9963e_t *h);

/** Timing currently used on the link. */
const l9963e_timing_t *l9963e_get_timing(const l9963e_t *h);

/** Communication counters. */
const l9963e_stats_t *l9963e_get_stats(const l9963e_t *h);

/** Details of the last error. */
l9963e_error_info_t l9963e_last_error(const l9963e_t *h);

/** Bit mask (bit n-1 = device n) of devices whose last answer had the GSW failure bit set. */
uint32_t l9963e_gsw_faults(const l9963e_t *h);

/** Answer strategy in use. */
l9963e_link_mode_t l9963e_link_mode(const l9963e_t *h);

/* ---- transactions --------------------------------------------------------- */

/** Start an empty transaction on @p h. */
void l9963e_txn_begin(l9963e_t *h, l9963e_txn_t *t);

/** Queue a read of @p addr on device @p dev (1..31); the value is stored in @p out when run. */
void l9963e_txn_read(l9963e_txn_t *t, uint8_t dev, uint8_t addr, uint32_t *out);

/** Queue a write; @p dev = 0 broadcasts to all devices. The device echo is verified. */
void l9963e_txn_write(l9963e_txn_t *t, uint8_t dev, uint8_t addr, uint32_t data);

/**
 * @brief Execute all queued operations.
 *
 * Failed answers (CRC, echo, special frame, missing answer) cause a
 * resynchronisation and a repetition of the whole transaction, up to
 * cfg.timing.retries times. The shadow registers are updated for all
 * successful writes.
 *
 * @return L9963E_OK if every operation succeeded, otherwise the status of the
 *         first failed one (details: l9963e_last_error()).
 */
l9963e_status_t l9963e_txn_run(l9963e_txn_t *t);

/** Status of operation @p index after l9963e_txn_run(). */
l9963e_status_t l9963e_txn_op_status(const l9963e_txn_t *t, uint8_t index);

/* ---- register access ------------------------------------------------------ */

/** Read one register. */
l9963e_status_t l9963e_reg_read(l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t *value);

/** Read @p n registers of one device in one pipelined transaction. */
l9963e_status_t l9963e_reg_read_multi(l9963e_t *h, uint8_t dev, const uint8_t *addrs, uint32_t *values, uint8_t n);

/** Write one register (dev 0 = broadcast). Write-only command bits may be included. */
l9963e_status_t l9963e_reg_write(l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t value);

/**
 * @brief Read-modify-write the bits in @p mask (dev 0 = every device).
 *
 * Uses the shadow copy for configuration registers when it is valid, so no
 * read frame is needed. Bits outside @p mask keep their value; write-only
 * command bits are only set if they are part of @p mask and @p value.
 */
l9963e_status_t l9963e_reg_update(l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t mask, uint32_t value);

/** Shadow value of a configuration register (false if not known). */
bool l9963e_shadow_get(const l9963e_t *h, uint8_t dev, uint8_t addr, uint32_t *value);

/** Forget all shadow values (after a reset or wake-up the device content is unknown). */
void l9963e_shadow_invalidate(l9963e_t *h);

/**
 * @brief Compare the shadow copy with the devices (detects unexpected resets).
 * @param[out] mismatch_dev first device with a difference (0 if none)
 * @param[out] mismatch_addr register of that difference
 * @retval L9963E_OK all equal, L9963E_ERR_READBACK difference found, other = communication error
 */
l9963e_status_t l9963e_shadow_verify(l9963e_t *h, uint8_t *mismatch_dev, uint8_t *mismatch_addr);

/**
 * @brief Burst read (DS §4.2.4.2): @p cmd 0x78 (18 frames), 0x7A (13) or 0x7B (14).
 *
 * Every frame index is validated; a missing frame fails the whole burst
 * (and triggers a retry) instead of leaving stale data.
 * Note: 0x78 clears the cell data-ready bits, 0x7B resets the coulomb counter.
 * @param[out] frames array with at least 18 entries, receives the 18-bit payloads
 */
l9963e_status_t l9963e_burst_read(l9963e_t *h, uint8_t dev, uint8_t cmd, uint32_t *frames);

/**
 * @brief Re-synchronise the answer queue (drains stale answers of the L9963T).
 *
 * Called automatically after communication errors; exposed for tests and for
 * use after an MCU reset with a chain that is still awake.
 */
l9963e_status_t l9963e_link_resync(l9963e_t *h);

/**
 * @brief Change the frequency used by the MCU side (L9963T ISOFREQ pin and timing).
 *
 * Low level: does NOT reprogram the devices. Use l9963e_set_iso_freq() from
 * l9963e_chain.h for the complete, datasheet-ordered switch.
 */
void l9963e_link_set_freq(l9963e_t *h, l9963e_iso_freq_t freq);

/** Send one raw command frame without expecting an answer (wake-up pulse). */
l9963e_status_t l9963e_link_send_raw(l9963e_t *h, const uint8_t frame[L9963E_FRAME_LEN]);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_CORE_H */
