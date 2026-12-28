/**
 * @file pwm_self.h
 * @brief PWM3 driver for PIC18F27Q10 (RA3 Speaker) and GPIO motor gate (RB5).
 *        PWM3 uses Timer2 as time base. The vibration motor is plain GPIO,
 *        not a PWM module.
 */

#ifndef PWM_SELF_H
#define PWM_SELF_H

#include <xc.h>
#include <stdint.h>

/** Default PWM frequency in Hz */
#define PWM_SELF_DEFAULT_FREQ    1000

/**
 * Initialize PWM3 on RA3
 * @param freq_hz  Desired PWM frequency in Hz
 */
void PWM3_Self_Init(uint16_t freq_hz);

/**
 * Set PWM3 duty cycle
 * @param percent  Duty cycle in percent (0~100)
 */
void PWM3_Self_SetDuty(uint8_t percent);

/** Enable PWM3 output on RA3 */
void PWM3_Self_Start(void);

/** Disable PWM3 output, drive RA3 low */
void PWM3_Self_Stop(void);

/**
 * Configure RB5 as a digital GPIO output for the vibration motor and force
 * it low first, so Q4 is off from the earliest instruction after reset.
 * No CCP/PPS mapping — the motor is switched by the latch alone.
 */
void Motor_Init(void);

/** Drive RB5 high (Q4 on, motor powered). */
void Motor_On(void);

/** Drive RB5 low (Q4 off, motor free). */
void Motor_Off(void);

#endif /* PWM_SELF_H */
