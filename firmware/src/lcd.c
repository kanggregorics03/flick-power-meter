#include <util/delay.h>
#include "lcd.h"
#include "twi.h"

#define RS 0x01
#define EN 0x04
#define BL 0x08

static uint8_t addr;

/* 4비트 한 덩어리: EN을 올렸다 내리는 두 바이트를 한 번의 I2C 전송으로 */
static void nibble(uint8_t n, uint8_t rs)
{
    uint8_t v = (n << 4) | rs | BL;
    uint8_t b[2] = { v | EN, v };
    twi_write_bytes(addr, b, 2);
}

static void byte(uint8_t d, uint8_t rs)
{
    uint8_t hi = (d & 0xF0) | rs | BL;
    uint8_t lo = (uint8_t)(d << 4) | rs | BL;
    uint8_t b[4] = { hi | EN, hi, lo | EN, lo };
    twi_write_bytes(addr, b, 4);
    _delay_us(40);
}

uint8_t lcd_ok(void) { return addr != 0; }

uint8_t lcd_init(void)
{
    addr = 0;
    if (twi_probe(0x27)) addr = 0x27;
    else if (twi_probe(0x3F)) addr = 0x3F;
    if (!addr) return 0;

    _delay_ms(50);
    nibble(0x03, 0); _delay_ms(5);
    nibble(0x03, 0); _delay_us(150);
    nibble(0x03, 0); _delay_us(150);
    nibble(0x02, 0);                    /* 4비트 모드 */
    byte(0x28, 0);                      /* 2줄, 5x8 */
    byte(0x0C, 0);                      /* 화면 켬, 커서 끔 */
    byte(0x06, 0);                      /* 쓰면 오른쪽으로 */
    lcd_clear();
    return 1;
}

void lcd_clear(void)
{
    if (!addr) return;
    byte(0x01, 0);
    _delay_ms(2);
}

void lcd_line(uint8_t row, const char *s)
{
    if (!addr) return;
    byte(row ? 0xC0 : 0x80, 0);
    for (uint8_t i = 0; i < 16; i++)
        byte(*s ? *s++ : ' ', RS);
}
