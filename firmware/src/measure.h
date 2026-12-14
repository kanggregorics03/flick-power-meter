#ifndef MEASURE_H
#define MEASURE_H
#include <stdint.h>

/* 자이로로 딱밤 세기 재기 (4단계)
 *  - 3축을 2ms마다 읽어, 세 축 중 가장 큰 |각속도|를 쓴다
 *    → 경첩 축이 X/Y/Z 중 무엇이든, 어느 방향으로 젖혀지든 상관없음
 *  - 점수 = min(999, 최대 각속도 × 999 / 만점 각속도)
 *    만점 각속도(full_dps)는 EEPROM에 저장되고 "점수 조정 모드"에서 바꾼다 */

#define MEAS_SAMPLE_MS   2        /* 6바이트 읽기 약 0.9ms → 500Hz */
#define MEAS_NOISE_DPS   30       /* 이보다 작으면 0점 (흔들림·잡음) */
#define MEAS_HIT_DPS     100      /* 이 이상이면 "맞았다" */
#define MEAS_QUIET_MS    300      /* 맞은 뒤 이만큼 조용하면 측정 조기 종료 */

#define FULL_DPS_DEFAULT 1500
#define FULL_DPS_MIN     200
#define FULL_DPS_MAX     2000     /* 센서 한계 ±2000°/s */

typedef struct {
    uint16_t peak_dps;    /* 지금까지의 최대 |각속도| */
    uint8_t  axis;        /* 그때의 축 0=X 1=Y 2=Z */
    int8_t   sign;        /* 그때의 부호 */
    uint8_t  saturated;   /* 센서 한계에 닿은 적 있음 */
    uint8_t  hit;         /* MEAS_HIT_DPS 를 넘은 적 있음 */
    uint32_t quiet_since; /* 맞은 뒤 조용해진 시각 (0 = 아직 움직임) */
    uint16_t errors;      /* I2C 읽기 실패 횟수 */
} meas_t;

uint8_t  meas_init(void);                 /* MPU 초기화. 성공 1 */
uint8_t  meas_zero(uint16_t *noise_pp);   /* 정지 상태 영점 (약 0.2초). 성공 1 */
void     meas_start(meas_t *m);
/* now 가 다음 샘플 시각이면 한 번 읽어 m 갱신. 읽었으면 1.
 * cur_dps 가 NULL 이 아니면 이번 샘플의 크기를 돌려준다 */
uint8_t  meas_poll(meas_t *m, uint32_t now, uint16_t *cur_dps);
uint8_t  meas_done_early(const meas_t *m, uint32_t now);   /* 맞고 나서 조용해짐 */
uint16_t meas_score(uint16_t peak_dps, uint16_t full_dps);

#endif
