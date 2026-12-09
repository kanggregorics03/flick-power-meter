# 딱밤 측정기 (Flick Power Meter)

마이크로프로세서설계및실습 텀프로젝트. 경첩에 매단 타깃 판을 딱밤으로 때리면 MPU-6050 자이로로 최대 각속도를 재서 0~999점으로 보여 준다.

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
