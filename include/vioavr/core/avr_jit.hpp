#pragma once

#include "vioavr/core/types.hpp"
#include "vioavr/core/x86_assembler.hpp"
#include <cstdint>
#include <cstddef>
#include <unordered_map>
#include <vector>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace vioavr::core {

// Platform-specific executable memory management
inline void jit_free_executable(void* ptr, size_t size) noexcept {
    if (!ptr) return;
#ifdef _WIN32
    (void)size;
    VirtualFree(ptr, 0, MEM_RELEASE);
#else
    munmap(ptr, size);
#endif
}

class AvrCpu;
class MemoryBus;

namespace jit {

// State block exchanged between interpreter and JIT.
// The JIT code reads these fields, executes instructions, and writes results.
// The caller syncs state back to AvrCpu after each block.
struct alignas(64) JitState {
    uint8_t gpr[32]{};
    uint32_t pc{0};
    uint16_t sp{0};
    uint8_t sreg{0};
    uint8_t reserved1{0};
    uint64_t cycles{0};
    MemoryBus* bus{nullptr};
    uint8_t* bus_data{nullptr};  // points to bus->data_space() for fast I/O access
    uint8_t interrupt_depth{0};  // for JIT-compiled RETI
    uint8_t interrupt_delay{0};  // one-instruction delay after SEI/RETI
    uint8_t spm_lock_timeout{0}; // SPM lock timeout, set on SPMCSR write
    uint8_t _pad2[5]{};
    uint64_t instructions_executed{0};
    uint64_t jit_block_cycles{0};    // cycles accumulated in this block (mid-block peripheral sync)
    uint64_t jit_synced_cycles{0};   // cycles already ticked to peripherals in this block
    uint64_t cycle_budget_limit{0};  // absolute cycle limit for inlined backward loops
    uint64_t* cpu_cycles_ptr{nullptr}; // live sync to AvrCpu::cycles_ on mid-block I/O tick
    const bool* reset_triggered_ptr{nullptr}; // live check for mid-block reset
    uint8_t _pad[8]{};               // pad to 128 bytes (2×64 cache lines)
};
static_assert(offsetof(JitState, cycle_budget_limit) == 96, "cycle_budget_limit offset mismatch");
static_assert(sizeof(JitState) == 128, "JitState size mismatch");

inline uint8_t sreg_to_byte(bool c, bool z, bool n, bool v, bool s, bool h, bool t, bool i) {
    return (static_cast<uint8_t>(c) << 0) |
           (static_cast<uint8_t>(z) << 1) |
           (static_cast<uint8_t>(n) << 2) |
           (static_cast<uint8_t>(v) << 3) |
           (static_cast<uint8_t>(s) << 4) |
           (static_cast<uint8_t>(h) << 5) |
           (static_cast<uint8_t>(t) << 6) |
           (static_cast<uint8_t>(i) << 7);
}

inline void sreg_from_byte(uint8_t sreg, bool& c, bool& z, bool& n, bool& v, bool& s, bool& h, bool& t, bool& i) {
    c = (sreg >> 0) & 1;
    z = (sreg >> 1) & 1;
    n = (sreg >> 2) & 1;
    v = (sreg >> 3) & 1;
    s = (sreg >> 4) & 1;
    h = (sreg >> 5) & 1;
    t = (sreg >> 6) & 1;
    i = (sreg >> 7) & 1;
}

struct JitBlock {
    uint32_t start_pc{};
    uint32_t end_pc{};
    uint64_t total_cycles{};
    void* code{nullptr};
    size_t code_size{0};
    bool owns_code{true};

    ~JitBlock() { release_code(); }
    JitBlock() = default;
    JitBlock(JitBlock&& other) noexcept
        : start_pc(other.start_pc), end_pc(other.end_pc),
          total_cycles(other.total_cycles), code(other.code),
          code_size(other.code_size), owns_code(other.owns_code) {
        other.code = nullptr;
        other.code_size = 0;
        other.owns_code = false;
    }
    JitBlock& operator=(JitBlock&& other) noexcept {
        if (this != &other) {
            release_code();
            start_pc = other.start_pc;
            end_pc = other.end_pc;
            total_cycles = other.total_cycles;
            code = other.code;
            code_size = other.code_size;
            owns_code = other.owns_code;
            other.code = nullptr;
            other.code_size = 0;
            other.owns_code = false;
        }
        return *this;
    }
    JitBlock(const JitBlock&) = delete;
    JitBlock& operator=(const JitBlock&) = delete;

    void release_code() {
        if (code != nullptr && code_size > 0 && owns_code) {
            jit_free_executable(code, code_size);
        }
        code = nullptr;
        code_size = 0;
        owns_code = false;
    }

    using ExecFunc = void (*)(JitState*);
    ExecFunc func() const { return reinterpret_cast<ExecFunc>(code); }
};

class AvrJit {
public:
    AvrJit();
    ~AvrJit();

    AvrJit(const AvrJit&) = delete;
    AvrJit& operator=(const AvrJit&) = delete;

    // Try to translate a block starting at PC. Returns true on success.
    bool translate(uint32_t start_pc, const u16* flash, uint32_t flash_size,
                   u16 sreg_address = 0x5F, u16 io_base = 0x20,
                   u16 spmcsr_address = 0);

    // Execute a cached block. JitState is pre-populated with current CPU state.
    void execute(uint32_t start_pc, JitState* state);

    // Fast direct-mapped lookup and execution (avoids repeated hash lookups).
    [[nodiscard]] JitBlock* lookup_block(uint32_t pc) const noexcept {
        return (pc < blocks_by_pc_.size()) ? blocks_by_pc_[pc] : nullptr;
    }
    void execute_block(JitBlock* block, JitState* state);

    // Returns true if a block for PC is cached.
    bool has_block(uint32_t pc) const { return lookup_block(pc) != nullptr; }

    // Invalidate all cached blocks (SPM write, etc.)
    void invalidate_all();

    void* allocate_executable(size_t size);
    void free_executable(void* ptr, size_t size);

    // Configure AVR8L mode so 1-word LDS/STS (0xA000..0xAFFF) falls back to interpreter.
    void set_avr8l(bool enabled) noexcept { is_avr8l_ = enabled; }

    // Get number of cached blocks
    size_t cache_size() const { return cache_.blocks.size(); }

    struct DebugStats {
        uint64_t translate_count;
        uint64_t execute_count;
        uint64_t execute_cycles;
    };
    DebugStats debug_stats() const {
        return {translate_count_, execute_count_, execute_cycles_};
    }

private:
    struct BlockCache {
        std::unordered_map<uint32_t, JitBlock> blocks;
    } cache_;
    std::vector<JitBlock*> blocks_by_pc_{};

    const u16* flash_{nullptr};
    uint32_t flash_size_{0};
    u16 sreg_address_{0x5F};
    u16 io_base_{0x20};
    u16 spmcsr_address_{0};
    bool is_avr8l_{false};

    struct EarlyExitPatch {
        CodeBuffer::Label label;
        uint32_t insn_count;
    };

    // Block translation context (set by translate() before calling translate_instruction)
    uint32_t block_start_pc_{0};
    size_t block_start_offset_{0};
    size_t block_loop_offset_{0};  // offset for backward jump target (loop body start)

    // Debug counters
    uint64_t translate_count_{0};
    uint64_t execute_count_{0};
    uint64_t execute_cycles_{0};

    // Translate a single AVR instruction. Returns number of 16-bit words consumed.
    // Returns 0 if instruction can't be JIT'd.
    // skip_patch_out: if non-null, set to a jmp_forward label that the caller
    // must patch after emitting the next instruction (for SBIS/SBIC/SBRC/SBRS).
    uint32_t translate_instruction(CodeBuffer& buf, u16 opcode,
                                   uint32_t pc, bool& block_ended,
                                   uint64_t& block_cycles,
                                   uint32_t insn_count,
                                   std::vector<EarlyExitPatch>& early_exits,
                                   CodeBuffer::Label* skip_patch_out = nullptr);

    struct CodeSlab {
        void* base{nullptr};
        size_t size{0};
        size_t used{0};
        size_t rx_end{0};
    };
    std::vector<CodeSlab> code_slabs_{};
    void* emit_to_arena(const uint8_t* data, size_t size, bool& owns_code_out);
    void release_all_slabs() noexcept;

    bool executing_{false};
    bool pending_invalidate_{false};
};

} // namespace jit
} // namespace vioavr::core
