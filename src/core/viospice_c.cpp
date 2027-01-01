#include "vioavr/core/viospice_c.h"
#include "vioavr/core/viospice.hpp"
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/uart.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <stdexcept>
#include <type_traits>

using namespace vioavr::core;

extern "C" {

// =========================================================================
// Version
// =========================================================================

VioAvrVersion vioavr_get_api_version(void) {
    return { 0, 1, 0 };
}

// =========================================================================
// Device catalog
// =========================================================================

static const std::vector<std::string>& get_cached_device_names() {
    static const std::vector<std::string> names = []() {
        auto raw = DeviceCatalog::list_devices();
        std::vector<std::string> result;
        result.reserve(raw.size());
        for (auto& n : raw) result.emplace_back(n);
        return result;
    }();
    return names;
}

int vioavr_device_count(void) {
    return static_cast<int>(get_cached_device_names().size());
}

const char* vioavr_device_name(int index) {
    const auto& names = get_cached_device_names();
    if (index < 0 || index >= static_cast<int>(names.size())) return nullptr;
    return names[index].c_str();
}

// =========================================================================
// Arduino board catalog
// =========================================================================

#include "vioavr/core/arduino_board.hpp"

int vioavr_board_count(void) {
    return static_cast<int>(sizeof(kArduinoBoards) / sizeof(kArduinoBoards[0]));
}

const char* vioavr_board_name(int index) {
    if (index < 0 || index >= static_cast<int>(sizeof(kArduinoBoards)/sizeof(kArduinoBoards[0]))) return nullptr;
    return kArduinoBoards[index].name.data();
}

const char* vioavr_board_mcu(int index) {
    if (index < 0 || index >= static_cast<int>(sizeof(kArduinoBoards)/sizeof(kArduinoBoards[0]))) return nullptr;
    return kArduinoBoards[index].mcu.data();
}

uint32_t vioavr_board_clock(int index) {
    if (index < 0 || index >= static_cast<int>(sizeof(kArduinoBoards)/sizeof(kArduinoBoards[0]))) return 0;
    return kArduinoBoards[index].f_cpu;
}

int vioavr_board_pin_count(int index) {
    if (index < 0 || index >= static_cast<int>(sizeof(kArduinoBoards)/sizeof(kArduinoBoards[0]))) return 0;
    return static_cast<int>(kArduinoBoards[index].important_pins.size());
}

VioAvrBoardPin vioavr_board_pin(int board_index, int pin_index) {
    VioAvrBoardPin result = {};
    if (board_index < 0 || board_index >= static_cast<int>(sizeof(kArduinoBoards)/sizeof(kArduinoBoards[0]))) return result;
    const auto& board = kArduinoBoards[board_index];
    if (pin_index < 0 || pin_index >= static_cast<int>(board.important_pins.size())) return result;
    const auto& pin = board.important_pins[pin_index];
    result.arduino_pin = pin.arduino_pin;
    result.port = pin.port;
    result.bit = pin.bit;
    size_t len = std::min(pin.label.size(), sizeof(result.label) - 1);
    std::memcpy(result.label, pin.label.data(), len);
    result.label[len] = '\0';
    result.supports_pwm = 0;
    result.supports_interrupt = 0;
    result.analog_channel = -1;
    return result;
}

const char* vioavr_board_fqbn(int index) {
    if (index < 0 || index >= static_cast<int>(sizeof(kArduinoBoards) / sizeof(kArduinoBoards[0]))) return nullptr;
    return kArduinoBoards[index].fqbn.data();
}

// Full pin mapping for boards with k*FullPins arrays
static const ArduinoPin* get_full_pins(int board_index, int& count) {
    count = 0;
    if (board_index < 0 || board_index >= static_cast<int>(sizeof(kArduinoBoards) / sizeof(kArduinoBoards[0]))) return nullptr;
    const auto& board = kArduinoBoards[board_index];
    // Match by board name to select the right full pin array
    if (board.name == "Uno" || board.name == "Nano" || board.name == "Pro Mini 16V" ||
        board.name == "Pro Mini 8V" || board.name == "Mini" || board.name == "Ethernet" ||
        board.name == "Duemilanove" || board.name == "Fio" || board.name == "LilyPad" ||
        board.name == "Gemma" || board.name == "BT" || board.name == "UNO Mini" ||
        board.name == "UNO WiFi" || board.name == "NG (ATmega8)" || board.name == "NG (ATmega168)") {
        count = sizeof(kUnoFullPins) / sizeof(kUnoFullPins[0]);
        return kUnoFullPins;
    }
    if (board.name == "Mega2560" || board.name == "Mega ADK") {
        count = sizeof(kMegaFullPins) / sizeof(kMegaFullPins[0]);
        return kMegaFullPins;
    }
    if (board.name == "Leonardo" || board.name == "Micro" || board.name == "LilyPad USB" ||
        board.name == "Esplora" || board.name == "Yun" || board.name == "Robot Control" ||
        board.name == "Robot Motor" || board.name == "Industrial 101" || board.name == "Leonardo ETH" ||
        board.name == "Yun Mini" || board.name == "Linino One" || board.name == "Circuit Playground") {
        count = sizeof(kLeonardoFullPins) / sizeof(kLeonardoFullPins[0]);
        return kLeonardoFullPins;
    }
    if (board.name == "Nano Every" || board.name == "Uno WiFi Rev2") {
        count = sizeof(kNanoEveryFullPins) / sizeof(kNanoEveryFullPins[0]);
        return kNanoEveryFullPins;
    }
    return nullptr;
}

int vioavr_board_full_pin_count(int board_index) {
    int count = 0;
    get_full_pins(board_index, count);
    return count;
}

VioAvrBoardPin vioavr_board_full_pin(int board_index, int pin_index) {
    VioAvrBoardPin result = {};
    int count = 0;
    const ArduinoPin* pins = get_full_pins(board_index, count);
    if (!pins || pin_index < 0 || pin_index >= count) return result;
    const auto& pin = pins[pin_index];
    result.arduino_pin = pin.arduino_pin;
    result.port = pin.port;
    result.bit = pin.bit;
    size_t len = std::min(pin.label.size(), sizeof(result.label) - 1);
    std::memcpy(result.label, pin.label.data(), len);
    result.label[len] = '\0';
    result.supports_pwm = 0;
    result.supports_interrupt = 0;
    result.analog_channel = -1;
    return result;
}

// =========================================================================
// Internal helpers
// =========================================================================
// Internal helpers
// =========================================================================

static VioSpice* to_spice(VioSpiceHandle handle) {
    return static_cast<VioSpice*>(handle);
}

static VioAvrError code_to_error(int code) {
    if (code <= 0) return VIOAVR_OK;
    return static_cast<VioAvrError>(code);
}

// =========================================================================
// Lifecycle
// =========================================================================

VioSpiceHandle vioavr_create(const char* device_name) {
    if (!device_name) return nullptr;
    try {
        const DeviceDescriptor* desc = DeviceCatalog::find(device_name);
        if (!desc) {
            desc = DeviceCatalog::find("atmega328p");
        }
        if (!desc) return nullptr;
        return static_cast<VioSpiceHandle>(new VioSpice(*desc));
    } catch (...) {
        return nullptr;
    }
}

void vioavr_destroy(VioSpiceHandle handle) {
    delete to_spice(handle);
}

VioAvrError vioavr_load_hex(VioSpiceHandle handle, const char* path) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    if (!path || !*path) {
        spice->set_error("Invalid hex file path", VIOAVR_ERR_INVALID_PARAM);
        return VIOAVR_ERR_INVALID_PARAM;
    }
    try {
        spice->clear_error();
        bool ok = spice->load_hex(path);
        if (!ok) {
            char buf[512];
            if (spice->last_error().empty()) {
                std::snprintf(buf, sizeof(buf), "Failed to load hex file: %s", path);
            } else {
                std::snprintf(buf, sizeof(buf), "Failed to load hex file: %s (%s)",
                              path, spice->last_error().c_str());
            }
            spice->set_error(buf, VIOAVR_ERR_LOAD_FAILED);
        }
        return ok ? VIOAVR_OK : VIOAVR_ERR_LOAD_FAILED;
    } catch (const std::exception& e) {
        spice->set_error(e.what(), VIOAVR_ERR_LOAD_FAILED);
        return VIOAVR_ERR_LOAD_FAILED;
    } catch (...) {
        spice->set_error("Unknown exception in vioavr_load_hex", VIOAVR_ERR_LOAD_FAILED);
        return VIOAVR_ERR_LOAD_FAILED;
    }
}

VioAvrError vioavr_load_hex_data(VioSpiceHandle handle, const char* hex_data, size_t len) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    if (!hex_data || len == 0) {
        spice->set_error("Empty hex data", VIOAVR_ERR_INVALID_PARAM);
        return VIOAVR_ERR_INVALID_PARAM;
    }
    try {
        spice->clear_error();
        std::string s(hex_data, len);
        HexImage image = HexImageLoader::load_text(s, spice->bus().device());
        if (image.flash_words.empty()) {
            spice->set_error("No flash data found in hex data", VIOAVR_ERR_LOAD_FAILED);
            return VIOAVR_ERR_LOAD_FAILED;
        }
        spice->bus().load_image(image);
        return VIOAVR_OK;
    } catch (const std::exception& e) {
        spice->set_error(e.what(), VIOAVR_ERR_LOAD_FAILED);
        return VIOAVR_ERR_LOAD_FAILED;
    } catch (...) {
        spice->set_error("Unknown exception in vioavr_load_hex_data", VIOAVR_ERR_LOAD_FAILED);
        return VIOAVR_ERR_LOAD_FAILED;
    }
}

void vioavr_reset(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    if (spice) spice->reset();
}

// =========================================================================
// Error inspection
// =========================================================================

VioAvrError vioavr_get_last_error_code(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    return code_to_error(spice->last_error_code());
}

const char* vioavr_get_last_error(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    if (!spice) return "Null handle";
    return spice->last_error().c_str();
}

// =========================================================================
// Execution control
// =========================================================================

void vioavr_set_quantum(VioSpiceHandle handle, uint64_t cycles) {
    auto* spice = to_spice(handle);
    if (spice) spice->set_quantum(cycles);
}

VioAvrError vioavr_step_duration(VioSpiceHandle handle, double seconds) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    spice->step_duration(seconds);
    return VIOAVR_OK;
}

void vioavr_set_frequency(VioSpiceHandle handle, double hz) {
    auto* spice = to_spice(handle);
    if (spice) spice->set_frequency(hz);
}

void vioavr_tick_timer2_async(VioSpiceHandle handle, uint64_t ticks) {
    auto* spice = to_spice(handle);
    if (spice) spice->tick_timer2_async(ticks);
}

#ifdef VIOAVR_HAVE_JIT
void vioavr_enable_jit(VioSpiceHandle handle, bool enabled) {
    auto* spice = to_spice(handle);
    if (spice) spice->cpu().enable_jit(enabled);
}
#endif

// =========================================================================
// Pin mapping & digital I/O
// =========================================================================

void vioavr_add_pin_mapping(VioSpiceHandle handle, const char* port_name, uint8_t bit_index, uint32_t external_id) {
    auto* spice = to_spice(handle);
    if (spice && port_name) spice->add_pin_mapping(port_name, bit_index, external_id);
}

void vioavr_set_external_pin(VioSpiceHandle handle, uint32_t external_id, VioAvrPinLevel level) {
    auto* spice = to_spice(handle);
    if (spice) spice->set_external_pin(external_id,
        (level == VIOAVR_LEVEL_HIGH) ? PinLevel::high : PinLevel::low);
}

VioAvrPinLevel vioavr_get_pin_level(VioSpiceHandle handle, uint32_t external_id) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_LEVEL_LOW;
    auto level = spice->get_pin_level(external_id);
    return (level == PinLevel::high) ? VIOAVR_LEVEL_HIGH : VIOAVR_LEVEL_LOW;
}

int vioavr_consume_pin_changes(VioSpiceHandle handle, VioAvrPinChange* changes, int max_changes) {
    auto* spice = to_spice(handle);
    if (!spice || !changes || max_changes <= 0) return 0;
    auto internal_changes = spice->consume_pin_changes(static_cast<size_t>(max_changes));
    int count = 0;
    for (const auto& change : internal_changes) {
        if (count >= max_changes) break;
        auto ext_id = spice->get_external_id(change.port_name, change.bit_index);
        if (ext_id) {
            changes[count].external_id = *ext_id;
            changes[count].level = change.level ? VIOAVR_LEVEL_HIGH : VIOAVR_LEVEL_LOW;
            changes[count].is_output = change.is_output;
            changes[count].wired_and = change.wired_and;
            count++;
        }
    }
    return count;
}

// =========================================================================
// Analog I/O
// =========================================================================

VioAvrError vioavr_set_external_voltage(VioSpiceHandle handle, uint8_t channel, double voltage_volts) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    spice->set_external_voltage(channel, voltage_volts);
    return VIOAVR_OK;
}

VioAvrError vioavr_set_external_voltage_by_pin(VioSpiceHandle handle, uint32_t external_id, double voltage) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    spice->set_external_voltage_to_digital(external_id, voltage);
    return VIOAVR_OK;
}

VioAvrError vioavr_set_external_voltages(VioSpiceHandle handle, uint32_t count, const uint32_t* external_ids, const double* voltages) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    if (count == 0) return VIOAVR_OK;
    if (!external_ids || !voltages) return VIOAVR_ERR_INVALID_PARAM;
    spice->set_external_voltages(
        std::span<const u32>(external_ids, count),
        std::span<const double>(voltages, count));
    return VIOAVR_OK;
}

void vioavr_set_operating_voltage(VioSpiceHandle handle, double vcc_volts) {
    auto* spice = to_spice(handle);
    if (spice) spice->set_operating_voltage(vcc_volts);
}

int vioavr_get_analog_outputs(VioSpiceHandle handle, double* outputs, int max_outputs) {
    auto* spice = to_spice(handle);
    if (!spice || !outputs || max_outputs <= 0) return 0;
    auto values = spice->get_analog_outputs();
    int count = 0;
    for (const auto& v : values) {
        if (count >= max_outputs) break;
        outputs[count++] = v;
    }
    return count;
}

// =========================================================================
// CPU introspection
// =========================================================================

uint64_t vioavr_get_cycles(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    return spice ? spice->cpu().cycles() : 0;
}

uint64_t vioavr_get_instructions_executed(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    return spice ? spice->instructions_executed() : 0;
}

uint64_t vioavr_get_sleep_cycles(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    return spice ? spice->sleep_cycles() : 0;
}

uint64_t vioavr_get_pc(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    return spice ? spice->cpu().program_counter() : 0;
}

uint8_t vioavr_get_sreg(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    return spice ? spice->cpu().sreg() : 0;
}

uint16_t vioavr_get_sp(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    return spice ? spice->cpu().stack_pointer() : 0;
}

VioAvrCpuState vioavr_get_cpu_state(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_CPU_HALTED;
    switch (spice->cpu().state()) {
        case CpuState::running:  return VIOAVR_CPU_RUNNING;
        case CpuState::paused:   return VIOAVR_CPU_PAUSED;
        case CpuState::halted:   return VIOAVR_CPU_HALTED;
        case CpuState::sleeping: return VIOAVR_CPU_SLEEPING;
    }
    return VIOAVR_CPU_RUNNING;
}

// =========================================================================
// Data-space memory access
// =========================================================================

uint8_t vioavr_read_data(VioSpiceHandle handle, uint16_t address) {
    auto* spice = to_spice(handle);
    return spice ? spice->bus().read_data(address) : 0;
}

void vioavr_write_data(VioSpiceHandle handle, uint16_t address, uint8_t value) {
    auto* spice = to_spice(handle);
    if (spice) spice->bus().write_data(address, value);
}

// =========================================================================
// UART I/O
// =========================================================================

bool vioavr_uart_has_tx_byte(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    if (!spice) return false;
    if (auto* uart = spice->uart()) return uart->has_tx_byte();
    if (auto* uart8x = spice->uart8x()) return uart8x->has_tx_byte();
    return false;
}

uint16_t vioavr_uart_read_tx_byte(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    if (!spice) return 0;
    if (auto* uart = spice->uart()) return uart->read_tx_byte();
    if (auto* uart8x = spice->uart8x()) {
        u16 data = 0;
        return uart8x->consume_transmitted_byte(data) ? data : 0;
    }
    return 0;
}

bool vioavr_uart_can_inject_rx(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    if (!spice) return false;
    return spice->uart() != nullptr || spice->uart8x() != nullptr;
}

VioAvrError vioavr_uart_inject_rx(VioSpiceHandle handle, uint8_t byte) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    if (auto* uart = spice->uart()) {
        bool ok = uart->inject_received_byte(byte);
        if (!ok) {
            spice->set_error("UART RX rejected: receiver disabled or busy", VIOAVR_ERR_INTERNAL);
            return VIOAVR_ERR_INTERNAL;
        }
        return VIOAVR_OK;
    }
    if (auto* uart8x = spice->uart8x()) {
        uart8x->inject_received_byte(byte);
        return VIOAVR_OK;
    }
    spice->set_error("No UART on this device", VIOAVR_ERR_NOT_FOUND);
    return VIOAVR_ERR_NOT_FOUND;
}

// =========================================================================
// HC-05 Bluetooth bridge
// =========================================================================

void vioavr_enable_hc05(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    if (spice) spice->enable_hc05();
}

bool vioavr_hc05_has_tx_byte(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    return spice ? spice->hc05().has_tx_byte() : false;
}

uint8_t vioavr_hc05_read_tx_byte(VioSpiceHandle handle) {
    auto* spice = to_spice(handle);
    return spice ? spice->hc05().read_tx_byte() : 0;
}

void vioavr_hc05_inject_data(VioSpiceHandle handle, const uint8_t* data, uint16_t len) {
    auto* spice = to_spice(handle);
    if (!spice) return;
    if (len > 0 && data == nullptr) {
        spice->set_error("Null data buffer in vioavr_hc05_inject_data", VIOAVR_ERR_INVALID_PARAM);
        return;
    }
    spice->hc05().inject_external_data(data, len);
}

void vioavr_set_hc05_pty_fd(VioSpiceHandle handle, int fd) {
    auto* spice = to_spice(handle);
    if (spice) spice->set_hc05_pty_fd(fd);
}

void vioavr_set_ircom_output_pin(VioSpiceHandle handle, uint32_t external_id) {
    auto* spice = to_spice(handle);
    if (spice) spice->set_ircom_output_pin(external_id);
}

struct VioAvrSnapshotHeader {
    uint32_t magic;
    uint32_t version;
    CpuSnapshot cpu;
    double cycle_accumulator;
    uint64_t cycles;
    uint8_t state;
    uint8_t reserved[7];
    uint64_t ds_size;
};
static constexpr uint32_t kSnapshotMagic = 0x56494F53U; // "VIOS"
static constexpr uint32_t kSnapshotVersion = 2U;
static_assert(std::is_trivially_copyable_v<CpuSnapshot>, "CpuSnapshot must be trivially copyable for binary snapshots");

VioAvrError vioavr_save_state(VioSpiceHandle handle, VioAvrSnapshot* snapshot) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    if (!snapshot) return VIOAVR_ERR_INVALID_PARAM;
    try {
        auto snap = spice->save_snapshot();

        const size_t ds_size = snap.data_space_copy.size();
        const size_t header_size = sizeof(VioAvrSnapshotHeader);
        if (ds_size > VIOAVR_MAX_SNAPSHOT_SIZE - header_size) {
            spice->set_error("Snapshot too large for buffer", VIOAVR_ERR_INTERNAL);
            return VIOAVR_ERR_INTERNAL;
        }

        VioAvrSnapshotHeader hdr {};
        hdr.magic = kSnapshotMagic;
        hdr.version = kSnapshotVersion;
        hdr.cpu = snap.cpu;
        hdr.cycle_accumulator = snap.cycle_accumulator;
        hdr.cycles = snap.cycles;
        hdr.state = static_cast<uint8_t>(snap.state);
        hdr.ds_size = static_cast<uint64_t>(ds_size);

        uint8_t* ptr = snapshot->data;
        std::memcpy(ptr, &hdr, header_size);
        ptr += header_size;
        std::memcpy(ptr, snap.data_space_copy.data(), ds_size);
        snapshot->size = static_cast<uint32_t>(header_size + ds_size);
        return VIOAVR_OK;
    } catch (const std::exception& e) {
        spice->set_error(e.what(), VIOAVR_ERR_INTERNAL);
        return VIOAVR_ERR_INTERNAL;
    } catch (...) {
        spice->set_error("Unknown exception in vioavr_save_state", VIOAVR_ERR_INTERNAL);
        return VIOAVR_ERR_INTERNAL;
    }
}

VioAvrError vioavr_restore_state(VioSpiceHandle handle, const VioAvrSnapshot* snapshot) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    if (!snapshot || snapshot->size == 0 || snapshot->size > VIOAVR_MAX_SNAPSHOT_SIZE) {
        return VIOAVR_ERR_INVALID_PARAM;
    }

    constexpr size_t header_size = sizeof(VioAvrSnapshotHeader);
    if (snapshot->size < header_size) {
        return VIOAVR_ERR_INVALID_PARAM;
    }

    VioAvrSnapshotHeader hdr {};
    std::memcpy(&hdr, snapshot->data, header_size);
    if (hdr.magic != kSnapshotMagic || hdr.version != kSnapshotVersion) {
        return VIOAVR_ERR_INVALID_PARAM;
    }

    if (!std::isfinite(hdr.cycle_accumulator) || hdr.cycle_accumulator < 0.0) {
        return VIOAVR_ERR_INVALID_PARAM;
    }

    const uint32_t flash_words = spice->bus().flash_size_words();
    if (flash_words > 0 && hdr.cpu.program_counter >= flash_words) {
        return VIOAVR_ERR_INVALID_PARAM;
    }

    const size_t remaining = static_cast<size_t>(snapshot->size) - header_size;
    if (hdr.ds_size != remaining || hdr.ds_size != spice->bus().data_space().size()) {
        return VIOAVR_ERR_INVALID_PARAM;
    }

    if (hdr.state != static_cast<uint8_t>(CpuState::halted) &&
        hdr.state != static_cast<uint8_t>(CpuState::running) &&
        hdr.state != static_cast<uint8_t>(CpuState::paused) &&
        hdr.state != static_cast<uint8_t>(CpuState::sleeping)) {
        return VIOAVR_ERR_INVALID_PARAM;
    }

    try {
        VioSpice::Snapshot snap;
        snap.cpu = hdr.cpu;
        snap.cycle_accumulator = hdr.cycle_accumulator;
        snap.cycles = hdr.cycles;
        snap.state = static_cast<CpuState>(hdr.state);
        const uint8_t* ptr = snapshot->data + header_size;
        snap.data_space_copy.assign(ptr, ptr + static_cast<size_t>(hdr.ds_size));
        // pending_pin_changes left empty — they are stale after restore
        spice->restore_snapshot(snap);
        return VIOAVR_OK;
    } catch (const std::exception& e) {
        spice->set_error(e.what(), VIOAVR_ERR_INTERNAL);
        return VIOAVR_ERR_INTERNAL;
    } catch (...) {
        spice->set_error("Unknown exception in vioavr_restore_state", VIOAVR_ERR_INTERNAL);
        return VIOAVR_ERR_INTERNAL;
    }
}

VioAvrError vioavr_debug_command(VioSpiceHandle handle, const char* command, char* out_buf, size_t out_buf_len) {
    auto* spice = to_spice(handle);
    if (!spice) return VIOAVR_ERR_NULL_HANDLE;
    if (!command || !out_buf || out_buf_len == 0) {
        spice->set_error("Invalid argument to vioavr_debug_command", VIOAVR_ERR_INVALID_PARAM);
        return VIOAVR_ERR_INVALID_PARAM;
    }
    try {
        std::string result = spice->execute_debug_command(command);
        if (result.size() >= out_buf_len) {
            std::memcpy(out_buf, result.c_str(), out_buf_len - 1);
            out_buf[out_buf_len - 1] = '\0';
        } else {
            std::memcpy(out_buf, result.c_str(), result.size());
            out_buf[result.size()] = '\0';
        }
        return VIOAVR_OK;
    } catch (const std::exception& e) {
        spice->set_error(std::string("Exception in vioavr_debug_command: ") + e.what(), VIOAVR_ERR_INTERNAL);
        return VIOAVR_ERR_INTERNAL;
    } catch (...) {
        spice->set_error("Unknown exception in vioavr_debug_command", VIOAVR_ERR_INTERNAL);
        return VIOAVR_ERR_INTERNAL;
    }
}

} // extern "C"
