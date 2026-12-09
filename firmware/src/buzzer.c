#include <avr/io.h>
#include <util/atomic.h>
#include "buzzer.h"

static const note_t *volatile seq;
static volatile uint8_t  seq_len, seq_idx;
static volatile uint16_t left_ms;

static void out_off(void)
{
    TCCR0 = 0;                     /* 타이머 정지, OC0 분리 */
    PORTB &= ~(1 << PB4);          /* 트랜지스터 끔 */
}

/* Timer0 분주 선택값: CS02:0 = 1:1 2:8 3:32 4:64 5:128 6:256 7:1024 */
static void out_tone(uint16_t hz)
{
#if BUZZER_ENABLE
    static const uint16_t div[] = { 1, 8, 32, 64, 128, 256, 1024 };
    if (hz == 0) { out_off(); return; }
    for (uint8_t cs = 1; cs <= 7; cs++) {
        uint32_t top = F_CPU / (2UL * div[cs - 1] * hz);
        if (top >= 1 && top <= 256) {
            OCR0  = top - 1;
            TCNT0 = 0;
            TCCR0 = (1 << WGM01) | (1 << COM00) | cs;   /* CTC, OC0 토글 */
            return;
        }
    }
    out_off();
#else
    (void)hz;
    out_off();
#endif
}

void buzzer_init(void)
{
    DDRB |= (1 << PB4);
    out_off();
}

static void start_note(void)
{
    out_tone(seq[seq_idx].hz);
    left_ms = seq[seq_idx].ms;
}

void buzzer_isr(void)
{
    if (!seq_len) return;
    if (left_ms && --left_ms) return;
    if (++seq_idx >= seq_len) {
        seq_len = 0;
        out_off();
        return;
    }
    start_note();
}

void buzzer_play(const note_t *s, uint8_t len)
{
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        seq = s;
        seq_len = len;
        seq_idx = 0;
        if (len) start_note(); else out_off();
    }
}

void buzzer_stop(void)
{
    buzzer_play(0, 0);
}

uint8_t buzzer_busy(void)
{
    return seq_len != 0;
}

/* ---------- 효과음 ---------- */
#define N(a) a, sizeof(a) / sizeof(a[0])

static const note_t s_count[]  = { {880, 120} };
static const note_t s_go[]     = { {1760, 350} };
static const note_t s_tick[]   = { {2000, 15} };
static const note_t s_error[]  = { {200, 200}, {0, 80}, {200, 200} };
static const note_t s_record[] = { {523, 120}, {659, 120}, {784, 120}, {1047, 300},
                                   {0, 80}, {784, 120}, {1047, 450} };

static const note_t s_g1[] = { {392, 150}, {330, 300} };                 /* 모기 물림 */
static const note_t s_g2[] = { {440, 150}, {494, 250} };
static const note_t s_g3[] = { {523, 120}, {659, 120}, {784, 250} };
static const note_t s_g4[] = { {659, 100}, {784, 100}, {988, 100}, {1319, 300} };
static const note_t s_g5[] = { {784, 80}, {988, 80}, {1175, 80}, {1568, 80},
                               {0, 60}, {1568, 400} };                   /* 이마에 혹 남 */

void sfx_count(void)  { buzzer_play(N(s_count)); }
void sfx_go(void)     { buzzer_play(N(s_go)); }
void sfx_tick(void)   { buzzer_play(N(s_tick)); }
void sfx_error(void)  { buzzer_play(N(s_error)); }
void sfx_record(void) { buzzer_play(N(s_record)); }

void sfx_grade(uint8_t g)
{
    switch (g) {
    case 1:  buzzer_play(N(s_g1)); break;
    case 2:  buzzer_play(N(s_g2)); break;
    case 3:  buzzer_play(N(s_g3)); break;
    case 4:  buzzer_play(N(s_g4)); break;
    default: buzzer_play(N(s_g5)); break;
    }
}
