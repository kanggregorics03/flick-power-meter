/*
 * 딱밤 측정기 펌웨어 — 2단계: 효과음(무음 설정), LED 애니메이션, 동작 흐름
 * JKIT-128-1 / ATmega128 16MHz
 *
 * 아직 센서가 없으므로 점수는 가짜(난수)다. 흐름만 확인한다.
 *  대기     : FND = 최고 기록, LED 물결
 *  SW1 짧게 : 카운트다운 3, 2, 1 (1초씩) → 측정 3초 (FND "----")
 *  결과     : LED 게이지가 점수만큼 차오르며 FND 숫자도 같이 올라감 → 등급 효과음
 *             최고 기록을 넘으면 FND "bESt" 깜빡임 + 축하음, 3초 뒤 대기로
 *  SW2 짧게 : 어느 상태에서든 대기로 복귀
 *  SW2 길게 : 대기에서 최고 기록 0으로 (5단계에서 EEPROM 저장)
 * 부저는 buzzer.h 의 BUZZER_ENABLE = 0 이라 소리가 나지 않는다.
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

#define COUNTDOWN_STEP_MS  1000
#define MEASURE_MS         3000
#define RESULT_HOLD_MS     3000

typedef enum { ST_IDLE, ST_COUNTDOWN, ST_MEASURE, ST_RESULT } state_t;

static state_t  st;
static uint32_t st_t0;        /* 상태 진입 시각 */
static uint8_t  cd_num;       /* 카운트다운 숫자 */
static uint16_t score, best;
static uint16_t shown;        /* 결과 화면에서 올라가는 숫자 */
static uint8_t  new_record;

static uint16_t fake_score(void)
{
    static uint16_t lfsr = 0xACE1;
    lfsr ^= (uint16_t)millis();
    for (uint8_t i = 0; i < 7; i++)
        lfsr = (lfsr >> 1) ^ (-(lfsr & 1) & 0xB400);
    return lfsr % 1000;
}

static uint8_t grade_of(uint16_t s)
{
    uint8_t g = s / 200 + 1;
    return g > 5 ? 5 : g;
}

static void enter(state_t s, uint32_t now)
{
    st = s;
    st_t0 = now;
    switch (s) {
    case ST_IDLE:
        buzzer_stop();
        fnd_num(best);
        led_wave();
        printf("[%lu] IDLE  best=%u\n", now, best);
        break;
    case ST_COUNTDOWN:
        cd_num = 3;
        fnd_num(cd_num);
        led_set(0);
        sfx_count();
        printf("[%lu] COUNTDOWN\n", now);
        break;
    case ST_MEASURE:
        fnd_text("----");
        led_set(0xFF);
        sfx_go();
        printf("[%lu] MEASURE\n", now);
        break;
    case ST_RESULT:
        score = fake_score();
        new_record = score > best;
        if (new_record) best = score;
        shown = 0;
        fnd_num(0);
        led_gauge(led_level_from_score(score));
        printf("[%lu] RESULT score=%u grade=%u%s\n", now, score, grade_of(score),
               new_record ? "  NEW RECORD" : "");
        break;
    }
}

int main(void)
{
    uart_init();
    fnd_init();
    sw_init();
    led_init();
    buzzer_init();
    tick_init();
    sei();

    printf("\n==== Flick meter: step 2 (sound / LED / flow, fake score) ====\n");
    printf("buzzer %s\n", BUZZER_ENABLE ? "ON" : "MUTED (BUZZER_ENABLE=0)");

    enter(ST_IDLE, millis());
    uint8_t result_phase = 0;          /* 0: 게이지 진행, 1: 등급음 이후 대기 */

    while (1) {
        uint32_t now = millis();
        uint8_t ev = sw_event();

        if (ev == SW2_SHORT && st != ST_IDLE) {
            enter(ST_IDLE, now);
            continue;
        }

        uint8_t stepped = led_update(now);

        switch (st) {
        case ST_IDLE:
            if (ev == SW1_SHORT) enter(ST_COUNTDOWN, now);
            else if (ev == SW2_LONG) {
                best = 0;
                fnd_num(best);
                printf("[%lu] best reset\n", now);
            }
            break;

        case ST_COUNTDOWN:
            if (now - st_t0 >= COUNTDOWN_STEP_MS) {
                st_t0 = now;
                if (--cd_num == 0) enter(ST_MEASURE, now);
                else { fnd_num(cd_num); sfx_count(); }
            }
            break;

        case ST_MEASURE:
            if (now - st_t0 >= MEASURE_MS) {
                enter(ST_RESULT, now);
                result_phase = 0;
            }
            break;

        case ST_RESULT:
            if (result_phase == 0) {
                if (stepped) sfx_tick();
                /* 숫자는 게이지 속도에 맞춰 올라간다 */
                uint8_t lv = led_level_from_score(score);
                uint32_t dur = (uint32_t)lv * 90 + 1;
                uint32_t el = now - st_t0;
                shown = el >= dur ? score : (uint16_t)((uint32_t)score * el / dur);
                fnd_num(shown);
                if (led_gauge_done() && shown == score) {
                    result_phase = 1;
                    st_t0 = now;
                    if (new_record) sfx_record(); else sfx_grade(grade_of(score));
                }
            } else {
                if (new_record) {        /* "bESt" 와 점수 번갈아 */
                    if (((now - st_t0) / 400) & 1) fnd_text("bESt"); else fnd_num(score);
                }
                if (now - st_t0 >= RESULT_HOLD_MS) enter(ST_IDLE, now);
            }
            break;
        }
    }
}
