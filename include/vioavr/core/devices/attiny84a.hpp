#pragma once
#include "vioavr/core/device.hpp"

namespace vioavr::core::devices {

inline constexpr DeviceDescriptor attiny84a {
    .name = "ATtiny84A",
    .flash_words = 4096U,
    .sram_bytes = 512U,
    .sram_start = 0x0060U,
    .eeprom_bytes = 512U,
    .interrupt_vector_count = 17U,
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

    .cpu_frequency_hz = 16'000'000U,
    .adc_count = 1U,
    .adcs = {{
        {
            .adcl_address = 0x24U,
            .adch_address = 0x25U,
            .adcsra_address = 0x26U,
            .adcsrb_address = 0x23U,
            .admux_address = 0x27U,
            .vector_index = 13U,
            .didr0_address = 0x21U,
        }
    }},

    .ac_count = 1U,
    .acs = {{
        {
            .acsr_address = 0x28U,
            .vector_index = 12U,
        }
    }},

    .timer8_count = 1U,
    .timers8 = {{
        {
            .tcnt_address = 0x52U,
            .ocra_address = 0x56U,
            .ocrb_address = 0x5CU,
            .tifr_address = 0x58U,
            .timsk_address = 0x59U,
            .tccra_address = 0x50U,
            .tccrb_address = 0x53U,
            .compare_a_vector_index = 9U,
            .compare_b_vector_index = 10U,
            .overflow_vector_index = 11U,
            .compare_a_enable_mask = 0x02U,
            .compare_b_enable_mask = 0x04U,
            .overflow_enable_mask = 0x01U,
            .timer_index = 0U,
        }
    }},

    .timer16_count = 1U,
    .timers16 = {{
        {
            .tcnt_address = 0x4CU,
            .ocra_address = 0x4AU,
            .ocrb_address = 0x48U,
            .icr_address = 0x44U,
            .tifr_address = 0x2BU,
            .timsk_address = 0x2CU,
            .tccra_address = 0x4FU,
            .tccrb_address = 0x4EU,
            .tccrc_address = 0x42U,
            .capture_vector_index = 5U,
            .compare_a_vector_index = 6U,
            .compare_b_vector_index = 7U,
            .overflow_vector_index = 8U,
        }
    }},

    .ext_interrupt_count = 1U,
    .ext_interrupts = {{
        {
        }
    }},

    .pcint_count = 2U,
    .pcints = {{
        {
            .pcicr_address = 0x5BU,
            .pcifr_address = 0x5AU,
            .pcmsk_address = 0x32U,
            .pcicr_enable_mask = 0x10U,
            .pcifr_flag_mask = 0x10U,
            .vector_index = 2U,
            .port_pin_address = 0x39U,
        },
        {
            .pcicr_address = 0x5BU,
            .pcifr_address = 0x5AU,
            .pcmsk_address = 0x40U,
            .pcicr_enable_mask = 0x20U,
            .pcifr_flag_mask = 0x20U,
            .vector_index = 3U,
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
            .start_vector_index = 15U,
            .overflow_vector_index = 16U,
            .sda_pin_address = 0x3BU,
            .sda_pin_bit = 6U,
            .scl_pin_address = 0x3BU,
            .scl_pin_bit = 4U,
            .do_pin_address = 0x3BU,
            .do_pin_bit = 5U,
        }
    }},

    .eeprom_count = 1U,
    .eeproms = {{
        {
            .eecr_address = 0x3CU,
            .eedr_address = 0x3DU,
            .eearl_address = 0x3EU,
            .size = 0x200U,
        }
    }},

    .wdt_count = 1U,
    .wdts = {{
        {
            .wdtcsr_address = 0x41U,
            .vector_index = 4U,
        }
    }},

    .signature = { 0x1E, 0x93, 0x0C },

    .operating_voltage_v = 5.0,
    .vil_factor = 0.3,
    .vih_factor = 0.6,

    .port_count = 2U,
    .ports = {{
        { "PORTA", 0x39U, 0x3AU, 0x3BU,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
,
        { "PORTB", 0x36U, 0x37U, 0x38U,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
    }}
};

} // namespace vioavr::core::devices
