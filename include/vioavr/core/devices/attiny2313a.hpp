#pragma once
#include "vioavr/core/device.hpp"

namespace vioavr::core::devices {

inline constexpr DeviceDescriptor attiny2313a {
    .name = "ATtiny2313A",
    .flash_words = 1024U,
    .sram_bytes = 128U,
    .sram_start = 0x0060U,
    .eeprom_bytes = 128U,
    .interrupt_vector_count = 21U,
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
    .ac_count = 1U,
    .acs = {{
        {
            .acsr_address = 0x28U,
            .vector_index = 10U,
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
            .compare_a_vector_index = 13U,
            .compare_b_vector_index = 14U,
            .overflow_vector_index = 6U,
            .compare_a_enable_mask = 0x01U,
            .overflow_enable_mask = 0x02U,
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
            .tifr_address = 0x58U,
            .timsk_address = 0x59U,
            .tccra_address = 0x4FU,
            .tccrb_address = 0x4EU,
            .tccrc_address = 0x42U,
            .capture_vector_index = 3U,
            .compare_a_vector_index = 4U,
            .compare_b_vector_index = 12U,
            .overflow_vector_index = 5U,
            .compare_a_enable_mask = 0x40U,
            .compare_b_enable_mask = 0x20U,
            .overflow_enable_mask = 0x80U,
        }
    }},

    .ext_interrupt_count = 1U,
    .ext_interrupts = {{
        {
            .eicra_address = 0x55U,
            .eimsk_address = 0x5BU,
            .eifr_address = 0x5AU,
            .vector_indices = { 1U, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF },
            .int_masks = {{ 0x40U, 0x80U, 0x0U, 0x0U, 0x0U, 0x0U, 0x0U, 0x0U }}
        }
    }},

    .uart_count = 1U,
    .uarts = {{
        {
            .udr_address = 0x2CU,
            .ucsra_address = 0x2BU,
            .ucsrb_address = 0x2AU,
            .ucsrc_address = 0x23U,
            .ubrrl_address = 0x29U,
            .ubrrh_address = 0x22U,
            .rx_vector_index = 7U,
            .udre_vector_index = 8U,
            .tx_vector_index = 9U,
            .uart_index = 0U,
        }
    }},

    .pcint_count = 3U,
    .pcints = {{
        {
            .pcicr_address = 0x5BU,
            .pcifr_address = 0x5AU,
            .pcmsk_address = 0x40U,
            .pcicr_enable_mask = 0x20U,
            .pcifr_flag_mask = 0x20U,
            .vector_index = 11U,
            .port_pin_address = 0x36U,
        },
        {
            .pcicr_address = 0x5BU,
            .pcifr_address = 0x5AU,
            .pcmsk_address = 0x24U,
            .pcicr_enable_mask = 0x8U,
            .pcifr_flag_mask = 0x8U,
            .vector_index = 19U,
            .port_pin_address = 0x39U,
        },
        {
            .pcicr_address = 0x5BU,
            .pcifr_address = 0x5AU,
            .pcmsk_address = 0x25U,
            .pcicr_enable_mask = 0x10U,
            .pcifr_flag_mask = 0x10U,
            .vector_index = 20U,
            .port_pin_address = 0x30U,
        }
    }},

    .usi_count = 1U,
    .usis = {{
        {
            .usicr_address = 0x2DU,
            .usisr_address = 0x2EU,
            .usidr_address = 0x2FU,
            .start_vector_index = 15U,
            .overflow_vector_index = 16U,
        }
    }},

    .eeprom_count = 1U,
    .eeproms = {{
        {
            .eecr_address = 0x3CU,
            .eedr_address = 0x3DU,
            .eearl_address = 0x3EU,
            .size = 0x80U,
        }
    }},

    .wdt_count = 1U,
    .wdts = {{
        {
            .wdtcsr_address = 0x41U,
            .vector_index = 18U,
        }
    }},

    .signature = { 0x1E, 0x91, 0x0A },

    .operating_voltage_v = 5.0,
    .vil_factor = 0.3,
    .vih_factor = 0.6,

    .port_count = 3U,
    .ports = {{
        { "PORTB", 0x36U, 0x37U, 0x38U,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
,
        { "PORTD", 0x30U, 0x31U, 0x32U,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
,
        { "PORTA", 0x39U, 0x3AU, 0x3BU,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
    }}
};

} // namespace vioavr::core::devices
