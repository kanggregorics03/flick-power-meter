#include <util/delay.h>
#include "mpu.h"
#include "twi.h"

#define REG_SMPLRT_DIV   0x19
#define REG_CONFIG       0x1A
#define REG_GYRO_CONFIG  0x1B
#define REG_GYRO_XOUT_H  0x43
#define REG_PWR_MGMT_1   0x6B
#define REG_WHO_AM_I     0x75

uint8_t mpu_init(uint8_t *who)
{
    uint8_t w = 0;
    if (!twi_read_regs(MPU_ADDR, REG_WHO_AM_I, &w, 1)) return 0;
    if (who) *who = w;

    if (!twi_write_reg(MPU_ADDR, REG_PWR_MGMT_1, 0x80)) return 0;   /* 리셋 */
    _delay_ms(100);
    if (!twi_write_reg(MPU_ADDR, REG_PWR_MGMT_1, 0x01)) return 0;   /* 깨움, X 자이로 PLL 클럭 */
    _delay_ms(10);
    if (!twi_write_reg(MPU_ADDR, REG_CONFIG, 0x01)) return 0;       /* DLPF 188Hz → 내부 1kHz */
    if (!twi_write_reg(MPU_ADDR, REG_SMPLRT_DIV, 0x00)) return 0;   /* 1kHz / (1+0) */
    if (!twi_write_reg(MPU_ADDR, REG_GYRO_CONFIG, 0x18)) return 0;  /* ±2000°/s */
    _delay_ms(50);                                                   /* 필터 안정화 */

    uint8_t chk = 0;
    if (!twi_read_regs(MPU_ADDR, REG_GYRO_CONFIG, &chk, 1)) return 0;
    return (chk & 0x18) == 0x18;
}

uint8_t mpu_read_gyro3(int16_t g[3])
{
    uint8_t b[6];
    if (!twi_read_regs(MPU_ADDR, REG_GYRO_XOUT_H, b, 6)) return 0;
    for (uint8_t i = 0; i < 3; i++)
        g[i] = (int16_t)((b[2 * i] << 8) | b[2 * i + 1]);
    return 1;
}

uint8_t mpu_read_gyro1(uint8_t axis, int16_t *g)
{
    uint8_t b[2];
    if (axis > 2) return 0;
    if (!twi_read_regs(MPU_ADDR, REG_GYRO_XOUT_H + 2 * axis, b, 2)) return 0;
    *g = (int16_t)((b[0] << 8) | b[1]);
    return 1;
}

/* ---- FIFO (자이로 X,Y,Z 6바이트 단위, 1kHz) ---- */
#define REG_FIFO_EN      0x23
#define REG_USER_CTRL    0x6A
#define REG_FIFO_COUNTH  0x72
#define REG_FIFO_R_W     0x74

uint8_t mpu_fifo_reset(void)
{
    if (!twi_write_reg(MPU_ADDR, REG_FIFO_EN, 0x00)) return 0;
    if (!twi_write_reg(MPU_ADDR, REG_USER_CTRL, 0x04)) return 0;   /* FIFO_RESET */
    if (!twi_write_reg(MPU_ADDR, REG_USER_CTRL, 0x40)) return 0;   /* FIFO_EN */
    return twi_write_reg(MPU_ADDR, REG_FIFO_EN, 0x70);              /* 자이로 X,Y,Z */
}

uint8_t mpu_fifo_count(uint16_t *cnt)
{
    uint8_t c[2];
    if (!twi_read_regs(MPU_ADDR, REG_FIFO_COUNTH, c, 2)) return 0;
    *cnt = ((uint16_t)c[0] << 8) | c[1];
    return 1;
}

uint8_t mpu_fifo_read(int16_t (*g)[3], uint8_t n)
{
    uint8_t b[6 * MPU_FIFO_BURST];
    if (n > MPU_FIFO_BURST) return 0;
    if (!twi_read_regs(MPU_ADDR, REG_FIFO_R_W, b, n * 6)) return 0;
    for (uint8_t i = 0; i < n; i++)
        for (uint8_t a = 0; a < 3; a++)
            g[i][a] = (int16_t)((b[6 * i + 2 * a] << 8) | b[6 * i + 2 * a + 1]);
    return 1;
}
