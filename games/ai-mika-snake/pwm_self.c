/**
 * @file pwm_self.c
 * @brief PWM3 driver for PIC18F27Q10 (RA3 Speaker) and GPIO motor gate (RB5).
 *        Timer2 time base: FOSC=64MHz, TMR2 clk = FOSC/4 = 16MHz
 *        PWM freq = 16MHz / (T2CKPS * (T2PR+1) * T2OUTPS)
 *        Vibration motor on RB5 is driven by GPIO, not CCP1.
 */

#include "pwm_self.h"

/* RA3PPS value for the PWM3 output. PIC18F27Q10 PPS output table: PWM3 = 0x07
 * and 0x0B = EUSART2 (TX/CK) — this file used 0x0B, so PWM3 never reached RA3
 * and the speaker was fed a flat line. */
#define RA3PPS_PWM3     0x07

void PWM3_Self_Init(uint16_t freq_hz)
{
    uint16_t period;
    uint8_t  prescaler_bits;

    /* Timer2 clock source: FOSC/4 = 16 MHz */
    T2CLKCON = 0x01;   /* TCS = FOSC/4 */

    /* HLT mode: software control */
    T2HLT = 0x00;
    T2RST = 0x00;

    /* Pick the smallest prescaler whose period still fits in T2PR. With a
     * 16 MHz time base 1:1 only reaches down to 62.5 kHz, so anything in the
     * audio range needs 1:16 or 1:128 — selecting on freq_hz alone (as this
     * used to) put a 1 kHz request at 62.5 kHz. */
    if (16000000UL <= 256UL * (uint32_t)freq_hz) {
        prescaler_bits = 0x00;   /* 1:1   */
        period = (uint16_t)(16000000UL / freq_hz) - 1;
    } else if (16000000UL <= 256UL * 16UL * (uint32_t)freq_hz) {
        prescaler_bits = 0x40;   /* 1:16  */
        period = (uint16_t)(16000000UL / (16UL * (uint32_t)freq_hz)) - 1;
    } else {
        prescaler_bits = 0x70;   /* 1:128 (T2CKPS<2:0> sits in T2CON<6:4>:
                                  * the old 0x60 value was 1:64, and its comment
                                  * claiming 1:128 made the period math disagree
                                  * with the real clock by 2x) */
        period = (uint16_t)(16000000UL / (128UL * (uint32_t)freq_hz)) - 1;
    }
    if (period > 255) period = 255;

    /* Set PWM period */
    T2PR = (uint8_t)period;

    /* T2CON: prescaler + postscaler 1:1, TMR2 OFF */
    T2CON = prescaler_bits;

    /* PWM3 time base = Timer2. CCPTMRS resets to 0x55 (every TSEL field = 01)
     * and MCC's PWM3 driver for this device writes 1 here, so 1 is Timer2 —
     * writing 0 selects a timer that nothing starts, which leaves the output
     * static no matter what the period and duty registers say. */
    CCPTMRSbits.P3TSEL = 0x1;

    /* PWM3CON: module OFF, active-high output */
    PWM3CON = 0x00;

    /* Default 5% duty cycle (light acoustic output) */
    PWM3_Self_SetDuty(5);

    /* Configure RA3 as digital output, analog OFF */
    ANSELA3 = 0;
    TRISA3  = 0;
    LATA3   = 0;

    /* Map PWM3 to RA3 via PPS */
    RA3PPS = RA3PPS_PWM3;
}

void PWM3_Self_SetDuty(uint8_t percent)
{
    uint16_t d;

    if (percent > 100) percent = 100;

    /* The output is cleared when TMR2 equals PWMxDC<9:2>, so the 10-bit duty
     * value is four times a number of TMR2 ticks. Datasheet: a value >= T2PR
     * leaves the output high for the whole period (100% duty), which is why
     * the duty has to be scaled by the period and not by 1024 — asking for
     * 50% of a 62-tick period as 512 kept the pin permanently high. */
    d = (uint16_t)(((uint32_t)percent * ((uint32_t)T2PR + 1UL) * 4UL) / 100UL);
    if (d > 1023) d = 1023;

    /* PWM3DCH = upper 8 bits, PWM3DCL bits 7:6 = lower 2 bits */
    PWM3DCH = (uint8_t)((d & 0x03FCu) >> 2);
    PWM3DCL = (uint8_t)((d & 0x0003u) << 6);
}

void PWM3_Self_Start(void)
{
    /* Enable PWM3 module */
    PWM3CONbits.PWM3EN = 1;

    /* Start Timer2 */
    T2CONbits.TMR2ON = 1;
}

void PWM3_Self_Stop(void)
{
    /* Disable PWM3 */
    PWM3CONbits.PWM3EN = 0;

    /* Stop Timer2 */
    T2CONbits.TMR2ON = 0;

    /* Disconnect PWM from pin, drive RA3 low */
    RA3PPS = 0x00;
    LATA3  = 0;
}

/* Vibration motor on RB5 is a plain GPIO gate into Q4 (low-side NPN).
 * No CCP/PPS: keep RB5PPS disconnected so the latch is the only source. */

void Motor_Init(void)
{
    /* Latch low while still an input, then make it a digital output. */
    LATBbits.LATB5     = 0;
    ANSELBbits.ANSELB5 = 0;
    TRISBbits.TRISB5   = 0;
    RB5PPS             = 0x00;
}

void Motor_On(void)
{
    LATBbits.LATB5 = 1;
}

void Motor_Off(void)
{
    LATBbits.LATB5 = 0;
}
