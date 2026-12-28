/**
 * @file qmi8658b.h
 * @brief QMI8658B 6-axis IMU Driver (hardware I2C)
 *
 * The I2C 7-bit slave address is strapped by pin 1 (SDO/SA0) — datasheet
 * QST-PD-B002-22 Rev D, §1.5, Table 3 and §14.3.1:
 *     SA0 = 0 (pulled to GND) -> 0x6B
 *     SA0 = 1 (high / float)  -> 0x6A
 * On this board U13 pin 1 is wired to GND (04_i2c_sensor.kicad_sch, and the
 * PCB net of U13 pad 1 is GND), so the part answers at 0x6B. QMI8658B_ADDR_ALT
 * is probed as a fallback so a different SA0 strap cannot silently break the
 * driver; QMI8658B_Address() reports which one actually answered.
 *
 * Note pin 12 (CS) must be held HIGH for I2C — it is pulled up by R63 to +3V3
 * on this board (low would select SPI and disable I2C).
 */
#ifndef QMI8658B_H
#define QMI8658B_H

#include <xc.h>
#include <stdint.h>

#define QMI8658B_ADDR         0x6B   /* SA0 = GND (this board) */
#define QMI8658B_ADDR_ALT     0x6A   /* SA0 = high / floating  */

/* Register addresses (datasheet Table 20 / Table 26 / Table 28) */
#define QMI8658B_REG_WHO_AM_I      0x00
#define QMI8658B_REG_REVISION      0x01
#define QMI8658B_REG_CTRL1         0x02
#define QMI8658B_REG_CTRL2         0x03
#define QMI8658B_REG_CTRL3         0x04
#define QMI8658B_REG_CTRL7         0x08
#define QMI8658B_REG_STATUS0       0x2E
#define QMI8658B_REG_TEMP_L        0x33
#define QMI8658B_REG_AX_L          0x35
#define QMI8658B_REG_GX_L          0x3B
#define QMI8658B_REG_RESET_STATUS  0x4D   /* reads 0x80 after a good reset */
#define QMI8658B_REG_RESET         0x60

#define QMI8658B_WHO_AM_I_VAL 0x05

/* Configure, returns WHO_AM_I (0 if no device answered on either address) */
uint8_t QMI8658B_Init(void);

/* 7-bit address the part actually answered on, and whether it answered */
uint8_t QMI8658B_Address(void);
uint8_t QMI8658B_IsPresent(void);

/* Each returns 1 on a successful I2C transfer, 0 if the part did not answer */
uint8_t QMI8658B_ReadAccel(int16_t *ax, int16_t *ay, int16_t *az);
uint8_t QMI8658B_ReadGyro(int16_t *gx, int16_t *gy, int16_t *gz);
uint8_t QMI8658B_ReadTemp(int16_t *temp_c100);

#endif
