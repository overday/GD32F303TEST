# CHECK 检测固件网络接口协议

本文只描述 `firmware_role:"check"` 的角色专用接口。传输层仍使用 USART1 透明传输和 `\r\n` 分帧。

## 设计边界

`check` 是可选检测节点，不参与 O1/O2 任务必经链路。WCS 不得等待它在线后才创建、绑定、入库或出库；只有收到明确异常事件时，才可按业务规则阻止对应对象或批次。

## 检测事件

方向：MCU -> WCS。

```json
{"type":"main_check_event","firmware_role":"check","event_id":12,"result":"double","rfids":["001234567890","009876543210"],"sensor_duration_ms":165}
```

字段：

| 字段 | 说明 |
|---|---|
| `event_id` | 本次运行会话内递增编号，复位后从 1 开始 |
| `result` | `single`、`double`、`no_rfid`、`rfid_without_sensor` 或 `sensor_stuck` |
| `rfids` | 本窗口识别到的 RFID 数组，0～2 条 |
| `sensor_duration_ms` | IN5 有效持续时间；无物理信号时为 0 |

事件写入 8 条 RAM 队列。MCU 每 `1000ms` 重发队首，直到收到 ACK。WCS 应按连接会话和 `event_id` 幂等消费。

## 事件确认

方向：WCS -> MCU。

```json
{"type":"main_check_event_ack","event_id":12}
```

只有 ACK 等于当前队首 `event_id` 时，MCU 才删除队首并发送下一条。旧 ID、越级 ID不会删除事件。

## 心跳

```json
{"type":"dev_hb","firmware_role":"check","pending_event_count":1,"dropped_event_count":0,"passage_count":25,"double_count":1,"no_rfid_count":2,"rfid_without_sensor_count":1,"sensor_fault":0,"reader_fault":0,"in5_normal_ms":82,"rfid_rx_errors":0,"network_rx_errors":0}
```

关键字段：

| 字段 | 说明 |
|---|---|
| `pending_event_count` | 当前等待 ACK 的事件数 |
| `dropped_event_count` | RAM 队列满导致丢弃的累计事件数 |
| `passage_count` | 已结算的物理过件窗口数 |
| `sensor_fault` | IN5 当前是否处于持续有效故障 |
| `reader_fault` | 是否连续 3 个物理窗口未读到 RFID |
| `in5_normal_ms` | 动态学习的单件正常有效时间 |
| `rfid_rx_errors` | RFID 串口及帧接收错误累计数 |

检测 MCU 心跳超时只表示检测能力降级。WCS 可告警，但不得因此停止全部任务。

## Ping/Pong

WCS 下发：

```json
{"type":"ping"}
```

MCU 返回：

```json
{"type":"pong","firmware_role":"check","pending_event_count":1,"inputs":[0,0,0,0,1,0],"outputs":[0,0,0,0,0,0]}
```

`outputs` 必须始终为 0。

## 不支持的业务命令

`check` 不维护 RFID 名单。收到普通 `rfid` 或 `rfid_delete` 时返回：

```json
{"type":"command","command":"rfid","ack":"unsupported","firmware_role":"check"}
```

收到 O1 的 `rfid_transit`、`rfid_transit_delete`、`mode_set` 等角色命令时，也只允许返回不支持，不得产生输出动作。

## 当前限制

- 事件队列仅在 RAM 中，掉电、复位会丢失尚未 ACK 的事件。
- 当前 RFID 读卡帧没有内容校验和，只能统计串口/帧错误，无法单靠 MCU 判定某个格式正确的 RFID 是否属于系统。
- “绑定后未上环”“未知 RFID”“状态冲突”“重复循环”“跨站超时”等需要 WCS 的订单、卡轮状态和时间线，不能由 MCU 单独定性。

