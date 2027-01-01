#pragma once

#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <cstdint>

namespace vioavr::core {

/**
 * @brief A lightweight VCD (Value Change Dump) writer for VioAVR.
 */
class VcdWriter {
public:
    VcdWriter(const std::string& filename);
    ~VcdWriter();

    void add_signal(const std::string& name, int width, const std::string& id);
    void add_real_signal(const std::string& name, const std::string& id);
    void write_header();
    
    void update_signal(const std::string& id, uint64_t value);
    void update_real_signal(const std::string& id, double value);
    void next_timestamp(uint64_t ns);
    void flush();
    [[nodiscard]] bool is_open() const noexcept { return file_.is_open(); }

private:
    std::ofstream file_;
    uint64_t current_time_ = 0;
    uint32_t timestamps_since_flush_ = 0;
    static constexpr uint32_t kFlushInterval = 1024;
    
    struct Signal {
        std::string name;
        int width;
        bool is_real = false;
        uint64_t last_value = 0;
        double last_real_value = 0.0;
        bool has_value = false;
    };
    
    std::map<std::string, Signal> signals_;
};

} // namespace vioavr::core
