/*
 * 레벨 변환기 테스트 (멀티미터 대신 키트 ADC로 전압 측정)
 * JKIT-128-1 / ATmega128 16MHz / avr-gcc
 *
 * PF1(ADC1), PF2(ADC2), PF3(ADC3) 전압을 mV로 UART0에 출력한다.
 * PC 터미널: CP2102 COM 포트, 38400bps, 8N1
 *
 * PF4~PF7은 JTAG 핀과 겹칠 수 있어 쓰지 않는다. PF0은 키트 CDS가 연결돼 있다.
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
    UBRR0L = 25;                              /* 16MHz, 38400bps */
    UCSR0B = (1 << TXEN0);
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);   /* 8N1 */
    stdout = &uart_out;
}

static void adc_init(void)
{
    DDRF  &= ~((1 << 1) | (1 << 2) | (1 << 3));   /* 입력 */
    PORTF &= ~((1 << 1) | (1 << 2) | (1 << 3));   /* 내부 풀업 끔 */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0); /* 125kHz */
}

static uint16_t adc_mv(uint8_t ch)
{
    uint32_t sum = 0;
    ADMUX = (1 << REFS0) | ch;                 /* 기준전압 AVCC(5V) */
    _delay_us(50);
    for (uint8_t i = 0; i < 8; i++) {
        ADCSRA |= (1 << ADSC);
        while (ADCSRA & (1 << ADSC));
        sum += ADC;
    }
    return (uint16_t)((sum / 8) * 5000UL / 1023);
}

int main(void)
{
    DDRB  |=  (1 << PB4);   /* 부저(PB4) 출력으로 */
    PORTB &= ~(1 << PB4);   /* Low 고정 → 소리 끔 */

    uart_init();
    adc_init();
    printf("\nLevel shifter test\n");

    while (1) {
        printf("PF1=%4umV   PF2=%4umV   PF3=%4umV\n",
               adc_mv(1), adc_mv(2), adc_mv(3));
        _delay_ms(300);
    }
}
