#ifndef NETWORK_H
#define NETWORK_H

#include <stdint.h>

/*
 * 网口透明串口模块：
 * - 初始化 EBT3001 已确认连接的 USART1 PA2/PA3。
 * - 处理网络下发的 rfid/ping 文本命令。
 * - USART1 中断负责收字节和发送队列搬运，主循环负责解析命令，不在中断中执行业务。
 */

void network_uart_init(void);
void network_uart_irq_handler(void);
void network_uart_poll(uint32_t now_ms);
uint32_t network_uart_error_count(void);
void network_heartbeat_process(uint32_t now_ms);
void network_send_ack(const char *rfid, const char *ack);
void network_send_transit_ack(const char *rfid, const char *ack);
void network_send_full_sensor_state(uint8_t active, uint8_t raw, uint32_t active_ms);
void network_send_main_check_event(uint32_t event_id, const char *result,
                                   const char *rfid1, const char *rfid2,
                                   uint8_t rfid_count,
                                   uint32_t sensor_duration_ms);

#endif
