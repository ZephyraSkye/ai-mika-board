/**
 * @file rpr0521rs.h
 * @brief ROHM RPR-0521RS optical proximity + ambient light sensor (hardware I2C)
 *
 * Replaces the VCNL4200 driver: the ALS/proximity part fitted at OPT1 is an
 * RPR-0521RS. Its 7-bit I2C slave address is fixed at 0x38 (datasheet
 * 2016.01.28 Rev.001 p.17, "Slave address 0111000 (38h)"); it has no address
 * strap pin. Normal registers occupy 0x40..0x54, addressed by a field of
 * 010xxxxx that auto-increments and wraps 0x54 -> 0x40; MANUFACT_ID (0x92)
 * lies outside that range and is addressed directly (datasheet p.17).
 *
 * Board wiring checked against 04_i2c_sensor.kicad_sch / the PCB netlist:
 *   pin 1 VDD  -> +3V3       pin 4 LEDA -> +3V3
 *   pin 2 SCL  -> I2C_SCL    pin 5 LEDK -> pin 6 LDR   (datasheet p.6: "Please
 *   pin 3 GND  -> GND        pin 6 LDR  -> pin 5 LEDK   connect to LDR PIN when
 *   pin 8 SDA  -> I2C_SDA    pin 7 INT  -> not connected   using internal LED
 *                                                          driver circuit")
 * The internal IrLED driver is therefore in use and software only has to pick
 * the LED current; no external drive circuitry is involved.
 *
 * The ALS counts are raw ADC values. Datasheet p.2 characterises only the
 * accuracy of the illuminance calculated from them (10 lx yields a calculated
 * 6..14 lx); it publishes no count-to-lux conversion, so this driver reports
 * counts and does not invent one.
 *
 * Caveat: the 50 ms ALS measurement mode (MODE_CONTROL<3:0> = 1100) halves the
 * ALS full scale and turns bit 15 into an overflow flag that software must
 * clamp to 0x7FFF before using the count (datasheet p.18). The mode used here
 * is 400 ms ALS / 100 ms PS, which does not need that handling.
 */
#ifndef RPR0521RS_H
#define RPR0521RS_H

#include <xc.h>
#include <stdint.h>

#define RPR0521RS_ADDR            0x38

/* Register map, datasheet p.12 "Command set" */
#define RPR0521RS_REG_SYSTEM      0x40   /* SYSTEM_CONTROL   default 0x0A */
#define RPR0521RS_REG_MODE        0x41   /* MODE_CONTROL     default 0x00 */
#define RPR0521RS_REG_ALS_PS      0x42   /* ALS_PS_CONTROL   default 0x02 */
#define RPR0521RS_REG_PS_CONTROL  0x43   /* PS_CONTROL       default 0x01 */
#define RPR0521RS_REG_PS_LSB      0x44   /* PS_DATA_LSBs     12 bit */
#define RPR0521RS_REG_PS_MSB      0x45   /* PS_DATA_MSBs     <3:0> = bits 11:8 */
#define RPR0521RS_REG_ALS0_LSB    0x46   /* ALS_DATA0_LSBs   16 bit */
#define RPR0521RS_REG_ALS0_MSB    0x47
#define RPR0521RS_REG_ALS1_LSB    0x48   /* ALS_DATA1_LSBs   16 bit */
#define RPR0521RS_REG_ALS1_MSB    0x49
#define RPR0521RS_REG_INTERRUPT   0x4A
#define RPR0521RS_REG_MANUFACT_ID 0x92   /* reads 0xE0 */

#define RPR0521RS_MANUFACT_ID     0xE0

/* MODE_CONTROL (0x41), datasheet p.13 */
#define RPR0521RS_MODE_ALS_EN     0x80   /* bit 7 */
#define RPR0521RS_MODE_PS_EN      0x40   /* bit 6 */
/* Measurement-time field <3:0>: 1001 selects ALS 400 ms / PS 100 ms. This is
 * the ALS setting the datasheet characterises on p.2 (10 lx, gain x1). */
#define RPR0521RS_TIME_ALS400_PS100  0x09

/* ALS_PS_CONTROL (0x42): <7:6> reserved (write 00), <5:4> ALS DATA0 gain,
 * <3:2> ALS DATA1 gain, <1:0> LED current. */
#define RPR0521RS_ALS0_GAIN_X1    (0x00 << 4)
#define RPR0521RS_ALS0_GAIN_X2    (0x01 << 4)
#define RPR0521RS_ALS0_GAIN_X64   (0x02 << 4)
#define RPR0521RS_ALS0_GAIN_X128  (0x03 << 4)
#define RPR0521RS_ALS1_GAIN_X1    (0x00 << 2)
#define RPR0521RS_ALS1_GAIN_X2    (0x01 << 2)
#define RPR0521RS_ALS1_GAIN_X64   (0x02 << 2)
#define RPR0521RS_ALS1_GAIN_X128  (0x03 << 2)
#define RPR0521RS_LED_25MA        0x00
#define RPR0521RS_LED_50MA        0x01
#define RPR0521RS_LED_100MA       0x02
#define RPR0521RS_LED_200MA       0x03
/* Default gains x1/x1 at 100 mA — the combination the datasheet characterises. */
#define RPR0521RS_ALS_PS_DEFAULT  \
    (RPR0521RS_ALS0_GAIN_X1 | RPR0521RS_ALS1_GAIN_X1 | RPR0521RS_LED_100MA)

/* PS_CONTROL (0x43): <7:6> read-only Ambient_Ir_Flag, <5:4> PS gain,
 * <3:0> PS interrupt persistence. Datasheet default is 0x01. */
#define RPR0521RS_PS_GAIN_X1      0x00

/* Address probe (ACK on the slave address) plus a MANUFACT_ID read. No delays
 * and no register writes, so it is cheap enough to repeat from the display
 * page. Returns 1 if something ACKed at 0x38. */
uint8_t RPR0521RS_Probe(void);

/* Enable ALS + PS. Returns the MANUFACT_ID, or 0 if nothing answered at 0x38.
 * Nothing is written unless the address probe succeeded. */
uint8_t RPR0521RS_Init(void);

/* Result of the last probe: 1 = something ACKed at 0x38 */
uint8_t RPR0521RS_IsPresent(void);

/* MANUFACT_ID read during the last probe. 0xE0 on a genuine part; 0xFF means
 * the read itself failed (or no probe has run), which is a different fault from
 * the slave address not being ACKed at all. */
uint8_t RPR0521RS_ManufactId(void);

/* Raw register access, for the debug page. Returns 1 on a successful transfer */
uint8_t RPR0521RS_ReadReg(uint8_t reg, uint8_t *val);

/* Raw counts; each returns 1 on a successful transfer */
uint8_t RPR0521RS_ReadPS(uint16_t *ps);                      /* 12 bit */
uint8_t RPR0521RS_ReadAls(uint16_t *data0, uint16_t *data1); /* 16 bit each */

#endif
