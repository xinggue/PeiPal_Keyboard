#include <Arduino.h>

#if defined(CONFIG_IDF_TARGET_ESP32S3)

#ifndef ARDUINO_USB_MODE
#error "本固件专为具有原生 USB 的 ESP32-S3 设计，请确认开发板型号！"
#elif ARDUINO_USB_MODE == 1
#error "请在 Arduino IDE [工具] -> [USB Mode] 中选择 [USB-OTG (TinyUSB)] 模式！"
#endif

#include <USB.h>
#include <USBHIDKeyboard.h>
#include <USBHIDMouse.h>
#include "peipal_hal.h"

// ==============================================================================
// ESP32-S3 原生 USB-HID 硬件抽象层 (TinyUSB HAL)
// 接线：
//   - USB 口 : 板载原生 USB-OTG 口直连电脑 (无需 CH9329)
//   - 扫码枪 : GPIO 4 (RX) -> 扫码枪 TX (扫码枪 RX 悬空)
//   - 复位键 : 板载 BOOT 键 (GPIO 0)，长按 5 秒清除安全锁
// ==============================================================================

#define QR_RX_PIN       4
#define QR_TX_PIN       -1
#define QR_BAUDRATE     115200

#define BOOT_RESET_PIN  0

#ifndef LED_NUMLOCK
#define LED_NUMLOCK     0x01
#endif
#ifndef LED_CAPSLOCK
#define LED_CAPSLOCK    0x02
#endif

static HardwareSerial SerialQR(1);
static USBHIDKeyboard Keyboard;
static USBHIDMouse Mouse;

static volatile uint8_t s_host_led_status = 0;
static volatile bool s_host_led_received = false;
static uint8_t s_mouse_btn_state = 0;

static void usb_keyboard_event_cb(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == ARDUINO_USB_HID_KEYBOARD_EVENTS && id == ARDUINO_USB_HID_KEYBOARD_LED_EVENT) {
        arduino_usb_hid_keyboard_event_data_t *p = (arduino_usb_hid_keyboard_event_data_t *)data;
        if (p) {
            s_host_led_status = p->leds;
            s_host_led_received = true;
        }
    }
}

static void s3_send_key_report(uint8_t mod, uint8_t k1, uint8_t k2, uint8_t k3,
                               uint8_t k4, uint8_t k5, uint8_t k6) {
    KeyReport report;
    report.modifiers = mod;
    report.reserved = 0;
    report.keys[0] = k1;
    report.keys[1] = k2;
    report.keys[2] = k3;
    report.keys[3] = k4;
    report.keys[4] = k5;
    report.keys[5] = k6;
    Keyboard.sendReport(&report);
}

static void s3_send_mouse_rel(uint8_t btn, int8_t dx, int8_t dy, int8_t wheel) {
    uint8_t changed = btn ^ s_mouse_btn_state;
    if (changed) {
        static const uint8_t BITS[3] = { MOUSE_LEFT, MOUSE_RIGHT, MOUSE_MIDDLE };
        for (int i = 0; i < 3; i++) {
            if (changed & BITS[i]) {
                if (btn & BITS[i]) Mouse.press(BITS[i]);
                else Mouse.release(BITS[i]);
            }
        }
        s_mouse_btn_state = btn;
    }
    if (dx != 0 || dy != 0 || wheel != 0) {
        Mouse.move(dx, dy, wheel);
    }
}

static void s3_release_all_mouse() {
    Mouse.release(MOUSE_ALL);
    s_mouse_btn_state = 0;
}

static bool s3_read_host_leds(bool &numlock_on, bool &capslock_on) {
    if (!s_host_led_received) return false;
    numlock_on = (s_host_led_status & LED_NUMLOCK) != 0;
    capslock_on = (s_host_led_status & LED_CAPSLOCK) != 0;
    return true;
}

PeiPalHal peipal_hal_setup_and_build() {
    Keyboard.onEvent(usb_keyboard_event_cb);
    Keyboard.begin();
    Mouse.begin();
    USB.begin();

    Serial.begin(115200);
    delay(500);
    Serial.println("原生 USB HID 初始化完成 (无需外接 CH9329)");

    PeiPalHal hal = {};
    hal.board_banner = "ESP32-S3 原生 USB-HID 键盘模拟器 + 扫码模块扩展版 v11.1 (PeiPalCore)";
    hal.boot_reset_pin = BOOT_RESET_PIN;
    hal.qr_serial = &SerialQR;
    hal.qr_rx_pin = QR_RX_PIN;
    hal.qr_tx_pin = QR_TX_PIN;
    hal.qr_baudrate = QR_BAUDRATE;
    hal.send_key_report = s3_send_key_report;
    hal.send_mouse_rel = s3_send_mouse_rel;
    hal.release_all_mouse = s3_release_all_mouse;
    hal.read_host_leds = s3_read_host_leds;
    hal.async_host_led_events = true;
    hal.led_unavailable_msg = "NUMLOCK: 未知(USB未收到主机LED报告)";
    return hal;
}

#endif // defined(CONFIG_IDF_TARGET_ESP32S3)
