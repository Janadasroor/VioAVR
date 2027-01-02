#include "doctest.h"

#ifdef HAVE_SHM_OPEN
#include "vioavr/core/bridge_shm.hpp"
#include "vioavr/core/bridge_shm_client.hpp"
#include "vioavr/core/bridge_shm_server.hpp"
#endif
#include "vioavr/core/device_catalog.hpp"
#include "vioavr/core/devices/atmega328p.hpp"
#include "vioavr/core/gdb_stub.hpp"
#include "vioavr/core/hex_image.hpp"
#include "vioavr/core/trace_buffer.hpp"
#include "vioavr/core/vcd_writer.hpp"
#include "vioavr/core/viospice.hpp"
#include "vioavr/core/viospice_c.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace vioavr::core;

#ifdef HAVE_SHM_OPEN
TEST_CASE("Wave V [SHM]: instance name validation") {
    CHECK(is_valid_shm_instance_name("default"));
    CHECK(is_valid_shm_instance_name("atmega328p_test-1.2"));
    CHECK_FALSE(is_valid_shm_instance_name(""));
    CHECK_FALSE(is_valid_shm_instance_name("bad/name"));
    CHECK_FALSE(is_valid_shm_instance_name("../escape"));
    CHECK_FALSE(is_valid_shm_instance_name("a..b"));
    CHECK_FALSE(is_valid_shm_instance_name("bad name"));
    CHECK_FALSE(is_valid_shm_instance_name(std::string(129, 'a')));
}

#if !defined(__APPLE__) && !defined(_WIN32)
TEST_CASE("Wave V [SHM]: BridgeShmServer validates instance, uses 0600, and leaves trace.vcd opt-in") {
    const auto* dev = DeviceCatalog::find("atmega328p");
    REQUIRE(dev != nullptr);

    CHECK_THROWS_AS(BridgeShmServer(*dev, "../bad"), std::invalid_argument);
    CHECK_THROWS_AS(BridgeShmServer(*dev, "a/b"), std::invalid_argument);

    BridgeShmClient bad_client("../bad");
    CHECK_FALSE(bad_client.connect());

    const auto old_cwd = std::filesystem::current_path();
    const auto tmp_dir = std::filesystem::temp_directory_path() / "vioavr_wave_v_shm_cwd";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);
    std::filesystem::current_path(tmp_dir);

    try {
        const std::string inst = "wave_v_sec_test_" + std::to_string(
            static_cast<unsigned long>(getpid()));
        {
            BridgeShmServer server(*dev, inst);
            CHECK_FALSE(std::filesystem::exists(tmp_dir / "trace.vcd"));

            const std::string shm_name = "/vioavr_shm_" + inst;
            int fd = shm_open(shm_name.c_str(), O_RDONLY, 0);
            REQUIRE(fd >= 0);
            struct stat st {};
            REQUIRE(fstat(fd, &st) == 0);
            close(fd);
            CHECK((st.st_mode & 0777) == 0600);
        }
    } catch (...) {
        std::filesystem::current_path(old_cwd);
        std::filesystem::remove_all(tmp_dir);
        throw;
    }

    std::filesystem::current_path(old_cwd);
    std::filesystem::remove_all(tmp_dir);
}
#endif
#endif

TEST_CASE("Wave V [C API]: atmega328p fallback preserved and invalid snapshots rejected") {
    VioSpiceHandle handle = vioavr_create("nonexistent_mcu_xyz");
    REQUIRE(handle != nullptr);

    VioAvrSnapshot snap {};
    REQUIRE(vioavr_save_state(handle, &snap) == VIOAVR_OK);

    // Corrupt cycle_accumulator to NaN (offset: magic(4) + version(4) + CpuSnapshot)
    const size_t acc_off = 8U + sizeof(CpuSnapshot);
    const double nan_val = std::numeric_limits<double>::quiet_NaN();
    VioAvrSnapshot bad_nan = snap;
    std::memcpy(bad_nan.data + acc_off, &nan_val, sizeof(double));
    CHECK(vioavr_restore_state(handle, &bad_nan) == VIOAVR_ERR_INVALID_PARAM);

    // Corrupt cycle_accumulator to negative
    const double neg_val = -1.0;
    VioAvrSnapshot bad_neg = snap;
    std::memcpy(bad_neg.data + acc_off, &neg_val, sizeof(double));
    CHECK(vioavr_restore_state(handle, &bad_neg) == VIOAVR_ERR_INVALID_PARAM);

    vioavr_destroy(handle);
}

TEST_CASE("Wave V [VioSpice]: restore_snapshot rejects NaN cycle_accumulator and OOB PC") {
    const auto* dev = DeviceCatalog::find("atmega328p");
    REQUIRE(dev != nullptr);
    VioSpice spice(*dev);
    auto snap = spice.save_snapshot();
    const u32 orig_pc = snap.cpu.program_counter;

    auto bad_acc = snap;
    bad_acc.cycle_accumulator = std::numeric_limits<double>::quiet_NaN();
    bad_acc.cpu.program_counter = 10U;
    spice.restore_snapshot(bad_acc);
    CHECK(spice.cpu().program_counter() == orig_pc);

    auto bad_pc = snap;
    bad_pc.cpu.program_counter = spice.bus().flash_size_words() + 100U;
    spice.restore_snapshot(bad_pc);
    CHECK(spice.cpu().program_counter() == orig_pc);
}

TEST_CASE("Wave V [HexImage]: bytes_to_words pads odd byte with 0xFF and rejects malformed 0x03/0x05") {
    const std::vector<u8> odd_bytes = {0x12U, 0x34U, 0x56U};
    const auto words = HexImageLoader::bytes_to_words(odd_bytes);
    REQUIRE(words.size() == 2U);
    CHECK(words[0] == 0x3412U);
    CHECK(words[1] == 0xFF56U);

    // Invalid start linear address record (byte_count=2 instead of 4)
    const std::string_view bad_05 = ":020000050000F9\n:00000001FF\n";
    CHECK_THROWS_AS((void)HexImageLoader::load_text(bad_05, devices::atmega328p), std::runtime_error);
}

TEST_CASE("Wave V [VcdWriter]: is_open reflects stream state") {
    const auto tmp = std::filesystem::temp_directory_path() / "vioavr_wave_v_open.vcd";
    std::filesystem::remove(tmp);
    {
        VcdWriter ok(tmp.string());
        CHECK(ok.is_open());
    }
    std::filesystem::remove(tmp);

    VcdWriter bad("/nonexistent_dir_vioavr_wave_v/out.vcd");
    CHECK_FALSE(bad.is_open());
}

TEST_CASE("Wave V [GdbStub]: repeated start/stop is safe") {
    MemoryBus bus(devices::atmega328p);
    AvrCpu cpu(bus);
    GdbStub stub(cpu, bus);
    stub.start(0);
    stub.stop();
    stub.start(0);
    stub.stop();
    CHECK_FALSE(stub.is_connected());
}
