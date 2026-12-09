#include <avr/io.h>
#include <util/delay.h>
#include "twi.h"

#define TW_START       0x08
#define TW_REP_START   0x10
#define TW_MT_SLA_ACK  0x18
#define TW_MT_DATA_ACK 0x28
#define TW_MR_SLA_ACK  0x40

static uint8_t wait(void)
{
    uint16_t t = 0;
    while (!(TWCR & (1 << TWINT)))
        if (++t > 4000) return 0;            /* 약 1ms 이상 응답 없음 */
    return 1;
}

static void stop(void)
{
    TWCR = (1 << TWINT) | (1 << TWEN) | (1 << TWSTO);
    uint8_t t = 0;
    while ((TWCR & (1 << TWSTO)) && ++t < 200);
}

static uint8_t start(uint8_t sla)
{
    TWCR = (1 << TWINT) | (1 << TWSTA) | (1 << TWEN);
    if (!wait()) return 0;
    uint8_t st = TWSR & 0xF8;
    if (st != TW_START && st != TW_REP_START) return 0;
    TWDR = sla;
    TWCR = (1 << TWINT) | (1 << TWEN);
    if (!wait()) return 0;
    st = TWSR & 0xF8;
    return st == TW_MT_SLA_ACK || st == TW_MR_SLA_ACK;
}

static uint8_t put(uint8_t d)
{
    TWDR = d;
    TWCR = (1 << TWINT) | (1 << TWEN);
    if (!wait()) return 0;
    return (TWSR & 0xF8) == TW_MT_DATA_ACK;
}

void twi_init(void)
{
    DDRD  &= ~0x03;
    PORTD &= ~0x03;                          /* 외부 풀업 사용 */
    TWSR = 0;
    TWBR = 72;                               /* 16MHz / (16 + 2*72) = 100kHz */
    TWCR = (1 << TWEN);
}

uint8_t twi_probe(uint8_t addr)
{
    uint8_t ok = start(addr << 1);
    stop();
    return ok;
}

uint8_t twi_write_reg(uint8_t addr, uint8_t reg, uint8_t val)
{
    uint8_t ok = start(addr << 1) && put(reg) && put(val);
    stop();
    return ok;
}

uint8_t twi_write_bytes(uint8_t addr, const uint8_t *buf, uint8_t n)
{
    uint8_t ok = start(addr << 1);
    for (uint8_t i = 0; ok && i < n; i++) ok = put(buf[i]);
    stop();
    return ok;
}

uint8_t twi_read_regs(uint8_t addr, uint8_t reg, uint8_t *buf, uint8_t n)
{
    if (!(start(addr << 1) && put(reg) && start((addr << 1) | 1))) {
        stop();
        return 0;
    }
    for (uint8_t i = 0; i < n; i++) {
        TWCR = (1 << TWINT) | (1 << TWEN) | (i < n - 1 ? (1 << TWEA) : 0);
        if (!wait()) { stop(); return 0; }
        buf[i] = TWDR;
    }
    stop();
    return 1;
}
