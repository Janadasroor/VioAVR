/* avr_cosim_shim.cpp — d_cosim co-simulation shim for VioAVR
 *
 * Shared library loaded by ngspice's d_cosim XSPICE code model.
 * Embeds 1..MAX_CHIPS VioAVR ISS instances in-process. No daemon or SHM.
 *
 * Pin I/O design:
 *   Output pins (DDR=1): {ZERO/ONE, STRONG} — chip drives the bus
 *   Input pins  (DDR=0): {ZERO/ONE, HI_IMPEDANCE} — chip does NOT drive;
 *     state reflects the PORT register (pull-up config), strength is high-Z
 *     so external drivers and pull-ups define the bus voltage freely.
 *
 * Netlist port vector size = sum(chip.pin_count) across all chips.
 *   Classic <=4-port MCUs (e.g. ATmega328P): 32 pins/chip (backward compatible)
 *     Single-chip: 32 d_in + 32 d_out (PORTA=0-7, PORTB=8-15, PORTC=16-23, PORTD=24-31)
 *     Dual-chip:   64 d_in + 64 d_out (sim_args=["m1","h1","m2","h2"])
 *   High-pin-count MCUs (e.g. ATxmega128A1U with ports beyond PORTD):
 *     Sequential 8-bit port mapping from DeviceCatalog (up to 16 ports / 128 pins/chip),
 *     e.g. ATxmega128A1U = 11 ports / 88 pins (PORTA=0-7 ... PORTR=80-87).
 *   Optional sim_arg `pins=<N>` overrides pin count per chip (32..128, rounded up to /8).
 * Global pin ID = chip.pin_base + local_id.
 *
 * XSPICE initialises all digital outputs to {ZERO, STRONG} at time 0.
 * We match this in prev_out so the first pin-change callback always
 * triggers an update.
 */

extern "C" {
#include "ngspice/cmtypes.h"
#include "ngspice/cosim.h"
}
#include "avr_cosim_abi.h"
#include "vioavr/core/viospice_c.h"
#include "vioavr/core/device_catalog.hpp"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <cmath>
#include <mutex>
#ifndef _WIN32
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#endif

#define MAX_CHIPS             8
#define MAX_REGISTERED_CHIPS  64
#define DEFAULT_PINS_PER_CHIP 32
#define MAX_PORTS_PER_CHIP    16
#define MAX_PINS_PER_CHIP     (MAX_PORTS_PER_CHIP * 8)
#define MAX_PINS              (MAX_CHIPS * MAX_PINS_PER_CHIP)
#define MAX_TIMED_INJECTS     16

static const char* LEGACY_PORT_NAMES[4] = {"PORTA", "PORTB", "PORTC", "PORTD"};

static bool is_legacy_port_name(const char* name)
{
    if (!name) return false;
    for (int i = 0; i < 4; i++) {
        if (strcmp(name, LEGACY_PORT_NAMES[i]) == 0) return true;
    }
    return false;
}

static int normalize_pins_override(int raw_pins)
{
    if (raw_pins <= 0) return 0;
    if (raw_pins < DEFAULT_PINS_PER_CHIP) return DEFAULT_PINS_PER_CHIP;
    if (raw_pins > MAX_PINS_PER_CHIP) return MAX_PINS_PER_CHIP;
    return ((raw_pins + 7) / 8) * 8;
}

struct ChipState {
    VioSpiceHandle avr;
    double         last_vtime;
    double         accumulated_time;
    int            pin_base;
    int            pin_count;
    int            port_count;
    char           port_names[MAX_PORTS_PER_CHIP][16];
    Digital_t      prev_out[MAX_PINS_PER_CHIP];
    unsigned char  prev_is_output[MAX_PINS_PER_CHIP];
};

/* Converts a hex nibble char to its value (0-15). Returns -1 on error. */
static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* Converts a hex string to raw bytes. Returns byte count, or -1 on error. */
static int hex_to_bytes(const char* hex, uint8_t* out, int max_out)
{
    int len = 0;
    while (*hex && len < max_out) {
        if (*hex == ' ' || *hex == '\t') { hex++; continue; }
        int hi = hex_nibble(hex[0]);
        int lo = hex_nibble(hex[1]);
        if (hi < 0 || lo < 0) return -1;
        out[len++] = (uint8_t)((hi << 4) | lo);
        hex += 2;
    }
    return len;
}

struct MultiCosimInst {
    struct ChipState chips[MAX_CHIPS];
    int              registry_slots[MAX_CHIPS];
    int              num_chips;
    int              total_pins;
    /* Timed HC-05 data injections (from inject_at= sim_args) */
    double   inject_vtime[MAX_TIMED_INJECTS];
    uint8_t  inject_data[MAX_TIMED_INJECTS][256];
    int      inject_len[MAX_TIMED_INJECTS];
    int      inject_count;
    /* Live PTY for interactive Bluetooth data injection */
    int      pty_fd;
    char     pty_link_path[256]; /* symlink path to unlink on cleanup */
    int      pins_initialized;   /* flag: override XSPICE's default {ZERO,STRONG} once */
    double   min_step;           /* minimum simulation quantum in seconds */
};

/* Process-global registry of active AVR chip handles (indexed by global chip ID).
 * Supports both multi-chip single d_cosim instances and multiple d_cosim instances. */
static std::mutex g_registry_mutex;
static VioSpiceHandle g_chip_handles[MAX_REGISTERED_CHIPS] = {NULL};

static int register_chip_handle(VioSpiceHandle handle)
{
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    for (int i = 0; i < MAX_REGISTERED_CHIPS; i++) {
        if (!g_chip_handles[i]) {
            g_chip_handles[i] = handle;
            return i;
        }
    }
    return -1;
}

static void unregister_chip_handle(int slot, VioSpiceHandle handle)
{
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    if (slot >= 0 && slot < MAX_REGISTERED_CHIPS && g_chip_handles[slot] == handle) {
        g_chip_handles[slot] = NULL;
    }
}

extern "C" VIOAVR_COSIM_EXPORT const char* vioavr_cosim_abi_tag(void)
{
    return VIOAVR_COSIM_ABI_TAG;
}

extern "C" VIOAVR_COSIM_EXPORT int vioavr_cosim_bridge_abi_version(void)
{
    return VIOAVR_COSIM_BRIDGE_ABI_VERSION;
}

extern "C" VIOAVR_COSIM_EXPORT int vioavr_cosim_get_chip_count(void)
{
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    int count = 0;
    for (int i = 0; i < MAX_REGISTERED_CHIPS; i++) {
        if (g_chip_handles[i]) count = i + 1;
    }
    return count;
}

extern "C" VIOAVR_COSIM_EXPORT void* vioavr_cosim_get_chip_handle(int chip_index)
{
    if (chip_index < 0 || chip_index >= MAX_REGISTERED_CHIPS) return NULL;
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    return g_chip_handles[chip_index];
}

extern "C" VIOAVR_COSIM_EXPORT void* vioavr_cosim_get_active_handle(void)
{
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    for (int i = 0; i < MAX_REGISTERED_CHIPS; i++) {
        if (g_chip_handles[i]) return g_chip_handles[i];
    }
    return NULL;
}

static void shim_step(struct co_info* info)
{
    if (!info || !info->out_fn) return;
    struct MultiCosimInst* multi = (struct MultiCosimInst*)info->handle;
    if (!multi) return;
    if (!std::isfinite(info->vtime) || info->vtime < 0.0) return;

    /* On the first step, override XSPICE's default {ZERO, STRONG}
     * with {ZERO, HI_IMPEDANCE} so that pull-up resistors and
     * external drivers define the bus voltage, not the A-device.
     * Without this, SDA/SCL appear stuck at 0V from time 0. */
    if (!multi->pins_initialized) {
        multi->pins_initialized = 1;
        for (int c = 0; c < multi->num_chips; c++) {
            struct ChipState* chip = &multi->chips[c];
            int base = chip->pin_base;
            for (int i = 0; i < chip->pin_count; i++) {
                Digital_t hiz = {ZERO, HI_IMPEDANCE};
                chip->prev_out[i] = hiz;
                chip->prev_is_output[i] = 0;
                (*info->out_fn)(info, (unsigned int)(base + i), &hiz);
            }
        }
    }

    for (int c = 0; c < multi->num_chips; c++) {
        struct ChipState* chip = &multi->chips[c];

        /* Handle new transient run reset without corrupting committed time. */
        if (info->vtime == 0.0 && chip->last_vtime > 0.0) {
            chip->last_vtime = 0.0;
            chip->accumulated_time = 0.0;
        }
        /* Compute elapsed time strictly from the last committed ISS vtime so
         * rejected/retried SPICE sub-steps never drift or double-count time. */
        double unsimulated = info->vtime - chip->last_vtime;
        const double min_step = (multi->min_step > 0.0 && std::isfinite(multi->min_step))
                                ? multi->min_step : 1.0e-6;
        if (std::isfinite(unsimulated) && unsimulated >= min_step) {
            {
                vioavr_step_duration(chip->avr, unsimulated);
                chip->last_vtime = info->vtime;
                chip->accumulated_time = 0.0;

                /* HC-05 (PTY and timed injections) is only enabled on chip 0. */
                if (c == 0) {
                    /* Read from live PTY (interactive Bluetooth injection) */
#ifndef _WIN32
                    if (multi->pty_fd >= 0) {
                        uint8_t ptybuf[64];
                        int r = (int)read(multi->pty_fd, ptybuf, sizeof(ptybuf));
                        if (r > 0) {
                            vioavr_hc05_inject_data(chip->avr, ptybuf, (uint16_t)r);
                        } else if (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                            fprintf(stderr, "[COSIM] PTY read error: %s\n", strerror(errno));
                        }
                    }
#endif

                    /* Fire any timed HC-05 injections whose vtime has been reached */
                    if (multi->inject_count > 0) {
                        for (int i = 0; i < multi->inject_count; i++) {
                            double vt = multi->inject_vtime[i];
                            if (vt >= 0.0 && vt <= info->vtime) {
                                vioavr_hc05_inject_data(chip->avr,
                                    multi->inject_data[i],
                                    (uint16_t)multi->inject_len[i]);
                                fprintf(stderr, "[COSIM] HC-05 timed inject %d at %.6f s (%d bytes)\n",
                                        i, info->vtime, multi->inject_len[i]);
                                multi->inject_vtime[i] = -1.0;
                            }
                        }
                    }
                }

                int base_id = chip->pin_base;
                VioAvrPinChange changes[MAX_PINS_PER_CHIP * 2];
                int n = vioavr_consume_pin_changes(chip->avr, changes, MAX_PINS_PER_CHIP * 2);
                for (int i = 0; i < n; i++) {
                    unsigned int id = changes[i].external_id;
                    if (id >= (unsigned int)chip->pin_count) continue;

                    Digital_t val;
                    bool was_output = chip->prev_is_output[id];
                    chip->prev_is_output[id] = changes[i].is_output ? 1 : 0;

                    if (changes[i].is_output) {
                        if (changes[i].wired_and) {
                            /* Open-drain: drive LOW actively, release for HIGH */
                            val.state    = ZERO;
                            val.strength = (changes[i].level == VIOAVR_LEVEL_HIGH) ? HI_IMPEDANCE : STRONG;
                        } else {
                            val.state    = (changes[i].level == VIOAVR_LEVEL_HIGH) ? ONE : ZERO;
                            val.strength = STRONG;
                        }
                    } else if (was_output) {
                        /* Transition from output to input: release the pin
                         * (e.g. TWI releasing SDA for slave ACK). */
                        val.state    = (changes[i].level == VIOAVR_LEVEL_HIGH) ? ONE : ZERO;
                        val.strength = HI_IMPEDANCE;
                    } else {
                        /* Internal input change (readback from external bus).
                         * Do not forward to d_out — this would fight the
                         * external driver or create an unnecessary update. */
                        continue;
                    }

                    unsigned int global_id = base_id + id;
                    if (val.state != chip->prev_out[id].state ||
                        val.strength != chip->prev_out[id].strength) {
                        chip->prev_out[id] = val;
                        (*info->out_fn)(info, global_id, &val);
                    }
                }
            }
        }
    }
}

static void shim_input(struct co_info* info, unsigned int bit, Digital_t* value)
{
    if (!info || !value) return;
    struct MultiCosimInst* multi = (struct MultiCosimInst*)info->handle;
    if (!multi) return;

    VioAvrPinLevel level = (value->state == ONE)
                           ? VIOAVR_LEVEL_HIGH
                           : VIOAVR_LEVEL_LOW;

    if (bit >= (unsigned int)multi->total_pins) return;

    for (int c = 0; c < multi->num_chips; c++) {
        struct ChipState* chip = &multi->chips[c];
        if ((int)bit >= chip->pin_base && (int)bit < chip->pin_base + chip->pin_count) {
            unsigned int local_id = bit - (unsigned int)chip->pin_base;
            vioavr_set_external_pin(chip->avr, local_id, level);
            return;
        }
    }
}

static void shim_cleanup(struct co_info* info)
{
    if (!info) return;
    struct MultiCosimInst* multi = (struct MultiCosimInst*)info->handle;
    if (multi) {
#ifndef _WIN32
        if (multi->pty_fd >= 0) {
            close(multi->pty_fd);
            if (multi->pty_link_path[0])
                unlink(multi->pty_link_path);
        }
#endif

        for (int c = 0; c < multi->num_chips; c++) {
            unregister_chip_handle(multi->registry_slots[c], multi->chips[c].avr);
            multi->registry_slots[c] = -1;
            if (multi->chips[c].avr) vioavr_destroy(multi->chips[c].avr);
        }
        free(multi);
        info->handle = NULL;
    }
}

static void nop_step(struct co_info* info) { (void)info; }
static void nop_input(struct co_info* info, unsigned int bit, Digital_t* value)
{ (void)info; (void)bit; (void)value; }
static void nop_cleanup(struct co_info* info) { (void)info; }

/* Parse sim_args:
 *   Array format: ["mcu1","hex1", "mcu2","hex2", ..., "mcuN","hexN"]
 *     sim_argc must be even, each pair is (mcu, hex).
 *     Optional jit flag as last odd arg: ["...","0"] or ["...","1"]
 *     Optional adc voltage as next arg:  ["...","...","3.3"]
 *
 *   Comma-string fallback: "mcu1,hex1,mcu2,hex2,...,mcuN,hexN"
 *
 * Returns number of chips parsed, or 0 on error.
 */
struct SimConfig {
    const char* mcu[MAX_CHIPS];
    const char* hex[MAX_CHIPS];
    bool        jit_enabled;
    bool        hc05_enabled;
    double      adc_voltage;
    double      frequency;
    double      min_step;
    int         pins_override;
    int         num_chips;
    const char* data_hex;  /* hex-encoded Bluetooth data to inject, or NULL */
    const char* pty_path;  /* PTY device path for live injection, or NULL */
    int         inject_count;
    const char* inject_args[MAX_TIMED_INJECTS]; /* "vtime:hex" strings */
    char        fallback_parts[MAX_CHIPS * 2][256]; /* storage for comma-string fallback */
};

static int parse_sim_args(struct co_info* info, struct SimConfig* cfg)
{
    cfg->mcu[0] = "atmega328p";
    cfg->hex[0] = "firmware.hex";
    for (int i = 1; i < MAX_CHIPS; i++) {
        cfg->mcu[i] = NULL;
        cfg->hex[i] = NULL;
    }
    /* Keep JIT off by default for co-simulation determinism; an explicit "1"
     * sim_arg still enables it. */
    cfg->jit_enabled = false;
    cfg->hc05_enabled = false;
    cfg->adc_voltage = -1.0;
    cfg->frequency = 16000000.0;
    cfg->min_step = 1.0e-6;
    cfg->pins_override = 0;
    cfg->num_chips = 0;
    cfg->data_hex = NULL;
    cfg->pty_path = NULL;
    cfg->inject_count = 0;
    for (int i = 0; i < MAX_TIMED_INJECTS; i++) cfg->inject_args[i] = NULL;

    if (info->sim_argc == 0) {
        cfg->num_chips = 1;
        return 1;
    }

    /* Array format: pairs of (mcu, hex) args, with optional trailing flags */
    if (info->sim_argc >= 2 && info->sim_argv[0] && info->sim_argv[1]) {
        int argc = info->sim_argc;
        int flags = 0;
        /* Scan trailing args for optional flags */
        for (int i = argc - 1; i >= 2; i--) {
            const char* a = info->sim_argv[i];
            if (!a) continue;
            if (a[0] == '1' && a[1] == '\0') { flags++; continue; }
            if (a[0] == '0' && a[1] == '\0') { flags++; continue; }
            /* Numeric voltage (e.g. "3.0") - must be non-negative, <= 5.0 */
            if (a[0] >= '0' && a[0] <= '5') {
                char* end = NULL;
                double v = strtod(a, &end);
                if (end != a && *end == '\0' && v >= 0.0 && v <= 5.0) { flags++; continue; }
            }
            if (strcmp(a, "hc05") == 0) { flags++; continue; }
            if (strncmp(a, "data=", 5) == 0) { flags++; continue; }
            if (strncmp(a, "inject_at=", 10) == 0) { flags++; continue; }
            if (strncmp(a, "pty_", 4) == 0) { flags++; continue; }
            if (strncmp(a, "freq=", 5) == 0) { flags++; continue; }
            if (strncmp(a, "step=", 5) == 0) { flags++; continue; }
            if (strncmp(a, "pins=", 5) == 0) { flags++; continue; }
            break;
        }
        int possible = (argc - flags) / 2;
        if (possible > MAX_CHIPS) possible = MAX_CHIPS;
        if (possible >= 1) {
            int ci = 0;
            for (int i = 0; i < possible; i++) {
                int arg_idx = i * 2;
                if (arg_idx + 1 >= argc - flags) break;
                cfg->mcu[ci] = info->sim_argv[arg_idx];
                cfg->hex[ci] = info->sim_argv[arg_idx + 1];
                ci++;
            }
            if (ci > 0) {
                int next = ci * 2;
                while (next < argc && info->sim_argv[next]) {
                    const char* a = info->sim_argv[next];
                    if (a[0] == '1' && a[1] == '\0') {
                        cfg->jit_enabled = true;
                    } else if (a[0] == '0' && a[1] == '\0') {
                        cfg->jit_enabled = false;
                    } else if (strcmp(a, "hc05") == 0) {
                        cfg->hc05_enabled = true;
                    } else if (strncmp(a, "data=", 5) == 0) {
                        cfg->data_hex = a + 5;
                    } else if (strncmp(a, "inject_at=", 10) == 0) {
                        if (cfg->inject_count < MAX_TIMED_INJECTS)
                            cfg->inject_args[cfg->inject_count++] = a + 10;
                    } else if (strncmp(a, "pty_", 4) == 0) {
                        cfg->pty_path = a + 4;
                    } else if (strncmp(a, "freq=", 5) == 0) {
                        char* end = NULL;
                        double f = strtod(a + 5, &end);
                        if (end != a + 5 && *end == '\0' && std::isfinite(f) && f > 0.0)
                            cfg->frequency = f;
                    } else if (strncmp(a, "step=", 5) == 0) {
                        char* end = NULL;
                        double st = strtod(a + 5, &end);
                        if (end != a + 5 && *end == '\0' && std::isfinite(st) && st >= 1.0e-9 && st <= 1.0e-2)
                            cfg->min_step = st;
                    } else if (strncmp(a, "pins=", 5) == 0) {
                        int pv = atoi(a + 5);
                        if (pv > 0) cfg->pins_override = normalize_pins_override(pv);
                    } else {
                        double v = atof(a);
                        if (v >= 0.0 && v <= 5.0) cfg->adc_voltage = v;
                    }
                    next++;
                }
                cfg->num_chips = ci;
                return ci;
            }
        }
    }

    /* Fallback: comma-separated single string */
    if (info->sim_argv[0]) {
        const char* s = info->sim_argv[0];
        int nparts = 0;
        int pos = 0;
        for (const char* p = s; nparts < MAX_CHIPS * 2; p++) {
            if (*p == ',' || *p == '\0') {
                cfg->fallback_parts[nparts][pos] = '\0';
                nparts++;
                pos = 0;
                if (*p == '\0') break;
            } else {
                if (pos < 255) cfg->fallback_parts[nparts][pos++] = *p;
            }
        }
        int pairs = nparts / 2;
        if (pairs > MAX_CHIPS) pairs = MAX_CHIPS;
        if (pairs >= 1) {
            int ci = 0;
            for (int i = 0; i < pairs && ci < MAX_CHIPS; i++) {
                if (cfg->fallback_parts[i * 2][0] == '\0' || cfg->fallback_parts[i * 2 + 1][0] == '\0')
                    break;
                cfg->mcu[ci] = cfg->fallback_parts[i * 2];
                cfg->hex[ci] = cfg->fallback_parts[i * 2 + 1];
                ci++;
            }
            if (ci > 0) {
                if (nparts >= ci * 2 + 1 && cfg->fallback_parts[ci * 2][0])
                    cfg->jit_enabled = (cfg->fallback_parts[ci * 2][0] == '1');
                cfg->num_chips = ci;
                return ci;
            }
        }
    }

    cfg->num_chips = 1;
    return 1;
}

static int setup_chip(struct ChipState* chip, const char* mcu,
                      const char* hex, bool jit, int chip_index, int pins_override)
{
    (void)chip_index;
    chip->avr = vioavr_create(mcu);
    if (!chip->avr) return 0;

#ifdef VIOAVR_HAVE_JIT
    vioavr_enable_jit(chip->avr, jit);
#else
    (void)jit;
#endif

    const vioavr::core::DeviceDescriptor* desc = vioavr::core::DeviceCatalog::find(mcu);
    bool use_legacy_map = true;
    if (desc && desc->port_count > 0) {
        for (uint8_t p = 0; p < desc->port_count && p < MAX_PORTS_PER_CHIP; p++) {
            std::string_view pname = desc->ports[p].name;
            if (pname.empty()) continue;
            char buf[16];
            size_t len = pname.size();
            if (len >= sizeof(buf)) len = sizeof(buf) - 1;
            memcpy(buf, pname.data(), len);
            buf[len] = '\0';
            if (!is_legacy_port_name(buf)) {
                use_legacy_map = false;
                break;
            }
        }
    }

    chip->port_count = 0;
    if (use_legacy_map) {
        chip->pin_count = (pins_override > 0) ? normalize_pins_override(pins_override)
                                              : DEFAULT_PINS_PER_CHIP;
        for (int p = 0; p < 4; p++) {
            strncpy(chip->port_names[p], LEGACY_PORT_NAMES[p], sizeof(chip->port_names[p]) - 1);
            chip->port_names[p][sizeof(chip->port_names[p]) - 1] = '\0';
            chip->port_count++;
            for (int b = 0; b < 8; b++) {
                int local_id = p * 8 + b;
                if (local_id < chip->pin_count)
                    vioavr_add_pin_mapping(chip->avr, LEGACY_PORT_NAMES[p], b, local_id);
            }
        }
    } else {
        int mapped_ports = 0;
        for (uint8_t p = 0; p < desc->port_count && mapped_ports < MAX_PORTS_PER_CHIP; p++) {
            std::string_view pname = desc->ports[p].name;
            if (pname.empty()) continue;
            char buf[16];
            size_t len = pname.size();
            if (len >= sizeof(buf)) len = sizeof(buf) - 1;
            memcpy(buf, pname.data(), len);
            buf[len] = '\0';
            strncpy(chip->port_names[mapped_ports], buf, sizeof(chip->port_names[mapped_ports]) - 1);
            chip->port_names[mapped_ports][sizeof(chip->port_names[mapped_ports]) - 1] = '\0';
            mapped_ports++;
        }
        chip->port_count = mapped_ports;
        int natural_pins = mapped_ports * 8;
        if (natural_pins < DEFAULT_PINS_PER_CHIP) natural_pins = DEFAULT_PINS_PER_CHIP;
        if (natural_pins > MAX_PINS_PER_CHIP) natural_pins = MAX_PINS_PER_CHIP;
        chip->pin_count = (pins_override > 0) ? normalize_pins_override(pins_override)
                                              : natural_pins;
        for (int p = 0; p < chip->port_count; p++) {
            for (int b = 0; b < 8; b++) {
                int local_id = p * 8 + b;
                if (local_id < chip->pin_count)
                    vioavr_add_pin_mapping(chip->avr, chip->port_names[p], b, local_id);
            }
        }
    }

    if (vioavr_load_hex(chip->avr, hex) != VIOAVR_OK) {
        vioavr_destroy(chip->avr);
        chip->avr = NULL;
        return 0;
    }

    chip->last_vtime = 0.0;
    chip->accumulated_time = 0.0;
    /* prev_out is initialized unconditionally by shim_step's
     * first_step_done block before any AVR execution. */

    vioavr_reset(chip->avr);

    VioAvrPinChange drain[MAX_PINS_PER_CHIP * 2];
    while (vioavr_consume_pin_changes(chip->avr, drain, MAX_PINS_PER_CHIP * 2) > 0) {}

    return 1;
}

VIOAVR_COSIM_EXPORT void Cosim_setup(struct co_info* info)
{
    if (!info) return;
    info->handle      = NULL;
    info->in_count    = 0;
    info->out_count   = 0;
    info->inout_count = 0;
    info->step        = nop_step;
    info->in_fn       = nop_input;
    info->cleanup     = nop_cleanup;
    info->method      = Normal;

    struct SimConfig cfg;
    int n = parse_sim_args(info, &cfg);
    if (n <= 0) {
        fprintf(stderr, "[COSIM] No chips configured\n");
        return;
    }

    struct MultiCosimInst* multi = (struct MultiCosimInst*)
        calloc(1, sizeof(struct MultiCosimInst));
    if (!multi) return;

    multi->num_chips = 0;
    multi->total_pins = 0;
    multi->min_step = cfg.min_step;
    for (int c = 0; c < MAX_CHIPS; c++) multi->registry_slots[c] = -1;

    for (int c = 0; c < n; c++) {
        if (!setup_chip(&multi->chips[c], cfg.mcu[c], cfg.hex[c],
                        cfg.jit_enabled, c, cfg.pins_override)) {
            for (int i = 0; i < c; i++) {
                if (multi->chips[i].avr) vioavr_destroy(multi->chips[i].avr);
            }
            free(multi);
            return;
        }
        multi->num_chips++;
    }

    if (cfg.adc_voltage >= 0.0 && multi->chips[0].avr) {
        vioavr_set_external_voltage(multi->chips[0].avr, 0, cfg.adc_voltage);
    }

    if (cfg.frequency != 16000000.0) {
        for (int c = 0; c < multi->num_chips; c++) {
            if (multi->chips[c].avr)
                vioavr_set_frequency(multi->chips[c].avr, cfg.frequency);
        }
        fprintf(stderr, "[COSIM] Clock frequency set to %.0f Hz\n", cfg.frequency);
    }

    multi->inject_count = 0;
    for (int i = 0; i < MAX_TIMED_INJECTS; i++) multi->inject_vtime[i] = -1.0;

    if (cfg.hc05_enabled && multi->chips[0].avr) {
        vioavr_enable_hc05(multi->chips[0].avr);
        fprintf(stderr, "[COSIM] Native HC-05 enabled on chip 0\n");
        if (cfg.data_hex) {
            uint8_t hexbuf[2048];
            int n = hex_to_bytes(cfg.data_hex, hexbuf, (int)sizeof(hexbuf));
            if (n > 0) {
                vioavr_hc05_inject_data(multi->chips[0].avr, hexbuf, (uint16_t)n);
                fprintf(stderr, "[COSIM] Injected %d bytes of Bluetooth data\n", n);
            }
        }
        /* Parse timed inject_at= sim_args */
        for (int i = 0; i < cfg.inject_count && i < MAX_TIMED_INJECTS; i++) {
            const char* s = cfg.inject_args[i];
            if (!s) break;
            const char* colon = strchr(s, ':');
            if (!colon) {
                fprintf(stderr, "[COSIM] Warning: invalid inject_at format (missing ':'): %s\n", s);
                continue;
            }
            char vtime_str[64];
            size_t vlen = (size_t)(colon - s);
            if (vlen >= sizeof(vtime_str)) vlen = sizeof(vtime_str) - 1;
            memcpy(vtime_str, s, vlen);
            vtime_str[vlen] = '\0';
            char* vend = NULL;
            double vt = strtod(vtime_str, &vend);
            if (vend == vtime_str || *vend != '\0' || !std::isfinite(vt) || vt < 0.0) {
                fprintf(stderr, "[COSIM] Warning: invalid inject_at vtime: %s\n", vtime_str);
                continue;
            }
            const char* hex_part = colon + 1;
            int idx = multi->inject_count;
            multi->inject_vtime[idx] = vt;
            int n = hex_to_bytes(hex_part, multi->inject_data[idx], 256);
            if (n <= 0) {
                fprintf(stderr, "[COSIM] Warning: inject_at hex parse error: %s\n", hex_part);
                multi->inject_vtime[idx] = -1.0;
                continue;
            }
            multi->inject_len[idx] = n;
            multi->inject_count = idx + 1;
            fprintf(stderr, "[COSIM] Timed inject %d: at %.6f s, %d bytes\n", idx, vt, n);
        }
    }

    /* Open PTY for live interactive Bluetooth data injection */
    multi->pty_fd = -1;
    multi->pty_link_path[0] = '\0';
    if (cfg.pty_path && cfg.hc05_enabled && multi->chips[0].avr) {
#ifdef _WIN32
        fprintf(stderr, "[COSIM] PTY injection is not supported on Windows (%s)\n", cfg.pty_path);
#else
        int master = posix_openpt(O_RDWR | O_NOCTTY);
        if (master < 0) {
            fprintf(stderr, "[COSIM] PTY: posix_openpt() failed: %s\n", strerror(errno));
        } else {
            if (grantpt(master) != 0 || unlockpt(master) != 0) {
                fprintf(stderr, "[COSIM] PTY: grantpt/unlockpt failed: %s\n", strerror(errno));
                close(master);
            } else {
                const char* slave = ptsname(master);
                if (!slave) {
                    fprintf(stderr, "[COSIM] PTY: ptsname() failed\n");
                    close(master);
                } else {
                    unlink(cfg.pty_path);
                    if (symlink(slave, cfg.pty_path) != 0) {
                        fprintf(stderr, "[COSIM] PTY: symlink(%s -> %s) failed: %s\n",
                                cfg.pty_path, slave, strerror(errno));
                        close(master);
                    } else {
                        int flags = fcntl(master, F_GETFL, 0);
                        fcntl(master, F_SETFL, flags | O_NONBLOCK);
                        multi->pty_fd = master;
                        vioavr_set_hc05_pty_fd(multi->chips[0].avr, master);
                        size_t plen = strlen(cfg.pty_path);
                        if (plen >= sizeof(multi->pty_link_path))
                            plen = sizeof(multi->pty_link_path) - 1;
                        memcpy(multi->pty_link_path, cfg.pty_path, plen);
                        multi->pty_link_path[plen] = '\0';
                        fprintf(stderr, "[COSIM] PTY open: %s -> %s  (connect with: screen %s)\n",
                                cfg.pty_path, slave, cfg.pty_path);
                    }
                }
            }
        }
#endif
    }

    for (int c = 0; c < multi->num_chips; c++) {
        if (multi->chips[c].avr) {
            int slot = register_chip_handle(multi->chips[c].avr);
            multi->registry_slots[c] = slot;
            if (slot < 0) {
                fprintf(stderr, "[COSIM] Warning: chip handle registry full (max %d)\n",
                        MAX_REGISTERED_CHIPS);
            }
        }
    }

    int total_pins = 0;
    for (int c = 0; c < multi->num_chips; c++) {
        multi->chips[c].pin_base = total_pins;
        total_pins += multi->chips[c].pin_count;
    }
    multi->total_pins = total_pins;

    info->handle      = multi;
    info->in_count    = (unsigned int)total_pins;
    info->out_count   = (unsigned int)total_pins;
    info->step        = shim_step;
    info->in_fn       = shim_input;
    info->cleanup     = shim_cleanup;
}
