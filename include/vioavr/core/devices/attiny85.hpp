#pragma once
#include "vioavr/core/device.hpp"

namespace vioavr::core::devices {

inline constexpr DeviceDescriptor attiny85 {
    .name = "ATtiny85",
    .flash_words = 4096U,
    .sram_bytes = 512U,
    .sram_start = 0x0060U,
    .eeprom_bytes = 512U,
    .interrupt_vector_count = 15U,
    .interrupt_vector_size = 2U,
    .flash_page_size = 0x40U,
    .register_file_range = { 0x0000, 0x001F },
    .io_range = { 0x0020, 0x005F },
    .extended_io_range = { 0x0060, 0x005F },

    .spl_address = 0x5DU,
    .sph_address = 0x5EU,
    .sreg_address = 0x5FU,
    .spmcsr_address = 0x57U,
    .sigrd_mask = 0x20U,
    .spmen_mask = 0x01U,
    .pllcsr_address = 0x47U,

    .cpu_frequency_hz = 16'000'000U,
    .adc_count = 1U,
    .adcs = {{
        {
            .adcl_address = 0x24U,
            .adch_address = 0x25U,
            .adcsra_address = 0x26U,
            .adcsrb_address = 0x23U,
            .admux_address = 0x27U,
            .vector_index = 8U,
            .didr0_address = 0x34U,
        }
    }},

    .ac_count = 1U,
    .acs = {{
        {
            .acsr_address = 0x28U,
            .vector_index = 7U,
        }
    }},

    .timer8_count = 1U,
    .timers8 = {{
        {
            .tcnt_address = 0x52U,
            .ocra_address = 0x49U,
            .ocrb_address = 0x48U,
            .tifr_address = 0x58U,
            .timsk_address = 0x59U,
            .tccra_address = 0x4AU,
            .tccrb_address = 0x53U,
            .compare_a_vector_index = 10U,
            .compare_b_vector_index = 11U,
            .overflow_vector_index = 5U,
            .compare_a_enable_mask = 0x10U,
            .compare_b_enable_mask = 0x08U,
            .overflow_enable_mask = 0x02U,
            .timer_index = 0U,
        }
    }},

    .timer16_count = 1U,
    .timers16 = {{
        {
            .tcnt_address = 0x4FU,
            .ocra_address = 0x4EU,
            .ocrb_address = 0x4BU,
            .ocrc_address = 0x4DU,
            .tifr_address = 0x58U,
            .timsk_address = 0x59U,
            .tccra_address = 0x50U,
            .dt1_address = 0x45U,
            .compare_a_vector_index = 3U,
            .compare_b_vector_index = 9U,
            .overflow_vector_index = 4U,
            .compare_a_enable_mask = 0x40U,
            .compare_b_enable_mask = 0x20U,
            .overflow_enable_mask = 0x04U,
            .is_8bit_timer1 = true,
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

    .usi_count = 1U,
    .usis = {{
        {
            .usicr_address = 0x2DU,
            .usisr_address = 0x2EU,
            .usidr_address = 0x2FU,
            .usibr_address = 0x30U,
            .start_vector_index = 13U,
            .overflow_vector_index = 14U,
            .sda_pin_address = 0x38U,
            .sda_pin_bit = 0U,
            .scl_pin_address = 0x38U,
            .scl_pin_bit = 2U,
            .do_pin_address = 0x38U,
            .do_pin_bit = 1U,
        }
    }},

    .eeprom_count = 1U,
    .eeproms = {{
        {
            .eecr_address = 0x3CU,
            .eedr_address = 0x3DU,
            .eearl_address = 0x3EU,
            .vector_index = 6U,
            .size = 0x200U,
        }
    }},

    .wdt_count = 1U,
    .wdts = {{
        {
            .wdtcsr_address = 0x41U,
            .vector_index = 12U,
        }
    }},

    .signature = { 0x1E, 0x93, 0x0B },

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
