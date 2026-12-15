#include <avr/io.h>
#include <util/atomic.h>
#include "sw.h"

typedef struct {
    uint8_t  bit;        /* PINE 비트 */
    uint8_t  stable;     /* 디바운스된 상태 (1 = 눌림) */
    uint8_t  cnt;        /* 상태가 바뀐 채 유지된 ms */
    uint16_t held;       /* 눌린 시간 ms */
    uint8_t  long_sent;
    uint8_t  ev_short, ev_long;
} button_t;

static button_t btn[2] = {
    { 4, 0, 0, 0, 0, SW1_SHORT, SW1_LONG },
    { 5, 0, 0, 0, 0, SW2_SHORT, SW2_LONG },
};

#define QSIZE 8
static volatile uint8_t q[QSIZE];
static volatile uint8_t qh, qt;

static void push(uint8_t ev)
{
    uint8_t n = (qh + 1) & (QSIZE - 1);
    if (n != qt) { q[qh] = ev; qh = n; }   /* 꽉 차면 버림 */
}

void sw_init(void)
{
    DDRE  &= ~((1 << 4) | (1 << 5));
    PORTE &= ~((1 << 4) | (1 << 5));       /* 키트에 외부 풀업 있음 */
}

void sw_isr(void)
{
    uint8_t pins = PINE;
    for (uint8_t i = 0; i < 2; i++) {
        button_t *b = &btn[i];
        uint8_t raw = !(pins & (1 << b->bit));
        if (raw != b->stable) {
            if (++b->cnt >= SW_DEBOUNCE_MS) {
                b->stable = raw;
                b->cnt = 0;
                if (raw) {                      /* 눌림 시작 */
                    b->held = 0;
                    b->long_sent = 0;
                } else if (!b->long_sent) {     /* 짧게 눌렀다 뗌 */
                    push(b->ev_short);
                }
            }
        } else {
            b->cnt = 0;
        }
        if (b->stable && !b->long_sent) {
            if (++b->held >= SW_LONG_MS) {      /* 길게: 누른 채 2초가 되는 순간 */
                b->long_sent = 1;
                push(b->ev_long);
            }
        }
    }
}

uint8_t sw_event(void)
{
    uint8_t ev = SW_NONE;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        if (qt != qh) { ev = q[qt]; qt = (qt + 1) & (QSIZE - 1); }
    }
    return ev;
}

uint8_t sw_down(uint8_t n)
{
    /* 인터럽트가 바꾸는 값이라 volatile로 읽어야 함 (안 그러면 LTO가 대기 루프를 무한 루프로 만듦) */
    return (n == 1 || n == 2) ? *(volatile uint8_t *)&btn[n - 1].stable : 0;
}
