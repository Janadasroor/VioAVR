#pragma once
#include "vioavr/core/io_peripheral.hpp"
#include "vioavr/core/device.hpp"
#include <string_view>
#include <string>
#include <array>
#include <vector>

namespace vioavr::core {

class Psc final : public IoPeripheral {
public:
    Psc(std::string_view name, const PscDescriptor& desc, class PinMux* pin_mux = nullptr);
    ~Psc() override = default;

    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;
    void set_memory_bus(MemoryBus* bus) noexcept override { bus_ = bus; }

    void reset() noexcept override;
    void tick(u64 elapsed_cycles) noexcept override;
    
    [[nodiscard]] u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;
    
    [[nodiscard]] bool read_output_a() const noexcept { return output_a_; }
    [[nodiscard]] bool read_output_b() const noexcept { return output_b_; }
    [[nodiscard]] bool read_output_c() const noexcept { return output_c_; }
    [[nodiscard]] bool read_output_d() const noexcept { return output_d_; }

    void connect_adc_trigger(class Adc& adc) noexcept { adc_trigger_ = &adc; }
    void notify_fault(bool level, u8 channel = 0) noexcept;

    [[nodiscard]] bool pending_interrupt_request(InterruptRequest& req) const noexcept override;
    bool consume_interrupt_request(InterruptRequest& req) noexcept override;

private:
    std::string name_;
    const PscDescriptor& desc_;
    std::vector<AddressRange> ranges_;
    
    // 12-bit Counter and Registers
    u16 counter_ {0};
    u8 pctl_ {0};
    u8 psoc_ {0};
    u8 pconf_ {0};
    u8 pim_ {0};
    u8 pifr_ {0};
    u16 picr_ {0};
    u8 pom_ {0};
    
    u16 ocrsa_ {0};
    u16 ocrra_ {0};
    u16 ocrsb_ {0};
    u16 ocrrb_ {0};
    // Double-buffered shadow registers latched at end-of-cycle while PRUNn=1 (and PLOCKn=0)
    u16 ocrsa_buf_ {0};
    u16 ocrra_buf_ {0};
    u16 ocrsb_buf_ {0};
    u16 ocrrb_buf_ {0};
    bool ocr_buf_dirty_ {false};
    
    u8 pfrc0a_ {0};
    u8 pfrc0b_ {0};

    // Temp for 16-bit access
    u8 temp_high_ {0};
    u8 read_temp_high_ {0};

    class Adc* adc_trigger_ {nullptr};
    class PinMux* pin_mux_ {nullptr};
    class MemoryBus* bus_ {nullptr};

    bool down_counting_ {false};
    bool fault_active_ {false};
    bool last_fault_level_ {false};
    bool last_fault_level_b_ {false};
    bool fault_pending_restart_ {false};
    u64 cycle_accumulator_ {0};
    u8 ramp_number_ {0}; // For Two-Ramp / Four-Ramp modes
    
    struct FaultChannel {
        bool level {false};
        u8 filter_samples {0};
        bool filtered_level {false};
        u16 blanking_counter {0};
        u16 blanking_duration {0}; // Set via descriptor or register
    };
    FaultChannel fault_a_{};
    FaultChannel fault_b_{};
    
    bool last_pulse_a_ {false};
    bool last_pulse_b_ {false};

    // Output States
    bool output_a_ {false};
    bool output_b_ {false};
    bool output_c_ {false};
    bool output_d_ {false};

    void latch_buffered_ocr() noexcept;
    void notify_adc() noexcept;
    void update_outputs() noexcept;
    void evaluate_interrupts() noexcept;
};

} // namespace vioavr::core
