#ifndef MEASURE_H
#define MEASURE_H
#include <stdint.h>

/* 딱밤 세기 재기 (4단계, 데이터 수집 결과 반영)
 *
 *  실측 (data/hits, 2026-12-15, 6회)
 *   - 경첩 축은 Y, 판이 젖혀지는 방향은 + 로 확정
 *   - X축은 맞는 순간 5ms 정도만 진동으로 튐 → 점수에서 제외
 *   - 세게 치면 Y가 2000°/s(센서 한계)에 12~25ms 동안 붙어 있음 → 최대 각속도로는 구분 불가
 *   - 판은 세기와 상관없이 약 55~65ms 만에 최고점에 닿고 돌아옴
 *   - 최고점까지 돈 각도는 30° ~ 86°로 세기 순서와 일관됨 → 이것을 점수로 씀
 *
 *  방법
 *   - MPU FIFO로 X/Y/Z를 정확히 1ms 간격으로 받음 (I2C 100kHz에서도 1kHz 유지)
 *   - Y(+)가 100°/s를 넘는 순간부터 0 이하로 떨어질 때(최고점)까지 ∫ω dt = 각도
 *     포화 구간은 2000으로 더해지므로 아주 센 타격은 약간 덜 나오지만 순서는 유지됨
 *   - 점수 = min(999, 각도 × 999 / 만점 각도),  만점 각도 기본 100°
 */

#define HINGE_AXIS       1        /* 0=X 1=Y 2=Z */
#define HINGE_SIGN       (+1)

#define MEAS_HIT_DPS     100      /* 이 이상이면 타격 시작 */
#define MEAS_MIN_ANGLE10 30       /* 3.0° 미만은 0점 (살짝 건드림) */

/* 각도는 0.1° 단위 정수 */
#define FULL_ANGLE10_DEFAULT 1000 /* 100.0° = 999점 */
#define FULL_ANGLE10_MIN     100
#define FULL_ANGLE10_MAX     1800

typedef struct {
    uint8_t  state;       /* 0 대기, 1 타격 중, 2 끝(최고점 도달), 3 판이 멈추길 기다림 */
    uint16_t quiet_ms;    /* state 3 에서 조용했던 시간 */
    uint32_t angle_udeg;  /* 경첩 축 원시값 합 (1ms마다) → meas_angle10() 으로 환산 */
    uint16_t peak_dps;    /* 경첩 축 최대 각속도 */
    uint16_t sat_ms;      /* 센서 한계에 붙어 있던 시간 */
    uint16_t hit_ms;      /* 타격 시작 ~ 최고점 */
    uint16_t off_peak;    /* 다른 두 축 최대 |각속도| (진동·비틀림 참고용) */
    uint16_t errors;      /* I2C 실패 */
    uint8_t  overflow;    /* FIFO 넘침 */
} meas_t;

uint8_t  meas_init(void);                 /* MPU 초기화 + FIFO 점검. 성공 1 */
uint8_t  meas_zero(uint16_t *noise_pp);   /* 정지 상태 영점 (약 0.2초). 성공 1 */
void     meas_start(meas_t *m);           /* FIFO 비우고 측정 시작 */
/* 판이 되돌아오며 흔들리는 동안은 무시하고, 0.3초 조용해진 뒤 다음 타격을 받음 */
void     meas_rearm(meas_t *m);
/* FIFO에 쌓인 샘플 처리. cur_dps = 마지막 샘플의 경첩 축 각속도(+방향, 음수는 0) */
void     meas_poll(meas_t *m, uint16_t *cur_dps);
uint16_t meas_angle10(const meas_t *m);   /* 각도, 0.1° 단위 */
uint16_t meas_score(uint16_t angle10, uint16_t full_angle10);

#endif
