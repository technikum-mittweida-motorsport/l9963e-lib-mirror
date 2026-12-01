/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_sim.h
 * @brief Behavioural model of an L9963E daisy chain (+ L9963T) for host tests.
 *
 * The simulator implements a complete ::l9963e_port_t, so the library runs
 * against it unchanged. Time is virtual: every call to time_us() advances the
 * clock by 1 us, delay_us() and SPI transfers advance it by their duration.
 *
 * Modelled (with the datasheet section):
 *  - register file per device with reset values, RW/RO/WO/RLR semantics (ch. 5)
 *  - Sleep / Init / Normal states, wake-up by any frame + TWAKEUP (4.1)
 *  - addressing: chip_ID only writable in Init, broadcast, ISOH forwarding (4.1.2.2)
 *  - out-of-frame answers with a propagation delay per chain position (4.2.4, 6.11.5)
 *  - L9963T RX queue, TXEN, BNE, ISOFREQ switching rule (L9963T 3.4, 4.4)
 *  - SPI master unit with special frames for the direct SPI PHY (4.2.4.4)
 *  - rolling counter mirror in the GSW (4.11.24)
 *  - bursts 0x78/0x7A/0x7B built from DS Tables 24-26 (independent of the library)
 *  - on-demand conversions, balancing FSM, coulomb counter, comm timeout
 *  - fault injection: corrupted / dropped answers, missing burst frames
 *  - checks: commands sent while an answer is still in flight (inter-frame violation)
 *  - dual access ring: second L9963T at the top, answers in both directions, open cables (4.2.3)
 */
#ifndef L9963E_SIM_H
#define L9963E_SIM_H

#include "l9963e/l9963e.h"
#include "l9963e/l9963e_regs_meta.h"

#ifdef __cplusplus
extern "C" {
#endif

#define L9963E_SIM_MAX_DEV (31u)
#define L9963E_SIM_QUEUE (64u)

typedef enum { L9963E_SIM_SLEEP = 0, L9963E_SIM_INIT, L9963E_SIM_NORMAL } l9963e_sim_state_t;

typedef struct {
    uint32_t reg[L9963E_REG_ADDR_MAX + 1u];
    l9963e_sim_state_t state;
    bool waking;
    uint32_t wake_at_us;
    uint32_t last_rx_us;       /* last valid frame received (comm timeout) */
    /* analog inputs */
    uint16_t cell_code[14];
    uint16_t gpio_code[7];     /* absolute 89 uV codes */
    uint16_t vtref_code;
    uint32_t current_code;     /* 18 bit two's complement */
    uint8_t temp_code;
    uint16_t cell_open_mask;   /* injected open cell inputs (bit n = cell n+1) */
    bool gpi[7];               /* digital input levels GPIO3..9 */
    bool gsw_fault;            /* report internal failure in GSW */
    int32_t pcb_drop_uv[14];   /* voltage drop while the PCB-open diagnostic current flows */
    /* NVM */
    uint16_t nvm[7];
    uint8_t nvm_cntr;
    bool nvm_key1;
    uint32_t nvm_busy_until_us;
    /* conversion / counters */
    bool converting;
    uint32_t conv_done_us;
    uint32_t conv_flags;       /* ADCV_CONV WO bits of the running conversion */
    uint32_t cc_t0_us;
    bool bal_running;
    uint32_t bal_end_us;
    uint32_t frames_seen;
} l9963e_sim_dev_t;

typedef struct {
    uint8_t frame[5];
    uint32_t ready_us;
    l9963e_iso_freq_t freq;   /* frequency the answer travels with */
    bool valid;
} l9963e_sim_answer_t;

struct l9963e_sim;

/** One L9963T in slave mode between an MCU SPI and the isoSPI chain. */
typedef struct {
    struct l9963e_sim *sim;
    uint8_t side;                        /* 0 = bottom (ISOL of device 1), 1 = top (ISOH of device n, ring) */
    bool txen;
    bool isofreq_pin;
    bool txamp_pin;
    bool dis_pin;
    l9963e_iso_freq_t tx_freq;           /* frequency the next transmitted frame uses */
    l9963e_iso_freq_t rx_freq;           /* ISOFREQ latched at the last NCS assertion (RX side) */
    l9963e_sim_answer_t inflight[L9963E_SIM_QUEUE];
    uint8_t rxq[L9963E_SIM_QUEUE][5];
    uint8_t rxq_head;
    uint8_t rxq_count;
    uint8_t rxq_limit;                   /* frames the RX queue holds, more are dropped */
    bool txen_prev, txen_pending;
    uint32_t txen_change_us;
    bool isofreq_prev, isofreq_pending;
    uint32_t isofreq_change_us;
    uint32_t frames;                     /* SPI frames exchanged through this transceiver */
    uint32_t commands;                   /* valid command frames it transmitted */
} l9963e_sim_xcvr_t;

typedef struct l9963e_sim {
    l9963e_port_t port;                  /* bottom transceiver (ctx = &x[0]) */
    l9963e_port_t port_top;              /* top transceiver of a dual ring (ctx = &x[1]) */
    uint32_t now_us;
    uint32_t byte_time_us;    /* SPI byte duration, default 2 us */
    uint8_t n_devices;
    l9963e_sim_dev_t dev[L9963E_SIM_MAX_DEV];

    /* L9963T transceivers: x[0] bottom, x[1] top (only with l9963e_sim_ring_init) */
    l9963e_sim_xcvr_t x[2];
    bool ring;                           /* top transceiver connected to ISOH of device n */
    /** Open cables: bit k = cable between node k and node k+1, where node 0 is the bottom
     *  transceiver, node 1..n the devices and node n+1 the top transceiver. */
    uint32_t link_open;
    bool bcast_echo;                     /* L9963T PHY: devices echo broadcasts (default false) */

    /* direct SPI master unit */
    uint8_t master_out[5];
    bool master_has_answer;
    uint32_t master_ready_us;

    /* fault injection (decremented when applied) */
    uint32_t inject_corrupt;             /* flip a bit in the next n answers */
    uint32_t inject_drop;                /* drop the next n answers */
    uint8_t inject_burst_drop_index;     /* drop this frame index of the next burst (0xFF = off) */
    uint32_t inject_stale;               /* push n stale frames into the RX queue */
    bool rc_broken;                      /* devices do not mirror the rolling counter */

    /* observations */
    uint32_t frames;
    uint32_t commands;
    uint32_t broadcasts;
    uint32_t gap_violations;             /* command while an answer was still travelling */
    uint32_t rc_seen[2];                 /* rolling counter values received */
    uint32_t wake_frames;
    /* L9963T pin sampling at NCS (DS13590 3.2.1.6): a level change needs pin_setup_ns */
    uint32_t pin_setup_ns;               /* default 1400 ns (TTXEN_DEGLITCH + RC filter) */
    uint32_t pin_setup_violations;       /* NCS came too early after a TXEN/ISOFREQ change */
    uint32_t bcast_while_waking;         /* broadcast writes that reached a unit before TWAKEUP */
    /* time base seen by the library */
    uint32_t time_res_us;                /* time_us() returns multiples of this (default 1) */
    uint32_t last_cmd_us;                /* real time at the end of the last transmitted command */
    uint32_t min_cmd_gap_us;             /* shortest real gap: end of a command -> start of the next */
} l9963e_sim_t;

/**
 * @brief Create a powered, sleeping chain of @p n devices.
 * @param phy      L9963E_PHY_L9963T or L9963E_PHY_DIRECT_SPI
 * @param has_txen L9963T TXEN pin wired
 * @param has_bne  L9963T BNE pin wired
 */
void l9963e_sim_init(l9963e_sim_t *s, uint8_t n, l9963e_phy_t phy, bool has_txen, bool has_bne);

/** Port to pass to l9963e_init(). */
const l9963e_port_t *l9963e_sim_port(l9963e_sim_t *s);

/**
 * @brief Add a second L9963T at the top of the chain (dual access ring, DS 6.11.3).
 *
 * Model of the ring (DS 4.2.3 "Dual access ring"): a device accepts commands on both
 * ports and sends its answer in both directions; ISOH only works with isotx_en_h = 1.
 * Frames that pass the whole chain land in the RX queue of the opposite transceiver.
 * Break cables with l9963e_sim_t::link_open. Call after l9963e_sim_init() (L9963T PHY).
 */
void l9963e_sim_ring_init(l9963e_sim_t *s, bool has_txen, bool has_bne);

/** Port of the top transceiver, for l9963e_ring_attach(). */
const l9963e_port_t *l9963e_sim_port_top(l9963e_sim_t *s);

/** Let virtual time pass (conversions finish, timeouts expire). */
void l9963e_sim_advance(l9963e_sim_t *s, uint32_t us);

/** Set a cell voltage in millivolt (dev 1..n, cell 1..14). */
void l9963e_sim_set_cell_mv(l9963e_sim_t *s, uint8_t dev, uint8_t cell, uint32_t mv);

/** Set a GPIO input voltage in millivolt (gpio 3..9) and VTREF (gpio 0). */
void l9963e_sim_set_gpio_mv(l9963e_sim_t *s, uint8_t dev, uint8_t gpio, uint32_t mv);

/** Set the shunt voltage in nanovolt. */
void l9963e_sim_set_isense_nv(l9963e_sim_t *s, uint8_t dev, int32_t nv);

/** Direct register access for test setup / inspection. */
uint32_t *l9963e_sim_reg(l9963e_sim_t *s, uint8_t dev, uint8_t addr);

/**
 * @brief Shortcut for link tests: all devices awake, addressed 1..n, ISOH enabled
 *        (except the top one, unless a ring is attached) and running at @p f.
 *        Pins of both transceivers are set to match.
 */
void l9963e_sim_force_addressed(l9963e_sim_t *s, l9963e_iso_freq_t f);

/** Put the whole chain to sleep and clear chip IDs (as after power-on). */
void l9963e_sim_power_cycle(l9963e_sim_t *s);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_SIM_H */
