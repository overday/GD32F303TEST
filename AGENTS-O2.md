# GD32F303TEST O2 固件交接

## 固件标记

- 构建命令：`.\scripts\build.ps1 -FirmwareRole o2`
- 输出文件：`build\gd32f303test-o2.hex`
- 协议字段：`"firmware_role":"o2"`
- 网口 UART：`USART1 TX/RX -> PA2/PA3`
- O2 输出：`OUT2 / PE3`
- 队列状态输出：`OUT6 / PC15`，`rfid_count > 0` 时持续打开，等于 `0` 时关闭
- O1 输出：保持关闭；不执行入库/出库门控

## 保留逻辑

- O2 保留原分离气缸逻辑。
- 当 `chip_data_count > 0` 且 `IN3` 未暂停时，`IN4` 从未触发到触发的边沿启动 O2。
- O2 输出固定 `300ms` 后关闭。
- `IN4` 一直保持触发时不会重复启动；释放后再次触发才会再次启动。
- `IN3` 触发时立即关闭 O2，取消当前脉冲并锁存暂停。
- `IN3` 连续释放约 `30ms` 后，允许后续 `IN4` 再次触发。
- O6 不受 IN3 暂停影响，只跟随 RFID 队列：队列非空持续高电平，队列为空低电平。

## RFID 列表

- RFID `USART0` 使用接收中断和环形缓冲；过滤起始 `0x20` 后收满 `13` 字节立即形成 `26` 位 HEX 并匹配，不等待 `30ms`。
- `30ms` 只用于残帧丢弃和串口错误后重新同步；错误帧不触发 O2 匹配，累计数通过 `dev_hb.rfid_rx_errors` 上报。
- USART1 RX/TX 均使用中断搬运：RX 进入 `256` 字节环形缓冲，TX 进入 `512` 字节发送队列；JSON 解析仍在主循环完成。
- USART1 接收错误和环形缓冲溢出通过 `dev_hb.network_rx_errors` 累计上报，错误残帧不执行命令。
- O2 固件中的 RFID 列表由上位机下发，匹配成功的 RFID 由固件自动消费。
- 下发 `{"rfid":"..."}` 追加待匹配 RFID，成功返回 `ack:"set"`。
- 下发 `{"rfid":""}` 清空 RFID 列表，返回 `ack:"clear"`。
- 下发 `{"type":"rfid_delete","rfid":"..."}` 删除指定 RFID；成功返回 `ack:"delete"`，不存在返回 `ack:"not_found"`。
- `rfid_count` 是 O2 是否允许 IN4 触发的前提。
- O2 不使用 IN5 单卡/双卡窗口；RFID 完整成帧后立即匹配，不返回 `ack:"double"`。
- 匹配成功返回 `ack:"ok"` 并立即删除对应 RFID；匹配失败返回 `ack:"error"` 且不删除。
- 删除后若 `rfid_count == 0`，当前 O2 脉冲在主循环下一轮被取消，后续 IN4 不能再次触发 O2。

## 不支持的 O1 接口

O2 固件不支持 `mode_set` / `mode_get`，也不维护 O1 独立过境名单。模式命令固定返回：

```json
{"type":"mode","ack":"unsupported","firmware_role":"o2"}
```

`rfid_transit_set`、`rfid_transit_delete`、`rfid_transit_clear` 固定返回：

```json
{"type":"rfid_transit","rfid":"请求中的RFID或空字符串","ack":"unsupported"}
```

## 验证重点

1. 上电收到 `dev_hb`，确认 `firmware_role:"o2"`，且无 `door_mode`。
2. `ping` 返回 `pong`，确认包含 `firmware_role:"o2"`、`inputs`、`outputs`。
3. `mode_get` / `mode_set` 和三种 `rfid_transit_*` 命令均返回 `ack:"unsupported"`，且不改变 `rfid_count`。
4. 下发 RFID 后确认 `rfid_count > 0`、O6 持续打开，触发 `IN4` 后 O2 输出约 `300ms`。
5. O2 输出期间刷匹配 RFID，确认返回 `ack:"ok"`、`rfid_count` 减 1；减到 `0` 时 O2 和 O6 均随主循环下一轮关闭。
6. IN5 触发期间刷匹配 RFID，确认仍立即返回 `ack:"ok"` 并删除，不等待 IN5 释放且不返回 `ack:"double"`。
7. 保持 `IN4` 触发，确认 O2 不重复启动；队列为空后重新触发 IN4 也不能启动。
8. 触发 `IN3`，确认 O2 立即关闭并暂停，但队列非空时 O6 继续保持打开；释放稳定约 `30ms` 后恢复。
9. 下发空 RFID，确认返回 `ack:"clear"`、`rfid_count = 0`，O6 关闭且 IN4 不再触发 O2。
10. 下发 `rfid_delete` 删除已存在和不存在的 RFID，确认分别返回 `ack:"delete"` / `ack:"not_found"`；删除最后一条后确认 O2、O6 在主循环下一轮关闭。
11. 心跳和名单下发期间连续刷卡，确认每次都回传完整 `26` 位 RFID，`rfid_rx_errors` 不增加。
12. 连续下发清表、指定删除和 RFID 名单，确认命令不截断、不返回异常 `rx` debug，且 `network_rx_errors` 不增加。
