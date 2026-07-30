# GD32F303TEST Agent Handoff

## 固件角色拆分总览

当前工程已拆分为三个可独立构建和烧录的固件角色。默认一键脚本会同时生成三套固件：
```powershell
.\scripts\build.ps1 -FirmwareRole all
```

输出文件固定带角色标记：

```text
build\gd32f303test-o1.hex
build\gd32f303test-o2.hex
build\gd32f303test-check.hex
```

运行协议也固定携带 `firmware_role` 字段，取值为 `o1`、`o2` 或 `check`。后续实现、测试和现场交接应优先阅读角色专用文档：

```text
AGENTS-O1.md
AGENTS-O2.md
AGENTS-CHECK.md
网络接口协议-O1.md
网络接口协议-O2.md
网络接口协议-CHECK.md
```

本文以下内容保留为硬件映射、历史结论和总览交接资料；若角色专用文档与本文混合描述冲突，以角色专用文档为准。

这份文档给后续接手的 agent/工程师使用，记录当前工程状态、已验证 IO 映射、RFID/网口调试结论、固件行为和注意事项。

## 工程概况

- 工作目录：`D:\space\单片机\GD32F303TEST`
- MCU：GD32F303，当前按 `GD32F30X_HD` / `gd32f303xE_flash.ld` 构建
- 工具链：Arm GNU Toolchain
- GCC 路径：`C:\Program Files (x86)\Arm\GNU Toolchain mingw-w64-i686-arm-none-eabi\bin`
- 生成固件：
  - `build\gd32f303test-o1.hex`
  - `build\gd32f303test-o2.hex`
  - `build\gd32f303test-check.hex`
- 烧录器：PWLINK2 / PowerWriter

## 构建命令

```powershell
.\scripts\build.ps1 -FirmwareRole all
```

构建成功后生成：

```text
build\gd32f303test-o1.elf
build\gd32f303test-o2.elf
build\gd32f303test-check.elf
build\gd32f303test-o1.hex
build\gd32f303test-o2.hex
build\gd32f303test-check.hex
build\gd32f303test-o1.bin
build\gd32f303test-o2.bin
build\gd32f303test-check.bin
```

当前构建有 CMSIS/nosys/linker RWX 相关 warning，但不阻塞生成 hex。

最近一次已验证构建：2026-07-24。O1 的 IN2 满位确认只检测上报，不生成 `line_full` 或联锁 O1/O6；O2 行为不变。新增独立 `check` 检测角色，只读取 RFID 与 IN5、上报事件且始终关闭全部输出；它离线或未安装不得阻止 O1/O2 原有任务。`.\scripts\build.ps1 -FirmwareRole all` 构建通过，三套角色固件均已重新生成。

## 当前固件行为

主调度入口：`src\main.c`

当前业务代码已拆成多个 C 模块并按职责放入 `src` 子目录，`main.c` 只负责初始化顺序和主循环调度。

- RUN 灯：`PA8`
- RUN 灯行为：每 `2000ms` 闪烁一次，亮 `100ms`
- 已取消上电 6 路输出自检：
  - `main()` 中 `output_test_running = 0U`
  - `board_io_output_self_test_process()` 函数仍保留，但默认不执行
- 已取消输入触发输出测试：
  - 不再执行 `INx` 下降沿触发对应 `OUTx` 亮灯
  - 输入 GPIO 仍初始化；`IN1` 用于执行当前 O1 模式的最新门控决定，O1 固件中 `IN2` 用作可配置满位检测，`IN3` 用于暂停 `O2`，`IN4` 用于触发 `O2`
  - `IN5` 只在 O1 固件中用于 RFID 单卡/双卡结算；O2 固件忽略 IN5 窗口并立即处理完整 RFID 帧
- 串口收发：
  - RFID `USART0 RX / PA10` 使用接收中断和 `64` 字节环形缓冲，中断只收字节，匹配和门控仍由主循环执行
  - 过滤起始 `0x20` 后，收满 `13` 个原始字节立即转为 `26` 位 HEX 并匹配；`30ms` 只用于丢弃残帧和错误后重新同步
  - 网口 `USART1 TX / PA2` 使用 `512` 字节中断发送队列；`USART1 RX / PA3` 使用 `256` 字节中断环形缓冲；中断只搬运字节，JSON 解析仍由 `network_uart_poll(now_ms)` 在主循环执行
- 网络设备心跳：
  - 默认每 `2000ms` 主动发送一次 `dev_hb`
  - O1 当前携带 `rfid_count`、`transit_count`、`door_mode`、`in5_normal_ms`、`rfid_rx_errors` 和 `network_rx_errors`；O2 不携带 `transit_count`、`door_mode`
  - 周期可通过运行配置 `device_heartbeat_ms` 调整；`config_set` 只改 RAM，`config_save` 后断电保存
- 协议心跳：
  - 上位机发送 `{"type":"ping"}`
  - MCU 回复 `pong`；O1 携带 `rfid_count`、`transit_count`、`door_mode` 和 6 路输入/输出，O2 不携带过境数量和门控模式

## O1 入库/出库模式

当前模式保存在 RAM，复位后默认回到 `inbound`；`mode_set` 不经过 `config_save`，不会断电保存。

```text
inbound  -> 入库，O1 默认关闭；WCS 下发 RFID 表示允许开门的目标芯片
outbound -> 出库，O1 默认打开；WCS 下发 RFID 表示需要关门拦截的目标芯片
```

模式命令：

```json
{"type":"mode_set","door_mode":"inbound"}
{"type":"mode_set","door_mode":"outbound"}
{"type":"mode_get"}
```

返回示例：

```json
{"type":"mode","ack":"set","door_mode":"outbound"}
{"type":"mode","ack":"get","door_mode":"outbound"}
{"type":"mode","ack":"bad","door_mode":"inbound"}
```

入库模式：目标 RFID 返回 `ack:"ok"` 后等待 `IN1` 新触发稳定约 `5ms`，再打开或保持 O1 并删除 RFID。`error/double` 进入禁止状态，不立即打断当前 IN1；等待 IN1 释放后的下一次新触发再关闭 O1。O1 无活动 `3000ms` 关闭，连续打开 `30000ms` 强制关闭。

O1 满位检测默认启用（`full_sensor_enabled=1`）。IN2 / PD12 连续触发默认 `3500ms` 确认 FULL，连续释放默认 `1000ms` 解除。FULL 只检测并上报给 WCS，不再生成 `ack:"line_full"` 或联锁 O1/O6；普通名单中的在途单卡仍返回 `ack:"ok"`，按 IN1 正常开门并删除 RFID。WCS 负责在满位确认后停止新的缓存线分配和名单下发，确认前已分配的对象继续完成入库。出库不受满位阻止；EXIT_LOOP 必须显式保存 `full_sensor_enabled=0`。

出库模式：普通目标 RFID 或过境 RFID 匹配后保存关闭决定，O1 不立即动作；对应卡轮 `IN1` 新触发稳定约 `5ms` 后关闭 O1 并保持。普通非目标 RFID、错误卡、芯片损坏、漏读、IN5 空窗口和普通双卡保存打开决定，下一次 `IN1` 新触发稳定约 `5ms` 后打开 O1 并保持；若双卡窗口包含过境 RFID，则按安全保护保存关闭决定。IN1 释放不改变 O1，出库运行中不删除 RFID；没有新 RFID 结果时，IN1 新触发按失败放行打开 O1。

出库模式控制边界已经确认：整批开始和结束完全由WCS控制。WCS准备好普通保险名单和独立过境名单后发送 `mode_set outbound`；目标全部处理且尾件回流完成后发送 `mode_set inbound`，O1固件在该转换中只自动清空普通名单，过境名单保留并在入库模式下休眠。O1固件不得使用无卡轮超时自行结束出库或关闭默认常开的O1。

`IN5` 在两种模式下都有效，只负责 RFID 单卡/双卡窗口结算，不直接控制 O1。目标 RFID 若在 IN5 窗口内识别，必须等 IN5 连续释放 `7ms` 并结算为单卡后才执行对应模式的 O1 动作；没有 IN5 窗口时则立即结算。

## 当前 RFID 匹配与 IN5 逻辑

- 单片机 RAM 中最多保存 `128` 条 RFID 数据：

```c
#define CHIP_STORE_MAX_COUNT    128U
#define RFID_TEXT_MAX_LEN       32U
static char chip_data[CHIP_STORE_MAX_COUNT][RFID_TEXT_MAX_LEN];
```

- 每条 RFID 最大保存 `31` 个 HEX 字符，最后 1 字节用于字符串结束符。
- 数据保存在 RAM，断电或复位后会丢失。
- O1 另有独立 `transit_store`，容量同样为 `128` 条；普通名单与过境名单分别计数，`transit_count` 只在 O1 心跳中上报。
- 过境名单使用 `rfid_transit_set/delete/clear` 维护，普通清表、`rfid_delete` 和模式切换均不修改过境名单；O2 对这些命令返回 `ack:"unsupported"`。
- 网络下发 RFID 后会追加到 `chip_data` 中：
  - 已存在则直接返回 `ack:"set"`
  - 满 128 条后返回 `ack:"full"`
- 网络下发空 RFID 可清空列表：

```json
{"rfid":""}
```

返回：

```json
{"rfid":"","ack":"clear"}
```

- 网络可删除指定 RFID：

```json
{"type":"rfid_delete","rfid":"000008E00401530F39DFBD1503"}
```

删除成功返回 `ack:"delete"`，目标不存在返回 `ack:"not_found"`，缺少 RFID 或传入空值返回 `ack:"bad"`。该命令对 O1、O2 固件都有效。

- 刷卡匹配成功后：
  - 以下 IN5 单卡/双卡结算规则只适用于 O1 固件
  - 若当前没有 `IN5` 检测窗口，立即返回 `ack:"ok"` 并交给当前门控模式处理；此时不删除 RFID
  - 若处于 `IN5` 检测窗口，先暂存匹配结果，等待 `IN5` 连续松开 `7ms` 后统一结算
  - 单卡窗口返回 `ack:"ok"` 并交给当前门控模式处理；此时不删除 RFID
  - 双卡窗口逐张返回 `ack:"double"`，所有已识别芯片均不删除
  - `IN5` 普通窗口结束时若完全没有完成任何 RFID 帧，再等待 `200ms`；期间仍无完整帧才返回 `{"rfid":"","ack":"error"}`
  - 空包等待期间收到匹配帧按单卡结算，收到不匹配帧只回实际 HEX 的 `error`；下一次 IN5 提前开始时先将上一窗口结算为空
  - 同一窗口识别到两张不同匹配 RFID，或 `IN5` 持续时间达到动态正常值的 `180%`，均判定为双卡
- 入库模式下，允许状态最长等待 `door_auth_wait_ms`（默认 `2000ms`）；`error/double` 进入禁止状态，O1 执行方式见上方模式说明。
- 出库模式下，目标 RFID 的 `ack:"ok"` 保存关闭决定；`error/double`、空窗口和非目标卡保存打开决定，统一等待 IN1 新触发执行。
- O1 同一 RFID 同时存在普通名单和过境名单时普通名单优先。仅命中过境名单时，`outbound` 保存关闭决定并回 `rfid_transit ack:"ok"`，`inbound` 保存禁止决定并回 `ack:"pass"`；两种模式都不删除过境数据。
- 出库窗口若包含过境 RFID 并判定双卡，按安全保护保存关闭决定并回 `rfid_transit ack:"double"`，防止新入库衣物误入当前出库缓存线。
- O2 固件不检查 IN5 单卡/双卡；匹配成功立即返回 `ack:"ok"` 并删除对应 RFID，匹配失败返回 `ack:"error"` 且不删除，不返回 `ack:"double"`。
- O2 删除后若 `rfid_count == 0`，当前 O2 脉冲在主循环下一轮取消，后续 IN4 不能再次启动 O2。
- O1 固件中 `IN2` 用作满位传感器；O2 固件仍只采集并上报 IN2，不改变 O2 行为。
- 刷卡不匹配或尚未设置匹配值时：
  - 返回 `ack:"error"`
- O1 入库已确认满位时，普通名单中的在途单卡仍返回 `ack:"ok"` 并按 IN1 正常进入；`ack:"line_full"` 不再由新版固件产生，`ack:"full"` 仍只表示 128 条普通名单上限。

## 当前网络协议

网络协议单独整理在：

```text
网络接口协议.md
```

已实现的核心协议如下。

### 下发匹配 RFID

主机下发：

```json
{"rfid":"000008E00401530F39DFBD1503"}
```

MCU 解析成功后：

```json
{"rfid":"000008E00401530F39DFBD1503","ack":"set"}
```

列表已满：

```json
{"rfid":"000008E00401530F39DFBD1503","ack":"full"}
```

清空列表：

```json
{"rfid":""}
```

返回：

```json
{"rfid":"","ack":"clear"}
```

删除指定 RFID：

```json
{"type":"rfid_delete","rfid":"000008E00401530F39DFBD1503"}
```

返回：

```json
{"rfid":"000008E00401530F39DFBD1503","ack":"delete"}
{"rfid":"000008E00401530F39DFBD1503","ack":"not_found"}
{"rfid":"","ack":"bad"}
```

### 刷卡回包

刷卡后，若 RFID 与 RAM 中保存列表匹配：

```json
{"rfid":"000008E00401530F39DFBD1503","ack":"ok"}
```

结算与门控说明：

```text
IN5 窗口内的匹配结果延迟到 IN5 连续松开 7ms 后结算
单卡返回 ack:ok；入库 RFID 等 IN1 执行后删除，出库 RFID 始终保留
入库：ack:ok 进入最长 2000ms 的允许状态；IN1 新触发稳定约 5ms 后打开 O1
入库：error/double 进入禁止状态，等待当前 IN1 释放后的下一次新触发再关闭 O1
出库：ack:ok 保存关闭决定；IN1 新触发稳定约 5ms 后关闭并保持，不删除 RFID
出库：error/double、非目标卡和空窗口保存打开决定；IN1 新触发稳定约 5ms 后打开并保持
double 相关 RFID 在两种模式下都保留在 chip_data
```

双卡回包示例：

```json
{"rfid":"第一张RFID","ack":"double"}
{"rfid":"第二张RFID","ack":"double"}
```

刷卡后，若不一致或尚未设置匹配值：

```json
{"rfid":"实际扫码HEX","ack":"error"}
```

### 设备心跳

设备每 `2000ms` 主动发送：

```json
{"type":"dev_hb","firmware_role":"o1","rfid_count":2,"transit_count":1,"door_mode":"inbound","full_sensor_enabled":1,"full_sensor":1,"full_sensor_raw":1,"full_sensor_active_ms":3500,"in5_normal_ms":80,"rfid_rx_errors":0,"network_rx_errors":0}
```

### 协议心跳

上位机发送：

```json
{"type":"ping"}
```

MCU 回复：

```json
{"type":"pong","firmware_role":"o1","rfid_count":2,"transit_count":1,"door_mode":"inbound","full_sensor_enabled":1,"full_sensor":1,"full_sensor_raw":1,"full_sensor_active_ms":3500,"inputs":[0,1,0,0,0,0],"outputs":[0,0,0,0,0,0]}
```

说明：

- `inputs` 当前为 6 路，顺序为 `IN1` 到 `IN6`
- `outputs` 当前为 6 路，顺序为 `OUT1` 到 `OUT6`
- `door_mode` 为当前 O1 业务模式，取值 `inbound` 或 `outbound`
- `transit_count` 为 O1 独立过境名单数量，O2 回包不包含该字段
- 输入为低电平触发，数组中 `1` 表示触发，`0` 表示未触发
- 输出数组中 `1` 表示当前 GPIO 输出为高，`0` 表示低

### 当前解析器接受

RFID 下发可接受：

```text
{"rfid":"xxxxx"}
{rfid:"xxxxx"}
```

RFID 字符串按 HEX 字符解析，会统一转大写。

`ping` 当前按文本中出现 `ping` 识别，推荐上位机固定发送标准 JSON：

```json
{"type":"ping"}
```

### 运行配置接口

当前运行配置通过 `config_set` 修改 RAM 并立即生效；需要断电保存时，再手动发送 `config_save` 写入片内 Flash。复位或重新上电时，MCU 会优先加载已保存且校验通过的 Flash 配置；若未保存或校验失败，则恢复固件默认值。

查询：

```json
{"type":"config_get"}
```

返回：

```json
{"type":"config","firmware_role":"o1","door_auth_wait_ms":2000,"door_open_max_ms":800,"device_heartbeat_ms":2000,"rfid_pending_blink_ms":280,"full_sensor_enabled":1,"full_detect_hold_ms":3500,"full_release_hold_ms":1000}
```

下发全部或部分字段：

```json
{"type":"config_set","door_auth_wait_ms":2000,"door_open_max_ms":800,"device_heartbeat_ms":2000,"rfid_pending_blink_ms":280,"full_sensor_enabled":1,"full_detect_hold_ms":3500,"full_release_hold_ms":1000}
```

```json
{"type":"config_set","door_open_max_ms":1000}
```

成功返回当前完整配置：

```json
{"type":"config","firmware_role":"o1","ack":"set","door_auth_wait_ms":2000,"door_open_max_ms":1000,"device_heartbeat_ms":2000,"rfid_pending_blink_ms":280,"full_sensor_enabled":1,"full_detect_hold_ms":3500,"full_release_hold_ms":1000}
```

非法值返回：

```json
{"type":"config","firmware_role":"o1","ack":"bad","field":"door_open_max_ms","door_auth_wait_ms":2000,"door_open_max_ms":800,"device_heartbeat_ms":2000,"rfid_pending_blink_ms":280,"full_sensor_enabled":1,"full_detect_hold_ms":3500,"full_release_hold_ms":1000}
```

手动保存当前 RAM 配置到 Flash：

```json
{"type":"config_save"}
```

保存成功返回：

```json
{"type":"config","firmware_role":"o1","ack":"save","door_auth_wait_ms":2000,"door_open_max_ms":1000,"device_heartbeat_ms":2000,"rfid_pending_blink_ms":280,"full_sensor_enabled":1,"full_detect_hold_ms":3500,"full_release_hold_ms":1000}
```

保存失败返回：

```json
{"type":"config","firmware_role":"o1","ack":"save_bad","door_auth_wait_ms":2000,"door_open_max_ms":1000,"device_heartbeat_ms":2000,"rfid_pending_blink_ms":280,"full_sensor_enabled":1,"full_detect_hold_ms":3500,"full_release_hold_ms":1000}
```

软件重启：

```json
{"type":"reboot"}
```

MCU 回复后执行软件复位：

```json
{"type":"reboot","ack":"ok"}
```

注意：若只发送 `config_set` 后直接 `reboot`，未 `config_save` 的 RAM 配置会丢失。

字段范围：

```text
door_auth_wait_ms       500 ~ 10000
door_open_max_ms        100 ~ 5000
device_heartbeat_ms     500 ~ 10000
rfid_pending_blink_ms   100 ~ 2000
full_sensor_enabled     0 或 1（仅 O1，默认 1）
full_detect_hold_ms     100 ~ 60000（仅 O1，默认 3500）
full_release_hold_ms    100 ~ 60000（仅 O1，默认 1000）
```

O1 旧 V1 Flash 配置加载时保留原四个字段，新增满位字段使用默认 `1/3500/1000`；下一次 `config_save` 写为 V2。已有 V2 Flash 配置仍优先于固件默认值。`full_sensor_enabled` 从 `1` 改为 `0` 会清除满位确认和计时；EXIT_LOOP 必须显式设置为 `0` 并保存。

注意：`door_open_max_ms` 和 `rfid_pending_blink_ms` 均为历史兼容字段，当前固件保留查询、下发和 Flash 保存，但不再控制 O1/O2。O1 使用固定 `3000ms` 空闲关闭和 `30000ms` 绝对保护，O2 由 `IN4` 触发固定 `300ms` 单次脉冲。

## 已验证输出映射

通过旧 `GD32F303_400ms.hex` 反推，并已用板上输出 LED 验证 6 路会依次点亮。

```text
OUT1 / O1 -> PE2
OUT2 / O2 -> PE3
OUT3 / O3 -> PE4
OUT4      -> PE5
OUT5      -> PE6
OUT6      -> PC15
```

注意：第 6 路不是 `PE7`，旧固件中明确更像是 `PC15`，实测 6 路输出自检也能依次点亮。

O6 已作为提供给 PLC 的持续电平状态输出：O2 固件跟随 RFID 队列；O1 入库始终跟随普通 RFID 队列，确认满位不直接改变 O6，已有名单排空后自然关闭；O1 出库模式持续高电平，直到上位机下发 `mode_set inbound`。

## 已验证输入触发方式

输入端子丝印：

```text
24V
G
IN1
IN2
IN3
IN4
IN5
IN6
IN7
IN8
```

实测：

```text
G 短接 IN1，IN1 指示灯会亮
```

结论：

```text
输入为低电平触发
INx 接 G 时触发
```

不要短接 `24V` 和 `G`。

## 当前输入映射假设

最初从旧 hex 反推到 `PD8~PD13` 是输入候选脚。实测 `G-IN1` 触发时，原始顺序会让 `OUT6` 亮，因此输入顺序已反过来。

当前代码使用：

```text
IN1 -> PD13
IN2 -> PD12
IN3 -> PD11
IN4 -> PD10
IN5 -> PD9
IN6 -> PD8
```

注意：

- 当前已取消 `INx -> OUTx` 的测试触发，所以输入输出不再自动对应点亮。
- `IN1` 用作 O1 决定执行信号，接 G 后连续稳定约 `5ms` 才有效：入库执行允许/禁止决定，出库执行目标关闭或失败放行打开决定。
- `IN2` 在 O1 固件中用作满位检测，仍通过统一低电平有效接口读取并保留 `pong.inputs[1]` 上报；O2 固件不使用该联锁。
- `IN3` 用作 `O2` 分离气缸暂停信号，低电平触发时立即关闭 `O2` 并锁存暂停，连续释放约 `30ms` 后允许后续 `IN4` 再次触发。
- `IN4` 用作 `O2` 分离气缸动作触发信号，低电平有效，只响应未触发到触发的边沿；当 `chip_data_count > 0` 且 `IN3` 未暂停时，触发一次 `O2` 输出 `300ms` 后关闭。
- `IN5` 只在 O1 固件中用作 RFID 单卡/双卡结算窗口，低电平触发开始窗口，连续松开 `7ms` 后结算；不足 `7ms` 又触发会继续合并到同一窗口。默认动态正常值为 `80ms`。
- O2 固件不使用 IN5 结算；匹配 RFID 完整成帧后立即回 `ack:"ok"` 并删除对应数据，队列清空后 O2 随主循环下一轮关闭。
- 同一窗口识别到两张不同匹配 RFID，或 `IN5` 持续时间达到动态正常值的 `180%`，均判定为双卡。
- 双卡时芯片数据不删除，并逐张返回 `ack:"double"`；普通入库进入禁止状态，普通出库保持失败放行。出库窗口只要包含过境名单匹配，则按安全保护保存关闭决定。窗口结束后保留 `200ms` double 状态接收稍晚完成的 RFID 帧。
- `IN5` 普通窗口结束时若完全没有完成 RFID 帧，额外等待 `200ms`；超时仍无完整帧才返回空 RFID 的 `ack:"error"`，入库保存禁止决定，出库保存打开决定。
- 空包等待期间收到匹配帧按单卡结算；收到不匹配帧只回实际 HEX 的 `error`，不再补发空错误；下一次 IN5 提前开始时先将上一窗口结算为空。
- 单卡时返回 `ack:"ok"` 并保存待执行 RFID；入库在 IN1 有效执行时删除，出库只执行关闭且不删除。
- 没有伴随 `IN5` 窗口的匹配 RFID 立即返回 `ack:"ok"` 并交给当前模式处理；入库等待 IN1 后删除，出库始终保留。
- 入库模式中最新 RFID 结果覆盖旧结果；被 `error`/`double` 覆盖或等待超时的正确 RFID 不删除。
- 如果 `IN1` 触发后无法打开 `O1`，优先怀疑 `IN1` 实际 MCU 脚位不是当前代码中的 `PD13`，建议临时加诊断灯确认 MCU 是否读到该输入。
- 如果 `IN3` 触发后无法暂停 `O2`，优先怀疑 `IN3` 实际 MCU 脚位不是当前代码中的 `PD11`，建议临时加诊断灯确认 MCU 是否读到该输入。
- 如果 `IN4` 触发后无法启动 `O2`，优先确认当前是否仍有待匹配 RFID，再怀疑 `IN4` 实际 MCU 脚位不是当前代码中的 `PD10`，建议临时加诊断灯确认 MCU 是否读到该输入。
- O1 固件如果双卡未返回 `ack:"double"`，优先检查 `IN5` 实际触发时长、`dev_hb` 中的 `in5_normal_ms`，以及两张 RFID 是否在同一检测窗口完成成帧；O2 固件不返回 `double`。

## NPN/PNP 传感器接线结论

当前板子输入为低电平触发，优先使用 NPN 常开型 24V 三线传感器。

NPN 三线常见接法：

```text
棕色 Brown -> 板上 24V
蓝色 Blue  -> 板上 G
黑色 Black -> 板上 IN1 / IN2 / IN3...
```

PNP 传感器不建议直接接 INx，因为 PNP 触发时输出 +24V，而本板输入需要被拉到 G 才触发。若必须使用 PNP，建议用继电器或光耦转换：

```text
PNP 棕色 -> 24V
PNP 蓝色 -> G
PNP 黑色 -> 继电器线圈 +
继电器线圈 - -> G

继电器 COM -> G
继电器 NO  -> INx
```

## RFID 调试结论

RFID 读卡器：`CK156_RFID_V3.2`

接线：

```text
RFID +5V -> 板上 5V
RFID G   -> 板上 G
RFID TX  -> MCU RX
RFID RX  -> 暂未使用
```

当前代码配置：

```text
RFID UART -> USART0 RX / PA10
baudrate  -> 9600
format    -> 8N1
```

已验证现象：

- RFID 扫码器会输出原始字节，不是 STX/ETX 文本帧。
- 早期调试收到过：

```text
RFIDRAW=00
RFIDRAW=E0
RFIDRAW=0F
RFIDRAW=99
CARD=2000E00F99
```

当前处理方式：

- RFID 使用 USART0 接收中断和 `64` 字节环形缓冲，不再依赖主循环直接读硬件寄存器。
- 过滤起始 `0x20` 后固定收满 `13` 字节立即成帧；`30ms` 空闲只作为残帧丢弃和错误重新同步时间。
- USART0 溢出、帧错误、噪声、环形缓冲溢出和不完整帧都累计到 `dev_hb.rfid_rx_errors`，错误帧不参与名单匹配和 O1/O2 动作。
- 起始 `0x20` 会被过滤。
- 扫到的字节转换为大写 HEX 字符串后与 `chip_data` 中保存的 RFID 列表比较。

## 网口 / EBT3001 调试结论

网口相关硬件：

- RJ45 座：`HanRun HR911105A`
- U20 丝印：`EBYTE EBT3001 8M 10041A`
- 用户确认 U20 是亿佰特网络模块相关芯片/模块。

不需要亿佰特 MCU 库。当前做法是把 EBT3001 当作串口转网口透明传输模块使用：

```text
网络调试助手 <-> EBT3001 <-> UART <-> GD32F303
```

已验证现象：

- 网络调试助手能收到 MCU 上报的 `NETTEST`，说明 MCU 到网口上行链路可用。
- 早期调试中发送 JSON 到板子时，曾通过 `O2` 诊断闪烁确认网口下发到 MCU 的硬件链路已通。
- 曾经收到回显：

```json
{"rx":"{d0F","ack":"bad"}
{"ch":"1","rx":"{050","ack":"bad"}
```

判断：

- 不是 RFID 扫码器存储问题，匹配数据保存在单片机 RAM。
- 早期 `O2` 诊断闪烁曾说明下发字节已进入 MCU；当前 `O2` 已改为分离气缸动作输出，不再用于网口 RX 诊断。
- `{050` 这类片段更像 UART 轮询太慢导致 115200 下丢字节，已将串口轮询改为主循环每圈执行。

当前网口 UART 配置：

```text
baudrate -> 115200
format   -> 8N1
```

2026-07-14 经 5 次单通道探测回包实测，已确认 EBT3001 使用：

```text
USART1 TX/RX -> PA2 / PA3
```

注意：

- 当前只初始化、监听和发送 `USART1 PA2/PA3`，其余 3 路候选 UART 已移除。
- 心跳、RFID ACK、刷卡回包均只从 `USART1` 发送，不再进行 4 路广播。
- 发送已改为 `512` 字节队列 + USART1 TBE 中断，心跳、RFID ACK 和刷卡回包只入队，不再阻塞主循环等待 `7~8ms`。
- 接收已改为 `256` 字节环形缓冲 + USART1 RBNE/ERR 中断；中断只收字节和累计错误，主循环按 `{...}` / 换行规则解析完整命令。
- USART1 溢出、帧错误、噪声和接收环形缓冲溢出累计到 `dev_hb.network_rx_errors`；错误后丢弃当前残帧并等待下一条以 `{` 开始的命令重新同步。
- MCU 上行报文均以 `\r\n` 结束。TCP 接收端必须累积缓存并按 `\r\n` 分帧，不能把单次 `read()` 当作一条完整 JSON；同一次读取也可能包含多条粘连报文。
- 临时排查物理链路干扰时仍可把 `device_heartbeat_ms` 调到 `5000ms` 或 `10000ms`，但心跳发送本身已不再阻塞 RFID 处理。

## 当前诊断灯含义

```text
O1 入库 -> 默认关闭；目标 RFID 后等待 IN1 新触发稳定约 5ms 开门并删除 RFID；error/double 进入禁止状态
O1 出库 -> 默认打开；RFID结果只保存决定，IN1新触发稳定约5ms后执行：目标关闭，失败打开；执行后保持且不删除RFID
O6（O1 入库）-> 始终跟随 chip_data_count；确认满位不直接改变 O6，已有名单排空后自然关闭
O6（O1 出库）-> 持续打开，直到 mode_set 切回 inbound；切回时普通队列清零，过境名单保留，O6 下一轮关闭
O2 -> chip_data_count > 0 且 IN3 未暂停时，IN4 触发后输出 300ms 驱动分离气缸
O6（O2 固件）-> chip_data_count > 0 时持续打开，队列为空时关闭
```

注意：

- 旧文档中提到的 `O1 -> RFID RX 诊断短亮`、`O3 -> JSON 解析成功亮 1s`、`OUT6 -> 匹配失败亮 800ms` 已不是当前 `src\main.c` 行为。
- 当前 `O2` 动作由 `chip_data_count > 0`、`IN3` 暂停状态和 `IN4` 触发边沿共同控制，不再表示网络 UART 收到任意下发字节。
- O1 固件中的 `O6 / PC15`：入库始终跟随普通 `chip_data_count`，不受 `transit_count` 影响；确认满位不直接改变 O6，已有名单排空后自然关闭；出库持续高电平。
- O2 固件中的 `O6 / PC15` 由 `chip_data_count` 电平控制，不受 IN3 暂停影响；队列非空持续高，队列为空低。
- `IN3` 触发时 `O2` 立即关闭并锁存暂停，同时取消正在进行的 `O2` 脉冲；`IN3` 连续释放约 `30ms` 后，才允许后续 `IN4` 再次触发。
- 单卡 RFID 结算成功时暂不删除；入库仅在 IN1 执行动作时删除，出库任何 IN1 动作都不删除；双卡相关 RFID 均保留。
- 入库模式下，正确 RFID 和 IN1 保持会刷新 O1 活动时间；error/double 不打断当前 IN1，在其释放后的下一次新触发时关闭 O1。
- 出库模式下，匹配普通目标或过境目标保存关闭决定，普通失败结果保存打开决定；IN1 新触发执行并保持结果，IN1 释放不动作，RFID 始终保留。

## 当前未确认事项

- 板子丝印是 8 路输入/输出，但旧固件与当前已验证结果主要覆盖 6 路。
- `IN7`、`IN8` 的 MCU GPIO 尚未确认。
- `OUT7`、`OUT8` 的 MCU GPIO 尚未确认。
- USART0 RFID 中断接收和 USART1 网络中断收发已通过 O1/O2 编译，但仍需现场执行“心跳/名单/清表/mode_set 连续下发同时刷卡”压力测试，确认 `rfid_rx_errors`、`network_rx_errors` 保持不变。
- `IN1 -> PD13` / `IN2 -> PD12` 虽是当前代码假设，但若实测门控状态机无法按预期开关 `O1`，需要重新确认输入映射。
- `pong` 当前只返回已映射的 6 路输入和 6 路输出状态，不包含未确认的第 7、8 路。

## 安全注意

- 不要做全 GPIO 盲扫，板上有 24V 输出、继电器/驱动、网络、RFID 等外设。
- 输出测试应一次只驱动一个已知候选脚，持续时间控制在几百毫秒。
- 输入测试优先从端子侧用 `G` 短接 `INx`，不要直接碰 MCU 小脚。
- 不要短接输入端子的 `24V` 和 `G`。

## 关键代码位置

- `src\main.c`
  - 固件入口、初始化顺序和主循环调度
  - 当前每圈执行 `network_uart_poll(now_ms)` 和 `rfid_uart_poll(now_ms)`
- `src\abnormal\abnormal_control.c` / `src\abnormal\abnormal_control.h`
  - `IN5` RFID 结算窗口状态机，输入索引 `4`，对应当前映射 `PD9`
  - 触发边沿调用 `rfid_detection_window_start()`；连续松开 `7ms` 后才调用 `rfid_detection_window_end()`，短于 `7ms` 的缝隙合并为同一窗口
  - 时长统计截止到首次松开时刻，不把额外 `7ms` 释放确认时间计入 `in5_normal_ms`
  - 默认正常触发时间 `80ms`；低于动态正常值 `180%` 的有效样本更新 `in5_normal_ms`
  - 达到或超过 `180%` 时判定双卡；动态值只在 RAM 中保存，复位后恢复 `80ms`
- `src\config\app_config.h`
  - `RFID_TEXT_MAX_LEN`：RFID 文本最大长度，当前 `32`
  - `BOARD_IO_INPUT_CHANNEL_COUNT` / `BOARD_IO_OUTPUT_CHANNEL_COUNT`：当前已映射输入/输出数量，均为 `6`
- `src\config\runtime_config.c` / `src\config\runtime_config.h`
  - 保存 4 个上位机可下发的运行配置
  - 上电先使用默认值，再尝试从 Flash 最后 `2KB` 配置页 `0x0807F800` 加载已保存配置
  - Flash 配置带 `magic`、`version`、`checksum` 和范围校验，校验失败则保持默认值
  - `runtime_config_save()`：手动擦写配置页并保存当前 RAM 配置
  - `door_auth_wait_ms`：默认 `2000ms`，范围 `500~10000`
  - `door_open_max_ms`：历史兼容字段，默认 `800ms`，范围 `100~5000`，当前不再控制 O1
  - `device_heartbeat_ms`：默认 `2000ms`，范围 `500~10000`
  - `rfid_pending_blink_ms`：历史兼容字段，默认 `280ms`，范围 `100~2000`，当前不再控制 `O2`
  - O1 新增 `full_sensor_enabled`、`full_detect_hold_ms`、`full_release_hold_ms`；默认 `1/3500/1000`，两个保持时间范围 `100~60000ms`
  - O1 Flash 配置版本为 V2，可兼容读取 V1 并为新字段补安全默认值；O2 仍保持原 V1 配置行为
- `src\full\full_sensor.c` / `src\full\full_sensor.h`
  - O1 IN2 满位确认状态机；主循环非阻塞处理连续触发/释放、毫秒回绕、状态变化主动上报
  - 模式切换不清状态；禁用时清除状态；`full_sensor_active_ms` 表示 IN2 当前连续有效时间
- `src\board\board_io.c` / `src\board\board_io.h`
  - O1 固件中 O6 为 PLC 持续电平依据：入库只跟随普通 RFID 队列，出库模式常开，`mode_set inbound` 从出库切回入库时普通队列清零且 O6 在下一轮关闭；过境名单不参与 O6
  - O2 待匹配数据分离气缸动作由 `IN4` 触发，固定输出 `300ms`
  - O2 受 `IN3` 暂停锁存保护：`IN3` 触发立即关闭并取消当前脉冲，连续释放 `30ms` 后允许再次触发
  - O2 固件中 O6 由 RFID 队列持续电平控制：非空打开、为空关闭；IN3 不影响 O6
  - `output_channels`：输出映射表
  - `input_channels`：输入映射表
  - `board_io_output_process()`：角色专用 O6 持续电平、O2 分离气缸 IN4 触发/IN3 暂停及 O3~O5 通用短脉冲处理；O1 由门控状态机独占控制
  - `board_io_output_self_test_process()`：保留的 6 路输出自检流程，默认不执行
- `src\door\door_control.c` / `src\door\door_control.h`
  - `door_control_set_mode()`：切换 `inbound` / `outbound`，立即设置对应默认 O1 状态；真实的 `outbound -> inbound` 转换只清空普通 RFID 队列
  - `door_control_allow()`：入库保存允许 RFID；出库保存待执行关闭决定，不立即动作
  - `door_control_deny()`：入库保存禁止状态；出库保存待执行打开决定，不立即动作
  - `door_control_process()`：入库执行允许/禁止、`3000ms` 空闲关闭和 `30000ms` 强制关闭
  - `door_control_process_outbound()`：IN1 新触发执行并保持最新决定；目标关闭，失败或无新结果打开，出库不删除 RFID
- `src\chip\chip_store.c` / `src\chip\chip_store.h`
  - `CHIP_STORE_MAX_COUNT`：RFID RAM 列表容量，当前 `128`
  - `chip_data` / `chip_data_count`：单片机 RAM 中保存的 RFID 列表
  - `chip_store_add()` / `chip_store_find()` / `chip_store_remove_at()` / `chip_store_clear()`：RFID 列表操作
- `src\chip\transit_store.c` / `src\chip\transit_store.h`
  - O1 独立过境名单，容量 `128`，提供新增、查找、指定删除、整表清空和计数；O2 编译角色下不分配名单存储并返回不支持
- `src\protocol\protocol.c` / `src\protocol\protocol.h`
  - `protocol_parse_rfid_value()`：解析网络下发 `rfid`
  - `protocol_parse_ping_command()`：识别 `ping`
  - `protocol_parse_text_value()`：解析 `mode_set` 的 `door_mode` 文本值
  - `protocol_bytes_to_hex_text()`：RFID 原始字节转大写 HEX 文本
- `src\network\network.c` / `src\network\network.h`
  - 设备主动心跳周期来自运行配置 `device_heartbeat_ms`，默认 `2000ms`
  - `NETWORK_TX_MAX_LEN`：单报文发送缓冲，当前 `320`；发送长度使用 `uint16_t`
  - `NETWORK_TX_BUFFER_SIZE`：USART1 异步发送队列，当前 `512`
  - `NETWORK_RX_BUFFER_SIZE`：USART1 中断接收环形缓冲，当前 `256`
  - `NETWORK_RX_MAX_LEN`：单命令接收缓冲，当前 `224`
  - `network_uart_channels`：已确认的 EBT3001 网口 UART 表，当前仅 `USART1 PA2/PA3`
  - `network_command_feed()`：网口下发字节成帧
  - `network_command_process()`：解析普通 `rfid`、`rfid_transit_set/delete/clear`、`ping`、配置、模式和重启命令
  - `network_uart_irq_handler()`：同时处理 USART1 RBNE/ERR 接收和 TBE 发送，只搬运字节、不解析 JSON
  - `network_send_device_heartbeat()`：发送 `dev_hb`；O1 额外包含 `transit_count` 和 `door_mode`
  - `network_send_pong()`：发送协议心跳回复
  - `network_send_config()`：发送当前运行配置
  - `network_send_ack()`：发送 RFID ACK 回包
  - `reboot` 会先发送 `{"type":"reboot","ack":"ok"}`，等待 `USART1` 发送完成后调用 `NVIC_SystemReset()`
- `src\rfid\rfid.c` / `src\rfid\rfid.h`
  - `RFID_PACKET_RAW_LEN`：过滤起始 `0x20` 后的固定原始帧长，当前 `13`
  - `RFID_PACKET_IDLE_MS`：残帧丢弃和串口错误后重新同步时间，当前 `30ms`
  - `rfid_uart_irq_handler()`：USART0 接收中断，只收字节并统计溢出/帧/噪声错误
  - `rfid_packet_process()`：收满 `13` 字节后立即 HEX 转换和角色专用匹配处理；O2 匹配成功立即删除对应数据
  - `rfid_detection_window_start()` / `rfid_detection_window_end()`：只在 O1 固件中执行；普通名单优先，过境匹配使用独立 ACK，双卡保留数据，普通空窗口延迟 `200ms` 后确认
  - 出库模式下，普通非目标、普通 double 和空窗口调用 `door_control_deny()` 保存打开决定；命中过境名单（含双卡）则保存关闭决定，避免误入当前缓存线
  - 双卡窗口结束后保留 `200ms` double 状态，接收稍晚完成的 RFID 帧
  - 普通空窗口结束后保留独立 `200ms` 等待；迟到匹配帧按单卡结算，迟到不匹配帧只回实际 HEX 的 `error`
  - O2 固件忽略 IN5/double，匹配成功回 `ok` 并调用 `chip_store_remove_at()`；队列为空后 O2 在主循环下一轮关闭
  - `rfid_uart_poll()`：主循环消费 USART0 环形缓冲、立即处理满帧并清理超时残帧
- `src\systick.c`
  - `systick_millis()`：毫秒计时
- `scripts\build.ps1`
  - 工具链路径、编译参数、hex/bin 生成逻辑

## 推荐下一步

1. 烧录最新 `build\gd32f303test-o1.hex
build\gd32f303test-o2.hex`。
2. 观察网络调试助手是否每 `2000ms` 收到：

```json
{"type":"dev_hb","rfid_count":0,"door_mode":"inbound","in5_normal_ms":80,"rfid_rx_errors":0,"network_rx_errors":0}
```

3. 网络调试助手发送：

```json
{"type":"ping"}
```

4. 确认是否收到类似：

```json
{"type":"pong","rfid_count":0,"door_mode":"inbound","inputs":[0,0,0,0,0,0],"outputs":[0,0,0,0,0,0]}
```

5. 网络调试助手发送配置查询：

```json
{"type":"config_get"}
```

6. 确认是否收到类似：

```json
{"type":"config","door_auth_wait_ms":2000,"door_open_max_ms":800,"device_heartbeat_ms":2000,"rfid_pending_blink_ms":280}
```

7. 若需要测试断电保存，先发送：

```json
{"type":"config_set","door_open_max_ms":1000}
```

再发送：

```json
{"type":"config_save"}
```

确认收到：

```json
{"type":"config","ack":"save","door_auth_wait_ms":2000,"door_open_max_ms":1000,"device_heartbeat_ms":2000,"rfid_pending_blink_ms":280}
```

8. 若需要测试软件重启，发送：

```json
{"type":"reboot"}
```

确认收到 `{"type":"reboot","ack":"ok"}` 后设备会复位，随后应重新收到 `dev_hb`。

8.1 查询并切换 O1 模式：

```json
{"type":"mode_get"}
{"type":"mode_set","door_mode":"outbound"}
{"type":"mode_set","door_mode":"inbound"}
```

确认收到对应的 `ack:"get"` / `ack:"set"`，并确认 `dev_hb.door_mode` 同步变化。下面第 9~36 项为入库模式回归，开始前应保持 `door_mode="inbound"`。

9. 网络调试助手发送：

```json
{"rfid":"000008E00401530F39DFBD1503"}
```

10. 观察是否收到：

```json
{"rfid":"000008E00401530F39DFBD1503","ack":"set"}
```

11. 此时 `chip_data_count > 0`，不要触发 `IN4`，确认 `O2` 不会自动动作。
12. 触发一次 `IN4`，确认 `O2` 打开约 `300ms` 后关闭。
13. 保持 `IN4` 一直触发，确认 `O2` 不会重复启动；松开后再次触发，确认可再次启动一次 `300ms` 脉冲。
14. 按下 `IN3` 微动开关，确认 `O2` 立即关闭并保持暂停，且 `IN3` 触发期间 `IN4` 无法启动 `O2`。
15. 保持 `IN3` 触发并轻微抖动，确认 `O2` 不会误恢复。
16. 松开 `IN3`，确认连续释放约 `30ms` 后，如果仍有待匹配 RFID，后续 `IN4` 可再次触发 `O2`。
17. 在正常单卡 `IN5` 窗口内刷同一张卡，连续松开 `IN5` 超过 `7ms` 后确认是否返回：

```json
{"rfid":"000008E00401530F39DFBD1503","ack":"ok"}
```

18. 确认收到 `ack:ok` 后、IN1 尚未触发前 `rfid_count` 仍不变，O2 仍可由 IN4 触发。
19. 确认收到 `ack:ok` 后 `O1` 不会立即亮。
20. 在允许期内触发 `IN1` 并保持超过约 `5ms`，确认 `O1` 亮起、对应 RFID 删除且 `rfid_count` 减 1。
21. 默认配置下分别验证 IN2 连续触发 `3500ms` 确认和连续释放 `1000ms` 解除；FULL 期间普通名单单卡仍返回 `ok` 并正常执行 O1，O6 继续跟随普通名单数量。
22. O1 打开后释放 IN1 且不再识别正确 RFID，确认约 `3000ms` 后关闭；持续保持 IN1 时确认达到 `30000ms` 后强制关闭。
23. 正常单卡窗口识别一张匹配 RFID，确认只回一次 `ack:"ok"`，等待 IN1 执行时才删除。
24. 双卡时只识别到一张匹配 RFID，确认该张回 `ack:"double"`、不删除且不授权。
25. 双卡时识别到两张匹配 RFID，确认两张分别回 `ack:"double"`、两张均不删除且不授权。
26. `IN5` 未达到 `180%`，但同一窗口识别到两张不同匹配 RFID，确认仍按双卡处理。
27. 同一窗口重复读取同一 RFID，确认只计算一次并只回一条 ACK。
27.1 制造小于 `7ms` 的 IN5 松开缝隙后重新触发，确认不会提前结算，而是继续作为同一窗口判断。
28. 双卡窗口结束后 `200ms` 内完成第二张 RFID 帧，确认第二张仍回 `ack:"double"` 且不删除。
29. 不匹配 RFID 保持返回 `ack:"error"`。
29.1 `IN5` 普通窗口内完全没有收到完整 RFID 帧，确认窗口结束后约 `200ms` 才返回 `{"rfid":"","ack":"error"}`，且后续 IN1 不会打开 O1。
29.2 在空包等待 `200ms` 内完成一帧匹配 RFID，确认只返回该 RFID 的 `ack:"ok"`，不返回空错误。
29.3 在空包等待 `200ms` 内完成一帧不匹配 RFID，确认只返回实际 HEX 的 `ack:"error"`，不再补发空错误。
29.4 空包等待期间触发下一次 IN5，确认上一窗口先返回空 RFID 的 `ack:"error"`，新窗口独立开始。
30. 未伴随 `IN5` 窗口的匹配 RFID，确认立即返回 `ack:"ok"`；入库等待 IN1 执行后删除，出库执行后仍保留。
31. 正确 RFID 后超过 `door_auth_wait_ms` 未触发 IN1，确认允许状态取消、RFID 保留。
32. 正确结果被后续 `error` 或 `double` 覆盖时，确认旧 RFID 保留且 O1 不立即关闭；等待当前 IN1 释放后，下一次 IN1 新触发稳定约 `5ms` 时关闭 O1。
33. 若 `IN1` 触发后无法打开 `O1`，优先加诊断确认 MCU 是否读到当前 `input_channels[0] = PD13`。
34. 若 `IN3` 触发后无法暂停 `O2`，优先加诊断确认 MCU 是否读到当前 `input_channels[2] = PD11`。
35. 若 `IN4` 触发后无法启动 `O2`，优先确认当前 `rfid_count > 0`，再加诊断确认 MCU 是否读到当前 `input_channels[3] = PD10`。
36. 若双卡判断异常，观察 `dev_hb` 中 `in5_normal_ms`，并确认 MCU 是否读到当前 `input_channels[4] = PD9`。
37. 确认心跳、`ping/pong`、`ack:set` 和刷卡 ACK 均能通过已锁定的 `USART1 PA2/PA3` 稳定收发；连续下发清表和 `mode_set` 不应再出现截断/漏字符。
38. 切到出库模式，确认 O1 默认打开；目标 RFID 单卡结算后 O1 不立即动作，IN1 新触发稳定约 `5ms` 后关闭并保持，RFID 数量不变。
39. 出库模式分别测试非目标卡、空 IN5 窗口和双卡，确认结果产生时 O1 不立即动作；下一次 IN1 新触发稳定约 `5ms` 后打开并保持，RFID 数量不变。
40. 出库模式确认 IN1 释放不改变 O1；没有新 RFID 结果时再次触发 IN1，确认按失败放行打开 O1。
41. 保持出库 RFID 队列非空并下发 `mode_set inbound`，确认 O1 关闭、`rfid_count` 清零且 O6 在下一轮关闭；入库模式重新装载 RFID 后重复下发 `inbound`，确认该队列不会被清空。
42. 心跳或名单下发期间连续刷卡，确认回包 RFID 始终为完整 `26` 位，且 `dev_hb.rfid_rx_errors`、`dev_hb.network_rx_errors` 保持不变。
