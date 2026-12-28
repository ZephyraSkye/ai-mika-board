/**
 * @file i2c_hw.h
 * @brief Hardware I2C master for PIC18F27Q10 — MSSP2, SCL = RC3, SDA = RC4
 *
 * MSSP1 is already the SPI master for the 23LC1024 SRAM (RB1/RB2/RB3), and one
 * MSSP module cannot be both an SPI and an I2C master, so the I2C bus is driven
 * by MSSP2 with its SCL2/SDA2 signals steered onto RC3/RC4 — the pins the board
 * is already wired for, and the pads that carry I2C logic levels.
 */

#ifndef I2C_HW_H
#define I2C_HW_H

#include <xc.h>
#include <stdint.h>
#include <stdbool.h>

/* Oscillator feeding the MSSP baud rate generator (RSTOSC = HFINTOSC_64MHZ) */
#define I2C_FOSC_HZ      64000000UL

/* Bus clock. F_SCL = F_OSC / (4 * (SSP2ADD + 1)), F_OSC = 64 MHz.
 * 400 kHz is I2C fast mode, which the SSD1315 and every sensor on this board
 * accept. Boards with weak pull-ups or long stubs can drop to standard mode at
 * run time with I2C_SetClock(I2C_BUS_SAFE_HZ). */
#define I2C_BUS_HZ       400000UL
#define I2C_BUS_SAFE_HZ  100000UL

/* Bounded waits. A slave that holds SDA low — after a brown-out, or a reset in
 * the middle of a byte — would otherwise park the master inside a wait loop
 * forever and freeze the UI. Every wait gives up, recovers the bus and reports
 * the failure to its caller instead. */
#define I2C_TIMEOUT_LOOPS  24000u

/* Initialise MSSP2 as an I2C master on RC3/RC4 */
void I2C_Init(void);

/* Change the bus clock (divides the 64 MHz F_OSC) */
void I2C_SetClock(uint32_t hz);

/* Address-only transaction: true if the device at addr7 ACKs its address */
bool I2C_Probe(uint8_t addr7);

/* Write len bytes to addr7 (START + addr + data + STOP) */
bool I2C_Write(uint8_t addr7, const uint8_t *data, uint8_t len);

/* Write a leading byte, then len more bytes, in one transaction. Avoids
 * staging a "register + payload" pair through a temporary buffer — the OLED
 * uses it to push a 128-byte page behind its 0x40 data control byte. */
bool I2C_WriteReg(uint8_t addr7, uint8_t first, const uint8_t *data, uint8_t len);

/* Read len bytes from addr7 (START + addr|R + data + STOP) */
bool I2C_Read(uint8_t addr7, uint8_t *data, uint8_t len);

/* Write a register address, then RESTART and read — the standard
 * pointer-based sensor/EEPROM read. */
bool I2C_WriteRead(uint8_t addr7,
                   const uint8_t *wdata, uint8_t wlen,
                   uint8_t *rdata, uint8_t rlen);

/* Clock out up to 9 pulses to free a slave that is holding SDA low, then
 * re-attach the MSSP. Returns the number of clock pulses issued. */
uint8_t I2C_BusRecover(void);

#endif /* I2C_HW_H */
