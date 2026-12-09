#ifndef BUZZER_H
#define BUZZER_H
#include <stdint.h>

/* 부저: PB4 = OC0. Timer0 CTC + OC0 토글로 사각파를 만든다.
 * 효과음은 음표 배열을 1ms 틱에서 넘기며 재생하므로 메인 루프를 막지 않는다.
 *
 * BUZZER_ENABLE = 0 이면 소리는 절대 나지 않는다 (PB4는 항상 Low).
 * 효과음 호출·재생 시간은 그대로 흘러가서, 나중에 1로만 바꾸면 소리가 난다.
 */
#ifndef BUZZER_ENABLE
#define BUZZER_ENABLE 0
#endif

typedef struct {
    uint16_t hz;      /* 0 = 쉼표 */
    uint16_t ms;
} note_t;

void    buzzer_init(void);
void    buzzer_isr(void);                             /* 1ms 틱에서 호출 */
void    buzzer_play(const note_t *seq, uint8_t len);  /* 재생 중이면 새 것으로 교체 */
void    buzzer_stop(void);
uint8_t buzzer_busy(void);

/* 미리 만든 효과음 */
void sfx_count(void);         /* 카운트다운 3, 2, 1 */
void sfx_go(void);            /* 측정 시작 */
void sfx_tick(void);          /* 게이지 한 칸 */
void sfx_grade(uint8_t g);    /* 등급 1~5 결과음 */
void sfx_record(void);        /* 최고 기록 갱신 */
void sfx_error(void);

#endif
