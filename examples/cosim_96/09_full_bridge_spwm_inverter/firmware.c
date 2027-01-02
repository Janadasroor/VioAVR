#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <stdint.h>

/*
 * 24V DC -> 50Hz Full-Bridge Unipolar SPWM Inverter
 *
 * Timer1 Phase-Correct PWM (Mode 10: TOP = ICR1, prescaler = 1):
 *   f_PWM = F_CPU / (2 * 1 * ICR1) = 16,000,000 / 800 = 20 kHz (50 us period)
 *   Mid-scale (50% duty) = 200
 *   Fundamental = 50 Hz -> 400 PWM periods per sine cycle
 *   Modulation index m = 0.85 -> amplitude = 170 counts
 *
 * Outputs:
 *   PB1 (OC1A, do9)  = Leg A: OCR1A = 200 + s(n)
 *   PB2 (OC1B, do10) = Leg B: OCR1B = 200 - s(n)  (inverted / unipolar SPWM)
 */

#define PWM_TOP     400U
#define PWM_MID     200
#define LUT_SIZE    400U

static const int16_t sine_lut[LUT_SIZE] PROGMEM = {
       0,    3,    5,    8,   11,   13,   16,   19,   21,   24,   27,   29,   32,   34,   37,   40,
      42,   45,   47,   50,   53,   55,   58,   60,   63,   65,   68,   70,   72,   75,   77,   80,
      82,   84,   87,   89,   91,   93,   96,   98,  100,  102,  104,  106,  108,  110,  112,  114,
     116,  118,  120,  122,  124,  126,  128,  129,  131,  133,  134,  136,  138,  139,  141,  142,
     144,  145,  146,  148,  149,  150,  151,  153,  154,  155,  156,  157,  158,  159,  160,  161,
     162,  162,  163,  164,  165,  165,  166,  166,  167,  167,  168,  168,  169,  169,  169,  169,
     170,  170,  170,  170,  170,  170,  170,  170,  170,  169,  169,  169,  169,  168,  168,  167,
     167,  166,  166,  165,  165,  164,  163,  162,  162,  161,  160,  159,  158,  157,  156,  155,
     154,  153,  151,  150,  149,  148,  146,  145,  144,  142,  141,  139,  138,  136,  134,  133,
     131,  129,  128,  126,  124,  122,  120,  118,  116,  114,  112,  110,  108,  106,  104,  102,
     100,   98,   96,   93,   91,   89,   87,   84,   82,   80,   77,   75,   72,   70,   68,   65,
      63,   60,   58,   55,   53,   50,   47,   45,   42,   40,   37,   34,   32,   29,   27,   24,
      21,   19,   16,   13,   11,    8,    5,    3,    0,   -3,   -5,   -8,  -11,  -13,  -16,  -19,
     -21,  -24,  -27,  -29,  -32,  -34,  -37,  -40,  -42,  -45,  -47,  -50,  -53,  -55,  -58,  -60,
     -63,  -65,  -68,  -70,  -72,  -75,  -77,  -80,  -82,  -84,  -87,  -89,  -91,  -93,  -96,  -98,
    -100, -102, -104, -106, -108, -110, -112, -114, -116, -118, -120, -122, -124, -126, -128, -129,
    -131, -133, -134, -136, -138, -139, -141, -142, -144, -145, -146, -148, -149, -150, -151, -153,
    -154, -155, -156, -157, -158, -159, -160, -161, -162, -162, -163, -164, -165, -165, -166, -166,
    -167, -167, -168, -168, -169, -169, -169, -169, -170, -170, -170, -170, -170, -170, -170, -170,
    -170, -169, -169, -169, -169, -168, -168, -167, -167, -166, -166, -165, -165, -164, -163, -162,
    -162, -161, -160, -159, -158, -157, -156, -155, -154, -153, -151, -150, -149, -148, -146, -145,
    -144, -142, -141, -139, -138, -136, -134, -133, -131, -129, -128, -126, -124, -122, -120, -118,
    -116, -114, -112, -110, -108, -106, -104, -102, -100,  -98,  -96,  -93,  -91,  -89,  -87,  -84,
     -82,  -80,  -77,  -75,  -72,  -70,  -68,  -65,  -63,  -60,  -58,  -55,  -53,  -50,  -47,  -45,
     -42,  -40,  -37,  -34,  -32,  -29,  -27,  -24,  -21,  -19,  -16,  -13,  -11,   -8,   -5,   -3
};

static volatile uint16_t lut_idx = 0U;

ISR(TIMER1_OVF_vect)
{
    uint16_t idx = lut_idx;
    int16_t s = (int16_t)pgm_read_word(&sine_lut[idx]);

    OCR1A = (uint16_t)(PWM_MID + s);
    OCR1B = (uint16_t)(PWM_MID - s);

    idx++;
    if (idx >= LUT_SIZE) {
        idx = 0U;
    }
    lut_idx = idx;
}

int main(void)
{
    /* Configure PB1 (OC1A) and PB2 (OC1B) as outputs */
    DDRB |= (1U << PB1) | (1U << PB2);

    /* Stop Timer1 while configuring */
    TCCR1A = 0U;
    TCCR1B = 0U;

    /* Set TOP = 400 -> 20 kHz phase-correct PWM at 16 MHz */
    ICR1 = PWM_TOP;
    OCR1A = (uint16_t)PWM_MID;
    OCR1B = (uint16_t)PWM_MID;
    TCNT1 = 0U;

    /* Enable Timer1 overflow interrupt (fires at BOTTOM = 20 kHz) */
    TIMSK1 = (1U << TOIE1);

    /*
     * Mode 10: Phase Correct PWM, TOP = ICR1 (WGM13=1, WGM12=0, WGM11=1, WGM10=0)
     * Non-inverting on both OC1A and OC1B (COM1A1=1, COM1B1=1)
     * Complementary sine modulation (OCR1A=200+s, OCR1B=200-s) yields
     * 3-level unipolar SPWM (+24V, 0V, -24V) at 40 kHz effective ripple.
     */
    TCCR1A = (1U << COM1A1) | (1U << COM1B1) | (1U << WGM11);
    TCCR1B = (1U << WGM13) | (1U << CS10);

    sei();

    for (;;) {
        /* All SPWM updates handled in TIMER1_OVF ISR */
    }
}
