#include <Arduino.h>

#if defined(CONFIG_IDF_TARGET_ESP32C3)

#include "peipal_hal.h"

// ==============================================================================
// ESP32-C3 + CH9329 硬件抽象层 (HAL)
// 接线：
//   - CH9329 : GPIO 0 (TX) -> CH9329 RX，GPIO 1 (RX) -> CH9329 TX
//   - 扫码枪 : GPIO 3 (RX) -> 扫码枪 TX (扫码枪 RX 悬空)
//   - 复位键 : 板载 BOOT 键 (GPIO 9)，长按 5 秒清除安全锁
// ==============================================================================

#define CH9329_RX_PIN    1
#define CH9329_TX_PIN    0
#define CH9329_BAUDRATE  115200

#define QR_RX_PIN        3
#define QR_TX_PIN        -1
#define QR_BAUDRATE      115200

#define BOOT_RESET_PIN   9

static HardwareSerial SerialQR(0);

static void c3_send_key_report(uint8_t mod, uint8_t k1, uint8_t k2, uint8_t k3,
                               uint8_t k4, uint8_t k5, uint8_t k6) {
    uint8_t frame[14] = {
        0x57, 0xAB, 0x00, 0x02, 0x08, mod, 0x00, k1, k2, k3, k4, k5, k6, 0x00
    };
    uint32_t sum = 0;
    for (int i = 0; i < 13; i++) sum += frame[i];
    frame[13] = (uint8_t)(sum & 0xFF);
    Serial1.write(frame, 14);
}

static void c3_send_mouse_rel(uint8_t btn, int8_t dx, int8_t dy, int8_t wheel) {
    uint8_t frame[11] = {
        0x57, 0xAB, 0x00, 0x05, 0x05, 0x01, btn, (uint8_t)dx, (uint8_t)dy, (uint8_t)wheel, 0x00
    };
    uint32_t sum = 0;
    for (int i = 0; i < 10; i++) sum += frame[i];
    frame[10] = (uint8_t)(sum & 0xFF);
    Serial1.write(frame, 11);
}

static void c3_release_all_mouse() {
    c3_send_mouse_rel(0x00, 0, 0, 0);
}

static bool c3_read_host_leds(bool &numlock_on, bool &capslock_on) {
    while (Serial1.available()) Serial1.read();
    const uint8_t req[6] = { 0x57, 0xAB, 0x00, 0x01, 0x00, 0x03 };
    Serial1.write(req, 6);

    uint8_t buf[32];
    size_t len = 0;
    unsigned long start = millis();
    while (millis() - start < 80) {
        while (Serial1.available() && len < sizeof(buf)) {
            buf[len++] = (uint8_t)Serial1.read();
        }
        if (len >= 14) break;
        delay(1);
    }

    if (len >= 14 && buf[0] == 0x57 && buf[1] == 0xAB && buf[3] == 0x81) {
        uint8_t usb_enum = buf[6];
        uint8_t led_status = buf[7];
        if (usb_enum != 0x01) return false;
        numlock_on = (led_status & 0x01) != 0;
        capslock_on = (led_status & 0x02) != 0;
        return true;
    }
    return false;
}

PeiPalHal peipal_hal_setup_and_build() {
    Serial.begin(115200);
    delay(500);

    Serial1.begin(CH9329_BAUDRATE, SERIAL_8N1, CH9329_RX_PIN, CH9329_TX_PIN);
    Serial.printf("CH9329 串口初始化完成 (TX: GPIO%d, RX: GPIO%d)\n", CH9329_TX_PIN, CH9329_RX_PIN);

    PeiPalHal hal = {};
    hal.board_banner = "ESP32-C3 键盘模拟器 + 扫码模块扩展版 v11.1 (PeiPalCore)";
    hal.boot_reset_pin = BOOT_RESET_PIN;
    hal.qr_serial = &SerialQR;
    hal.qr_rx_pin = QR_RX_PIN;
    hal.qr_tx_pin = QR_TX_PIN;
    hal.qr_baudrate = QR_BAUDRATE;
    hal.send_key_report = c3_send_key_report;
    hal.send_mouse_rel = c3_send_mouse_rel;
    hal.release_all_mouse = c3_release_all_mouse;
    hal.read_host_leds = c3_read_host_leds;
    hal.async_host_led_events = false;
    hal.led_unavailable_msg = "NUMLOCK: 未知(RX未接/未枚举)";
    return hal;
}

#endif // defined(CONFIG_IDF_TARGET_ESP32C3)
