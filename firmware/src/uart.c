#include <avr/io.h>
#include <stdio.h>
#include "uart.h"

static int uart_putc(char c, FILE *s)
{
    if (c == '\n') uart_putc('\r', s);
    while (!(UCSR0A & (1 << UDRE0)));
    UDR0 = c;
    return 0;
}
static FILE uart_out = FDEV_SETUP_STREAM(uart_putc, NULL, _FDEV_SETUP_WRITE);

void uart_init(void)
{
    UBRR0H = 0;
    UBRR0L = 25;                              /* 16MHz, 38400bps */
    UCSR0B = (1 << TXEN0);
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
    stdout = &uart_out;
}
