<div align="center">

# PeiPal Keyboard

**将手机端文本与按键序列通过 USB 键盘 / 鼠标输入到电脑的 ESP32 固件**

<a href="https://github.com/xinggue/PeiPal_Keyboard/releases"><img src="https://img.shields.io/github/v/release/xinggue/PeiPal_Keyboard?include_prereleases&color=76bad9" alt="release"></a>
<a href="https://github.com/xinggue/PeiPal_Keyboard/actions"><img src="https://img.shields.io/github/actions/workflow/status/xinggue/PeiPal_Keyboard/build_firmware.yml?color=76bad9" alt="build"></a>
<a href="https://github.com/xinggue/PeiPal_Keyboard/stargazers"><img src="https://img.shields.io/github/stars/xinggue/PeiPal_Keyboard?color=76bad9" alt="stars"></a>
<a href="./LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-blue.svg" alt="license"></a>

<br>

[官网](https://peipal.xinggue.com) ｜
[硬件文档](https://peipaldocs.xinggue.com/docs/hardware-diy) ｜
[下载固件（GitHub）](https://github.com/xinggue/PeiPal_Keyboard/releases) ｜
[下载固件（Gitee）](https://gitee.com/xinggue/PeiPal_Keyboard/releases) ｜
[烧录](#烧录) ｜
[指令速查](#指令速查) ｜
[自行编译](#自行编译)

</div>

---

[小培同学 PeiPal](https://github.com/xinggue/PeiPal_App) 的配套硬件固件。手机通过蓝牙（BLE Nordic UART）向开发板发送文本与控制指令，开发板以标准 USB HID 键盘 / 鼠标的身份向电脑逐字输入。目标电脑无需安装任何软件、无需联网，也不会出现 U 盘设备，内网环境可直接使用。

详细图文烧录教程与客户端配对调参见 [在线硬件文档](https://peipaldocs.xinggue.com/docs/hardware-diy)。

## 版本选择

本仓库使用统一固件工程 [`peipal_keyboard`](./peipal_keyboard)，按所选开发板自动适配芯片：

| 芯片 | 输出方式 | 接线与配置说明 |
|---|---|---|
| **ESP32-S3（推荐）** | 芯片原生 USB HID，直接模拟键盘 / 鼠标，**无需接线、无需外置芯片** | [`docs/esp32_s3.md`](./docs/esp32_s3.md) |
| ESP32-C3 | 需外接 CH9329 模块输出键盘 / 鼠标 | [`docs/esp32_c3.md`](./docs/esp32_c3.md) |

大多数场景直接选 **ESP32-S3**：一块开发板加一根支持数据传输的 Type-C 线即可。

## 主要特性

- **多编码 / 跨平台输入**：默认 Windows `Alt + 小键盘 GBK`，并可通过 `{CFG:input_mode=0..7}` 切换至 Windows Unicode 十进制（Word/富文本）、Windows Unicode 十六进制（`EnableHexNumpad`）、Linux/信创（`Ctrl+Shift+U`）、macOS Unicode（`Option+Hex`）、纯英文物理直键，以及 **Windows 微软拼音 V 模式 `vuc` / `vgb`**（彻底绕过新版微软输入法下 Alt 内码乱码）。
- **设备安全锁（可选）**：基于应用层 SHA-256 挑战-响应与电脑键盘 CapsLock 状态灯物理主权验证（首次开启连按 5 下 CapsLock），支持最多 8 台已注册设备无感自动解锁、关闭开关保留凭证、以及忘记密码时的 8 下 CapsLock / BOOT 长按 5 秒 / USB 串口 `UNLOCK_RESET` 物理重置。
- **键盘状态闭环自愈**：读取主机 USB LED 状态，自动保持 NumLock 开启、CapsLock 关闭。
- **异步收发与控制流**：支持功能键、修饰组合键、鼠标动作、`{DELAY:ms}` 延时、`{DONE:<id>}` 双发完成回执与 `{STOP}` 急停。
- **可调参数与持久化**：支持运行时通过 `{CFG:...}` 调整输入时序并保存至 NVS；默认蓝牙广播名为 `小培键盘_XXXXXX`（MAC 末 6 位），支持动态改名与恢复出厂。
- **可选 2D 扫码枪串口扩展**：支持串口接入扫码模块，具备 100ms 静默断帧、1.5s 防重扫去重以及 `<<SEQ:ID:M/N>>` 多包乱序重组。

## 烧录

下载预编译固件 `peipal_keyboard_esp32s3.ino.merged.bin`（ESP32-C3 用 `peipal_keyboard_esp32c3.ino.merged.bin`）（[Gitee 发行版](https://gitee.com/xinggue/PeiPal_Keyboard/releases) / [GitHub Releases](https://github.com/xinggue/PeiPal_Keyboard/releases)），无需解压。

> 合并固件已包含引导程序与分区表，只需烧录这一个文件，地址为 **`0x0`**。其余 `.bin` / `.elf` / `.map` 文件无需烧录。

### 进入下载模式

1. 按住开发板上的 `BOOT` 键不放。
2. 插入 USB 数据线（或按一下 `RST`）。
3. 松开 `BOOT`，电脑出现新的串口设备即可。

> 开发板若有两个 Type-C 口，烧录时优先插标有 `COM` / `UART` 的接口；烧录完成后日常使用需插标有 `USB` / `OTG` 的原生 USB 接口。

### 方式一：浏览器烧录（免装工具，推荐）

1. 使用 Chrome / Edge 打开 [Espressif esptool-js](https://espressif.github.io/esptool-js/)。
2. 点击 **Connect** 选择开发板串口。
3. Flash Address 填 **`0x0`**，选择 `peipal_keyboard_esp32s3.ino.merged.bin`，点击 **Program** 等待完成。
4. 按一下 `RST` 或重新插拔 USB。

### 方式二：乐鑫 Flash Download Tool（Windows）

1. 从[乐鑫官网](https://www.espressif.com.cn/zh-hans/support/download/other-tools)下载 **Flash Download Tools**。
2. 启动后选择 `ChipType: ESP32-S3`、`WorkMode: Develop`、`LoadMode: UART`。
3. 第一行选入 `peipal_keyboard_esp32s3.ino.merged.bin`，地址填 **`0x0`** 并勾选该行。
4. 下方参数：`SPI SPEED` `80MHz`、`SPI MODE` `DIO`、`COM` 选对应串口、`BAUD` `921600`（不稳定可降至 `460800`）。
5. 点击 **START**，显示 `FINISH` 后按 `RST` 或重插 USB。

### 方式三：esptool 命令行（Windows / macOS / Linux）

```bash
pip install esptool
esptool.py --chip esp32s3 --baud 921600 write_flash 0x0 peipal_keyboard_esp32s3.ino.merged.bin
```

若未能自动识别串口，附加 `--port /dev/cu.usbmodemXXXX`（macOS）或 `--port /dev/ttyACM0`（Linux）。

### 烧录后检查

- 插上电脑的原生 `USB` 口后，系统识别出新的标准 USB 键盘设备（免驱动）。
- 客户端扫描蓝牙可发现 `小培键盘_XXXXXX`。
- 串口监视器以 `115200` 波特率可查看启动与调试日志。

### 常见问题

| 现象 | 处理 |
|---|---|
| 连接失败 / 找不到串口 | 重新按住 `BOOT` 进入下载模式；更换支持数据传输的 USB 线 |
| 烧录成功但电脑无键盘设备 | 确认插在开发板的原生 `USB` 口，而不是 `COM` / `UART` 串口 |
| 烧录成功但无法启动 | 确认地址填的是 `0x0`，且未同时勾选 `bootloader.bin` 等其他文件 |
| 恢复出厂配置 | 重新烧录固件 `.bin`；单独重置名称或时序可发送 `{NAMERESET}` / `{CFGRESET}` |

## 指令速查

BLE 使用 Nordic UART Service：

| 通道 | UUID | 用途 |
|---|---|---|
| Service | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` | 主服务 |
| RX（写入） | `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` | 发送文本与控制指令 |
| TX（通知） | `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` | 回传完成回执与状态查询 |

发送的文本中普通字符直接输出，`{...}` 为控制指令（详见 [在线协议文档](https://peipaldocs.xinggue.com/docs/hardware-diy/protocol)）：

### 键盘与系统指令

| 类别 | 指令 |
|---|---|
| 功能键 | `{ENTER}` `{TAB}` `{ESC}` `{BS}` `{DEL}` `{INSERT}` `{SPACE}` `{UP}` `{DOWN}` `{LEFT}` `{RIGHT}` `{HOME}` `{END}` `{PGUP}` `{PGDN}` `{NUMLOCK}` `{F1}`~`{F12}` |
| 组合键 | `{CTRL+C}` `{ALT+F4}` `{SHIFT+INSERT}` `{WIN+R}` 等 |
| 延时 | `{DELAY:200}`（毫秒，上限 10000） |
| 完成回执 | `{DONE}` / `{DONE:<id>}`（完成后经 TX 连发两次 `DONE:<id>`） |
| 急停 | `{STOP}` / `{ABORT}`（清空队列并释放所有按键，回传 `STOPPED`） |
| 键盘状态 | `{NUM?}` 查询主机 NumLock / CapsLock 状态 |
| 设备名称 | `{NAME:新名称}`（UTF-8 ≤ 27 字节，重新上电生效） `{NAME?}` `{NAMERESET}` |
| 时序与编码 | `{CFG:key=val ...}`（含 `input_mode=0..7`） `{CFG?}` `{CFGSAVE}` `{CFGRESET}` |
| 设备安全锁 | `{AUTH?}` `{AUTH:SETUP_START:...}` `{AUTH:LOGIN:...}` `{AUTH:REG:...}` `{AUTH:ENABLE:...}` `{AUTH:DISABLE:...}` `{AUTH:LIST}` `{AUTH:DEL:...}` `{AUTH:PASSWD:...}` `{AUTH:WIPE:...}` `{AUTH:RESET_START}` `{AUTH:CANCEL}` |

### 鼠标指令

| 类别 | 指令 |
|---|---|
| 点击 | `{CLICK}` `{RCLICK}` `{MCLICK}` `{DBLCLICK}` |
| 按住 / 释放 | `{LDOWN}` `{LUP}` `{RDOWN}` `{RUP}` `{MDOWN}` `{MUP}` `{MOUSE_UP}` |
| 滚轮 | `{SCROLL:n}`（正数向上，负数向下） |
| 相对移动 | `{MOVE:dx,dy}` |
| 回到角落 | `{CORNER:TL}` `{CORNER:TR}` `{CORNER:BL}` `{CORNER:BR}`（`{RESET_MOUSE}` 等同左上角） |
| 坐标移动 / 点击 | `{MOVE_TO:x,y}` `{CLICK_AT:x,y}` `{RCLICK_AT:x,y}` `{DBLCLICK_AT:x,y}`（左上角基准） |
| 右上角基准点击 | `{CLICK_TR:dx,dy}` |

> 坐标类指令先将光标推至屏幕角落再执行相对移动。Windows 的「提高指针精确度」（鼠标加速）会影响定位精度，使用前请关闭并在目标电脑上实测校准。

## 自行编译

### Arduino IDE

1. 安装 ESP32 开发板支持包（`2.0.14+` 或 `3.x`），附加开发板管理器网址：
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. 直接双击打开 `peipal_keyboard/peipal_keyboard.ino`（**无需配置 Sketchbook，无需手动复制库，Windows / macOS / Linux / SMB 共享目录均可直接编译**）。
3. 工具菜单设置（按芯片二选一）：

   - **ESP32-S3**：
     | 项 | 值 |
     |---|---|
     | Board | `ESP32S3 Dev Module` |
     | USB Mode | `USB-OTG (TinyUSB)` |
     | USB CDC On Boot | `Enabled` |
     | Flash Size | `4MB` 或更大 |

   - **ESP32-C3**：
     | 项 | 值 |
     |---|---|
     | Board | `ESP32C3 Dev Module` |
     | USB CDC On Boot | `Enabled` |
     | Flash Size | `4MB` |

4. 点击上传。

### arduino-cli

```bash
arduino-cli core install esp32:esp32@3.3.12

# ESP32-S3
arduino-cli compile \
  --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default \
  peipal_keyboard/peipal_keyboard.ino \
  --output-dir build/esp32s3

# ESP32-C3
arduino-cli compile \
  --fqbn esp32:esp32:esp32c3:CDCOnBoot=cdc \
  peipal_keyboard/peipal_keyboard.ino \
  --output-dir build/esp32c3
```

### 目录结构

```text
keyboard/
├── peipal_keyboard/
│   ├── peipal_keyboard.ino     # 统一入口（按开发板自动切换 S3 / C3）
│   └── src/                    # 自动递归编译的模块化源码
│       ├── PeiPalCore.h / peipal_hal.h
│       ├── peipal_hal_s3.cpp   # ESP32-S3 原生 TinyUSB HAL
│       ├── peipal_hal_c3.cpp   # ESP32-C3 + CH9329 HAL
│       ├── peipal_config.*     # 时序、8 种编码模式、设备名与 NVS
│       ├── peipal_gbk.* / gbk_data.h
│       ├── peipal_hid_engine.* # 多编码(含微软拼音 vuc/vgb)、快捷键、鼠标与自愈
│       ├── peipal_auth.*       # SHA-256 安全锁与 CapsLock 物理认证
│       ├── peipal_qr.*         # 2D 扫码枪与 <<SEQ:ID:M/N>> 多包重组
│       └── peipal_ble.*        # BLE Nordic UART 服务与双源流控
└── docs/                       # ESP32-S3 / ESP32-C3 硬件接线与板级说明
```

产物位于 `build/esp32s3/`（或 `build/esp32c3/`），其中的 `peipal_keyboard.ino.merged.bin` 可直接按上文烧录。

### 自动构建

推送到 `main` 会触发 GitHub Actions 自动编译 ESP32-C3 与 ESP32-S3 固件并上传构建产物；推送 `v*` 标签时自动发布 Release。

## 相关项目

| 项目 | 说明 | 链接 |
|---|---|---|
| 官网 | 项目介绍与全平台下载入口 | [peipal.xinggue.com](https://peipal.xinggue.com) |
| 在线文档 | 使用指南、硬件烧录教程与协议参考 | [peipaldocs.xinggue.com](https://peipaldocs.xinggue.com) |
| PeiPal App | 全平台聊天式结构化文书工作台 | [GitHub](https://github.com/xinggue/PeiPal_App) / [Gitee](https://gitee.com/xinggue/peipal_app) |

## 开源协议

本项目基于 [Apache License 2.0](./LICENSE) 开源。
