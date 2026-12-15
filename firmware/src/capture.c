/*
 * 데이터 수집 모드 (SW2를 누른 채 리셋)
 *
 * 자이로 X/Y/Z 원시값을 MPU 내부 FIFO로 정확히 1kHz(1ms 간격)로 모아
 * 끊김 없이 PC로 보낸다. PC에서는 tools/capture.py 로 받아 CSV로 저장·분석한다.
 *
 *  - I2C 100kHz에서 3축을 매번 따로 읽으면 0.9ms가 걸려 1kHz가 안 된다.
 *    FIFO에서 여러 샘플을 한 번에 읽으면 1kHz × 6바이트를 감당할 수 있다.
 *  - UART는 이 모드에서만 500000bps, 송신은 인터럽트 + 링 버퍼.
 *
 * 프레임 (바이너리)
 *   A5 5A type len payload[len] xor     (xor = type ^ len ^ payload 전체)
 *   'G' len 8 : seq(u16) gx gy gz (int16, 원시값, LSB = 1/16.4 °/s), 리틀엔디언
 *   'T' len n : 안내 문자열
 *   'R' len 2 : FIFO 넘침으로 리셋함. seq(u16) = 다음 샘플 번호
 *  seq는 샘플마다 1씩 증가 → PC에서 빠진 샘플을 알 수 있다.
 *  (송신 버퍼가 차서 버린 샘플도 seq는 증가시킨다)
 *
 *  FND "dAtA", LED = 지금 가장 큰 축의 크기 (한 칸 = 250°/s)
 */
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "tick.h"
#include "fnd.h"
#include "led.h"
#include "twi.h"
#include "mpu.h"

#define REG_FIFO_EN      0x23
#define REG_USER_CTRL    0x6A
#define REG_FIFO_COUNTH  0x72
#define REG_FIFO_R_W     0x74

#define FIFO_SIZE        1024
#define SAMPLE_BYTES     6
#define MAX_BURST        10          /* 한 번에 읽을 샘플 수 (60바이트) */

#define TXBUF_SIZE       512         /* 2의 거듭제곱 */
static volatile uint8_t  txbuf[TXBUF_SIZE];
static volatile uint16_t tx_head, tx_tail;

ISR(USART0_UDRE_vect)
{
    if (tx_head == tx_tail) {
        UCSR0B &= ~(1 << UDRIE0);
        return;
    }
    UDR0 = txbuf[tx_tail];
    tx_tail = (tx_tail + 1) & (TXBUF_SIZE - 1);
}

static uint16_t tx_free(void)
{
    uint16_t h, t;
    uint8_t s = SREG;
    cli();
    h = tx_head;
    t = tx_tail;
    SREG = s;
    return (TXBUF_SIZE - 1) - ((h - t) & (TXBUF_SIZE - 1));
}

static void tx_put(uint8_t b)
{
    txbuf[tx_head] = b;
    tx_head = (tx_head + 1) & (TXBUF_SIZE - 1);
}

/* 자리가 있으면 프레임 하나를 넣고 1. block=1 이면 자리가 날 때까지 기다림 */
static uint8_t send_frame(uint8_t type, const uint8_t *p, uint8_t len, uint8_t block)
{
    uint16_t need = 5u + len;
    while (tx_free() < need) {
        if (!block) return 0;
    }
    uint8_t x = type ^ len;
    tx_put(0xA5);
    tx_put(0x5A);
    tx_put(type);
    tx_put(len);
    for (uint8_t i = 0; i < len; i++) {
        tx_put(p[i]);
        x ^= p[i];
    }
    tx_put(x);
    UCSR0B |= (1 << UDRIE0);
    return 1;
}

static void send_text(const char *s)
{
    send_frame('T', (const uint8_t *)s, (uint8_t)strlen(s), 1);
}

static uint8_t fifo_reset(void)
{
    if (!twi_write_reg(MPU_ADDR, REG_FIFO_EN, 0x00)) return 0;
    if (!twi_write_reg(MPU_ADDR, REG_USER_CTRL, 0x04)) return 0;   /* FIFO_RESET */
    if (!twi_write_reg(MPU_ADDR, REG_USER_CTRL, 0x40)) return 0;   /* FIFO_EN */
    return twi_write_reg(MPU_ADDR, REG_FIFO_EN, 0x70);              /* 자이로 X,Y,Z */
}

static void wait_ms(uint16_t d)
{
    uint32_t t0 = millis();
    while (millis() - t0 < d);
}

void capture_run(void)
{
    uint8_t who = 0;
    char msg[64];

    printf("== data capture mode ==\n");
    printf("switching UART to 500000 bps, binary frames. run tools/capture.py\n");
    while (!(UCSR0A & (1 << TXC0)) || !(UCSR0A & (1 << UDRE0)));   /* 다 보낼 때까지 */
    wait_ms(5);

    /* UART 500000bps (U2X, UBRR = 3, 오차 0%) + 송신 인터럽트 */
    UCSR0B = 0;
    UCSR0A = (1 << U2X0);
    UBRR0H = 0;
    UBRR0L = 3;
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
    UCSR0B = (1 << TXEN0);

    fnd_text("dAtA");
    led_set(0);

    while (!mpu_init(&who)) {
        send_text("MPU init FAILED (no ACK at 0x68), retry");
        fnd_text("Err ");
        wait_ms(1000);
    }
    fnd_text("dAtA");
    snprintf(msg, sizeof msg, "MPU ok WHO_AM_I=0x%02X gyro +-2000dps 16.4LSB/dps 1kHz DLPF188", who);
    send_text(msg);

    while (!fifo_reset()) {
        send_text("FIFO setup failed, retry");
        wait_ms(500);
    }

    uint16_t seq = 0;
    uint16_t drops = 0, resets = 0, max_cnt = 0, errors = 0;
    uint32_t last_stat = millis();
    uint8_t  buf[MAX_BURST * SAMPLE_BYTES];

    while (1) {
        uint8_t c[2];
        if (!twi_read_regs(MPU_ADDR, REG_FIFO_COUNTH, c, 2)) {
            errors++;
            continue;
        }
        uint16_t cnt = ((uint16_t)c[0] << 8) | c[1];
        if (cnt > max_cnt) max_cnt = cnt;

        if (cnt >= FIFO_SIZE - SAMPLE_BYTES) {          /* 넘침: 순서가 어긋났으니 비우고 다시 */
            fifo_reset();
            resets++;
            seq += cnt / SAMPLE_BYTES;                  /* 대략 그만큼 잃었다고 표시 */
            uint8_t p[2] = { (uint8_t)seq, (uint8_t)(seq >> 8) };
            send_frame('R', p, 2, 1);
            continue;
        }

        uint8_t n = cnt / SAMPLE_BYTES;
        if (n > MAX_BURST) n = MAX_BURST;
        if (n) {
            if (!twi_read_regs(MPU_ADDR, REG_FIFO_R_W, buf, n * SAMPLE_BYTES)) {
                errors++;
                continue;   /* 읽다 실패하면 정렬이 어긋날 수 있음 → 다음 넘침 때 리셋됨 */
            }
            int16_t big = 0;
            for (uint8_t i = 0; i < n; i++) {
                uint8_t *s = &buf[i * SAMPLE_BYTES];
                uint8_t p[8];
                p[0] = (uint8_t)seq;
                p[1] = (uint8_t)(seq >> 8);
                for (uint8_t a = 0; a < 3; a++) {      /* FIFO는 빅엔디언 → 리틀엔디언으로 */
                    p[2 + 2 * a] = s[2 * a + 1];
                    p[3 + 2 * a] = s[2 * a];
                    int16_t v = (int16_t)((s[2 * a] << 8) | s[2 * a + 1]);
                    int16_t m = v == -32768 ? 32767 : abs(v);
                    if (m > big) big = m;
                }
                if (!send_frame('G', p, 8, 0)) drops++;
                seq++;
            }
            uint8_t bars = big / 4100;                  /* 약 250°/s */
            led_set(bars >= 8 ? 0xFF : (uint8_t)((1u << bars) - 1));
        }

        uint32_t now = millis();
        if (now - last_stat >= 5000) {
            last_stat = now;
            snprintf(msg, sizeof msg, "stat seq=%u fifo_max=%u drops=%u resets=%u i2c_err=%u",
                     seq, max_cnt, drops, resets, errors);
            send_text(msg);
            max_cnt = 0;
        }
    }
}
