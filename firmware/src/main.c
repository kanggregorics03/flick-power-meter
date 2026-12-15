/*
 * 딱밤 측정기 펌웨어
 * JKIT-128-1 / ATmega128 16MHz
 *
 * 부팅 모드
 *  - 기본: 측정 흐름 (대기 → 카운트다운 → 측정 → 결과)
 *  - SW1을 누른 채 리셋: 센서 테스트 (축·방향·포화·읽기 시간 확인)
 *  - SW2를 누른 채 리셋: 데이터 수집 (자이로 1kHz 원시값을 PC로, tools/capture.py)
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
#include "twi.h"
#include "lcd.h"
#include "app.h"

int main(void)
{
    uart_init();
    fnd_init();
    sw_init();
    led_init();
    buzzer_init();
    tick_init();
    twi_init();
    sei();

    printf("\n==== Flick meter ====\n");
    printf("buzzer %s\n", BUZZER_ENABLE ? "ON" : "MUTED (BUZZER_ENABLE=0)");

    /* 디바운스가 끝날 때까지 잠깐 기다린 뒤 SW1 상태로 모드 결정 */
    uint32_t t0 = millis();
    while (millis() - t0 < 50);
    uint8_t sw1_held = sw_down(1);
    uint8_t sw2_held = !sw1_held && sw_down(2);
    if (sw1_held) {
        fnd_text("SEnS");
        while (sw_down(1));            /* 뗄 때까지 기다려서 */
    } else if (sw2_held) {
        fnd_text("dAtA");
        while (sw_down(2));
    }
    while (sw_event() != SW_NONE);     /* 그동안 쌓인 이벤트는 버림 */

    lcd_init();
    if (sw2_held) {
        lcd_line(0, "Data capture");
        lcd_line(1, "PC: capture.py");
        capture_run();
    }
    if (sw1_held) {
        lcd_line(0, "Sensor test");
        lcd_line(1, "see serial log");
        sensor_test_run();
    } else {
        flow_run();
    }
    for (;;);
}
