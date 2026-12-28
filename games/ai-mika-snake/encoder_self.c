/**
 * @file encoder_self.c
 * @brief Rotary encoder on RB6 (A) / RB7 (B)
 *        Standard quadrature lookup table — 4 edges per detent
 */

#include "encoder_self.h"

#define ENC_A   PORTBbits.RB6
#define ENC_B   PORTBbits.RB7

static int16_t encoder_pos  = 0;
static uint8_t encoder_prev = 0;

static const int8_t enc_table[16] = {
     0, -1, +1,  0,
    +1,  0,  0, -1,
    -1,  0,  0, +1,
     0, +1, -1,  0
};

void Encoder_Self_Init(void)
{
    ANSELBbits.ANSELB6 = 0;
    TRISBbits.TRISB6   = 1;
    WPUBbits.WPUB6     = 1;

    ANSELBbits.ANSELB7 = 0;
    TRISBbits.TRISB7   = 1;
    WPUBbits.WPUB7     = 1;

    encoder_prev = (uint8_t)((ENC_A << 1) | ENC_B);
    encoder_pos  = 0;
}

void Encoder_Self_Scan(void)
{
    uint8_t curr = (uint8_t)((ENC_A << 1) | ENC_B);
    uint8_t idx  = (uint8_t)((encoder_prev << 2) | curr);

    encoder_pos += enc_table[idx];
    encoder_prev = curr;
}

int16_t Encoder_Self_GetPos(void)
{
    return encoder_pos;
}
