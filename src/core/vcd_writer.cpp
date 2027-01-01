#include "vioavr/core/vcd_writer.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <cstdint>

namespace vioavr::core {

namespace {

bool is_valid_vcd_token(const std::string& s) {
    if (s.empty()) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return c > 0x20 && c < 0x7F;
    });
}

uint64_t mask_to_width(uint64_t value, int width) {
    if (width >= 64) return value;
    if (width <= 0) return 0;
    return value & ((uint64_t{1} << width) - 1ULL);
}

} // namespace

VcdWriter::VcdWriter(const std::string& filename) : file_(filename) {
}

VcdWriter::~VcdWriter() {
    if (file_.is_open()) {
        if (file_.good()) {
            file_ << "$dumpoff\n$end\n";
            file_.flush();
        }
        file_.close();
    }
}

void VcdWriter::add_signal(const std::string& name, int width, const std::string& id) {
    if (width <= 0 || width > 64) return;
    if (!is_valid_vcd_token(name) || !is_valid_vcd_token(id)) return;
    signals_[id] = {name, width, false, 0, 0.0, false};
}

void VcdWriter::add_real_signal(const std::string& name, const std::string& id) {
    if (!is_valid_vcd_token(name) || !is_valid_vcd_token(id)) return;
    signals_[id] = {name, 64, true, 0, 0.0, false};
}

void VcdWriter::write_header() {
    if (!file_.is_open() || !file_.good()) return;

    std::time_t t = std::time(nullptr);
    std::tm tm_buf {};
#ifdef _WIN32
    gmtime_s(&tm_buf, &t);
#else
    gmtime_r(&t, &tm_buf);
#endif
    file_ << "$date " << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S UTC") << " $end\n";
    file_ << "$version VioAVR 1.0 $end\n";
    file_ << "$timescale 1ns $end\n";
    file_ << "$scope module top $end\n";

    for (const auto& [id, sig] : signals_) {
        if (sig.is_real) {
            file_ << "$var real 64 " << id << " " << sig.name << " $end\n";
        } else {
            file_ << "$var wire " << sig.width << " " << id << " " << sig.name << " $end\n";
        }
    }

    file_ << "$upscope $end\n";
    file_ << "$enddefinitions $end\n";
    file_ << "$dumpvars\n";
    file_ << "$end\n";
    file_.flush();
    timestamps_since_flush_ = 0;
}

void VcdWriter::update_signal(const std::string& id, uint64_t value) {
    if (!file_.is_open() || !file_.good()) return;

    auto it = signals_.find(id);
    if (it == signals_.end() || it->second.is_real) return;
    if (it->second.width <= 0 || it->second.width > 64) return;

    const uint64_t masked = mask_to_width(value, it->second.width);
    if (!it->second.has_value || it->second.last_value != masked) {
        if (it->second.width == 1) {
            file_ << masked << id << "\n";
        } else {
            file_ << "b";
            for (int i = it->second.width - 1; i >= 0; i--) {
                file_ << ((masked >> i) & 1ULL);
            }
            file_ << " " << id << "\n";
        }
        it->second.last_value = masked;
        it->second.has_value = true;
    }
}

void VcdWriter::update_real_signal(const std::string& id, double value) {
    if (!file_.is_open() || !file_.good()) return;

    auto it = signals_.find(id);
    if (it == signals_.end() || !it->second.is_real) return;

    const bool same_value = it->second.has_value &&
        ((std::isnan(it->second.last_real_value) && std::isnan(value)) ||
         it->second.last_real_value == value);
    if (!same_value) {
        file_ << "r" << std::setprecision(16) << value << " " << id << "\n";
        it->second.last_real_value = value;
        it->second.has_value = true;
    }
}

void VcdWriter::next_timestamp(uint64_t ns) {
    if (!file_.is_open() || !file_.good()) return;

    if (ns > current_time_) {
        current_time_ = ns;
        file_ << "#" << current_time_ << "\n";
        if (++timestamps_since_flush_ >= kFlushInterval) {
            file_.flush();
            timestamps_since_flush_ = 0;
        }
    }
}

void VcdWriter::flush() {
    if (file_.is_open() && file_.good()) {
        file_.flush();
        timestamps_since_flush_ = 0;
    }
}

} // namespace vioavr::core
