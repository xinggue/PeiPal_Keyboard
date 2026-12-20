#pragma once

#include <Arduino.h>
// 显式声明依赖的 ESP32 板级核心库，确保 Arduino IDE / arduino-cli 自动纳入头文件路径
#include <BLEDevice.h>
#include <LittleFS.h>
#include <Preferences.h>

// ==============================================================================
// PeiPalCore 统一硬件抽象层 (HAL) 与生命周期入口
// ==============================================================================

struct PeiPalHal {
    const char *board_banner;      // 开机串口横幅说明
    int boot_reset_pin;            // 板载 BOOT 物理复位引脚 (C3: GPIO 9, S3: GPIO 0)
    HardwareSerial *qr_serial;     // 2D 扫码模块串口指针
    int qr_rx_pin;                 // 扫码模块 RX 引脚
    int qr_tx_pin;                 // 扫码模块 TX 引脚 (-1 表示悬空)
    uint32_t qr_baudrate;          // 扫码模块波特率 (115200)

    // 发送标准 8 字节 USB HID 键盘报告
    void (*send_key_report)(uint8_t mod, uint8_t k1, uint8_t k2, uint8_t k3,
                            uint8_t k4, uint8_t k5, uint8_t k6);

    // 更新鼠标按键状态并执行相对位移/滚轮 (btn: 0x01 L, 0x02 R, 0x04 M)
    void (*send_mouse_rel)(uint8_t btn, int8_t dx, int8_t dy, int8_t wheel);

    // 急停释放全部鼠标按键
    void (*release_all_mouse)();

    // 查询主机 USB HID 指示灯状态；返回 true 表示已收到有效状态
    bool (*read_host_leds)(bool &numlock_on, bool &capslock_on);

    // true: 异步事件型 LED (ESP32-S3 TinyUSB，允许等待首条 LED 报告)
    // false: 轮询型 LED (ESP32-C3 + CH9329，启动物理验证前需立即可读)
    bool async_host_led_events;

    // {NUM?} 无法读取 LED 时的提示文案
    const char *led_unavailable_msg;
};

// 初始化全部核心模块（GBK 字库、NVS 参数/设备名/安全锁、BLE 服务、扫码串口）
void peipal_core_setup(const PeiPalHal &hal);

// 主循环轮询入口（BOOT/串口兜底、CapsLock 物理验证、扫码聚合、打字消费引擎）
void peipal_core_loop();
