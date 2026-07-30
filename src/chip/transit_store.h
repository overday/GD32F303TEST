#ifndef TRANSIT_STORE_H
#define TRANSIT_STORE_H

#include <stdint.h>

/*
 * O1 过境 RFID RAM 名单：
 * - 与普通 chip_store 独立，mode_set 不自动清空。
 * - inbound 下只识别并上报 pass，不参与 O1 开门授权。
 * - outbound 下命中后生成关闭 O1 的决定，且匹配后不删除。
 */

#define TRANSIT_STORE_MAX_COUNT 128U

int8_t transit_store_find(const char *rfid);
uint8_t transit_store_add(const char *rfid);
uint8_t transit_store_remove(const char *rfid);
void transit_store_clear(void);
uint8_t transit_store_count(void);

#endif
