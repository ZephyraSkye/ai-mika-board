/**
 * @file rpr0521rs.c
 * @brief ROHM RPR-0521RS optical proximity + ambient light sensor (hardware I2C)
 */
#include "rpr0521rs.h"
#include "i2c_hw.h"
#include "delay.h"

static uint8_t rpr_ack   = 0;
static uint8_t rpr_manuf = 0xFF;   /* 0xFF = MANUFACT_ID not readable */

uint8_t RPR0521RS_IsPresent(void) { return rpr_ack; }
uint8_t RPR0521RS_ManufactId(void) { return rpr_manuf; }

static uint8_t RPR_ReadMulti(uint8_t reg, uint8_t *buf, uint8_t len)
{
    return I2C_WriteRead(RPR0521RS_ADDR, &reg, 1, buf, len) ? 1 : 0;
}

uint8_t RPR0521RS_ReadReg(uint8_t reg, uint8_t *val)
{
    return RPR_ReadMulti(reg, val, 1);
}

static void RPR_WriteReg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    I2C_Write(RPR0521RS_ADDR, buf, 2);
}

uint8_t RPR0521RS_Probe(void)
{
    uint8_t id = 0;

    rpr_manuf = 0xFF;

    /* Address-only transfer: an ACK proves something is sitting at 0x38, which
     * is all the address byte can tell us — the part has no strap pin. */
    rpr_ack = I2C_Probe(RPR0521RS_ADDR) ? 1 : 0;
    if (!rpr_ack)
        return 0;

    /* MANUFACT_ID (0x92) is read-only and fixed, so it reports the identity the
     * address byte cannot. Keep the two results separate: a part that answers
     * its address but fails this read is a different fault from a silent bus. */
    if (RPR_ReadMulti(RPR0521RS_REG_MANUFACT_ID, &id, 1))
        rpr_manuf = id;

    return 1;
}

uint8_t RPR0521RS_Init(void)
{
    uint8_t cfg[3];

    /* Datasheet p.19: the part is operational 2 ms after VDD passes 2.0 V. */
    delay_ms(20);

    if (!RPR0521RS_Probe())
        return 0;

    /* SYSTEM_CONTROL (0x40): clear the software reset bit and release the INT
     * pin. Bit 7 = SW reset, bit 6 = INT reset, <5:0> Part ID (read only). */
    RPR_WriteReg(RPR0521RS_REG_SYSTEM, 0x00);
    delay_ms(5);

    /* Write MODE_CONTROL (0x41) and ALS_PS_CONTROL (0x42) in one auto
     * increment transaction. Datasheet p.19: changing the gains in 0x42 while
     * a measurement is running requires an "Interrupt & Re-start", which this
     * single write performs (a write to 0x41 restarts the measurement). */
    cfg[0] = RPR0521RS_REG_MODE;
    cfg[1] = (uint8_t)(RPR0521RS_MODE_ALS_EN | RPR0521RS_MODE_PS_EN |
                       RPR0521RS_TIME_ALS400_PS100);
    cfg[2] = RPR0521RS_ALS_PS_DEFAULT;
    I2C_Write(RPR0521RS_ADDR, cfg, 3);

    /* PS_CONTROL (0x43): PS gain x1, interrupt persistence 1. */
    RPR_WriteReg(RPR0521RS_REG_PS_CONTROL, RPR0521RS_PS_GAIN_X1 | 0x01);

    /* ALS runs a 100 ms measurement every 400 ms; wait out one full cycle so
     * the first read is not the power-on default of 0. */
    delay_ms(500);

    return rpr_manuf;
}

uint8_t RPR0521RS_ReadPS(uint16_t *ps)
{
    uint8_t buf[2];

    if (!RPR_ReadMulti(RPR0521RS_REG_PS_LSB, buf, 2))
        return 0;

    /* PS_DATA_MSBs<3:0> holds bits 11:8. */
    *ps = (uint16_t)(((uint16_t)(buf[1] & 0x0F) << 8) | buf[0]);
    return 1;
}

uint8_t RPR0521RS_ReadAls(uint16_t *data0, uint16_t *data1)
{
    uint8_t buf[4];

    if (!RPR_ReadMulti(RPR0521RS_REG_ALS0_LSB, buf, 4))
        return 0;

    *data0 = (uint16_t)(((uint16_t)buf[1] << 8) | buf[0]);
    *data1 = (uint16_t)(((uint16_t)buf[3] << 8) | buf[2]);
    return 1;
}
