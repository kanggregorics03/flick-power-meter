#ifndef TICK_H
#define TICK_H
#include <stdint.h>

/* Timer2 CTC 1ms 틱. Timer0은 부저(PB4 = OC0)용으로 비워 둔다. */
void     tick_init(void);
uint32_t millis(void);

/* 1ms마다 세워지는 플래그 (나중에 MPU 샘플링에 사용) */
uint8_t  tick_take(void);      /* 플래그가 서 있으면 내리고 1 */
uint16_t tick_overruns(void);  /* 플래그를 가져가기 전에 다음 틱이 온 횟수 */

#endif
