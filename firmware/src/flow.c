/*
 * 측정 흐름 상태 머신 (4단계: 실제 자이로 측정)
 *
 *  대기     : FND = 최고 기록, LED 물결, LCD "Flick Meter / Best: n"
 *  SW1 짧게 : 카운트다운 3, 2, 1 (1초씩, 이때 판이 가만히 있는 상태로 영점)
 *             → 측정 최대 3초 (FND "----", LED = 지금 각속도, LCD "FLICK NOW!")
 *               판이 최고점에 닿으면 바로 끝
 *             점수 = min(999, 판이 젖혀진 각도 × 999 / 만점 각도)   (measure.h 참고)
 *  결과     : LED 게이지가 점수만큼 차오르며 FND 숫자도 같이 올라감
 *             → LCD에 점수·등급·판정 문구, 등급 효과음
 *             최고 기록을 넘으면 EEPROM에 저장, FND "bESt" 깜빡임
 *  SW2 짧게 : 어느 상태에서든 대기로 복귀
 *  SW2 길게 : 대기에서 최고 기록 0으로 (EEPROM도)
 *  SW1 길게 : 대기에서 "점수 조정 모드" (만점 각도 정하기)
 *             판을 여러 번 쳐 보면 매번 젖혀진 각도를 보여 주고,
 *             SW1 짧게 = 그중 가장 센 타격을 999점으로 저장
 *             SW1 길게 = 기본값(100°)으로 되돌림 / SW2 짧게 = 취소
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
#include "measure.h"
#include "app.h"

#define COUNTDOWN_STEP_MS  1000
#define MEASURE_MS         3000
#define RESULT_HOLD_MS     4000
#define ZERO_NOISE_MAX     200        /* 영점 잡을 때 잡음 p-p 한계 (raw, 약 12°/s) */

typedef enum { ST_IDLE, ST_COUNTDOWN, ST_MEASURE, ST_RESULT, ST_ADJUST } state_t;

static state_t  st;
static uint32_t st_t0;        /* 상태 진입 시각 */
static uint8_t  cd_num;       /* 카운트다운 숫자 */
static uint16_t score, best;
static uint16_t shown;        /* 결과 화면에서 올라가는 숫자 */
static uint8_t  new_record;
static uint16_t full_a10;     /* 이 각도(0.1° 단위)면 999점 */
static uint8_t  zero_ok;
static meas_t   ms;
/* 점수 조정 모드 */
static uint16_t adj_max;
static uint8_t  adj_hits;

/* 등급 문구 (1602 LCD는 한글 글꼴이 없어 영어로) */
static const char *const grade_msg[5] = {
    "Mosquito bite",     /* 1 모기 물림 */
    "Light tap",         /* 2 */
    "Solid flick!",      /* 3 */
    "Ouch! That hurts",  /* 4 */
    "Forehead BUMP!!",   /* 5 이마에 혹 남 */
};

static const char axis_ch[3] = { 'X', 'Y', 'Z' };

/* 판이 가만히 있을 때 영점. 잡음이 크면 0 (다음 기회에 다시) */
static uint8_t try_zero(void)
{
    uint16_t pp;
    if (!meas_zero(&pp)) { printf("  zero: read error\n"); return 0; }
    if (pp > ZERO_NOISE_MAX) { printf("  zero: board moving (p-p %u raw), retry\n", pp); return 0; }
    return 1;
}

static void led_bar(uint16_t dps)
{
    uint8_t n = dps / 250;                /* 한 칸 = 250°/s */
    led_set(n >= 8 ? 0xFF : (uint8_t)((1u << n) - 1));
}

static void lcd_adjust(const char *top)
{
    char l[17];
    lcd_line(0, top);
    snprintf(l, sizeof l, "max%3u.%u 999@%u", adj_max / 10, adj_max % 10, full_a10 / 10);
    lcd_line(1, l);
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
        zero_ok = try_zero();       /* 카운트다운 중에 영점 (실패하면 다음 숫자에서 다시) */
        st_t0 = millis();
        break;
    case ST_MEASURE:
        if (!zero_ok) printf("  !! zero not confirmed, using last offset\n");
        fnd_text("----");
        led_set(0);
        lcd_line(0, "   FLICK NOW!");    /* 측정 시작 전에 미리 쓰고 */
        lcd_line(1, "");
        sfx_go();
        printf("[%lu] MEASURE\n", now);
        st_t0 = millis();               /* 측정 3초는 LCD 쓰기가 끝난 뒤부터 */
        meas_start(&ms);
        break;
    case ST_ADJUST:
        fnd_text("CAL ");
        led_set(0);
        lcd_line(0, "Score adjust");
        lcd_line(1, "keep still...");
        printf("[%lu] ADJUST  current 999 @ %u.%u deg\n", now, full_a10 / 10, full_a10 % 10);
        while (!try_zero());
        adj_max = 0;
        adj_hits = 0;
        fnd_num(full_a10 / 10);
        lcd_adjust("Hit hard! SW1=ok");
        meas_start(&ms);
        st_t0 = millis();
        break;
    case ST_RESULT:
        score = meas_score(meas_angle10(&ms), full_a10);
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
        {
            uint16_t a = meas_angle10(&ms);
            printf("[%lu] RESULT angle=%u.%u deg  peak=%u dps  sat=%ums  top=%ums  off-axis=%u  "
                   "999@%u.%u  score=%u grade=%u%s%s%s\n",
                   now, a / 10, a % 10, ms.peak_dps, ms.sat_ms, ms.hit_ms, ms.off_peak,
                   full_a10 / 10, full_a10 % 10, score, grade_of(score),
                   new_record ? "  NEW RECORD (saved)" : "",
                   ms.state != 2 ? "  (no top reached)" : "",
                   ms.errors || ms.overflow ? "  (read errors)" : "");
        }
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
    printf("== flow mode ==\n");

    while (!meas_init()) {
        printf("MPU init FAILED (no ACK at 0x68). retry...\n");
        fnd_text("Err ");
        lcd_line(0, "MPU error");
        lcd_line(1, "check wiring");
        uint32_t t = millis();
        while (millis() - t < 1000);
    }
    full_a10 = storage_load_full(FULL_ANGLE10_DEFAULT, FULL_ANGLE10_MIN, FULL_ANGLE10_MAX);
    printf("MPU+FIFO ok. score 999 @ %u.%u deg (hinge axis %c%c)\n", full_a10 / 10, full_a10 % 10,
           axis_ch[HINGE_AXIS], HINGE_SIGN > 0 ? '+' : '-');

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
            else if (ev == SW1_LONG) enter(ST_ADJUST, now);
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
                    if (!zero_ok) { zero_ok = try_zero(); st_t0 = millis(); }
                }
            }
            break;

        case ST_MEASURE: {
            /* FIFO로 1ms 샘플을 받아 경첩 축 각도 적분 (LCD 쓰기 금지) */
            uint16_t cur = 0;
            meas_poll(&ms, &cur);
            led_bar(cur);
            if (now - st_t0 >= MEASURE_MS || ms.state == 2) {
                enter(ST_RESULT, now);
                result_phase = 0;
            }
            break;
        }

        case ST_ADJUST: {
            uint16_t cur = 0;
            meas_poll(&ms, &cur);
            led_bar(cur);
            if (ms.state == 2) {                /* 한 번 맞고 최고점 도달 */
                char l[17];
                uint16_t a = meas_angle10(&ms);
                adj_hits++;
                if (a > adj_max) adj_max = a;
                fnd_num(a / 10);
                printf("[%lu] ADJUST hit #%u  angle=%u.%u deg  peak=%u dps  sat=%ums  (would score %u)  max=%u.%u\n",
                       now, adj_hits, a / 10, a % 10, ms.peak_dps, ms.sat_ms,
                       meas_score(a, full_a10), adj_max / 10, adj_max % 10);
                snprintf(l, sizeof l, "#%u %u.%u deg", adj_hits, a / 10, a % 10);
                lcd_adjust(l);
                meas_rearm(&ms);                /* LCD 쓰기 뒤 FIFO 비우고, 판이 멈추면 다음 타격 */
            }
            if (ev == SW1_SHORT) {
                if (adj_max < FULL_ANGLE10_MIN) {
                    printf("[%lu] ADJUST: no strong hit yet (max %u < %u, 0.1deg)\n", now, adj_max, FULL_ANGLE10_MIN);
                    lcd_adjust("Too weak, again");
                } else {
                    full_a10 = adj_max > FULL_ANGLE10_MAX ? FULL_ANGLE10_MAX : adj_max;
                    storage_save_full(full_a10);
                    printf("[%lu] ADJUST saved: 999 @ %u.%u deg\n", now, full_a10 / 10, full_a10 % 10);
                    lcd_adjust("Saved!");
                    uint32_t t = millis();
                    while (millis() - t < 1500);
                    enter(ST_IDLE, millis());
                }
            } else if (ev == SW1_LONG) {
                full_a10 = FULL_ANGLE10_DEFAULT;
                storage_save_full(full_a10);
                printf("[%lu] ADJUST reset to default: 999 @ %u.%u deg\n", now, full_a10 / 10, full_a10 % 10);
                adj_max = 0;
                adj_hits = 0;
                fnd_num(full_a10 / 10);
                lcd_adjust("Default set");
            }
            break;
        }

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
