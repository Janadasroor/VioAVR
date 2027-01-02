#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

/*
 * Bell 202 AFSK / FSK Modem Transmitter (ATmega328P @ 16 MHz)
 *
 * - Continuous-Phase DDS (CPFSK) @ f_s = 25.0 kHz (Timer1 CTC, OCR1A = 639)
 * - 16-bit phase accumulator:
 *     - Mark  (PD2 = 1): 1200 Hz -> phase_inc = 3146 (1200.10 Hz)
 *     - Space (PD2 = 0): 2200 Hz -> phase_inc = 5767 (2199.94 Hz)
 * - 6-bit sine LUT (0..63) output directly to R-2R ladder DAC on PB0..PB5 (do8..do13)
 */

#define SAMPLE_OCR1A    639U        /* 16 MHz / (1 * (639 + 1)) = 25.000 kHz */
#define MARK_INC        3146U       /* 1200 Hz * 65536 / 25000 */
#define SPACE_INC       5767U       /* 2200 Hz * 65536 / 25000 */

static const uint8_t sine6_lut[64] = {
    32, 35, 38, 41, 44, 47, 49, 52,
    54, 56, 58, 59, 61, 62, 62, 63,
    63, 63, 62, 62, 61, 59, 58, 56,
    54, 52, 49, 47, 44, 41, 38, 35,
    32, 28, 25, 22, 19, 16, 14, 11,
     9,  7,  5,  4,  2,  1,  1,  0,
     0,  0,  1,  1,  2,  4,  5,  7,
     9, 11, 14, 16, 19, 22, 25, 28
};

static void hw_init(void) {
    /* PB0..PB5 = 6-bit R-2R DAC output */
    DDRB |= 0x3FU;
    PORTB = (uint8_t)((PORTB & ~0x3FU) | 32U);

    /* PD2 = FSK data bit input (1 = Mark 1200 Hz, 0 = Space 2200 Hz) */
    DDRD &= ~(1 << PD2);

    /* Timer1 CTC Mode 4 (WGM12=1), prescaler 1 -> exact 25.0 kHz tick */
    OCR1A = SAMPLE_OCR1A;
    TCCR1A = 0U;
    TCCR1B = (1 << WGM12) | (1 << CS10);
}

int main(void) {
    uint16_t phase = 0U;

    hw_init();

    while (1) {
        /* Wait for exact 40 us DDS sample tick */
        if (TIFR1 & (1 << OCF1A)) {
            TIFR1 = (1 << OCF1A);

            uint16_t inc = (PIND & (1 << PD2)) ? MARK_INC : SPACE_INC;
            phase = (uint16_t)(phase + inc);

            uint8_t sample = sine6_lut[phase >> 10];
            PORTB = (uint8_t)((PORTB & ~0x3FU) | (sample & 0x3FU));
        }
    }

    return 0;
}
