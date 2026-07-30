#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>

/*
 * 协议辅助模块：
 * - 解析网口文本中的 rfid 和 ping。
 * - 将 RFID 读卡器原始字节转换为大写 HEX 字符串。
 * - 不负责 UART 收发，也不直接修改业务状态。
 */

uint8_t protocol_parse_ping_command(const char *text);
uint8_t protocol_parse_text_command(const char *text, const char *command);
uint8_t protocol_parse_text_value(const char *text, const char *field, char *out, uint8_t out_size);
uint8_t protocol_parse_rfid_value(const char *text, char *out, uint8_t out_size);
uint8_t protocol_parse_uint_value(const char *text, const char *field, uint32_t *out);
void protocol_bytes_to_hex_text(const uint8_t *data, uint8_t length, char *out, uint8_t out_size);

#endif
