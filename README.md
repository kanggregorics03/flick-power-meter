# 딱밤 측정기 (Flick Power Meter)

마이크로프로세서설계및실습 텀프로젝트. 경첩에 매단 타깃 판을 딱밤으로 때리면 MPU-6050 자이로(1kHz)로 판이 젖혀진 각도를 재서 0~999점으로 보여 준다.

- 보드: JKIT-128-1 (ATmega128 16MHz), PlatformIO + avr-gcc
- 센서/표시: MPU-6050(GY-521, 레벨 변환 NS-LS2 경유), I2C 1602 LCD, 키트 FND·LED·부저·스위치

## 폴더

| 폴더 | 내용 |
|---|---|
| `firmware/` | 본 펌웨어 (단계별로 개발) |
| `i2c_test/` | I2C 버스 상태·주소 스캔·LCD·MPU 확인 |
| `mpu_diag/` | MPU 쪽(레벨 변환기 LV 쪽) 배선 진단, 2초마다 반복 |
| `net_probe/` | 프로브 선(PF1~PF3)이 어느 회로에 붙었는지 판정 |
| `level_test/` | PF1~PF3 전압을 ADC로 측정 |
| `tools/` | PC 프로그램: `ranking.py` 랭킹 화면, `capture.py` 자이로 데이터 수집 |
| `data/` | 수집한 타격 데이터 (`hits/`, `hits_summary.csv`) |

## 사용법

| 조작 | 동작 |
|---|---|
| 리셋 | 측정 모드 (대기 화면: 최고 기록, LED 물결) |
| SW1 짧게 | 혼자 도전: 카운트다운 3초 → 판 때리기 → 점수·등급 |
| SW2 짧게 (대기) | 2인 대전: P1·P2가 번갈아 3번씩, 합계로 승패 |
| SW2 짧게 (그 밖) | 대기로 복귀 |
| SW2 길게 (대기) | 최고 기록 초기화 |
| SW1 길게 (대기) | 점수 조정: 가장 센 타격을 999점 기준으로 저장 |
| SW1 누른 채 리셋 | 센서 테스트 (축별 최대·최소 출력) |
| SW2 누른 채 리셋 | 데이터 수집 (`python tools/capture.py`) |

PC 랭킹 화면: `python tools/ranking.py` (COM5, 38400bps). 이름을 적고 키트에서 때리면 기록되고,
최고 점수 TOP 10과 "100점 맞추기" 순위, 2인 대전 점수판을 보여 준다. 기록은 `data/ranking.csv`.

점수 = min(999, 판이 젖혀진 각도 × 999 / 만점 각도(기본 100°)). 근거는 `firmware/src/measure.h`.

## 빌드·업로드

키트 SW3를 **PROG**로 두고 업로드, **RUN**으로 옮겨 실행·시리얼 확인(COM5, 38400bps).

```
cd firmware
pio run -t upload
pio device monitor
```

## 배선 (실측 확인)

키트 헤더는 포트 비트 번호(0~7)로 표시된다.

| 연결 | 키트 |
|---|---|
| I2C SCL / SDA | 포트 D 헤더 0번(PD0) / 1번(PD1) |
| 5V / GND / 3.3V | J8 9번 / 10번 / 7번 |
| 레벨 변환기 HV쪽 | 키트 SCL·SDA, LCD SCL·SDA, HV=5V |
| 레벨 변환기 LV쪽 | MPU SCL·SDA, LV=3.3V |
| MPU VCC | 5V (모듈 레귤레이터 사용) |

I2C 주소: LCD 0x27, 키트 온도센서 ATS75 0x4C, MPU-6050 0x68 (클론 칩이라 WHO_AM_I = 0x72).

## 타이머 배분

- Timer0: 부저 (PB4 = OC0)
- Timer2: 1ms 틱 (FND 다이나믹 구동, 스위치 샘플링, MPU 샘플링 플래그)
