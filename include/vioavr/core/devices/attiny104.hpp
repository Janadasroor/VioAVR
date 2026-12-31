#pragma once
#include "vioavr/core/device.hpp"

namespace vioavr::core::devices {

inline constexpr DeviceDescriptor attiny104 {
    .name = "ATtiny104",
    .flash_words = 512U,
    .sram_bytes = 32U,
    .sram_start = 0x0040U,
    .eeprom_bytes = 0U,
    .interrupt_vector_count = 16U,
    .interrupt_vector_size = 2U,
    .flash_page_size = 0x80U,
    .register_file_range = { 0x0000, 0x001F },
    .io_range = { 0x0000, 0x003F },
    .extended_io_range = { 0x0060, 0x005F },

    .spl_address = 0x3DU,
    .sph_address = 0x3EU,
    .sreg_address = 0x3FU,
    .sigrd_mask = 0x20U,
    .spmen_mask = 0x01U,
    .ccp_address = 0x3CU,
    .is_avr8l = true,

    .cpu_frequency_hz = 16'000'000U,
    .adc_count = 1U,
    .adcs = {{
        {
            .adcl_address = 0x19U,
            .adch_address = 0x1AU,
            .adcsra_address = 0x1DU,
            .adcsrb_address = 0x1CU,
            .admux_address = 0x1BU,
            .vector_index = 11U,
            .didr0_address = 0x17U,
        }
    }},

    .ac_count = 1U,
    .acs = {{
        {
            .acsr_address = 0x1FU,
            .vector_index = 8U,
        }
    }},

    .timer16_count = 1U,
    .timers16 = {{
        {
            .tcnt_address = 0x28U,
            .ocra_address = 0x26U,
            .ocrb_address = 0x24U,
            .icr_address = 0x22U,
            .tifr_address = 0x2AU,
            .timsk_address = 0x2BU,
            .tccra_address = 0x2EU,
            .tccrb_address = 0x2DU,
            .tccrc_address = 0x2CU,
            .timer_index = 0U,
            .capture_vector_index = 4U,
            .compare_a_vector_index = 6U,
            .compare_b_vector_index = 7U,
            .overflow_vector_index = 5U,
        }
    }},

    .ext_interrupt_count = 1U,
    .ext_interrupts = {{
        {
            .eicra_address = 0x15U,
            .eimsk_address = 0x13U,
            .eifr_address = 0x14U,
            .vector_indices = { 1U, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF },
        }
    }},

    .uart_count = 1U,
    .uarts = {{
        {
            .udr_address = 0x8U,
            .ucsra_address = 0xEU,
            .ucsrb_address = 0xDU,
            .ucsrc_address = 0xCU,
            .ubrrl_address = 0x9U,
            .ubrrh_address = 0xAU,
            .rx_vector_index = 13U,
            .udre_vector_index = 14U,
            .tx_vector_index = 15U,
            .uart_index = 0U,
        }
    }},

    .pcint_count = 2U,
    .pcints = {{
        {
            .pcicr_address = 0x12U,
            .pcifr_address = 0x11U,
            .pcmsk_address = 0xFU,
            .pcicr_enable_mask = 0x1U,
            .pcifr_flag_mask = 0x1U,
            .vector_index = 2U,
            .port_pin_address = 0x0U,
        },
        {
            .pcicr_address = 0x12U,
            .pcifr_address = 0x11U,
            .pcmsk_address = 0x10U,
            .pcicr_enable_mask = 0x2U,
            .pcifr_flag_mask = 0x2U,
            .vector_index = 3U,
            .port_pin_address = 0x4U,
        }
    }},

    .wdt_count = 1U,
    .wdts = {{
        {
            .wdtcsr_address = 0x31U,
            .vector_index = 9U,
        }
    }},

    .signature = { 0x1E, 0x90, 0x0B },

    .operating_voltage_v = 5.0,
    .vil_factor = 0.3,
    .vih_factor = 0.6,

    .port_count = 2U,
    .ports = {{
        { "PORTA", 0x00U, 0x01U, 0x02U,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
,
        { "PORTB", 0x04U, 0x05U, 0x06U,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
    }}
};

} // namespace vioavr::core::devices
