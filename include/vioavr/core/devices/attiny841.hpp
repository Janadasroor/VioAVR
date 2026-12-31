#pragma once
#include "vioavr/core/device.hpp"

namespace vioavr::core::devices {

inline constexpr DeviceDescriptor attiny841 {
    .name = "ATtiny841",
    .flash_words = 4096U,
    .sram_bytes = 512U,
    .sram_start = 0x0100U,
    .eeprom_bytes = 512U,
    .interrupt_vector_count = 30U,
    .interrupt_vector_size = 2U,
    .flash_page_size = 0x10U,
    .register_file_range = { 0x0000, 0x001F },
    .io_range = { 0x0020, 0x005F },
    .extended_io_range = { 0x0060, 0x00FF },

    .spl_address = 0x5DU,
    .sph_address = 0x5EU,
    .sreg_address = 0x5FU,
    .spmcsr_address = 0x57U,
    .sigrd_mask = 0x20U,
    .spmen_mask = 0x01U,
    .ccp_address = 0x71U,

    .cpu_frequency_hz = 16'000'000U,
    .adc_count = 1U,
    .adcs = {{
        {
            .adcl_address = 0x26U,
            .adch_address = 0x27U,
            .adcsra_address = 0x25U,
            .adcsrb_address = 0x24U,
            .admux_address = 0x29U,
            .vector_index = 13U,
            .didr0_address = 0x60U,
            .admuxb_address = 0x28U,
        }
    }},

    .ac_count = 1U,
    .acs = {{
        {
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
            .timer_index = 0U,
        }
    }},

    .timer16_count = 2U,
    .timers16 = {{
        {
            .tcnt_address = 0x4CU,
            .ocra_address = 0x4AU,
            .ocrb_address = 0x48U,
            .icr_address = 0x44U,
            .tifr_address = 0x2EU,
            .timsk_address = 0x2FU,
            .tccra_address = 0x4FU,
            .tccrb_address = 0x4EU,
            .tccrc_address = 0x42U,
            .capture_vector_index = 5U,
            .compare_a_vector_index = 6U,
            .compare_b_vector_index = 7U,
            .overflow_vector_index = 8U,
        },
        {
            .tcnt_address = 0xC6U,
            .ocra_address = 0xC4U,
            .ocrb_address = 0xC2U,
            .icr_address = 0xC0U,
            .tifr_address = 0x30U,
            .timsk_address = 0x31U,
            .tccra_address = 0xCAU,
            .tccrb_address = 0xC9U,
            .tccrc_address = 0xC8U,
            .timer_index = 2U,
            .capture_vector_index = 16U,
            .compare_a_vector_index = 17U,
            .compare_b_vector_index = 18U,
            .overflow_vector_index = 19U,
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

    .uart_count = 2U,
    .uarts = {{
        {
            .udr_address = 0x80U,
            .ucsra_address = 0x86U,
            .ucsrb_address = 0x85U,
            .ucsrc_address = 0x84U,
            .ubrrl_address = 0x81U,
            .ubrrh_address = 0x82U,
            .rx_vector_index = 22U,
            .udre_vector_index = 23U,
            .tx_vector_index = 24U,
            .uart_index = 0U,
        },
        {
            .udr_address = 0x90U,
            .ucsra_address = 0x96U,
            .ucsrb_address = 0x95U,
            .ucsrc_address = 0x94U,
            .ubrrl_address = 0x91U,
            .ubrrh_address = 0x92U,
            .rx_vector_index = 26U,
            .udre_vector_index = 27U,
            .tx_vector_index = 28U,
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

    .spi_count = 1U,
    .spis = {{
        {
            .spcr_address = 0xB2U,
            .spsr_address = 0xB1U,
            .spdr_address = 0xB0U,
            .vector_index = 20U,
        }
    }},

    .twi_count = 1U,
    .twis = {{
        {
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

    .signature = { 0x1E, 0x93, 0x15 },

    .operating_voltage_v = 5.0,
    .vil_factor = 0.3,
    .vih_factor = 0.6,

    .port_count = 2U,
    .ports = {{
        { "PORTB", 0x36U, 0x37U, 0x38U,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
,
        { "PORTA", 0x39U, 0x3AU, 0x3BU,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
    }}
};

} // namespace vioavr::core::devices
