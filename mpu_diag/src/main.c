/*
 * MPU-6050 쪽(레벨 변환기 LV 쪽) 배선 진단
 * JKIT-128-1 / ATmega128 16MHz / avr-gcc
 * PC 터미널: COM5, 38400bps, 8N1 (SW3 = RUN). 리셋 없이 2초마다 반복 출력한다.
 *
 * 프로브 점퍼 3개 (키트 J7 = 포트 F, 보드 표시 1/2/3번):
 *   PF1  <-  레벨 변환기 LV 핀       (3.3V 전원)
 *   PF2  <-  레벨 변환기 LV1 / MPU SCL
 *   PF3  <-  레벨 변환기 LV2 / MPU SDA
 *
 * 매 회차마다
 *   1) LV 전원, MPU SCL/SDA 유휴 전압 측정
 *   2) 키트 SCL(PD0)만 Low로 당겼을 때 / SDA(PD1)만 당겼을 때 LV 쪽이 따라 내려가는지 확인
 *      -> 변환기 채널 연결, 채널 뒤바뀜 판정
 *   3) I2C 스캔, MPU가 있으면 WHO_AM_I 와 자이로 값 출력
 */
#ifndef F_CPU
#define F_CPU 16000000UL
#endif
#include <avr/io.h>
#include <util/delay.h>
#include <stdio.h>

/* ---------- UART0 ---------- */
static int uart_putc(char c, FILE *s)
{
    if (c == '\n') uart_putc('\r', s);
    while (!(UCSR0A & (1 << UDRE0)));
    UDR0 = c;
    return 0;
}
static FILE uart_out = FDEV_SETUP_STREAM(uart_putc, NULL, _FDEV_SETUP_WRITE);

static void uart_init(void)
{
    UBRR0H = 0;
    UBRR0L = 25;                              /* 38400bps */
    UCSR0B = (1 << TXEN0);
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
    stdout = &uart_out;
}

/* ---------- ADC ---------- */
static void adc_init(void)
{
    DDRF  &= ~0x0E;
    PORTF &= ~0x0E;
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);
}

static uint16_t adc_mv(uint8_t ch)
{
    uint32_t sum = 0;
    ADMUX = (1 << REFS0) | ch;
    _delay_us(50);
    for (uint8_t i = 0; i < 8; i++) {
        ADCSRA |= (1 << ADSC);
        while (ADCSRA & (1 << ADSC));
        sum += ADC;
    }
    return (uint16_t)((sum / 8) * 5000UL / 1023);
}

/* ---------- TWI ---------- */
static uint8_t twi_wait(void)
{
    uint16_t t = 0;
    while (!(TWCR & (1 << TWINT)))
        if (++t > 20000) return 0;
    return 1;
}
static void twi_on(void)  { TWSR = 0; TWBR = 72; TWCR = (1 << TWEN); }
static void twi_off(void) { TWCR = 0; }
static void twi_stop(void)
{
    TWCR = (1 << TWINT) | (1 << TWEN) | (1 << TWSTO);
    _delay_us(20);
}
static uint8_t twi_start(uint8_t addr_rw)
{
    TWCR = (1 << TWINT) | (1 << TWSTA) | (1 << TWEN);
    if (!twi_wait()) return 0;
    uint8_t st = TWSR & 0xF8;
    if (st != 0x08 && st != 0x10) return 0;
    TWDR = addr_rw;
    TWCR = (1 << TWINT) | (1 << TWEN);
    if (!twi_wait()) return 0;
    st = TWSR & 0xF8;
    return (st == 0x18 || st == 0x40);
}
static uint8_t twi_write(uint8_t d)
{
    TWDR = d;
    TWCR = (1 << TWINT) | (1 << TWEN);
    if (!twi_wait()) return 0;
    return (TWSR & 0xF8) == 0x28;
}
static uint8_t twi_read(uint8_t ack)
{
    TWCR = (1 << TWINT) | (1 << TWEN) | (ack ? (1 << TWEA) : 0);
    twi_wait();
    return TWDR;
}
static uint8_t probe(uint8_t a)
{
    uint8_t ok = twi_start(a << 1);
    twi_stop();
    return ok;
}

#define MPU 0x68
static uint8_t mpu_wr(uint8_t reg, uint8_t val)
{
    uint8_t ok = twi_start(MPU << 1) && twi_write(reg) && twi_write(val);
    twi_stop();
    return ok;
}
static uint8_t mpu_rd(uint8_t reg, uint8_t *buf, uint8_t n)
{
    if (!(twi_start(MPU << 1) && twi_write(reg))) { twi_stop(); return 0; }
    if (!twi_start((MPU << 1) | 1)) { twi_stop(); return 0; }
    for (uint8_t i = 0; i < n; i++) buf[i] = twi_read(i < n - 1);
    twi_stop();
    return 1;
}

/* 키트 쪽 버스 핀 하나를 Low로 당긴 채 LV 쪽 두 선을 잰다 (bit: 0=SCL, 1=SDA) */
static void pull_low_and_measure(uint8_t bit, uint16_t *scl, uint16_t *sda)
{
    PORTD &= ~(1 << bit);
    DDRD  |=  (1 << bit);
    _delay_ms(2);
    *scl = adc_mv(2);
    *sda = adc_mv(3);
    DDRD  &= ~(1 << bit);
    _delay_ms(2);
}

static const char *lvl(uint16_t mv)
{
    if (mv > 4300) return "5V!";
    if (mv > 2700) return "3.3V";
    if (mv > 800)  return "mid?";
    return "LOW";
}

int main(void)
{
    DDRB  |=  (1 << PB4);
    PORTB &= ~(1 << PB4);                     /* 부저 끔 */
    uart_init();
    adc_init();
    DDRD  &= ~0x03;
    PORTD &= ~0x03;                           /* PD0/PD1 내부 풀업 끔 */

    printf("\n==== MPU side diagnosis ====\n");
    printf("Probes: PF1<-LV  PF2<-LV1(MPU SCL)  PF3<-LV2(MPU SDA)\n");

    for (uint16_t round = 1; ; round++) {
        uint8_t bad = 0;
        printf("\n--- #%u ---\n", round);

        /* 1. 전압 */
        twi_off();
        _delay_ms(2);
        uint16_t lv  = adc_mv(1);
        uint16_t scl = adc_mv(2);
        uint16_t sda = adc_mv(3);
        uint8_t kit = PIND & 0x03;
        printf("[1] LV supply = %4umV (%s)\n", lv, lvl(lv));
        printf("    MPU SCL   = %4umV (%s)   MPU SDA = %4umV (%s)\n", scl, lvl(scl), sda, lvl(sda));
        printf("    kit SCL=%u SDA=%u\n", kit & 1, (kit >> 1) & 1);

        if (lv < 2700) {
            printf("    !! LV pin has no 3.3V -> connect LV to kit 3.3V pin (or probe PF1 not on LV)\n");
            bad = 1;
        } else if (lv > 4300) {
            printf("    !! LV pin is at 5V -> LV must be 3.3V, not 5V\n");
            bad = 1;
        }
        if (scl > 4300 || sda > 4300)
            printf("    !! MPU line at 5V -> MPU wire is on HV side, move it to LV1/LV2\n"), bad = 1;
        if (scl < 800) printf("    !! MPU SCL LOW at idle -> not on LV1 / shorted / probe misplaced\n"), bad = 1;
        if (sda < 800) printf("    !! MPU SDA LOW at idle -> not on LV2 / shorted / probe misplaced\n"), bad = 1;

        /* 2. 채널 전달 확인 */
        uint16_t a_scl, a_sda, b_scl, b_sda;
        pull_low_and_measure(0, &a_scl, &a_sda);   /* 키트 SCL Low */
        pull_low_and_measure(1, &b_scl, &b_sda);   /* 키트 SDA Low */
        printf("[2] kit SCL low -> MPU SCL %4umV, MPU SDA %4umV\n", a_scl, a_sda);
        printf("    kit SDA low -> MPU SCL %4umV, MPU SDA %4umV\n", b_scl, b_sda);

        uint8_t scl_ok = (a_scl < 800) && (a_sda > 2000);
        uint8_t sda_ok = (b_sda < 800) && (b_scl > 2000);
        uint8_t swapped = (a_sda < 800) && (b_scl < 800) && (a_scl > 2000) && (b_sda > 2000);
        if (scl_ok && sda_ok)  printf("    SCL/SDA channels: OK\n");
        else if (swapped)      printf("    !! SCL and SDA are SWAPPED on the MPU side (LV1<->LV2)\n"), bad = 1;
        else {
            if (!scl_ok) printf("    !! SCL does not reach MPU side (HV1-LV1 path broken)\n");
            if (!sda_ok) printf("    !! SDA does not reach MPU side (HV2-LV2 path broken)\n");
            bad = 1;
        }

        /* 3. I2C */
        twi_on();
        printf("[3] Scan:");
        uint8_t mpu = 0;
        for (uint8_t a = 0x08; a < 0x78; a++)
            if (probe(a)) {
                printf(" 0x%02X", a);
                if (a == 0x68 || a == 0x69) mpu = a;
            }
        printf("\n");

        if (mpu == 0x69) printf("    MPU at 0x69 -> AD0 pin is HIGH, connect AD0 to GND\n");
        if (mpu == 0x68) {
            uint8_t who = 0, b[6];
            mpu_wr(0x6B, 0x00);
            mpu_wr(0x1B, 0x18);               /* ±2000°/s */
            mpu_rd(0x75, &who, 1);
            printf("    MPU-6050 FOUND, WHO_AM_I=0x%02X\n", who);
            if (mpu_rd(0x43, b, 6))
                printf("    gyro X=%6d Y=%6d Z=%6d\n",
                       (int16_t)((b[0] << 8) | b[1]),
                       (int16_t)((b[2] << 8) | b[3]),
                       (int16_t)((b[4] << 8) | b[5]));
            printf("RESULT: ALL OK\n");
        } else if (!mpu) {
            printf("    MPU-6050 NOT FOUND\n");
            if (!bad) printf("    wiring looks fine -> check MPU VCC/GND (board LED on?) or XCL/XDA vs SCL/SDA\n");
            printf("RESULT: FAIL\n");
        }

        _delay_ms(2000);
    }
}
