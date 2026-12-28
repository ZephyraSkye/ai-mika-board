/**
 * @file delay.h
 * @brief Delay helpers
 *
 * _XTAL_FREQ is defined here because the compiler's own __delay_ms() and
 * __delay_us() derive their cycle counts from it. RSTOSC = HFINTOSC_64MHZ in
 * main.c, so 64 MHz is the real base, and only the __delay_* builtins are exact
 * against it — the delay_ms() below is a hand-calibrated loop.
 */
#ifndef DELAY_H
#define DELAY_H

#include <xc.h>

#define _XTAL_FREQ 64000000

void delay_ms(unsigned int ms);

#endif
