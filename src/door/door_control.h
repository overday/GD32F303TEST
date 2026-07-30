#ifndef DOOR_CONTROL_H
#define DOOR_CONTROL_H

#include <stdint.h>

typedef enum {
    DOOR_MODE_INBOUND = 0,
    DOOR_MODE_OUTBOUND,
} door_mode_t;

/*
 * 门控状态机：
 * - RFID 正确时保存待执行允许状态，error/double 切换为禁止状态。
 * - 允许状态下，IN1 新触发稳定 5ms 后打开 O1 并删除对应 RFID。
 * - 禁止状态不打断当前 IN1；等待 IN1 释放后下一次新触发稳定 5ms 再关闭 O1。
 * - O1 空闲 3s 或连续打开 30s 后关闭；IN2 满位只上报给 WCS，不直接改变门控。
 * - 出库模式由 RFID 结果生成待执行决定：目标为关闭，error/double/空包为打开。
 * - 出库模式只在 IN1 新触发稳定 5ms 后执行决定，执行后保持 O1 状态且不删除 RFID。
 * - 从出库切回入库时清空 RFID 队列；重复设置入库模式不会清空队列。
 */

void door_control_set_mode(door_mode_t mode, uint32_t now_ms);
door_mode_t door_control_mode(void);
const char *door_control_mode_text(void);
void door_control_allow(const char *rfid, uint32_t now_ms);
void door_control_deny(uint32_t now_ms);
void door_control_process(uint32_t now_ms);

#endif
