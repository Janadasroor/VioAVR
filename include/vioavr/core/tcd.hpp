#pragma once
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/device.hpp"
#include "vioavr/core/pin_mux.hpp"
#include <functional>

namespace vioavr::core {

class Tcd final : public IoPeripheral {
public:
    explicit Tcd(const TcdDescriptor& desc) noexcept;

    void set_pin_mux(PinMux* pm) noexcept { pin_mux_ = pm; }
    void set_ccp_check_callback(std::function<bool()> cb) noexcept { ccp_check_ = std::move(cb); }

    [[nodiscard]] std::string_view name() const noexcept override { return "TCD"; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;

    void reset() noexcept override;
    void tick(u64 elapsed_cycles) noexcept override;

    [[nodiscard]] u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;

    [[nodiscard]] bool pending_interrupt_request(InterruptRequest& request) const noexcept override;
    [[nodiscard]] bool consume_interrupt_request(InterruptRequest& request) noexcept override;
    [[nodiscard]] bool supports_interrupt_mask() const noexcept override { return true; }

private:
    void update_interrupt_pending() noexcept;
    void run_counter(u64 cycles) noexcept;
    void init_waveform_state() noexcept;
    void update_outputs() noexcept;
    [[nodiscard]] bool get_wo_level(u8 index) const noexcept;
    u8 reg_offset(u16 address) const noexcept;

    TcdDescriptor desc_;
    PinMux* pin_mux_{};
    std::function<bool()> ccp_check_{};
    std::array<AddressRange, 1> ranges_{};

    u8 ctrla_{0};
    u8 ctrlb_{0};
    u8 ctrlc_{0};
    u8 ctrld_{0};
    u8 ctrle_{0};
    u8 evctrla_{0};
    u8 evctrlB_{0};
    u8 intctrl_{0};
    u8 intflags_{0};
    u8 status_{0};
    u8 inputctrla_{0};
    u8 inputctrlb_{0};
    u8 faultctrl_{0};
    u8 dlyctrl_{0};
    u8 dlyval_{0};
    u8 ditctrl_{0};
    u8 ditval_{0};
    u8 dbgctrl_{0};
    u16 capturea_{0};
    u16 captureb_{0};
    u16 cmpaset_{0};
    u16 cmpacl_{0};
    u16 cmpbset_{0};
    u16 cmpbcl_{0};
    u16 cmpaset_buf_{0};
    u16 cmpacl_buf_{0};
    u16 cmpbset_buf_{0};
    u16 cmpbcl_buf_{0};
    bool cmp_sync_pending_{false};
    bool cmp_buf_dirty_{false};
    bool diseoc_pending_{false};
    u8 temp_{0};

    u16 counter_{0};
    u64 accumulated_cycles_{0};
    bool enabled_{false};
    bool int_pending_{false};
    // Multi-ramp state (TwoRamp/FourRamp/DualSlope; unused by OneRamp).
    u8 ramp_{0};
    bool counting_down_{false};
};

} // namespace vioavr::core
