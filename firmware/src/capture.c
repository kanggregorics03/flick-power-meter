/*
 * 데이터 수집 모드 (SW2를 누른 채 리셋)
 *
 * 자이로 X/Y/Z 원시값을 끊김 없이 PC로 보낸다. PC에서는 tools/capture.py 로
 * 받아 CSV로 저장·분석한다. 버튼 조작 없이 계속 기록한다.
 *
 *  1) 38400bps 글자로 단계별 점검 결과를 먼저 출력 (MPU, 직접 읽기, FIFO)
 *  2) FIFO가 차오르면 FIFO 모드: MPU가 정확히 1ms 간격으로 모은 샘플을 묶어서 읽음
 *     FIFO가 안 되면(클론 칩) 직접 읽기 모드: 2ms마다 3축 읽기
 *  3) UART를 115200bps로 올리고 바이너리 프레임 전송 (인터럽트 + 링 버퍼)
 *
 * 프레임: A5 5A type len payload[len] xor   (xor = type ^ len ^ payload 전체)
 *   'H' len 2 : period_ms(u8), mode('F' = FIFO, 'P' = 직접 읽기)
 *   'B' len 3+6n : seq(u16 LE), n(u8), 샘플 n개 × (gx gy gz int16 빅엔디언, 원시값)
 *   'T' len n : 안내 문자열
 *   'R' len 2 : FIFO 넘침으로 리셋함. seq(u16) = 다음 샘플 번호
 *  seq는 샘플마다 1씩 증가 → PC에서 빠진 샘플을 알 수 있다.
 *
 *  FND: c1 = MPU 초기화 중, c2 = FIFO 점검 중, c3 = 속도 전환, dAtA = 샘플 전송 중
 *  LED: 지금 가장 큰 축의 크기 (한 칸 = 250°/s)
 */
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdio.h>
#include "uart.h"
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
#define REG_GYRO_XOUT_H  0x43

#define FIFO_SIZE        1024
#define SAMPLE_BYTES     6
#define MAX_BURST        10          /* 한 프레임 최대 샘플 수 (60바이트) */
#define MIN_BURST        5           /* FIFO에 이만큼 모이면 읽음 */
#define POLL_MS          2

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

static uint8_t fifo_count(uint16_t *cnt)
{
    uint8_t c[2];
    if (!twi_read_regs(MPU_ADDR, REG_FIFO_COUNTH, c, 2)) return 0;
    *cnt = ((uint16_t)c[0] << 8) | c[1];
    return 1;
}

static void wait_ms(uint16_t d)
{
    uint32_t t0 = millis();
    while (millis() - t0 < d);
}

/* 샘플 n개(빅엔디언 6바이트씩)를 프레임 하나로. LED도 갱신 */
static uint8_t first_sent;
static uint16_t send_batch(uint16_t seq, const uint8_t *raw, uint8_t n, uint16_t *drops)
{
    uint8_t p[3 + MAX_BURST * SAMPLE_BYTES];
    p[0] = (uint8_t)seq;
    p[1] = (uint8_t)(seq >> 8);
    p[2] = n;
    memcpy(&p[3], raw, n * SAMPLE_BYTES);
    int16_t big = 0;
    for (uint8_t i = 0; i < n * 3; i++) {
        int16_t v = (int16_t)((raw[2 * i] << 8) | raw[2 * i + 1]);
        int16_t m = v == -32768 ? 32767 : abs(v);
        if (m > big) big = m;
    }
    if (send_frame('B', p, 3 + n * SAMPLE_BYTES, 0)) {
        if (!first_sent) { first_sent = 1; fnd_text("dAtA"); }
    } else {
        (*drops) += n;
    }
    uint8_t bars = big / 4100;                  /* 약 250°/s */
    led_set(bars >= 8 ? 0xFF : (uint8_t)((1u << bars) - 1));
    return seq + n;
}

void capture_run(void)
{
    uint8_t who = 0;
    char msg[64];

    printf("== data capture mode ==\n");
    fnd_text("c1  ");
    led_set(0);

    while (!mpu_init(&who)) {
        printf("MPU init FAILED (no ACK at 0x68), retry\n");
        fnd_text("Err ");
        wait_ms(1000);
    }
    fnd_text("c2  ");
    printf("MPU ok WHO_AM_I=0x%02X\n", who);

    uint8_t b6[6];
    if (twi_read_regs(MPU_ADDR, REG_GYRO_XOUT_H, b6, 6))
        printf("direct read gyro raw X=%d Y=%d Z=%d\n",
               (int16_t)((b6[0] << 8) | b6[1]), (int16_t)((b6[2] << 8) | b6[3]),
               (int16_t)((b6[4] << 8) | b6[5]));
    else
        printf("direct read FAILED\n");

    /* FIFO 점검: 리셋 후 30ms 동안 약 180바이트(30샘플) 쌓여야 정상 */
    uint16_t c0 = 0, c1 = 0;
    uint8_t ok = fifo_reset() && fifo_count(&c0);
    wait_ms(30);
    ok = ok && fifo_count(&c1);
    uint8_t use_fifo = ok && c1 >= 60 && c1 > c0;
    printf("FIFO test: %s, count %u -> %u after 30ms  => %s\n",
           ok ? "regs ok" : "I2C error", c0, c1,
           use_fifo ? "FIFO mode (1kHz)" : "direct-read mode (500Hz)");
    if (!use_fifo) twi_write_reg(MPU_ADDR, REG_FIFO_EN, 0x00);

    printf("switching UART to 115200 bps binary. run tools/capture.py\n");
    fnd_text("c3  ");
    while (!(UCSR0A & (1 << UDRE0)));
    wait_ms(5);                                 /* 마지막 글자가 다 나갈 때까지 */

    /* UART 115200bps (U2X, UBRR = 16, 오차 2.1%) + 송신 인터럽트 */
    UCSR0B = 0;
    UCSR0A = (1 << U2X0);
    UBRR0H = 0;
    UBRR0L = 16;
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
    UCSR0B = (1 << TXEN0);

    uint8_t hdr[2] = { use_fifo ? 1 : POLL_MS, use_fifo ? 'F' : 'P' };
    send_frame('H', hdr, 2, 1);
    snprintf(msg, sizeof msg, "MPU 0x%02X, %s, gyro +-2000dps 16.4LSB/dps DLPF188",
             who, use_fifo ? "FIFO 1kHz" : "direct 500Hz");
    send_text(msg);
    if (use_fifo) fifo_reset();

    uint16_t seq = 0;
    uint16_t drops = 0, resets = 0, max_cnt = 0, errors = 0;
    uint32_t last_stat = millis(), last_read = millis(), next_poll = millis();
    uint8_t  buf[MAX_BURST * SAMPLE_BYTES];
    uint8_t  nbuf = 0;

    while (1) {
        uint32_t now = millis();

        if (now - last_stat >= 5000) {
            last_stat = now;
            snprintf(msg, sizeof msg, "stat seq=%u fifo_max=%u drops=%u resets=%u i2c_err=%u",
                     seq, max_cnt, drops, resets, errors);
            send_text(msg);
            max_cnt = 0;
            if (!first_sent) fnd_text("nodA");      /* 5초 동안 샘플 0개 */
        }

        if (use_fifo) {
            uint16_t cnt;
            if (!fifo_count(&cnt)) { errors++; continue; }
            if (cnt > max_cnt) max_cnt = cnt;
            if (cnt >= FIFO_SIZE - SAMPLE_BYTES) {      /* 넘침: 비우고 다시 */
                fifo_reset();
                resets++;
                seq += cnt / SAMPLE_BYTES;
                uint8_t p[2] = { (uint8_t)seq, (uint8_t)(seq >> 8) };
                send_frame('R', p, 2, 1);
                continue;
            }
            uint8_t n = cnt / SAMPLE_BYTES;
            if (n < MIN_BURST && !(n && now - last_read >= 10)) continue;
            if (n > MAX_BURST) n = MAX_BURST;
            if (!twi_read_regs(MPU_ADDR, REG_FIFO_R_W, buf, n * SAMPLE_BYTES)) {
                errors++;
                continue;
            }
            last_read = now;
            seq = send_batch(seq, buf, n, &drops);
        } else {
            if ((int32_t)(now - next_poll) < 0) continue;
            next_poll += POLL_MS;
            if ((int32_t)(now - next_poll) > 20) next_poll = now + POLL_MS;   /* 많이 밀리면 맞춤 */
            if (!twi_read_regs(MPU_ADDR, REG_GYRO_XOUT_H, &buf[nbuf * SAMPLE_BYTES], SAMPLE_BYTES)) {
                errors++;
                if (nbuf) seq = send_batch(seq, buf, nbuf, &drops);   /* 모인 것 먼저 보내고 */
                nbuf = 0;
                seq++;                                  /* 이 샘플은 빠진 것으로 표시 */
                continue;
            }
            if (++nbuf >= MIN_BURST) {
                seq = send_batch(seq, buf, nbuf, &drops);
                nbuf = 0;
            }
        }
    }
}
