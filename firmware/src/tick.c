#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/atomic.h>
#include "tick.h"
#include "fnd.h"
#include "sw.h"
#include "buzzer.h"

static volatile uint32_t ms;
static volatile uint8_t  flag;
static volatile uint16_t overruns;

void tick_init(void)
{
    /* 16MHz / 64 = 250kHz, OCR2 = 249 → 1kHz */
    TCCR2 = (1 << WGM21) | (1 << CS21) | (1 << CS20);
    OCR2  = 249;
    TCNT2 = 0;
    TIMSK |= (1 << OCIE2);

    /* Timer1: 일반 모드, 분주 8 → 0.5µs 단위 자유 동작 카운터 */
    TCCR1A = 0;
    TCCR1B = (1 << CS11);
}

ISR(TIMER2_COMP_vect)
{
    ms++;
    if (flag) overruns++;
    flag = 1;
    fnd_isr();          /* 4자리 중 한 자리 갱신 → 자리당 250Hz */
    sw_isr();           /* 스위치 1ms 샘플링 */
    buzzer_isr();       /* 효과음 진행 */
}

uint32_t millis(void)
{
    uint32_t t;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { t = ms; }
    return t;
}

uint8_t tick_take(void)
{
    uint8_t f;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { f = flag; flag = 0; }
    return f;
}

uint16_t tick_overruns(void)
{
    uint16_t n;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { n = overruns; }
    return n;
}
