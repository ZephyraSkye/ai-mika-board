/**
 * @file keys_self.h
 * @brief Debounced keys scanned from the timer interrupt
 *
 * The scan runs inside the timer ISR, so key state is sampled no matter what
 * the main loop happens to be doing — a screen redraw, an EEPROM write or a
 * sensor conversion can no longer swallow a press. Confirmed presses are handed
 * to the main loop through a small event queue.
 */

#ifndef KEYS_SELF_H
#define KEYS_SELF_H

#include <xc.h>
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    KEY_NONE = 0,
    KEY_NEXT,       /* RA1 — next page */
    KEY_PREV,       /* RB4 — previous page (the joystick's OK on page 9) */
    KEY_UP,         /* RA7 */
    KEY_DOWN,       /* RA6 */
    KEY_LEFT,       /* RC1 */
    KEY_RIGHT,      /* RC0 */
    KEY_ID_COUNT
} key_id_t;

/* One bit per key_id_t, for the pressed-level mask */
#define KEY_BIT(id)  ((uint8_t)(1u << (id)))

/* Configure the key pins (inputs, internal pull-ups) and arm the scanner */
void Keys_Self_Init(void);

/* Debounce depth in timer ticks. The caller owns the time base, so it converts
 * a real debounce time into ticks — otherwise the debounce would stretch with
 * the tick period. Clamped to 1..8. */
void Keys_Self_SetDebounce(uint8_t ticks);

/* Sample every key once and debounce. Call from the timer interrupt. */
void Keys_Self_Scan(void);

/* Pop one confirmed press. False when nothing is queued. */
bool Keys_GetEvent(key_id_t *ev);

/* Debounced, glitch-free pressed mask — what the key test page displays */
uint8_t Keys_Pressed(void);

#endif /* KEYS_SELF_H */
