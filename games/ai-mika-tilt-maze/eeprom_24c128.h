/**
 * @file eeprom_24c128.h
 * @brief CN24C128 I2C EEPROM Driver (hardware I2C)
 *        Address: 0x50 (7-bit), 16KB, 16-bit address
 */
#ifndef EEPROM_24C128_H
#define EEPROM_24C128_H

#include <xc.h>
#include <stdint.h>

#define EEPROM_ADDR  0x50

/**
 * Read one byte from EEPROM at 16-bit address
 * Returns: data byte, or 0xFF on error
 */
uint8_t EEPROM_ReadByte(uint16_t addr);

/**
 * Write one byte to EEPROM at 16-bit address
 * Waits for write cycle completion (~5ms)
 * Returns: 1 = success, 0 = fail
 */
uint8_t EEPROM_WriteByte(uint16_t addr, uint8_t data);

/**
 * Probe EEPROM (check ACK)
 * Returns: 1 = device present, 0 = not found
 */
uint8_t EEPROM_Probe(void);

#endif
