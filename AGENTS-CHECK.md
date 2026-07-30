# CHECK 检测固件交接说明

## 角色定位

`check` 是安装在主环线观察点的辅助检测 MCU，只负责采集 RFID 与 IN5 物理过件信号、识别局部异常并上报 WCS。

硬约束：

- 不驱动 O1、O2、O6 或任何其他输出，6 路输出始终关闭。
- 不保存、不匹配普通 RFID 名单，也不接管 O1/O2 的放行状态机。
- `check` 离线、未安装或重启时，O1、O2 和原有任务链仍应正常执行。
- 它可以在明确检测到异常后，由 WCS 阻止受影响任务继续，但 WCS 不得把 `check` 在线作为任务启动前置条件。
- MCU 只报告现场观察结果；订单状态、RFID 是否已绑定及异常编号由 WCS 结合数据库判断。

## 构建

```powershell
.\scripts\build.ps1 -FirmwareRole check
```

产物：

```text
build\gd32f303test-check.elf
build\gd32f303test-check.hex
build\gd32f303test-check.bin
build\gd32f303test-check.map
```

## 输入与检测窗口

- RFID：USART0，完整 13 字节帧转换为文本 RFID。
- 物理过件：IN5（PD9），有效低。
- 释放消抖：连续释放 `7ms`。
- RFID/传感器归并宽限：`200ms`，用于容忍 RFID 和 IN5 的先后到达。
- 初始正常过件时间：`80ms`，单件成功后按 `7:1` 加权更新。
- 双卡时间阈值：当前正常时间的 `180%`。
- 传感器持续有效 `2000ms`：报告 `sensor_stuck`。
- 连续 3 个 `no_rfid` 窗口：心跳置 `reader_fault=1`；再次识别到有效过件后清除。

## 上报结果

`main_check_event.result` 当前取值：

| result | 含义 | MCU动作 |
|---|---|---|
| `single` | 单个物理过件且识别到一个 RFID | 上报观察结果，不控制设备 |
| `double` | 同窗两个 RFID，或 IN5 持续时间达到双卡阈值 | 上报异常，等待 WCS ACK |
| `no_rfid` | 有物理过件但窗口内无 RFID | 上报异常，等待 WCS ACK |
| `rfid_without_sensor` | 识别到 RFID，但 `200ms` 内无物理过件 | 上报异常，等待 WCS ACK |
| `sensor_stuck` | IN5 连续有效达到 `2000ms` | 上报设备自检异常 |

事件保存在 8 条 RAM 队列中。只发送队首，未收到对应 `event_id` ACK 时每 `1000ms` 重发；队列满时丢弃最旧事件，并在心跳累加 `dropped_event_count`。掉电或复位会清空队列，`event_id` 从 1 重新开始，因此 WCS 应按设备连接会话处理幂等。

## 与业务异常编号的边界

检测 MCU 可直接提供物理证据，但不能独自知道订单数据库状态：

| 原序号 | 入库异常 | MCU负责内容 |
|---:|---|---|
| 1 | 绑定后未上环 | 提供观察点是否出现对应 RFID；超时由 WCS 计时判断 |
| 3 | 未绑定卡轮上环 | 上报 `single`；WCS 查询绑定关系后判定 |
| 4 | 未知 RFID 上环 | 上报 `single`；WCS 查询 RFID 主数据后判定 |
| 12 | 卡轮重复循环 | 重复上报同一 RFID；圈数和时间窗由 WCS 判断 |
| 13 | 上环后长期未到缓存线 | 提供主环观察记录；跨站超时由 WCS 判断 |
| 14 | `STORED` 卡轮重新上环 | 上报 `single`；WCS结合状态判定 |
| 15 | `DONE` 卡轮仍在主环 | 上报 `single`；WCS结合状态判定 |
| 16 | `ERROR` 卡轮进入主环 | 上报 `single`；WCS结合状态判定 |
| 20 | 检测 MCU 掉线 | 由 WCS 根据心跳判断；只产生检测能力降级告警，不阻止原有任务 |
| 5 | 有卡轮但无 RFID | MCU直接上报 `no_rfid`，通常让卡轮兜圈复检 |
| 6 | 有 RFID 但无物理过件 | MCU直接上报 `rfid_without_sensor`，通常兜圈复检 |
| 7 | 双卡/粘连 | MCU直接上报 `double`，通常兜圈复检 |
| 17 | RFID 格式或接收数据异常 | 心跳累计 `rfid_rx_errors`；当前读卡协议无校验和，不能证明标签内容真伪 |
| 18 | 读卡器疑似故障 | 连续 3 次 `no_rfid` 后心跳置 `reader_fault=1` |
| 19 | 传感器疑似故障 | `sensor_stuck` 事件和 `sensor_fault=1`；长期不触发不能仅靠本节点证明故障 |

## 安全验证

修改 `check` 角色后至少执行：

```powershell
.\scripts\build.ps1 -FirmwareRole all
```

台架验证重点：

1. 不接检测 MCU 时，原有 O1/O2 任务完全正常。
2. `check` 上电、断网、复位时，所有输出保持关闭。
3. 单卡、双卡、有物无 RFID、有 RFID 无物、IN5 卡住分别生成正确事件。
4. 不回 ACK 时同一 `event_id` 重发；正确 ACK 后推进下一条。
5. 向 `check` 下发普通 `rfid`、`rfid_delete`、名单和模式命令时，不得改变门控。

