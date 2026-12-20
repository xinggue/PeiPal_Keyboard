#include "PeiPalCore.h"
#include "peipal_auth.h"
#include "peipal_ble.h"
#include "peipal_config.h"
#include "peipal_gbk.h"
#include "peipal_hid_engine.h"
#include "peipal_qr.h"

#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>

static PeiPalHal s_hal_copy;
static BLEServer *s_server = nullptr;
static BLECharacteristic *s_tx_char = nullptr;

static volatile bool s_ble_connected = false;
static volatile bool s_ble_on_connect_pending = false;
static volatile bool s_ble_on_disconnect_pending = false;
static volatile bool s_ble_restart_adv_pending = false;

static String s_ble_rx_buf = "";
static portMUX_TYPE s_rx_mux = portMUX_INITIALIZER_UNLOCKED;

void peipal_ble_send_back(const String &msg) {
    if (!s_ble_connected || !s_tx_char) return;
    String full = msg + "\n";
    const uint8_t *data = (const uint8_t *)full.c_str();
    size_t len = full.length();
    size_t offset = 0;
    const size_t CHUNK_SIZE = 20;
    while (offset < len) {
        size_t chunk = (len - offset > CHUNK_SIZE) ? CHUNK_SIZE : (len - offset);
        s_tx_char->setValue((uint8_t *)(data + offset), chunk);
        s_tx_char->notify();
        offset += chunk;
        if (offset < len) {
            peipal_delay_abortable(12.0f);
        }
    }
}

class PeiPalServerCallbacks : public BLEServerCallbacks {
    void onConnect(BLEServer *pServer) override {
        s_ble_connected = true;
        if (g_auth_lock_enabled_fast) {
            g_auth_rx_allow_stop = false;
        }
        s_ble_on_connect_pending = true;
        Serial.println("蓝牙已连接");
    }
    void onDisconnect(BLEServer *pServer) override {
        s_ble_connected = false;
        if (g_auth_lock_enabled_fast) {
            g_auth_rx_allow_stop = false;
        }
        s_ble_on_disconnect_pending = true;
        s_ble_restart_adv_pending = true;
        Serial.println("蓝牙已断开，准备重新开始广播");
    }
};

class PeiPalRxCallbacks : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *pChar) override {
        auto raw = pChar->getValue();
        if (raw.length() == 0) return;
        String rxValue;
        rxValue.reserve(raw.length());
        for (size_t i = 0; i < raw.length(); i++) {
            rxValue += raw[i];
        }

        if (g_auth_rx_allow_stop && rxValue.length() <= 10) {
            String cmd = rxValue;
            cmd.trim();
            cmd.toUpperCase();
            if (cmd == "{STOP}" || cmd == "{ABORT}") {
                portENTER_CRITICAL(&s_rx_mux);
                s_ble_rx_buf = "";
                g_abort_gen++;
                portEXIT_CRITICAL(&s_rx_mux);
                return;
            }
        }

        portENTER_CRITICAL(&s_rx_mux);
        s_ble_rx_buf += rxValue;
        portEXIT_CRITICAL(&s_rx_mux);
    }
};

static void consume_typing_buffer(String &pending, bool is_ble_source) {
    static bool led_verified = false;
    static int typed_action_count = 0;

    if (pending.length() == 0) return;

    size_t i = 0;
    while (i < pending.length()) {
        if (g_seen_gen != g_abort_gen) {
            g_seen_gen = g_abort_gen;
            pending = "";
            peipal_hid_release_all();
            peipal_ble_send_back("STOPPED");
            return;
        }

        // 未鉴权 BLE 会话拦截：仅放行 {AUTH...} 与 {NAME?}
        if (is_ble_source && !peipal_auth_is_session_authorized()) {
            char c = pending[i];
            if (c == '{') {
                int end_idx = pending.indexOf('}', i + 1);
                if (end_idx == -1) {
                    if (pending.length() - i < 256 &&
                        pending.indexOf('\n', i) == -1 &&
                        pending.indexOf('\r', i) == -1) {
                        pending = pending.substring(i);
                        return;
                    }
                    peipal_auth_notify_required_throttled();
                    pending = "";
                    return;
                }
                String token = pending.substring(i, end_idx + 1);
                String upper = token;
                upper.toUpperCase();
                if (upper.startsWith("{AUTH") && peipal_auth_handle_command(token)) {
                    i = end_idx + 1;
                    continue;
                }
                if (upper == "{NAME?}" && peipal_handle_name_command(token)) {
                    i = end_idx + 1;
                    continue;
                }
                peipal_auth_notify_required_throttled();
                i = end_idx + 1;
                continue;
            }
            peipal_auth_notify_required_throttled();
            i++;
            continue;
        }

        char c = pending[i];
        if (c == '{') {
            int end_idx = pending.indexOf('}', i + 1);
            if (end_idx == -1) {
                if (pending.indexOf('\n', i) != -1 || pending.indexOf('\r', i) != -1) {
                    peipal_type_single_char('{');
                    i++;
                    continue;
                }
                pending = pending.substring(i);
                return;
            }

            String token = pending.substring(i, end_idx + 1);
            String upper = token;
            upper.toUpperCase();

            if (upper == "{STOP}" || upper == "{ABORT}") {
                g_seen_gen = ++g_abort_gen;
                pending = "";
                peipal_hid_release_all();
                peipal_ble_send_back("STOPPED");
                return;
            }

            if (upper.startsWith("{AUTH")) {
                if (is_ble_source) peipal_auth_handle_command(token);
                else Serial.println("[QR Security] 忽略来自扫码枪的 AUTH 管理指令");
                i = end_idx + 1;
                continue;
            }

            if (upper.startsWith("{DONE")) {
                String body = token.substring(1, token.length() - 1);
                body.toUpperCase();
                peipal_ble_send_back(body);
                peipal_delay_abortable(60.0f);
                peipal_ble_send_back(body);
                i = end_idx + 1;
                continue;
            }

            if (upper == "{NUM?}") {
                bool num = false, caps = false;
                if (s_hal_copy.read_host_leds && s_hal_copy.read_host_leds(num, caps)) {
                    char resp[64];
                    snprintf(resp, sizeof(resp), "NUMLOCK: %s | CAPSLOCK: %s",
                             num ? "ON" : "OFF", caps ? "ON" : "OFF");
                    peipal_ble_send_back(String(resp));
                } else {
                    peipal_ble_send_back(s_hal_copy.led_unavailable_msg
                                             ? s_hal_copy.led_unavailable_msg
                                             : "NUMLOCK: 未知");
                }
                i = end_idx + 1;
                continue;
            }

            if (upper.startsWith("{DELAY:") && upper.endsWith("}")) {
                int msVal = constrain(upper.substring(7, upper.length() - 1).toInt(), 0, 10000);
                if (msVal > 0 && !peipal_delay_abortable((float)msVal)) {
                    g_seen_gen = g_abort_gen;
                    pending = "";
                    peipal_hid_release_all();
                    peipal_ble_send_back("STOPPED");
                    return;
                }
                i = end_idx + 1;
                continue;
            }

            if (peipal_try_execute_mouse_action(token)) {
                i = end_idx + 1;
                continue;
            }

            if (peipal_try_execute_key_or_combo(token)) {
                i = end_idx + 1;
                typed_action_count++;
                if (g_timing.check_interval > 0.0f && typed_action_count >= (int)g_timing.check_interval) {
                    typed_action_count = 0;
                    peipal_execute_safe_health_check();
                }
                continue;
            }

            if (upper.startsWith("{CFG")) {
                if (is_ble_source) {
                    if (peipal_handle_cfg_command(token)) {
                        // 切换编码模式后允许下次首字重新做对应模式的灯态校验
                        led_verified = false;
                        i = end_idx + 1;
                        continue;
                    }
                } else {
                    Serial.println("[QR Security] 忽略来自扫码枪的 CFG 管理指令");
                    i = end_idx + 1;
                    continue;
                }
            }

            if (upper.startsWith("{NAME")) {
                if (is_ble_source) {
                    if (peipal_handle_name_command(token)) {
                        i = end_idx + 1;
                        continue;
                    }
                } else {
                    Serial.println("[QR Security] 忽略来自扫码枪的 NAME 管理指令");
                    i = end_idx + 1;
                    continue;
                }
            }

            peipal_type_single_char('{');
            i++;
            continue;
        }

        // UTF-8 解码
        uint8_t b0 = (uint8_t)pending[i];
        size_t need_bytes = 1;
        uint32_t codepoint = 0;

        if (b0 < 0x80) { need_bytes = 1; codepoint = b0; }
        else if ((b0 & 0xE0) == 0xC0) { need_bytes = 2; }
        else if ((b0 & 0xF0) == 0xE0) { need_bytes = 3; }
        else if ((b0 & 0xF8) == 0xF0) { need_bytes = 4; }
        else { i++; continue; }

        if (i + need_bytes > pending.length()) {
            pending = pending.substring(i);
            return;
        }

        if (need_bytes == 2) {
            codepoint = ((b0 & 0x1F) << 6) | ((uint8_t)pending[i + 1] & 0x3F);
        } else if (need_bytes == 3) {
            codepoint = ((b0 & 0x0F) << 12) | (((uint8_t)pending[i + 1] & 0x3F) << 6) | ((uint8_t)pending[i + 2] & 0x3F);
        } else if (need_bytes == 4) {
            codepoint = ((b0 & 0x07) << 18) | (((uint8_t)pending[i + 1] & 0x3F) << 12) | (((uint8_t)pending[i + 2] & 0x3F) << 6) | ((uint8_t)pending[i + 3] & 0x3F);
        }

        // 遇到首个实际字符前按模式自愈指示灯
        if (codepoint >= 0x20 && !led_verified) {
            led_verified = true;
            if (g_timing.numlock_auto >= 0.5f) {
                if (is_windows_alt_input_mode()) {
                    peipal_ensure_keyboard_state();
                } else if (is_windows_mspy_v_mode()) {
                    peipal_ensure_capslock_off();
                }
            }
        }

        peipal_type_single_char(codepoint);
        i += need_bytes;

        typed_action_count++;
        if (g_timing.check_interval > 0.0f && typed_action_count >= (int)g_timing.check_interval) {
            typed_action_count = 0;
            peipal_execute_safe_health_check();
        }
        taskYIELD();
    }

    pending = "";
}

static void process_ble_maintenance(String &ble_pending) {
    if (s_ble_on_disconnect_pending) {
        s_ble_on_disconnect_pending = false;
        portENTER_CRITICAL(&s_rx_mux);
        s_ble_rx_buf = "";
        portEXIT_CRITICAL(&s_rx_mux);
        ble_pending = "";
        peipal_auth_reset_session();
    }
    if (s_ble_on_connect_pending) {
        s_ble_on_connect_pending = false;
        ble_pending = "";
        peipal_auth_reset_session();
    }
    if (s_ble_restart_adv_pending) {
        s_ble_restart_adv_pending = false;
        delay(50);
        if (s_server) {
            s_server->getAdvertising()->start();
            Serial.println("BLE 已重新开始广播");
        }
    }
}

static void process_typing_streams() {
    static String ble_pending = "";
    static String qr_pending = "";

    process_ble_maintenance(ble_pending);

    String ble_work = "";
    portENTER_CRITICAL(&s_rx_mux);
    if (s_ble_rx_buf.length() > 0) {
        ble_work = s_ble_rx_buf;
        s_ble_rx_buf = "";
    }
    portEXIT_CRITICAL(&s_rx_mux);

    String qr_work = peipal_qr_take_buffer();

    if (g_seen_gen != g_abort_gen) {
        g_seen_gen = g_abort_gen;
        ble_pending = "";
        qr_pending = "";
        peipal_hid_release_all();
        peipal_ble_send_back("STOPPED");
        return;
    }

    if (ble_work.length() > 0) ble_pending += ble_work;
    if (qr_work.length() > 0) qr_pending += qr_work;

    if (ble_pending.length() > 0) consume_typing_buffer(ble_pending, true);
    if (qr_pending.length() > 0) consume_typing_buffer(qr_pending, false);
}

void peipal_core_setup(const PeiPalHal &hal) {
    s_hal_copy = hal;
    peipal_hid_bind_hal(&s_hal_copy);

    if (s_hal_copy.boot_reset_pin >= 0) {
        pinMode(s_hal_copy.boot_reset_pin, INPUT_PULLUP);
    }

    Serial.println("\n========================================================");
    if (s_hal_copy.board_banner) {
        Serial.println(s_hal_copy.board_banner);
    }

    peipal_qr_init(s_hal_copy.qr_serial, s_hal_copy.qr_rx_pin, s_hal_copy.qr_tx_pin, s_hal_copy.qr_baudrate);
    peipal_init_gbk_data();

    peipal_load_timing_from_nvs();
    Serial.println("当前参数: " + peipal_describe_timing());
    peipal_load_ble_name_from_nvs();
    Serial.printf("当前蓝牙广播名称: \"%s\"\n", g_current_ble_name.c_str());
    peipal_auth_load_from_nvs();
    peipal_auth_print_summary();

    BLEDevice::init(g_current_ble_name.c_str());
    BLEDevice::setMTU(517);
    s_server = BLEDevice::createServer();
    s_server->setCallbacks(new PeiPalServerCallbacks());

    BLEService *pService = s_server->createService(SERVICE_UUID);
    s_tx_char = pService->createCharacteristic(
        TX_CHAR_UUID,
        BLECharacteristic::PROPERTY_NOTIFY
    );
    s_tx_char->addDescriptor(new BLE2902());

    BLECharacteristic *pRxChar = pService->createCharacteristic(
        RX_CHAR_UUID,
        BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR
    );
    pRxChar->setCallbacks(new PeiPalRxCallbacks());
    pService->start();

    BLEAdvertising *pAdv = BLEDevice::getAdvertising();
    BLEAdvertisementData advData;
    advData.setFlags(0x06);
    advData.setCompleteServices(BLEUUID(SERVICE_UUID));
    pAdv->setAdvertisementData(advData);

    BLEAdvertisementData scanRespData;
    scanRespData.setName(g_current_ble_name.c_str());
    pAdv->setScanResponseData(scanRespData);

    pAdv->setScanResponse(true);
    pAdv->setMinPreferred(0x06);
    pAdv->setMaxPreferred(0x12);
    BLEDevice::startAdvertising();

    Serial.printf("BLE 服务已就绪，正在广播 \"%s\"...\n", g_current_ble_name.c_str());
    Serial.println("========================================================\n");
}

void peipal_core_loop() {
    peipal_auth_process_boot_button(s_hal_copy.boot_reset_pin);
    peipal_auth_process_serial_console();
    peipal_auth_process_verify();
    peipal_qr_process();
    process_typing_streams();
    delay(2);
}
