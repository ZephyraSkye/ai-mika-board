/**
 * @file oled.h
 * @brief SSD1315 128x64 OLED driver — RAM framebuffer, batched page flush
 */

#ifndef OLED_H
#define OLED_H

#include <xc.h>
#include <stdint.h>
#include "delay.h"

#define u8  unsigned char
#define u16 unsigned int
#define u32 unsigned long

#define OLED_DEVICE_ADDR  0x3C    /* 7-bit I2C address */
#define OLED_WIDTH        128
#define OLED_PAGES        8       /* 64 rows / 8 rows per page */

/* Reset pin (directly driven, active low) */
#define OLED_RESET_TRIS   TRISCbits.TRISC5
#define OLED_RESET_LAT    LATCbits.LATC5

/* Display control */
void OLED_Display_On(void);
void OLED_Display_Off(void);
void OLED_Clear(void);

/* Send whatever the framebuffer changed since the last flush. Drawing calls
 * only touch RAM, so a page can be rebuilt for free and this is the sole point
 * where the display is written — one command burst plus one 128-byte data
 * burst per page that actually changed. Returns immediately when nothing did. */
void OLED_Flush(void);

/* Text drawing */
void OLED_ShowChar(u8 x, u8 y, u8 chr, u8 sizey);
void OLED_ShowNum(u8 x, u8 y, uint32_t num, u8 len, u8 sizey);
void OLED_ShowString(u8 x, u8 y, const u8 *chr, u8 sizey);
void OLED_ShowChinese(u8 x, u8 y, u8 no, u8 sizey);

/* Bitmap */
void OLED_DrawBMP(u8 x, u8 y, u8 sizex, u8 sizey, const u8 BMP[]);

/* Freehand drawing (all operate on the RAM framebuffer, flushed by OLED_Flush) */
void OLED_DrawPixel(u8 x, u8 y, u8 on);
void OLED_FillRect(u8 x, u8 y, u8 w, u8 h, u8 on);
void OLED_DrawRect(u8 x, u8 y, u8 w, u8 h, u8 on);
void OLED_InvertRect(u8 x, u8 y, u8 w, u8 h);

/* Initialization (hardware reset + panel setup + first full flush) */
void OLED_Init(void);

#endif /* OLED_H */
