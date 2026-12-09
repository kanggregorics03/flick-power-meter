#ifndef FND_H
#define FND_H
#include <stdint.h>

/* 키트 4자리 FND
 *  세그먼트: PC0~PC7 = A B C D E F G DP (High = 켜짐)
 *  자리 선택: PG0~PG3 (트랜지스터 경유, High = 선택)
 * 세그먼트 비트: bit0=A ... bit6=G, bit7=DP
 */
void fnd_init(void);
void fnd_isr(void);                          /* 1ms 틱에서 호출 */

void fnd_raw(uint8_t pos, uint8_t seg);      /* pos 0 = 왼쪽 자리 */
void fnd_num(uint16_t n);                    /* 0~9999, 앞자리 0은 끔 */
void fnd_text(const char *s);                /* 4글자: 0-9 - E r b A d L o P S t u n H 공백 */
void fnd_clear(void);

#endif
