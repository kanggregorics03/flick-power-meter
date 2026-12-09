#ifndef SW_H
#define SW_H
#include <stdint.h>

/* SW1 = PE4, SW2 = PE5. 외부 풀업이라 누르면 0. */
enum {
    SW_NONE = 0,
    SW1_SHORT,
    SW1_LONG,
    SW2_SHORT,
    SW2_LONG,
};

#define SW_DEBOUNCE_MS  20
#define SW_LONG_MS      2000

void    sw_init(void);
void    sw_isr(void);          /* 1ms 틱에서 호출 */
uint8_t sw_event(void);        /* 쌓인 이벤트 하나 꺼내기, 없으면 SW_NONE */
uint8_t sw_down(uint8_t n);    /* n = 1 또는 2, 디바운스된 현재 눌림 상태 */

#endif
