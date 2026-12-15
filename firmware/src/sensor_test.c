/*
 * 3단계: 센서 테스트 모드
 *  - MPU 초기화 → 정지 상태 영점(축마다 200회 평균)
 *  - 2ms마다 X/Y/Z 자이로를 읽어, 판을 한 번 때린 "타격 이벤트"마다 축별 최대/최소를 출력
 *    → 경첩 축이 어느 축인지, 때리는 방향이 +인지 -인지, 포화(±2000°/s)되는지 확인
 *  - 한 축(2바이트) 읽기 시간도 재서, 실제 측정(1kHz, 한 축)에 여유가 있는지 확인
 *
 *  FND : 마지막 타격의 최대 각속도(°/s, 가장 크게 움직인 축)
 *  LED : 지금 각속도 크기 막대 (한 칸 = 125°/s)
 *  SW1 짧게 : 영점 다시 잡기 (판을 가만히 둔 채)
 *  SW2 짧게 : 지금까지의 축별 최대/최소 요약 출력 후 초기화
 */
#include <avr/io.h>
#include <stdio.h>
#include "uart.h"
#include <stdlib.h>
#include "app.h"
#include "tick.h"
#include "fnd.h"
#include "sw.h"
#include "led.h"
#include "twi.h"
#include "mpu.h"

#define SAMPLE_EVERY_MS  2        /* 6바이트 읽기(약 0.9ms)라 500Hz로 */
#define HIT_START_DPS    100
#define HIT_END_DPS      30
#define HIT_END_MS       300
#define CAL_SAMPLES      200

static int16_t off[3];

static int16_t to_dps(int32_t raw)          /* raw / 16.4 */
{
    return (int16_t)(raw * 10 / 164);
}

static void wait_ms(uint16_t d)
{
    uint32_t t0 = millis();
    while (millis() - t0 < d);
}

static uint8_t calibrate(void)
{
    int32_t sum[3] = { 0, 0, 0 };
    int16_t g[3], mn[3], mx[3];
    fnd_text("CAL ");
    led_set(0);
    for (uint16_t i = 0; i < CAL_SAMPLES; i++) {
        if (!mpu_read_gyro3(g)) return 0;
        for (uint8_t a = 0; a < 3; a++) {
            sum[a] += g[a];
            if (i == 0 || g[a] < mn[a]) mn[a] = g[a];
            if (i == 0 || g[a] > mx[a]) mx[a] = g[a];
        }
        wait_ms(2);
    }
    for (uint8_t a = 0; a < 3; a++) off[a] = sum[a] / CAL_SAMPLES;
    printf("zero offset  X=%d Y=%d Z=%d  (noise p-p X=%d Y=%d Z=%d raw)\n",
           off[0], off[1], off[2], mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2]);
    if (mx[0] - mn[0] > 200 || mx[1] - mn[1] > 200 || mx[2] - mn[2] > 200)
        printf("  !! board moved during zeroing? press SW1 to redo while still\n");
    return 1;
}

static void measure_read_time(void)
{
    uint16_t worst1 = 0, worst3 = 0;
    uint32_t sum1 = 0, sum3 = 0;
    int16_t v, g[3];
    for (uint8_t i = 0; i < 50; i++) {
        uint16_t t = t1_now();
        mpu_read_gyro1(0, &v);
        uint16_t d = t1_now() - t;
        sum1 += d; if (d > worst1) worst1 = d;

        t = t1_now();
        mpu_read_gyro3(g);
        d = t1_now() - t;
        sum3 += d; if (d > worst3) worst3 = d;
    }
    printf("read time  1-axis avg %lu us / max %u us,  3-axis avg %lu us / max %u us\n",
           T1_TO_US(sum1 / 50), T1_TO_US(worst1), T1_TO_US(sum3 / 50), T1_TO_US(worst3));
    printf("  -> 1kHz single-axis sampling has %s\n",
           T1_TO_US(worst1) < 800 ? "enough margin" : "TOO LITTLE margin");
}

void sensor_test_run(void)
{
    uint8_t who = 0;
    printf("== sensor test mode ==\n");
    twi_init();

    while (!mpu_init(&who)) {
        printf("MPU init FAILED (no ACK at 0x68). retry...\n");
        fnd_text("Err ");
        wait_ms(1000);
    }
    printf("MPU ok, WHO_AM_I=0x%02X%s\n", who,
           (who == 0x68 || who == 0x72) ? "" : "  (unexpected, continuing)");

    measure_read_time();
    while (!calibrate()) {
        printf("read error during zeroing, retry\n");
        fnd_text("Err ");
        wait_ms(500);
    }
    printf("Hit the board. Each hit prints per-axis max/min in deg/s.\n");
    printf("  hinge axis = the one with a big value; hit direction = its sign\n");
    fnd_num(0);

    /* 타격 이벤트 */
    uint8_t  in_hit = 0;
    uint32_t quiet_since = 0, hit_t0 = 0;
    int32_t  hmax[3], hmin[3];
    uint16_t hsat = 0;
    /* 누적 */
    int32_t  smax[3] = { 0, 0, 0 }, smin[3] = { 0, 0, 0 };
    uint16_t hits = 0, errors = 0;
    uint32_t next_sample = millis();

    while (1) {
        uint32_t now = millis();
        uint8_t ev = sw_event();

        if (ev == SW1_SHORT) {
            printf("re-zeroing...\n");
            if (!calibrate()) errors++;
            fnd_num(0);
            continue;
        }
        if (ev == SW2_SHORT) {
            printf("SUMMARY %u hits:  X[%d, %d]  Y[%d, %d]  Z[%d, %d] deg/s, read errors %u\n",
                   hits, to_dps(smin[0]), to_dps(smax[0]), to_dps(smin[1]), to_dps(smax[1]),
                   to_dps(smin[2]), to_dps(smax[2]), errors);
            for (uint8_t a = 0; a < 3; a++) smax[a] = smin[a] = 0;
            hits = 0;
            errors = 0;
        }

        if ((int32_t)(now - next_sample) < 0) continue;
        next_sample = now + SAMPLE_EVERY_MS;

        int16_t g[3];
        if (!mpu_read_gyro3(g)) {
            errors++;
            if (errors % 50 == 1) printf("read error (%u)\n", errors);
            fnd_text("Err ");
            continue;
        }

        int32_t v[3];
        int32_t big = 0;
        uint8_t sat = 0;
        for (uint8_t a = 0; a < 3; a++) {
            if (g[a] == 32767 || g[a] == -32768) sat = 1;
            v[a] = (int32_t)g[a] - off[a];
            int32_t m = labs(v[a]);
            if (m > big) big = m;
        }
        int16_t big_dps = to_dps(big);

        /* LED: 지금 크기 */
        uint8_t bars = big_dps / 125;
        led_set(bars >= 8 ? 0xFF : (uint8_t)((1u << bars) - 1));

        if (!in_hit) {
            if (big_dps >= HIT_START_DPS) {
                in_hit = 1;
                hit_t0 = now;
                quiet_since = 0;
                hsat = 0;
                for (uint8_t a = 0; a < 3; a++) hmax[a] = hmin[a] = v[a];
            }
        }
        if (in_hit) {
            for (uint8_t a = 0; a < 3; a++) {
                if (v[a] > hmax[a]) hmax[a] = v[a];
                if (v[a] < hmin[a]) hmin[a] = v[a];
            }
            if (sat) hsat++;
            if (big_dps < HIT_END_DPS) {
                if (!quiet_since) quiet_since = now;
                else if (now - quiet_since >= HIT_END_MS) {
                    in_hit = 0;
                    hits++;
                    /* 가장 크게 움직인 축 */
                    uint8_t ax = 0;
                    int32_t best = 0;
                    for (uint8_t a = 0; a < 3; a++) {
                        int32_t m = hmax[a] > -hmin[a] ? hmax[a] : -hmin[a];
                        if (m > best) { best = m; ax = a; }
                        if (hmax[a] > smax[a]) smax[a] = hmax[a];
                        if (hmin[a] < smin[a]) smin[a] = hmin[a];
                    }
                    int8_t sign = hmax[ax] >= -hmin[ax] ? 1 : -1;
                    printf("HIT #%u  X[%5d,%5d]  Y[%5d,%5d]  Z[%5d,%5d]  -> axis %c %c  peak %d deg/s%s  (%lums)\n",
                           hits,
                           to_dps(hmin[0]), to_dps(hmax[0]),
                           to_dps(hmin[1]), to_dps(hmax[1]),
                           to_dps(hmin[2]), to_dps(hmax[2]),
                           'X' + ax, sign > 0 ? '+' : '-', to_dps(best),
                           hsat ? "  SATURATED" : "",
                           now - hit_t0 - HIT_END_MS);
                    fnd_num(to_dps(best));
                }
            } else {
                quiet_since = 0;
            }
        }
    }
}
