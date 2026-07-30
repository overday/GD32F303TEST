#ifndef CHIP_STORE_H
#define CHIP_STORE_H

#include "config/app_config.h"
#include <stdint.h>

/*
 * RFID RAM 列表模块：
 * - 保存网络下发的待匹配 RFID 文本。
 * - 提供去重追加、查找、删除、清空和数量查询。
 * - 数据只在 RAM 中保存，断电或复位后丢失。
 */

#define CHIP_STORE_MAX_COUNT 128U

int8_t chip_store_find(const char *rfid);
uint8_t chip_store_add(const char *rfid);
uint8_t chip_store_remove(const char *rfid);
void chip_store_remove_at(uint8_t index);
void chip_store_clear(void);
uint8_t chip_store_count(void);

#endif
