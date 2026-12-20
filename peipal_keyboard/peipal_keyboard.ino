/**
 * ==============================================================================
 * PeiPal Keyboard 统一固件入口 (支持 ESP32-S3 原生 USB-HID & ESP32-C3 + CH9329)
 *
 * 零配置跨平台编译（Windows / macOS / Linux / SMB 共享目录均可直接打开编译）：
 *   1. 使用 Arduino IDE 直接打开本文件 (peipal_keyboard.ino)
 *   2. 在 [工具] -> [开发板] 选择对应芯片，无需修改 Sketchbook 或复制任何库：
 *      - ESP32-S3 (推荐):
 *          Board           : ESP32S3 Dev Module
 *          USB Mode        : USB-OTG (TinyUSB)
 *          USB CDC On Boot : Enabled
 *      - ESP32-C3 (外接 CH9329):
 *          Board           : ESP32C3 Dev Module
 *          USB CDC On Boot : Enabled
 *   3. 点击编译 / 上传即可自动按当前开发板链接对应硬件抽象层。
 *
 * 模块结构 (位于本目录 src/ 下，由 Arduino 自动递归编译)：
 *   - peipal_hal_s3.cpp / peipal_hal_c3.cpp : S3 TinyUSB 与 C3 CH9329 硬件适配层
 *   - peipal_config.*     : 时序/编码参数、设备名称与 NVS 持久化
 *   - peipal_gbk.*        : GBK 字库与特殊医疗/希腊符号表 (含 gbk_data.h)
 *   - peipal_hid_engine.* : 8 种多编码输入 (含微软拼音 vuc/vgb)、快捷键、鼠标与自愈
 *   - peipal_auth.*       : SHA-256 设备安全锁与 CapsLock 状态灯物理主权认证
 *   - peipal_qr.*         : 2D 扫码枪断帧、防重扫与 <<SEQ:ID:M/N>> 多包重组
 *   - peipal_ble.*        : BLE Nordic UART 服务与双源安全流控
 * ==============================================================================
 */

#include <Arduino.h>
// 显式声明依赖的 ESP32 板级核心库，确保 Arduino IDE 1.x/2.x 与 arduino-cli 自动检索头文件路径
#include <BLEDevice.h>
#include <LittleFS.h>
#include <Preferences.h>

#if defined(CONFIG_IDF_TARGET_ESP32S3)
#ifndef ARDUINO_USB_MODE
#error "未检测到 ESP32-S3 原生 USB 配置，请确认开发板已选择 ESP32S3 Dev Module！"
#elif ARDUINO_USB_MODE == 1
#error "请在 Arduino IDE [工具] -> [USB Mode] 中选择 [USB-OTG (TinyUSB)] 模式！"
#endif
#include <USB.h>
#include <USBHIDKeyboard.h>
#include <USBHIDMouse.h>
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
// ESP32-C3 + CH9329 串口模式，无需 TinyUSB 库
#else
#error "当前仅支持 ESP32-S3 与 ESP32-C3，请在 Arduino IDE [工具] -> [开发板] 中选择对应芯片！"
#endif

#include "src/PeiPalCore.h"
#include "src/peipal_hal.h"

void setup() {
    PeiPalHal hal = peipal_hal_setup_and_build();
    peipal_core_setup(hal);
}

void loop() {
    peipal_core_loop();
}
