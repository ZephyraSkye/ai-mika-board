/**
 * @file keys_self.c
 * @brief Debounced key scanning, run from the timer interrupt
 *
 * Each key keeps a shift register of its most recent samples. A press is
 * confirmed once the debounce depth in consecutive samples all read low, a
 * release once the same number read high — one event per physical press, bounce
 * and all. The depth is set by the caller in timer ticks, so the debounce time
 * is what the caller asked for rather than whatever a tick happens to be.
 * The old code instead polled the pins in the main loop and then span in
 * wait_release(), which is why a press was only noticed after the screen had
 * finished repainting.
 */

#include "keys_self.h"

/* Samples needed before a new level is believed; set by Keys_Self_SetDebounce */
#define KEY_DEBOUNCE_BITS_DEFAULT   3u
#define KEY_DEBOUNCE_BITS_MAX       8u

static uint8_t key_debounce_mask = (uint8_t)((1u << KEY_DEBOUNCE_BITS_DEFAULT) - 1u);

/* Sized so it cannot fill: one event costs a full press-and-release cycle
 * (tens of milliseconds), while the main loop drains the queue in microseconds
 * after every refresh. */
#define KEY_QUEUE_SIZE      16u
#define KEY_QUEUE_MASK      (uint8_t)(KEY_QUEUE_SIZE - 1u)

/* Written by the ISR, drained by the main loop. One producer, one consumer and
 * 8-bit indices: neither side can observe a half-updated index, so this needs
 * no critical section. */
static volatile uint8_t key_head;
static volatile uint8_t key_tail;
static volatile uint8_t key_queue[KEY_QUEUE_SIZE];

/* Recent samples per key, newest in bit 0 */
static uint8_t key_hist[KEY_ID_COUNT];

/* Debounced pressed level, one bit per key_id_t */
static volatile uint8_t key_level;

/* All five keys and both page buttons are active low with internal pull-ups */
static uint8_t keys_read_raw(void)
{
    uint8_t v = 0;

    if (!PORTAbits.RA1) v |= KEY_BIT(KEY_NEXT);
    if (!PORTBbits.RB4) v |= KEY_BIT(KEY_PREV);
    if (!PORTAbits.RA7) v |= KEY_BIT(KEY_UP);
    if (!PORTAbits.RA6) v |= KEY_BIT(KEY_DOWN);
    if (!PORTCbits.RC1) v |= KEY_BIT(KEY_LEFT);
    if (!PORTCbits.RC0) v |= KEY_BIT(KEY_RIGHT);

    return v;
}

void Keys_Self_Init(void)
{
    uint8_t raw;
    uint8_t i;

    /* Page buttons: RA1 = next, RB4 = previous */
    ANSELAbits.ANSELA1 = 0; TRISAbits.TRISA1 = 1; WPUAbits.WPUA1 = 1;
    ANSELBbits.ANSELB4 = 0; TRISBbits.TRISB4 = 1; WPUBbits.WPUB4 = 1;

    /* 5-way joystick: UP = RA7, DOWN = RA6, LEFT = RC1, RIGHT = RC0 */
    ANSELAbits.ANSELA7 = 0; TRISAbits.TRISA7 = 1; WPUAbits.WPUA7 = 1;
    ANSELAbits.ANSELA6 = 0; TRISAbits.TRISA6 = 1; WPUAbits.WPUA6 = 1;
    ANSELCbits.ANSELC1 = 0; TRISCbits.TRISC1 = 1; WPUCbits.WPUC1 = 1;
    ANSELCbits.ANSELC0 = 0; TRISCbits.TRISC0 = 1; WPUCbits.WPUC0 = 1;

    key_head = 0;
    key_tail = 0;
    key_level = 0;

    raw = keys_read_raw();
    for (i = 0; i < KEY_ID_COUNT; i++) {
        uint8_t bit = KEY_BIT(i);

        /* A key already down here is treated as long-held rather than as a new
         * press, so a button held through power-up cannot fire a page change
         * the moment the main loop starts. */
        if (raw & bit) {
            key_hist[i] = 0xFF;
            key_level |= bit;
        } else {
            key_hist[i] = 0x00;
        }
    }
}

void Keys_Self_SetDebounce(uint8_t ticks)
{
    uint8_t mask;

    if (ticks < 1u) ticks = 1u;
    if (ticks > KEY_DEBOUNCE_BITS_MAX) ticks = KEY_DEBOUNCE_BITS_MAX;

    mask = (uint8_t)((1u << ticks) - 1u);

    /* One byte, so the ISR never sees a half-written depth */
    key_debounce_mask = mask;
}

void Keys_Self_Scan(void)
{
    uint8_t mask = key_debounce_mask;
    uint8_t raw = keys_read_raw();
    uint8_t i;

    for (i = 0; i < KEY_ID_COUNT; i++) {
        uint8_t bit = KEY_BIT(i);
        uint8_t hist = (uint8_t)(key_hist[i] << 1);

        if (raw & bit) hist |= 1u;
        key_hist[i] = hist;
        hist = (uint8_t)(hist & mask);

        if ((key_level & bit) == 0) {
            if (hist == mask) {                   /* press confirmed */
                uint8_t next = (uint8_t)((key_head + 1u) & KEY_QUEUE_MASK);
                key_level |= bit;
                if (next != key_tail) {
                    key_queue[key_head] = (uint8_t)i;
                    key_head = next;
                }
            }
        } else if (hist == 0) {                   /* release confirmed */
            key_level &= (uint8_t)~bit;
        }
    }
}

bool Keys_GetEvent(key_id_t *ev)
{
    if (key_head == key_tail) return false;

    *ev = (key_id_t)key_queue[key_tail];
    key_tail = (uint8_t)((key_tail + 1u) & KEY_QUEUE_MASK);
    return true;
}

uint8_t Keys_Pressed(void)
{
    return key_level;
}
