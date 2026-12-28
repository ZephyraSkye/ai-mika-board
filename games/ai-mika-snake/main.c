/**
 * @file main.c
 * @brief WXM_GAME — Snake for the AI米卡 board (CN2710 / PIC18F27Q10)
 *        Nokia 3310-style monochrome edition
 *
 * Display : 128x64 SSD1315 OLED on I2C (0x3C), RC3=SCL, RC4=SDA, RC5=RESET
 * Input   : 5-way joystick  UP=RA7  DOWN=RA6  LEFT=RC1  RIGHT=RC0  OK=RB4
 *           RA1 = KEY_NEXT, used as the right softkey (Back).  Turns are
 *           queued (two deep) and validated against the previous turn, so a
 *           quick "up then left" between two steps is not dropped.
 * Sound   : speaker SP2 through U3 (CN34152A) — PWM3 on RA3 -> R16 1k ->
 *           U3 VIN -> VOUTA (pin 7) -> C43 10uF -> SP2. VOUTB (pin 5) stays
 *           open: X5 and C44 are removed, so only the VOUTA leg is used.
 *           Duty is kept at 5 % (same as the factory self-test) and every
 *           note is short, to keep the previously overheated U3 cool.
 * Motor   : vibration motor M1 on RB5 -> R49 -> Q4 (plain GPIO gate, motor runs
 *           while RB5 is high).  Pulses are timed by the main loop, never by
 *           delay_ms(), so a buzz cannot stall the game: a tap on every menu
 *           key, 18 ms when eating, 60 ms on a level-up, a 190 ms crash buzz
 *           when hitting a wall or biting itself, and two celebration pulses
 *           on a new record.
 * LED     : RA4 heartbeat (1 s toggle)
 * Storage : CN24C128 EEPROM (0x50), one high score per difficulty at
 *           0x0100 + slot*4: lo, hi, 0xA5^lo^hi (slot 0=EASY 1=NORMAL 2=HARD)
 *
 * UI style — modelled on the Nokia 3310 Snake / monochrome phone menu:
 *   - 1-bit LCD look: plain 5x7 pixel text, no icons, no anti-aliasing;
 *   - every page: title on the top row, a 1 px separator line under it,
 *     list rows, a 1 px separator above the bottom softkey labels;
 *   - selected list row = full-width inverse video bar (white bar, black
 *     text), the way Nokia list menus highlight the active line;
 *   - softkey labels at the bottom: left = "Select" (joystick centre OK),
 *     right = "Back" (RA1). In game: OK / RA1 opens the pause menu;
 *   - playfield: 1 px frame box, 16 x 7 cells of 7x7 px, solid blocks for
 *     the snake (Snake I had no eyes), a small 3x3 dot for the food;
 *   - level-up toast: inverse bar "LEVEL n" shown for 0.5 s.
 *
 * Pages: MAIN -> LEVEL / HIGH SCORE / HELP (submenus, Back returns),
 *        MAIN -> New Game -> READY countdown -> PLAY -> PAUSE ->
 *        (Continue | Restart | Main Menu), PLAY -> GAME OVER -> New Game/Menu.
 *
 * Difficulty (level rises every 5 apples, max L9):
 *   EASY   260 ms start, -20 ms per level, floor 130 ms
 *   NORMAL 200 ms start, -18 ms per level, floor  90 ms
 *   HARD   150 ms start, -15 ms per level, floor  60 ms
 *
 * Screen layout of the game page:
 *   y = 0..7    "SCORE 0000  L1  HI 0000"
 *   y = 9..60   frame box (x = 6..121), cells start at (8,10), pitch 7 px
 *   y = 61..63  unused
 *
 * The timer interrupt debounces keys into an event queue and advances the
 * millisecond tick; drawing only writes the OLED RAM framebuffer and
 * OLED_Flush() sends just the pages that changed.
 */

#include <xc.h>
#include <stdint.h>
#include <stdbool.h>
#include "delay.h"
#include "i2c_hw.h"
#include "oled.h"
#include "keys_self.h"
#include "encoder_self.h"
#include "pwm_self.h"
#include "eeprom_24c128.h"

/* 5x7 column font table defined in oled.c (5 columns per glyph, bit 0 = top).
 * Reused here for the big 3x countdown digit. */
extern const unsigned char asc2_0806[][6];

/* Configuration bits — identical to the factory demo: 64 MHz INTOSC, LVP on,
 * watchdog off, external MCLR. LVP=ON is what lets the Snap program the chip. */
#pragma config FEXTOSC = OFF
#pragma config RSTOSC  = HFINTOSC_64MHZ
#pragma config WDTE    = OFF
#pragma config LVP     = ON
#pragma config MCLRE   = EXTMCLR

#define _XTAL_FREQ 64000000

/*------- Playfield geometry (Nokia-style framed 16 x 7 grid, 7 px cells) -------*/
#define COLS     16u
#define ROWS     7u
#define CELL     7u
#define GX       8u        /* grid origin inside the frame */
#define GY       10u
#define MAX_LEN  (COLS * ROWS)      /* 112 cells */

#define HI_BASE   0x0100u
#define HI_MAGIC  0xA5u

/*------- Game state -------*/
typedef enum { DIR_UP = 0, DIR_DOWN, DIR_LEFT, DIR_RIGHT } dir_t;
typedef enum {
    PG_MAIN = 0, PG_LEVEL, PG_SCORE, PG_HELP,
    PG_READY, PG_PLAY, PG_PAUSE, PG_OVER
} page_t;
typedef enum { DIFF_EASY = 0, DIFF_NORMAL, DIFF_HARD, DIFF_COUNT } diff_t;

static const char *const diff_name[3]   = { "EASY", "NORMAL", "HARD" };
static const uint16_t    diff_start[3]  = { 260u, 200u, 150u };
static const uint16_t    diff_drop[3]   = {  20u,  18u,  15u };
static const uint16_t    diff_floor[3]  = { 130u,  90u,  60u };

static const char *const main_items[4]  = { "New Game", "Level", "High Score", "Help" };
static const char *const pause_items[3] = { "Continue", "Restart", "Main Menu" };
static const char *const help_lines[4]  = {
    "Joystick  move",
    "OK  select/pause",
    "RA1 back/pause",
    "Eat 5 = Level up"
};

static uint8_t  body[MAX_LEN];      /* ring buffer of packed cells: row*COLS+col */
static uint8_t  head_idx, tail_idx;
static uint8_t  snake_len;
static uint8_t  food;               /* packed cell of the food dot */
static dir_t    cur_dir, next_dir, queued_dir;
static uint8_t  queued_valid;       /* a second turn is waiting behind next_dir */
static page_t   page;
static diff_t   difficulty = DIFF_NORMAL;

static uint16_t score, hi_score, eaten;
static uint16_t hi_all[3];          /* high scores shown on the HIGH SCORE page */
static uint8_t  level;              /* 1..9, raised every 5 apples */
static uint8_t  new_record, won, leveled_up;
static uint16_t rng_state;

static uint8_t  main_sel;           /* highlighted row on the main menu */
static uint8_t  level_sel;          /* highlighted row on the LEVEL page */
static uint8_t  pause_sel;

static uint8_t  ready_count;        /* 3, 2, 1 on the READY page */
static uint16_t ready_deadline;
static uint16_t next_step;          /* tick deadline of the next snake step */
static uint16_t level_banner_until; /* tick deadline of the LEVEL toast (0.5 s) */
static uint8_t  banner_on;          /* 1 = draw the LEVEL toast (never compare 0!) */

static uint8_t  motor_on;           /* motor currently energised */
static uint8_t  motor_pulses;       /* pulses left after the current one */
static uint16_t motor_on_ms, motor_off_ms, motor_deadline;

/*------- System tick (same measured Timer0 scheme as the factory demo) -------*/

#define TICK_MIN_US      300u
#define TICK_GOOD_US    2000u
#define TICK_WINDOW_MS    60u
#define TICK_SRC_COUNT     6u
#define TICK_PRESC_COUNT   6u

static const uint8_t tick_src[TICK_SRC_COUNT]     = { 2u, 1u, 0u, 3u, 4u, 5u };
static const uint8_t tick_presc[TICK_PRESC_COUNT] = { 8u, 6u, 4u, 2u, 1u, 0u };

static volatile uint16_t sys_ticks;
static uint16_t tick_us = TICK_GOOD_US;

static uint16_t tick_now(void)
{
    uint16_t t;

    INTCONbits.GIE = 0;
    t = sys_ticks;
    INTCONbits.GIE = 1;
    return t;
}

static uint16_t ms_to_ticks(uint16_t ms)
{
    return (uint16_t)(((uint32_t)ms * 1000u) / tick_us);
}

static void tick_select(uint8_t src, uint8_t presc)
{
    T0CON0bits.T0EN = 0;
    T0CON1  = (uint8_t)((uint8_t)(src << 5) | presc);
    TMR0L   = 0;
    PIR0bits.TMR0IF = 0;
    T0CON0bits.T0EN = 1;
}

static void tick_count_reset(void)
{
    INTCONbits.GIE = 0;
    sys_ticks = 0;
    INTCONbits.GIE = 1;
}

static uint16_t tick_count_read(void)
{
    uint16_t n;

    INTCONbits.GIE = 0;
    n = sys_ticks;
    sys_ticks = 0;
    INTCONbits.GIE = 1;
    return n;
}

static void tick_setup(void)
{
    uint8_t  s, p;
    uint8_t  best_src = 0, best_presc = 8u;
    uint32_t best_us = 0;

    T0CON0 = 0x80;                 /* 8-bit, postscaler 1:1, timer enabled */

    for (s = 0; s < TICK_SRC_COUNT; s++) {
        for (p = 0; p < TICK_PRESC_COUNT; p++) {
            uint16_t n;
            uint32_t us;

            tick_select(tick_src[s], tick_presc[p]);
            __delay_ms(2);
            tick_count_reset();
            __delay_ms(TICK_WINDOW_MS);

            n = tick_count_read();
            if (n == 0) continue;
            us = ((uint32_t)TICK_WINDOW_MS * 1000u) / n;
            if (us < TICK_MIN_US) break;

            if (us <= TICK_GOOD_US) {
                tick_us = (uint16_t)us;
                return;
            }
            if (best_us == 0 || us < best_us) {
                best_us    = us;
                best_src   = tick_src[s];
                best_presc = tick_presc[p];
            }
        }
    }

    if (best_us != 0) {
        tick_select(best_src, best_presc);
        tick_us = (uint16_t)best_us;
    } else {
        tick_select(tick_src[0], 8u);
    }
}

/*------- Sound: speaker SP2 via U3, PWM3 on RA3 -------*/

/* PWM3 -> RA3 -> R16 1k -> U3 VINA/VINB -> VOUTA (pin 7) -> C43 10uF -> SP2.
 * VOUTB (pin 5) is left floating (X5 and C44 are off the board), exactly the
 * state the factory fix leaves it in, and the same path the factory self-test
 * uses for its 0.1 s speaker beep. Pitch = PWM frequency, loudness = duty.
 * Keep duty at 5 % and notes short: this U3 was cooked by the old X5 short. */
#define TONE_HI    0u      /* 2000 Hz — food, GO, countdown tick */
#define TONE_MID   1u      /* 1200 Hz — Nokia key clicks, level-up */
#define TONE_LOW   2u      /*  800 Hz — game over, first note */
#define TONE_BASS  3u      /*  500 Hz — game over, last note */

#define TONE_DUTY_PCT  5u  /* same light volume as the factory speaker beep */

static void beep(uint8_t tone, uint16_t ms)
{
    uint16_t hz;

    switch (tone) {
    case TONE_HI:   hz = 2000u; break;
    case TONE_MID:  hz = 1200u; break;
    case TONE_LOW:  hz =  800u; break;
    default:        hz =  500u; break;   /* lowest the 1:128 prescaler reaches cleanly */
    }

    PWM3_Self_Init(hz);               /* Timer2 + PPS RA3 = PWM3 */
    PWM3_Self_SetDuty(TONE_DUTY_PCT);
    PWM3_Self_Start();
    delay_ms(ms);                     /* software delay: keeps keys/ticks alive */
    PWM3_Self_Stop();                 /* PWM3 off, RA3 back to a driven low */
}

/*------- Vibration motor (RB5 -> R49 -> Q4): non-blocking haptic pulses -------*/

static void motor_pulse(uint16_t ms)
{
    motor_pulses   = 0u;
    Motor_On();
    motor_on       = 1u;
    motor_deadline = (uint16_t)(tick_now() + ms_to_ticks(ms));
}

static void motor_pattern(uint8_t pulses, uint16_t on_ms, uint16_t off_ms)
{
    motor_on_ms    = on_ms;
    motor_off_ms   = off_ms;
    Motor_On();
    motor_on       = 1u;
    motor_pulses   = (uint8_t)(pulses > 0u ? (uint8_t)(pulses - 1u) : 0u);
    motor_deadline = (uint16_t)(tick_now() + ms_to_ticks(on_ms));
}

static void motor_stop(void)
{
    Motor_Off();
    motor_on     = 0u;
    motor_pulses = 0u;
}

/* Called from the main loop with a fresh tick; drives the on/off edges. */
static void motor_poll(uint16_t now)
{
    if ((int16_t)(now - motor_deadline) < 0) return;

    if (motor_on) {
        Motor_Off();
        motor_on = 0u;
        if (motor_pulses) motor_deadline = (uint16_t)(now + ms_to_ticks(motor_off_ms));
    } else if (motor_pulses) {
        Motor_On();
        motor_on = 1u;
        motor_pulses--;
        motor_deadline = (uint16_t)(now + ms_to_ticks(motor_on_ms));
    }
}

/* Every menu beep doubles as a short haptic tap (Nokia key-click feel). */
static void click(uint16_t ms)
{
    beep(TONE_MID, ms);
    motor_pulse((uint16_t)(ms + 4u));
}

/* 1 if "to" is a legal turn from "from" (anything but a 180 degree reversal) */
static uint8_t dir_ok(dir_t from, dir_t to)
{
    if (from == DIR_UP    && to == DIR_DOWN)  return 0u;
    if (from == DIR_DOWN  && to == DIR_UP)    return 0u;
    if (from == DIR_LEFT  && to == DIR_RIGHT) return 0u;
    if (from == DIR_RIGHT && to == DIR_LEFT)  return 0u;
    return 1u;
}

/*------- Pseudo random -------*/

static uint16_t rng_next(void)
{
    uint16_t x = rng_state;

    x ^= (uint16_t)(x << 7);
    x ^= (uint16_t)(x >> 9);
    x ^= (uint16_t)(x << 8);
    if (x == 0) x = 0xACE1u;
    rng_state = x;
    return x;
}

static void rng_seed(void)
{
    rng_state = (uint16_t)(tick_now() ^ ((uint16_t)TMR0L << 8) ^ 0x5A3Cu
                           ^ (uint16_t)(score * 37u));
    if (rng_state == 0) rng_state = 1;
}

/*------- High scores in 24C128 EEPROM, one slot per difficulty -------*/

static uint16_t hi_load(uint8_t slot)
{
    uint16_t a = (uint16_t)(HI_BASE + (uint16_t)slot * 4u);
    uint8_t lo, hh, ck;

    if (!EEPROM_Probe()) return 0;

    lo = EEPROM_ReadByte(a);
    hh = EEPROM_ReadByte((uint16_t)(a + 1u));
    ck = EEPROM_ReadByte((uint16_t)(a + 2u));

    if (ck == (uint8_t)(HI_MAGIC ^ lo ^ hh)) {
        uint16_t v = (uint16_t)((uint16_t)lo | ((uint16_t)hh << 8));
        if (v <= 9999u) return v;
    }
    return 0;
}

static void hi_save(uint8_t slot, uint16_t v)
{
    uint16_t a = (uint16_t)(HI_BASE + (uint16_t)slot * 4u);
    uint8_t lo = (uint8_t)(v & 0xFFu);
    uint8_t hh = (uint8_t)(v >> 8);
    uint8_t ck = (uint8_t)(HI_MAGIC ^ lo ^ hh);

    if (!EEPROM_Probe()) return;
    EEPROM_WriteByte(a, lo);
    EEPROM_WriteByte((uint16_t)(a + 1u), hh);
    EEPROM_WriteByte((uint16_t)(a + 2u), ck);
}

/*------- Text helpers -------*/

static void fmt4(uint16_t v, char *out)
{
    if (v > 9999u) v = 9999u;
    out[0] = (char)('0' + (v / 1000u) % 10u);
    out[1] = (char)('0' + (v / 100u) % 10u);
    out[2] = (char)('0' + (v / 10u) % 10u);
    out[3] = (char)('0' + v % 10u);
    out[4] = '\0';
}

static uint8_t text_len(const char *s)
{
    uint8_t n = 0;

    while (s[n] != '\0') n++;
    return n;
}

static void center_text(uint8_t page_no, const char *txt)
{
    uint8_t w = (uint8_t)(text_len(txt) * 6u);

    OLED_ShowString((uint8_t)((OLED_WIDTH - w) / 2u), page_no, (const uint8_t *)txt, 8);
}

/* "NAME    nnnn" — name padded to 7 chars, one space, 4 digits (12 chars). */
static void fmt_row(const char *name, uint16_t v, char *out)
{
    uint8_t i = 0, j;

    while (name[i] != '\0' && i < 7u) { out[i] = name[i]; i++; }
    for (j = i; j < 8u; j++) out[j] = ' ';
    fmt4(v, &out[8]);
}

/* Scaled pixel text (used only for the big 3x countdown digit): each pixel of
 * the 5x7 glyph becomes scale x scale. Glyph width 5*scale, advance 6*scale. */
static void draw_big_text(uint8_t x, uint8_t y, const char *s, uint8_t scale)
{
    uint8_t cx, cy, c;

    while (*s != '\0') {
        c = (uint8_t)(*s++) - (uint8_t)' ';
        for (cx = 0; cx < 5u; cx++) {
            uint8_t col = asc2_0806[c][cx];

            for (cy = 0; cy < 7u; cy++) {
                if (col & (uint8_t)(1u << cy)) {
                    OLED_FillRect((uint8_t)(x + (uint8_t)(cx * scale)),
                                  (uint8_t)(y + (uint8_t)(cy * scale)),
                                  scale, scale, 1);
                }
            }
        }
        x = (uint8_t)(x + (uint8_t)(6u * scale));
    }
}

/*------- Nokia-style page chrome -------*/

/* One list row: row 0..4 sits on text pages 2..6 (pixel rows 16..55).
 * Selected = full-width inverse video bar (white bar, black text). */
static void draw_item_row(uint8_t row, const char *txt, uint8_t selected)
{
    uint8_t p = (uint8_t)(2u + row);

    OLED_ShowString(6u, p, (const uint8_t *)txt, 8);
    if (selected)
        OLED_InvertRect(0u, (uint8_t)(p * 8u), 128u, 8u);
}

/* The two 1 px lines: under the title (y=10) and above the softkeys (y=55).
 * Called after the rows so an inverted bar on row 4 keeps its line white. */
static void draw_separators(void)
{
    OLED_FillRect(0u, 10u, 128u, 1u, 1u);
    OLED_FillRect(0u, 55u, 128u, 1u, 1u);
}

/* Softkey labels on page 7 (rows 56..63): left at x=4, right right-aligned. */
static void draw_softkeys(const char *left, const char *right)
{
    if (left != 0) {
        OLED_ShowString(4u, 7u, (const uint8_t *)left, 8);
    }
    if (right != 0) {
        uint8_t w = (uint8_t)(text_len(right) * 6u);

        OLED_ShowString((uint8_t)(124u - w), 7u, (const uint8_t *)right, 8);
    }
}

static void draw_title(const char *title)
{
    OLED_ShowString(4u, 0u, (const uint8_t *)title, 8);
}

/*------- Field drawing -------*/

static void cell_xy(uint8_t pos, uint8_t *x, uint8_t *y)
{
    *x = (uint8_t)(GX + (pos % COLS) * CELL);
    *y = (uint8_t)(GY + (pos / COLS) * CELL);
}

static void draw_snake(void)
{
    uint8_t i, idx = tail_idx;

    for (i = 0; i < snake_len; i++) {
        uint8_t x, y;

        cell_xy(body[idx], &x, &y);
        OLED_FillRect(x, y, CELL, CELL, 1);     /* solid block, Snake I style */
        idx = (uint8_t)((idx + 1u) % MAX_LEN);
    }
}

static void draw_status(void)
{
    char s[16];
    char mid[3];

    /* left: "SCORE 0000" (10 chars, x=2..61) */
    s[0] = 'S'; s[1] = 'C'; s[2] = 'O'; s[3] = 'R'; s[4] = 'E'; s[5] = ' ';
    fmt4(score, &s[6]);
    OLED_ShowString(2u, 0u, (const uint8_t *)s, 8);

    /* centre: "L1" (12 px, x=67..78) */
    mid[0] = 'L';
    mid[1] = (char)('0' + ((level < 1u) ? 1u : ((level > 9u) ? 9u : level)));
    mid[2] = '\0';
    OLED_ShowString(67u, 0u, (const uint8_t *)mid, 8);

    /* right: "HI 0000" (7 chars, x=84..125) */
    s[0] = 'H'; s[1] = 'I'; s[2] = ' ';
    fmt4(hi_score, &s[3]);
    OLED_ShowString(84u, 0u, (const uint8_t *)s, 8);
}

/*------- Pages -------*/

static void draw_main(void)
{
    uint8_t i;

    OLED_Clear();
    draw_title("SNAKE");
    for (i = 0; i < 4u; i++)
        draw_item_row(i, main_items[i], (uint8_t)(main_sel == i));
    draw_separators();
    draw_softkeys("Select", 0);
}

static void draw_level(void)
{
    uint8_t i;

    OLED_Clear();
    draw_title("LEVEL");
    for (i = 0; i < 3u; i++)
        draw_item_row(i, diff_name[i], (uint8_t)(level_sel == i));
    draw_separators();
    draw_softkeys("Select", "Back");
}

static void draw_score(void)
{
    char line[16];
    uint8_t i;

    OLED_Clear();
    draw_title("HIGH SCORE");
    for (i = 0; i < 3u; i++) {
        fmt_row(diff_name[i], hi_all[i], line);
        OLED_ShowString(6u, (uint8_t)(2u + i), (const uint8_t *)line, 8);
    }
    draw_separators();
    draw_softkeys(0, "Back");
}

static void draw_help(void)
{
    uint8_t i;

    OLED_Clear();
    draw_title("HELP");
    for (i = 0; i < 4u; i++)
        OLED_ShowString(6u, (uint8_t)(2u + i), (const uint8_t *)help_lines[i], 8);
    draw_separators();
    draw_softkeys(0, "Back");
}

static void draw_ready(void)
{
    char line[4];
    char dl[20];
    uint8_t i = 0;

    OLED_Clear();
    draw_title("READY");

    /* "LEVEL: NORMAL" on page 2 (rows 16..23), centred */
    dl[i++] = 'L'; dl[i++] = 'E'; dl[i++] = 'V'; dl[i++] = 'E';
    dl[i++] = 'L'; dl[i++] = ' '; dl[i++] = ':'; dl[i++] = ' ';
    {
        const char *dn = diff_name[(uint8_t)difficulty];
        uint8_t j = 0;

        while (dn[j] != '\0') dl[i++] = dn[j++];
    }
    dl[i] = '\0';
    center_text(2u, dl);

    /* big 3x countdown digit: 15x21 px at x=56, rows 32..52 */
    line[0] = (char)('0' + ready_count);
    line[1] = '\0';
    draw_big_text(56u, 32u, line, 3u);

    draw_separators();
    draw_softkeys("Skip", 0);
}

static void draw_play(void)
{
    OLED_Clear();
    draw_status();

    /* Nokia Snake-style 1 px frame around the playfield */
    OLED_DrawRect(6u, 9u, 116u, 52u, 1u);

    /* food: small 3x3 dot centred in its cell */
    {
        uint8_t x, y;
        cell_xy(food, &x, &y);
        OLED_FillRect((uint8_t)(x + 2u), (uint8_t)(y + 2u), 3u, 3u, 1);
    }

    draw_snake();

    /* level-up toast: inverse bar "LEVEL n", shown while banner_on == 1 */
    if (banner_on) {
        char tb[10];

        tb[0] = 'L'; tb[1] = 'E'; tb[2] = 'V'; tb[3] = 'E'; tb[4] = 'L'; tb[5] = ' ';
        tb[6] = (char)('0' + level);
        tb[7] = '\0';

        OLED_FillRect(20u, 30u, 88u, 11u, 0u);
        center_text(4u, tb);                       /* rows 32..39 */
        OLED_InvertRect(20u, 30u, 88u, 11u);       /* white bar, black text */
    }
}

static void draw_pause(void)
{
    uint8_t i;

    OLED_Clear();
    draw_title("PAUSED");
    for (i = 0; i < 3u; i++)
        draw_item_row(i, pause_items[i], (uint8_t)(pause_sel == i));
    draw_separators();
    draw_softkeys("Select", "Back");
}

static void draw_over(void)
{
    char line[16];
    uint8_t r = 2u;

    OLED_Clear();
    draw_title(won ? "YOU WIN!" : "GAME OVER");

    fmt_row("SCORE", score, line);
    OLED_ShowString(6u, r, (const uint8_t *)line, 8);
    r++;

    if (new_record) {
        OLED_ShowString(6u, r, (const uint8_t *)"NEW RECORD!", 8);
        r++;
        fmt_row("HIGH", hi_score, line);
        OLED_ShowString(6u, r, (const uint8_t *)line, 8);
    } else {
        fmt_row("HIGH", hi_score, line);
        OLED_ShowString(6u, r, (const uint8_t *)line, 8);
    }

    draw_separators();
    draw_softkeys("New Game", "Menu");
}

/* Crash feedback: blink the head cell twice before the result page appears. */
static void death_flash(void)
{
    uint8_t x, y, i, pos = body[head_idx];

    cell_xy(pos, &x, &y);
    for (i = 0; i < 2u; i++) {
        OLED_InvertRect((uint8_t)(x - 1u), (uint8_t)(y - 1u), 9u, 9u);
        OLED_Flush();
        delay_ms(70);
        OLED_InvertRect((uint8_t)(x - 1u), (uint8_t)(y - 1u), 9u, 9u);
        OLED_Flush();
        delay_ms(50);
    }
}

/*------- Game logic -------*/

static uint8_t cell_occupied(uint8_t pos)
{
    uint8_t i, idx = tail_idx;

    for (i = 0; i < snake_len; i++) {
        if (body[idx] == pos) return 1;
        idx = (uint8_t)((idx + 1u) % MAX_LEN);
    }
    return 0;
}

static void place_food(void)
{
    uint8_t pos, tries = 0;

    do {
        pos = (uint8_t)(rng_next() % MAX_LEN);
        tries++;
    } while (cell_occupied(pos) && tries < 200u);

    if (cell_occupied(pos)) {            /* deterministic fallback */
        for (pos = 0; pos < MAX_LEN; pos++)
            if (!cell_occupied(pos)) break;
    }
    food = pos;
}

/* Step interval for the current difficulty and level. */
static uint16_t step_ms(void)
{
    uint8_t  d    = (uint8_t)difficulty;
    uint16_t base = diff_start[d];
    uint16_t drop = (uint16_t)((uint16_t)(level - 1u) * diff_drop[d]);
    uint16_t ms;

    ms = (base > drop) ? (uint16_t)(base - drop) : 0u;
    if (ms < diff_floor[d]) ms = diff_floor[d];
    return ms;
}

static void enter_main(void)
{
    page     = PG_MAIN;
    main_sel = 0;
    motor_stop();
    click(12);
}

static void enter_ready(void)
{
    score      = 0;
    eaten      = 0;
    level      = 1;
    new_record = 0;
    won        = 0;
    leveled_up = 0;
    level_banner_until = 0;
    hi_score   = hi_load((uint8_t)difficulty);

    page         = PG_READY;
    ready_count  = 3;
    banner_on    = 0;
    queued_valid = 0;
    motor_stop();
    click(20);
    ready_deadline = (uint16_t)(tick_now() + ms_to_ticks(700u));
}

static void start_game(void)
{
    uint8_t r = (uint8_t)(ROWS / 2u);    /* middle row, index 3 */
    uint8_t c = (uint8_t)(COLS / 2u);    /* head around the middle column */

    tail_idx = 0;
    body[0]  = (uint8_t)(r * COLS + c - 2u);
    body[1]  = (uint8_t)(r * COLS + c - 1u);
    body[2]  = (uint8_t)(r * COLS + c);
    head_idx = 2;
    snake_len = 3;

    cur_dir      = DIR_RIGHT;
    next_dir     = DIR_RIGHT;
    queued_valid = 0;
    page         = PG_PLAY;
    banner_on    = 0;               /* must be a flag: 0 is not a valid deadline */

    rng_seed();
    place_food();

    next_step = (uint16_t)(tick_now() + ms_to_ticks(step_ms()));
}

/* Returns: 0 = moved, 1 = ate, 2 = hit a wall, 3 = board filled (win),
 *          4 = bit itself */
static uint8_t snake_step(void)
{
    uint8_t hc, hr, nc, nr, npos, idx, i, ate;

    leveled_up = 0;

    idx = body[head_idx];
    hc = (uint8_t)(idx % COLS);
    hr = (uint8_t)(idx / COLS);

    cur_dir = next_dir;
    if (queued_valid) {             /* second queued turn becomes the pending one */
        next_dir     = queued_dir;
        queued_valid = 0u;
    }
    nc = hc;
    nr = hr;

    switch (cur_dir) {
    case DIR_UP:    if (hr == 0) return 2;          nr = (uint8_t)(hr - 1u); break;
    case DIR_DOWN:  if (hr == ROWS - 1u) return 2;  nr = (uint8_t)(hr + 1u); break;
    case DIR_LEFT:  if (hc == 0) return 2;          nc = (uint8_t)(hc - 1u); break;
    default:        if (hc == COLS - 1u) return 2;  nc = (uint8_t)(hc + 1u); break;
    }

    npos = (uint8_t)(nr * COLS + nc);
    ate  = (uint8_t)(npos == food);

    /* Self collision: walking into the tail cell is legal when the tail is about
     * to move away (i.e. when not eating). */
    idx = tail_idx;
    for (i = 0; i < snake_len; i++) {
        if (body[idx] == npos) {
            if (!(i == 0u && !ate)) return 4;
        }
        idx = (uint8_t)((idx + 1u) % MAX_LEN);
    }

    if (!ate) {
        tail_idx = (uint8_t)((tail_idx + 1u) % MAX_LEN);
    } else {
        score = (uint16_t)(score + 10u);
        eaten = (uint16_t)(eaten + 1u);
    }

    head_idx = (uint8_t)((head_idx + 1u) % MAX_LEN);
    body[head_idx] = npos;

    if (ate) {
        if (snake_len >= MAX_LEN) return 3;     /* no free cell left: win */
        snake_len++;
        if (snake_len >= MAX_LEN) return 3;

        /* one level every 5 apples, capped at L9. main() opens the 0.5 s
         * "LEVEL n" toast window once the level-up jingle has finished, so
         * the toast is on screen for the full 0.5 s and no longer. */
        {
            uint8_t nl = (uint8_t)(eaten / 5u + 1u);
            if (nl > 9u) nl = 9u;
            if (nl > level) {
                level = nl;
                leveled_up = 1;
            }
        }

        place_food();
        rng_seed();
    }
    return ate;
}

static void game_over(uint8_t reason)
{
    won = (uint8_t)(reason == 3u);
    page = PG_OVER;
    banner_on = 0;
    queued_valid = 0;

    if (score > hi_score) {
        hi_score = score;
        new_record = 1;
        hi_save((uint8_t)difficulty, hi_score);
    } else {
        new_record = 0;
    }

    /* the jingle is played by main() once the result page is on screen */
}

/*------- Entry point -------*/

void main(void)
{
    uint16_t led_deadline;

    score = 0;
    hi_score = 0;
    eaten = 0;
    level = 1;
    new_record = 0;
    won = 0;
    leveled_up = 0;
    cur_dir = DIR_RIGHT;
    next_dir = DIR_RIGHT;
    ready_count = 3;
    ready_deadline = 0;
    next_step = 0;
    level_banner_until = 0;
    main_sel = 0;
    level_sel = (uint8_t)DIFF_NORMAL;
    pause_sel = 0;

    /* Motor gate off from the first instructions out of reset */
    Motor_Init();
    __delay_ms(50);

    /* RA3 (U3 amp input) and RC2 (buzzer) both start silent and driven low.
     * RA3 is only driven while beep() plays a short PWM3 note on the speaker. */
    PWM3EN = 0;
    PWM4EN = 0;
    CCP1CON = 0;
    RA3PPS = 0;
    RC2PPS = 0;
    LATAbits.LATA3  = 0;
    LATCbits.LATC2  = 0;
    TRISAbits.TRISA3 = 0;
    TRISCbits.TRISC2 = 0;
    ANSELA3 = 0;
    ANSELC2 = 0;

    /* LED (RA4) output, off */
    ANSELA4 = 0;
    TRISA4  = 0;
    LATA4   = 0;

    /* I2C bus + OLED */
    I2C_Init();
    if (!I2C_Probe(OLED_DEVICE_ADDR)) {
        I2C_SetClock(I2C_BUS_SAFE_HZ);
        I2C_BusRecover();
    }
    OLED_Init();

    /* Keys + encoder (encoder ISR scan keeps RB6/RB7 exercised) */
    Keys_Self_Init();
    Encoder_Self_Init();

    /* Timer0 tick, measured like the factory demo */
    PIR0bits.TMR0IF = 0;
    PIE0bits.TMR0IE = 1;
    INTCONbits.GIE  = 1;
    INTCONbits.PEIE = 1;
    tick_setup();
    Keys_Self_SetDebounce((uint8_t)ms_to_ticks(8u));

    /* Boot into the Nokia-style main menu */
    difficulty = DIFF_NORMAL;
    page       = PG_MAIN;
    main_sel   = 0;
    rng_seed();

    click(25);

    draw_main();
    OLED_Flush();

    led_deadline = (uint16_t)(tick_now() + ms_to_ticks(1000u));

    for (;;) {
        key_id_t ev;
        uint8_t  redraw = 0;
        uint16_t now = tick_now();

        while (Keys_GetEvent(&ev)) {
            dir_t   d = DIR_RIGHT;
            uint8_t is_dir = 0;

            if (ev == KEY_UP)         { d = DIR_UP;    is_dir = 1; }
            else if (ev == KEY_DOWN)  { d = DIR_DOWN;  is_dir = 1; }
            else if (ev == KEY_LEFT)  { d = DIR_LEFT;  is_dir = 1; }
            else if (ev == KEY_RIGHT) { d = DIR_RIGHT; is_dir = 1; }

            switch (page) {
            case PG_MAIN:
                /* Nokia softkeys: centre OK = Select, RA1 = Back (unused here) */
                if (ev == KEY_UP) {
                    main_sel = (uint8_t)((main_sel + 3u) & 3u);
                    click(8);
                    redraw = 1;
                } else if (ev == KEY_DOWN) {
                    main_sel = (uint8_t)((main_sel + 1u) & 3u);
                    click(8);
                    redraw = 1;
                } else if (ev == KEY_PREV) {
                    click(12);
                    if (main_sel == 0u) {
                        enter_ready();
                    } else if (main_sel == 1u) {
                        level_sel = (uint8_t)difficulty;
                        page = PG_LEVEL;
                    } else if (main_sel == 2u) {
                        hi_all[0] = hi_load(0u);
                        hi_all[1] = hi_load(1u);
                        hi_all[2] = hi_load(2u);
                        page = PG_SCORE;
                    } else {
                        page = PG_HELP;
                    }
                    redraw = 1;
                }
                break;

            case PG_LEVEL:
                if (ev == KEY_UP) {
                    level_sel = (uint8_t)((level_sel + 2u) % 3u);
                    click(8);
                    redraw = 1;
                } else if (ev == KEY_DOWN) {
                    level_sel = (uint8_t)((level_sel + 1u) % 3u);
                    click(8);
                    redraw = 1;
                } else if (ev == KEY_PREV) {            /* Select */
                    difficulty = (diff_t)level_sel;
                    enter_ready();
                    redraw = 1;
                } else if (ev == KEY_NEXT) {            /* Back */
                    page = PG_MAIN;
                    click(12);
                    redraw = 1;
                }
                break;

            case PG_SCORE:
            case PG_HELP:
                if (ev == KEY_PREV || ev == KEY_NEXT) { /* Back (either softkey) */
                    page = PG_MAIN;
                    click(12);
                    redraw = 1;
                }
                break;

            case PG_READY:
                if (ev == KEY_PREV || ev == KEY_NEXT) { /* Skip countdown */
                    start_game();
                    beep(TONE_HI, 40);
                    motor_pulse(25);
                    next_step = (uint16_t)(tick_now() + ms_to_ticks(step_ms()));
                    redraw = 1;
                }
                break;

            case PG_PLAY:
                if (is_dir) {
                    /* Turns are queued two deep.  The first press fills
                     * next_dir (the turn used on the coming step); a second
                     * press arriving before that step waits in queued_dir, so
                     * "up then left" in quick succession is not lost at speed.
                     * Each turn is checked against the turn before it, never
                     * against the direction the snake is already leaving. */
                    if (next_dir == cur_dir) {
                        if (dir_ok(cur_dir, d)) next_dir = d;
                    } else if (d != next_dir && dir_ok(next_dir, d)) {
                        queued_dir   = d;
                        queued_valid = 1u;
                    }
                } else if (ev == KEY_PREV || ev == KEY_NEXT) {
                    pause_sel = 0;
                    page = PG_PAUSE;
                    banner_on = 0;
                    click(15);
                    redraw = 1;
                }
                break;

            case PG_PAUSE:
                if (ev == KEY_UP) {
                    pause_sel = (uint8_t)((pause_sel + 2u) % 3u);
                    click(8);
                    redraw = 1;
                } else if (ev == KEY_DOWN) {
                    pause_sel = (uint8_t)((pause_sel + 1u) % 3u);
                    click(8);
                    redraw = 1;
                } else if (ev == KEY_PREV) {            /* Select */
                    if (pause_sel == 0u) {              /* Continue */
                        page = PG_PLAY;
                        click(12);
                        next_step = (uint16_t)(tick_now() + ms_to_ticks(step_ms()));
                    } else if (pause_sel == 1u) {       /* Restart */
                        enter_ready();
                    } else {                            /* Main Menu */
                        enter_main();
                    }
                    redraw = 1;
                } else if (ev == KEY_NEXT) {            /* Back = continue */
                    page = PG_PLAY;
                    click(10);
                    next_step = (uint16_t)(tick_now() + ms_to_ticks(step_ms()));
                    redraw = 1;
                }
                break;

            case PG_OVER:
                if (ev == KEY_PREV) {                   /* New Game */
                    enter_ready();
                    redraw = 1;
                } else if (ev == KEY_NEXT) {            /* Menu */
                    enter_main();
                    redraw = 1;
                }
                break;

            default:
                break;
            }
        }

        now = tick_now();

        /* READY countdown: 3 -> 2 -> 1 -> GO */
        if (page == PG_READY && (int16_t)(now - ready_deadline) >= 0) {
            if (ready_count > 1u) {
                ready_count--;
                beep(TONE_HI, 20);
                motor_pulse(12);
                ready_deadline = (uint16_t)(tick_now() + ms_to_ticks(700u));
            } else {
                start_game();
                beep(TONE_HI, 45);
                motor_pulse(25);
                next_step = (uint16_t)(tick_now() + ms_to_ticks(step_ms()));
            }
            redraw = 1;
        }

        /* Snake step */
        if (page == PG_PLAY && (int16_t)(now - next_step) >= 0) {
            uint8_t r = snake_step();

            if (r == 1u) {
                if (leveled_up) {
                    beep(TONE_MID, 25);
                    beep(TONE_HI, 40);
                    motor_pulse(60);                /* firmer buzz for a level-up */
                    /* open the toast window now, so it is drawn for 0.5 s */
                    level_banner_until = (uint16_t)(tick_now() + ms_to_ticks(500u));
                    banner_on = 1;
                } else {
                    beep(TONE_HI, 25);
                    motor_pulse(18);
                }
                next_step = (uint16_t)(tick_now() + ms_to_ticks(step_ms()));
                redraw = 1;
            } else if (r >= 2u) {
                death_flash();                      /* blink the head cell ... */
                game_over(r);
                draw_over();                        /* ... then the result page */
                OLED_Flush();
                motor_pulse(190);                   /* crash buzz ... */
                if (new_record) {
                    beep(TONE_HI, 45);              /* ... bright record jingle */
                    beep(TONE_MID, 70);
                    motor_pattern(3, 45, 50);       /* ... plus two extra pulses */
                } else {
                    beep(TONE_LOW, 70);             /* ... dark crash jingle */
                    beep(TONE_BASS, 120);
                }
                while (Keys_GetEvent(&ev)) { }      /* drop presses made during it */
                redraw = 0;
            } else {
                next_step = (uint16_t)(tick_now() + ms_to_ticks(step_ms()));
                redraw = 1;
            }
        }

        /* Hide the LEVEL toast the moment its 0.5 s expires instead of waiting
         * for the next snake step to repaint the playfield. Only compare the
         * deadline while banner_on is set: a fresh deadline is always at most
         * 0.5 s ahead, far below the 16-bit tick wrap (~16.8 s), so the signed
         * difference can never be misread. */
        if (page == PG_PLAY) {
            if (banner_on && (int16_t)(tick_now() - level_banner_until) >= 0) {
                banner_on = 0;
                redraw = 1;
            }
        } else {
            banner_on = 0;
        }

        if (redraw) {
            switch (page) {
            case PG_MAIN:   draw_main();  break;
            case PG_LEVEL:  draw_level(); break;
            case PG_SCORE:  draw_score(); break;
            case PG_HELP:   draw_help();  break;
            case PG_READY:  draw_ready(); break;
            case PG_PLAY:   draw_play();  break;
            case PG_PAUSE:  draw_pause(); break;
            default:        draw_over();  break;
            }
            OLED_Flush();
        }

        motor_poll(tick_now());

        if ((int16_t)(tick_now() - led_deadline) >= 0) {
            LATA4 = !LATA4;
            led_deadline = (uint16_t)(tick_now() + ms_to_ticks(1000u));
        }
    }
}

/*------- ISR: TMR0 — system tick -------*/
void __interrupt() ISR_Handler(void)
{
    if (PIR0bits.TMR0IF) {
        PIR0bits.TMR0IF = 0;
        Encoder_Self_Scan();
        Keys_Self_Scan();
        sys_ticks++;
    }
}
