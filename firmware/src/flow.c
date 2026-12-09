/*
 * 측정 흐름 상태 머신. 4단계에서 가짜 점수를 실제 측정으로 바꾼다.
 *
 * 아직 센서 값을 쓰지 않으므로 점수는 가짜(난수)다.
 *  대기     : FND = 최고 기록, LED 물결, LCD "Flick Meter / Best: n"
 *  SW1 짧게 : 카운트다운 3, 2, 1 (1초씩) → 측정 3초 (FND "----", LCD "FLICK NOW!")
 *  결과     : LED 게이지가 점수만큼 차오르며 FND 숫자도 같이 올라감
 *             → LCD에 점수·등급·판정 문구, 등급 효과음
 *             최고 기록을 넘으면 EEPROM에 저장, FND "bESt" 깜빡임
 *  SW2 짧게 : 어느 상태에서든 대기로 복귀
 *  SW2 길게 : 대기에서 최고 기록 0으로 (EEPROM도)
 * 측정 3초 동안에는 LCD에 쓰지 않는다 (I2C를 센서에 양보).
 * 부저는 buzzer.h 의 BUZZER_ENABLE = 0 이라 소리가 나지 않는다.
 */
#include <avr/io.h>
#include <stdio.h>
#include "tick.h"
#include "fnd.h"
#include "sw.h"
#include "buzzer.h"
#include "led.h"
#include "lcd.h"
#include "storage.h"
#include "app.h"

#define COUNTDOWN_STEP_MS  1000
#define MEASURE_MS         3000
#define RESULT_HOLD_MS     4000

typedef enum { ST_IDLE, ST_COUNTDOWN, ST_MEASURE, ST_RESULT } state_t;

static state_t  st;
static uint32_t st_t0;        /* 상태 진입 시각 */
static uint8_t  cd_num;       /* 카운트다운 숫자 */
static uint16_t score, best;
static uint16_t shown;        /* 결과 화면에서 올라가는 숫자 */
static uint8_t  new_record;

/* 등급 문구 (1602 LCD는 한글 글꼴이 없어 영어로) */
static const char *const grade_msg[5] = {
    "Mosquito bite",     /* 1 모기 물림 */
    "Light tap",         /* 2 */
    "Solid flick!",      /* 3 */
    "Ouch! That hurts",  /* 4 */
    "Forehead BUMP!!",   /* 5 이마에 혹 남 */
};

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

static void lcd_idle(void)
{
    char l[17];
    snprintf(l, sizeof l, "Best: %u", best);
    lcd_line(0, "  Flick  Meter");
    lcd_line(1, l);
}

static void enter(state_t s, uint32_t now)
{
    char l[17];
    st = s;
    st_t0 = now;
    switch (s) {
    case ST_IDLE:
        buzzer_stop();
        fnd_num(best);
        led_wave();
        lcd_idle();
        printf("[%lu] IDLE  best=%u\n", now, best);
        break;
    case ST_COUNTDOWN:
        cd_num = 3;
        fnd_num(cd_num);
        led_set(0);
        sfx_count();
        lcd_line(0, "Get ready...");
        lcd_line(1, "       3");
        printf("[%lu] COUNTDOWN\n", now);
        break;
    case ST_MEASURE:
        fnd_text("----");
        led_set(0xFF);
        lcd_line(0, "   FLICK NOW!");    /* 측정 시작 전에 미리 쓰고 */
        lcd_line(1, "");
        st_t0 = millis();               /* 측정 3초는 LCD 쓰기가 끝난 뒤부터 */
        sfx_go();
        printf("[%lu] MEASURE\n", now);
        break;
    case ST_RESULT:
        score = fake_score();
        new_record = score > best;
        if (new_record) {
            best = score;
            storage_save_best(best);
        }
        shown = 0;
        fnd_num(0);
        led_gauge(led_level_from_score(score));
        lcd_line(0, "Scoring...");
        snprintf(l, sizeof l, "Best: %u", best);
        lcd_line(1, l);
        printf("[%lu] RESULT score=%u grade=%u%s\n", now, score, grade_of(score),
               new_record ? "  NEW RECORD (saved)" : "");
        break;
    }
}

static void lcd_result(void)
{
    char l[17];
    uint8_t g = grade_of(score);
    if (new_record) snprintf(l, sizeof l, "NEW BEST! %u", score);
    else            snprintf(l, sizeof l, "Score %3u  Lv %u", score, g);
    lcd_line(0, l);
    lcd_line(1, grade_msg[g - 1]);
}

void flow_run(void)
{
    printf("== flow mode (fake score) ==\n");

    best = storage_load_best();
    printf("best from EEPROM: %u\n", best);
    printf("LCD %s\n", lcd_ok() ? "found" : "NOT found (continuing without it)");

    enter(ST_IDLE, millis());
    uint8_t result_phase = 0;          /* 0: 게이지 진행, 1: 결과 표시 */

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
                storage_save_best(0);
                fnd_num(best);
                lcd_line(0, "Best cleared");
                lcd_line(1, "Best: 0");
                printf("[%lu] best reset (saved)\n", now);
            }
            break;

        case ST_COUNTDOWN:
            if (now - st_t0 >= COUNTDOWN_STEP_MS) {
                st_t0 = now;
                if (--cd_num == 0) enter(ST_MEASURE, now);
                else {
                    char l[17];
                    snprintf(l, sizeof l, "       %u", cd_num);
                    fnd_num(cd_num);
                    lcd_line(1, l);
                    sfx_count();
                }
            }
            break;

        case ST_MEASURE:
            /* 4단계: 여기서 1ms마다 자이로를 읽어 피크를 기록한다 (LCD 쓰기 금지) */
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
                    lcd_result();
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
