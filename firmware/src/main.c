/*
 * 딱밤 측정기 펌웨어 — 1단계: 1ms 틱, FND, 스위치
 * JKIT-128-1 / ATmega128 16MHz
 *
 * 확인 방법
 *  - 부팅: "8888"(모든 세그먼트+점) 1초 → "1234" 1.5초 (자리 순서 확인)
 *  - SW1 짧게: 카운터 +1
 *  - SW2 짧게: 카운터 -1
 *  - SW2 2초 길게: 카운터 0으로, FND에 "----" 0.5초
 *  - SW1 2초 길게: FND에 "8888" 0.5초 (길게 누름 확인용)
 *  - LED0/LED1: SW1/SW2가 눌려 있는 동안 켜짐
 *  - UART(COM5, 38400): 이벤트와 1ms 틱 상태 출력
 */
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdio.h>
#include "tick.h"
#include "fnd.h"
#include "sw.h"
#include "uart.h"

static void wait_ms(uint32_t d)
{
    uint32_t t0 = millis();
    while (millis() - t0 < d);
}

static void show_all_segments(void)
{
    for (uint8_t i = 0; i < 4; i++) fnd_raw(i, 0xFF);
}

int main(void)
{
    DDRB  |=  (1 << PB4);
    PORTB &= ~(1 << PB4);          /* 부저 끔 (2단계에서 Timer0으로 구동) */
    DDRA  = 0xFF;
    PORTA = 0x00;                  /* LED */

    uart_init();
    fnd_init();
    sw_init();
    tick_init();
    sei();

    printf("\n==== Flick meter: step 1 (tick / FND / switch) ====\n");

    show_all_segments();
    wait_ms(1000);
    fnd_text("1234");
    printf("FND shows 1234 (left->right). If reversed, flip sel_bit[] in fnd.c\n");
    wait_ms(1500);

    int16_t count = 0;
    fnd_num(count);

    uint32_t last_report = millis();
    uint32_t restore_at = 0;

    while (1) {
        /* 눌린 동안 LED */
        PORTA = (sw_down(1) ? 0x01 : 0) | (sw_down(2) ? 0x02 : 0);

        uint8_t ev = sw_event();
        switch (ev) {
        case SW1_SHORT:
            if (count < 9999) count++;
            printf("[%lu] SW1 short -> %d\n", millis(), count);
            fnd_num(count);
            break;
        case SW2_SHORT:
            if (count > 0) count--;
            printf("[%lu] SW2 short -> %d\n", millis(), count);
            fnd_num(count);
            break;
        case SW2_LONG:
            count = 0;
            printf("[%lu] SW2 long  -> reset\n", millis());
            fnd_text("----");
            restore_at = millis() + 500;
            break;
        case SW1_LONG:
            printf("[%lu] SW1 long\n", millis());
            show_all_segments();
            restore_at = millis() + 500;
            break;
        }

        if (restore_at && (int32_t)(millis() - restore_at) >= 0) {
            restore_at = 0;
            fnd_num(count);
        }

        if (millis() - last_report >= 5000) {
            last_report = millis();
            printf("[%lu] alive\n", last_report);
        }
    }
}
