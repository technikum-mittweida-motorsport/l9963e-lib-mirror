/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_config.h
 * @brief The one place where a chain is configured.
 *
 * Usage:
 * @code
 *   l9963e_config_t cfg;
 *   l9963e_config_default(&cfg);        // safe datasheet defaults
 *   cfg.chain.n_devices   = 10u;        // change only what differs
 *   cfg.cells.enable_mask = 0x38FFu;    // cells 1-8 and 12-14
 *   cfg.vcell.ov_mv       = 4200u;
 *   if (l9963e_config_validate(&cfg, &err) != L9963E_OK) { puts(err.field); }
 * @endcode
 *
 * All values are in physical units (mV, mA, us, cm). The library converts them
 * to register codes and reports values that do not fit (see validate()).
 * Every field documents its datasheet source. docs/configuration.md has a
 * beginner-friendly walk-through.
 */
#ifndef L9963E_CONFIG_H
#define L9963E_CONFIG_H

#include "l9963e_types.h"
#include "l9963e_timing.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Number of cell channels of one L9963E. */
#define L9963E_CELLS (14u)
/** Number of analog GPIOs (GPIO3..GPIO9). Index 0 = GPIO3. */
#define L9963E_GPIOS (7u)

/** Communication timeout: device sleeps if no frame arrives for this time (DS Table 11). */
typedef enum {
    L9963E_COMM_TIMEOUT_32MS = 0u,
    L9963E_COMM_TIMEOUT_256MS = 1u,
    L9963E_COMM_TIMEOUT_1024MS = 2u,
    L9963E_COMM_TIMEOUT_2048MS = 3u
} l9963e_comm_timeout_t;

/** ADC acquisition window TCYCLEADC (DS Table 38). Longer = less noise, slower. */
typedef enum {
    L9963E_ADC_FILTER_290US = 0u, /**< wait 380 us for data */
    L9963E_ADC_FILTER_1_16MS,     /**< wait 1.34 ms */
    L9963E_ADC_FILTER_2_32MS,     /**< wait 2.61 ms */
    L9963E_ADC_FILTER_9_28MS,     /**< wait 10.27 ms */
    L9963E_ADC_FILTER_18_56MS,    /**< wait 20.48 ms */
    L9963E_ADC_FILTER_37_12MS,    /**< wait 40.89 ms */
    L9963E_ADC_FILTER_74_24MS,    /**< wait 81.72 ms */
    L9963E_ADC_FILTER_148_48MS    /**< wait 163.4 ms */
} l9963e_adc_filter_t;

/** Period of cyclic conversions TCYCLE / TCYCLE_SLEEP (DS Table 68). */
typedef enum {
    L9963E_TCYCLE_100MS = 0u,
    L9963E_TCYCLE_200MS,
    L9963E_TCYCLE_400MS,
    L9963E_TCYCLE_800MS,
    L9963E_TCYCLE_1_6S,
    L9963E_TCYCLE_3_2S,
    L9963E_TCYCLE_6_4S,
    L9963E_TCYCLE_12_8S
} l9963e_tcycle_t;

/** How often an optional step runs during cyclic conversions (NCYCLE_x, DS Table 68). */
typedef enum {
    L9963E_NCYCLE_OFF = 0u,
    L9963E_NCYCLE_EVERY_1,
    L9963E_NCYCLE_EVERY_4,
    L9963E_NCYCLE_EVERY_16,
    L9963E_NCYCLE_EVERY_64,
    L9963E_NCYCLE_EVERY_128,
    L9963E_NCYCLE_EVERY_512,
    L9963E_NCYCLE_EVERY_1024
} l9963e_ncycle_t;

/** Settling time before the conversion routine when balancing auto pause is on (T_CELL_SET). */
typedef enum {
    L9963E_TCELL_SET_0 = 0u,
    L9963E_TCELL_SET_175US,
    L9963E_TCELL_SET_350US,
    L9963E_TCELL_SET_700US
} l9963e_tcell_set_t;

/** VTREF regulator (NTC bias) mode, DS Table 55. */
typedef enum {
    L9963E_VTREF_OFF = 0u,  /**< regulator disabled (reset default) */
    L9963E_VTREF_ON,        /**< permanently on */
    L9963E_VTREF_DYNAMIC    /**< on only during conversions (saves current) */
} l9963e_vtref_mode_t;

/** Use of one of GPIO3..GPIO9 (DS §4.9). */
typedef enum {
    L9963E_GPIO_ANALOG_RATIO = 0u, /**< analog, result relative to VTREF (typical NTC divider) */
    L9963E_GPIO_ANALOG_ABS,        /**< analog, absolute voltage */
    L9963E_GPIO_DIGITAL_IN,        /**< digital input */
    L9963E_GPIO_DIGITAL_OUT        /**< digital output */
} l9963e_gpio_mode_t;

/** Balancing mode (Balmode). */
typedef enum {
    L9963E_BAL_MANUAL = 1u, /**< MCU starts/stops, watchdog TBAL_TIMEOUT protects */
    L9963E_BAL_TIMED = 2u   /**< each cell stops after its own programmed time */
} l9963e_bal_mode_t;

/** Heartbeat period on the FAULT line (DS Table 37). */
typedef enum {
    L9963E_HEARTBEAT_4MS = 0u,
    L9963E_HEARTBEAT_8MS,
    L9963E_HEARTBEAT_32MS,
    L9963E_HEARTBEAT_128MS
} l9963e_heartbeat_t;

/** Configuration of one analog/digital GPIO. */
typedef struct {
    l9963e_gpio_mode_t mode;
    /** Under-temperature limit: fault if the GPIO voltage is ABOVE this value (NTC cold = high voltage).
     *  Unit: mV (ANALOG_ABS) or 1/10000 of VTREF (ANALOG_RATIO). 0 = threshold at minimum. */
    uint16_t ut_limit;
    /** Over-temperature limit: fault if the GPIO voltage is BELOW this value (NTC hot = low voltage).
     *  Same unit as ut_limit. */
    uint16_t ot_limit;
    bool mask_ot_ut;      /**< true: do not report OT/UT of this GPIO (CSA_GPIO_MSK) */
    bool mask_fastchg_ot; /**< true: do not report fast-charge OT (Faultmask2) */
    bool output_high;     /**< DIGITAL_OUT only: initial level */
} l9963e_gpio_config_t;

/** Complete chain configuration. Fill with l9963e_config_default(), then adapt. */
typedef struct {
    /** Daisy chain and isoSPI link. */
    struct {
        uint8_t n_devices;                  /**< L9963E devices in the chain, 1..L9963E_MAX_DEVICES */
        l9963e_iso_freq_t iso_freq;         /**< link speed after addressing (addressing always runs slow) */
        uint8_t iso_amplitude;              /**< out_res_tx_iso 0..3 (DS Table 18), also drives TXAMP pin if >= 2 */
        bool dual_ring;                     /**< true: top device keeps its ISOH port enabled (ring, l9963e_ring.h) */
        bool ring_failover;                 /**< dual ring: on a failed transaction check the ring and
                                                 reach cut-off devices through the top transceiver */
        bool lock_isofreq;                  /**< write-protect iso_freq_sel/isotx_en_h after init (no speed change later!) */
        l9963e_comm_timeout_t comm_timeout; /**< sleep after this time without communication */
        bool comm_timeout_disable;          /**< true: never sleep because of missing communication */
        uint16_t wire_length_cm;            /**< longest twisted pair between two nodes, for the timing model */
        uint16_t wire_eps_r_x100;           /**< insulation permittivity x100 (PE 225, PVC 400) */
        bool reset_on_init;                 /**< true: an already awake chain is soft-reset before addressing */
        bool rolling_counter;               /**< toggle GSW bit 24 per command and check its mirror (DS 4.11.24) */
    } chain;

    /** Communication timing (0 = derived from the datasheet model). */
    struct {
        uint32_t inter_frame_us;   /**< override of the inter-frame gap */
        uint16_t safety_permille;  /**< factor on equation (20), default 1500 (= x1.5, ST recommendation) */
        uint32_t burst_wait_us;    /**< override of the wait after a burst command */
        uint32_t wakeup_us;        /**< wait after a wake-up frame, default TWAKEUP = 2000 us */
        uint8_t retries;           /**< repetitions of a failed transaction, default 2 */
        uint32_t startup_timeout_ms; /**< give up chain start-up after this time, default 2000 ms */
    } timing;

    /** FAULT line (DS §4.3). */
    struct {
        bool faulth_enable;            /**< enable FAULTH receiver on all but the top device */
        bool heartbeat_enable;         /**< heartbeat PWM on FAULTL */
        l9963e_heartbeat_t heartbeat;  /**< heartbeat period */
    } fault_line;

    /** Cell channels. */
    struct {
        uint16_t enable_mask;           /**< bit n = cell n+1 connected (min. 4 cells, DS §1) */
    } cells;

    /** Voltage conversion routine (DS §4.12). */
    struct {
        l9963e_adc_filter_t filter_on_demand; /**< ADC_FILTER_SOC */
        l9963e_adc_filter_t filter_cyclic;    /**< ADC_FILTER_CYCLE */
        l9963e_adc_filter_t filter_sleep;     /**< ADC_FILTER_SLEEP (only the first 4 values are allowed) */
        bool cyclic_enable;                   /**< CONF_CYCLIC_EN: background conversions in Normal state */
        bool cyclic_continuous;               /**< CYCLIC_CONTINOUS: back-to-back instead of every tcycle */
        bool cyclic_update;                   /**< CYCLIC_UPDATE: cyclic results update the measurement registers */
        l9963e_tcycle_t tcycle;               /**< cyclic period in Normal state */
        l9963e_tcycle_t tcycle_sleep;         /**< cyclic wake-up period in Sleep */
        l9963e_ncycle_t ncycle_gpio;          /**< GPIO measurement every n cycles */
        l9963e_ncycle_t ncycle_hwsc;          /**< hardware self check every n cycles */
        l9963e_ncycle_t ncycle_gpio_term;     /**< GPIO open check every n cycles */
        l9963e_ncycle_t ncycle_cell_term;     /**< cell open check every n cycles */
        l9963e_ncycle_t ncycle_bal_term;      /**< balancing open check every n cycles */
        l9963e_tcell_set_t t_cell_set;        /**< settling time (needs bal_auto_pause) */
        bool bal_auto_pause;                  /**< pause balancing during conversions */
        bool bal_timer_auto_pause;            /**< freeze balancing timer during the pause */
        bool adc_swap;                        /**< CROSS_ODD_EVEN_CELL: swap ADCs (latent fault coverage) */
        bool adc_cross_check;                 /**< ADC_CROSS_CHECK instead of cell open check */
        l9963e_vtref_mode_t vtref;            /**< NTC bias regulator */
    } adc;

    /** Cell voltage thresholds (DS Table 39, resolution 22.784 mV). */
    struct {
        uint16_t ov_mv;     /**< cell over-voltage, 0 = disabled (code 0) */
        uint16_t uv_mv;     /**< cell under-voltage */
        uint16_t bal_uv_mv; /**< balancing stops on a cell below this voltage (Vcell_bal_UV_delta_thr) */
        uint16_t bal_uv_mask; /**< bit n: ignore balancing-UV of cell n+1 (Faultmask) */
    } vcell;

    /** Stack (sum of cells) thresholds (DS Table 40, resolution 364.544 mV). */
    struct {
        uint32_t ov_mv;
        uint32_t uv_mv;
    } vsum;

    /** GPIO3..GPIO9; index 0 = GPIO3. */
    struct {
        l9963e_gpio_config_t pin[L9963E_GPIOS];
        bool gpio7_wakeup;          /**< GPIO7 as wake-up input (needs DIGITAL_IN) */
        uint16_t fastchg_ot_delta;  /**< fast-charge OT delta, mV (abs) or 1/10000 VTREF (ratio) */
    } gpio;

    /** Current sense and coulomb counter (DS §4.6, §4.13). */
    struct {
        uint32_t shunt_uohm;          /**< shunt resistance in micro-ohm (0.1 mOhm = 100) */
        bool coulomb_counter_enable;  /**< CoulombCounter_en */
        uint32_t ovc_normal_ma;       /**< over-current threshold in Normal state, 0 = maximum */
        uint32_t ovc_sleep_ma;        /**< over-current threshold in cyclic wake-up, 0 = maximum */
        bool ovc_normal_mask;         /**< ovc_norm_msk */
        bool ovc_sleep_mask;          /**< ovc_sleep_msk */
    } current;

    /** Passive balancing (DS §4.7). */
    struct {
        l9963e_bal_mode_t mode;   /**< manual or timed */
        bool timer_fine;          /**< TimedBalacc: true = 4 s steps, false = 8 min 32 s steps */
        bool silent_balancing;    /**< slp_bal_conf: continue timed balancing while sleeping */
    } balancing;

    /** Further safety mechanisms. */
    struct {
        bool clock_monitor;        /**< clk_mon_en */
        uint32_t faultmask2_extra; /**< raw mask bits OR-ed into Faultmask2 (EEPROM/RAM CRC masks) */
    } safety;
} l9963e_config_t;

/** Where validation failed. */
typedef struct {
    const char *field;  /**< e.g. "vcell.ov_mv" */
    const char *reason; /**< human readable */
} l9963e_config_error_t;

/** Fill @p cfg with the library defaults (datasheet reset values where sensible). */
void l9963e_config_default(l9963e_config_t *cfg);

/**
 * @brief Check ranges and dependencies of a configuration.
 * @param[out] err optional, receives the first problem found
 * @retval L9963E_OK or L9963E_ERR_CONFIG
 */
l9963e_status_t l9963e_config_validate(const l9963e_config_t *cfg, l9963e_config_error_t *err);

#ifdef __cplusplus
}
#endif

#endif /* L9963E_CONFIG_H */
