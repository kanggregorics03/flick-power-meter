/*
 * 딱밤 측정기 펌웨어
 * JKIT-128-1 / ATmega128 16MHz
 *
 * 부팅 모드
 *  - 기본: 센서 테스트 (3단계, STARTUP_SENSOR_TEST = 1 인 동안)
 *  - SW1을 누른 채 리셋: 측정 흐름 (2단계 데모)
 */
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdio.h>
#include "tick.h"
#include "fnd.h"
#include "sw.h"
#include "uart.h"
#include "buzzer.h"
#include "led.h"
#include "app.h"

#define STARTUP_SENSOR_TEST 1

int main(void)
{
    uart_init();
    fnd_init();
    sw_init();
    led_init();
    buzzer_init();
    tick_init();
    sei();

    printf("\n==== Flick meter ====\n");
    printf("buzzer %s\n", BUZZER_ENABLE ? "ON" : "MUTED (BUZZER_ENABLE=0)");

    /* 디바운스가 끝날 때까지 잠깐 기다린 뒤 SW1 상태로 모드 결정 */
    uint32_t t0 = millis();
    while (millis() - t0 < 50);
    uint8_t sw1_held = sw_down(1);
    if (sw1_held) {
        fnd_text("FLo ");
        while (sw_down(1));            /* 뗄 때까지 기다려서 */
    }
    while (sw_event() != SW_NONE);     /* 그동안 쌓인 이벤트는 버림 */

    if (STARTUP_SENSOR_TEST && !sw1_held) sensor_test_run();
    else flow_run();
    for (;;);
}
