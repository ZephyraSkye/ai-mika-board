/**
 * @file eeprom_24c128.c
 * @brief CN24C128 I2C EEPROM Driver (hardware I2C)
 */
#include "eeprom_24c128.h"
#include "i2c_hw.h"
#include "delay.h"

uint8_t EEPROM_Probe(void)
{
    return I2C_Probe(EEPROM_ADDR);
}

uint8_t EEPROM_ReadByte(uint16_t addr)
{
    uint8_t buf[2];
    uint8_t data = 0xFF;
    buf[0] = (uint8_t)(addr >> 8);
    buf[1] = (uint8_t)(addr & 0xFF);
    I2C_WriteRead(EEPROM_ADDR, buf, 2, &data, 1);
    return data;
}

uint8_t EEPROM_WriteByte(uint16_t addr, uint8_t data)
{
    uint8_t buf[3];
    buf[0] = (uint8_t)(addr >> 8);
    buf[1] = (uint8_t)(addr & 0xFF);
    buf[2] = data;
    if (!I2C_Write(EEPROM_ADDR, buf, 3))
        return 0;
    delay_ms(6);  /* EEPROM write cycle time ~5ms */
    return 1;
}
