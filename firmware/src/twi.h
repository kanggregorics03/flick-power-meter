#ifndef TWI_H
#define TWI_H
#include <stdint.h>

/* I2C 마스터 (PD0 = SCL, PD1 = SDA), 100kHz.
 * 모든 대기에 타임아웃이 있어 배선이 빠져도 멈추지 않는다. 실패하면 0을 돌려준다. */

void    twi_init(void);
uint8_t twi_probe(uint8_t addr);
uint8_t twi_write_reg(uint8_t addr, uint8_t reg, uint8_t val);
uint8_t twi_read_regs(uint8_t addr, uint8_t reg, uint8_t *buf, uint8_t n);
uint8_t twi_write_bytes(uint8_t addr, const uint8_t *buf, uint8_t n);

#endif
