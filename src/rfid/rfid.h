#ifndef RFID_H
#define RFID_H

#include <stdint.h>

/*
 * RFID 读卡模块：
 * - 初始化 USART0 RX / PA10，9600 8N1。
 * - USART0 中断接收原始字节，主循环消费环形缓冲。
 * - 满 13 个有效原始字节立即成帧，30ms 空闲仅用于丢弃不完整帧和错误后重新同步。
 * - O1 固件在 IN5 窗口内暂存并结算单卡/双卡，空窗口延迟 200ms 确认。
 * - O2 固件忽略 IN5 窗口，匹配成功后立即删除对应 RFID。
 * - CHECK 固件不上名单，所有完整 RFID 都交给主环检测窗口。
 */

void rfid_uart_init(void);
void rfid_uart_irq_handler(void);
uint32_t rfid_uart_error_count(void);
void rfid_uart_poll(uint32_t now_ms);
void rfid_detection_window_start(uint32_t now_ms);
void rfid_detection_window_end(uint32_t now_ms, uint8_t duration_double);

#endif
