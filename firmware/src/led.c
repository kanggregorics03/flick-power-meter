#include <avr/io.h>
#include "led.h"

#define WAVE_STEP_MS   80
#define GAUGE_STEP_MS  90

enum { MODE_STATIC, MODE_WAVE, MODE_GAUGE };

static uint8_t  mode;
static uint32_t last;
static uint8_t  pos;
static int8_t   dir = 1;
static uint8_t  level, target;

void led_init(void)
{
    DDRA  = 0xFF;
    PORTA = 0x00;
}

void led_set(uint8_t mask)
{
    mode = MODE_STATIC;
    PORTA = mask;
}

void led_wave(void)
{
    mode = MODE_WAVE;
    pos = 0;
    dir = 1;
    last = 0;
}

void led_gauge(uint8_t lv)
{
    mode = MODE_GAUGE;
    level = 0;
    target = lv > 8 ? 8 : lv;
    PORTA = 0;
    last = 0;
}

uint8_t led_gauge_done(void)
{
    return mode != MODE_GAUGE || level >= target;
}

uint8_t led_level_from_score(uint16_t score)
{
    if (score == 0) return 0;
    if (score > 999) score = 999;
    return (uint8_t)(((uint32_t)score * 8 + 998) / 999);   /* 1점이라도 있으면 1칸 */
}

uint8_t led_update(uint32_t now)
{
    switch (mode) {
    case MODE_WAVE:
        if (now - last < WAVE_STEP_MS) return 0;
        last = now;
    {
        static uint8_t prev;
        PORTA = (1 << pos) | (1 << prev);      /* 머리 + 꼬리 한 칸 */
        prev = pos;
        if (pos == 7) dir = -1;
        else if (pos == 0) dir = 1;
        pos += dir;
    }
        return 0;

    case MODE_GAUGE:
        if (level >= target || now - last < GAUGE_STEP_MS) return 0;
        last = now;
        level++;
        PORTA = (uint8_t)((1u << level) - 1);
        return 1;

    default:
        return 0;
    }
}
