#include <avr/io.h>
#include "fnd.h"

/* 왼쪽→오른쪽 자리의 PG 비트.
 * 회로도: PG0→COM4, PG1→COM3, PG2→COM2, PG3→COM1. COM1을 왼쪽 자리로 가정.
 * 부팅 시 "1234"가 거꾸로 보이면 이 표를 {0,1,2,3}으로 바꾼다. */
static const uint8_t sel_bit[4] = { 3, 2, 1, 0 };

static const uint8_t digit_seg[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

static volatile uint8_t buf[4];
static uint8_t cur;

void fnd_init(void)
{
    DDRC  = 0xFF;
    PORTC = 0x00;
    DDRG  |= 0x0F;
    PORTG &= ~0x0F;
}

void fnd_isr(void)
{
    PORTC = 0x00;                         /* 잔상 방지: 먼저 끄고 */
    PORTG &= ~0x0F;
    cur = (cur + 1) & 3;
    PORTG |= (1 << sel_bit[cur]);         /* 자리 바꾼 뒤 */
    PORTC = buf[cur];                     /* 세그먼트 출력 */
}

void fnd_raw(uint8_t pos, uint8_t seg)
{
    if (pos < 4) buf[pos] = seg;
}

void fnd_clear(void)
{
    for (uint8_t i = 0; i < 4; i++) buf[i] = 0;
}

void fnd_num(uint16_t n)
{
    if (n > 9999) n = 9999;
    uint8_t d[4] = { n / 1000, (n / 100) % 10, (n / 10) % 10, n % 10 };
    uint8_t lead = 1;
    for (uint8_t i = 0; i < 4; i++) {
        if (lead && d[i] == 0 && i < 3) { buf[i] = 0; continue; }
        lead = 0;
        buf[i] = digit_seg[d[i]];
    }
}

static uint8_t char_seg(char c)
{
    if (c >= '0' && c <= '9') return digit_seg[c - '0'];
    switch (c) {
    case '-': return 0x40;
    case 'E': return 0x79;
    case 'r': return 0x50;
    case 'b': return 0x7C;
    case 'A': return 0x77;
    case 'd': return 0x5E;
    case 'L': return 0x38;
    case 'o': return 0x5C;
    case 'P': return 0x73;
    case 'S': return 0x6D;
    case 't': return 0x78;
    case 'u': return 0x1C;
    case 'n': return 0x54;
    case 'H': return 0x76;
    case 'F': return 0x71;
    case 'C': return 0x39;
    case 'c': return 0x58;
    case '_': return 0x08;
    default:  return 0x00;
    }
}

void fnd_text(const char *s)
{
    for (uint8_t i = 0; i < 4; i++) {
        buf[i] = *s ? char_seg(*s) : 0;
        if (*s) s++;
    }
}
