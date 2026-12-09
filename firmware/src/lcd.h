#ifndef LCD_H
#define LCD_H
#include <stdint.h>

/* I2C 1602 LCD (PCF8574 변환 보드, 주소 0x27 또는 0x3F 자동 감지)
 * PCF8574 핀: P0=RS P1=RW P2=EN P3=백라이트 P4~P7=D4~D7
 * LCD가 없으면 모든 함수가 아무 일도 하지 않는다 (나머지 기능은 그대로 동작).
 * 한 줄 쓰기에 수 ms가 걸리므로 측정 3초 동안에는 부르지 않는다. */

uint8_t lcd_init(void);                          /* 찾으면 1 */
uint8_t lcd_ok(void);
void    lcd_clear(void);
void    lcd_line(uint8_t row, const char *s);    /* 16칸을 s로 채우고 남는 칸은 공백 */

#endif
