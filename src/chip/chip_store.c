#include "chip/chip_store.h"
#include <string.h>

static char chip_data[CHIP_STORE_MAX_COUNT][RFID_TEXT_MAX_LEN];
static uint8_t chip_data_count;

int8_t chip_store_find(const char *rfid)
{
    uint8_t i;

    for (i = 0U; i < chip_data_count; i++) {
        if (0 == strcmp(chip_data[i], rfid)) {
            return (int8_t)i;
        }
    }

    return -1;
}

/*
 * 追加一条 RFID。
 * 已存在时也返回成功，用于保持当前协议 ack:"set" 的兼容行为。
 */
uint8_t chip_store_add(const char *rfid)
{
    uint8_t i;

    if (chip_store_find(rfid) >= 0) {
        return 1U;
    }

    if (chip_data_count >= CHIP_STORE_MAX_COUNT) {
        return 0U;
    }

    for (i = 0U; (rfid[i] != '\0') && (i < (uint8_t)(RFID_TEXT_MAX_LEN - 1U)); i++) {
        chip_data[chip_data_count][i] = rfid[i];
    }
    chip_data[chip_data_count][i] = '\0';
    chip_data_count++;

    return 1U;
}

uint8_t chip_store_remove(const char *rfid)
{
    int8_t index = chip_store_find(rfid);

    if (index < 0) {
        return 0U;
    }

    chip_store_remove_at((uint8_t)index);
    return 1U;
}

void chip_store_remove_at(uint8_t index)
{
    uint8_t i;

    if (index >= chip_data_count) {
        return;
    }

    for (i = index; i < (uint8_t)(chip_data_count - 1U); i++) {
        strcpy(chip_data[i], chip_data[i + 1U]);
    }

    chip_data_count--;
    chip_data[chip_data_count][0] = '\0';
}

void chip_store_clear(void)
{
    chip_data_count = 0U;
    chip_data[0][0] = '\0';
}

uint8_t chip_store_count(void)
{
    return chip_data_count;
}
