/*
 * Phase 2 Closed-Loop DAB Controller Firmware for VioAVR (ATmega328P @ 16 MHz)
 *
 * Tuned deterministic cycle-counted 20.00 kHz SPS switching:
 *   f_sw      = ~20.00 kHz (T = ~50.0 us, 30 full cycles in 1.5 ms)
 *   Duty      = ~0.49      (24.5 us ON, ~0.5 us dead-time on PB0/PB1)
 *   Phase d   = [0, 0.05]  -> nominal dt ~1.50 us (d ~0.030)
 *
 * Non-blocking pipelined ADC0 (v_out / 100) and ADC1 (i_out / 20) with
 * division-free Q-format dual-loop PI matching PLECS gains at Ts = 50 us.
 */

#define F_CPU 16000000UL
#include <avr/io.h>
#include <stdint.h>

#define DEAD_TICKS     8u
#define MAX_SHIFT      40u
#define VOUT_REF_ADC   819    /* 400 V @ 1:100 divider, 5.0 V ref */

static inline void delay_4cyc(uint16_t count) {
    if (count == 0) return;
    __asm__ __volatile__ (
        "1: sbiw %0, 1\n\t"
        "   brne 1b\n\t"
        : "+w" (count)
    );
}

static inline void adc_init(void) {
    ADMUX = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2);
}

static inline void adc_start(uint8_t ch) {
    ADMUX = (1 << REFS0) | (ch & 0x07);
    ADCSRA |= (1 << ADSC);
}

int main(void) {
    DDRB = (1 << PB0) | (1 << PB1) | (1 << PB2) | (1 << PB3) | (1 << PB4);
    PORTB = 0;

    adc_init();
    adc_start(0);

    int32_t int_v_q8  = 10000L << 8;
    int32_t int_i_q16 = 24L << 16;

    uint8_t shift = 24;        /* d = 0.0300 -> 1.50 us nominal */
    uint8_t next_shift = 24;
    uint16_t adc_v = VOUT_REF_ADC;
    uint16_t adc_i = 102;
    uint8_t hb = 0;

    for (;;) {
        uint8_t pb_base = hb ? (1 << PB4) : 0;
        uint8_t sh4 = (uint8_t)(shift >> 2);       /* 0..10 (shift=24 -> sh4=6) */
        uint8_t pad_off = (uint8_t)(10u - sh4);

        /* --- POSITIVE HALF-CYCLE (~25.0 us) --- */
        /* t = 0: Primary A ON; transition Secondary B -> Secondary A at ~1.5 us */
        PORTB = pb_base | (1 << PB0) | (1 << PB3);
        delay_4cyc(sh4 > 5 ? (uint16_t)(sh4 - 5) : 0);
        PORTB = pb_base | (1 << PB0);
        PORTB = pb_base | (1 << PB0) | (1 << PB2);

        /* +Half idle: harvest ADC0 (non-blocking) + outer voltage PI */
        if (!(ADCSRA & (1 << ADSC))) {
            adc_v = ADC;
            adc_start(1);
        }
        int16_t e_v = (int16_t)VOUT_REF_ADC - (int16_t)adc_v;
        int32_t p_v_mA = ((int32_t)e_v << 8) + ((int32_t)e_v << 7) + ((int32_t)e_v << 3);
        int_v_q8 += ((int32_t)e_v << 6) + ((int32_t)e_v << 5);
        if (int_v_q8 < 0) int_v_q8 = 0;
        if (int_v_q8 > (75000L << 8)) int_v_q8 = (75000L << 8);
        int32_t i_ref_mA = p_v_mA + (int_v_q8 >> 8);
        if (i_ref_mA < 0) i_ref_mA = 0;
        if (i_ref_mA > 75000L) i_ref_mA = 75000L;

        /* Trim to ~25.0 us half-cycle */
        delay_4cyc(pad_off);
        __builtin_avr_delay_cycles(148);

        /* Primary A OFF, 0.5 us dead-time on PB0/PB1 */
        PORTB = pb_base | (1 << PB2);
        delay_4cyc(sh4 > 5 ? (uint16_t)(sh4 - 5) : 0);
        PORTB = pb_base;
        __builtin_avr_delay_cycles(DEAD_TICKS);

        /* --- NEGATIVE HALF-CYCLE (~25.0 us) --- */
        PORTB = pb_base | (1 << PB1);
        delay_4cyc(sh4 > 5 ? (uint16_t)(sh4 - 5) : 0);
        PORTB = pb_base | (1 << PB1) | (1 << PB3);

        /* -Half idle: harvest ADC1 (non-blocking) + inner current PI */
        if (!(ADCSRA & (1 << ADSC))) {
            adc_i = ADC;
            adc_start(0);
        }
        int32_t i_meas_mA = ((int32_t)adc_i << 6) + ((int32_t)adc_i << 5) + ((int32_t)adc_i << 1);
        int32_t e_i_mA = i_ref_mA - i_meas_mA;
        int32_t p_i_q16 = (e_i_mA << 5) + (e_i_mA << 4) + (e_i_mA << 2);
        int_i_q16 += e_i_mA + (e_i_mA >> 2);
        if (int_i_q16 < 0) int_i_q16 = 0;
        if (int_i_q16 > (40L << 16)) int_i_q16 = (40L << 16);
        int32_t ns_q16 = p_i_q16 + int_i_q16;
        if (ns_q16 < 0) ns_q16 = 0;
        if (ns_q16 > (40L << 16)) ns_q16 = (40L << 16);
        next_shift = (uint8_t)((ns_q16 + 32768L) >> 16);
        if (next_shift > MAX_SHIFT) next_shift = MAX_SHIFT;

        delay_4cyc(pad_off);
        __builtin_avr_delay_cycles(148);

        /* Primary B OFF, 0.5 us dead-time on PB0/PB1 (keep Secondary B ON into wrap) */
        PORTB = pb_base | (1 << PB3);
        __builtin_avr_delay_cycles(DEAD_TICKS);

        shift = next_shift;
        hb ^= 1;
    }
}
