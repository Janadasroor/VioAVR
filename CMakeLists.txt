cmake_minimum_required(VERSION 3.25)

project(
    VioAVR
    VERSION 0.3.1
    DESCRIPTION "Lightweight AVR ISS for ATmega8/328 co-simulation"
    LANGUAGES C CXX
)

# ── Enforce canonical build system ─────────────────────────────────
# Only Ninja is supported. The old Makefile-based build is removed.
# Override with -DVIOAVR_ALLOW_ANY_GENERATOR=ON for CI or cross-platform builds.
# Use: cmake -B build --preset release
if(NOT VIOAVR_ALLOW_ANY_GENERATOR AND NOT CMAKE_GENERATOR STREQUAL "Ninja")
    message(FATAL_ERROR
        "Unsupported generator '${CMAKE_GENERATOR}'. "
        "VioAVR requires Ninja. Use:\n"
        "  cmake -B build --preset release\n"
        "or:\n"
        "  cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release\n"
        "To allow other generators (e.g., on CI), pass -DVIOAVR_ALLOW_ANY_GENERATOR=ON"
    )
endif()

# ── Enforce unity build for core library ───────────────────────────
# Without unity, the 87-source-file core library takes ~25× longer to compile.
option(VIOAVR_DISABLE_UNITY "Disable unity/jumbo build (NOT RECOMMENDED)" OFF)
if(VIOAVR_DISABLE_UNITY)
    message(WARNING
        "Unity build disabled — expect significantly slower builds. "
        "Enable it by removing -DVIOAVR_DISABLE_UNITY=ON"
    )
endif()

option(VIOAVR_BUILD_TESTS "Build unit tests" ON)
option(VIOAVR_ENABLE_QT "Build Qt integration layer" OFF)
option(VIOAVR_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(VIOAVR_ENABLE_COVERAGE "Enable code coverage instrumentation (GCC)" OFF)
option(VIOAVR_ENABLE_WERROR "Treat compiler warnings as errors" OFF)
option(VIOAVR_USE_NATIVE_ARCH "Enable -march=native for Release builds (disable for CI/cross-compile)" ON)
option(VIOAVR_ALLOW_ANY_GENERATOR "Allow non-Ninja generators (for CI/compatibility)" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ── ccache ──────────────────────────────────────────────────────────
find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    set(ENV{CCACHE_SLOPPINESS} "pch_defines,time_macros")
    set(ENV{CCACHE_FILECLONE} "true")
    message(STATUS "ccache: enabled (${CCACHE_PROGRAM})")
else()
    message(WARNING
        "ccache not found — rebuilds will be slower. "
        "Install ccache for faster incremental builds."
    )
endif()

# ── Fetch device family packs ───────────────────────────────────────
# After first fetch, packs are cached locally in avr-pack/.
# Skip network if already populated (detect by presence of a known file).
if(EXISTS "${CMAKE_SOURCE_DIR}/avr-pack/atmega/Microchip.ATmega_DFP.pdsc")
    set(FETCHCONTENT_FULLY_DISCONNECTED ON)
endif()
include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# Microchip ATmega DFP
FetchContent_Declare(
    atmega_dfp
    URL https://packs.download.microchip.com/Microchip.ATmega_DFP.3.6.299.atpack
    SOURCE_DIR ${CMAKE_SOURCE_DIR}/avr-pack/atmega
)
FetchContent_MakeAvailable(atmega_dfp)
set(ATMEGA_DFP_DIR ${atmega_dfp_SOURCE_DIR} CACHE PATH "Path to ATmega DFP")

# Microchip ATtiny DFP
FetchContent_Declare(
    attiny_dfp
    URL https://packs.download.microchip.com/Microchip.ATtiny_DFP.3.4.278.atpack
    SOURCE_DIR ${CMAKE_SOURCE_DIR}/avr-pack/attiny
)
FetchContent_MakeAvailable(attiny_dfp)
set(ATTINY_DFP_DIR ${attiny_dfp_SOURCE_DIR} CACHE PATH "Path to ATtiny DFP")

# Microchip AVR-Dx DFP (AVR-DA/DB/DD/DU)
FetchContent_Declare(
    avr_dx_dfp
    URL https://packs.download.microchip.com/Microchip.AVR-Dx_DFP.2.8.343.atpack
    SOURCE_DIR ${CMAKE_SOURCE_DIR}/avr-pack/avr-dx
)
FetchContent_MakeAvailable(avr_dx_dfp)
set(AVR_DX_DFP_DIR ${avr_dx_dfp_SOURCE_DIR} CACHE PATH "Path to AVR-Dx DFP")

# Microchip AVR-Ex DFP (AVR-EA/EB)
FetchContent_Declare(
    avr_ex_dfp
    URL https://packs.download.microchip.com/Microchip.AVR-Ex_DFP.2.12.239.atpack
    SOURCE_DIR ${CMAKE_SOURCE_DIR}/avr-pack/avr-ex
)
FetchContent_MakeAvailable(avr_ex_dfp)
set(AVR_EX_DFP_DIR ${avr_ex_dfp_SOURCE_DIR} CACHE PATH "Path to AVR-Ex DFP")

# Microchip AVR-Lx DFP (AVR-LA)
FetchContent_Declare(
    avr_lx_dfp
    URL https://packs.download.microchip.com/Microchip.AVR-Lx_DFP.1.3.46.atpack
    SOURCE_DIR ${CMAKE_SOURCE_DIR}/avr-pack/avr-lx
)
FetchContent_MakeAvailable(avr_lx_dfp)
set(AVR_LX_DFP_DIR ${avr_lx_dfp_SOURCE_DIR} CACHE PATH "Path to AVR-Lx DFP")

# Microchip AVR-Sx DFP (AVR-SD)
FetchContent_Declare(
    avr_sx_dfp
    URL https://packs.download.microchip.com/Microchip.AVR-Sx_DFP.1.2.26.atpack
    SOURCE_DIR ${CMAKE_SOURCE_DIR}/avr-pack/avr-sx
)
FetchContent_MakeAvailable(avr_sx_dfp)
set(AVR_SX_DFP_DIR ${avr_sx_dfp_SOURCE_DIR} CACHE PATH "Path to AVR-Sx DFP")

# Note: XMEGA DFP is split into 5 packs (Atmel.XMEGAA/B/C/D/E_DFP).
# These are not auto-fetched — manually install to avr-pack/xmega/atdf/

# ── Optimization, LTO, arch flags ──────────────────────────────────
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Guard -march=native with VIOAVR_USE_NATIVE_ARCH (disable in CI for consistent caching)
if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
        add_compile_options(-O3)
        if(VIOAVR_USE_NATIVE_ARCH)
            add_compile_options(-march=native)
        endif()
    endif()
endif()

# LTO is applied PER-TARGET (not globally) so tests build fast.
# Production targets use it; test targets don't.
include(CheckIPOSupported)
check_ipo_supported(RESULT ipo_supported OUTPUT ipo_output)
if(ipo_supported)
    message(STATUS "LTO supported: yes (applied per-target)")
else()
    message(STATUS "LTO supported: no")
endif()

macro(enable_lto target)
    if(ipo_supported)
        set_property(TARGET ${target} PROPERTY INTERPROCEDURAL_OPTIMIZATION ON)
    endif()
endmacro()

if(PROJECT_IS_TOP_LEVEL)
    set_property(GLOBAL PROPERTY USE_FOLDERS ON)
endif()

# Sanitizers
if(VIOAVR_ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

# Coverage
if(VIOAVR_ENABLE_COVERAGE)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        add_compile_options(--coverage -fno-inline -fno-elide-constructors)
        add_link_options(--coverage)
    endif()
endif()

# Warnings
if(VIOAVR_ENABLE_WERROR)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
        add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
    endif()
endif()

# ── Windows/MinGW: static runtime (no libgcc/libstdc++/libwinpthread DLLs) ──
# Without this, the exe requires several MinGW DLLs to be present on the
# target machine (libgcc_s_seh-1.dll, libstdc++-6.dll, libwinpthread-1.dll).
# Statically linking the runtime embeds them inside the exe, making it fully
# self-contained for end-users.
if(MINGW)
    add_link_options(-static-libgcc -static-libstdc++)
    message(STATUS "MinGW: static runtime linkage enabled (self-contained exe)")
endif()

# The executables that are shipped to Windows users must not need any MinGW
# runtime DLL. -static-libgcc/-static-libstdc++ do not cover libwinpthread,
# which every use of std::thread pulls in, so those targets link the whole
# runtime statically. The Qt oscilloscope is left dynamic: a static Qt build
# does not work, and its DLLs are shipped next to the executable instead.
function(vioavr_static_windows_runtime target)
    if(MINGW)
        target_link_options(${target} PRIVATE -static)
    endif()
endfunction()

# ── Build-time locations, injected into targets that need them ────
# Source/build dirs and the ngspice binary used by the co-simulation
# tests are passed down as compile definitions so no source file has to
# carry an absolute path from the machine it was written on.
set(VIOAVR_ROOT_DIR "${PROJECT_SOURCE_DIR}" CACHE INTERNAL "VioAVR source tree")
set(VIOAVR_BUILD_DIR "${PROJECT_BINARY_DIR}" CACHE INTERNAL "VioAVR build tree")

# ngspice discovery order: an explicit -DVIOAVR_NGSPICE=..., then the
# VioMATRIXC checkout (its own build is required: the code models are
# compiled against its headers), then whatever is on PATH. An explicit
# setting is the only thing kept in the cache, so re-running cmake picks
# up a newly built VioMATRIXC instead of freezing the first result.
set(VIOAVR_NGSPICE "" CACHE FILEPATH "Path to the ngspice binary used for co-simulation")
set(_ngspice "${VIOAVR_NGSPICE}")
if(NOT _ngspice)
    set(_viomatrixc_root "$ENV{VioMATRIXC_ROOT}")
    if(NOT _viomatrixc_root AND EXISTS "${PROJECT_SOURCE_DIR}/../VioMATRIXC")
        set(_viomatrixc_root "${PROJECT_SOURCE_DIR}/../VioMATRIXC")
    endif()
    # In-tree builds drop the binary in src/, out-of-tree in build/ or release/.
    foreach(_layout "release/bin" "build/bin" "release/src" "build/src" "src")
        if(_viomatrixc_root AND EXISTS "${_viomatrixc_root}/${_layout}/ngspice")
            set(_ngspice "${_viomatrixc_root}/${_layout}/ngspice")
            break()
        endif()
    endforeach()
endif()
if(NOT _ngspice)
    # find_program() is a no-op once the cache entry exists, so probe with a
    # separate variable.
    find_program(VIOAVR_NGSPICE_FOUND NAMES ngspice)
    if(VIOAVR_NGSPICE_FOUND)
        set(_ngspice "${VIOAVR_NGSPICE_FOUND}")
    endif()
endif()
if(_ngspice)
    message(STATUS "Co-simulation ngspice: ${_ngspice}")
else()
    message(STATUS "Co-simulation ngspice: not found (co-simulation tests will be skipped)")
endif()

if(APPLE)
    set(VIOAVR_COSIM_LIB_NAME "libavr_cosim.dylib")
elseif(WIN32)
    set(VIOAVR_COSIM_LIB_NAME "avr_cosim.dll")
else()
    set(VIOAVR_COSIM_LIB_NAME "libavr_cosim.so")
endif()

# Carries the build-time locations so no target has to hardcode them.
add_library(vioavr_paths INTERFACE)
target_compile_definitions(vioavr_paths INTERFACE
    VIOAVR_ROOT_DIR="${VIOAVR_ROOT_DIR}"
    VIOAVR_BUILD_DIR="${VIOAVR_BUILD_DIR}"
    VIOAVR_NGSPICE_BIN="$<IF:$<BOOL:${_ngspice}>,${_ngspice},ngspice>"
    VIOAVR_COSIM_LIB_NAME="${VIOAVR_COSIM_LIB_NAME}"
)
add_library(VioAVR::paths ALIAS vioavr_paths)

# ── Detect POSIX shared memory (shm_open) for the SHM bridge ──────
# Available on Linux/macOS; not available on Windows (even with MinGW).
# Must be before add_subdirectory() calls so subdirectories see the variable.
include(CheckSymbolExists)
if(CMAKE_SYSTEM_NAME MATCHES "Linux|Darwin")
    set(HAVE_SHM_OPEN TRUE)
else()
    check_symbol_exists(shm_open "sys/mman.h" HAVE_SHM_OPEN)
endif()
add_subdirectory(src/core)
add_subdirectory(apps/vioavr)
add_subdirectory(cosim)

if(VIOAVR_ENABLE_QT)
    add_subdirectory(src/qt)
endif()

find_package(Qt6 QUIET COMPONENTS Core Gui Widgets Charts)
if(Qt6Charts_FOUND AND Qt6_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/oscope/CMakeLists.txt")
    add_subdirectory(tools/oscope)
    message(STATUS "vioavr_oscope: enabled (Qt6 Charts found)")
else()
    message(STATUS "vioavr_oscope: disabled (Qt6 Charts not found)")
endif()

if(VIOAVR_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ── SHM bridge daemon (requires shm_open, detected above) ─────────
if(HAVE_SHM_OPEN)
    add_executable(vioavr-bridge-daemon apps/vioavr-bridge-daemon/main.cpp)
    target_link_libraries(vioavr-bridge-daemon PRIVATE VioAVR::core)
    vioavr_static_windows_runtime(vioavr-bridge-daemon)
    enable_lto(vioavr-bridge-daemon)
else()
    message(STATUS "vioavr-bridge-daemon: disabled (shm_open not available on this platform)")
endif()

# ── Install ────────────────────────────────────────────────────────
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Core static library
install(TARGETS vioavr_core
    EXPORT VioAVRTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

if(VIOAVR_ENABLE_QT)
    install(TARGETS vioavr_qt
        EXPORT VioAVRTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )
endif()

# CLI apps
install(TARGETS vioavr
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
if(HAVE_SHM_OPEN)
    install(TARGETS vioavr-bridge-daemon
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()

# Public headers
if(VIOAVR_ENABLE_QT)
    install(DIRECTORY include/vioavr/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/vioavr
        FILES_MATCHING
            PATTERN "*.hpp"
            PATTERN "*.h"
            PATTERN "*.hxx"
    )
else()
    install(DIRECTORY include/vioavr/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/vioavr
        FILES_MATCHING
            PATTERN "*.hpp"
            PATTERN "*.h"
            PATTERN "*.hxx"
            PATTERN "qt" EXCLUDE
    )
endif()

# CMake targets export
install(EXPORT VioAVRTargets
    FILE VioAVRTargets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VioAVR
    NAMESPACE VioAVR::
)

# Config file
set(INCLUDE_INSTALL_DIR ${CMAKE_INSTALL_INCLUDEDIR})
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/VioAVRConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/VioAVRConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VioAVR
    PATH_VARS INCLUDE_INSTALL_DIR
)

# ── Pack header cross-check ───────────────────────────────────────
# Compares the generated device descriptors against the Microchip DFP
# headers in avr-pack/, so a register address cannot drift away from the
# pack without the test suite noticing.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/avr-pack")
    add_executable(vioavr_dump_device tools/dump_device_descriptor.cpp)
    target_link_libraries(vioavr_dump_device PRIVATE VioAVR::core)
    add_test(NAME vioavr_pack_header_check
             COMMAND ${Python3_EXECUTABLE}
                     "${PROJECT_SOURCE_DIR}/tools/compare_io_header.py")
    set_tests_properties(vioavr_pack_header_check PROPERTIES
        ENVIRONMENT "VIOAVR_DUMP_TOOL=$<TARGET_FILE:vioavr_dump_device>"
        TIMEOUT 120
    )
    add_test(NAME vioavr_atdf_pack_audit
             COMMAND ${Python3_EXECUTABLE}
                     "${PROJECT_SOURCE_DIR}/tests/verify_atdf_packs.py"
                     --root "${PROJECT_SOURCE_DIR}")
    set_tests_properties(vioavr_atdf_pack_audit PROPERTIES
        TIMEOUT 120
    )
else()
    message(STATUS "Pack header check skipped (no Python 3 or no avr-pack)")
endif()

# Version file
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/VioAVRConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY AnyNewerVersion
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/VioAVRConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/VioAVRConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/VioAVR
)
