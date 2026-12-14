#ifndef STORAGE_H
#define STORAGE_H
#include <stdint.h>

/* 내장 EEPROM에 최고 기록 저장 (전원을 꺼도 유지).
 * 처음 쓰는 칩(값이 0xFF로 비어 있음)이나 깨진 값은 0으로 읽는다. */

uint16_t storage_load_best(void);
void     storage_save_best(uint16_t best);

/* 점수 만점 각속도. 저장된 값이 없거나 lo~hi 밖이면 dflt */
uint16_t storage_load_full_dps(uint16_t dflt, uint16_t lo, uint16_t hi);
void     storage_save_full_dps(uint16_t v);

#endif
