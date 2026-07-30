#ifndef BOARD_IO_H
#define BOARD_IO_H

#include "config/app_config.h"
#include <stdint.h>

/*
 * 板级 IO 模块：
 * - 管理 RUN 灯、6 路输入、6 路输出的硬件映射。
 * - 处理通用输出状态、O2 分离气缸脉冲和角色专用 O6 状态输出。
 * - 保留上电输出自检流程，但默认是否启用由 main.c 决定。
 */

void board_io_run_led_init(void);
void board_io_input_init(void);
void board_io_output_init(void);

void board_io_run_led_process(uint32_t now_ms);
uint8_t board_io_output_self_test_process(uint32_t now_ms);
void board_io_output_process(uint32_t now_ms);

void board_io_output_pulse_start(uint8_t channel, uint32_t now_ms, uint32_t duration_ms);
void board_io_output_set(uint8_t channel, uint8_t active);
uint8_t board_io_input_is_active(uint8_t index);
uint8_t board_io_output_is_active(uint8_t index);

#endif
