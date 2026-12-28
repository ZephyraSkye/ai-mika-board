/**
 * @file i2c_hw.c
 * @brief Hardware I2C master on MSSP2 — SCL = RC3, SDA = RC4
 *
 * Sequence and completion flags follow DS40002043 / TB3252: on this MSSP every
 * step — START, RESTART, byte transmitted, byte received, ACK/NACK and STOP —
 * ends with hardware setting SSP2IF. Waiting on that one flag uniformly is what
 * keeps each step bounded and individually checkable.
 */

#include "i2c_hw.h"
#include "delay.h"      /* _XTAL_FREQ, for __delay_us in bus recovery */

/* SSP2IF lives in PIR3. The module stays polled and interrupt-disabled: at
 * 400 kHz a byte is ~23 us, and the transactions are batched into 128-byte
 * bursts, so a byte-level interrupt would cost more than it saves. */

/*---------- Timeouts and recovery ----------*/

/* The master is idle when no condition is pending and no byte is shifting.
 * 0x1F covers SEN, RSEN, PEN, RCEN and ACKEN; R_nW is set while receiving. */
static bool i2c_module_idle(void)
{
    uint16_t guard = I2C_TIMEOUT_LOOPS;

    while ((SSP2CON2 & 0x1F) || SSP2STATbits.R_nW) {
        if (--guard == 0) return false;
    }
    return true;
}

/* Wait for the current step to complete, then clear its flag */
static bool i2c_wait_step(void)
{
    uint16_t guard = I2C_TIMEOUT_LOOPS;

    while (!PIR3bits.SSP2IF) {
        if (--guard == 0) return false;
    }
    PIR3bits.SSP2IF = 0;
    return true;
}

uint8_t I2C_BusRecover(void)
{
    uint8_t pulses = 0;

    /* Detach the module so the port can drive the two pins by hand */
    SSP2CON1bits.SSPEN = 0;
    LATCbits.LATC3 = 0; TRISCbits.TRISC3 = 1;
    LATCbits.LATC4 = 0; TRISCbits.TRISC4 = 1;
    __delay_us(5);

    /* A slave mid-byte holds SDA low and waits for clocks. Release it with up
     * to 9 SCL pulses, then send a manual STOP so it also sees a frame end. */
    if (!PORTCbits.RC4) {
        do {
            LATCbits.LATC3 = 0; TRISCbits.TRISC3 = 0;   /* SCL low  */
            __delay_us(5);
            TRISCbits.TRISC3 = 1;                       /* SCL high */
            __delay_us(5);
            pulses++;
        } while (pulses < 9 && !PORTCbits.RC4);

        LATCbits.LATC4 = 0; TRISCbits.TRISC4 = 0;       /* SDA low  */
        __delay_us(5);
        TRISCbits.TRISC3 = 1;                           /* SCL high */
        __delay_us(5);
        TRISCbits.TRISC4 = 1;                           /* SDA high -> STOP */
        __delay_us(5);
    }

    /* Hand the pins back to the module: both released, open-drain. Drop any
     * condition the module was still waiting on, and the sticky error flags,
     * before SSPEN goes high again — otherwise the MSSP could fire a pending
     * START/STOP the moment it is re-enabled. */
    TRISCbits.TRISC3 = 1;
    TRISCbits.TRISC4 = 1;
    SSP2CON2 = 0x00;
    SSP2CON1bits.WCOL = 0;
    SSP2CON1bits.SSPOV = 0;
    PIR3bits.SSP2IF = 0;
    SSP2CON1bits.SSPEN = 1;
    return pulses;
}

/*---------- Bus primitives ----------*/

static bool i2c_put(uint8_t byte, bool *ack)
{
    if (!i2c_module_idle()) { I2C_BusRecover(); return false; }

    SSP2CON1bits.WCOL = 0;
    PIR3bits.SSP2IF = 0;
    SSP2BUF = byte;

    if (!i2c_wait_step()) { I2C_BusRecover(); return false; }
    if (SSP2CON1bits.WCOL) {                 /* written while still shifting */
        SSP2CON1bits.WCOL = 0;
        I2C_BusRecover();
        return false;
    }

    *ack = (SSP2CON2bits.ACKSTAT == 0);
    return true;
}

static bool i2c_get(uint8_t *byte, bool ack)
{
    if (!i2c_module_idle()) { I2C_BusRecover(); return false; }

    PIR3bits.SSP2IF = 0;
    SSP2CON2bits.RCEN = 1;
    if (!i2c_wait_step()) { I2C_BusRecover(); return false; }  /* 8 bits in */

    *byte = SSP2BUF;                        /* reading SSP2BUF clears BF */
    if (!i2c_module_idle()) { I2C_BusRecover(); return false; }

    SSP2CON2bits.ACKDT = ack ? 0 : 1;       /* 0 = ACK, 1 = NACK */
    PIR3bits.SSP2IF = 0;
    SSP2CON2bits.ACKEN = 1;
    if (!i2c_wait_step()) { I2C_BusRecover(); return false; }
    return true;
}

static bool i2c_start(void)
{
    if (!i2c_module_idle()) { I2C_BusRecover(); return false; }
    PIR3bits.SSP2IF = 0;
    SSP2CON2bits.SEN = 1;
    if (!i2c_wait_step()) { I2C_BusRecover(); return false; }
    return true;
}

static bool i2c_restart(void)
{
    if (!i2c_module_idle()) { I2C_BusRecover(); return false; }
    PIR3bits.SSP2IF = 0;
    SSP2CON2bits.RSEN = 1;
    if (!i2c_wait_step()) { I2C_BusRecover(); return false; }
    return true;
}

static bool i2c_stop(void)
{
    if (!i2c_module_idle()) { I2C_BusRecover(); return false; }
    PIR3bits.SSP2IF = 0;
    SSP2CON2bits.PEN = 1;
    if (!i2c_wait_step()) { I2C_BusRecover(); return false; }
    return true;
}

/*---------- Initialisation ----------*/

void I2C_SetClock(uint32_t hz)
{
    uint32_t add = I2C_FOSC_HZ / (4UL * hz);

    if (add == 0) add = 1;
    add -= 1;
    if (add > 0xFF) add = 0xFF;

    /* SMP is part of the speed selection rather than a free choice: standard
     * speed runs with slew rate control disabled, fast mode with it enabled.
     * CKE stays 0 — SMBus input thresholds are not wanted on this bus. */
    SSP2STATbits.SMP = (hz > 100000UL) ? 0 : 1;

    /* The baud rate generator reloads from SSP2ADD at the start of each
     * operation, so the new value can be taken on the next transfer. */
    SSP2ADD = (uint8_t)add;
}

void I2C_Init(void)
{
    /* Both pins idle high: digital inputs, output latch low, so a later
     * TRIS=0 drives a hard low and TRIS=1 releases to the pull-up. */
    ANSELCbits.ANSELC3 = 0;
    ANSELCbits.ANSELC4 = 0;
    LATCbits.LATC3 = 0; TRISCbits.TRISC3 = 1;
    LATCbits.LATC4 = 0; TRISCbits.TRISC4 = 1;

    SSP2CON1bits.SSPEN = 0;      /* module off while the pins are re-pointed */

    /* MSSP1's SCL1/SDA1 default to RC3/RC4, but MSSP1 is the SRAM's SPI
     * master here — so route MSSP2 to those same pads instead. Inputs are
     * selected per peripheral; outputs are selected per pin. */
    RC3PPS     = 0x11;           /* RC3 <- MSSP2 SCK2/SCL2 */
    RC4PPS     = 0x12;           /* RC4 <- MSSP2 SDO2/SDA2 */
    SSP2CLKPPS = 0x13;           /* RC3 -> MSSP2 SCL2 (clock-stretch sense) */
    SSP2DATPPS = 0x14;           /* RC4 -> MSSP2 SDA2 (ACK sense) */

    SSP2STAT = 0x00;             /* CKE=0: no SMBus thresholds; SMP with clock */
    SSP2CON3 = 0x00;             /* no SDA hold, no address hold, no NACK */
    I2C_SetClock(I2C_BUS_HZ);    /* SSP2ADD and SMP for the chosen speed */

    SSP2CON1 = 0x08;             /* SSPM=1000 (I2C master, F_OSC/4(ADD+1)), CKP=0, SSPEN=0 */

    PIR3bits.SSP2IF = 0;
    PIE3bits.SSP2IE = 0;         /* polled: a byte at 400 kHz is ~23 us */

    SSP2CON1bits.SSPEN = 1;
}

/*---------- Public transactions ----------*/

bool I2C_Probe(uint8_t addr7)
{
    bool ack;

    if (!i2c_start()) return false;
    if (!i2c_put((uint8_t)(addr7 << 1), &ack)) return false;
    i2c_stop();
    return ack;
}

bool I2C_Write(uint8_t addr7, const uint8_t *data, uint8_t len)
{
    uint8_t i;
    bool ack;

    if (!i2c_start()) return false;
    if (!i2c_put((uint8_t)(addr7 << 1), &ack)) return false;
    if (!ack) { i2c_stop(); return false; }

    for (i = 0; i < len; i++) {
        if (!i2c_put(data[i], &ack)) return false;
        if (!ack) { i2c_stop(); return false; }
    }
    /* The frame is already on the bus; the STOP is bus cleanup, and a slave
     * that will not release SDA must not turn a delivered frame into a failure. */
    i2c_stop();
    return true;
}

bool I2C_WriteReg(uint8_t addr7, uint8_t first, const uint8_t *data, uint8_t len)
{
    uint8_t i;
    bool ack;

    if (!i2c_start()) return false;
    if (!i2c_put((uint8_t)(addr7 << 1), &ack)) return false;
    if (!ack) { i2c_stop(); return false; }

    if (!i2c_put(first, &ack)) return false;
    if (!ack) { i2c_stop(); return false; }

    for (i = 0; i < len; i++) {
        if (!i2c_put(data[i], &ack)) return false;
        if (!ack) { i2c_stop(); return false; }
    }
    /* The frame is already on the bus; the STOP is bus cleanup, and a slave
     * that will not release SDA must not turn a delivered frame into a failure. */
    i2c_stop();
    return true;
}

bool I2C_Read(uint8_t addr7, uint8_t *data, uint8_t len)
{
    uint8_t i;
    bool ack;

    if (len == 0) return false;

    if (!i2c_start()) return false;
    if (!i2c_put((uint8_t)((addr7 << 1) | 1), &ack)) return false;
    if (!ack) { i2c_stop(); return false; }

    for (i = 0; i < len; i++) {
        if (!i2c_get(&data[i], i < (uint8_t)(len - 1))) return false;
    }
    /* The frame is already on the bus; the STOP is bus cleanup, and a slave
     * that will not release SDA must not turn a delivered frame into a failure. */
    i2c_stop();
    return true;
}

bool I2C_WriteRead(uint8_t addr7,
                   const uint8_t *wdata, uint8_t wlen,
                   uint8_t *rdata, uint8_t rlen)
{
    uint8_t i;
    bool ack;

    if (rlen == 0) return false;

    if (!i2c_start()) return false;
    if (!i2c_put((uint8_t)(addr7 << 1), &ack)) return false;
    if (!ack) { i2c_stop(); return false; }

    for (i = 0; i < wlen; i++) {
        if (!i2c_put(wdata[i], &ack)) return false;
        if (!ack) { i2c_stop(); return false; }
    }

    /* RESTART, not STOP+START: a stop would let the slave drop the register
     * pointer that the write phase just set. */
    if (!i2c_restart()) return false;
    if (!i2c_put((uint8_t)((addr7 << 1) | 1), &ack)) return false;
    if (!ack) { i2c_stop(); return false; }

    for (i = 0; i < rlen; i++) {
        if (!i2c_get(&rdata[i], i < (uint8_t)(rlen - 1))) return false;
    }
    /* The frame is already on the bus; the STOP is bus cleanup, and a slave
     * that will not release SDA must not turn a delivered frame into a failure. */
    i2c_stop();
    return true;
}
