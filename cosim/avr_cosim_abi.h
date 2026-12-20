#ifndef VIOAVR_COSIM_ABI_H
#define VIOAVR_COSIM_ABI_H

/* Shared ABI contract between libavr_cosim (d_cosim shim),
 * viospice.cm / avr_adc_bridge.cm (XSPICE analog bridges),
 * and VioMATRIXC's d_cosim code model. */

#define VIOAVR_COSIM_ABI_TAG            "viospice-cm-abi-v1"
#define VIOAVR_COSIM_BRIDGE_ABI_VERSION 1

#if defined(_WIN32) || defined(__MINGW32__) || defined(__CYGWIN__)
#  define VIOAVR_COSIM_EXPORT __declspec(dllexport)
#else
#  if defined(__GNUC__) && __GNUC__ >= 4
#    define VIOAVR_COSIM_EXPORT __attribute__((visibility("default")))
#  else
#    define VIOAVR_COSIM_EXPORT
#  endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Returns VIOAVR_COSIM_ABI_TAG for engine/plugin ABI verification. */
VIOAVR_COSIM_EXPORT const char* vioavr_cosim_abi_tag(void);

/* Returns VIOAVR_COSIM_BRIDGE_ABI_VERSION for analog bridge verification. */
VIOAVR_COSIM_EXPORT int vioavr_cosim_bridge_abi_version(void);

/* Returns the total number of registered AVR chip slots (including gaps). */
VIOAVR_COSIM_EXPORT int vioavr_cosim_get_chip_count(void);

/* Returns the VioSpiceHandle for the given global chip index, or NULL. */
VIOAVR_COSIM_EXPORT void* vioavr_cosim_get_chip_handle(int chip_index);

/* Backwards-compatible helper returning the first active chip handle. */
VIOAVR_COSIM_EXPORT void* vioavr_cosim_get_active_handle(void);

#ifdef __cplusplus
}
#endif

#endif /* VIOAVR_COSIM_ABI_H */
