#ifndef MPU_H
#define MPU_H
#include <stdint.h>

/* MPU-6050 (GY-521, 주소 0x68). 지금 쓰는 칩은 클론이라 WHO_AM_I = 0x72.
 * 설정: 자이로 ±2000°/s (16.4 LSB per °/s), DLPF 188Hz, 출력 1kHz */

#define MPU_ADDR        0x68
#define MPU_LSB_PER_DPS 16.4
#define MPU_RAW_MAX     32767

uint8_t mpu_init(uint8_t *who);                    /* 성공 1. who = WHO_AM_I 값 */
uint8_t mpu_read_gyro3(int16_t g[3]);              /* X, Y, Z 원시값 (6바이트) */
uint8_t mpu_read_gyro1(uint8_t axis, int16_t *g);  /* 한 축만 (2바이트) */

/* FIFO: MPU가 1ms마다 X,Y,Z를 쌓음 (최대 1024바이트 = 170샘플) */
#define MPU_FIFO_SIZE   1024
#define MPU_FIFO_BURST  10                          /* 한 번에 읽는 최대 샘플 수 */
uint8_t mpu_fifo_reset(void);                      /* 비우고 자이로 X,Y,Z 쌓기 시작 */
uint8_t mpu_fifo_count(uint16_t *cnt);             /* 쌓인 바이트 수 */
uint8_t mpu_fifo_read(int16_t (*g)[3], uint8_t n); /* 샘플 n개 (n <= MPU_FIFO_BURST) */

#endif
