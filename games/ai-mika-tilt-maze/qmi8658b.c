/**
 * @file qmi8658b.c
 * @brief QMI8658B 6-axis IMU Driver (hardware I2C)
 */
#include "qmi8658b.h"
#include "i2c_hw.h"
#include "delay.h"

/* Address currently in use, and whether the part answered at all. */
static uint8_t qmi_addr    = QMI8658B_ADDR;
static uint8_t qmi_present = 0;

uint8_t QMI8658B_Address(void)   { return qmi_addr; }
uint8_t QMI8658B_IsPresent(void) { return qmi_present; }

static uint8_t QMI_WriteReg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return I2C_Write(qmi_addr, buf, 2) ? 1 : 0;
}

static uint8_t QMI_ReadReg(uint8_t reg, uint8_t *val)
{
    return I2C_WriteRead(qmi_addr, &reg, 1, val, 1) ? 1 : 0;
}

static uint8_t QMI_ReadMulti(uint8_t reg, uint8_t *buf, uint8_t len)
{
    return I2C_WriteRead(qmi_addr, &reg, 1, buf, len) ? 1 : 0;
}

/* Probe 0x6B then 0x6A and keep the first address that ACKs. */
static uint8_t QMI_SelectAddress(void)
{
    static const uint8_t cand[2] = { QMI8658B_ADDR, QMI8658B_ADDR_ALT };
    uint8_t i, id;

    for (i = 0; i < 2; i++) {
        qmi_addr = cand[i];
        id = 0;
        if (QMI_ReadReg(QMI8658B_REG_WHO_AM_I, &id)) {
            qmi_present = 1;
            return id;
        }
    }

    qmi_addr    = QMI8658B_ADDR;
    qmi_present = 0;
    return 0;
}

/* Datasheet §5.9: writing 0xB0 to RESET (0x60) starts the reset process.
 * Datasheet §7.4: it takes up to 15 ms, and 0x4D reads 0x80 once it is done,
 * so poll that instead of guessing a delay. */
static void QMI_WaitResetDone(void)
{
    uint8_t i, st;

    if (!QMI_WriteReg(QMI8658B_REG_RESET, 0xB0))
        return;

    for (i = 0; i < 20; i++) {
        delay_ms(5);
        st = 0;
        if (QMI_ReadReg(QMI8658B_REG_RESET_STATUS, &st) && st == 0x80)
            return;
    }
}

uint8_t QMI8658B_Init(void)
{
    uint8_t who;

    /* Datasheet §3.3: system turn-on after power-up is 15 ms max. */
    delay_ms(60);

    who = QMI_SelectAddress();
    if (!qmi_present)
        return 0;                    /* nothing on the bus at either address */

    if (who != QMI8658B_WHO_AM_I_VAL) {
        QMI_WaitResetDone();
        who = 0;
        QMI_ReadReg(QMI8658B_REG_WHO_AM_I, &who);
    }

    QMI_WriteReg(QMI8658B_REG_CTRL1, 0x40);  /* ADDR_AI=1, little-endian */
    QMI_WriteReg(QMI8658B_REG_CTRL2, 0x35);  /* accel +-16 g,  aODR = 0101 */
    QMI_WriteReg(QMI8658B_REG_CTRL3, 0x45);  /* gyro  +-256 dps, gODR = 0101 */
    QMI_WriteReg(QMI8658B_REG_CTRL7, 0x03);  /* enable accelerometer + gyro */

    /* Datasheet Table 9: gyro turn-on is 150 ms + 3/ODR, so leave margin
     * instead of the bare 150 ms the previous version waited for. */
    delay_ms(300);

    return who;
}

uint8_t QMI8658B_ReadAccel(int16_t *ax, int16_t *ay, int16_t *az)
{
    uint8_t buf[6];

    if (!QMI_ReadMulti(QMI8658B_REG_AX_L, buf, 6))
        return 0;

    *ax = (int16_t)((uint16_t)buf[1] << 8 | buf[0]);
    *ay = (int16_t)((uint16_t)buf[3] << 8 | buf[2]);
    *az = (int16_t)((uint16_t)buf[5] << 8 | buf[4]);
    return 1;
}

uint8_t QMI8658B_ReadGyro(int16_t *gx, int16_t *gy, int16_t *gz)
{
    uint8_t buf[6];

    if (!QMI_ReadMulti(QMI8658B_REG_GX_L, buf, 6))
        return 0;

    *gx = (int16_t)((uint16_t)buf[1] << 8 | buf[0]);
    *gy = (int16_t)((uint16_t)buf[3] << 8 | buf[2]);
    *gz = (int16_t)((uint16_t)buf[5] << 8 | buf[4]);
    return 1;
}

uint8_t QMI8658B_ReadTemp(int16_t *temp_c100)
{
    uint8_t buf[2];
    int16_t raw;

    if (!QMI_ReadMulti(QMI8658B_REG_TEMP_L, buf, 2))
        return 0;

    /* Datasheet §3.9: T = (TEMP_H * 256 + TEMP_L) / 256, TEMP_H signed. */
    raw = (int16_t)((uint16_t)buf[1] << 8 | buf[0]);
    *temp_c100 = (int16_t)(((int32_t)raw * 100) / 256);
    return 1;
}
