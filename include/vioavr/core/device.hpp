#pragma once

#include "vioavr/core/types.hpp"
#include "vioavr/core/wex.hpp"
#include "vioavr/core/hires.hpp"
#include "vioavr/core/sigrow.hpp"

#include <array>
#include <string_view>

namespace vioavr::core {

enum class AdcAutoTriggerSource : u8 {
    none = 0,
    free_running,
    analog_comparator,
    external_interrupt_0,
    timer0_compare_a,
    timer0_compare_b,
    timer0_compare_c,
    timer0_overflow,
    timer0_capture,
    timer1_compare_a,
    timer1_compare_b,
    timer1_compare_c,
    timer1_overflow,
    timer1_capture,
    timer2_compare_a,
    timer2_compare_b,
    timer2_compare_c,
    timer2_overflow,
    timer2_capture,
    timer3_compare_a,
    timer3_compare_b,
    timer3_compare_c,
    timer3_overflow,
    timer3_capture,
    timer4_compare_a,
    timer4_compare_b,
    timer4_compare_c,
    timer4_compare_d,
    timer4_overflow,
    timer4_capture,
    timer5_compare_a,
    timer5_compare_b,
    timer5_compare_c,
    timer5_overflow,
    timer5_capture,
    psc0_sync,
    psc1_sync,
    psc2_sync,
    analog_comparator_1,
    analog_comparator_2,
    analog_comparator_3,
    unsupported = 0xFFU
};

struct AdcMuxEntry {
    u8 positive_channel {0xFFU};
    u8 negative_channel {0xFFU};
    float gain {1.0f};
    bool differential {false};
};

struct AdcDescriptor {
    u16 adcl_address {};
    u16 adch_address {};
    u16 adcsra_address {};
    u16 adcsrb_address {};
    u16 admux_address {};
    u8 vector_index {};
    u8 adcsra_reset {0x00U};
    u8 adcsrb_reset {0x00U};
    u8 admux_reset {0x00U};
    u16 didr0_address {};
    u16 didr2_address {};
    std::array<u16, 16> adc_pin_address {}; // Increased to 16 for mega2560
    std::array<u8, 16> adc_pin_bit {};
    std::array<AdcAutoTriggerSource, 16> auto_trigger_map {};
    u8 adsc_mask {0x40U};
    u8 adate_mask {0x20U};
    u8 adif_mask {0x10U};
    u8 adie_mask {0x08U};
    u8 aden_mask {0x80U};
    u8 adlar_mask {0x20U}; // Usually in ADMUX
    u8 adts_mask {0x07U};   // Mask for ADTS bits in ADCSRB
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
    u8 mux5_mask {0x20U};
    std::array<AdcMuxEntry, 64> mux_table {};
    u16 admuxb_address {0U};
    double internal_ref_voltage {1.1};
};

struct Adc8xDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 ctrlc_address {};
    u16 ctrld_address {};
    u16 ctrle_address {};
    u16 sampctrl_address {};
    u16 muxpos_address {};
    u16 muxneg_address {};
    u16 command_address {};
    u16 evctrl_address {};
    u16 intctrl_address {};
    u16 intflags_address {};
    u16 dbgctrl_address {};
    u16 calib_address {};
    u16 temp_address {};
    u16 res_address {};
    u16 winlt_address {};
    u16 winht_address {};
    u16 status_address {};    // ADCBUSY status register (device-specific offset from CTRLA)

    u8 res_ready_vector_index {};
    u8 wcomp_vector_index {};
    u16 user_event_address {};
    u8 resrd_generator_id {};
    bool is_tiny2 {false};
    bool is_12bit_default {false}; // True for AVR Dx 12-bit default RESSEL
    u16 ctrlf_address {};
    u16 pgactrl_address {};
    u16 sample_address {};
};

struct Adc10bDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 ctrlc_address {};
    u16 ctrld_address {};
    u16 ctrle_address {};
    u16 ctrlf_address {};
    u16 intctrl_address {};
    u16 intflags_address {};
    u16 status_address {};
    u16 dbgctrl_address {};
    u16 command_address {};
    u16 muxpos_address {};
    u16 result_address {};
    u16 sample_address {};
    u16 winlt_address {};
    u16 winht_address {};
    u16 temp_address {};

    u8 resrdy_vector_index {};
    u8 samprdy_vector_index {};
    u8 wcmp_vector_index {};
    u8 resovr_vector_index {};
    u8 sampovr_vector_index {};
    u8 trigovr_vector_index {};
};

struct AdcEaDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 ctrlc_address {};
    u16 ctrld_address {};
    u16 intctrl_address {};
    u16 intflags_address {};
    u16 status_address {};
    u16 dbgctrl_address {};
    u16 ctrle_address {};
    u16 ctrlf_address {};
    u16 command_address {};
    u16 pgactrl_address {};
    u16 muxpos_address {};
    u16 muxneg_address {};
    u16 result_address {};
    u16 sample_address {};
    u16 temp0_address {};
    u16 temp1_address {};
    u16 temp2_address {};
    u16 winlt_address {};
    u16 winht_address {};

    u8 error_vector_index {};
    u8 resrdy_vector_index {};
    u8 samprdy_vector_index {};
};

struct Ac8xDescriptor {
    u16 ctrla_address {};
    u16 muxctrla_address {};
    u16 dacctrla_address {};
    u16 intctrl_address {};
    u16 status_address {};
    
    u8 vector_index {};
    u16 user_event_address {};
    u8 out_generator_id {};
    u8 muxpos_base {0};           // Positive input signal bank base (default 0)
    u8 muxneg_base {4};           // Negative input signal bank base (default 4, legacy offset)
};

struct AnalogComparatorDescriptor {
    u16 acsr_address {};
    u16 accon_address {}; // E.g. AC0CON, AC1CON
    u16 didr_address {};  // E.g. DIDR1
    u8 vector_index {};
    u16 aip_pin_address {};
    u8 aip_pin_bit {};
    u16 aim_pin_address {};
    u8 aim_pin_bit {};
    
    // Status/Control masks (can be in ACSR or ACCON)
    u8 acd_mask {0x80U};  // Disable bit (1=disabled)
    u8 acen_mask {0x00U}; // Enable bit (1=enabled)
    u8 acbg_mask {0x40U}; // Bandgap select
    u8 aco_mask {0x20U};  // Output bit
    u8 acif_mask {0x10U}; // Flag bit
    u8 acie_mask {0x08U}; // Enable interrupt bit
    u8 acic_mask {0x04U}; // Input capture bit
    u8 acis_mask {0x03U}; // Mode select bits
    u8 acm_mask {0x00U};  // Multiplexer select bits
    u8 achyst_mask {0x00U}; // Hysteresis select bits
};

struct XmegaAdcDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 refctrl_address {};
    u16 evctrl_address {};
    u16 prescaler_address {};
    u16 intflags_address {};
    u16 temp_address {};
    u16 sampctrl_address {};
    u16 cal_address {};
    u16 ch0res_address {};
    u16 cmp_address {};
    u16 muxctrl_address {};
    u16 ch_intctrl_address {};
    u8 vector_index {};
    u8 ch_count {1U};
};

struct XmegaAcDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 winctrl_address {};
    u16 status_address {};
    u16 ac0ctrl_address {};
    u16 ac1ctrl_address {};
    u16 ac0mux_address {};
    u16 ac1mux_address {};
    u8 vector_index {};
};

struct Timer8Descriptor {
    u16 tcnt_address {};
    u16 ocra_address {};
    u16 ocrb_address {};
    u16 tifr_address {};
    u16 timsk_address {};
    u16 tccra_address {};
    u16 tccrb_address {};
    u16 assr_address {};
    u8 tccra_reset {0x00U};
    u8 tccrb_reset {0x00U};
    u8 assr_reset {0x00U};
    u8 compare_a_vector_index {};
    u8 compare_b_vector_index {};
    u8 overflow_vector_index {};
    u16 ocra_pin_address {};
    u8 ocra_pin_bit {};
    u16 ocrb_pin_address {};
    u8 ocrb_pin_bit {};
    u16 t_pin_address {};
    u8 t_pin_bit {};
    u16 tosc1_pin_address {};
    u8 tosc1_pin_bit {};
    u16 tosc2_pin_address {};
    u8 tosc2_pin_bit {};
    u8 wgm0_mask {0x03U}; // bits 0,1 of TCCRA
    u8 wgm2_mask {0x08U}; // bit 3 of TCCRB
    u8 cs_mask {0x07U};   // bits 0,1,2 of TCCRB
    u8 as2_mask {0x20U};  // bit 5 of ASSR
    u8 exclk_mask {0x40U}; // bit 6 of ASSR
    u8 tcn2ub_mask {0x10U}; // bit 4 of ASSR
    u8 ocr2aub_mask {0x08U}; // bit 3 of ASSR
    u8 ocr2bub_mask {0x04U}; // bit 2 of ASSR
    u8 tcr2aub_mask {0x02U}; // bit 1 of ASSR
    u8 tcr2bub_mask {0x01U}; // bit 0 of ASSR
    u8 compare_a_enable_mask {0x02U}; // bit 1 of TIMSK/TIFR
    u8 compare_b_enable_mask {0x04U}; // bit 2 of TIMSK/TIFR
    u8 overflow_enable_mask {0x01U};  // bit 0 of TIMSK/TIFR
    u8 foca_mask {0x80U}; // bit 7 of TCCRB
    u8 focb_mask {0x40U}; // bit 6 of TCCRB
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
    u8 timer_index {0U};

    // ADC Triggering
    AdcAutoTriggerSource compare_a_trigger_source {AdcAutoTriggerSource::none};
    AdcAutoTriggerSource compare_b_trigger_source {AdcAutoTriggerSource::none};
    AdcAutoTriggerSource overflow_trigger_source {AdcAutoTriggerSource::none};
};

struct ExtInterruptDescriptor {
    u16 eicra_address {};
    u16 eicrb_address {};
    u16 eimsk_address {};
    u16 eifr_address {};
    std::array<u8, 8> vector_indices {};
    std::array<u16, 8> pin_addresses {};
    std::array<u8, 8> pin_bit_indices {};
    std::array<u8, 8> int_masks {};
};

struct Uart8xDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 ctrlc_address {};
    u16 ctrld_address {};
    u16 status_address {};
    u16 baud_address {};
    u16 rxdata_address {};
    u16 txdata_address {};
    u16 dbgctrl_address {};
    u16 evctrl_address {};
    
    u8 rx_vector_index {};
    u8 tx_vector_index {};
    u8 dre_vector_index {};
    
    u16 user_event_address {};
    u16 txd_pin_address {};
    u8 txd_pin_bit {};
    u16 rxd_pin_address {};
    u8 rxd_pin_bit {};
    u8 index {};
};

struct EusartDescriptor {
    u16 eudr_address {};
    u16 eucsra_address {};
    u16 eucsrb_address {};
    u16 eucsrc_address {};
    u16 mubrrl_address {};
    u16 mubrrh_address {};
    
    u8 emch_mask {0x02U}; // EUCSRB
    u8 eus_en_mask {0x10U}; // EUCSRB
    u8 bodr_mask {0x01U}; // EUCSRB
    u8 eusbs_mask {0x08U}; // EUCSRB: receiver stop bits (0 = 1 bit, 1 = 2 bits)
    u8 f1617_mask {0x04U}; // EUCSRC: received frame was 17 bits (Manchester)
    u8 fem_mask {0x08U}; // EUCSRC: Manchester framing error
    u8 stp_mask {0x03U}; // EUCSRC: stop bits value of previous frame
    u8 utxs_mask {0xF0U}; // EUCSRA: transmit character size
    u8 urxs_mask {0x0FU}; // EUCSRA: receive character size

    // Register reset values (datasheet 18.6.3-18.6.5). EUCSRA resets to
    // 8-bit transmit and 8-bit receive character size.
    u8 eucsra_reset {0x33U};
    u8 eucsrb_reset {0x00U};
    u8 eucsrc_reset {0x00U};

    u16 txd_pin_address {0U};
    u8 txd_pin_bit {0xFFU};
    u16 rxd_pin_address {0U};
    u8 rxd_pin_bit {0xFFU};

    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
};

struct DacDescriptor {
    u16 dacon_address {};
    u16 dacl_address {};
    u16 dach_address {};
    
    u8 daen_mask {0x01U};
    u8 daate_mask {0x80U};
    u8 dats_mask {0x70U};
    u8 dacoe_mask {0x02U};
    u8 dala_mask {0x04U};

    u16 dac_pin_address {0U};
    u8 dac_pin_bit {0xFFU};

    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
};

struct Dac8xDescriptor {
    u16 ctrla_address {};
    u16 data_address {};
    u16 out_pin_address {};
    u8 out_pin_bit {0xFFU};
    bool is_10bit {false}; // True for AVR Dx/Ex left-aligned 10-bit DATAL/DATAH
};

struct XmegaDacDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 ctrlc_address {};
    u16 evctrl_address {};
    u16 status_address {};
    u16 ch0gaincal_address {};
    u16 ch0offsetcal_address {};
    u16 ch1gaincal_address {};
    u16 ch1offsetcal_address {};
    u16 ch0data_address {};
    u16 ch1data_address {};
    u8 vector_index {};
};

struct EbiDescriptor {
    u16 ctrl_address {};
    u16 sdramctrla_address {};
    u16 refresh_address {};
    u16 initdly_address {};
    u16 sdramctrlb_address {};
    u16 sdramctrlc_address {};
    // Chip-select 0..3
    u16 cs0_ctrla_address {};
    u16 cs0_ctrlb_address {};
    u16 cs0_baseaddr_address {};
    u16 cs1_ctrla_address {};
    u16 cs1_ctrlb_address {};
    u16 cs1_baseaddr_address {};
    u16 cs2_ctrla_address {};
    u16 cs2_ctrlb_address {};
    u16 cs2_baseaddr_address {};
    u16 cs3_ctrla_address {};
    u16 cs3_ctrlb_address {};
    u16 cs3_baseaddr_address {};
};

struct IrcomDescriptor {
    u16 ctrl_address {};
    u16 txplctrl_address {};
    u16 rxplctrl_address {};
    u16 pin_address {};
    u8 pin_bit_index {};
    u8 vector_index {};
};

struct AmplifierDescriptor {
    u16 ampcsr_address {};
    
    u8 ampen_mask {0x80U};
    u8 ampg_mask {0x30U};
    u8 ampis_mask {0x40U};

    u16 pos_pin_address {0U};
    u8 pos_pin_bit {0xFFU};
    u16 neg_pin_address {0U};
    u8 neg_pin_bit {0xFFU};
};

struct UartDescriptor {
    u16 udr_address {};
    u16 ucsra_address {};
    u16 ucsrb_address {};
    u16 ucsrc_address {};
    u16 ubrrl_address {};
    u16 ubrrh_address {};
    u8 ucsra_reset {0x00U};
    u8 ucsrb_reset {0x00U};
    u8 ucsrc_reset {0x06U};
    u8 rx_vector_index {};
    u8 udre_vector_index {};
    u8 tx_vector_index {};
    u8 u2x_mask {0x02U};
    u8 rxc_mask {0x80U};
    u8 txc_mask {0x40U};
    u8 udre_mask {0x20U};
    u8 rxen_mask {0x10U};
    u8 txen_mask {0x08U};
    u8 rxcie_mask {0x80U};
    u8 txcie_mask {0x40U};
    u8 udrie_mask {0x20U};
    u8 mpcm_mask {0x01U};
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
    u8 uart_index {0U};
    u16 txd_pin_address {};
    u8 txd_pin_bit {};
    u16 rxd_pin_address {};
    u8 rxd_pin_bit {};
};

struct PeripheralRoute {
    u16 pin_addr[4] {};
    u8 pin_bit[4] {0xFFU, 0xFFU, 0xFFU, 0xFFU};
};

struct UsartRouteGroup {
    PeripheralRoute txd;
    PeripheralRoute rxd;
};

struct SpiRouteGroup {
    PeripheralRoute mosi;
    PeripheralRoute miso;
    PeripheralRoute sck;
    PeripheralRoute ss;
};

struct TwiRouteGroup {
    PeripheralRoute sda;
    PeripheralRoute scl;
};

struct PortMuxDescriptor {
    u16 twispiroutea_address {};
    u16 usartroutea_address {};
    u16 evoutroutea_address {};
    u16 tcaroutea_address {};
    u16 tcbroutea_address {};
    UsartRouteGroup usart[4] {};
    SpiRouteGroup spi[2] {};
    TwiRouteGroup twi[2] {};
    // WO-to-pin-bit mapping for TCA outputs (default: direct 0-5)
    // ATtiny chips use reversed mapping: WO3→bit0, WO2→bit1, WO1→bit2, WO0→bit3
    u8 tca_wo_pin_bit[6] {0, 1, 2, 3, 4, 5};
    // Optional TCB WO pin mappings (default/alt): pin_addr[alt], pin_bit[alt] (0xFF = unmapped)
    u16 tcb_pin_addr[4][2] {};
    u8 tcb_pin_bit[4][2] {
        {0xFFU, 0xFFU}, {0xFFU, 0xFFU}, {0xFFU, 0xFFU}, {0xFFU, 0xFFU}
    };
    // Optional AVR-Dx/Ex extended route register addresses (0 = not present)
    u16 cclroutea_address {0x0U};
    u16 acroutea_address {0x0U};
    u16 tcdroutea_address {0x0U};
    u16 tceroutea_address {0x0U};
    u16 spiroutea_address {0x0U};
    u16 twiroutea_address {0x0U};
    u16 usartrouteb_address {0x0U};
};

struct PinChangeInterruptDescriptor {
    u16 pcicr_address {};
    u16 pcifr_address {};
    u16 pcmsk_address {};
    u8 pcicr_enable_mask {};
    u8 pcifr_flag_mask {};
    u8 vector_index {};
    u16 port_pin_address {};
};

struct Spi8xDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 intctrl_address {};
    u16 intflags_address {};
    u16 data_address {};
    u8 vector_index {};
    u16 user_event_address {};
    u8 index {};
};

struct SpiDescriptor {
    u16 spcr_address {};
    u16 spsr_address {};
    u16 spdr_address {};
    u8 spcr_reset {0x00U};
    u8 spsr_reset {0x00U};
    u8 vector_index {};
    u8 spe_mask {0x40U};
    u8 spie_mask {0x80U};
    u8 mstr_mask {0x10U};
    u8 spif_mask {0x80U};
    u8 wcol_mask {0x40U};
    u8 sp2x_mask {0x01U};
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
    // Classic SPI pin mapping (PORT data-register address + bit, 0 = unmapped).
    u16 mosi_pin_address {0U};
    u8 mosi_pin_bit {0U};
    u16 miso_pin_address {0U};
    u8 miso_pin_bit {0U};
    u16 sck_pin_address {0U};
    u8 sck_pin_bit {0U};
    u16 ss_pin_address {0U};
    u8 ss_pin_bit {0U};
};

struct XmemDescriptor {
    u16 xmcra_address {0U};
    u16 xmcrb_address {0U};
    u16 mcucr_address {0U};
    u8 sre_mask {0x80U};
    u8 srl_mask {0x70U}; 
    u8 srw0_mask {0x03U}; 
    u8 srw1_mask {0x0CU}; 
    u8 xmm_mask {0x07U};  // Released pins
    u8 xmbk_mask {0x80U}; // Memory bank
};

struct Twi8xDescriptor {
    u16 mctrla_address {};
    u16 mctrlb_address {};
    u16 mstatus_address {};
    u16 mbaud_address {};
    u16 maddr_address {};
    u16 mdata_address {};
    u16 sctrla_address {};
    u16 sctrlb_address {};
    u16 sstatus_address {};
    u16 saddr_address {};
    u16 sdata_address {};
    u16 saddrmask_address {};
    u16 dbgctrl_address {};
    u8 master_vector_index {};
    u8 slave_vector_index {};
    u16 user_event_address {};
    u8 index {};
};

struct TwiDescriptor {
    u16 twbr_address {};
    u16 twsr_address {};
    u16 twar_address {};
    u16 twdr_address {};
    u16 twcr_address {};
    u16 twamr_address {};
    u8 vector_index {};
    u8 twint_mask {0x80U};
    u8 twen_mask {0x04U};
    u8 twie_mask {0x01U};
    u8 twsto_mask {0x10U};
    u8 twsta_mask {0x20U};
    u8 twea_mask {0x40U};
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
    // TWI pin mapping (PORT data-register address + bit, 0 = unmapped).
    // Only SCL is driven (open-drain hold on clock stretch); SDA is mapped
    // for future data-phase modeling.
    u16 sda_pin_address {0U};
    u8 sda_pin_bit {0U};
    u16 scl_pin_address {0U};
    u8 scl_pin_bit {0U};
};

struct UsiDescriptor {
    u16 usicr_address {};
    u16 usisr_address {};
    u16 usidr_address {};
    u16 usibr_address {};
    u8 start_vector_index {};
    u8 overflow_vector_index {};
    u16 sda_pin_address {};
    u8 sda_pin_bit {};
    u16 scl_pin_address {};
    u8 scl_pin_bit {};
    u16 do_pin_address {};
    u8 do_pin_bit {};
};

struct MappedMemoryDescriptor {
    u16 data_start {0U};
    u16 size {0U};
};

struct EepromDescriptor {
    u16 eecr_address {};
    u16 eedr_address {};
    u16 eearl_address {};
    u16 eearh_address {};
    u8 eecr_reset {0x00U};
    u8 vector_index {};
    u16 size {};
    MappedMemoryDescriptor mapped_data {};
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
};

enum class NvmFamily : u8 {
    MegaTiny = 0, // megaAVR-0 / tiny-0/1/2: 00 NONE, 01 PAGEWRITE, ..., 05 CHIPERASE
    Dx = 1,       // AVR-Dx: 01 NOOP, 02 FLWR, 08 FLPER, 09-0D FLMPERn, 12/13 EE, 20 CHER, 30 EECHER
    Ex = 2,       // AVR-EA/EB: 01 NOOP, 04 FLPW, 05 FLPERW, 08 FLPER, 0F/1F PBCLR, 14/15/17 EE, 20 CHER, 30 EECHER
    Xmega = 3     // ATxmega: 00 NOOP, 20/21/22/23/26/2C/2E/2F flash, 30/32/34/35/36 EE, 40 CHER
};

struct NvmCtrlDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 status_address {};
    u16 intctrl_address {};
    u16 intflags_address {};
    u16 addr_address {};
    u16 data_address {};
    u8 vector_index {};
    NvmFamily family {NvmFamily::MegaTiny};
};

// NVMCTRL command set follows the device family (ATDF NVMCTRL_CMD group).
// AVR-Dx: AVR{DA,DB,DD,DU,SD}*; AVR-Ex: AVR{EA,EB}*. Everything else keeps
// the legacy megaAVR-0/tiny behavior.
inline NvmFamily nvm_family_for_name(std::string_view name) noexcept {
    auto upper_ch = [](char c) noexcept -> char {
        return (c >= 'a' && c <= 'z') ? static_cast<char>(c - ('a' - 'A')) : c;
    };
    auto starts_with_ci = [&](std::string_view sv, const char* prefix) noexcept -> bool {
        for (std::size_t i = 0; prefix[i] != '\0'; ++i) {
            if (i >= sv.size() || upper_ch(sv[i]) != upper_ch(prefix[i])) return false;
        }
        return true;
    };
    // AVR-Dx/Ex names put the flash size first: AVR128DB32, avr16eb32, ....
    if (starts_with_ci(name, "AVR")) {
        std::string_view rest = name.substr(3);
        while (!rest.empty() && rest[0] >= '0' && rest[0] <= '9') {
            rest.remove_prefix(1);
        }
        if (starts_with_ci(rest, "DA") || starts_with_ci(rest, "DB") || starts_with_ci(rest, "DD")
            || starts_with_ci(rest, "DU") || starts_with_ci(rest, "SD")) {
            return NvmFamily::Dx;
        }
        if (starts_with_ci(rest, "EA") || starts_with_ci(rest, "EB") || starts_with_ci(rest, "LA")) {
            return NvmFamily::Ex;
        }
    }
    if (starts_with_ci(name, "ATXMEGA")) {
        return NvmFamily::Xmega;
    }
    return NvmFamily::MegaTiny;
}

struct Crc8xDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 status_address {};
    u16 data_address {};
    u16 checksum_address {};
    u16 user_event_address {};
};

struct Wdt8xDescriptor {
    u16 ctrla_address {};
    u16 winctrla_address {};
    u16 intctrl_address {};
    u16 status_address {};
    u8 vector_index {};
};

struct CpuIntDescriptor {
    u16 ctrla_address {};
    u16 status_address {};
    u16 lvl0pri_address {};
    u16 lvl1vec_address {};
};

struct TcaDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 ctrlc_address {};
    u16 ctrld_address {};
    u16 ctrleclr_address {};
    u16 ctrleset_address {};
    u16 ctrlfclr_address {};
    u16 ctrlfset_address {};
    u16 evctrl_address {};
    u16 intctrl_address {};
    u16 intflags_address {};
    u16 dbgctrl_address {};
    u16 temp_address {};
    u16 tcnt_address {};
    u16 period_address {};
    u16 cmp0_address {};
    u16 cmp1_address {};
    u16 cmp2_address {};
    u16 perbuf_address {};
    u16 cmp0buf_address {};
    u16 cmp1buf_address {};
    u16 cmp2buf_address {};

    // Interrupts (LUF is OVF, others are CMP)
    u8 luf_ovf_vector_index {};
    u8 cmp0_vector_index {};
    u8 cmp1_vector_index {};
    u8 cmp2_vector_index {};
    u8 hunf_vector_index {}; // High underflow (split mode)
    u8 lcmp0_vector_index {}; // Low compare (split mode)
    u8 lcmp1_vector_index {};
    u8 lcmp2_vector_index {};

    u16 user_event_address {};
    u16 user_event_b_address {};
    u8 ovf_generator_id {};
    u8 cmp0_generator_id {};
    u8 cmp1_generator_id {};
    u8 cmp2_generator_id {};
};

struct TcbDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 evctrl_address {};
    u16 intctrl_address {};
    u16 intflags_address {};
    u16 status_address {};
    u16 dbgctrl_address {};
    u16 temp_address {};
    u16 cnt_address {};
    u16 ccmp_address {};

    u8 vector_index {};
    u16 user_event_address {};
    u16 count_user_event_address {};
    u8 capt_generator_id {};
};

struct TcdDescriptor {
    u16 base_address {0U};

    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 ctrlc_address {};
    u16 ctrld_address {};
    u16 ctrle_address {};
    u16 evctrla_address {};
    u16 evctrlB_address {};
    u16 intctrl_address {};
    u16 intflags_address {};
    u16 status_address {};
    u16 inputctrla_address {};
    u16 inputctrlB_address {};
    u16 faultctrl_address {};
    u16 dlyctrl_address {};
    u16 dlyval_address {};
    u16 ditctrl_address {};
    u16 ditval_address {};
    u16 dbgctrl_address {};
    u16 capturea_address {};
    u16 captureb_address {};
    u16 cmpaset_address {};
    u16 cmpacl_address {};
    u16 cmpbset_address {};
    u16 cmpbcl_address {};

    u8 ovf_vector_index {0U};
    u8 trig_vector_index {0U};
    u16 woa_pin_address {0U};
    u8 woa_pin_bit {0xFFU};
    u16 wob_pin_address {0U};
    u8 wob_pin_bit {0xFFU};
    u16 woc_pin_address {0U};
    u8 woc_pin_bit {0xFFU};
    u16 wod_pin_address {0U};
    u8 wod_pin_bit {0xFFU};
};

struct TceDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 ctrlc_address {};
    u16 ctrleclr_address {};
    u16 ctrleset_address {};
    u16 ctrlfclr_address {};
    u16 ctrlfset_address {};
    u16 evgenctrl_address {};
    u16 evctrl_address {};
    u16 intctrl_address {};
    u16 intflags_address {};
    u16 dbgctrl_address {};
    u16 temp_address {};
    u16 tcnt_address {};
    u16 period_address {};
    u16 cmp0_address {};
    u16 cmp1_address {};
    u16 cmp2_address {};
    u16 perbuf_address {};
    u16 cmp0buf_address {};
    u16 cmp1buf_address {};
    u16 cmp2buf_address {};

    u8 ovf_vector_index {};
    u8 cmp0_vector_index {};
    u8 cmp1_vector_index {};
    u8 cmp2_vector_index {};

    u16 user_event_address {};
    u8 ovf_generator_id {};
    u8 cmp0_generator_id {};
    u8 cmp1_generator_id {};
    u8 cmp2_generator_id {};
};

struct TcDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 ctrlc_address {};
    u16 ctrld_address {};
    u16 ctrle_address {};
    u16 intctrla_address {};
    u16 intctrlb_address {};
    u16 ctrlfclr_address {};
    u16 ctrlfset_address {};
    u16 ctrlgclr_address {};
    u16 ctrlgset_address {};
    u16 intflags_address {};
    u16 temp_address {};
    u16 cnt_address {};
    u16 period_address {};
    u16 cca_address {};
    u16 ccb_address {};
    u16 ccc_address {};
    u16 ccd_address {};
    u16 perbuf_address {};
    u16 ccabuf_address {};
    u16 ccbbuf_address {};
    u16 cccbuf_address {};
    u16 ccdbuf_address {};
    u8 ovf_vector_index {};
    u8 err_vector_index {};
    u8 cca_vector_index {};
    u8 ccb_vector_index {};
    u8 ccc_vector_index {};
    u8 ccd_vector_index {};
    u8 port_letter {};
};

struct AwexDescriptor {
    u16 ctrl_address {};
    u16 fdemask_address {};
    u16 fdctrl_address {};
    u16 status_address {};
    u16 dtboth_address {};
    u16 dtbothbuf_address {};
    u16 dtls_address {};
    u16 dths_address {};
    u16 dtlsbuf_address {};
    u16 dthsbuf_address {};
    u16 outoven_address {};
};

struct RtcDescriptor {
    u16 ctrla_address {};
    u16 status_address {};
    u16 intctrl_address {};
    u16 intflags_address {};
    u16 temp_address {};
    u16 dbgctrl_address {};
    u16 calib_address {};
    u16 clksel_address {};
    u16 cnt_address {};
    u16 per_address {};
    u16 cmp_address {};

    u16 pitctrla_address {};
    u16 pitstatus_address {};
    u16 pitintctrl_address {};
    u16 pitintflags_address {};

    u8 ovf_vector_index {};
    u8 pit_vector_index {};
    u8 ovf_generator_id {};
    u8 cmp_generator_id {};
    bool xmega_layout {false};
};

struct EvsysDescriptor {
    u16 strobe_address {};
    u16 channels_address {};
    u16 users_address {};
    u8 channel_count {};
    u8 user_count {};
    u8 evout_user_start {};  // First EVOUT user index (typically 2 on AVR8X)
    u8 evout_user_count {};  // Number of EVOUT users
    u16 sync_strobe_address {};
    u16 sync_channels_address {};
    u16 sync_users_address {};
    u8 sync_channel_count {};
    u8 sync_user_count {};
};

struct LutDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 ctrlc_address {};
    u16 truth_address {};
    u16 user_event_a_address {};
    u16 user_event_b_address {};
    u8 generator_id {0};
    u16 output_pin_address {0};
    u8 output_bit_index {0};
};

struct CclDescriptor {
    u16 ctrla_address {};
    u16 seqctrl_addresses[4] {};
    u16 intctrl_addresses[2] {};
    u16 intflags_addresses[2] {};
    
    u8 lut_count {0};
    LutDescriptor luts[8] {};
    
    u8 vector_index {};
};

struct WdtDescriptor {
    u16 wdtcsr_address {};
    u8 wdtcsr_reset {0x00U};
    u8 vector_index {};
    u8 wdie_mask {0x40U};
    u8 wde_mask {0x08U};
    u8 wdce_mask {0x10U};
};

struct CanDescriptor {
    u16 cangcon_address {};
    u16 cangsta_address {};
    u16 cangit_address {};
    u16 cangie_address {};
    u16 canen1_address {};
    u16 canen2_address {};
    u16 canie1_address {};
    u16 canie2_address {};
    u16 cansit1_address {};
    u16 cansit2_address {};
    u16 canbt1_address {};
    u16 canbt2_address {};
    u16 canbt3_address {};
    u16 cantcon_address {};
    u16 cantim_address {};  // 16-bit
    u16 canttc_address {};  // 16-bit
    u16 cantec_address {};
    u16 canrec_address {};
    u16 canhpmob_address {};
    u16 canpage_address {};
    u16 canstmob_address {};
    u16 cancdmob_address {};
    u16 canidt_address {}; // Base of CANIDT (usually CANIDT4)
    u16 canidm_address {}; // Base of CANIDM (usually CANIDM4)
    u16 canstm_address {};  // 16-bit
    u16 canmsg_address {};
    u8 canit_vector_index {};
    u8 ovrit_vector_index {};
    u8 mob_count {15U};
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
};

struct UsbDescriptor {
    u16 uhwcon_address {};
    u16 usbcon_address {};
    u16 usbsta_address {};
    u16 usbint_address {};
    u16 udcon_address {};
    u16 udint_address {};
    u16 udien_address {};
    u16 udaddr_address {};
    u16 udfnum_address {};
    u16 udmfn_address {};
    u16 uenum_address {};
    u16 uerst_address {};
    u16 ueint_address {};
    u16 ueintx_address {};
    u16 ueienx_address {};
    u16 uedatx_address {};
    u16 uebclx_address {};
    u16 uebchx_address {};
    u16 ueconx_address {};
    u16 uecfg0x_address {};
    u16 uecfg1x_address {};
    u16 uesta0x_address {};
    u16 uesta1x_address {};
    u8 gen_vector_index {};
    u8 com_vector_index {};
    u16 pllcsr_address {};
    u32 usb_pll_frequency_hz {48000000U}; // Standard USB PLL: 48MHz
    
    // Bitmasks
    u8 usbcon_usbe_mask {0x80U};
    u8 usbcon_frzclk_mask {0x20U};
    u8 udint_sofi_mask {0x08U};
    u8 udint_eorsti_mask {0x10U};
    // UDIEN enable bit positions (may differ from UDINT positions on some devices)
    u8 udien_sofe_mask {0x08U};    // enables SOFI
    u8 udien_eorste_mask {0x10U};  // enables EORSTI
    u8 ueintx_txini_mask {0x01U};
    u8 ueintx_rxstpi_mask {0x08U};
    u8 ueintx_rxouti_mask {0x04U};
    u8 ueintx_stalledi_mask {0x02U};
    u8 ueintx_rwal_mask {0x20U};
    u8 ueintx_fifocon_mask {0x80U};
    u8 ueconx_stallrq_mask {0x20U};
    u8 udaddr_adden_mask {0x80U};

    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
};

struct Usb8xDescriptor {
    u16 ctrla_address {};
    u16 ctrlb_address {};
    u16 busstate_address {};
    u16 addr_address {};
    u16 fifowp_address {};
    u16 fiforp_address {};
    u16 epptr_address {};
    u16 intctrla_address {};
    u16 intctrlb_address {};
    u16 intflagsa_address {};
    u16 intflagsb_address {};
    u16 cal0_address {};
    u16 cal1_address {};
    u16 pllcsr_address {};
    u8 gen_vector_index {};
    u8 bus_vector_index {};
    u32 usb_pll_frequency_hz {48000000U};
};

struct DmaChannelDescriptor {
    u16 ctrla_address {0U};
    u16 ctrlb_address {0U};
    u16 srcaddr_address {0U};
    u16 dstaddr_address {0U};
    u16 cnt_address {0U};
    u16 trigsrc_address {0U};
    u16 intctrl_address {0U};
    u16 intflags_address {0U};
    u16 user_event_address {0U};
    u16 descaddr_address {0U};
    u16 addrctrl_address {0U};
    u8 vector_index {0xFFU};
};

struct DmaDescriptor {
    u16 ctrla_address {0U};
    u16 status_address {0U};
    u16 intctrl_address {0U};
    u16 intflags_address {0U};
    u16 dbgctrl_address {0U};
    
    u8 channel_count {0U};
    DmaChannelDescriptor channels[4] {};
    
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
    u8 vector_index {0xFFU};
    bool xmega_layout {false};
};

struct ZcdDescriptor {
    u16 ctrla_address {0U};
    u16 intctrl_address {0U};
    u16 status_address {0U};
    u8 vector_index {0U};
    u8 out_generator_id {0U};
    u16 pin_address {0U};
    u8 pin_bit {0xFFU};
};

struct OpampDescriptor {
    u16 ctrla_address {0U};
    u16 ctrlb_address {0U};
    u16 resctrl_address {0U};
    u16 muxctrl_address {0U};
    u16 out_generator_id {0U};
    u16 pos_pin_address {0U};
    u8 pos_pin_bit {0xFFU};
    u16 neg_pin_address {0U};
    u8 neg_pin_bit {0xFFU};
    u16 out_pin_address {0U};
    u8 out_pin_bit {0xFFU};
};

struct CfdDescriptor {
    u16 xfdcsr_address {0U};
    u8 vector_index {0U};
};

struct PtcDescriptor {
    u16 base_address {0U};
    u8 eoc_vector_index {0U};
    u8 wcomp_vector_index {0U};
    u8 prptc_bit {0U};
    u8 prptc_prr {0U}; // 1 = PRR1, 2 = PRR2
};

struct LinDescriptor {
    u16 ctrla_address {0U}; // LINCR
    u8 vector_index {0U};
    
    // LINCR masks
    u8 lincr_lswres_mask {0x80U};
    u8 lincr_lin13_mask {0x40U};
    u8 lincr_lconf_mask {0x30U};
    u8 lincr_lena_mask {0x08U};
    u8 lincr_lcmd_mask {0x07U};

    // LINSIR masks
    u8 linsir_lidst_mask {0xE0U};
    u8 linsir_lbusy_mask {0x10U};
    u8 linsir_lerr_mask {0x08U};
    u8 linsir_lidok_mask {0x04U};
    u8 linsir_ltxok_mask {0x02U};
    u8 linsir_lrxok_mask {0x01U};
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
    bool atmega_m1_layout {false};
};

struct PscDescriptor {
    u16 pctl_address {};
    u16 psoc_address {};
    u16 pconf_address {};
    u16 pim_address {};
    u16 pifr_address {};
    u16 picr_address {};
    u16 ocrsa_address {};
    u16 ocrra_address {};
    u16 ocrsb_address {};
    u16 ocrrb_address {};
    u16 pfrc0a_address {};
    u16 pfrc0b_address {};
    u16 pom_address {}; // For PSC2 Output Matrix
    u16 pcnt_address {};
    
    u8 psc_index {};
    u8 gen_vector_index {};
    u8 ec_vector_index {};
    u8 capt_vector_index {};

    u16 outa_pin_address {};
    u8 outa_pin_bit {};
    u16 outb_pin_address {};
    u8 outb_pin_bit {};
    u16 outc_pin_address {}; // For PSC2
    u8 outc_pin_bit {};
    u16 outd_pin_address {}; // For PSC2
    u8 outd_pin_bit {};

    u8 prun_mask {0x01U};
    u8 mode_mask {0x18U};
    u8 clksel_mask {0x02U};
    u8 ppre_mask {0xC0U};
    u8 ec_flag_mask {0x01U};
    u8 capt_flag_mask {0x08U};
    u8 pccyc_mask {0x02U};
    u8 poena_mask {0x01U};
    u8 poenb_mask {0x04U};
    u8 poenc_mask {0x02U};
    u8 poend_mask {0x08U};
    u8 paoca_mask {0x08U};
    u8 paocb_mask {0x10U};
    u8 pbfm_mask {0x20U};
    u16 pllcsr_address {};
    u16 blanking_duration {0U}; // Default blanking duration in cycles
    
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
};

struct LcdPin {
    u16 port_address {0U};
    u8 bit_index {0xFFU};
};

struct LcdDescriptor {
    u16 lcdcra_address {0U};
    u16 lcdcrb_address {0U};
    u16 lcdfrr_address {0U};
    u16 lcdccr_address {0U};
    u16 lcddr_base_address {0U};
    u8 lcddr_count {20U};
    u8 vector_index {0U};
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};
    
    std::array<LcdPin, 40> segment_pins {};
    std::array<LcdPin, 4> common_pins {};
};

struct VrefDescriptor {
    u16 ctrla_address {0x0U};
    u16 ctrlb_address {0x0U};
    u16 dac0ref_address {0x0U};
    bool is_tiny2 {false};  // True for tinyAVR 2-series AC0REFSEL table
    bool is_dx_ex {false};  // True for AVR Dx/Ex ADC0REF/DAC0REF/ACREF layout
};

struct ClkctrlDescriptor {
    u16 ctrla_address {0x0U};
    u16 ctrlb_address {0x0U};
    u16 mclklock_address {0x0U};
    u16 mclkstatus_address {0x0U};
    u16 osc20mctrla_address {0x0U};
    u16 osc20mcalib_address {0x0U};
    u16 osc32kctrla_address {0x0U};
    u16 xosc32kctrla_address {0x0U};
    u16 xoschfctrla_address {0x0U};
    u16 mclkctrlc_address {0x0U};
    u16 mclkintctrl_address {0x0U};
    u16 mclkintflags_address {0x0U};
    u16 mclktimebase_address {0x0U};
    u16 oschfstatus_address {0x0U};
    u16 usbpllstatus_address {0x0U};
    u16 pllctrla_address {0x0U};
    u16 oschfctrla_address {0x0U};
    u16 oschftune_address {0x0U};
    bool is_dx_ex {false};
};

struct SlpctrlDescriptor {
    u16 ctrla_address {0x0U};
};

struct RstctrlDescriptor {
    u16 rstfr_address {0x0U};
    u16 swrr_address  {0x0U};
};

struct SyscfgDescriptor {
    u16 revid_address {0x0U};
};

struct BodDescriptor {
    u16 ctrla_address {0x0U};
    u16 ctrlb_address {0x0U};
    u16 vlmctrla_address {0x0U};
    u16 intctrl_address {0x0U};
    u16 intflags_address {0x0U};
    u16 status_address {0x0U};
    
    u8 vlm_vector_index {0U};
};

struct MvioDescriptor {
    u16 intctrl_address {0x0U};
    u16 intflags_address {0x0U};
    u16 status_address {0x0U};
    u8 vector_index {0U};
};


struct Timer16Descriptor {
    u16 tcnt_address {};
    u16 ocra_address {};
    u16 ocrb_address {};
    u16 ocrc_address {};
    u16 icr_address {};
    u16 tifr_address {};
    u16 timsk_address {};
    u16 etifr_address {};
    u16 etimsk_address {};
    u8 etifr_ocfc_mask {};
    u16 tccra_address {};
    u16 tccrb_address {};
    u16 tccrc_address {};
    u16 tccrd_address {};
    u16 tccre_address {};
    u16 tc1h_address {};
    u16 ocrd_address {};
    u16 dt1_address {};
    u8 tccra_reset {0x00U};
    u8 tccrb_reset {0x00U};
    u8 tccrc_reset {0x00U};
    u8 tccrd_reset {0x00U};
    u8 tccre_reset {0x00U};
    u8 timer_index {1U};
    u8 capture_vector_index {};
    u8 compare_a_vector_index {};
    u8 compare_b_vector_index {};
    u8 compare_c_vector_index {};
    u8 compare_d_vector_index {};
    u8 overflow_vector_index {};
    u16 ocra_pin_address {};
    u8 ocra_pin_bit {};
    u16 ocrb_pin_address {};
    u8 ocrb_pin_bit {};
    u16 ocrc_pin_address {};
    u8 ocrc_pin_bit {};
    u16 ocrd_pin_address {};
    u8 ocrd_pin_bit {};
    u16 icp_pin_address {};
    u8 icp_pin_bit {};
    u16 t_pin_address {};
    u8 t_pin_bit {};
    u8 wgm10_mask {0x03U};
    u8 wgm12_mask {0x18U};
    u8 cs_mask {0x07U};
    u8 ices_mask {0x40U};
    u8 icnc_mask {0x80U};
    u8 capture_enable_mask {0x20U};
    u8 compare_a_enable_mask {0x02U};
    u8 compare_b_enable_mask {0x04U};
    u8 compare_c_enable_mask {0x08U};
    u8 overflow_enable_mask {0x01U};
    u8 foca_mask {0x80U}; // bit 7 of TCCRC
    u8 focb_mask {0x40U}; // bit 6 of TCCRC
    u8 focc_mask {0x20U}; // bit 5 of TCCRC
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};

    // ADC Triggering
    AdcAutoTriggerSource compare_a_trigger_source {AdcAutoTriggerSource::none};
    AdcAutoTriggerSource compare_b_trigger_source {AdcAutoTriggerSource::none};
    AdcAutoTriggerSource compare_c_trigger_source {AdcAutoTriggerSource::none};
    AdcAutoTriggerSource compare_d_trigger_source {AdcAutoTriggerSource::none};
    AdcAutoTriggerSource overflow_trigger_source {AdcAutoTriggerSource::none};
    AdcAutoTriggerSource capture_trigger_source {AdcAutoTriggerSource::none};
    bool is_8bit_timer1 {false};
};

struct Timer10Descriptor {
    u16 tcnt_address {};
    u16 tc4h_address {};
    u16 ocra_address {};
    u16 ocrb_address {};
    u16 ocrc_address {};
    u16 ocrd_address {};
    u16 ocra_pin_address {0U};
    u8 ocra_pin_bit {0xFFU};
    u16 ocra_neg_pin_address {0U};
    u8 ocra_neg_pin_bit {0xFFU};
    u16 ocrb_pin_address {0U};
    u8 ocrb_pin_bit {0xFFU};
    u16 ocrb_neg_pin_address {0U};
    u8 ocrb_neg_pin_bit {0xFFU};
    u16 ocrd_pin_address {0U};
    u8 ocrd_pin_bit {0xFFU};
    u16 ocrd_neg_pin_address {0U};
    u8 ocrd_neg_pin_bit {0xFFU};
    u16 tccra_address {};
    u16 tccrb_address {};
    u16 tccrc_address {};
    u16 tccrd_address {};
    u16 tccre_address {};
    u16 dt4_address {};
    u8 cs_mask {0x0FU};
    u16 pllcsr_address {};
    u16 pllfrq_address {0U};
    u16 timsk_address {};
    u16 tifr_address {};
    u8 tccra_reset {};
    u8 tccrb_reset {};
    u8 tccrc_reset {};
    u8 tccrd_reset {};
    u8 tccre_reset {};
    u8 compare_a_vector_index {};
    u8 compare_b_vector_index {};
    u8 compare_d_vector_index {};
    u8 overflow_vector_index {};
    u16 pr_address {0U};
    u8 pr_bit {0xFFU};

    // ADC Triggering
    AdcAutoTriggerSource compare_a_trigger_source {AdcAutoTriggerSource::none};
    AdcAutoTriggerSource compare_b_trigger_source {AdcAutoTriggerSource::none};
    AdcAutoTriggerSource compare_d_trigger_source {AdcAutoTriggerSource::none};
    AdcAutoTriggerSource overflow_trigger_source {AdcAutoTriggerSource::none};
};

struct PortDescriptor {
    std::string_view name {};
    u16 pin_address {};
    u16 ddr_address {};
    u16 port_address {};
    
    // Mega-0 extensions
    u16 dirset_address {0x0U};
    u16 dirclr_address {0x0U};
    u16 dirtgl_address {0x0U};
    u16 outset_address {0x0U};
    u16 outclr_address {0x0U};
    u16 outtgl_address {0x0U};
    u16 pin_ctrl_base {0x0U};
    u16 intflags_address {0x0U};
    u16 vport_base {0xFFFFU};
    u8 vector_index {0xFFU};
    u16 remap_address {0x0U};
};


struct DeviceDescriptor {
    std::string_view name {};
    u32 flash_words {};
    u16 sram_bytes {};
    u16 sram_start {0U};
    u16 eeprom_bytes {};
    u8 interrupt_vector_count {};
    u8 interrupt_vector_size {2U};
    u16 flash_page_size {0x80U};
    AddressRange register_file_range {0x0000, 0x001F};
    AddressRange io_range {0x0020, 0x005F};
    AddressRange extended_io_range {0x0060, 0x00FF};

    // Unified Memory Map Support (AVR8X / megaAVR-0)
    MappedMemoryDescriptor mapped_flash {};
    MappedMemoryDescriptor mapped_eeprom {};
    MappedMemoryDescriptor mapped_fuses {};
    MappedMemoryDescriptor mapped_signatures {};
    MappedMemoryDescriptor mapped_user_signatures {};
    u16 spl_address {0x005DU};
    u16 sph_address {0x005EU};
    u16 sreg_address {0x005FU};
    u16 rampz_address {};
    u16 eind_address {};
    u16 spmcsr_address {};
    u8 sigrd_mask {};
    u8 blbset_mask {};
    u8 spmen_mask {};
    u16 prr_address {};
    u16 prr0_address {};
    u16 prr1_address {};
    u16 smcr_address {};
    u16 mcusr_address {};
    u16 mcucr_address {};
    u16 clkpr_address {};
    u16 osccal_address {};
    u16 ccp_address {0U};
    bool is_avr8l {false};  // True for ATtiny4/5/9/10/20/40/102/104 (1-word LDS/STS at 0xA000..0xAFFF)
    u16 pllcsr_address {};
    u16 xmcra_address {};
    u16 xmcrb_address {};
    XmemDescriptor xmem {};
    u8 pradc_bit {0xFFU};
    u8 prusart0_bit {0xFFU};
    u8 prspi_bit {0xFFU};
    u8 prtwi_bit {0xFFU};
    u8 prtimer0_bit {0xFFU};
    u8 prtimer1_bit {0xFFU};
    u8 prtimer2_bit {0xFFU};
    u8 smcr_sm_mask {0x0EU};
    u8 smcr_se_mask {0x01U};
    u8 mcucr_pud_mask {0x10U}; // Default for ATmega328P (bit 4)
    u32 flash_rww_end_word {};
    u32 boot_start_address {};
    u32 app_start_address {};
    u32 app_data_start_address {};
    u8 spl_reset {0x00U};
    u8 sph_reset {0x00U};
    u8 sreg_reset {0x00U};
    u64 cpu_frequency_hz {16'000'000U};
    bool internal_rc_active {false};
 
    // Peripheral Arrays
    u8 adc_count {0U};
    std::array<AdcDescriptor, 4> adcs {};

    u8 adc8x_count {0U};
    std::array<Adc8xDescriptor, 2> adcs8x {};

    u8 adc10b_count {0U};
    std::array<Adc10bDescriptor, 2> adcs10b {};

    u8 adcea_count {0U};
    std::array<AdcEaDescriptor, 1> adceas {};

    u8 adc_xmega_count {0U};
    std::array<XmegaAdcDescriptor, 2> adcs_xmega {};

    u8 ac_count {0U};
    std::array<AnalogComparatorDescriptor, 4> acs {};

    u8 ac8x_count {0U};
    std::array<Ac8xDescriptor, 4> acs8x {};

    u8 ac_xmega_count {0U};
    std::array<XmegaAcDescriptor, 2> acs_xmega {};

    u8 timer8_count {0U};
    std::array<Timer8Descriptor, 8> timers8 {};

    u8 timer16_count {0U};
    std::array<Timer16Descriptor, 8> timers16 {};

    u8 timer10_count {0U};
    std::array<Timer10Descriptor, 4> timers10 {};

    u8 tca_count {0U};
    std::array<TcaDescriptor, 4> timers_tca {};

    u8 tcb_count {0U};
    std::array<TcbDescriptor, 8> timers_tcb {};

    u8 tcd_count {0U};
    std::array<TcdDescriptor, 1> timers_tcd {};

    u8 tce_count {0U};
    std::array<TceDescriptor, 4> timers_tce {};

    u8 tc_count {0U};
    std::array<TcDescriptor, 12> timers_tc {};

    u8 awex_count {0U};
    std::array<AwexDescriptor, 4> awexs {};

    u8 wex_count {0U};
    std::array<WexDescriptor, 1> wexs {};

    u8 hires_count {0U};
    std::array<HiresDescriptor, 4> hires {};

    SigRowDescriptor sigrow { .base_address = 0U, .size = 0U };
    UserRowDescriptor userrow { .base_address = 0U, .size = 0U };

    u8 rtc_count {0U};
    std::array<RtcDescriptor, 1> timers_rtc {};

    EvsysDescriptor evsys {};

    CclDescriptor ccl {};
    PortMuxDescriptor portmux {};
    
    VrefDescriptor vref {};
    ClkctrlDescriptor clkctrl {};
    SlpctrlDescriptor slpctrl {};
    RstctrlDescriptor rstctrl {};
    SyscfgDescriptor syscfg {};
    BodDescriptor bod {};
    MvioDescriptor mvio {};

    u8 ext_interrupt_count {0U};
    std::array<ExtInterruptDescriptor, 16> ext_interrupts {};

    u8 uart_count {0U};
    std::array<UartDescriptor, 8> uarts {};

    u8 uart8x_count {0U};
    std::array<Uart8xDescriptor, 8> uarts8x {};

    u8 nvm_ctrl_count {0U};
    std::array<NvmCtrlDescriptor, 1> nvm_ctrls {};

    u8 cpu_int_count {0U};
    std::array<CpuIntDescriptor, 1> cpu_ints {};

    u8 pcint_count {0U};
    std::array<PinChangeInterruptDescriptor, 8> pcints {};

    u8 spi_count {0U};
    std::array<SpiDescriptor, 4> spis {};

    u8 spi8x_count {0U};
    std::array<Spi8xDescriptor, 4> spis8x {};

    u8 twi_count {0U};
    std::array<TwiDescriptor, 4> twis {};

    u8 usi_count {0U};
    std::array<UsiDescriptor, 1> usis {};

    u8 twi8x_count {0U};
    std::array<Twi8xDescriptor, 4> twis8x {};

    u8 eeprom_count {0U};
    std::array<EepromDescriptor, 4> eeproms {};

    u8 wdt_count {0U};
    std::array<WdtDescriptor, 4> wdts {};

    u8 wdt8x_count {0U};
    std::array<Wdt8xDescriptor, 1> wdts8x {};

    u8 crc8x_count {0U};
    std::array<Crc8xDescriptor, 1> crcs8x {};

    u8 can_count {0U};
    std::array<CanDescriptor, 2> cans {};
    
    u8 usb_count {0U};
    std::array<UsbDescriptor, 1> usbs {};
    u8 usb8x_count {0U};
    std::array<Usb8xDescriptor, 1> usbs8x {};

    u8 lcd_count {0U};
    std::array<LcdDescriptor, 1> lcds {};

    u8 psc_count {};
    std::array<PscDescriptor, 3> pscs {};

    u8 eusart_count {};
    std::array<EusartDescriptor, 1> eusarts {};

    u8 dac_count {};
    std::array<DacDescriptor, 1> dacs {};
    u8 dac8x_count {0U};
    std::array<Dac8xDescriptor, 3> dacs8x {};

    u8 xmega_dac_count {0U};
    std::array<XmegaDacDescriptor, 2> xmega_dacs {};

    u8 ebi_count {0U};
    std::array<EbiDescriptor, 1> ebis {};

    u8 ircom_count {0U};
    std::array<IrcomDescriptor, 1> ircoms {};

    u8 amplifier_count {};
    std::array<AmplifierDescriptor, 3> amplifiers {};

    u8 dma_count {0U};
    std::array<DmaDescriptor, 1> dmas {};

    u8 zcd_count {0U};
    std::array<ZcdDescriptor, 4> zcds {};

    u8 opamp_count {0U};
    std::array<OpampDescriptor, 3> opamps {};

    u8 cfd_count {0U};
    std::array<CfdDescriptor, 1> cfds {};

    u8 ptc_count {0U};
    std::array<PtcDescriptor, 1> ptcs {};

    u8 lin_count {0U};
    std::array<LinDescriptor, 2> lins {};

    u16 fuse_address {0x0000U};
    u16 lockbit_address {0x0000U};
    u16 signature_address {0x0000U};

    std::array<u8, 3> signature { 0xFFU, 0xFFU, 0xFFU };
    std::array<u8, 16> fuses { 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU };
    u8 lockbit_reset {0xFFU};
    double operating_voltage_v {5.0};
    double vil_factor {0.3};
    double vih_factor {0.6};

    u8 port_count {0U};
    std::array<PortDescriptor, 16> ports {};

    [[nodiscard]] constexpr u8 pc_width_bytes() const noexcept {
        return (flash_words > 65536U) ? 3U : 2U;
    }

    [[nodiscard]] constexpr u16 data_end_address() const noexcept
    {
        if (sram_start != 0U) return static_cast<u16>(sram_start + sram_bytes - 1U);
        return static_cast<u16>(extended_io_range.end + sram_bytes);
    }

    [[nodiscard]] constexpr AddressRange sram_range() const noexcept
    {
        if (sram_start != 0U) return { sram_start, data_end_address() };
        return {
            static_cast<u16>(extended_io_range.end + 1U),
            data_end_address()
        };
    }
};

}  // namespace vioavr::core
