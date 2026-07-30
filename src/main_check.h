#ifndef MAIN_CHECK_H
#define MAIN_CHECK_H

#include <stdint.h>

/*
 * 主环辅助检测角色：
 * - IN5 / PD9 形成实物检测窗口。
 * - 所有完整 RFID 都作为观察事件处理，不使用 O1/O2 白名单。
 * - 只上报和重传事件，绝不驱动 O1/O2/O6。
 */

void main_check_init(void);
void main_check_process(uint32_t now_ms);
void main_check_on_rfid(const char *rfid, uint32_t now_ms);
void main_check_ack_event(uint32_t event_id);

uint8_t main_check_pending_event_count(void);
uint32_t main_check_dropped_event_count(void);
uint32_t main_check_passage_count(void);
uint32_t main_check_double_count(void);
uint32_t main_check_no_rfid_count(void);
uint32_t main_check_rfid_without_sensor_count(void);
uint8_t main_check_sensor_fault(void);
uint8_t main_check_reader_fault(void);
uint32_t main_check_normal_ms(void);

#endif
