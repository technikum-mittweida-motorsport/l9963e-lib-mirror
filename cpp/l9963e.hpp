/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e.hpp
 * @brief Header-only C++11 wrapper around the C library.
 *
 * No heap, no exceptions, no RTTI: builds with GCC 4.9 and -fno-exceptions -fno-rtti.
 * Every call returns the library status (`L9963E::Status`); nothing is hidden.
 *
 * @code
 *   L9963E::Config cfg;
 *   cfg.devices(4).isoFast().cells(0x3FFF).vcellLimits(2800, 4200).ntcRatio(3, 9766, 98);
 *
 *   L9963E::Chain chain(myPort, cfg);       // port: see l9963e_port.h / docs/porting.md
 *   if (chain.start() != L9963E_OK) { ... } // wake-up, addressing, configuration + read-back
 *
 *   chain.convert();                        // all devices at once, waits for the result
 *   l9963e_cells_t cells;
 *   chain.device(1).readCells(cells);       // cells.uv[0] = cell 1 in microvolt
 * @endcode
 *
 * The C structs (l9963e_cells_t, l9963e_faults_t, ...) are used directly; see the
 * C headers for their fields. raw() / handle() give access to everything else.
 */
#ifndef L9963E_HPP
#define L9963E_HPP

#include "l9963e/l9963e.h"

namespace L9963E
{

/// Result of every call (L9963E_OK on success), see l9963e_types.h.
typedef l9963e_status_t Status;

/// Text of a status code, e.g. for logs.
inline const char *toString(Status s) { return l9963e_status_str(s); }

/// Link speed.
enum class IsoFreq : uint8_t { Slow = L9963E_ISO_SLOW, Fast = L9963E_ISO_FAST };

// -------------------------------------------------------------------------------------
/// Fluent builder around ::l9963e_config_t. Starts from l9963e_config_default().
// -------------------------------------------------------------------------------------
class Config
{
public:
    Config() { l9963e_config_default(&c_); }
    explicit Config(const l9963e_config_t &c) : c_(c) {}

    // --- chain ----------------------------------------------------------------------
    Config &devices(uint8_t n) { c_.chain.n_devices = n; return *this; }
    Config &isoFast() { c_.chain.iso_freq = L9963E_ISO_FAST; return *this; }
    Config &isoSlow() { c_.chain.iso_freq = L9963E_ISO_SLOW; return *this; }
    Config &isoAmplitude(uint8_t level) { c_.chain.iso_amplitude = level; return *this; }
    /// dual ring (second L9963T at the top, Chain::ringAttach): top device keeps ISOH on;
    /// @p failover: on a link error check the ring and reach cut-off devices from the top
    Config &dualRing(bool on = true, bool failover = true) { c_.chain.dual_ring = on; c_.chain.ring_failover = failover; return *this; }
    Config &lockIsoFreq(bool on = true) { c_.chain.lock_isofreq = on; return *this; }
    Config &commTimeout(l9963e_comm_timeout_t t) { c_.chain.comm_timeout = t; c_.chain.comm_timeout_disable = false; return *this; }
    Config &noCommTimeout() { c_.chain.comm_timeout_disable = true; return *this; }
    /// longest cable between two nodes and its insulation (permittivity x100), for the timing model
    Config &wire(uint16_t length_cm, uint16_t eps_r_x100 = 400u) { c_.chain.wire_length_cm = length_cm; c_.chain.wire_eps_r_x100 = eps_r_x100; return *this; }
    Config &resetOnInit(bool on = true) { c_.chain.reset_on_init = on; return *this; }
    Config &rollingCounter(bool on = true) { c_.chain.rolling_counter = on; return *this; }

    // --- timing ---------------------------------------------------------------------
    Config &interFrameUs(uint32_t us) { c_.timing.inter_frame_us = us; return *this; }
    Config &safetyPermille(uint16_t p) { c_.timing.safety_permille = p; return *this; }
    Config &retries(uint8_t n) { c_.timing.retries = n; return *this; }
    Config &startupTimeoutMs(uint32_t ms) { c_.timing.startup_timeout_ms = ms; return *this; }

    // --- fault line -----------------------------------------------------------------
    Config &faultLine(bool faulth, bool heartbeat = false, l9963e_heartbeat_t period = L9963E_HEARTBEAT_4MS)
    {
        c_.fault_line.faulth_enable = faulth;
        c_.fault_line.heartbeat_enable = heartbeat;
        c_.fault_line.heartbeat = period;
        return *this;
    }

    // --- cells / ADC ------------------------------------------------------------------
    /// bit n = cell n+1 connected
    Config &cells(uint16_t mask) { c_.cells.enable_mask = mask; return *this; }
    Config &adcFilter(l9963e_adc_filter_t f) { c_.adc.filter_on_demand = f; return *this; }
    Config &vtref(l9963e_vtref_mode_t m) { c_.adc.vtref = m; return *this; }
    Config &cyclic(l9963e_tcycle_t period, bool continuous = false)
    {
        c_.adc.cyclic_enable = true;
        c_.adc.tcycle = period;
        c_.adc.cyclic_continuous = continuous;
        return *this;
    }

    // --- limits ---------------------------------------------------------------------
    Config &vcellLimits(uint16_t uv_mv, uint16_t ov_mv) { c_.vcell.uv_mv = uv_mv; c_.vcell.ov_mv = ov_mv; return *this; }
    Config &vsumLimits(uint32_t uv_mv, uint32_t ov_mv) { c_.vsum.uv_mv = uv_mv; c_.vsum.ov_mv = ov_mv; return *this; }
    Config &balancingUv(uint16_t mv) { c_.vcell.bal_uv_mv = mv; return *this; }

    // --- GPIO3..9 (gpio = datasheet number 3..9) -----------------------------------
    Config &gpioMode(uint8_t gpio, l9963e_gpio_mode_t m) { pin(gpio).mode = m; return *this; }
    /// NTC divider, ratiometric: limits in 1/10000 of VTREF (UT: voltage above, OT: voltage below)
    Config &ntcRatio(uint8_t gpio, uint16_t ut_x10000, uint16_t ot_x10000)
    {
        l9963e_gpio_config_t &p = pin(gpio);
        p.mode = L9963E_GPIO_ANALOG_RATIO;
        p.ut_limit = ut_x10000;
        p.ot_limit = ot_x10000;
        return *this;
    }
    /// analog absolute: limits in mV
    Config &analogAbs(uint8_t gpio, uint16_t ut_mv, uint16_t ot_mv)
    {
        l9963e_gpio_config_t &p = pin(gpio);
        p.mode = L9963E_GPIO_ANALOG_ABS;
        p.ut_limit = ut_mv;
        p.ot_limit = ot_mv;
        return *this;
    }
    Config &maskOtUt(uint8_t gpio, bool masked = true) { pin(gpio).mask_ot_ut = masked; return *this; }

    // --- current / balancing ------------------------------------------------------------
    Config &shunt(uint32_t micro_ohm) { c_.current.shunt_uohm = micro_ohm; return *this; }
    Config &coulombCounter(bool on = true) { c_.current.coulomb_counter_enable = on; return *this; }
    Config &overCurrent(uint32_t normal_ma, uint32_t sleep_ma) { c_.current.ovc_normal_ma = normal_ma; c_.current.ovc_sleep_ma = sleep_ma; return *this; }
    Config &balancing(l9963e_bal_mode_t mode, bool fine_timer = false, bool silent = false)
    {
        c_.balancing.mode = mode;
        c_.balancing.timer_fine = fine_timer;
        c_.balancing.silent_balancing = silent;
        return *this;
    }

    /// Check ranges and dependencies; @p err receives field name and reason.
    Status validate(l9963e_config_error_t *err = nullptr) const { return l9963e_config_validate(&c_, err); }

    l9963e_config_t &raw() { return c_; }
    const l9963e_config_t &raw() const { return c_; }

private:
    /// GPIO3..9; an invalid number changes nothing (validate() would not catch a wrong pin)
    l9963e_gpio_config_t &pin(uint8_t gpio)
    {
        static l9963e_gpio_config_t ignored;
        return (gpio >= 3u && gpio <= 9u) ? c_.gpio.pin[gpio - 3u] : ignored;
    }

    l9963e_config_t c_;
};

class Chain;

// -------------------------------------------------------------------------------------
/// Several register accesses in one pipelined transaction (n accesses = n+1 frames).
// -------------------------------------------------------------------------------------
class Transaction
{
public:
    explicit Transaction(Chain &chain);
    Transaction &read(uint8_t dev, uint8_t addr, uint32_t *out) { l9963e_txn_read(&t_, dev, addr, out); return *this; }
    Transaction &write(uint8_t dev, uint8_t addr, uint32_t value) { l9963e_txn_write(&t_, dev, addr, value); return *this; }
    Status run() { return l9963e_txn_run(&t_); }
    /// status of the access number @p index after run()
    Status status(uint8_t index) const { return l9963e_txn_op_status(&t_, index); }

private:
    l9963e_txn_t t_;
};

// -------------------------------------------------------------------------------------
/// One L9963E in the chain (lightweight view, copy freely). Numbers start at 1.
// -------------------------------------------------------------------------------------
class Device
{
public:
    Device(Chain &chain, uint8_t number) : chain_(&chain), n_(number) {}

    uint8_t number() const { return n_; }

    // --- registers --------------------------------------------------------------------
    Status read(uint8_t addr, uint32_t &value);
    Status write(uint8_t addr, uint32_t value);
    /// read-modify-write of the bits in @p mask (from the shadow copy when possible)
    Status update(uint8_t addr, uint32_t mask, uint32_t value);
    /// one field, with the generated POS/MSK macros: readField(L9963E_REG_BAL_1, L9963E_BAL_1_SLP_BAL_CONF_MSK, v)
    Status readField(uint8_t addr, uint32_t mask, uint32_t &value);
    Status writeField(uint8_t addr, uint32_t mask, uint32_t value);

    // --- measurements -------------------------------------------------------------------
    Status convert(const l9963e_conv_opts_t *opts = nullptr);
    Status readCells(l9963e_cells_t &out);
    Status readGpios(l9963e_gpios_t &out);
    Status readAux(l9963e_aux_t &out);
    Status current(int32_t &ma, bool synchronous = false);

    // --- balancing ----------------------------------------------------------------------
    /// balance the cells in @p mask (bit n = cell n+1); 0 stops
    Status balance(uint16_t mask);
    Status stopBalancing();
    Status balancingInfo(l9963e_bal_info_t &info);

    // --- diagnosis ----------------------------------------------------------------------
    Status faults(l9963e_faults_t &f);
    Status clearFaults();
    Status openWire(uint16_t &open_mask);
    Status selfCheck(l9963e_bist_t &out);
    Status fsm(l9963e_fsm_t &state, l9963e_wake_source_t *wake = nullptr);

    // --- GPIO / limits -----------------------------------------------------------------
    Status gpioMode(uint8_t gpio, l9963e_gpio_mode_t mode);
    Status gpioWrite(uint8_t gpio, bool level);
    Status gpioInputs(uint8_t &levels);
    Status vcellLimits(uint16_t uv_mv, uint16_t ov_mv);

    Status sleep();

private:
    l9963e_t *h();
    Chain *chain_;
    uint8_t n_;
};

// -------------------------------------------------------------------------------------
/// One isoSPI chain. Owns the library handle; not copyable (the handle points to itself).
// -------------------------------------------------------------------------------------
class Chain
{
public:
    /// @p port must stay valid as long as the chain is used.
    Chain(const l9963e_port_t &port, const Config &cfg) : port_(&port), cfg_(cfg.raw()), init_(L9963E_ERR_STATE)
    {
        init_ = l9963e_init(&h_, port_, &cfg_);
    }
    Chain(const Chain &) = delete;
    Chain &operator=(const Chain &) = delete;

    /// result of l9963e_init() (configuration or port problems)
    Status initStatus() const { return init_; }

    /// wake-up, addressing, configuration + read-back (blocking)
    Status start() { return init_ != L9963E_OK ? init_ : l9963e_chain_start_blocking(&h_); }
    /// non-blocking start: call poll() until it no longer returns L9963E_ERR_BUSY
    Status startAsync() { return init_ != L9963E_OK ? init_ : l9963e_chain_start(&h_); }
    Status poll() { return l9963e_chain_poll(&h_); }
    l9963e_chain_state_t state() const { return l9963e_chain_state(&h_); }
    uint32_t foundMask() const { return l9963e_chain_found_mask(&h_); }

    Device device(uint8_t number) { return Device(*this, number); }
    uint8_t size() const { return cfg_.chain.n_devices; }

    /// on-demand conversion of all devices (one broadcast), waits until done
    Status convert(bool gpios = false)
    {
        l9963e_conv_opts_t o = l9963e_conv_opts_t();
        o.gpio = gpios;
        const Status st = l9963e_meas_start(&h_, 0u, &o);
        return st != L9963E_OK ? st : l9963e_meas_wait(&h_, 0u);
    }

    Status setIsoFreq(IsoFreq f) { return l9963e_set_iso_freq(&h_, static_cast<l9963e_iso_freq_t>(f)); }
    Status setCommTimeout(l9963e_comm_timeout_t t, bool disable = false) { return l9963e_set_comm_timeout(&h_, t, disable); }
    Status keepalive() { return l9963e_keepalive(&h_); }
    Status sleep() { return l9963e_chain_sleep(&h_); }
    Status softReset() { return l9963e_soft_reset(&h_, 0u, true); }
    Status probe(uint32_t &responding) { return l9963e_chain_probe(&h_, &responding); }

    // --- dual ring (l9963e_ring.h) -------------------------------------------------------
    /// attach the top transceiver (needs Config::dualRing()); before start()
    Status ringAttach(const l9963e_port_t &top) { return init_ != L9963E_OK ? init_ : l9963e_ring_attach(&h_, &top); }
    bool ringAttached() const { return l9963e_ring_attached(&h_); }
    /// probe the ring from both ends and update the routing (cyclically, e.g. 1 Hz)
    Status ringCheck(l9963e_ring_status_t &status) { return l9963e_ring_check(&h_, &status); }
    Status ringCheck() { return l9963e_ring_check(&h_, nullptr); }
    /// result of the last check (start-up, ringCheck() or automatic failover)
    l9963e_ring_status_t ringStatus() const { return l9963e_ring_get_status(&h_); }
    /// write a changed configuration at run time
    Status update(const Config &cfg)
    {
        cfg_ = cfg.raw();
        return l9963e_config_update(&h_, &cfg_);
    }

    const l9963e_stats_t &stats() const { return *l9963e_get_stats(&h_); }
    l9963e_error_info_t lastError() const { return l9963e_last_error(&h_); }
    const l9963e_timing_t &timing() const { return *l9963e_get_timing(&h_); }

    l9963e_t *handle() { return &h_; }
    const l9963e_t *handle() const { return &h_; }

private:
    const l9963e_port_t *port_;
    l9963e_config_t cfg_;
    l9963e_t h_;
    Status init_;
};

// ---- inline definitions that need Chain ---------------------------------------------

inline Transaction::Transaction(Chain &chain) { l9963e_txn_begin(chain.handle(), &t_); }

inline l9963e_t *Device::h() { return chain_->handle(); }

inline Status Device::read(uint8_t addr, uint32_t &value) { return l9963e_reg_read(h(), n_, addr, &value); }
inline Status Device::write(uint8_t addr, uint32_t value) { return l9963e_reg_write(h(), n_, addr, value); }
inline Status Device::update(uint8_t addr, uint32_t mask, uint32_t value) { return l9963e_reg_update(h(), n_, addr, mask, value); }

inline Status Device::readField(uint8_t addr, uint32_t mask, uint32_t &value)
{
    uint32_t v = 0u;
    const Status st = read(addr, v);
    value = 0u;
    if ((st == L9963E_OK) && (mask != 0u)) {
        uint32_t m = mask;
        uint32_t shift = 0u;
        while ((m & 1u) == 0u) {
            m >>= 1u;
            shift++;
        }
        value = (v & mask) >> shift;
    }
    return st;
}

inline Status Device::writeField(uint8_t addr, uint32_t mask, uint32_t value)
{
    if (mask == 0u) {
        return L9963E_ERR_PARAM;
    }
    uint32_t m = mask;
    uint32_t shift = 0u;
    while ((m & 1u) == 0u) {
        m >>= 1u;
        shift++;
    }
    return update(addr, mask, (value << shift) & mask);
}

inline Status Device::convert(const l9963e_conv_opts_t *opts)
{
    const Status st = l9963e_meas_start(h(), n_, opts);
    return st != L9963E_OK ? st : l9963e_meas_wait(h(), n_);
}
inline Status Device::readCells(l9963e_cells_t &out) { return l9963e_meas_read_cells(h(), n_, &out); }
inline Status Device::readGpios(l9963e_gpios_t &out) { return l9963e_meas_read_gpios(h(), n_, &out); }
inline Status Device::readAux(l9963e_aux_t &out) { return l9963e_meas_read_aux(h(), n_, &out); }
inline Status Device::current(int32_t &ma, bool synchronous) { return l9963e_current_read(h(), n_, synchronous, &ma); }

inline Status Device::balance(uint16_t mask) { return l9963e_bal_balance(h(), n_, mask); }
inline Status Device::stopBalancing() { return l9963e_bal_stop(h(), n_); }
inline Status Device::balancingInfo(l9963e_bal_info_t &info) { return l9963e_bal_info(h(), n_, &info); }

inline Status Device::faults(l9963e_faults_t &f) { return l9963e_diag_read(h(), n_, &f); }
inline Status Device::clearFaults() { return l9963e_diag_clear(h(), n_); }
inline Status Device::openWire(uint16_t &open_mask) { return l9963e_diag_open_wire(h(), n_, &open_mask); }
inline Status Device::selfCheck(l9963e_bist_t &out) { return l9963e_diag_hwsc(h(), n_, &out); }
inline Status Device::fsm(l9963e_fsm_t &state, l9963e_wake_source_t *wake) { return l9963e_fsm_status(h(), n_, &state, wake); }

inline Status Device::gpioMode(uint8_t gpio, l9963e_gpio_mode_t mode) { return l9963e_gpio_set_mode(h(), n_, gpio, mode); }
inline Status Device::gpioWrite(uint8_t gpio, bool level) { return l9963e_gpio_write(h(), n_, gpio, level); }
inline Status Device::gpioInputs(uint8_t &levels) { return l9963e_gpio_read_inputs(h(), n_, &levels); }
inline Status Device::vcellLimits(uint16_t uv_mv, uint16_t ov_mv) { return l9963e_limits_set_vcell(h(), n_, ov_mv, uv_mv); }

inline Status Device::sleep() { return l9963e_go_to_sleep(h(), n_); }

} // namespace L9963E

#endif // L9963E_HPP
