/**
 * @file encoder_self.h
 * @brief Rotary encoder driver (RB6=Phase A, RB7=Phase B)
 */

#ifndef ENCODER_SELF_H
#define ENCODER_SELF_H

#include <xc.h>
#include <stdint.h>

/** Configure RB6/RB7 as digital inputs with pull-ups */
void Encoder_Self_Init(void);

/** Read encoder and update position — call from TMR0 ISR */
void Encoder_Self_Scan(void);

/** Get current encoder position (signed) */
int16_t Encoder_Self_GetPos(void);

#endif /* ENCODER_SELF_H */
