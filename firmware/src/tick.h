#ifndef TICK_H
#define TICK_H
#include <stdint.h>

/* Timer2 CTC 1ms 틱. Timer0은 부저(PB4 = OC0)용으로 비워 둔다. */
void     tick_init(void);
uint32_t millis(void);

/* 1ms마다 세워지는 플래그 (나중에 MPU 샘플링에 사용) */
uint8_t  tick_take(void);      /* 플래그가 서 있으면 내리고 1 */
uint16_t tick_overruns(void);  /* 플래그를 가져가기 전에 다음 틱이 온 횟수 */

/* 짧은 구간 시간 재기: Timer1 자유 동작, 0.5µs 단위 (32ms에서 한 바퀴) */
#include <avr/io.h>
static inline uint16_t t1_now(void) { return TCNT1; }
#define T1_TO_US(d) ((d) / 2)

#endif
