/*
 * 넷 판별기: 프로브 선(PF1~PF3)이 어느 회로에 붙어 있는지 1초마다 판정
 * JKIT-128-1 / ATmega128 16MHz / avr-gcc
 * PC 터미널: COM5, 38400bps, 8N1 (SW3 = RUN). 리셋 필요 없음.
 *
 * 각 프로브에 대해
 *   - 유휴 전압
 *   - 키트 SCL(PD0)을 Low로 당길 때 / SDA(PD1)를 당길 때 따라 내려가는지
 *   - 떠 있는지(아무 데도 안 붙음): 핀을 잠깐 Low/High로 충전한 뒤 놓고 값이 남는지
 * 판정
 *   SCL-net 5V   : 키트 SCL과 직접 연결 (변환기를 거치지 않음)
 *   SCL-net 3.3V : 변환기를 거쳐 SCL과 연결 (정상적인 LV1)
 *   SDA-net ...  : 위와 같음
 *   FLOATING     : 아무 데도 연결 안 됨
 *   FIXED xV     : 전원 등 고정 전압
 */
#ifndef F_CPU
#define F_CPU 16000000UL
#endif
#include <avr/io.h>
#include <util/delay.h>
#include <stdio.h>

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
    UBRR0L = 25;
    UCSR0B = (1 << TXEN0);
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
    stdout = &uart_out;
}

static uint16_t adc_once(uint8_t ch)
{
    ADMUX = (1 << REFS0) | ch;
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC));
    return (uint16_t)(ADC * 5000UL / 1023);
}

static uint16_t adc_mv(uint8_t ch)
{
    uint32_t sum = 0;
    adc_once(ch);                             /* 채널 전환 후 첫 값 버림 */
    for (uint8_t i = 0; i < 8; i++) sum += adc_once(ch);
    return sum / 8;
}

/* 핀을 v(0/1)로 잠깐 충전한 뒤 놓고 바로 잰 값 */
static uint16_t charge_and_read(uint8_t ch, uint8_t v)
{
    uint8_t m = 1 << ch;
    if (v) PORTF |= m; else PORTF &= ~m;
    DDRF |= m;
    _delay_us(20);
    DDRF  &= ~m;
    PORTF &= ~m;
    ADMUX = (1 << REFS0) | ch;
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC));
    return (uint16_t)(ADC * 5000UL / 1023);
}

/* 키트 버스 핀 하나를 Low로 잡은 채 프로브 전압 */
static uint16_t with_kit_low(uint8_t bit, uint8_t ch)
{
    PORTD &= ~(1 << bit);
    DDRD  |=  (1 << bit);
    _delay_ms(1);
    uint16_t v = adc_mv(ch);
    DDRD  &= ~(1 << bit);
    _delay_ms(1);
    return v;
}

static void lvl_name(uint16_t mv)
{
    if (mv > 4300)      printf("5V");
    else if (mv > 2700) printf("3.3V");
    else                printf("%umV", mv);
}

static void classify(uint8_t ch)
{
    uint16_t idle = adc_mv(ch);
    uint16_t lo   = charge_and_read(ch, 0);
    uint16_t hi   = charge_and_read(ch, 1);
    uint16_t scl  = with_kit_low(0, ch);
    uint16_t sda  = with_kit_low(1, ch);

    printf("PF%u: idle=%4umV  ", ch, idle);

    /* 떠 있는 선은 충전한 값이 그대로 남는다 */
    if (hi > 3500 && lo < 1500 && (hi - lo) > 2500) {
        printf("FLOATING (not connected)\n");
        return;
    }
    uint8_t f_scl = (idle > 1500) && (scl < 800);
    uint8_t f_sda = (idle > 1500) && (sda < 800);
    if (f_scl && f_sda) { printf("SCL+SDA SHORTED together (idle "); lvl_name(idle); printf(")\n"); return; }
    if (f_scl) {
        printf("SCL-net ");
        lvl_name(idle);
        printf(idle > 4300 ? "  -> DIRECT to kit bus (no level shift)\n" : "  -> through shifter (OK)\n");
        return;
    }
    if (f_sda) {
        printf("SDA-net ");
        lvl_name(idle);
        printf(idle > 4300 ? "  -> DIRECT to kit bus (no level shift)\n" : "  -> through shifter (OK)\n");
        return;
    }
    printf("FIXED ");
    lvl_name(idle);
    printf("\n");
}

int main(void)
{
    DDRB  |=  (1 << PB4);
    PORTB &= ~(1 << PB4);                     /* 부저 끔 */
    uart_init();
    DDRF  &= ~0x0E;
    PORTF &= ~0x0E;
    DDRD  &= ~0x03;
    PORTD &= ~0x03;
    TWCR = 0;                                 /* TWI 끔: PD0/PD1을 직접 조작 */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);

    printf("\n==== Net probe (PF1..PF3) ====\n");
    for (uint16_t n = 1; ; n++) {
        printf("--- #%u ---\n", n);
        for (uint8_t ch = 1; ch <= 3; ch++) classify(ch);
        _delay_ms(1000);
    }
}
