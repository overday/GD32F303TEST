# GD32F303TEST

基于 GD32F303 的裸机工业控制固件，使用 GD32F30x 官方固件库。工程按现场职责拆分为三套可独立构建、烧录和运行的固件。

## 固件角色

| 角色 | 固件文件 | 主要职责 |
|---|---|---|
| `o1` | `gd32f303test-o1.hex` | O1 入库/出库门控、RFID 单双卡结算、IN2 满位检测 |
| `o2` | `gd32f303test-o2.hex` | O2 分离气缸控制、RFID 队列消费、IN3 暂停和 IN4 触发 |
| `check` | `gd32f303test-check.hex` | RFID 与 IN5 辅助检测及异常事件上报，始终关闭全部输出 |

三套固件的网络协议均携带 `firmware_role`，取值分别为 `o1`、`o2` 和 `check`。

## 硬件与工具链

- MCU：GD32F303，当前按 `GD32F30X_HD` 构建
- 链接脚本：`gd32f303xE_flash.ld`
- 工具链：Arm GNU Toolchain（`arm-none-eabi-*`）
- 烧录器：PWLINK2 / PowerWriter
- RFID：USART0，9600 8N1
- 网络模块：USART1，115200 8N1

若实际芯片不是 xE 容量型号，请通过 `scripts/build.ps1` 的 `McuVariant` 参数或 `Makefile` 的 `MCU_VARIANT` 调整链接脚本。

## 构建

在 PowerShell 中构建全部角色：

```powershell
.\scripts\build.ps1 -FirmwareRole all
```

也可以单独构建：

```powershell
.\scripts\build.ps1 -FirmwareRole o1
.\scripts\build.ps1 -FirmwareRole o2
.\scripts\build.ps1 -FirmwareRole check
```

默认输出：

```text
build\gd32f303test-o1.elf
build\gd32f303test-o1.hex
build\gd32f303test-o1.bin
build\gd32f303test-o2.elf
build\gd32f303test-o2.hex
build\gd32f303test-o2.bin
build\gd32f303test-check.elf
build\gd32f303test-check.hex
build\gd32f303test-check.bin
```

也可在 VS Code 中执行默认构建任务。工程自带 `.vscode` 调试模板，OpenOCD 使用 `openocd/pwlink2_gd32f303.cfg`。

## 关键映射

```text
OUT1 / O1 -> PE2
OUT2 / O2 -> PE3
OUT3      -> PE4
OUT4      -> PE5
OUT5      -> PE6
OUT6      -> PC15

IN1 -> PD13
IN2 -> PD12
IN3 -> PD11
IN4 -> PD10
IN5 -> PD9
IN6 -> PD8
```

输入为低电平有效。现场接线时不要短接 `24V` 与 `G`，输出测试应一次只驱动一个已确认的 GPIO。

## 文档

- `AGENTS.md`：工程总览、硬件映射和交接记录
- `AGENTS-O1.md` / `AGENTS-O2.md` / `AGENTS-CHECK.md`：角色专用行为与验证清单
- `网络接口协议-O1.md` / `网络接口协议-O2.md` / `网络接口协议-CHECK.md`：角色专用网络协议
- `一键生成固件说明.md`：构建和固件生成说明

角色专用文档与总览中的历史描述冲突时，以对应角色专用文档为准。

## 第三方组件与许可

`GD32F30x_Firmware_Library_V3.0.3` 来自 GigaDevice，适用其目录内的 `SOFTWARE LICENSE AGREEMENT SLA-GD0001-version1.1.pdf`。本仓库未为项目自有代码另行声明开源许可证。
