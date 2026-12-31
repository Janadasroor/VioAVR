#pragma once
#include "vioavr/core/device.hpp"

namespace vioavr::core::devices {

inline constexpr DeviceDescriptor attiny13a {
    .name = "ATtiny13A",
    .flash_words = 512U,
    .sram_bytes = 64U,
    .sram_start = 0x0060U,
    .eeprom_bytes = 64U,
    .interrupt_vector_count = 10U,
    .interrupt_vector_size = 2U,
    .flash_page_size = 0x20U,
    .register_file_range = { 0x0000, 0x001F },
    .io_range = { 0x0020, 0x005F },
    .extended_io_range = { 0x0060, 0x005F },

    .spl_address = 0x5DU,
    .sph_address = 0x00U,
    .sreg_address = 0x5FU,
    .spmcsr_address = 0x57U,
    .sigrd_mask = 0x20U,
    .spmen_mask = 0x01U,

    .cpu_frequency_hz = 16'000'000U,
    .adc_count = 1U,
    .adcs = {{
        {
            .adcl_address = 0x24U,
            .adch_address = 0x25U,
            .adcsra_address = 0x26U,
            .adcsrb_address = 0x23U,
            .admux_address = 0x27U,
            .vector_index = 9U,
            .didr0_address = 0x34U,
        }
    }},

    .ac_count = 1U,
    .acs = {{
        {
            .acsr_address = 0x28U,
            .vector_index = 5U,
        }
    }},

    .timer8_count = 1U,
    .timers8 = {{
        {
            .tcnt_address = 0x52U,
            .ocra_address = 0x56U,
            .ocrb_address = 0x49U,
            .tifr_address = 0x58U,
            .timsk_address = 0x59U,
            .tccra_address = 0x4FU,
            .tccrb_address = 0x53U,
            .compare_a_vector_index = 6U,
            .compare_b_vector_index = 7U,
            .overflow_vector_index = 3U,
            .compare_a_enable_mask = 0x04U,
            .compare_b_enable_mask = 0x08U,
            .overflow_enable_mask = 0x02U,
            .timer_index = 0U,
        }
    }},

    .ext_interrupt_count = 1U,
    .ext_interrupts = {{
        {
            .eicra_address = 0x55U,
            .eimsk_address = 0x5BU,
            .eifr_address = 0x5AU,
            .vector_indices = { 1U, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF },
            .int_masks = {{ 0x40U, 0x0U, 0x0U, 0x0U, 0x0U, 0x0U, 0x0U, 0x0U }}
        }
    }},

    .pcint_count = 1U,
    .pcints = {{
        {
            .pcicr_address = 0x5BU,
            .pcifr_address = 0x5AU,
            .pcmsk_address = 0x35U,
            .pcicr_enable_mask = 0x20U,
            .pcifr_flag_mask = 0x20U,
            .vector_index = 2U,
            .port_pin_address = 0x36U,
        }
    }},

    .eeprom_count = 1U,
    .eeproms = {{
        {
            .eecr_address = 0x3CU,
            .eedr_address = 0x3DU,
            .eearl_address = 0x3EU,
            .size = 0x40U,
        }
    }},

    .wdt_count = 1U,
    .wdts = {{
        {
            .wdtcsr_address = 0x41U,
            .vector_index = 8U,
        }
    }},

    .signature = { 0x1E, 0x90, 0x07 },

    .operating_voltage_v = 5.0,
    .vil_factor = 0.3,
    .vih_factor = 0.6,

    .port_count = 1U,
    .ports = {{
        { "PORTB", 0x36U, 0x37U, 0x38U,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
    }}
};

} // namespace vioavr::core::devices
