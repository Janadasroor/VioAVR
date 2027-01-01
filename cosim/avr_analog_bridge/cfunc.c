#include "ngspice/cm.h"
#include "../avr_cosim_abi.h"

extern void cm_avr_adc_bridge(Mif_Private_t *);
extern void cm_avr_dac_bridge(Mif_Private_t *);
extern void cm_avr_vcc_bridge(Mif_Private_t *);

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32) || defined(__MINGW32__) || defined(__CYGWIN__)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <psapi.h>
static void* cosim_lookup_symbol(const char* name)
{
    static const char* const candidates[] = {
        "libavr_cosim.dll",
        "avr_cosim.dll",
        NULL
    };
    for (int i = 0; candidates[i]; i++) {
        HMODULE mod = GetModuleHandleA(candidates[i]);
        if (mod) {
            FARPROC sym = GetProcAddress(mod, name);
            if (sym) return (void*)sym;
        }
    }
    /* Fallback: scan loaded modules in case the shim was renamed. */
    HMODULE mods[256];
    DWORD needed = 0;
    if (EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) {
        DWORD count = needed / (DWORD)sizeof(HMODULE);
        if (count > 256) count = 256;
        for (DWORD i = 0; i < count; i++) {
            FARPROC sym = GetProcAddress(mods[i], name);
            if (sym) return (void*)sym;
        }
    }
    return NULL;
}
#else
#  include <dlfcn.h>
static void* cosim_lookup_symbol(const char* name)
{
    return dlsym(RTLD_DEFAULT, name);
}
#endif

/* Shared symbol cache across all three analog bridge models */
static void* (*g_get_chip_handle)(int) = NULL;
static void* (*g_get_active_handle)(void) = NULL;
static int   (*g_get_bridge_abi_version)(void) = NULL;
static const char* (*g_get_abi_tag)(void) = NULL;
static int   g_abi_checked = 0;
static int   g_abi_ok = 1;

static int  (*g_set_voltage)(void*, uint8_t, double) = NULL;
static int  (*g_get_analog_outputs)(void*, double*, int) = NULL;
static void (*g_set_operating_voltage)(void*, double) = NULL;

static int resolve_common_symbols(void)
{
    if (!g_get_chip_handle) {
        g_get_chip_handle = (void* (*)(int))cosim_lookup_symbol(
            "vioavr_cosim_get_chip_handle");
    }
    if (!g_get_active_handle) {
        g_get_active_handle = (void* (*)(void))cosim_lookup_symbol(
            "vioavr_cosim_get_active_handle");
    }
    if (!g_abi_checked) {
        if (!g_get_bridge_abi_version) {
            g_get_bridge_abi_version = (int (*)(void))cosim_lookup_symbol(
                "vioavr_cosim_bridge_abi_version");
        }
        if (!g_get_abi_tag) {
            g_get_abi_tag = (const char* (*)(void))cosim_lookup_symbol(
                "vioavr_cosim_abi_tag");
        }
        if (g_get_bridge_abi_version || g_get_abi_tag) {
            g_abi_checked = 1;
            if (g_get_bridge_abi_version) {
                int ver = g_get_bridge_abi_version();
                if (ver != VIOAVR_COSIM_BRIDGE_ABI_VERSION) {
                    fprintf(stderr,
                            "[COSIM] Bridge ABI version mismatch: shim=%d bridge=%d\n",
                            ver, VIOAVR_COSIM_BRIDGE_ABI_VERSION);
                    g_abi_ok = 0;
                }
            }
            if (g_get_abi_tag) {
                const char* tag = g_get_abi_tag();
                if (!tag || strcmp(tag, VIOAVR_COSIM_ABI_TAG) != 0) {
                    fprintf(stderr,
                            "[COSIM] Cosim ABI tag mismatch: shim=%s bridge=%s\n",
                            tag ? tag : "(null)", VIOAVR_COSIM_ABI_TAG);
                    g_abi_ok = 0;
                }
            }
        } else if (g_get_chip_handle || g_get_active_handle) {
            /* Legacy shim without ABI query symbols — allow backwards compat. */
            g_abi_checked = 1;
            g_abi_ok = 1;
        }
    }
    return g_abi_ok;
}

static void* lookup_chip_handle(int chip_index)
{
    if (!resolve_common_symbols() || !g_abi_ok) return NULL;
    if (chip_index < 0) chip_index = 0;
    if (g_get_chip_handle) {
        return g_get_chip_handle(chip_index);
    }
    if (chip_index == 0 && g_get_active_handle) {
        return g_get_active_handle();
    }
    return NULL;
}

static int read_int_param(Mif_Private_t* mif_private, int index, int fallback)
{
    if (!mif_private || index < 0 || index >= mif_private->num_param)
        return fallback;
    if (!mif_private->param || !mif_private->param[index] ||
        !mif_private->param[index]->element)
        return fallback;
    return (int)mif_private->param[index]->element[0].rvalue;
}

/*
 * cm_avr_adc_bridge — XSPICE analog code model
 *
 * Reads analog voltage from circuit node and injects it into the
 * VioAVR analog signal bank for processing by the emulated ADC.
 *
 * Parameters:
 *   channel — analog signal bank channel (default 0, range 0-127)
 *   chip    — global AVR chip index in cosim registry (default 0)
 *
 * Netlist usage:
 *   A_avr_adc [adc_node 0] [dummy 0] avr_adc_bridge
 *   .model avr_adc_bridge avr_adc_bridge(channel=0 chip=0)
 */
void cm_avr_adc_bridge(Mif_Private_t *mif_private)
{
    if (!g_set_voltage) {
        g_set_voltage = (int (*)(void*, uint8_t, double))cosim_lookup_symbol(
            "vioavr_set_external_voltage");
    }

    double voltage = mif_private->conn[0]->port[0]->input.rvalue;
    int channel = read_int_param(mif_private, 0, 0);
    int chip    = read_int_param(mif_private, 1, 0);
    if (channel < 0)   channel = 0;
    if (channel > 127) channel = 127;

    if (g_set_voltage && isfinite(voltage)) {
        void* avr = lookup_chip_handle(chip);
        if (avr) {
            (void)g_set_voltage(avr, (uint8_t)channel, voltage);
        }
    }

    /* Output: unity gain (mirror input for Newton coupling) */
    mif_private->conn[1]->port[0]->output.rvalue = isfinite(voltage) ? voltage : 0.0;
    mif_private->conn[1]->port[0]->partial[0].port[0] = 1.0;
}

/*
 * cm_avr_dac_bridge — XSPICE analog code model
 *
 * Reads DAC voltage from VioAVR analog outputs and presents it
 * as an analog node voltage to ngspice.
 *
 * Parameters:
 *   channel — index into analog outputs vector (default 0, range 0-3)
 *   chip    — global AVR chip index in cosim registry (default 0)
 */
void cm_avr_dac_bridge(Mif_Private_t *mif_private)
{
    if (!g_get_analog_outputs) {
        g_get_analog_outputs = (int (*)(void*, double*, int))cosim_lookup_symbol(
            "vioavr_get_analog_outputs");
    }

    int channel = read_int_param(mif_private, 0, 0);
    int chip    = read_int_param(mif_private, 1, 0);
    if (channel < 0) channel = 0;
    if (channel > 3) channel = 3;

    double vout = 0.0;
    double outputs[4];
    if (g_get_analog_outputs) {
        void* avr = lookup_chip_handle(chip);
        if (avr) {
            int n = g_get_analog_outputs(avr, outputs, 4);
            if (channel < n) {
                vout = outputs[channel];
            }
        }
    }

    /* Input: dummy read (grounded) */
    (void)mif_private->conn[0]->port[0]->input.rvalue;

    /* Output: DAC voltage (independent of dummy input, so Jacobian partial is 0.0) */
    mif_private->conn[1]->port[0]->output.rvalue = vout;
    mif_private->conn[1]->port[0]->partial[0].port[0] = 0.0;
}

/*
 * cm_avr_vcc_bridge — Dynamic VCC tracking for co-simulation
 *
 * Reads VCC voltage from an analog circuit node and injects it into
 * the AVR core via vioavr_set_operating_voltage().
 *
 * Parameters:
 *   dummy — unused (kept for netlist compatibility)
 *   chip  — global AVR chip index in cosim registry (default 0)
 */
void cm_avr_vcc_bridge(Mif_Private_t *mif_private)
{
    if (!g_set_operating_voltage) {
        g_set_operating_voltage = (void (*)(void*, double))cosim_lookup_symbol(
            "vioavr_set_operating_voltage");
    }

    double vcc = mif_private->conn[0]->port[0]->input.rvalue;
    int chip   = read_int_param(mif_private, 1, 0);

    if (g_set_operating_voltage && isfinite(vcc) && vcc >= 0.0) {
        void* avr = lookup_chip_handle(chip);
        if (avr) {
            g_set_operating_voltage(avr, vcc);
        }
    }

    /* Output: unity gain mirror for Newton coupling */
    mif_private->conn[1]->port[0]->output.rvalue = vcc;
    mif_private->conn[1]->port[0]->partial[0].port[0] = 1.0;
}
