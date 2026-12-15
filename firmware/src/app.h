#ifndef APP_H
#define APP_H

/* 실행 모드. main()이 초기화를 마친 뒤 하나를 골라 들어간다 (둘 다 돌아오지 않음). */
void flow_run(void);          /* 측정 흐름: 대기 → 카운트다운 → 측정 → 결과 */
void sensor_test_run(void);   /* 3단계: MPU 축·방향·포화·읽기 시간 확인 */
void capture_run(void);       /* 데이터 수집: 자이로 1kHz 원시값을 바이너리로 PC에 (500000bps) */

#endif
