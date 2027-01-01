#pragma once

#include "vioavr/core/types.hpp"
#include "vioavr/core/device.hpp"
#include "vioavr/core/io_peripheral.hpp"
#include <vector>
#include <functional>
#include <unordered_map>

namespace vioavr::core {

class MemoryBus;

/**
 * @brief Event System (EVSYS) for modern AVR devices.
 * Routes hardware signals (generators) to users without CPU.
 */
class EventSystem : public IoPeripheral {
public:
    explicit EventSystem(const EvsysDescriptor& desc);

    void reset() noexcept override;
    void tick(u64 elapsed_cycles) noexcept override;

    [[nodiscard]] std::string_view name() const noexcept override { return "EVSYS"; }
    u8 read(u16 address) noexcept override;
    void write(u16 address, u8 value) noexcept override;

    [[nodiscard]] std::span<const AddressRange> mapped_ranges() const noexcept override;
    
    // Core Logic
    void trigger_event(u8 generator_id, bool level = true) noexcept;
    
    [[nodiscard]] bool get_channel_level(u8 channel_index) const noexcept;
    [[nodiscard]] bool get_user_level(u8 user_index) const noexcept;
    [[nodiscard]] bool get_sync_channel_level(u8 channel_index) const noexcept;
    [[nodiscard]] bool get_sync_user_level(u8 user_index) const noexcept;
    
    // Callbacks for users
    // Callbacks for users: true = active/high/rising, false = inactive/low/falling
    using EventCallback = std::function<void(bool level)>;
    void register_user_callback(u8 user_index, EventCallback callback);
    void unregister_user_callback(u8 user_index);
    void register_sync_user_callback(u8 user_index, EventCallback callback);
    void unregister_sync_user_callback(u8 user_index);
    void register_generator_callback(u8 generator_id, EventCallback callback);

    [[nodiscard]] u16 users_base() const noexcept { return desc_.users_address; }

private:
    const EvsysDescriptor desc_;

    u8 strobe_ {0x00};
    std::vector<u8> channels_;
    std::vector<u8> users_;
    u8 sync_strobe_ {0};
    std::vector<u8> sync_channels_;
    std::vector<u8> sync_users_;
    std::vector<bool> channel_levels_;
    std::vector<bool> sync_channel_levels_;

    std::array<AddressRange, 6> ranges_ {};
    
    // Maps user index -> callback
    std::vector<EventCallback> callbacks_;
    std::vector<EventCallback> sync_callbacks_;
    std::unordered_map<u8, std::vector<EventCallback>> generator_callbacks_;

    // Optimized routing cache: generator_id -> list of user indices
    std::unordered_map<u8, std::vector<u8>> routing_cache_;
    std::unordered_map<u8, std::vector<u8>> sync_routing_cache_;
    u8 recursion_depth_ {0};
    void rebuild_cache() noexcept;
};

} // namespace vioavr::core
