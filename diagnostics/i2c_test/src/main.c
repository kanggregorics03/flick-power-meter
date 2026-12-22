/*
 * I2C 배선 테스트: 버스 상태 확인 → 주소 스캔 → LCD 글자 출력 → MPU-6050 자이로 값 출력
 * JKIT-128-1 / ATmega128 16MHz / avr-gcc
 * PC 터미널: CP2102 COM 포트, 38400bps, 8N1 (SW3를 RUN 쪽으로)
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
    UBRR0L = 25;                              /* 16MHz, 38400bps */
    UCSR0B = (1 << TXEN0);
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
    stdout = &uart_out;
}

/* ---------- TWI (타임아웃 포함: 배선 불량이어도 멈추지 않게) ---------- */
static uint8_t twi_wait(void)
{
    uint16_t t = 0;
    while (!(TWCR & (1 << TWINT)))
        if (++t > 20000) return 0;            /* 약 수 ms */
    return 1;
}

static void twi_init(void)
{
    TWSR = 0;                                 /* 분주 1 */
    TWBR = 72;                                /* 16MHz / (16 + 2*72) = 100kHz */
    TWCR = (1 << TWEN);
}

static void twi_stop(void)
{
    TWCR = (1 << TWINT) | (1 << TWEN) | (1 << TWSTO);
    _delay_us(20);
}

/* START + 주소. ACK 받으면 1 */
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
    return (st == 0x18 || st == 0x40);        /* SLA+W ACK / SLA+R ACK */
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

static uint8_t probe(uint8_t addr)
{
    uint8_t ok = twi_start(addr << 1);
    twi_stop();
    return ok;
}

/* ---------- MPU-6050 ---------- */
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

/* ---------- I2C LCD (PCF8574: P0=RS P1=RW P2=EN P3=백라이트 P4~7=D4~D7) ---------- */
static uint8_t lcd_addr;

static void lcd_out(uint8_t v)
{
    if (twi_start(lcd_addr << 1)) twi_write(v | 0x08);
    twi_stop();
}

static void lcd_nib(uint8_t n, uint8_t rs)
{
    uint8_t v = (n << 4) | rs;
    lcd_out(v | 0x04);
    _delay_us(1);
    lcd_out(v);
    _delay_us(50);
}

static void lcd_byte(uint8_t b, uint8_t rs)
{
    lcd_nib(b >> 4, rs);
    lcd_nib(b & 0x0F, rs);
}

static void lcd_init(void)
{
    _delay_ms(50);
    lcd_nib(0x03, 0); _delay_ms(5);
    lcd_nib(0x03, 0); _delay_us(150);
    lcd_nib(0x03, 0);
    lcd_nib(0x02, 0);                         /* 4비트 모드 */
    lcd_byte(0x28, 0);                        /* 2줄, 5x8 */
    lcd_byte(0x0C, 0);                        /* 화면 켬, 커서 끔 */
    lcd_byte(0x06, 0);
    lcd_byte(0x01, 0); _delay_ms(2);
}

static void lcd_puts(const char *s)
{
    while (*s) lcd_byte(*s++, 1);
}

int main(void)
{
    DDRB  |=  (1 << PB4);
    PORTB &= ~(1 << PB4);                     /* 부저 끔 */

    uart_init();
    _delay_ms(100);
    printf("\n==== I2C wiring test ====\n");

    /* 0. 외부 풀업이 걸린 핀 찾기: 잠깐 Low로 눌렀다 놓은 뒤 바로 High로 돌아오면
     *    외부 풀업(=I2C 버스)에 연결된 핀. 떠 있는 핀은 Low로 남는다. */
    {
        volatile uint8_t *ddr[]  = { &DDRA, &DDRB, &DDRC, &DDRD, &DDRE, &DDRF, &DDRG };
        volatile uint8_t *port[] = { &PORTA, &PORTB, &PORTC, &PORTD, &PORTE, &PORTF, &PORTG };
        volatile uint8_t *pin[]  = { &PINA, &PINB, &PINC, &PIND, &PINE, &PINF, &PING };
        const uint8_t skip[]     = { 0x00, 0x10, 0x00, 0x00, 0x03, 0x00, 0xE0 }; /* PB4 부저, PE0/1 UART */
        printf("[0] Pins pulled HIGH externally:");
        for (uint8_t p = 0; p < 7; p++) {
            for (uint8_t b = 0; b < 8; b++) {
                uint8_t m = 1 << b;
                if (skip[p] & m) continue;
                uint8_t d0 = *ddr[p], o0 = *port[p];
                *port[p] &= ~m; *ddr[p] |= m;   /* Low로 눌렀다가 */
                _delay_us(10);
                *ddr[p] &= ~m;                  /* 풀업 없이 놓기 */
                _delay_us(30);
                uint8_t hi = *pin[p] & m;
                *ddr[p] = d0; *port[p] = o0;
                if (hi) printf(" P%c%u", 'A' + p, b);
            }
        }
        printf("\n    (expected: PD0 PD1 = I2C, PE4 PE5 = switches; PD2/PD3 may show from UART)\n");
    }

    /* 1. 버스 유휴 상태: 풀업이 있으면 둘 다 1이어야 함 */
    DDRD  &= ~0x03;
    PORTD &= ~0x03;
    _delay_ms(1);
    uint8_t pd = PIND;
    printf("[1] Bus idle  SCL(PD0)=%u  SDA(PD1)=%u  -> %s\n",
           pd & 1, (pd >> 1) & 1,
           ((pd & 3) == 3) ? "OK" : "FAIL (pull-up missing or line shorted to GND)");
    /* 내부 풀업을 잠깐 켜서 '선이 떠 있음'과 'GND에 붙음'을 구분 */
    PORTD |= 0x03;
    _delay_ms(1);
    uint8_t pu = PIND;
    PORTD &= ~0x03;
    for (uint8_t i = 0; i < 2; i++) {
        if (pd & (1 << i)) continue;
        printf("    %s: %s\n", i ? "SDA" : "SCL",
               (pu & (1 << i)) ? "floating -> not connected to the bus (check jumper/row)"
                               : "still LOW with internal pull-up -> shorted to GND / wrong row");
    }

    twi_init();

    /* 2. 주소 스캔 */
    printf("[2] Scan:");
    uint8_t n = 0, mpu_found = 0;
    lcd_addr = 0;
    for (uint8_t a = 0x08; a < 0x78; a++) {
        if (probe(a)) {
            printf(" 0x%02X", a);
            n++;
            if (a == MPU) mpu_found = 1;
            if (a == 0x27 || a == 0x3F) lcd_addr = a;
        }
    }
    printf("  (%u found)\n", n);
    printf("    MPU-6050 0x68: %s\n", mpu_found ? "OK" : "NOT FOUND");
    printf("    LCD 0x27/0x3F: %s\n", lcd_addr ? "OK" : "NOT FOUND");

    /* 3. LCD 글자 출력 */
    if (lcd_addr) {
        lcd_init();
        lcd_puts("I2C test OK");
        lcd_byte(0xC0, 0);                    /* 2번째 줄 */
        lcd_puts(mpu_found ? "MPU-6050 found" : "MPU missing");
        printf("[3] LCD: wrote text (adjust blue trimmer if blank)\n");
    }

    /* 4. MPU-6050 확인 및 자이로 출력 */
    if (!mpu_found) {
        printf("[4] Skip MPU test\n");
        while (1);
    }
    uint8_t who = 0;
    mpu_wr(0x6B, 0x00);                       /* PWR_MGMT_1: 슬립 해제 */
    _delay_ms(100);
    mpu_wr(0x1A, 0x01);                       /* CONFIG: DLPF 188Hz */
    mpu_wr(0x1B, 0x18);                       /* GYRO_CONFIG: ±2000°/s */
    mpu_rd(0x75, &who, 1);
    printf("[4] WHO_AM_I = 0x%02X -> %s\n", who, who == 0x68 ? "OK" : "unexpected");
    printf("    gyro raw (16.4 LSB per deg/s). Tap the board!\n");

    while (1) {
        uint8_t b[6];
        if (mpu_rd(0x43, b, 6)) {
            int16_t gx = (b[0] << 8) | b[1];
            int16_t gy = (b[2] << 8) | b[3];
            int16_t gz = (b[4] << 8) | b[5];
            printf("GX=%6d  GY=%6d  GZ=%6d\n", gx, gy, gz);
        } else {
            printf("read error\n");
        }
        _delay_ms(200);
    }
}
