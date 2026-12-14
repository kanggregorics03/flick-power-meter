#include <stdlib.h>
#include "measure.h"
#include "mpu.h"
#include "tick.h"

#define ZERO_SAMPLES 100

static int16_t off[3];
static uint32_t next_sample;

static uint16_t to_dps(int32_t raw)          /* raw / 16.4 (양수만) */
{
    return (uint16_t)(raw * 10 / 164);
}

uint8_t meas_init(void)
{
    uint8_t who;
    return mpu_init(&who);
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
        while (millis() - t0 < MEAS_SAMPLE_MS);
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
    m->peak_dps = 0;
    m->axis = 0;
    m->sign = 1;
    m->saturated = 0;
    m->hit = 0;
    m->quiet_since = 0;
    m->errors = 0;
    next_sample = millis();
}

uint8_t meas_poll(meas_t *m, uint32_t now, uint16_t *cur_dps)
{
    if ((int32_t)(now - next_sample) < 0) return 0;
    next_sample = now + MEAS_SAMPLE_MS;

    int16_t g[3];
    if (!mpu_read_gyro3(g)) {
        m->errors++;
        return 0;
    }

    int32_t big = 0;
    uint8_t ax = 0;
    int8_t sg = 1;
    for (uint8_t a = 0; a < 3; a++) {
        if (g[a] == MPU_RAW_MAX || g[a] == -MPU_RAW_MAX - 1) m->saturated = 1;
        int32_t v = (int32_t)g[a] - off[a];
        int32_t mag = labs(v);
        if (mag > big) { big = mag; ax = a; sg = v < 0 ? -1 : 1; }
    }
    uint16_t d = to_dps(big);
    if (cur_dps) *cur_dps = d;

    if (d > m->peak_dps) {
        m->peak_dps = d;
        m->axis = ax;
        m->sign = sg;
    }
    if (d >= MEAS_HIT_DPS) m->hit = 1;
    if (m->hit) {
        if (d < MEAS_NOISE_DPS) { if (!m->quiet_since) m->quiet_since = now; }
        else m->quiet_since = 0;
    }
    return 1;
}

uint8_t meas_done_early(const meas_t *m, uint32_t now)
{
    return m->hit && m->quiet_since && now - m->quiet_since >= MEAS_QUIET_MS;
}

uint16_t meas_score(uint16_t peak_dps, uint16_t full_dps)
{
    if (peak_dps < MEAS_NOISE_DPS || full_dps == 0) return 0;
    uint32_t s = ((uint32_t)peak_dps * 999 + full_dps / 2) / full_dps;
    if (s == 0) s = 1;
    return s > 999 ? 999 : (uint16_t)s;
}
