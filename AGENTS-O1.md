# GD32F303TEST O1 固件交接

## 固件标记

- 构建命令：`.\scripts\build.ps1 -FirmwareRole o1`
- 输出文件：`build\gd32f303test-o1.hex`
- 协议字段：`"firmware_role":"o1"`
- 网口 UART：`USART1 TX/RX -> PA2/PA3`
- O1 输出：`OUT1 / PE2`
- PLC 电机依据输出：`OUT6 / PC15`
- O2 输出：保持关闭；`IN3/IN4` 不触发 O2
- 满位输入：`IN2 / PD12`，沿用低电平有效的统一输入判断

## 保留逻辑

- O1 入库/出库逻辑按当前角色状态机执行。
- `mode_set` / `mode_get` 支持 `inbound` 和 `outbound`。
- 入库：目标 RFID `ack:"ok"` 后等待 `IN1` 新触发稳定约 `5ms`，再打开或保持 O1 并删除 RFID。
- 入库：`error/double` 进入禁止状态，不立即打断当前 IN1；等待 IN1 释放后的下一次新触发再关闭 O1。
- 入库：O1 无活动 `3000ms` 关闭，连续打开 `30000ms` 强制关闭。
- 出库：目标 RFID `ack:"ok"` 只保存待执行关闭决定；`IN1` 新触发稳定约 `5ms` 后关闭 O1 并保持，不删除 RFID。
- 出库：非目标 RFID、错误卡、空 IN5 窗口和双卡保存待执行打开决定；下一次 `IN1` 新触发稳定约 `5ms` 后打开 O1 并保持。
- 过境名单独立于普通 RFID 名单：`outbound` 命中过境 RFID 时保存关闭决定并在 IN1 执行，`inbound` 命中时只返回 `ack:"pass"` 且保持禁止，不打开 O1。
- 普通 RFID 与过境名单同时命中时普通名单优先；过境匹配和模式切换都不删除过境数据。
- 出库：IN1 释放不改变 O1；没有新 RFID 结果时，IN1 新触发按失败放行打开 O1。
- 出库：RFID 列表仅由WCS维护，运行中任何 IN1 动作都不删除 RFID。

## IN2 满位传感器

- O1 满位功能默认启用，即 `full_sensor_enabled=1`；EXIT_LOOP 若不使用满位传感器，必须显式设置并保存为 `0`。
- 启用后，IN2 连续有效达到 `full_detect_hold_ms`（默认 `3500ms`）才确认满位；提前释放不切换状态。
- FULL 状态下，IN2 连续释放达到 `full_release_hold_ms`（默认 `1000ms`）才解除；释放期间重新触发仍保持 FULL。
- 计时由主循环非阻塞执行，模式切换不清除确认状态或计时；复位后从 IN2 当前电平重新确认。
- 满位只检测并上报给 WCS，不再作为本地 O1/O6 联锁。普通名单中的单卡在 FULL 期间仍返回 `ack:"ok"`，等待 IN1 执行并删除 RFID。
- `ack:"line_full"` 不再由新版 O1 产生；`ack:"full"` 仍只表示普通 RFID 名单达到 `128` 条。
- WCS 收到 `full_sensor:1` 后停止向该缓存线分配和下发新名单；确认前已经分配、下发或正在下发的在途名单继续完成入库。
- 满位不修改普通名单、过境名单、双卡、空窗口或过境 RFID 的既有语义，也不阻止出库模式。
- `full_sensor_enabled` 从 `1` 改为 `0` 时只清除满位确认和计时；该关闭值需 `config_save` 后才能跨重启保持。

## WCS 与 O1 控制边界

- 普通出库开始：WCS 下发目标 RFID，确认装载完成后发送 `mode_set outbound`。
- 普通出库运行：RFID 结果生成开关决定，IN1 新触发执行并保持结果；不自行判断整批出库是否结束。
- 普通出库结束：WCS等待尾件回流后发送 `mode_set inbound`，固件在 `outbound -> inbound` 转换时只自动清空普通保险 RFID；独立过境名单保留并在 `inbound` 下休眠。
- `outbound` 模式没有 `10s` 自动结束或自动关门；模式持续时间完全由WCS控制。
- O6在整个 `outbound` 模式持续为高，作为PLC的出库状态依据。

## O6 PLC 电机依据输出

- O6 使用持续电平控制，不是定时脉冲。
- 入库 `inbound`：始终跟随 `rfid_count`；满位不直接改变 O6，已有名单排空后自然关闭。
- 出库 `outbound`：O6 始终打开，不受 RFID 队列、IN1 或 O1 开关状态影响。
- 整批出库结束由上位机下发 `mode_set inbound`；切回入库时普通 RFID 队列自动清零，O6 在主循环下一轮关闭，过境名单不参与 O6 控制。
- 只有真实的 `outbound -> inbound` 转换会清空普通队列；已经处于入库模式时重复下发 `mode_set inbound` 不会清空新装载的入库 RFID，任何模式切换都不会清空过境名单。

## RFID 与 IN5

- RFID `USART0` 使用接收中断和环形缓冲；过滤起始 `0x20` 后收满 `13` 字节立即形成 `26` 位 HEX 并匹配，不等待 `30ms`。
- `30ms` 只用于残帧丢弃和串口错误后重新同步；错误帧不生成 O1 授权，累计数通过 `dev_hb.rfid_rx_errors` 上报。
- USART1 RX/TX 均使用中断搬运：RX 进入 `256` 字节环形缓冲，TX 进入 `512` 字节发送队列；JSON 解析仍在主循环完成。
- USART1 接收错误和环形缓冲溢出通过 `dev_hb.network_rx_errors` 累计上报，错误残帧不执行命令。
- 普通 RFID 名单和过境名单分别最多保存 `128` 条，每条最多 `31` 个 HEX 字符；`rfid_count` 只统计普通名单，`transit_count` 统计过境名单。
- 上位机可发送 `{"type":"rfid_delete","rfid":"..."}` 删除指定 RFID；成功返回 `ack:"delete"`，不存在返回 `ack:"not_found"`。
- 上位机使用 `rfid_transit_set`、`rfid_transit_delete`、`rfid_transit_clear` 维护过境名单，统一返回 `type:"rfid_transit"`；删除的 `delete/not_found` 都可按幂等成功处理。
- `IN5` 只负责 RFID 单卡/双卡窗口结算，不直接控制 O1。
- 目标 RFID 未伴随 IN5 窗口时立即返回 `ack:"ok"`；入库等待 IN1 执行后删除，出库只保存关闭决定且不删除。
- 目标 RFID 在 IN5 窗口内识别时，等待 IN5 连续释放 `7ms` 后结算。
- 单卡返回 `ack:"ok"` 并交给 O1 当前模式处理。
- 双卡逐张返回 `ack:"double"`，不删除 RFID，不授权 O1。
- 双卡窗口结束后保留 `200ms` double 状态接收稍晚完成的 RFID 帧。
- 普通窗口结束时若尚无完整 RFID 帧，额外等待 `200ms`；期间收到匹配帧按单卡结算，收到不匹配帧只回实际 HEX 的 `error`，超时才回空 RFID 的 `error`。
- 空包等待期间若下一次 IN5 开始触发，先将上一窗口结算为空，再开启新窗口，避免跨卡轮归属。

## 满位协议与配置

- FULL 确认和解除时各主动上报一次 `type:"full_sensor"`，不会在主循环重复发送。
- O1 `dev_hb` 和 `pong` 增加 `full_sensor_enabled`、`full_sensor`、`full_sensor_raw`、`full_sensor_active_ms`。
- `full_sensor_raw` 是经过统一有效电平归一化后的 IN2 当前状态；`pong.inputs[1]` 继续上报同一输入状态。
- `full_sensor_active_ms` 在 IN2 当前有效时表示本段连续有效时间，IN2 未触发时为 `0`。
- O1 配置增加 `full_sensor_enabled`、`full_detect_hold_ms`、`full_release_hold_ms`，默认 `1/3500/1000`，保持时间范围均为 `100~60000ms`。
- 旧 V1 Flash 配置加载时保留原四字段，新满位字段使用安全默认值；执行 `config_save` 后保存为 O1 V2 配置。

## 验证重点

1. 上电收到 `dev_hb`，确认 `firmware_role:"o1"` 且包含 `rfid_count`、`transit_count`。
2. `ping` 返回 `pong`，确认包含 `firmware_role:"o1"`、`door_mode`、`rfid_count`、`transit_count`、`inputs`、`outputs`。
3. `mode_get` / `mode_set` 正常返回 `ack:"get"` / `ack:"set"`。
4. 回归入库和出库 O1 时序，确认 `IN1 5ms`、入库 `3000ms/30000ms` 行为不变，出库无目标拦截时等待超过 `10s/30s` 仍保持常开。
5. 触发 `IN3/IN4`，确认 O2 不动作。
6. 入库队列从 `0 -> 1 -> 0` 时，确认 O6 对应“打开 -> 关闭”。
7. 切换到出库后确认 O6 常开；队列清空、IN1 触发和 O1 关闭均不影响 O6。
8. IN5 普通空窗口结束后 `200ms` 内完成匹配 RFID 帧，确认只回 `ack:"ok"`；超过 `200ms` 才回空 RFID 的 `ack:"error"`。
9. 出库目标 RFID `ack:"ok"` 后确认 O1 不立即动作；IN1 新触发稳定约 `5ms` 后关闭并保持，`rfid_count` 不变。
10. 出库非目标、空包或双卡结果后，下一次 IN1 新触发稳定约 `5ms` 打开 O1 并保持，`rfid_count` 不变。
11. 下发 `mode_set inbound` 结束出库，确认 O1 关闭、`rfid_count` 清零、`transit_count` 不变且 O6 在下一轮主循环关闭；重复下发 `inbound` 不应清空入库模式中新装载的普通 RFID。
12. 下发 `rfid_delete` 删除已存在和不存在的 RFID，确认分别返回 `ack:"delete"` / `ack:"not_found"`，并确认成功删除后 `rfid_count` 减 1。
13. 心跳和名单下发期间连续刷卡，确认每次都回传完整 `26` 位 RFID，`rfid_rx_errors` 不增加。
14. 连续下发清表、`mode_set` 和 RFID 名单，确认命令不截断、不返回异常 `rx` debug，且 `network_rx_errors` 不增加。
15. 在 `outbound` 下命中过境 RFID，确认回 `rfid_transit ack:"ok"`、IN1 后关闭 O1、`transit_count` 不变且不产生普通 RFID ACK。
16. 在 `inbound` 下命中过境 RFID，确认回 `rfid_transit ack:"pass"`、IN1 不打开 O1、`transit_count` 不变；同一 RFID 同时装入普通名单后确认普通入库逻辑优先。
17. 验证 `rfid_transit_delete` 的 `delete/not_found`、`rfid_transit_clear` 的 `clear`，以及过境名单满时的 `full`。
18. 启用满位后用短于 `3500ms` 的 IN2 脉冲确认不进入 FULL；连续触发达到 `3500ms` 后只上报一次 `active:1`。
19. FULL 下短暂释放确认不解除；连续释放达到 `1000ms` 后只上报一次 `active:0`。
20. 入库满位期间刷普通名单单卡，确认仍返回 `ok`，IN1 后正常打开 O1、删除 RFID 并减少 `rfid_count`。
21. 在 `ok` 后、IN1 前确认满位，确认当前卡轮继续执行，IN1 释放后 O1 按原入库时序运行，O6 继续跟随剩余名单。
22. `outbound` 满位期间确认 O1/O6 和目标/非目标逻辑不变；切回 `inbound` 时即使仍为 FULL，也只继续上报状态，不启用本地门控联锁。
