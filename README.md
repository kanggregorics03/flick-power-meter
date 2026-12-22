# 딱밤 측정기 (Flick Power Meter)

딱밤의 세기를 0\~999점으로 보여 주는 장치다. 스프링 경첩으로 세운 판을 딱밤으로 때리면, MPU-6050 자이로로 판이 젖혀진 각도를 재서 점수로 바꾼다.

마이크로프로세서설계및실습 텀프로젝트 · 서울시립대학교 컴퓨터과학부 2022920006 김규태

**[최종 보고서](REPORT.md)** · [보고서 PDF](최종보고서_김규태_딱밤측정기.pdf) · [발표 자료](presentation/딱밤측정기_최종발표.pptx) · [제안서](docs/프로젝트제안서_김규태_딱밤측정기.docx)

<img src="docs/device.jpg" alt="완성한 딱밤 측정기" width="360">

사진을 바탕으로 만든 3D 모델 (배선과 브레드보드 생략):

![3D 모델과 측정 원리](docs/model.png)

## 기능

- 점수(0\~999)와 5단계 등급을 FND, LED 게이지, LCD에 표시
- 최고 기록을 EEPROM에 저장
- 2인 대전: 번갈아 3번씩 때려 합계로 승패 결정
- PC 화면: 랭킹과 게임 4종 (자유 도전, 목표 맞추기, 똑같이 N번, 점점 세게)

## 구성

- **보드**: JKIT-128-1 (ATmega128, 16MHz)
- **추가 부품**: MPU-6050(GY-521), I2C 1602 LCD, 레벨 변환 모듈(NS-LS2), 스프링 경첩
- **개발 환경**: PlatformIO, avr-gcc, Python 3

![회로도](docs/wiring.svg)

## 폴더

| 폴더 | 내용 |
|---|---|
| [firmware](firmware) | ATmega128 펌웨어 (C) |
| [tools](tools) | PC 프로그램: 랭킹 화면 `ranking.py`, 데이터 수집 `capture.py` |
| [data](data) | 실측한 타격 데이터 |
| [diagnostics](diagnostics) | 배선 진단용 프로그램 4개 |
| [docs](docs) | 회로도, 실물 사진, 3D 모델, 제안서, 부품 주문서 |
| [presentation](presentation) | 발표 자료와 생성 스크립트 |

## 실행 방법

### 1. 펌웨어 업로드

키트의 SW3을 **PROG**에 두고 업로드한 뒤 **RUN**으로 옮긴다. 포트가 COM5가 아니면 `firmware/platformio.ini`에서 바꾼다.

```
cd firmware
pio run -t upload
```

부저 소리는 `firmware/src/buzzer.h`의 `BUZZER_ENABLE`로 켜고 끈다. 기본값은 끔(0)이다.

### 2. PC 화면

```
python tools/ranking.py
```

키트 없이 화면만 보려면 `--demo`를 붙인다. 시리얼 통신에는 `pyserial`이 필요하며, PlatformIO가 설치되어 있으면 거기에 포함된 것을 쓴다.

## 조작

| 조작 | 동작 |
|---|---|
| SW1 짧게 | 혼자 도전 시작. 대전 중에는 자기 차례 시작 |
| SW2 짧게 | 대기 화면에서는 2인 대전 시작, 다른 화면에서는 대기로 복귀 |
| SW1 길게 (대기) | 점수 조정: 가장 센 타격을 999점 기준으로 저장 |
| SW2 길게 (대기) | 최고 기록 초기화 |
| SW1을 누른 채 리셋 | 센서 테스트 |
| SW2를 누른 채 리셋 | 데이터 수집 (`python tools/capture.py`) |

점수 계산 방법과 힘과의 관계는 [보고서 3장](REPORT.md#3-진행-내용-요약)에 있다.
