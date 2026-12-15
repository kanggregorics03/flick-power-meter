#ifndef UART_H
#define UART_H

/* UART0 38400bps 8N1, printf를 UART로 보낸다. SW3 = RUN일 때 COM5로 보인다. */
void uart_init(void);

/* 서식 문자열을 RAM 대신 플래시에 두기 (ATmega128 RAM 4KB 절약).
 * printf / snprintf 를 쓰는 파일은 <stdio.h> 다음에 이 헤더를 include 한다.
 * 서식 자리에는 문자열 상수만 쓸 수 있다. */
#include <stdio.h>
#include <avr/pgmspace.h>
#define printf(fmt, ...)          printf_P(PSTR(fmt), ##__VA_ARGS__)
#define snprintf(b, n, fmt, ...)  snprintf_P((b), (n), PSTR(fmt), ##__VA_ARGS__)

#endif
