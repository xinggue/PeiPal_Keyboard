#pragma once

#include <Arduino.h>

// ==============================================================================
// 输入编码模式常量 (通过 {CFG:input_mode=N} 与 NVS 持久化)
// ==============================================================================
#define INPUT_MODE_WIN_GBK          0  // Windows Alt + 小键盘十进制 GBK (默认)
#define INPUT_MODE_WIN_UNICODE_DEC  1  // Windows Alt + 小键盘十进制 Unicode (Word/WPS/RichEdit)
#define INPUT_MODE_WIN_UNICODE_HEX  2  // Windows Alt + 小键盘'+' + 4位十六进制 Unicode (EnableHexNumpad=1)
#define INPUT_MODE_LINUX_UNICODE    3  // Linux / 统信UOS / 麒麟 Ctrl+Shift+U + Hex + Space
#define INPUT_MODE_MACOS_UNICODE    4  // macOS Option + 4/8位 UTF-16 十六进制
#define INPUT_MODE_ASCII_ONLY       5  // 纯英文 / 标准物理 HID 键码
#define INPUT_MODE_WIN_MSPY_VUC     6  // Windows 微软拼音 V 模式 vuc (Unicode 十六进制，免 Alt 码)
#define INPUT_MODE_WIN_MSPY_VGB     7  // Windows 微软拼音 V 模式 vgb (GBK 十六进制，缺字自动回退 vuc)
#define INPUT_MODE_MAX              7

// BLE 配置常量
#define BLE_DEFAULT_DEVICE_PREFIX   "小培键盘"
#define BLE_NAME_MAX_BYTES          27 // 保证 ScanResponse <= 31 字节 (27 + 2B 头 = 29B)

#define SERVICE_UUID    "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define RX_CHAR_UUID    "6E400002-B5A3-F393-E0A9-E50E24DCCA9E" // App 写入
#define TX_CHAR_UUID    "6E400003-B5A3-F393-E0A9-E50E24DCCA9E" // 固件通知 App

// HID 修饰键位掩码
#define MOD_NONE    0x00
#define MOD_LCTRL   0x01
#define MOD_LSHIFT  0x02
#define MOD_LALT    0x04
#define MOD_LWIN    0x08
#define MOD_RCTRL   0x10
#define MOD_RSHIFT  0x20
#define MOD_RALT    0x40
#define MOD_RWIN    0x80

#define MOD_CTRL    MOD_LCTRL
#define MOD_SHIFT   MOD_LSHIFT
#define MOD_ALT     MOD_LALT
#define MOD_WIN     MOD_LWIN

// 延时与行为配置结构体
struct TimingConfig {
    float tap_press_ms;
    float tap_release_ms;
    float shift_press_ms;
    float shift_release_ms;
    float alt_hold_ms;
    float alt_digit_press;
    float alt_digit_release;
    float alt_release_ms;
    float enter_press_ms;
    float enter_release_ms;
    float tab_press_ms;
    float tab_release_ms;
    float ascii_gap_ms;
    float cjk_gap_ms;
    float numlock_auto;
    float alt_ascii;      // 1.0 = 英文/符号防中文输入法 (Windows Alt 或微软拼音 vuc)
    float fence_auto;     // 1.0 = 开启长文本防粘滞硬重置释放栅栏
    float shake_auto;     // 1.0 = 开启闭环翻转握手自检
    float check_interval; // 自检触发周期字符数 (默认 15.0)
    int input_mode;       // 0..7 多编码/跨平台输入模式
};

extern TimingConfig g_timing;
extern String g_current_ble_name;

bool is_windows_alt_input_mode();
bool is_windows_mspy_v_mode();

String peipal_get_chip_id_hex();
String peipal_get_default_ble_name();
bool peipal_is_valid_ble_name(const String &name);

void peipal_clamp_timing(TimingConfig &t);
String peipal_describe_timing();
void peipal_load_timing_from_nvs();
void peipal_save_timing_to_nvs();

void peipal_load_ble_name_from_nvs();
bool peipal_save_ble_name_to_nvs(const String &newName);
void peipal_reset_ble_name_in_nvs();

bool peipal_handle_name_command(const String &token);
bool peipal_handle_cfg_command(const String &raw_token);
