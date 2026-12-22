# 배선 진단 프로그램

배선을 확인할 때 쓴 프로그램이다. 각 폴더에서 `pio run -t upload`로 올리고, 시리얼 모니터로 결과를 본다.

| 폴더 | 내용 |
|---|---|
| [i2c_test](i2c_test) | I2C 버스 상태와 주소 검색, LCD와 MPU-6050 확인 |
| [mpu_diag](mpu_diag) | 레벨 변환 모듈의 3.3V 쪽 배선 진단 |
| [net_probe](net_probe) | 측정용 선(PF1\~PF3)이 어느 회로에 연결됐는지 판정 |
| [level_test](level_test) | PF1\~PF3 전압을 ADC로 측정 |
