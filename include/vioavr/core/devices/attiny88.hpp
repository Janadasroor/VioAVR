#pragma once
#include "vioavr/core/device.hpp"

namespace vioavr::core::devices {

inline constexpr DeviceDescriptor attiny88 {
    .name = "ATtiny88",
    .flash_words = 4096U,
    .sram_bytes = 512U,
    .sram_start = 0x0100U,
    .eeprom_bytes = 64U,
    .interrupt_vector_count = 20U,
    .interrupt_vector_size = 2U,
    .flash_page_size = 0x40U,
    .register_file_range = { 0x0000, 0x001F },
    .io_range = { 0x0020, 0x005F },
    .extended_io_range = { 0x0060, 0x00FF },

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
            .adcl_address = 0x78U,
            .adch_address = 0x79U,
            .adcsra_address = 0x7AU,
            .adcsrb_address = 0x7BU,
            .admux_address = 0x7CU,
            .vector_index = 16U,
            .didr0_address = 0x7EU,
        }
    }},

    .ac_count = 1U,
    .acs = {{
        {
            .acsr_address = 0x50U,
            .vector_index = 18U,
        }
    }},

    .timer8_count = 1U,
    .timers8 = {{
        {
            .tcnt_address = 0x46U,
            .ocra_address = 0x47U,
            .ocrb_address = 0x48U,
            .tifr_address = 0x35U,
            .timsk_address = 0x6EU,
            .tccra_address = 0x45U,
            .compare_a_vector_index = 12U,
            .compare_b_vector_index = 13U,
            .overflow_vector_index = 14U,
            .timer_index = 0U,
        }
    }},

    .timer16_count = 1U,
    .timers16 = {{
        {
            .tcnt_address = 0x84U,
            .ocra_address = 0x88U,
            .ocrb_address = 0x8AU,
            .icr_address = 0x86U,
            .tifr_address = 0x36U,
            .timsk_address = 0x6FU,
            .tccra_address = 0x80U,
            .tccrb_address = 0x81U,
            .tccrc_address = 0x82U,
            .capture_vector_index = 8U,
            .compare_a_vector_index = 9U,
            .compare_b_vector_index = 10U,
            .overflow_vector_index = 11U,
        }
    }},

    .ext_interrupt_count = 1U,
    .ext_interrupts = {{
        {
            .eicra_address = 0x69U,
            .eimsk_address = 0x3DU,
            .eifr_address = 0x3CU,
            .vector_indices = { 1U, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF },
        }
    }},

    .pcint_count = 4U,
    .pcints = {{
        {
            .pcicr_address = 0x68U,
            .pcifr_address = 0x3BU,
            .pcmsk_address = 0x6BU,
            .pcicr_enable_mask = 0x1U,
            .pcifr_flag_mask = 0x1U,
            .vector_index = 3U,
            .port_pin_address = 0x23U,
        },
        {
            .pcicr_address = 0x68U,
            .pcifr_address = 0x3BU,
            .pcmsk_address = 0x6CU,
            .pcicr_enable_mask = 0x2U,
            .pcifr_flag_mask = 0x2U,
            .vector_index = 4U,
            .port_pin_address = 0x26U,
        },
        {
            .pcicr_address = 0x68U,
            .pcifr_address = 0x3BU,
            .pcmsk_address = 0x6DU,
            .pcicr_enable_mask = 0x4U,
            .pcifr_flag_mask = 0x4U,
            .vector_index = 5U,
            .port_pin_address = 0x29U,
        },
        {
            .pcicr_address = 0x68U,
            .pcifr_address = 0x3BU,
            .pcmsk_address = 0x6AU,
            .pcicr_enable_mask = 0x8U,
            .pcifr_flag_mask = 0x8U,
            .vector_index = 6U,
            .port_pin_address = 0x2CU,
        }
    }},

    .spi_count = 1U,
    .spis = {{
        {
            .spcr_address = 0x4CU,
            .spsr_address = 0x4DU,
            .spdr_address = 0x4EU,
            .vector_index = 15U,
        }
    }},

    .twi_count = 1U,
    .twis = {{
        {
            .twbr_address = 0xB8U,
            .twsr_address = 0xB9U,
            .twar_address = 0xBAU,
            .twdr_address = 0xBBU,
            .twcr_address = 0xBCU,
            .twamr_address = 0xBDU,
            .vector_index = 19U,
        }
    }},

    .eeprom_count = 1U,
    .eeproms = {{
        {
            .eecr_address = 0x3FU,
            .eedr_address = 0x40U,
            .eearl_address = 0x41U,
            .size = 0x40U,
        }
    }},

    .wdt_count = 1U,
    .wdts = {{
        {
            .wdtcsr_address = 0x60U,
            .vector_index = 7U,
        }
    }},

    .signature = { 0x1E, 0x93, 0x11 },

    .operating_voltage_v = 5.0,
    .vil_factor = 0.3,
    .vih_factor = 0.6,

    .port_count = 4U,
    .ports = {{
        { "PORTB", 0x23U, 0x24U, 0x25U,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
,
        { "PORTD", 0x29U, 0x2AU, 0x2BU,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
,
        { "PORTC", 0x26U, 0x27U, 0x28U,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
,
        { "PORTA", 0x2CU, 0x2DU, 0x2EU,
          0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
          0x00U, 0x00U, 0xFFFFU, 255U }
    }}
};

} // namespace vioavr::core::devices
