/**
 * @file main.c
 * @brief TILT MAZE — tilt + light-sensor maze for the AI米卡 board
 *        (CN2710 / PIC18F27Q10)
 *
 * Display : 128x64 SSD1315 OLED on I2C (0x3C), RC3=SCL, RC4=SDA, RC5=RESET
 * Sensors : QMI8658B 6-axis IMU (U13, 0x6B)   -> tilt = gravity on X/Y
 *           RPR-0521RS light / proximity sensor (OPT1, 0x38, the reflective
 *           photo head on the top edge) -> hand over it = pass a gate
 * Input   : joystick UP=RA7 DOWN=RA6 LEFT=RC1 RIGHT=RC0 OK=RB4
 *           RA1 = KEY_NEXT (right soft key / pause)
 * Sound   : SP2 speaker through U3 (CN34152A): PWM3 on RA3 -> R16 -> U3 VIN
 *           -> VOUTA (7) -> C43 -> SP2. VOUTB stays open (X5, C44 removed),
 *           5 % duty, short notes only.
 * Motor   : RB5 -> Q4 -> M1, short pulses for wall bumps / gem pickup.
 * LED     : RA4 heartbeat, 1 s toggle.
 * Storage : CN24C128 EEPROM (0x50): best run score per difficulty at
 *           0x0120 + slot*4 (lo, hi, 0xA5^lo^hi); slot 0=EASY 1=NORMAL 2=HARD
 *
 * ------- UI style: handheld arcade (NOT the Nokia list look of the snake) ----
 *   - boxed cards / rounded tiles, an inverse title strip, dither checker
 *     bands under every page header;
 *   - every glyph is drawn at pixel level from the 5x7 font, scaled 1x..3x for
 *     blocky arcade headings (TILT MAZE at 2x, 3x countdown digits);
 *   - 7x7 pixel icons (play / speed bars / flag / trophy / sun / arrow);
 *   - button hints drawn as small key caps: [OK] SELECT  [RA1] BACK;
 *   - attract screen: animated scene showing the whole rule (ball rolls to a
 *     shut gate, the lamp icon lights up, gate opens, ball rolls to the gem);
 *   - in game: 8px wall tiles with 1px seams, 5x5 marble ball, blinking gem
 *     diamonds, X = locked exit / flag = open exit, gate bars vs dashed gate,
 *     bottom HUD: L#  gem icon+count  lamp icon  time bar  score;
 *   - pause / clear / time-up pages are rounded panels over the field.
 *
 * Pages: TITLE -> MENU -> (PLAY -> READY -> PLAY -> PAUSE / CLEAR / OVER)
 *                    -> DIFFICULTY / LEVELS / RECORDS / HELP (4 pages:
 *                       goal, controls, live TILT TEST, live SENSOR TEST)
 * Controls: tilt board left/right/up/down to roll the ball; joystick also
 *           moves the ball (fallback); hand over OPT1 opens the gates; OK or
 *           RA1 pauses; OK = select / flap... no: OK selects, RA1 = back.
 *
 * Difficulty (same 6 maps, different physics + clock):
 *   EASY   accel 64, vmax 2.19 px/f, 70 s      NORMAL accel 86, 2.66, 60 s
 *   HARD   accel 108, vmax 3.13 px/f, 50 s
 *
 * Handling aids (a 1-cell corridor is only 8 px wide):
 *   - the collision box is a 3 x 3 px square (HIT_HALF 384), smaller than the
 *     5 px sprite.  It touches the floor when the ball rests on it, so as soon
 *     as the ball dips into a floor hole its box overlaps the floor row, the
 *     sideways move is blocked and the ball is committed to the hole; a box
 *     that is slimmer across the travel direction floats above the floor and
 *     lets fast rolls skate over a 1-cell opening;
 *   - FUNNEL: pressing against a wall lip nudges the ball toward an opening
 *     cell within one cell and bleeds sideways speed, so dropping into a
 *     1-cell gap or turning a corner does not need pixel-perfect aiming;
 *   - the joystick always steers as a fallback;
 * Scoring: gem +10 (on pickup), clear +100, time bonus = seconds left * 5.
 *
 * Timer safety: no timestamp is ever used as a "disabled" sentinel (tick_now()
 * is 16-bit and wraps), every deadline is only compared while its state flag
 * is set, and every deadline that follows a blocking beep is taken after it.
 */

#include <xc.h>
#include <stdint.h>
#include <stdbool.h>
#include "delay.h"
#include "i2c_hw.h"
#include "oled.h"
#include "keys_self.h"
#include "pwm_self.h"
#include "eeprom_24c128.h"
#include "qmi8658b.h"
#include "rpr0521rs.h"

/* 5x7 column font table in oled.c (5 columns per glyph, bit 0 = top row) */
extern const unsigned char asc2_0806[][6];

/* Configuration bits — identical to the factory demo: 64 MHz INTOSC, LVP on,
 * watchdog off, external MCLR. LVP=ON is what lets the Snap program the chip. */
#pragma config FEXTOSC = OFF
#pragma config RSTOSC  = HFINTOSC_64MHZ
#pragma config WDTE    = OFF
#pragma config LVP     = ON
#pragma config MCLRE   = EXTMCLR

#define _XTAL_FREQ 64000000

/*------- Playfield geometry -------*/
#define COLS         16u
#define ROWS          7u
#define CELL          8u            /* px per cell: 16 x 8 = 128, 7 x 8 = 56 */
#define FIELD_H      (ROWS * CELL)  /* 56 px; rows 56..63 are the HUD */
#define TOTAL_LEVELS  6u
#define MAX_GEMS      6u

#define HI_BASE      0x0120u
#define HI_MAGIC     0xA5u

/*------- Physics (30 ms fixed frame) -------*/
#define FRAME_MS     30u
/* accel: 1/256 px per frame^2 at full tilt; vmax: 1/256 px per frame */
static const uint16_t diff_acc[3]  = { 64u, 86u, 108u };
static const uint16_t diff_vmax[3] = { 560u, 680u, 800u };
static const uint16_t diff_time[3] = { 70u, 60u, 50u };
static const char *const diff_name[3] = { "EASY", "NORMAL", "HARD" };

/*------- IMU axis map: board rotation -> screen tilt ------------------------
 * Tilt is the ROTATION of the board relative to the pose it was zeroed in,
 * not the raw change of ax/ay.  With g0 = gravity at zero and g = gravity
 * now (both in the chip frame, which is right-handed with +Z into the screen):
 *
 *     s = (g x g0) / (|g| * |g0|)  ->  sin(angle) about each board axis
 *
 * s_x is the pitch about the screen's horizontal axis (up/down, + = top
 * towards the player -> ball rolls down), s_z the roll about the viewing
 * axis (left/right, + = right edge down).  Both are sines of the real tilt
 * angle, so the gain is the same whichever way the board is held.  The old
 * "ax - ax0 / ay - ay0" form read the in-plane gravity change instead: when
 * the screen is held near upright, pitching only moves gravity into Z, so
 * vertical gain fell as sin^2, "down" was capped at g*(1-cos(recline)) and
 * even reversed past vertical.  Values below are Q10 (1024 = 1.0 sine).
 *
 * If the ball rolls the wrong way, fix it with these switches (no other
 * code changes) and check HELP -> page 3 (TILT TEST).
 * Default assumes U13's +X points to screen right and +Y to screen bottom. */
#define TILT_SWAP_XY   0
#define TILT_SIGN_X   1      /* verified on hardware: tilt right -> roll right */
#define TILT_SIGN_Y   1
#define TILT_FULL      350   /* Q10 sine = full deflection (1024*sin20 = 350)   */
#define TILT_DEAD       18   /* Q10 dead zone (~1 deg, same as the old 35 LSB)  */

/*------- Types & state -------*/
typedef enum {
    PG_TITLE = 0, PG_MENU, PG_DIFF, PG_LEVELS, PG_RECORDS, PG_HELP,
    PG_READY, PG_PLAY, PG_PAUSE, PG_CLEAR, PG_OVER
} page_t;
typedef enum { DIFF_EASY = 0, DIFF_NORMAL, DIFF_HARD, DIFF_COUNT } diff_t;

static const char *const menu_items[5] = {
    "PLAY", "DIFFICULTY", "LEVELS", "RECORDS", "HELP"
};
static const char *const pause_items[4] = {
    "RESUME", "RESTART", "RE-ZERO TILT", "QUIT"
};

/* 6 hand-made mazes, 16 x 7 cells.  # wall   . floor   S start   E exit
 * o gem    D light gate (passable only while OPT1 is covered)              */
static const char *const level_maps[TOTAL_LEVELS][ROWS] = {
    {   /* 1 — first roll: one long serpentine, no gate.  Both floor openings
         * are two cells wide (cols 13-14 at the top right, cols 1-2 at the
         * bottom left), so dropping down is as easy as in the later levels. */
        "################",
        "#S.............#",
        "#############..#",
        "#...o....o.....#",
        "#..#############",
        "#.......o.....E#",
        "################"
    },
    {   /* 2 — vertical corridors */
        "################",
        "#S...#....o....#",
        "#.##.#.######..#",
        "#..#.#.#....#..#",
        "#..#...#.##.#..#",
        "#o.#..o#..#..E.#",
        "################"
    },
    {   /* 3 — first gate: the exit cell sits behind a gate */
        "################",
        "#S....o.......o#",
        "#.###########..#",
        "#....o.........#",
        "#.##############",
        "#...o......D.E.#",
        "################"
    },
    {   /* 4 — gate in front of the exit again, longer route */
        "################",
        "#S....#.......o#",
        "#.###.#.#####..#",
        "#.#o...........#",
        "#.#.###.########",
        "#...o....o.D.E.#",
        "################"
    },
    {   /* 5 — two gates: one gem vault + the exit vault */
        "################",
        "#S......o.....o#",
        "#.###.#.#####..#",
        "#.#o........#..#",
        "###.###.########",
        "#oD...o.....DE.#",
        "################"
    },
    {   /* 6 — final: two gates, 5 gems, tighter turns */
        "################",
        "#S....#......o.#",
        "#.###.#.#####..#",
        "#o#..........###",
        "#####...###.####",
        "#o..D.o...o.D.E#",
        "################"
    }
};

static page_t   page;
static diff_t   difficulty = DIFF_NORMAL;

static uint8_t  menu_sel, diff_sel, lvl_sel, pause_sel, help_pg;
static uint8_t  level;                  /* 1..TOTAL_LEVELS */
static uint16_t score, score_entry, hi_score, hi_all[3];
static uint16_t clear_gems, clear_time; /* recap shown on the CLEAR page */
static uint8_t  new_record, clear_record;

/* level data (parsed from level_maps) */
static uint16_t wall_bits[ROWS], door_bits[ROWS];
static uint8_t  gem_cx[MAX_GEMS], gem_cy[MAX_GEMS], gem_on[MAX_GEMS];
static uint8_t  gems_total, gems_left;
static uint8_t  exit_cx, exit_cy, start_cx, start_cy;

/* ball: position/velocity in 1/256 px, per frame */
static int16_t  bx, by, vx, vy;
static uint16_t time_total_ms, time_left_ms;

/* tilt: zero gravity vector (raw LSB), its Q10 unit direction and the two
 * divisors that turn (g x g0) into Q10 sines of roll / pitch */
static int16_t  acc_zero_x, acc_zero_y, acc_zero_z;
static int16_t  acc_unit_x, acc_unit_y, acc_unit_z;
static int16_t  acc_zero_g;     /* |g| at zero, LSB */
static int16_t  acc_zero_gxy;   /* roll divisor: (ax0^2+ay0^2)/|g|, clamped */

/* light sensor / gates */
static uint8_t  opt_ok;         /* 1 = RPR-0521RS answered at 0x38 */
static uint8_t  shade;          /* 1 = covered (or no sensor -> gates open) */
static uint8_t  shade_cnt, shade_edge;
static uint16_t ps_idle, als_amb;
static uint8_t  opt_cal;        /* polls left before the baselines are trusted */

/* timers */
static uint16_t anim_next;      /* next animation redraw */
static uint16_t title_t0;
static uint16_t ready_deadline, ready_next_sample;
static uint8_t  rd_phase, rd_count;
static int32_t  cal_sx, cal_sy, cal_sz;
static uint16_t cal_n;
static uint16_t next_frame;
static uint16_t motor_until;
static uint8_t  motor_on;
static uint16_t led_deadline;
static uint16_t bump_until;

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

/* milliseconds since boot (wraps with the 16-bit tick, fine for blink/animation) */
static uint32_t ms_now(void)
{
    return ((uint32_t)tick_now() * (uint32_t)tick_us) / 1000UL;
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

#define TONE_HI    0u      /* 2000 Hz */
#define TONE_MID   1u      /* 1200 Hz */
#define TONE_LOW   2u      /*  800 Hz */
#define TONE_BASS  3u      /*  500 Hz */

#define TONE_DUTY_PCT  5u  /* same light volume as the factory speaker beep */

static void beep(uint8_t tone, uint16_t ms)
{
    uint16_t hz;

    switch (tone) {
    case TONE_HI:   hz = 2000u; break;
    case TONE_MID:  hz = 1200u; break;
    case TONE_LOW:  hz =  800u; break;
    default:        hz =  500u; break;
    }

    if (ms == 0u) return;
    PWM3_Self_Init(hz);               /* Timer2 + PPS RA3 = PWM3 */
    PWM3_Self_SetDuty(TONE_DUTY_PCT);
    PWM3_Self_Start();
    delay_ms(ms);                     /* software delay keeps keys/ticks alive */
    PWM3_Self_Stop();                 /* PWM3 off, RA3 back to a driven low */
}

/*------- Vibration motor (non-blocking pulse on RB5) -------*/

static void vibro(uint16_t ms)
{
    if (!motor_on) {
        Motor_On();
        motor_on = 1u;
    }
    motor_until = (uint16_t)(tick_now() + ms_to_ticks(ms));
}

static void motor_stop(void)
{
    if (motor_on) {
        Motor_Off();
        motor_on = 0u;
    }
}

/*------- Best score in 24C128 EEPROM, one slot per difficulty -------*/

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

/*------- Text helpers: 5x7 glyphs drawn at pixel level, scale 1..3 -------*/

static uint8_t slen(const char *s)
{
    uint8_t n = 0;

    while (s[n] != '\0') n++;
    return n;
}

static uint8_t text_ink(const char *s)
{
    return (uint8_t)(slen(s) * 6u - 1u);
}

/* inv = 0: set glyph pixels (white on black); inv = 1: clear them (black on
 * the white bar / filled card the caller has already drawn). Advance 6*sc. */
static void px_text(uint8_t x, uint8_t y, const char *s, uint8_t sc, uint8_t inv)
{
    uint8_t c, cx, cy, col;

    while (*s != '\0') {
        c = (uint8_t)(*s++) - 32u;
        if (c > 94u) c = 0u;
        for (cx = 0; cx < 5u; cx++) {
            /* each table row is 6 columns: [0] is the blank spacing column,
             * the 5x7 glyph itself lives in columns [1..5] */
            col = asc2_0806[c][cx + 1u];
            for (cy = 0; cy < 7u; cy++) {
                if (col & (uint8_t)(1u << cy)) {
                    OLED_FillRect((uint8_t)(x + (uint8_t)(cx * sc)),
                                  (uint8_t)(y + (uint8_t)(cy * sc)),
                                  sc, sc, inv ? 0u : 1u);
                }
            }
        }
        x = (uint8_t)(x + (uint8_t)(6u * sc));
    }
}

static void px_text_c(uint8_t y, const char *s, uint8_t sc, uint8_t inv)
{
    uint8_t ink = (uint8_t)(text_ink(s) * sc);

    px_text((uint8_t)((OLED_WIDTH - ink) / 2u), y, s, sc, inv);
}

/* right edge (last pixel column) at rx */
static void px_text_r(uint8_t rx, uint8_t y, const char *s, uint8_t sc, uint8_t inv)
{
    uint8_t ink = (uint8_t)(text_ink(s) * sc);

    px_text((uint8_t)(rx + 1u - ink), y, s, sc, inv);
}

static void fmt4(uint16_t v, char *out)
{
    if (v > 9999u) v = 9999u;
    out[0] = (char)('0' + (v / 1000u) % 10u);
    out[1] = (char)('0' + (v / 100u) % 10u);
    out[2] = (char)('0' + (v / 10u) % 10u);
    out[3] = (char)('0' + v % 10u);
    out[4] = '\0';
}

/* "AX+0123 AY-0456" */
static void fmt_xy(char *o, int16_t xv, int16_t yv)
{
    static const uint16_t p10[4] = { 1000u, 100u, 10u, 1u };
    uint16_t a;
    uint8_t i;

    a = (uint16_t)(xv < 0 ? -xv : xv);
    if (a > 9999u) a = 9999u;
    o[0] = 'A'; o[1] = 'X'; o[2] = (char)(xv < 0 ? '-' : '+');
    for (i = 0; i < 4u; i++) o[3 + i] = (char)('0' + (a / p10[i]) % 10u);
    o[7] = ' ';

    a = (uint16_t)(yv < 0 ? -yv : yv);
    if (a > 9999u) a = 9999u;
    o[8] = 'A'; o[9] = 'Y'; o[10] = (char)(yv < 0 ? '-' : '+');
    for (i = 0; i < 4u; i++) o[11 + i] = (char)('0' + (a / p10[i]) % 10u);
    o[15] = '\0';
}

/*------- Shapes, key caps, sprites -------*/

/* filled rounded rect (2 px corner cut) */
static void rrect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t on)
{
    OLED_FillRect((uint8_t)(x + 1u), y, (uint8_t)(w - 2u), h, on);
    OLED_FillRect(x, (uint8_t)(y + 1u), w, (uint8_t)(h - 2u), on);
}

/* 1 px rounded frame */
static void rframe(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
    OLED_DrawRect(x, y, w, h, 1u);
    OLED_DrawPixel(x, y, 0u);
    OLED_DrawPixel((uint8_t)(x + w - 1u), y, 0u);
    OLED_DrawPixel(x, (uint8_t)(y + h - 1u), 0u);
    OLED_DrawPixel((uint8_t)(x + w - 1u), (uint8_t)(y + h - 1u), 0u);
}

/* 2-row checker band under a page header */
static void checker(uint8_t y)
{
    uint8_t x;

    for (x = 0; x < OLED_WIDTH; x = (uint8_t)(x + 2u)) {
        OLED_DrawPixel(x, y, 1u);
        OLED_DrawPixel((uint8_t)(x + 1u), (uint8_t)(y + 1u), 1u);
    }
}

static void page_header(const char *title)
{
    px_text_c(2u, title, 1u, 0u);
    checker(10u);
}

static void spr7(uint8_t x, uint8_t y, const uint8_t *b, uint8_t inv)
{
    uint8_t r, c;

    for (r = 0; r < 7u; r++) {
        uint8_t v = b[r];

        if (v == 0u) continue;
        for (c = 0; c < 7u; c++) {
            if (v & (uint8_t)(1u << c)) {
                OLED_DrawPixel((uint8_t)(x + c), (uint8_t)(y + r), inv ? 0u : 1u);
            }
        }
    }
}

static void spr5(uint8_t x, uint8_t y, const uint8_t *b, uint8_t inv)
{
    uint8_t r, c;

    for (r = 0; r < 5u; r++) {
        uint8_t v = b[r];

        for (c = 0; c < 5u; c++) {
            if (v & (uint8_t)(1u << c)) {
                OLED_DrawPixel((uint8_t)(x + c), (uint8_t)(y + r), inv ? 0u : 1u);
            }
        }
    }
}

/* 7x7 icons, bit 0 of each row = left column */
static const uint8_t ico_ball[7]  = { 0x1C, 0x3E, 0x7F, 0x7F, 0x7F, 0x3E, 0x1C };
static const uint8_t ico_bars[7]  = { 0x00, 0x20, 0x20, 0x28, 0x28, 0x2A, 0x2A };
static const uint8_t ico_flag[7]  = { 0x3F, 0x3F, 0x3F, 0x01, 0x01, 0x01, 0x01 };
static const uint8_t ico_cup[7]   = { 0x7F, 0x5D, 0x3E, 0x1C, 0x1C, 0x1C, 0x3E };
/* 4-wide cursor arrow stored in a 7-wide slot */
static const uint8_t ico_arrow[7] = { 0x01, 0x03, 0x07, 0x0F, 0x03, 0x01, 0x00 };
static const uint8_t spr_sun[7]   = { 0x08, 0x2A, 0x1C, 0x7F, 0x1C, 0x2A, 0x08 };
static const uint8_t spr_lock[7]  = { 0x41, 0x22, 0x14, 0x08, 0x14, 0x22, 0x41 };
static const uint8_t spr_exit[7]  = { 0x7E, 0x7E, 0x7E, 0x02, 0x02, 0x02, 0x0F };
static const uint8_t spr_ball[5]  = { 0x0E, 0x1F, 0x1F, 0x1F, 0x0E };
static const uint8_t spr_gem[5]   = { 0x04, 0x0E, 0x1F, 0x0E, 0x04 };

/* key-cap chip: outlined box + label, or filled white box + black label */
static uint8_t chip_w(const char *s)
{
    return (uint8_t)(slen(s) * 6u + 7u);
}

static void chip(uint8_t x, uint8_t y, const char *s, uint8_t inv)
{
    uint8_t w = chip_w(s);

    if (inv) rrect(x, y, w, 9u, 1u);
    else     rframe(x, y, w, 9u);
    px_text((uint8_t)(x + 4u), (uint8_t)(y + 1u), s, 1u, inv);
}

/* centred single hint: [chip] TEXT */
static void hint1(uint8_t y, const char *c, const char *t)
{
    uint8_t w = chip_w(c), i = text_ink(t);
    uint8_t total = (uint8_t)(w + 4u + i);
    uint8_t x = (uint8_t)((OLED_WIDTH - total) / 2u);

    chip(x, y, c, 0u);
    px_text((uint8_t)(x + w + 4u), (uint8_t)(y + 1u), t, 1u, 0u);
}

/* left group at x=4, right group right-aligned to x=124 */
static void hints2(uint8_t y, const char *c1, const char *t1,
                   const char *c2, const char *t2)
{
    uint8_t w1 = chip_w(c1), i1 = text_ink(t1);
    uint8_t w2 = chip_w(c2), i2 = text_ink(t2);
    uint8_t x2 = (uint8_t)(121u - i2 - w2);

    chip(4u, y, c1, 0u);
    px_text((uint8_t)(4u + w1 + 4u), (uint8_t)(y + 1u), t1, 1u, 0u);
    chip(x2, y, c2, 0u);
    px_text((uint8_t)(x2 + w2 + 4u), (uint8_t)(y + 1u), t2, 1u, 0u);
}

/* dashed / solid gate bars: 3 bars of 2 px in an 8 px cell column */
static void draw_gate(uint8_t x, uint8_t y, uint8_t h, uint8_t open)
{
    uint8_t i, yy;

    for (i = 0; i < 3u; i++) {
        uint8_t gx = (uint8_t)(x + i * 3u);

        if (!open) {
            OLED_FillRect(gx, y, 2u, h, 1u);
        } else {
            for (yy = 0; yy < h; yy = (uint8_t)(yy + 3u)) {
                uint8_t hh = (uint8_t)(h - yy);
                OLED_FillRect(gx, (uint8_t)(y + yy), 2u, hh >= 2u ? 2u : hh, 1u);
            }
        }
    }
}

static uint8_t blink_phase(void)
{
    return (uint8_t)((ms_now() >> 8) & 1u);     /* ~0.5 s period */
}

static void draw_ball(int16_t cx, int16_t cy)
{
    spr5((uint8_t)(cx - 2), (uint8_t)(cy - 2), spr_ball, 0u);
}

static void draw_gem(uint8_t cx, uint8_t cy, uint8_t phase)
{
    uint8_t x = (uint8_t)(cx * CELL + 2u), y = (uint8_t)(cy * CELL + 2u);

    spr5(x, y, spr_gem, 0u);
    if (phase) OLED_DrawPixel((uint8_t)(x + 2u), (uint8_t)(y + 2u), 0u);
}

static void draw_exit(uint8_t cx, uint8_t cy, uint8_t open, uint8_t phase)
{
    uint8_t x = (uint8_t)(cx * CELL), y = (uint8_t)(cy * CELL);

    if (!open) {
        spr7(x, y, spr_lock, 0u);               /* X = "collect the gems first" */
    } else if (phase) {
        rrect(x, y, 8u, 7u, 1u);
        spr7(x, y, spr_exit, 1u);
    } else {
        spr7(x, y, spr_exit, 0u);
    }
}

/*------- Sensor layer: tilt -------*/

/* integer square root (floor), used once per zeroing */
static int16_t tilt_isqrt(uint32_t v)
{
    uint32_t r = 0, bit = 1UL << 30;

    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else              r >>= 1;
        bit >>= 2;
    }
    return (int16_t)r;
}

/* Capture the attitude the player holds the board in (the gravity vector in
 * the chip frame) and pre-compute its direction; tilt_read() reports the
 * board's rotation relative to this pose.  Call with the raw ax/ay/az. */
static void tilt_set_zero(int16_t ax, int16_t ay, int16_t az)
{
    int32_t m = (int32_t)ax * ax + (int32_t)ay * ay + (int32_t)az * az;
    int32_t gxy;
    int16_t g = tilt_isqrt((uint32_t)m);

    if (g < 256) g = 256;           /* dead sensor: keep the divisors sane */
    acc_zero_x = ax; acc_zero_y = ay; acc_zero_z = az;
    acc_zero_g = g;
    acc_unit_x = (int16_t)(((int32_t)ax * 1024L) / g);
    acc_unit_y = (int16_t)(((int32_t)ay * 1024L) / g);
    acc_unit_z = (int16_t)(((int32_t)az * 1024L) / g);
    /* roll about the viewing axis only has |g_xy| = g*cos(recline) to work
     * with; dividing by (|g_xy|^2/g) keeps its angular gain exact, clamped at
     * g/2 so a board lying almost flat does not amplify noise into a roll */
    gxy = (int32_t)(((int32_t)ax * ax + (int32_t)ay * ay) / g);
    if (gxy < (int32_t)g / 2) gxy = (int32_t)g / 2;
    acc_zero_gxy = (int16_t)gxy;
}

static uint8_t tilt_read(int16_t *tx, int16_t *ty, int16_t *rax, int16_t *ray)
{
    int16_t ax, ay, az;
    int32_t sx, sz, t;

    if (!QMI8658B_ReadAccel(&ax, &ay, &az)) return 0u;
    if (rax) *rax = ax;
    if (ray) *ray = ay;

    /* s = (g x g0): the board's rotation vector relative to zero.  The unit
     * vector is Q10 and g raw, so both results are Q10 sines of the real
     * angles: sx = pitch (+ = down), sz = roll (+ = right). */
    sx = ((int32_t)ay * acc_unit_z - (int32_t)az * acc_unit_y) / (int32_t)acc_zero_g;
    sz = ((int32_t)ax * acc_unit_y - (int32_t)ay * acc_unit_x) / (int32_t)acc_zero_gxy;

    if (sx > TILT_DEAD)       sx -= TILT_DEAD;
    else if (sx < -TILT_DEAD) sx += TILT_DEAD;
    else                      sx = 0;
    if (sz > TILT_DEAD)       sz -= TILT_DEAD;
    else if (sz < -TILT_DEAD) sz += TILT_DEAD;
    else                      sz = 0;

    t = (sz * 256L) / TILT_FULL;    /* roll -> screen x */
    if (t > 256) t = 256; else if (t < -256) t = -256;
    *tx = (int16_t)t;
    t = (sx * 256L) / TILT_FULL;    /* pitch -> screen y */
    if (t > 256) t = 256; else if (t < -256) t = -256;
    *ty = (int16_t)t;
#if TILT_SWAP_XY
    {
        int16_t tmp = *tx;
        *tx = *ty;
        *ty = tmp;
    }
#endif
#if TILT_SIGN_X < 0
    *tx = (int16_t)(-*tx);
#endif
#if TILT_SIGN_Y < 0
    *ty = (int16_t)(-*ty);
#endif
    return 1u;
}

/*------- Sensor layer: OPT1 light / proximity -> shade (gate open) -------*/

static void opt_reset(void)
{
    ps_idle   = 0xFFFFu;
    als_amb   = 0u;
    shade     = 0u;
    shade_cnt = 0u;
    shade_edge = 0u;
    opt_cal   = 0u;
    if (!opt_ok) shade = 1u;        /* no sensor: gates stay open */
}

/*
 * Baselines: ps_idle = slow minimum of the proximity count, als_amb = slow
 * maximum of the ambient channel.  "Covered" = proximity clearly above idle
 * (a hand within a few cm) OR ambient light collapsed (finger right on the
 * window).  Three consecutive agreeing polls are required, so a single noisy
 * conversion cannot toggle a gate.
 */
static void opt_poll(void)
{
    uint16_t ps, als0, als1;
    uint8_t  cov;

    if (!opt_ok) { shade = 1u; return; }
    if (!RPR0521RS_ReadPS(&ps)) return;
    (void)RPR0521RS_ReadAls(&als0, &als1);

    if (opt_cal < 12u) {
        if (ps < ps_idle) ps_idle = ps;
        if (als0 > als_amb) als_amb = als0;
        opt_cal++;
        return;
    }

    if (ps < ps_idle) ps_idle = ps;
    else ps_idle = (uint16_t)(ps_idle + ((ps - ps_idle) >> 7));

    if (als0 > als_amb) {
        als_amb = als0;
    } else {
        uint16_t d = (uint16_t)(als_amb - als0);
        uint16_t step = (uint16_t)(d >> 7);
        als_amb = (uint16_t)(als_amb - (step ? step : 1u));
        if (als_amb < als0) als_amb = als0;
    }

    cov = 0u;
    if (ps > (uint16_t)(ps_idle * 4u + 200u) && ps > (uint16_t)(ps_idle + 120u)) cov = 1u;
    if (als_amb >= 60u && als0 < (uint16_t)(als_amb / 3u)) cov = 1u;

    if (cov == shade) {
        shade_cnt = 0u;
    } else if (++shade_cnt >= 3u) {
        shade = cov;
        shade_cnt = 0u;
        shade_edge = 1u;
    }
}

/*------- Level data -------*/

static void level_load(uint8_t n)
{
    uint8_t r, c;

    for (r = 0; r < ROWS; r++) {
        wall_bits[r] = 0u;
        door_bits[r] = 0u;
    }
    gems_total = 0u;
    gems_left  = 0u;
    exit_cx = 1u; exit_cy = 1u;
    start_cx = 1u; start_cy = 1u;

    for (r = 0; r < ROWS; r++) {
        const char *row = level_maps[n - 1u][r];

        for (c = 0; c < COLS; c++) {
            char ch = row[c];
            uint16_t m = (uint16_t)(1u << c);

            if (ch == '#') {
                wall_bits[r] |= m;
            } else if (ch == 'D') {
                door_bits[r] |= m;
            } else if (ch == 'o') {
                if (gems_total < MAX_GEMS) {
                    gem_cx[gems_total] = c;
                    gem_cy[gems_total] = r;
                    gem_on[gems_total] = 1u;
                    gems_total++;
                }
            } else if (ch == 'S') {
                start_cx = c; start_cy = r;
            } else if (ch == 'E') {
                exit_cx = c; exit_cy = r;
            }
        }
    }
    gems_left = gems_total;
}

static void ball_reset(void)
{
    bx = (int16_t)((uint16_t)(start_cx * CELL + 4u) * 256u);
    by = (int16_t)((uint16_t)(start_cy * CELL + 4u) * 256u);
    vx = 0;
    vy = 0;
    time_total_ms = (uint16_t)(diff_time[difficulty] * 1000u);
    time_left_ms  = time_total_ms;
    bump_until    = 0u;
}

/* Collision box around the ball centre (1/256 px units): a 3 x 3 px square
 * (HIT_HALF 384 = 1.5 px each way), smaller than the 5 px sprite.
 *
 * The box is square on purpose.  It must touch the floor when the ball rests
 * on it (centre = floor - HIT_HALF): as soon as the ball dips into a floor
 * hole its box overlaps the floor row below, the sideways move is blocked by
 * the hole's wall cell and the ball is committed to the hole instead of
 * skating across a 1-cell opening at speed.  (A box that is slimmer across the
 * travel direction floats above the floor and lets the ball slip past holes.)
 * An 8 px corridor leaves 5 px of usable centre line; the funnel below and
 * the lip capture do the fine aiming. */
#define HIT_HALF    384   /* 1.5 px: hit box is 3 x 3 px */
#define FUNNEL_STEP 192   /* max auto-nudge toward an opening, 0.75 px/frame */

static uint8_t solid_cell(uint8_t cx, uint8_t cy, uint8_t door_open)
{
    uint16_t m = (uint16_t)(1u << cx);

    if (wall_bits[cy] & m) return 1u;
    if (!door_open && (door_bits[cy] & m)) return 1u;
    return 0u;
}

static uint8_t box_hits(int16_t x, int16_t y, uint8_t door_open)
{
    uint8_t cx0, cx1, cy0, cy1, cx, cy;

    if (x < HIT_HALF || y < HIT_HALF ||
        x > (int16_t)((COLS * CELL) * 256u - 1u - HIT_HALF) ||
        y > (int16_t)((ROWS * CELL) * 256u - 1u - HIT_HALF))
        return 1u;

    cx0 = (uint8_t)(((uint16_t)(x - HIT_HALF) >> 8) >> 3);
    cx1 = (uint8_t)(((uint16_t)(x + HIT_HALF - 1) >> 8) >> 3);
    cy0 = (uint8_t)(((uint16_t)(y - HIT_HALF) >> 8) >> 3);
    cy1 = (uint8_t)(((uint16_t)(y + HIT_HALF - 1) >> 8) >> 3);

    for (cy = cy0; cy <= cy1; cy++) {
        for (cx = cx0; cx <= cx1; cx++) {
            if (solid_cell(cx, cy, door_open)) return 1u;
        }
    }
    return 0u;
}

/* 1 if the ball box overlaps any gate cell (used to let a ball that is already
 * inside a gate roll out if the hand leaves OPT1 mid-crossing) */
static uint8_t box_overlaps_door(int16_t x, int16_t y)
{
    uint8_t cx0, cx1, cy0, cy1, cx, cy;

    if (x < HIT_HALF || y < HIT_HALF ||
        x > (int16_t)((COLS * CELL) * 256u - 1u - HIT_HALF) ||
        y > (int16_t)((ROWS * CELL) * 256u - 1u - HIT_HALF))
        return 0u;

    cx0 = (uint8_t)(((uint16_t)(x - HIT_HALF) >> 8) >> 3);
    cx1 = (uint8_t)(((uint16_t)(x + HIT_HALF - 1) >> 8) >> 3);
    cy0 = (uint8_t)(((uint16_t)(y - HIT_HALF) >> 8) >> 3);
    cy1 = (uint8_t)(((uint16_t)(y + HIT_HALF - 1) >> 8) >> 3);

    for (cy = cy0; cy <= cy1; cy++) {
        for (cx = cx0; cx <= cx1; cx++) {
            if (door_bits[cy] & (uint16_t)(1u << cx)) return 1u;
        }
    }
    return 0u;
}

/* Funnel: the ball is pressed against a wall lip (solid cell in the row it is
 * trying to enter) but an opening exists within one cell left/right of it.
 * Nudge the ball sideways toward that opening's centre line until the vertical
 * move is free.  Only called while the player is actually pushing down, so it
 * never moves the ball on its own. */
static void funnel_v(uint8_t door_open, uint8_t down, int16_t probe_y)
{
    /* probe_y is the position the blocked step wanted to reach, so its leading
     * edge is already inside the wall row even when the resting ball stops a
     * fraction of a pixel short of it */
    int16_t edge = (int16_t)(down ? probe_y + HIT_HALF : probe_y - HIT_HALF);
    int16_t target, step, bestd = 0x7FFF;
    uint8_t row, bcx, g, best = 0xFFu;

    if (edge < 0 || edge >= (int16_t)(ROWS * CELL * 256u)) return;
    row = (uint8_t)(((uint16_t)edge >> 8) >> 3);
    bcx = (uint8_t)(((uint16_t)bx) >> 11);
    /* keep going even when the centre column is open: the box can still be
     * catching the lip of the neighbouring wall cell (partial alignment) and
     * must be pulled onto the opening's centre line.  When no opening is in
     * reach every candidate is solid and the loop leaves best = none. */

    for (g = 0; g < 3u; g++) {
        int16_t col = (int16_t)bcx + (int16_t)g - 1;

        if (col < 0 || col >= (int16_t)COLS) continue;
        if (solid_cell((uint8_t)col, row, door_open)) continue;
        target = (int16_t)((uint16_t)col * (CELL * 256u) + 4u * 256u);
        step = (int16_t)(target - bx);
        if (step < 0) step = (int16_t)(-step);
        if (step < bestd) { bestd = step; best = (uint8_t)col; }
    }
    if (best == 0xFFu) return;

    target = (int16_t)((uint16_t)best * (CELL * 256u) + 4u * 256u);
    step = (int16_t)(target - bx);
    if (step > FUNNEL_STEP)       step = FUNNEL_STEP;
    else if (step < -FUNNEL_STEP) step = -FUNNEL_STEP;
    if (step == 0) return;
    if (!box_hits((int16_t)(bx + step), by, door_open)) bx = (int16_t)(bx + step);

    /* the player is pushing vertically at a lip: bleed sideways speed so the
     * funnel wins and the ball settles into the opening */
    vx = (int16_t)(vx - (vx >> 1));
}

static void funnel_h(uint8_t door_open, uint8_t right, int16_t probe_x, uint8_t calm_v)
{
    int16_t edge = (int16_t)(right ? probe_x + HIT_HALF : probe_x - HIT_HALF);
    int16_t target, step, bestd = 0x7FFF;
    uint8_t col, bcy, g, best = 0xFFu;

    if (!calm_v) return;        /* do not pull sideways while dropping/rising */
    if (edge < 0) return;
    if ((uint16_t)edge >= (uint16_t)(COLS * CELL * 256u)) return;
    col = (uint8_t)(((uint16_t)edge >> 8) >> 3);
    bcy = (uint8_t)(((uint16_t)by) >> 11);
    /* same as funnel_v: a partly aligned ball must still be centred on its
     * own opening; solid candidates are skipped inside the loop */

    for (g = 0; g < 3u; g++) {
        int16_t row = (int16_t)bcy + (int16_t)g - 1;

        if (row < 0 || row >= (int16_t)ROWS) continue;
        if (solid_cell(col, (uint8_t)row, door_open)) continue;
        target = (int16_t)((uint16_t)row * (CELL * 256u) + 4u * 256u);
        step = (int16_t)(target - by);
        if (step < 0) step = (int16_t)(-step);
        if (step < bestd) { bestd = step; best = (uint8_t)row; }
    }
    if (best == 0xFFu) return;

    target = (int16_t)((uint16_t)best * (CELL * 256u) + 4u * 256u);
    step = (int16_t)(target - by);
    if (step > FUNNEL_STEP)       step = FUNNEL_STEP;
    else if (step < -FUNNEL_STEP) step = -FUNNEL_STEP;
    if (step == 0) return;
    if (!box_hits(bx, (int16_t)(by + step), door_open)) by = (int16_t)(by + step);

    /* same for a horizontal lip: calm the vertical speed */
    vy = (int16_t)(vy - (vy >> 1));
}

/* 1 if the ball is within three cells of a gate cell (so the HUD lamp can blink
 * "cover the sensor" while the gate is still shut) */
static uint8_t near_closed_gate(void)
{
    uint8_t gx = (uint8_t)(((uint16_t)bx) >> 11);
    uint8_t gy = (uint8_t)(((uint16_t)by) >> 11);
    uint8_t r0 = (uint8_t)(gy > 3u ? gy - 3u : 0u);
    uint8_t r1 = (uint8_t)(gy + 3u < ROWS ? gy + 3u : ROWS - 1u);
    uint8_t c0 = (uint8_t)(gx > 3u ? gx - 3u : 0u);
    uint8_t c1 = (uint8_t)(gx + 3u < COLS ? gx + 3u : COLS - 1u);
    uint8_t r, c;

    for (r = r0; r <= r1; r++) {
        uint16_t m = door_bits[r];

        if (m == 0u) continue;
        for (c = c0; c <= c1; c++) {
            if (m & (uint16_t)(1u << c)) return 1u;
        }
    }
    return 0u;
}

/*------- Drawing: every page -------*/

static void draw_title(void)
{
    uint32_t ms = ((uint32_t)(uint16_t)(tick_now() - title_t0) * (uint32_t)tick_us) / 1000UL;
    uint16_t t = (uint16_t)(ms % 4800UL);
    uint8_t  i, covered, lamp_inv, ball_x;

    OLED_Clear();

    px_text_c(2u, "TILT MAZE", 2u, 0u);         /* y = 2..15 */

    /* --- attract loop: ball -> shut gate -> lamp lights -> gate opens -> gem */
    covered = (uint8_t)((t >= 1700u) && (t < 3900u));

    OLED_FillRect(0u, 46u, 128u, 1u, 1u);       /* floor */
    for (i = 0; i < 128u; i = (uint8_t)(i + 2u)) OLED_DrawPixel(i, 47u, 1u);

    draw_gate(88u, 30u, 15u, covered);          /* gate bars: rows 30..44 */

    if (t < 1300u)       ball_x = (uint8_t)(18u + ((uint32_t)t * 60u) / 1300u);
    else if (t < 2100u)  ball_x = 78u;
    else if (t < 3100u)  ball_x = (uint8_t)(78u + ((uint32_t)(t - 2100u) * 26u) / 1000u);
    else                 ball_x = 104u;
    draw_ball((int16_t)ball_x, 42);

    /* lamp icon above the gate: pulses while the ball waits, solid while covered */
    if (t >= 1300u && t < 1700u) lamp_inv = (uint8_t)(((t - 1300u) / 130u) & 1u);
    else                         lamp_inv = covered;
    if (lamp_inv) {
        rrect(103u, 19u, 9u, 9u, 1u);
        spr7(104u, 20u, spr_sun, 1u);
    } else {
        spr7(104u, 20u, spr_sun, 0u);
    }

    /* gem at the end of the run */
    spr5(114u, 40u, spr_gem, 0u);
    if (t >= 3100u && (((t - 3100u) / 140u) & 1u)) {
        OLED_DrawPixel(116u, 36u, 1u);
        OLED_DrawPixel(110u, 41u, 1u);
        OLED_DrawPixel(122u, 41u, 1u);
    }

    /* blinking PRESS OK bar */
    if (((ms / 500UL) & 1u) == 0u) {
        rrect(30u, 51u, 68u, 12u, 1u);
        px_text_c(53u, "PRESS OK", 1u, 1u);
    }
}

static void draw_menu(void)
{
    uint8_t i;

    OLED_Clear();
    px_text_c(2u, "TILT MAZE", 1u, 0u);
    checker(10u);

    for (i = 0; i < 5u; i++) {
        uint8_t y = (uint8_t)(14u + i * 8u);
        uint8_t sel = (uint8_t)(i == menu_sel);
        const char *label = menu_items[i];

        if (sel) {
            rrect(3u, y, 122u, 8u, 1u);
            spr7(5u, y, ico_arrow, 1u);
        }
        if (i == 0u)      spr7(14u, y, ico_ball, sel);
        else if (i == 1u) spr7(14u, y, ico_bars, sel);
        else if (i == 2u) spr7(14u, y, ico_flag, sel);
        else if (i == 3u) spr7(14u, y, ico_cup, sel);
        else              px_text(15u, y, "?", 1u, sel);
        px_text(24u, y, label, 1u, sel);
    }

    chip(16u, 55u, "OK", 0u);
    px_text(39u, 56u, "SELECT", 1u, 0u);
    px_text(88u, 56u, "UP/DN", 1u, 0u);
}

static void draw_diff(void)
{
    uint8_t i;

    OLED_Clear();
    page_header("DIFFICULTY");

    for (i = 0; i < 3u; i++) {
        uint8_t x = (uint8_t)(2u + i * 42u);        /* cards 40 wide: 2, 44, 86 */
        uint8_t sel = (uint8_t)(i == diff_sel);
        uint8_t ink = text_ink(diff_name[i]);
        char tb[4];
        uint16_t s = diff_time[i];

        tb[0] = (char)('0' + (s / 10u) % 10u);
        tb[1] = (char)('0' + s % 10u);
        tb[2] = 's';
        tb[3] = '\0';

        if (sel) rrect(x, 14u, 40u, 38u, 1u);
        else     rframe(x, 14u, 40u, 38u);

        spr7((uint8_t)(x + 16u), 18u, ico_bars, sel);
        px_text((uint8_t)(x + (uint8_t)((40u - ink) / 2u)), 28u, diff_name[i], 1u, sel);
        px_text((uint8_t)(x + 11u), 38u, tb, 1u, sel);
    }

    hints2(55u, "OK", "SELECT", "RA1", "BACK");
}

static void draw_levels(void)
{
    uint8_t i;

    OLED_Clear();
    page_header("SELECT LEVEL");

    for (i = 0; i < TOTAL_LEVELS; i++) {
        uint8_t col = (uint8_t)(i % 3u), row = (uint8_t)(i / 3u);
        uint8_t x = (uint8_t)(6u + col * 40u);
        uint8_t y = (uint8_t)(14u + row * 19u);
        uint8_t sel = (uint8_t)(i == lvl_sel);
        char nb[2];

        nb[0] = (char)('1' + i);
        nb[1] = '\0';

        if (sel) rrect(x, y, 36u, 17u, 1u);
        else     rframe(x, y, 36u, 17u);
        px_text((uint8_t)(x + 13u), (uint8_t)(y + 2u), nb, 2u, sel);
    }

    hints2(55u, "OK", "START", "RA1", "BACK");
}

static void draw_records(void)
{
    uint8_t i;

    OLED_Clear();
    page_header("BEST SCORES");

    for (i = 0; i < 3u; i++) {
        uint8_t y = (uint8_t)(19u + i * 12u);
        char b[6];

        if (i == (uint8_t)difficulty) spr7(4u, y, ico_arrow, 0u);
        spr7(16u, y, ico_bars, 0u);
        px_text(28u, y, diff_name[i], 1u, 0u);
        fmt4(hi_all[i], b);
        px_text_r(124u, y, b, 1u, 0u);
    }

    hint1(55u, "OK", "BACK");
}

static void draw_help(void)
{
    char hb[10];

    OLED_Clear();
    hb[0] = 'H'; hb[1] = 'E'; hb[2] = 'L'; hb[3] = 'P';
    hb[4] = ' '; hb[5] = (char)('1' + help_pg); hb[6] = '/'; hb[7] = '4'; hb[8] = '\0';
    px_text_c(2u, hb, 1u, 0u);
    px_text(6u, 2u, "<", 1u, 0u);
    px_text(116u, 2u, ">", 1u, 0u);
    checker(10u);

    if (help_pg == 0u) {
        px_text_c(17u, "ROLL OVER EVERY GEM", 1u, 0u);
        px_text_c(28u, "THEN REACH THE FLAG", 1u, 0u);
        px_text_c(39u, "BEFORE TIME RUNS OUT", 1u, 0u);
    } else if (help_pg == 1u) {
        px_text_c(15u, "TILT = ROLL BALL", 1u, 0u);
        px_text_c(25u, "COVER SENSOR", 1u, 0u);
        px_text_c(35u, "= OPEN GATE", 1u, 0u);
        px_text_c(45u, "RA1 = PAUSE", 1u, 0u);
    } else if (help_pg == 2u) {
        int16_t tx = 0, ty = 0, rax = 0, ray = 0;
        char lb[18];

        (void)tilt_read(&tx, &ty, &rax, &ray);
        rframe(20u, 13u, 88u, 30u);
        OLED_DrawPixel(64u, 28u, 1u);
        draw_ball((int16_t)(64 + (tx * 36L) / 256L), (int16_t)(28 + (ty * 8L) / 256L));
        fmt_xy(lb, rax, ray);
        px_text_c(46u, lb, 1u, 0u);
    } else {
        /* SENSOR TEST: raw PS / ALS counts + the gate state they produce */
        uint16_t ps = 0, al0 = 0, al1 = 0;
        char sb[24];
        uint8_t n = 0;

        if (opt_ok) {
            (void)RPR0521RS_ReadPS(&ps);
            (void)RPR0521RS_ReadAls(&al0, &al1);
        }
        sb[n++] = 'P'; sb[n++] = 'S'; sb[n++] = ' ';
        fmt4(ps, &sb[n]); n = (uint8_t)(n + 4u);
        sb[n++] = ' '; sb[n++] = ' ';
        sb[n++] = 'A'; sb[n++] = 'L'; sb[n++] = 'S'; sb[n++] = ' ';
        fmt4(al0, &sb[n]); n = (uint8_t)(n + 4u);
        sb[n] = '\0';
        px_text_c(15u, sb, 1u, 0u);

        if (!opt_ok) {
            px_text_c(30u, "OPT1 NOT FOUND", 1u, 0u);
            px_text_c(44u, "GATES STAY OPEN", 1u, 0u);
        } else {
            /* lamp icon + test gate, both driven by the live shade state */
            if (shade) {
                rrect(33u, 29u, 9u, 9u, 1u);
                spr7(34u, 30u, spr_sun, 1u);
            } else {
                spr7(34u, 30u, spr_sun, 0u);
            }
            draw_gate(74u, 26u, 15u, shade);
            if (shade) {
                rrect(29u, 42u, 70u, 11u, 1u);
                px_text_c(44u, "GATE OPEN", 1u, 1u);
            } else {
                px_text_c(44u, "GATE SHUT", 1u, 0u);
            }
        }
    }

    hint1(55u, "OK", "BACK");
}

static void draw_ready(void)
{
    uint8_t i;

    OLED_Clear();

    {
        char b[8];
        b[0] = 'L'; b[1] = 'E'; b[2] = 'V'; b[3] = 'E'; b[4] = 'L'; b[5] = ' ';
        b[6] = (char)('0' + level); b[7] = '\0';
        px_text_c(0u, b, 2u, 0u);               /* y = 0..13 */
    }

    {
        char d[16];
        const char *nm = diff_name[difficulty];
        uint8_t n = 0;
        uint16_t s = diff_time[difficulty];

        while (nm[n] != '\0') { d[n] = nm[n]; n++; }
        d[n++] = ' '; d[n++] = ' ';
        d[n++] = (char)('0' + (s / 10u) % 10u);
        d[n++] = (char)('0' + s % 10u);
        d[n++] = 's';
        d[n] = '\0';
        px_text_c(15u, d, 1u, 0u);              /* y = 15..21 */
    }

    if (rd_phase == 0u) {
        uint8_t ph = (uint8_t)((ms_now() >> 7) % 3UL);

        px_text_c(29u, "HOLD STILL", 2u, 0u);   /* y = 29..42: zero = this pose */
        for (i = 0; i < 3u; i++) {
            uint8_t dx = (uint8_t)(52u + i * 12u);

            if (i == ph) OLED_FillRect(dx, 46u, 4u, 4u, 1u);
            else         OLED_FillRect((uint8_t)(dx + 1u), 47u, 2u, 2u, 1u);
        }
    } else {
        char dg[2];

        dg[0] = (char)('0' + rd_count);
        dg[1] = '\0';
        px_text((uint8_t)((128u - 15u) / 2u), 24u, dg, 3u, 0u);   /* 15 x 21 px, y 24..44 */
        px_text_c(47u, "TILT TO ROLL", 1u, 0u);                   /* y = 47..53 */
    }

    hint1(55u, "OK", "SKIP");
}

static void draw_hud(void)
{
    char b[8];
    uint8_t i, tf;

    b[0] = 'L'; b[1] = (char)('0' + level); b[2] = '\0';
    px_text(2u, 57u, b, 1u, 0u);                    /* rows 57..63 */

    spr5(18u, 58u, spr_gem, 0u);
    b[0] = (char)('0' + (gems_left > 9u ? 9u : gems_left)); b[1] = '\0';
    px_text(25u, 57u, b, 1u, 0u);

    if (!opt_ok) {
        px_text(34u, 57u, "x", 1u, 0u);             /* no OPT1 fitted */
    } else if (shade || (near_closed_gate() && blink_phase())) {
        rrect(32u, 56u, 9u, 9u, 1u);                /* gate open / "cover me" blink */
        spr7(33u, 57u, spr_sun, 1u);
    } else {
        spr7(33u, 57u, spr_sun, 0u);
    }

    /* time bar: dotted track 45..100, solid fill from the left */
    for (i = 0; i < 56u; i = (uint8_t)(i + 2u)) OLED_DrawPixel((uint8_t)(45u + i), 60u, 1u);
    tf = (uint8_t)(((uint32_t)time_left_ms * 56UL) / time_total_ms);
    if (tf > 0u && !(time_left_ms <= 5000u && blink_phase()))
        OLED_FillRect(45u, 57u, tf, 7u, 1u);        /* flashes when <= 5 s left */

    fmt4(score, b);
    px_text(104u, 57u, b, 1u, 0u);                  /* x 104..126 */
}

static void draw_play(void)
{
    uint8_t r, c, i, ph;

    ph = blink_phase();
    OLED_Clear();

    for (r = 0; r < ROWS; r++) {
        uint16_t wm = wall_bits[r], dm = door_bits[r];

        for (c = 0; c < COLS; c++) {
            uint16_t m = (uint16_t)(1u << c);
            uint8_t px = (uint8_t)(c * CELL), py = (uint8_t)(r * CELL);

            if (wm & m)      OLED_FillRect(px, py, 7u, 7u, 1u);
            else if (dm & m) draw_gate(px, py, 7u, shade);
        }
    }

    for (i = 0; i < gems_total; i++) {
        if (gem_on[i]) draw_gem(gem_cx[i], gem_cy[i], ph);
    }

    draw_exit(exit_cx, exit_cy, (uint8_t)(gems_left == 0u), ph);
    draw_ball((int16_t)(bx >> 8), (int16_t)(by >> 8));
    draw_hud();
}

static void draw_pause(void)
{
    uint8_t i;

    /* keep the maze behind, wipe only the panel area */
    OLED_FillRect(12u, 4u, 104u, 57u, 0u);
    rframe(12u, 4u, 104u, 57u);
    rrect(14u, 6u, 100u, 10u, 1u);
    px_text_c(8u, "PAUSED", 1u, 1u);                /* y = 8..14 */

    for (i = 0; i < 4u; i++) {
        uint8_t y = (uint8_t)(20u + i * 9u);        /* 20, 29, 38, 47 */
        uint8_t sel = (uint8_t)(i == pause_sel);

        if (sel) {
            rrect(15u, y, 98u, 8u, 1u);
            spr7(18u, y, ico_arrow, 1u);
        }
        px_text(28u, y, pause_items[i], 1u, sel);
    }
}

static void draw_clear(void)
{
    char b[24];
    uint8_t last = (uint8_t)(level >= TOTAL_LEVELS);
    uint8_t n, k;

    OLED_Clear();

    if (clear_record) {
        px_text_c(2u, "NEW RECORD!", 1u, 0u);
    } else if (last) {
        px_text_c(2u, "ALL LEVELS DONE", 1u, 0u);
    } else {
        n = 0;
        b[n++] = 'L'; b[n++] = 'E'; b[n++] = 'V'; b[n++] = 'E'; b[n++] = 'L'; b[n++] = ' ';
        b[n++] = (char)('0' + level); b[n++] = ' ';
        b[n++] = 'C'; b[n++] = 'L'; b[n++] = 'E'; b[n++] = 'A'; b[n++] = 'R'; b[n] = '\0';
        px_text_c(2u, b, 1u, 0u);
    }

    px_text_c(12u, last ? "ALL CLEAR!" : "CLEAR!", 2u, 0u);     /* y = 12..25 */

    /* "GEMS +30  TIME +150" */
    n = 0;
    b[n++] = 'G'; b[n++] = 'E'; b[n++] = 'M'; b[n++] = 'S'; b[n++] = ' '; b[n++] = '+';
    b[n++] = (char)('0' + (clear_gems / 10u) % 10u);
    b[n++] = (char)('0' + clear_gems % 10u);
    b[n++] = ' '; b[n++] = ' ';
    b[n++] = 'T'; b[n++] = 'I'; b[n++] = 'M'; b[n++] = 'E'; b[n++] = ' '; b[n++] = '+';
    b[n++] = (char)('0' + (clear_time / 100u) % 10u);
    b[n++] = (char)('0' + (clear_time / 10u) % 10u);
    b[n++] = (char)('0' + clear_time % 10u);
    b[n] = '\0';
    px_text_c(28u, b, 1u, 0u);                      /* y = 28..34 */

    px_text_c(37u, "CLEAR +100", 1u, 0u);           /* y = 37..43 */

    fmt4(score, b);
    b[5] = '\0';
    for (k = 5u; k > 0u; k--) b[k + 5u] = b[k - 1u];
    b[11] = '\0';
    b[0] = 'S'; b[1] = 'C'; b[2] = 'O'; b[3] = 'R'; b[4] = 'E'; b[5] = ' ';
    px_text_c(46u, b, 1u, 0u);                      /* "SCORE 0000", y = 46..52 */

    if (last) hint1(55u, "OK", "MENU");
    else      hints2(55u, "OK", "NEXT", "RA1", "MENU");
}

static void draw_over(void)
{
    char b[24];
    uint8_t n;

    OLED_Clear();
    px_text_c(5u, "TIME UP!", 2u, 0u);              /* y = 5..18 */

    n = 0;
    b[n++] = 'L'; b[n++] = 'E'; b[n++] = 'V'; b[n++] = 'E'; b[n++] = 'L'; b[n++] = ' ';
    b[n++] = (char)('0' + level); b[n++] = ' '; b[n++] = ' ';
    b[n++] = 'S'; b[n++] = 'C'; b[n++] = 'O'; b[n++] = 'R'; b[n++] = 'E'; b[n++] = ' ';
    fmt4(score, &b[n]);
    n = (uint8_t)(n + 4u);
    b[n] = '\0';
    px_text_c(25u, b, 1u, 0u);                      /* y = 25..31 */

    if (new_record) {
        px_text_c(35u, "NEW RECORD!", 1u, 0u);
    } else {
        b[0] = 'B'; b[1] = 'E'; b[2] = 'S'; b[3] = 'T'; b[4] = ' ';
        fmt4(hi_score, &b[5]);
        px_text_c(35u, b, 1u, 0u);                  /* y = 35..41 */
    }

    hints2(52u, "OK", "RETRY", "RA1", "MENU");
}

/*------- Page transitions -------*/

static void draw_page(void)
{
    switch (page) {
    case PG_TITLE:   draw_title();   break;
    case PG_MENU:    draw_menu();    break;
    case PG_DIFF:    draw_diff();    break;
    case PG_LEVELS:  draw_levels();  break;
    case PG_RECORDS: draw_records(); break;
    case PG_HELP:    draw_help();    break;
    case PG_READY:   draw_ready();   break;
    case PG_PLAY:    draw_play();    break;
    case PG_PAUSE:   draw_pause();   break;
    case PG_CLEAR:   draw_clear();   break;
    default:         draw_over();    break;
    }
    OLED_Flush();
}

static void enter_title(void)
{
    page = PG_TITLE;
    title_t0 = tick_now();
    anim_next = tick_now();
    beep(TONE_MID, 12);
}

static void enter_menu(void)
{
    page = PG_MENU;
    menu_sel = 0;
    beep(TONE_MID, 12);
}

static void enter_ready(void)
{
    page = PG_READY;
    rd_phase = 0u;
    rd_count = 3u;
    cal_sx = 0;
    cal_sy = 0;
    cal_sz = 0;
    cal_n = 0u;
    opt_reset();
    beep(TONE_MID, 18);
    ready_deadline = (uint16_t)(tick_now() + ms_to_ticks(650u));
    ready_next_sample = tick_now();
}

static void begin_run(uint8_t start_level)
{
    score = 0;
    score_entry = 0;
    new_record = 0;
    level = start_level;
    hi_score = hi_load((uint8_t)difficulty);
    level_load(level);
    enter_ready();
}

static void start_play(void)
{
    ball_reset();
    shade_edge = 0u;
    page = PG_PLAY;
    beep(TONE_HI, 45);
    next_frame = (uint16_t)(tick_now() + ms_to_ticks(FRAME_MS));
    bump_until = 0u;
}

static void next_level(void)
{
    if (level >= TOTAL_LEVELS) {
        enter_menu();
        return;
    }
    score_entry = score;
    level++;
    level_load(level);
    enter_ready();
}

static void retry_level(void)
{
    score = score_entry;
    level_load(level);
    enter_ready();
}

/*------- Game logic -------*/

static void level_clear(void)
{
    uint16_t tb = (uint16_t)((time_left_ms / 1000u) * 5u);
    key_id_t ev;

    motor_stop();
    clear_gems = (uint16_t)(gems_total * 10u);
    clear_time = tb;
    score = (uint16_t)(score + 100u + tb);

    clear_record = 0u;
    if (score > hi_score) {
        hi_score = score;
        clear_record = 1u;
        new_record = 1u;
        hi_save((uint8_t)difficulty, score);
    }

    page = PG_CLEAR;
    draw_clear();
    OLED_Flush();
    beep(TONE_MID, 20);
    beep(TONE_MID, 20);
    beep(TONE_HI, 45);
    while (Keys_GetEvent(&ev)) { }      /* drop presses made during the jingle */
}

static void time_up(void)
{
    key_id_t ev;

    motor_stop();
    if (score > hi_score) {
        hi_score = score;
        new_record = 1u;
        hi_save((uint8_t)difficulty, score);
    }
    page = PG_OVER;
    draw_over();
    OLED_Flush();
    beep(TONE_LOW, 90);
    beep(TONE_BASS, 220);
    while (Keys_GetEvent(&ev)) { }
}

static void play_frame(void)
{
    int16_t tx = 0, ty = 0;
    int16_t vm;
    uint8_t hit = 0u;
    uint8_t mask;
    uint8_t door_open;
    uint8_t x_block, y_block;
    int16_t x_probe, y_probe;

    /* 1. tilt, joystick fallback, friction, speed cap */
    if (!tilt_read(&tx, &ty, 0, 0)) { tx = 0; ty = 0; }
    mask = Keys_Pressed();
    if (mask & (KEY_BIT(KEY_LEFT) | KEY_BIT(KEY_RIGHT) | KEY_BIT(KEY_UP) | KEY_BIT(KEY_DOWN))) {
        tx = 0; ty = 0;
        if (mask & KEY_BIT(KEY_LEFT))       tx = -256;
        else if (mask & KEY_BIT(KEY_RIGHT)) tx = 256;
        if (mask & KEY_BIT(KEY_UP))         ty = -256;
        else if (mask & KEY_BIT(KEY_DOWN))  ty = 256;
    }

    vx = (int16_t)(vx + (int16_t)(((int32_t)tx * (int32_t)diff_acc[difficulty]) >> 8));
    vy = (int16_t)(vy + (int16_t)(((int32_t)ty * (int32_t)diff_acc[difficulty]) >> 8));
    vx = (int16_t)(vx - (vx >> 4));
    vy = (int16_t)(vy - (vy >> 4));
    vm = (int16_t)diff_vmax[difficulty];
    if (vx > vm) vx = vm; else if (vx < -vm) vx = -vm;
    if (vy > vm) vy = vm; else if (vy < -vm) vy = -vm;

    /* 2. move one axis at a time so the ball slides along a wall it touches.
     * A gate that is already overlapped by the ball stays open until the ball
     * clears it, so releasing the sensor mid-crossing cannot trap the ball. */
    door_open = shade;
    if (!door_open && box_overlaps_door(bx, by)) door_open = 1u;

    x_block = 0u;
    y_block = 0u;
    x_probe = bx;
    y_probe = by;

    if (vx != 0) {
        int16_t nx = (int16_t)(bx + vx);

        if (box_hits(nx, by, door_open)) {
            if (vx > 160 || vx < -160) hit = 1u;
            if (tx > 32)       x_block = 1u;        /* pushing right */
            else if (tx < -32) x_block = 2u;        /* pushing left  */
            x_probe = nx;
            vx = 0;
        } else {
            bx = nx;
        }
    }
    if (vy != 0) {
        int16_t ny = (int16_t)(by + vy);

        if (box_hits(bx, ny, door_open)) {
            if (vy > 160 || vy < -160) hit = 1u;
            if (ty > 32)       y_block = 1u;        /* pushing down */
            else if (ty < -32) y_block = 2u;        /* pushing up   */
            y_probe = ny;
            vy = 0;
        } else {
            by = ny;
        }
    }

    /* funnel assist while pushing against a wall lip */
    if (y_block) funnel_v(door_open, (uint8_t)(y_block == 1u), y_probe);
    if (x_block) funnel_h(door_open, (uint8_t)(x_block == 1u), x_probe,
                          (uint8_t)(ty > -96 && ty < 96));

    /* 3. light sensor -> gate state */
    opt_poll();
    if (shade_edge) {
        shade_edge = 0u;
        if (shade) beep(TONE_MID, 12);
        else       beep(TONE_LOW, 8);
    }

    if (hit && (int16_t)(tick_now() - bump_until) >= 0) {
        bump_until = (uint16_t)(tick_now() + ms_to_ticks(180u));
        beep(TONE_LOW, 8);
        vibro(18u);
    }

    /* 4. gems and the exit, judged by which cell the ball centre is in */
    {
        uint8_t gx = (uint8_t)(((uint16_t)bx) >> 11);
        uint8_t gy = (uint8_t)(((uint16_t)by) >> 11);
        uint8_t i;

        for (i = 0; i < gems_total; i++) {
            if (gem_on[i] && gem_cx[i] == gx && gem_cy[i] == gy) {
                gem_on[i] = 0u;
                if (gems_left) gems_left--;
                score = (uint16_t)(score + 10u);
                beep(TONE_HI, 28);
                vibro(14u);
                break;
            }
        }

        if (gx == exit_cx && gy == exit_cy && gems_left == 0u) {
            level_clear();
            return;
        }
    }

    /* 5. clock */
    if (time_left_ms <= FRAME_MS) {
        time_left_ms = 0u;
        time_up();
        return;
    }
    time_left_ms = (uint16_t)(time_left_ms - FRAME_MS);
}

/*------- Entry point -------*/

void main(void)
{
    uint8_t boot_delay;

    score = 0;
    score_entry = 0;
    hi_score = 0;
    level = 1;
    new_record = 0;
    clear_record = 0;
    gems_total = 0;
    gems_left = 0;
    bx = 0; by = 0; vx = 0; vy = 0;
    tilt_set_zero(0, 2048, 0);
    motor_on = 0;
    opt_ok = 0u;
    shade = 0u;
    page = PG_TITLE;
    menu_sel = 0;
    diff_sel = (uint8_t)DIFF_NORMAL;
    lvl_sel = 0;
    pause_sel = 0;
    help_pg = 0;
    difficulty = DIFF_NORMAL;

    /* Motor gate off from the first instructions out of reset */
    Motor_Init();
    __delay_ms(50);

    /* RA3 (U3 amp input) and RC2 (buzzer) silent and driven low */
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

    /* I2C bus + OLED, then the boot splash while the sensors wake up */
    I2C_Init();
    if (!I2C_Probe(OLED_DEVICE_ADDR)) {
        I2C_SetClock(I2C_BUS_SAFE_HZ);
        I2C_BusRecover();
    }
    OLED_Init();
    title_t0 = 0u;
    draw_title();
    OLED_Flush();

    if (QMI8658B_Init() != 0u) {
        /* one quick reading as a provisional zero; READY re-calibrates */
        int16_t ax, ay, az;
        if (QMI8658B_ReadAccel(&ax, &ay, &az)) tilt_set_zero(ax, ay, az);
    }
    opt_ok = 0u;
    if (RPR0521RS_Init() != 0u) opt_ok = 1u;

    /* Keys, Timer0 tick, measured like the factory demo */
    Keys_Self_Init();
    PIR0bits.TMR0IF = 0;
    PIE0bits.TMR0IE = 1;
    INTCONbits.GIE  = 1;
    INTCONbits.PEIE = 1;
    tick_setup();
    Keys_Self_SetDebounce((uint8_t)ms_to_ticks(8u));

    hi_all[0] = 0; hi_all[1] = 0; hi_all[2] = 0;

    /* let the splash sit for a moment, then start the attract loop */
    for (boot_delay = 0; boot_delay < 40u; boot_delay++) __delay_ms(10);
    page = PG_TITLE;
    title_t0 = tick_now();
    anim_next = tick_now();
    led_deadline = tick_now();

    beep(TONE_MID, 20);
    draw_title();
    OLED_Flush();

    for (;;) {
        key_id_t ev;
        uint8_t  redraw = 0u;
        uint16_t now = tick_now();

        while (Keys_GetEvent(&ev)) {
            switch (page) {
            case PG_TITLE:
                if (ev == KEY_PREV || ev == KEY_NEXT) {
                    beep(TONE_MID, 12);
                    page = PG_MENU;
                    menu_sel = 0u;
                    redraw = 1u;
                }
                break;

            case PG_MENU:
                if (ev == KEY_UP) {
                    menu_sel = (uint8_t)((menu_sel + 4u) % 5u);
                    beep(TONE_MID, 8);
                    redraw = 1u;
                } else if (ev == KEY_DOWN) {
                    menu_sel = (uint8_t)((menu_sel + 1u) % 5u);
                    beep(TONE_MID, 8);
                    redraw = 1u;
                } else if (ev == KEY_PREV) {
                    if (menu_sel == 0u) {
                        begin_run(1u);
                    } else if (menu_sel == 1u) {
                        diff_sel = (uint8_t)difficulty;
                        page = PG_DIFF;
                        beep(TONE_MID, 12);
                    } else if (menu_sel == 2u) {
                        lvl_sel = 0u;
                        page = PG_LEVELS;
                        beep(TONE_MID, 12);
                    } else if (menu_sel == 3u) {
                        hi_all[0] = hi_load(0u);
                        hi_all[1] = hi_load(1u);
                        hi_all[2] = hi_load(2u);
                        page = PG_RECORDS;
                        beep(TONE_MID, 12);
                    } else {
                        help_pg = 0u;
                        anim_next = tick_now();
                        page = PG_HELP;
                        beep(TONE_MID, 12);
                    }
                    redraw = 1u;
                } else if (ev == KEY_NEXT) {
                    enter_title();
                    redraw = 1u;
                }
                break;

            case PG_DIFF:
                if (ev == KEY_LEFT || ev == KEY_RIGHT) {
                    diff_sel = (uint8_t)((diff_sel + (ev == KEY_LEFT ? 2u : 1u)) % 3u);
                    beep(TONE_MID, 8);
                    redraw = 1u;
                } else if (ev == KEY_PREV) {
                    difficulty = (diff_t)diff_sel;
                    hi_score = hi_load((uint8_t)difficulty);
                    enter_menu();
                    redraw = 1u;
                } else if (ev == KEY_NEXT) {
                    enter_menu();
                    redraw = 1u;
                }
                break;

            case PG_LEVELS:
                if (ev == KEY_LEFT) {
                    lvl_sel = (uint8_t)((lvl_sel + 5u) % TOTAL_LEVELS);
                    beep(TONE_MID, 8);
                    redraw = 1u;
                } else if (ev == KEY_RIGHT) {
                    lvl_sel = (uint8_t)((lvl_sel + 1u) % TOTAL_LEVELS);
                    beep(TONE_MID, 8);
                    redraw = 1u;
                } else if (ev == KEY_UP || ev == KEY_DOWN) {
                    lvl_sel = (uint8_t)((lvl_sel + 3u) % TOTAL_LEVELS);
                    beep(TONE_MID, 8);
                    redraw = 1u;
                } else if (ev == KEY_PREV) {
                    begin_run((uint8_t)(lvl_sel + 1u));
                    redraw = 1u;
                } else if (ev == KEY_NEXT) {
                    enter_menu();
                    redraw = 1u;
                }
                break;

            case PG_RECORDS:
                if (ev == KEY_PREV || ev == KEY_NEXT) {
                    enter_menu();
                    redraw = 1u;
                }
                break;

            case PG_HELP:
                if (ev == KEY_LEFT || ev == KEY_RIGHT) {
                    help_pg = (uint8_t)((help_pg + (ev == KEY_LEFT ? 3u : 1u)) % 4u);
                    anim_next = tick_now();
                    if (help_pg == 3u) opt_reset();     /* fresh baselines for the test */
                    beep(TONE_MID, 8);
                    redraw = 1u;
                } else if (ev == KEY_PREV || ev == KEY_NEXT) {
                    enter_menu();
                    redraw = 1u;
                }
                break;

            case PG_READY:
                if (rd_phase == 1u && (ev == KEY_PREV || ev == KEY_NEXT)) {
                    start_play();           /* skip the countdown */
                    redraw = 1u;
                }
                break;

            case PG_PLAY:
                if (ev == KEY_PREV || ev == KEY_NEXT) {
                    pause_sel = 0u;
                    page = PG_PAUSE;
                    beep(TONE_MID, 15);
                    redraw = 1u;
                }
                break;

            case PG_PAUSE:
                if (ev == KEY_UP) {
                    pause_sel = (uint8_t)((pause_sel + 3u) % 4u);
                    beep(TONE_MID, 8);
                    redraw = 1u;
                } else if (ev == KEY_DOWN) {
                    pause_sel = (uint8_t)((pause_sel + 1u) % 4u);
                    beep(TONE_MID, 8);
                    redraw = 1u;
                } else if (ev == KEY_PREV) {
                    if (pause_sel == 0u) {                  /* Resume */
                        page = PG_PLAY;
                        opt_reset();
                        beep(TONE_MID, 12);
                        next_frame = (uint16_t)(tick_now() + ms_to_ticks(FRAME_MS));
                    } else if (pause_sel == 1u) {           /* Restart level */
                        retry_level();
                    } else if (pause_sel == 2u) {           /* Re-zero tilt */
                        int16_t ax, ay, az;
                        if (QMI8658B_ReadAccel(&ax, &ay, &az)) {
                            tilt_set_zero(ax, ay, az);
                        }
                        vx = 0; vy = 0;
                        beep(TONE_HI, 25);
                        page = PG_PLAY;
                        next_frame = (uint16_t)(tick_now() + ms_to_ticks(FRAME_MS));
                    } else {                                /* Quit to menu */
                        enter_menu();
                    }
                    redraw = 1u;
                } else if (ev == KEY_NEXT) {                /* Back = resume */
                    page = PG_PLAY;
                    opt_reset();
                    beep(TONE_MID, 10);
                    next_frame = (uint16_t)(tick_now() + ms_to_ticks(FRAME_MS));
                    redraw = 1u;
                }
                break;

            case PG_CLEAR:
                if (ev == KEY_PREV && level < TOTAL_LEVELS) {
                    next_level();
                    redraw = 1u;
                } else if (ev == KEY_PREV || ev == KEY_NEXT) {
                    enter_menu();
                    redraw = 1u;
                }
                break;

            case PG_OVER:
                if (ev == KEY_PREV) {
                    retry_level();
                    redraw = 1u;
                } else if (ev == KEY_NEXT) {
                    enter_menu();
                    redraw = 1u;
                }
                break;

            default:
                break;
            }
        }

        now = tick_now();

        switch (page) {
        case PG_TITLE:
            if ((int16_t)(now - anim_next) >= 0) {
                anim_next = (uint16_t)(now + ms_to_ticks(70u));
                redraw = 1u;
            }
            break;

        case PG_HELP:
            if (help_pg >= 2u && (int16_t)(now - anim_next) >= 0) {
                anim_next = (uint16_t)(now + ms_to_ticks(70u));
                if (help_pg == 3u) opt_poll();       /* live sensor test */
                redraw = 1u;
            }
            break;

        case PG_READY:
            if ((int16_t)(now - ready_next_sample) >= 0) {
                int16_t ax, ay, az;

                ready_next_sample = (uint16_t)(now + ms_to_ticks(20u));
                if (rd_phase == 0u) {
                    if (QMI8658B_ReadAccel(&ax, &ay, &az)) {
                        cal_sx += ax;
                        cal_sy += ay;
                        cal_sz += az;
                        cal_n++;
                    }
                    redraw = 1u;                    /* animated dots */
                }
                opt_poll();
            }
            if (rd_phase == 0u) {
                if ((int16_t)(now - ready_deadline) >= 0 && cal_n > 0u) {
                    tilt_set_zero((int16_t)(cal_sx / (int32_t)cal_n),
                                  (int16_t)(cal_sy / (int32_t)cal_n),
                                  (int16_t)(cal_sz / (int32_t)cal_n));
                    rd_phase = 1u;
                    rd_count = 3u;
                    beep(TONE_HI, 20);
                    ready_deadline = (uint16_t)(tick_now() + ms_to_ticks(550u));
                    redraw = 1u;
                }
            } else if ((int16_t)(now - ready_deadline) >= 0) {
                if (rd_count > 1u) {
                    rd_count--;
                    beep(TONE_HI, 20);
                    ready_deadline = (uint16_t)(tick_now() + ms_to_ticks(550u));
                } else {
                    start_play();
                }
                redraw = 1u;
            }
            break;

        case PG_PLAY:
            if ((int16_t)(now - next_frame) >= 0) {
                play_frame();
                if (page == PG_PLAY)
                    next_frame = (uint16_t)(tick_now() + ms_to_ticks(FRAME_MS));
                redraw = 1u;
            }
            break;

        default:
            break;
        }

        if (motor_on && (int16_t)(tick_now() - motor_until) >= 0) motor_stop();

        if (redraw) draw_page();

        if ((int16_t)(tick_now() - led_deadline) >= 0) {
            LATA4 = !LATA4;
            led_deadline = (uint16_t)(tick_now() + ms_to_ticks(1000u));
        }
    }
}

/*------- ISR: TMR0 — system tick + key debounce -------*/
void __interrupt() ISR_Handler(void)
{
    if (PIR0bits.TMR0IF) {
        PIR0bits.TMR0IF = 0;
        Keys_Self_Scan();
        sys_ticks++;
    }
}
