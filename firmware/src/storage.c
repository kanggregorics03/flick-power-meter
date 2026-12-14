#include <avr/eeprom.h>
#include "storage.h"

/* 레이아웃: magic, best, ~best (반전값으로 깨짐 검사) */
#define MAGIC 0xF11C

typedef struct {
    uint16_t magic;
    uint16_t best;
    uint16_t best_inv;
} record_t;

static record_t EEMEM ee_rec;

uint16_t storage_load_best(void)
{
    record_t r;
    eeprom_read_block(&r, &ee_rec, sizeof r);
    if (r.magic != MAGIC || (uint16_t)~r.best != r.best_inv || r.best > 999)
        return 0;
    return r.best;
}

void storage_save_best(uint16_t best)
{
    record_t r = { MAGIC, best, (uint16_t)~best };
    eeprom_update_block(&r, &ee_rec, sizeof r);   /* 바뀐 바이트만 써서 수명 절약 */
}

/* 만점 각속도 (점수 조정 모드에서 정한 값) */
#define MAGIC_FS 0xF5C1

static record_t EEMEM ee_fs;

uint16_t storage_load_full_dps(uint16_t dflt, uint16_t lo, uint16_t hi)
{
    record_t r;
    eeprom_read_block(&r, &ee_fs, sizeof r);
    if (r.magic != MAGIC_FS || (uint16_t)~r.best != r.best_inv || r.best < lo || r.best > hi)
        return dflt;
    return r.best;
}

void storage_save_full_dps(uint16_t v)
{
    record_t r = { MAGIC_FS, v, (uint16_t)~v };
    eeprom_update_block(&r, &ee_fs, sizeof r);
}
