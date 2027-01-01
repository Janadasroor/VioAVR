#pragma once
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/device.hpp"
#include <array>
#include <functional>

namespace vioavr::core {

/// Clock Controller (AVR8X — CLKCTRL)
///
/// Emulates MCLKCTRLA (clock source select), MCLKCTRLB (prescaler),
/// MCLKLOCK, MCLKSTATUS, and all oscillator control registers.
///
/// The key runtime effect: when firmware writes MCLKCTRLB, the effective
/// CPU frequency changes. Consumers (e.g. UART baud rate calculator) must
/// call `cpu_frequency_hz()` rather than using a hard-coded constant.
///
/// When wired to an AvrCpu via `set_ccp_check_callback()`, CCP (Configuration
/// Change Protection) write sequences are enforced on MCLKCTRLA, MCLKCTRLB,
/// and MCLKLOCK.
class ClkCtrl : public IoPeripheral {
public:
    // MCLKCTRLA bits
    static constexpr u8 CLKSEL_MASK    = 0x03U;
    static constexpr u8 CLKSEL_DX_MASK = 0x07U;
    static constexpr u8 CLKOUT_MASK    = 0x80U;

    // MCLKCTRLB bits
    static constexpr u8 PEN_MASK  = 0x01U; ///< Prescaler enable
    static constexpr u8 PDIV_MASK = 0x1EU; ///< Prescaler division [4:1]

    // MCLKSTATUS bits (megaAVR-0)
    static constexpr u8 SOSC_MASK    = 0x01U;
    static constexpr u8 OSC20MS_MASK = 0x10U;
    static constexpr u8 OSC32KS_MASK = 0x20U;

    // MCLKSTATUS bits (AVR-Dx/Ex per ATDF)
    static constexpr u8 OSCHFS_MASK     = 0x02U;
    static constexpr u8 DX_OSC32KS_MASK = 0x04U;
    static constexpr u8 XOSC32KS_MASK   = 0x08U;
    static constexpr u8 EXTS_MASK       = 0x10U;
    static constexpr u8 PLLS_MASK       = 0x20U;
    static constexpr u8 XOSCHFS_MASK    = 0x80U;

    // OSCHFCTRLA bits (AVR-Dx/Ex)
    static constexpr u8 OSCHF_AUTOTUNE_MASK = 0x01U;
    static constexpr u8 OSCHF_FRQSEL_MASK   = 0x3CU;
    static constexpr u8 OSCHF_FRQSEL_SHIFT  = 2U;

    // PLLCTRLA bits (AVR-Dx/Ex)
    static constexpr u8 PLL_MULFAC_MASK = 0x03U;
    static constexpr u8 PLL_SOURCE_MASK = 0x40U;

    // Clock source IDs (CLKSEL)
    enum class ClockSource : u8 {
        osc20m    = 0x00U, ///< 20 MHz internal RC (megaAVR-0) / OSCHF (AVR-Dx/Ex)
        osculp32k = 0x01U, ///< 32.768 kHz ULP
        xosc32k   = 0x02U, ///< 32.768 kHz crystal
        extclk    = 0x03U, ///< External clock pin
        xoschf    = 0x04U, ///< External high-frequency crystal/clock (AVR-Dx/Ex)
    };

    using FrequencyChangedCallback = std::function<void(u32 new_hz)>;
    using CcpCheckCallback = std::function<bool()>;

    explicit ClkCtrl(const ClkctrlDescriptor& desc, u32 base_freq_hz = 20'000'000U) noexcept
        : desc_(desc), base_freq_hz_(base_freq_hz)
    {
        size_t ri = 0;
        auto add_range = [&](u16 begin, u16 end) {
            if (begin != 0U && ri < ranges_.size()) {
                ranges_[ri++] = {begin, end};
            }
        };
        if (desc_.ctrla_address != 0U) {
            // MCLKCTRLA..MCLKSTATUS are at base+0..base+3
            add_range(desc_.ctrla_address, static_cast<u16>(desc_.ctrla_address + 3U));
        }
        // Ensure MCLKSTATUS is mapped on AVR-Dx/Ex where it sits at base+5 (0x65)
        if (desc_.mclkstatus_address != 0U &&
            (desc_.ctrla_address == 0U ||
             desc_.mclkstatus_address < desc_.ctrla_address ||
             desc_.mclkstatus_address > static_cast<u16>(desc_.ctrla_address + 3U))) {
            add_range(desc_.mclkstatus_address, desc_.mclkstatus_address);
        }
        // AVR-Dx/Ex extended oscillator & PLL registers (mapped first when present
        // so they take precedence over megaAVR-0 OSC20M aliases at 0x68/0x69)
        const bool oschf_aliases_osc20m =
            desc_.osc20mctrla_address != 0U &&
            ((desc_.oschfctrla_address >= desc_.osc20mctrla_address &&
              desc_.oschfctrla_address <= static_cast<u16>(desc_.osc20mctrla_address + 2U)) ||
             (desc_.oschftune_address >= desc_.osc20mctrla_address &&
              desc_.oschftune_address <= static_cast<u16>(desc_.osc20mctrla_address + 2U)));
        if (desc_.osc20mctrla_address != 0U && !oschf_aliases_osc20m) {
            // OSC20M registers at base+0x10..base+0x12
            add_range(desc_.osc20mctrla_address, static_cast<u16>(desc_.osc20mctrla_address + 2U));
        }
        // OSC32K at base+0x18
        add_range(desc_.osc32kctrla_address, desc_.osc32kctrla_address);
        // XOSC32K at base+0x1C
        add_range(desc_.xosc32kctrla_address, desc_.xosc32kctrla_address);
        // AVR-Dx/Ex extended oscillator & PLL registers
        add_range(desc_.oschfctrla_address, desc_.oschfctrla_address);
        add_range(desc_.oschftune_address, desc_.oschftune_address);
        add_range(desc_.pllctrla_address, desc_.pllctrla_address);
        add_range(desc_.xoschfctrla_address, desc_.xoschfctrla_address);
        if (dx_ex_mode()) {
            mclkctrlb_ = 0x00U;
            oschfctrla_ = 0x0CU; // FRQSEL = 0x03 (4 MHz default on AVR-Dx/Ex)
        }
        update_status();
        recompute_freq();
    }

    [[nodiscard]] std::string_view name() const noexcept override { return "CLKCTRL"; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override {
        size_t count = 0;
        while (count < ranges_.size() && ranges_[count].begin != 0U) ++count;
        return {ranges_.data(), count};
    }
    [[nodiscard]] ClockDomain clock_domain() const noexcept override { return ClockDomain::io; }

    void reset() noexcept override {
        mclkctrla_    = 0x00U;
        mclkctrlb_    = dx_ex_mode() ? 0x00U : 0x11U;
        mclklock_     = 0x00U;
        osc20mctrla_  = 0x00U;
        osc20mcaliba_ = 0x00U;
        osc20mcalibb_ = 0x00U;
        osc32kctrla_  = 0x00U;
        xosc32kctrla_ = 0x00U;
        oschfctrla_   = dx_ex_mode() ? 0x0CU : 0x00U;
        oschftune_    = 0x00U;
        pllctrla_     = 0x00U;
        xoschfctrla_  = 0x00U;
        update_status();
        recompute_freq();
    }

    void tick(u64) noexcept override {}

    u8 read(u16 address) noexcept override {
        if (address == desc_.ctrla_address)         return mclkctrla_;
        if (address == desc_.ctrlb_address)         return mclkctrlb_;
        if (address == desc_.mclklock_address)      return mclklock_;
        if (address == desc_.mclkstatus_address)    return mclkstatus_;
        if (desc_.oschfctrla_address != 0U && address == desc_.oschfctrla_address)   return oschfctrla_;
        if (desc_.oschftune_address != 0U && address == desc_.oschftune_address)     return oschftune_;
        if (desc_.pllctrla_address != 0U && address == desc_.pllctrla_address)       return pllctrla_;
        if (desc_.xoschfctrla_address != 0U && address == desc_.xoschfctrla_address) return xoschfctrla_;
        if (address == desc_.osc20mctrla_address)   return osc20mctrla_;
        if (address == desc_.osc20mcalib_address)   return osc20mcaliba_;
        if (desc_.osc20mcalib_address != 0U &&
            address == static_cast<u16>(desc_.osc20mcalib_address + 1U)) return osc20mcalibb_;
        if (address == desc_.osc32kctrla_address)   return osc32kctrla_;
        if (address == desc_.xosc32kctrla_address)  return xosc32kctrla_;
        return 0U;
    }

    void write(u16 address, u8 value) noexcept override {
        // LOCKEN prevents writes to MCLKCTRLA/B once set; CCP protects all three.
        const bool locked = (mclklock_ & 0x01U) != 0U;
        const bool ccp_ok = !ccp_check_ || ccp_check_();

        if (address == desc_.ctrla_address && !locked && ccp_ok) {
            mclkctrla_ = value;
            update_status();
            recompute_freq();
        } else if (address == desc_.ctrlb_address && !locked && ccp_ok) {
            mclkctrlb_ = value;
            recompute_freq();
        } else if (address == desc_.mclklock_address && !locked && ccp_ok) {
            mclklock_ = value & 0x01U;
        }
        // mclkstatus_ is read-only
        else if (desc_.oschfctrla_address != 0U && address == desc_.oschfctrla_address && ccp_ok) {
            oschfctrla_ = value;
            update_status();
            recompute_freq();
        } else if (desc_.oschftune_address != 0U && address == desc_.oschftune_address && ccp_ok) {
            oschftune_ = value;
        } else if (desc_.pllctrla_address != 0U && address == desc_.pllctrla_address && ccp_ok) {
            pllctrla_ = value;
            update_status();
            recompute_freq();
        } else if (desc_.xoschfctrla_address != 0U && address == desc_.xoschfctrla_address && ccp_ok) {
            xoschfctrla_ = value;
            update_status();
            recompute_freq();
        } else if (address == desc_.osc20mctrla_address) {
            osc20mctrla_ = value;
        } else if (address == desc_.osc20mcalib_address) {
            osc20mcaliba_ = value & 0x7FU;
        } else if (desc_.osc20mcalib_address != 0U &&
                   address == static_cast<u16>(desc_.osc20mcalib_address + 1U)) {
            osc20mcalibb_ = value;
        } else if (address == desc_.osc32kctrla_address) {
            osc32kctrla_ = value;
        } else if (address == desc_.xosc32kctrla_address) {
            xosc32kctrla_ = value;
        }
    }

    /// Returns true when operating in AVR-Dx/Ex extended mode.
    [[nodiscard]] bool dx_ex_mode() const noexcept {
        return desc_.is_dx_ex || desc_.oschfctrla_address != 0U;
    }

    /// Returns the effective CPU clock frequency in Hz after prescaler.
    [[nodiscard]] u32 cpu_frequency_hz() const noexcept { return effective_freq_hz_; }

    /// Returns the configured OSCHF frequency (AVR-Dx/Ex FRQSEL table).
    [[nodiscard]] u32 oschf_frequency_hz() const noexcept {
        if (!dx_ex_mode()) return base_freq_hz_;
        const u8 frqsel = static_cast<u8>((oschfctrla_ & OSCHF_FRQSEL_MASK) >> OSCHF_FRQSEL_SHIFT);
        switch (frqsel) {
            case 0x0U: return 1'000'000U;
            case 0x1U: return 2'000'000U;
            case 0x2U: return 3'000'000U;
            case 0x3U: return 4'000'000U;
            case 0x5U: return 8'000'000U;
            case 0x6U: return 12'000'000U;
            case 0x7U: return 16'000'000U;
            case 0x8U: return 20'000'000U;
            case 0x9U: return 24'000'000U;
            default:   return base_freq_hz_;
        }
    }

    /// Returns the PLL output frequency (0 when PLL MULFAC == 0).
    [[nodiscard]] u32 pll_frequency_hz() const noexcept {
        const u8 mulfac = static_cast<u8>(pllctrla_ & PLL_MULFAC_MASK);
        if (mulfac == 0U) return 0U;
        const u32 src = (pllctrla_ & PLL_SOURCE_MASK) != 0U
                            ? (ext_clock_hz_ != 0U ? ext_clock_hz_ : base_freq_hz_)
                            : oschf_frequency_hz();
        return src * static_cast<u32>(mulfac + 1U);
    }

    /// Returns the base (source) frequency before prescaler.
    [[nodiscard]] u32 source_frequency_hz() const noexcept {
        const u8 sel = static_cast<u8>(mclkctrla_ & clksel_mask());
        switch (static_cast<ClockSource>(sel)) {
            case ClockSource::osc20m:    return dx_ex_mode() ? oschf_frequency_hz() : base_freq_hz_;
            case ClockSource::osculp32k: return 32'768U;
            case ClockSource::xosc32k:   return 32'768U;
            case ClockSource::extclk:    return ext_clock_hz_;
            case ClockSource::xoschf:    return ext_clock_hz_ != 0U ? ext_clock_hz_ : base_freq_hz_;
            default:                     return dx_ex_mode() ? oschf_frequency_hz() : base_freq_hz_;
        }
    }

    /// Set callback invoked whenever the computed CPU frequency changes.
    void set_frequency_changed_callback(FrequencyChangedCallback cb) noexcept {
        on_freq_changed_ = std::move(cb);
    }

    /// Set callback checked before accepting writes to CCP-protected registers.
    void set_ccp_check_callback(CcpCheckCallback cb) noexcept {
        ccp_check_ = std::move(cb);
    }

    /// Override the base OSC20M frequency (default 3.333 MHz = 20 MHz / 6).
    void set_base_frequency(u32 hz) noexcept { base_freq_hz_ = hz; recompute_freq(); }

    /// Set the external clock pin frequency used when CLKSEL=EXTCLK/XOSCHF.
    void set_ext_clock_hz(u32 hz) noexcept { ext_clock_hz_ = hz; recompute_freq(); }

    [[nodiscard]] ClockSource clock_source() const noexcept {
        return static_cast<ClockSource>(mclkctrla_ & clksel_mask());
    }

    /// Raw XOSC32KCTRLA value (CSUT[1:0] = start-up time for the 32K crystal).
    [[nodiscard]] u8 xosc32k_ctrl() const noexcept { return xosc32kctrla_; }

    /// Raw OSCHFTUNE value (AVR-Dx/Ex).
    [[nodiscard]] u8 oschf_tune() const noexcept { return oschftune_; }

    /// OSCHF autotune enable flag (AVR-Dx/Ex).
    [[nodiscard]] bool oschf_autotune_enabled() const noexcept {
        return (oschfctrla_ & OSCHF_AUTOTUNE_MASK) != 0U;
    }

    /// Ready status helpers for AVR-Dx/Ex.
    [[nodiscard]] bool oschf_ready() const noexcept { return (mclkstatus_ & OSCHFS_MASK) != 0U; }
    [[nodiscard]] bool pll_ready() const noexcept { return (mclkstatus_ & PLLS_MASK) != 0U; }

private:
    /// PDIV encoding → prescaler divisor (ATmega4809 datasheet Table 10-2)
    static constexpr u32 pdiv_table[16] = {
        2, 4, 8, 16, 32, 64, 1, 1, 6, 10, 12, 24, 48, 1, 1, 1
    };

    [[nodiscard]] u8 clksel_mask() const noexcept {
        return dx_ex_mode() ? CLKSEL_DX_MASK : CLKSEL_MASK;
    }

    void update_status() noexcept {
        // In the emulator all oscillators are always "ready"
        mclkstatus_ = 0x00U;
        const u8 sel = static_cast<u8>(mclkctrla_ & clksel_mask());
        if (dx_ex_mode()) {
            // OSCHF is ready in Dx/Ex mode
            mclkstatus_ |= OSCHFS_MASK;
            if ((pllctrla_ & PLL_MULFAC_MASK) != 0U) {
                mclkstatus_ |= PLLS_MASK;
            }
            if (static_cast<ClockSource>(sel) == ClockSource::xoschf) {
                mclkstatus_ |= XOSCHFS_MASK;
            } else if (static_cast<ClockSource>(sel) == ClockSource::osculp32k) {
                mclkstatus_ |= DX_OSC32KS_MASK;
            } else if (static_cast<ClockSource>(sel) == ClockSource::xosc32k) {
                mclkstatus_ |= XOSC32KS_MASK;
            } else if (static_cast<ClockSource>(sel) == ClockSource::extclk) {
                mclkstatus_ |= EXTS_MASK;
            }
            return;
        }
        switch (static_cast<ClockSource>(sel)) {
            case ClockSource::osc20m:    mclkstatus_ |= OSC20MS_MASK; break;
            case ClockSource::osculp32k: mclkstatus_ |= OSC32KS_MASK; break;
            case ClockSource::xosc32k:   mclkstatus_ |= 0x40U; break;
            case ClockSource::extclk:    mclkstatus_ |= 0x80U; break;
            default:                     mclkstatus_ |= OSC20MS_MASK; break;
        }
    }

    void recompute_freq() noexcept {
        u32 src = source_frequency_hz();
        u32 old = effective_freq_hz_;

        if (mclkctrlb_ & PEN_MASK) {
            u8 pdiv_idx = (mclkctrlb_ & PDIV_MASK) >> 1U;
            u32 divisor = pdiv_table[pdiv_idx & 0x0FU];
            effective_freq_hz_ = src / divisor;
        } else {
            effective_freq_hz_ = src;
        }

        if (effective_freq_hz_ != old && on_freq_changed_)
            on_freq_changed_(effective_freq_hz_);
    }

    const ClkctrlDescriptor desc_;
    std::array<AddressRange, 8> ranges_{};

    u8 mclkctrla_{0x00U};
    u8 mclkctrlb_{0x11U};   ///< PEN=1, PDIV=0x08 → /6 (megaAVR-0 default)
    u8 mclklock_{0x00U};
    u8 mclkstatus_{0x10U};  ///< OSC20MS ready
    u8 osc20mctrla_{0x00U};
    u8 osc20mcaliba_{0x00U};
    u8 osc20mcalibb_{0x00U};
    u8 osc32kctrla_{0x00U};
    u8 xosc32kctrla_{0x00U};
    u8 oschfctrla_{0x00U};
    u8 oschftune_{0x00U};
    u8 pllctrla_{0x00U};
    u8 xoschfctrla_{0x00U};

    u32 base_freq_hz_{20'000'000U}; ///< OSC20M raw frequency; prescaler applied in recompute_freq()
    u32 ext_clock_hz_{0U};
    u32 effective_freq_hz_{20'000'000U};

    FrequencyChangedCallback on_freq_changed_;
    CcpCheckCallback ccp_check_;
};

} // namespace vioavr::core
