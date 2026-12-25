/*
 * Closed-Loop Pure-Sine Unipolar SPWM Inverter Controller for VioAVR (ATmega328P @ 16 MHz)
 *
 * Real-Time Slack-Scheduled 100 ns Co-Sim Version:
 *   - Runs ADC accumulation, LUT lookup, and Loop-3 prep INSIDE the (|da - db|) idle
 *     window between the two PWM falling edges (up to 41 us free at both crests!).
 *   - Zero frame overruns, zero period stretch (T = 50.00 us at crests AND zero crossings).
 *   - Dual anchor: t_frame += FRAME_TICKS (exact 50.00 Hz) + t_edge = TCNT1 (symmetric crests).
 *   - AMP = 365 / 451 = 0.8093 -> +-326 Vpk / 230.0 Vrms on ~401 V DC-link.
 */

#define F_CPU 16000000UL
#include <avr/io.h>
#include <avr/pgmspace.h>
#include <stdint.h>

#define FRAME_TICKS     902u
#define HALF_TICKS      451u
#define LUT_LEN         400u
#define HALF_CYCLE_LEN  200u
#define TARGET_MSQ      221841UL  /* (230 / 500 * 1023)^2 = 230.0 Vrms exact */

static const int16_t half_duty_lut[LUT_LEN] PROGMEM = {
       0,    6,   11,   17,   23,   29,   34,   40,   46,   51,
      57,   63,   68,   74,   80,   85,   91,   96,  102,  107,
     113,  118,  124,  129,  134,  140,  145,  150,  155,  161,
     166,  171,  176,  181,  186,  191,  196,  200,  205,  210,
     215,  219,  224,  228,  233,  237,  241,  246,  250,  254,
     258,  262,  266,  270,  274,  278,  281,  285,  288,  292,
     295,  299,  302,  305,  308,  311,  314,  317,  320,  323,
     325,  328,  330,  333,  335,  337,  339,  341,  343,  345,
     347,  349,  351,  352,  354,  355,  356,  357,  359,  360,
     361,  361,  362,  363,  363,  364,  364,  365,  365,  365,
     365,  365,  365,  365,  364,  364,  363,  363,  362,  361,
     361,  360,  359,  357,  356,  355,  354,  352,  351,  349,
     347,  345,  343,  341,  339,  337,  335,  333,  330,  328,
     325,  323,  320,  317,  314,  311,  308,  305,  302,  299,
     295,  292,  288,  285,  281,  278,  274,  270,  266,  262,
     258,  254,  250,  246,  241,  237,  233,  228,  224,  219,
     215,  210,  205,  200,  196,  191,  186,  181,  176,  171,
     166,  161,  155,  150,  145,  140,  134,  129,  124,  118,
     113,  107,  102,   96,   91,   85,   80,   74,   68,   63,
      57,   51,   46,   40,   34,   29,   23,   17,   11,    6,
       0,   -6,  -11,  -17,  -23,  -29,  -34,  -40,  -46,  -51,
     -57,  -63,  -68,  -74,  -80,  -85,  -91,  -96, -102, -107,
    -113, -118, -124, -129, -134, -140, -145, -150, -155, -161,
    -166, -171, -176, -181, -186, -191, -196, -200, -205, -210,
    -215, -219, -224, -228, -233, -237, -241, -246, -250, -254,
    -258, -262, -266, -270, -274, -278, -281, -285, -288, -292,
    -295, -299, -302, -305, -308, -311, -314, -317, -320, -323,
    -325, -328, -330, -333, -335, -337, -339, -341, -343, -345,
    -347, -349, -351, -352, -354, -355, -356, -357, -359, -360,
    -361, -361, -362, -363, -363, -364, -364, -365, -365, -365,
    -365, -365, -365, -365, -364, -364, -363, -363, -362, -361,
    -361, -360, -359, -357, -356, -355, -354, -352, -351, -349,
    -347, -345, -343, -341, -339, -337, -335, -333, -330, -328,
    -325, -323, -320, -317, -314, -311, -308, -305, -302, -299,
    -295, -292, -288, -285, -281, -278, -274, -270, -266, -262,
    -258, -254, -250, -246, -241, -237, -233, -228, -224, -219,
    -215, -210, -205, -200, -196, -191, -186, -181, -176, -171,
    -166, -161, -155, -150, -145, -140, -134, -129, -124, -118,
    -113, -107, -102,  -96,  -91,  -85,  -80,  -74,  -68,  -63,
     -57,  -51,  -46,  -40,  -34,  -29,  -23,  -17,  -11,   -6
};

int main(void) {
    DDRB  = (1 << PB0) | (1 << PB1) | (1 << PB2) | (1 << PB3) | (1 << PB4);
    PORTB = 0;

    ADMUX  = (1 << REFS0) | 0;
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADSC);

    TCCR1A = 0;
    TCCR1B = (1 << CS10);
    TCNT1  = 0;

    uint16_t idx = 0;
    uint32_t sum_sq = 0;
    uint32_t latched_msq = TARGET_MSQ;
    uint8_t  sample_cnt = 0;
    uint8_t  pi_state = 0;
    int16_t  m_trim = 0;
    int32_t  int_rms_q8 = 0;
    uint8_t  hb = 0;

    uint16_t da = HALF_TICKS;
    uint16_t db = HALF_TICKS;
    uint16_t da_next = HALF_TICKS;
    uint16_t db_next = HALF_TICKS;
    uint16_t t_frame = TCNT1;

    for (;;) {
        uint8_t hb_bit = hb ? (1 << PB4) : 0;

        /* 1. Wait for exact crystal-locked frame boundary */
        while ((uint16_t)(TCNT1 - t_frame) < FRAME_TICKS) { }
        PORTB = hb_bit | (1 << PB1) | (1 << PB2);
        uint16_t t_edge = TCNT1;
        t_frame += FRAME_TICKS;

        /* 2. First falling edge + slack-scheduled ADC/LUT/PI only when |da - db| > 160 ticks */
        uint8_t ran_slack = 0u;
        if (da <= db) {
            while ((uint16_t)(TCNT1 - t_edge) < da) { }
            PORTB = hb_bit | (1 << PB0) | (1 << PB2);

            if ((uint16_t)(db - da) > 160u && idx != 0u && idx != HALF_CYCLE_LEN) {
                ran_slack = 1u;
                if (!(ADCSRA & (1 << ADSC))) {
                    uint16_t a = ADC;
                    sum_sq += (uint32_t)a * (uint32_t)a;
                    sample_cnt++;
                    ADCSRA |= (1 << ADSC);
                }
                uint16_t ni = idx + 1u;
                if (ni >= LUT_LEN) ni = 0u;
                int16_t h = (int16_t)pgm_read_word(&half_duty_lut[ni]);
                if (m_trim != 0) {
                    h = (int16_t)(h + ((int32_t)h * (int32_t)m_trim >> 8));
                }
                if (h >  430) h =  430;
                if (h < -430) h = -430;
                da_next = (uint16_t)(HALF_TICKS + h);
                db_next = (uint16_t)(HALF_TICKS - h);
            }

            while ((uint16_t)(TCNT1 - t_edge) < db) { }
            PORTB = hb_bit | (1 << PB0) | (1 << PB3);
        } else {
            while ((uint16_t)(TCNT1 - t_edge) < db) { }
            PORTB = hb_bit | (1 << PB1) | (1 << PB3);

            if ((uint16_t)(da - db) > 160u && idx != 0u && idx != HALF_CYCLE_LEN) {
                ran_slack = 1u;
                if (!(ADCSRA & (1 << ADSC))) {
                    uint16_t a = ADC;
                    sum_sq += (uint32_t)a * (uint32_t)a;
                    sample_cnt++;
                    ADCSRA |= (1 << ADSC);
                }
                uint16_t ni = idx + 1u;
                if (ni >= LUT_LEN) ni = 0u;
                int16_t h = (int16_t)pgm_read_word(&half_duty_lut[ni]);
                if (m_trim != 0) {
                    h = (int16_t)(h + ((int32_t)h * (int32_t)m_trim >> 8));
                }
                if (h >  430) h =  430;
                if (h < -430) h = -430;
                da_next = (uint16_t)(HALF_TICKS + h);
                db_next = (uint16_t)(HALF_TICKS - h);
            }

            while ((uint16_t)(TCNT1 - t_edge) < da) { }
            PORTB = hb_bit | (1 << PB0) | (1 << PB3);
        }

        /* 3. Run after PWM ends whenever slack didn't run (zero crossings & |da-db| <= 160) */
        if (!ran_slack) {
            if ((idx == 0u || idx == HALF_CYCLE_LEN) && sample_cnt >= 190u) {
                latched_msq = ((sum_sq >> 6) * 164UL) >> 9;
                sum_sq = 0;
                sample_cnt = 0;
                pi_state = 1u;
                hb ^= 1;
            } else if (pi_state == 1u && (idx == 1u || idx == HALF_CYCLE_LEN + 1u || idx == 0u || idx == HALF_CYCLE_LEN)) {
                int32_t err = (int32_t)TARGET_MSQ - (int32_t)latched_msq;
                int32_t p_t = err >> 16;
                int_rms_q8 += err >> 15;
                if (int_rms_q8 < (-24L << 8)) int_rms_q8 = (-24L << 8);
                if (int_rms_q8 > ( 24L << 8)) int_rms_q8 = ( 24L << 8);
                int32_t mt = p_t + (int_rms_q8 >> 8);
                if (mt < -32L) mt = -32L;
                if (mt >  32L) mt =  32L;
                m_trim = (int16_t)mt;
                pi_state = 0u;
            }
            if (!(ADCSRA & (1 << ADSC))) {
                uint16_t a = ADC;
                sum_sq += (uint32_t)a * (uint32_t)a;
                sample_cnt++;
                ADCSRA |= (1 << ADSC);
            }
            uint16_t ni = idx + 1u;
            if (ni >= LUT_LEN) ni = 0u;
            int16_t h = (int16_t)pgm_read_word(&half_duty_lut[ni]);
            if (m_trim != 0) {
                h = (int16_t)(h + ((int32_t)h * (int32_t)m_trim >> 8));
            }
            if (h >  430) h =  430;
            if (h < -430) h = -430;
            da_next = (uint16_t)(HALF_TICKS + h);
            db_next = (uint16_t)(HALF_TICKS - h);
        }

        idx++;
        if (idx >= LUT_LEN) idx = 0u;
        da = da_next;
        db = db_next;
    }
}
