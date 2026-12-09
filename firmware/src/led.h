#ifndef LED_H
#define LED_H
#include <stdint.h>

/* 키트 LED 8개: PA0~PA7, High = 켜짐. 애니메이션은 led_update()를 메인 루프에서 계속 부른다. */

void    led_init(void);
void    led_set(uint8_t mask);           /* 애니메이션 멈추고 그대로 표시 */
void    led_wave(void);                  /* 대기 화면: 불빛이 왔다 갔다 */
void    led_gauge(uint8_t level);        /* 0~8칸까지 한 칸씩 차오름 */
uint8_t led_gauge_done(void);            /* 게이지가 목표까지 다 찼으면 1 */
uint8_t led_update(uint32_t now);        /* 게이지가 한 칸 오른 순간 1 (효과음용) */

/* 점수(0~999) → 게이지 칸 수(0~8) */
uint8_t led_level_from_score(uint16_t score);

#endif
