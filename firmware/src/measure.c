#include <stdlib.h>
#include "measure.h"
#include "mpu.h"
#include "tick.h"

#define ZERO_SAMPLES 100
#define SAT_RAW      32760
#define HIT_RAW      ((int32_t)MEAS_HIT_DPS * 164 / 10)
#define QUIET_RAW    ((int32_t)30 * 164 / 10)     /* 30°/s */
#define QUIET_MS     300

static int16_t off[3];

uint8_t meas_init(void)
{
    uint8_t who;
    uint16_t c0, c1;
    if (!mpu_init(&who)) return 0;
    /* FIFO 점검: 30ms 동안 약 180바이트 쌓여야 함 */
    if (!mpu_fifo_reset() || !mpu_fifo_count(&c0)) return 0;
    uint32_t t = millis();
    while (millis() - t < 30);
    if (!mpu_fifo_count(&c1)) return 0;
    return c1 >= 60 && c1 > c0;
}

uint8_t meas_zero(uint16_t *noise_pp)
{
    int32_t sum[3] = { 0, 0, 0 };
    int16_t g[3], mn[3], mx[3];
    uint16_t pp = 0;
    for (uint8_t i = 0; i < ZERO_SAMPLES; i++) {
        uint32_t t0 = millis();
        if (!mpu_read_gyro3(g)) return 0;
        for (uint8_t a = 0; a < 3; a++) {
            sum[a] += g[a];
            if (i == 0 || g[a] < mn[a]) mn[a] = g[a];
            if (i == 0 || g[a] > mx[a]) mx[a] = g[a];
        }
        while (millis() - t0 < 2);
    }
    for (uint8_t a = 0; a < 3; a++) {
        off[a] = sum[a] / ZERO_SAMPLES;
        if ((uint16_t)(mx[a] - mn[a]) > pp) pp = mx[a] - mn[a];
    }
    if (noise_pp) *noise_pp = pp;
    return 1;
}

void meas_start(meas_t *m)
{
    m->state = 0;
    m->angle_udeg = 0;
    m->peak_dps = 0;
    m->sat_ms = 0;
    m->hit_ms = 0;
    m->off_peak = 0;
    m->errors = 0;
    m->overflow = 0;
    m->quiet_ms = 0;
    if (!mpu_fifo_reset()) m->errors++;
}

void meas_rearm(meas_t *m)
{
    meas_start(m);
    m->state = 3;
}

static uint16_t raw_to_dps(int32_t raw)
{
    if (raw <= 0) return 0;
    return (uint16_t)(raw * 10 / 164);
}

static void process(meas_t *m, const int16_t g[3], uint16_t *cur_dps)
{
    int32_t h = ((int32_t)g[HINGE_AXIS] - off[HINGE_AXIS]) * HINGE_SIGN;
    uint8_t sat = HINGE_SIGN > 0 ? g[HINGE_AXIS] >= SAT_RAW : g[HINGE_AXIS] <= -SAT_RAW;
    if (cur_dps) *cur_dps = raw_to_dps(h);

    if (m->state == 3) {                    /* 판이 멈출 때까지 기다림 */
        m->quiet_ms = labs(h) < QUIET_RAW ? m->quiet_ms + 1 : 0;
        if (m->quiet_ms >= QUIET_MS) m->state = 0;
        return;
    }
    if (m->state == 0 && h >= HIT_RAW) m->state = 1;
    if (m->state != 1) return;

    if (h <= 0) {                           /* 최고점: 끝 */
        m->state = 2;
        return;
    }
    m->angle_udeg += h;                     /* 원시값 합 (나중에 0.1° 로 환산) */
    m->hit_ms++;
    uint16_t d = raw_to_dps(h);
    if (d > m->peak_dps) m->peak_dps = d;
    if (sat) m->sat_ms++;
    for (uint8_t a = 0; a < 3; a++) {
        if (a == HINGE_AXIS) continue;
        uint16_t o = raw_to_dps(labs((int32_t)g[a] - off[a]));
        if (o > m->off_peak) m->off_peak = o;
    }
}

void meas_poll(meas_t *m, uint16_t *cur_dps)
{
    uint16_t cnt;
    if (!mpu_fifo_count(&cnt)) { m->errors++; return; }
    if (cnt >= MPU_FIFO_SIZE - 6) {         /* 넘침: 순서가 어긋났으니 비우고 다시 */
        m->overflow = 1;
        mpu_fifo_reset();
        return;
    }
    uint8_t n = cnt / 6;
    if (!n) return;
    if (n > MPU_FIFO_BURST) n = MPU_FIFO_BURST;
    int16_t g[MPU_FIFO_BURST][3];
    if (!mpu_fifo_read(g, n)) { m->errors++; return; }
    for (uint8_t i = 0; i < n; i++) process(m, g[i], cur_dps);
}

uint16_t meas_angle10(const meas_t *m)
{
    /* Σraw × 1ms / 16.4 LSB per °/s / 1000 ms → °,  ×10 → 0.1° */
    return (uint16_t)(m->angle_udeg / 1640);
}

uint16_t meas_score(uint16_t angle10, uint16_t full_angle10)
{
    if (angle10 < MEAS_MIN_ANGLE10 || full_angle10 == 0) return 0;
    uint32_t s = ((uint32_t)angle10 * 999 + full_angle10 / 2) / full_angle10;
    if (s == 0) s = 1;
    return s > 999 ? 999 : (uint16_t)s;
}
