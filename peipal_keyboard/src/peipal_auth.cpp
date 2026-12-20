#include "peipal_auth.h"
#include "peipal_ble.h"
#include "peipal_config.h"
#include "peipal_hid_engine.h"

#include <Preferences.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#else
#include <esp_system.h>
#endif
#include <mbedtls/sha256.h>

#define AUTH_SETUP_TOGGLES      5
#define AUTH_RESET_TOGGLES      8
#define AUTH_SETUP_TIMEOUT_MS   30000
#define AUTH_RESET_TIMEOUT_MS   15000
#define AUTH_RESET_COOLDOWN_MS  60000
#define AUTH_LED_DEBOUNCE_MS    80
#define AUTH_LED_POLL_MS        40
#define BOOT_RESET_HOLD_MS      5000

struct AuthDeviceSlot {
    bool used;
    char client_id[25];
    char key_hex[33];
    char label[33];
};

struct AuthConfig {
    bool initialized;
    bool lock_enabled;
    char pin_salt[17];
    char pin_hash[65];
    AuthDeviceSlot devices[AUTH_MAX_DEVICES];
};

enum AuthVerifyKind {
    AUTH_VERIFY_NONE = 0,
    AUTH_VERIFY_SETUP = 1,
    AUTH_VERIFY_RESET = 2
};

struct AuthVerifyState {
    AuthVerifyKind kind;
    uint8_t target_toggles;
    uint8_t current_toggles;
    bool has_baseline;
    bool initial_caps;
    bool last_caps;
    uint32_t started_ms;
    uint32_t timeout_ms;
    uint32_t last_toggle_ms;
    uint32_t last_poll_ms;
    String pending_salt;
    String pending_pin_hash;
    String pending_client_id;
    String pending_label;
};

volatile bool g_auth_lock_enabled_fast = false;
volatile bool g_auth_rx_allow_stop = true;

static Preferences s_auth_prefs;
static AuthConfig s_auth_cfg;
static bool s_session_authed = true;
static String s_session_nonce = "";
static uint8_t s_fail_count = 0;
static uint32_t s_lockout_until_ms = 0;
static uint32_t s_last_required_ms = 0;
static uint32_t s_last_reset_req_ms = 0;
static AuthVerifyState s_verify = {
    AUTH_VERIFY_NONE, 0, 0, false, false, false, 0, 0, 0, 0, "", "", "", ""
};

static String sha256_hex(const String &input) {
    uint8_t hash[32];
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    mbedtls_sha256_update(&ctx, (const unsigned char *)input.c_str(), input.length());
    mbedtls_sha256_finish(&ctx, hash);
    mbedtls_sha256_free(&ctx);

    char out[65];
    for (int i = 0; i < 32; i++) {
        snprintf(out + i * 2, 3, "%02x", hash[i]);
    }
    out[64] = '\0';
    return String(out);
}

static String generate_random_hex(size_t byte_len) {
    if (byte_len > 32) byte_len = 32;
    uint8_t buf[32];
    esp_fill_random(buf, byte_len);
    char out[65];
    for (size_t i = 0; i < byte_len; i++) {
        snprintf(out + i * 2, 3, "%02x", buf[i]);
    }
    out[byte_len * 2] = '\0';
    return String(out);
}

static bool constant_time_eq_hex(const String &a, const String &b) {
    if (a.length() != b.length() || a.length() == 0) return false;
    uint8_t diff = 0;
    for (size_t i = 0; i < a.length(); i++) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'F') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'F') cb = (char)(cb - 'A' + 'a');
        diff |= (uint8_t)(ca ^ cb);
    }
    return diff == 0;
}

static bool is_valid_hex_str(const String &s, size_t expected_len) {
    if (s.length() != expected_len) return false;
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!ok) return false;
    }
    return true;
}

static bool is_valid_client_id(const String &s) {
    if (s.length() < 4 || s.length() > 24) return false;
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

static String sanitize_device_label(String s) {
    s.trim();
    String out = "";
    for (size_t i = 0; i < s.length() && out.length() < 24; i++) {
        char c = s[i];
        if (c == ':' || c == ',' || c == '{' || c == '}' || c == '\r' || c == '\n') continue;
        out += c;
    }
    if (out.isEmpty()) out = "Device";
    return out;
}

static int auth_device_count() {
    int n = 0;
    for (int i = 0; i < AUTH_MAX_DEVICES; i++) {
        if (s_auth_cfg.devices[i].used) n++;
    }
    return n;
}

void peipal_auth_sync_fast_flags(bool transition_pending) {
    g_auth_lock_enabled_fast = s_auth_cfg.lock_enabled;
    g_auth_rx_allow_stop = (!s_auth_cfg.lock_enabled || s_session_authed) && !transition_pending;
}

bool peipal_auth_is_session_authorized() {
    return !s_auth_cfg.lock_enabled || s_session_authed;
}

void peipal_auth_print_summary() {
    Serial.printf("安全锁状态: init=%d lock=%d devices=%d/%d\n",
                  s_auth_cfg.initialized ? 1 : 0,
                  s_auth_cfg.lock_enabled ? 1 : 0,
                  auth_device_count(), AUTH_MAX_DEVICES);
}

static void save_auth_to_nvs() {
    s_auth_prefs.begin("auth_cfg", false);
    s_auth_prefs.putBool("init", s_auth_cfg.initialized);
    s_auth_prefs.putBool("lock", s_auth_cfg.lock_enabled);
    s_auth_prefs.putString("salt", s_auth_cfg.pin_salt);
    s_auth_prefs.putString("hash", s_auth_cfg.pin_hash);
    for (int i = 0; i < AUTH_MAX_DEVICES; i++) {
        char k_id[10], k_key[10], k_lbl[10];
        snprintf(k_id, sizeof(k_id), "d%d_id", i);
        snprintf(k_key, sizeof(k_key), "d%d_k", i);
        snprintf(k_lbl, sizeof(k_lbl), "d%d_l", i);
        if (s_auth_cfg.devices[i].used) {
            s_auth_prefs.putString(k_id, s_auth_cfg.devices[i].client_id);
            s_auth_prefs.putString(k_key, s_auth_cfg.devices[i].key_hex);
            s_auth_prefs.putString(k_lbl, s_auth_cfg.devices[i].label);
        } else {
            s_auth_prefs.remove(k_id);
            s_auth_prefs.remove(k_key);
            s_auth_prefs.remove(k_lbl);
        }
    }
    s_auth_prefs.end();
    peipal_auth_sync_fast_flags(false);
}

void peipal_auth_load_from_nvs() {
    memset(&s_auth_cfg, 0, sizeof(s_auth_cfg));
    s_auth_prefs.begin("auth_cfg", true);
    s_auth_cfg.initialized = s_auth_prefs.getBool("init", false);
    s_auth_cfg.lock_enabled = s_auth_prefs.getBool("lock", false);
    String salt = s_auth_prefs.getString("salt", "");
    String hash = s_auth_prefs.getString("hash", "");
    if (salt.length() == 16 && hash.length() == 64) {
        strncpy(s_auth_cfg.pin_salt, salt.c_str(), sizeof(s_auth_cfg.pin_salt) - 1);
        strncpy(s_auth_cfg.pin_hash, hash.c_str(), sizeof(s_auth_cfg.pin_hash) - 1);
    } else {
        s_auth_cfg.initialized = false;
        s_auth_cfg.lock_enabled = false;
    }
    for (int i = 0; i < AUTH_MAX_DEVICES; i++) {
        char k_id[10], k_key[10], k_lbl[10];
        snprintf(k_id, sizeof(k_id), "d%d_id", i);
        snprintf(k_key, sizeof(k_key), "d%d_k", i);
        snprintf(k_lbl, sizeof(k_lbl), "d%d_l", i);
        String cid = s_auth_prefs.getString(k_id, "");
        String key = s_auth_prefs.getString(k_key, "");
        String lbl = s_auth_prefs.getString(k_lbl, "");
        if (cid.length() > 0 && key.length() == 32) {
            s_auth_cfg.devices[i].used = true;
            strncpy(s_auth_cfg.devices[i].client_id, cid.c_str(), sizeof(s_auth_cfg.devices[i].client_id) - 1);
            strncpy(s_auth_cfg.devices[i].key_hex, key.c_str(), sizeof(s_auth_cfg.devices[i].key_hex) - 1);
            strncpy(s_auth_cfg.devices[i].label, lbl.c_str(), sizeof(s_auth_cfg.devices[i].label) - 1);
        }
    }
    s_auth_prefs.end();

    if (!s_auth_cfg.initialized) s_auth_cfg.lock_enabled = false;
    s_session_authed = !s_auth_cfg.lock_enabled;
    s_session_nonce = generate_random_hex(8);
    peipal_auth_sync_fast_flags(false);
}

static void cancel_verify() {
    s_verify.kind = AUTH_VERIFY_NONE;
    s_verify.target_toggles = 0;
    s_verify.current_toggles = 0;
    s_verify.has_baseline = false;
    s_verify.pending_salt = "";
    s_verify.pending_pin_hash = "";
    s_verify.pending_client_id = "";
    s_verify.pending_label = "";
}

static void wipe_auth_in_nvs(const char *reason) {
    cancel_verify();
    memset(&s_auth_cfg, 0, sizeof(s_auth_cfg));
    s_auth_prefs.begin("auth_cfg", false);
    s_auth_prefs.clear();
    s_auth_prefs.end();

    s_fail_count = 0;
    s_lockout_until_ms = 0;
    s_session_authed = true;
    s_session_nonce = generate_random_hex(8);
    peipal_auth_sync_fast_flags(false);
    Serial.printf("[Auth] 已彻底清空安全锁与全部已注册设备 (原因: %s)\n", reason);
}

void peipal_auth_reset_session() {
    cancel_verify();
    s_session_authed = !s_auth_cfg.lock_enabled;
    s_session_nonce = generate_random_hex(8);
    peipal_auth_sync_fast_flags(false);
}

void peipal_auth_notify_required_throttled() {
    uint32_t now = millis();
    if (now - s_last_required_ms >= 800) {
        s_last_required_ms = now;
        peipal_ble_send_back("AUTH:REQUIRED");
    }
}

static bool verify_admin_pin_proof(const String &proof) {
    uint32_t now = millis();
    if (s_lockout_until_ms != 0 && (int32_t)(s_lockout_until_ms - now) > 0) {
        uint32_t remain = (s_lockout_until_ms - now + 999) / 1000;
        peipal_ble_send_back(String("AUTH:ERR:LOCKED:") + remain);
        return false;
    }
    if (!s_auth_cfg.initialized) {
        peipal_ble_send_back("AUTH:ERR:NOT_INIT");
        return false;
    }
    String expected = sha256_hex(String(s_auth_cfg.pin_hash) + ":" + s_session_nonce);
    if (constant_time_eq_hex(proof, expected)) {
        s_fail_count = 0;
        s_lockout_until_ms = 0;
        return true;
    }

    s_fail_count++;
    uint32_t penalty_sec = 0;
    if (s_fail_count >= 5) {
        uint8_t shift = (s_fail_count - 5 > 3) ? 3 : (s_fail_count - 5);
        penalty_sec = 30U << shift;
        if (penalty_sec > 300) penalty_sec = 300;
        s_lockout_until_ms = now + penalty_sec * 1000UL;
    }
    s_session_nonce = generate_random_hex(8);
    peipal_ble_send_back(String("AUTH:ERR:BAD_PIN:") + penalty_sec);
    Serial.printf("[Auth] 管理密码校验失败 (累计 %u 次, 锁定 %u 秒)\n", s_fail_count, (unsigned)penalty_sec);
    return false;
}

static int upsert_auth_device(const String &client_id, const String &label, String &out_key_hex) {
    int slot = -1;
    for (int i = 0; i < AUTH_MAX_DEVICES; i++) {
        if (s_auth_cfg.devices[i].used && String(s_auth_cfg.devices[i].client_id) == client_id) {
            slot = i;
            break;
        }
    }
    if (slot == -1) {
        for (int i = 0; i < AUTH_MAX_DEVICES; i++) {
            if (!s_auth_cfg.devices[i].used) {
                slot = i;
                break;
            }
        }
    }
    if (slot == -1) return -1;

    out_key_hex = generate_random_hex(16);
    s_auth_cfg.devices[slot].used = true;
    memset(s_auth_cfg.devices[slot].client_id, 0, sizeof(s_auth_cfg.devices[slot].client_id));
    memset(s_auth_cfg.devices[slot].key_hex, 0, sizeof(s_auth_cfg.devices[slot].key_hex));
    memset(s_auth_cfg.devices[slot].label, 0, sizeof(s_auth_cfg.devices[slot].label));
    strncpy(s_auth_cfg.devices[slot].client_id, client_id.c_str(), sizeof(s_auth_cfg.devices[slot].client_id) - 1);
    strncpy(s_auth_cfg.devices[slot].key_hex, out_key_hex.c_str(), sizeof(s_auth_cfg.devices[slot].key_hex) - 1);
    strncpy(s_auth_cfg.devices[slot].label, label.c_str(), sizeof(s_auth_cfg.devices[slot].label) - 1);
    return slot;
}

void peipal_auth_process_verify() {
    if (s_verify.kind == AUTH_VERIFY_NONE) return;
    const PeiPalHal *hal = peipal_hid_hal();
    if (!hal || !hal->read_host_leds) return;

    uint32_t now = millis();
    if (now - s_verify.started_ms > s_verify.timeout_ms) {
        Serial.println("[Auth] CapsLock 物理主权验证超时取消");
        cancel_verify();
        peipal_ble_send_back("AUTH:ERR:VERIFY_TIMEOUT");
        return;
    }
    if (now - s_verify.last_poll_ms < AUTH_LED_POLL_MS) return;
    s_verify.last_poll_ms = now;

    bool num = false, cur_caps = false;
    if (!hal->read_host_leds(num, cur_caps)) return;

    bool toggled = false;
    if (!s_verify.has_baseline) {
        s_verify.has_baseline = true;
        s_verify.initial_caps = !cur_caps;
        s_verify.last_caps = cur_caps;
        toggled = true;
    } else if (cur_caps != s_verify.last_caps && (now - s_verify.last_toggle_ms >= AUTH_LED_DEBOUNCE_MS)) {
        s_verify.last_caps = cur_caps;
        toggled = true;
    }

    if (toggled) {
        s_verify.last_toggle_ms = now;
        s_verify.current_toggles++;
        Serial.printf("[Auth] 检测到主机 CapsLock 翻转 (%u/%u)\n",
                      s_verify.current_toggles, s_verify.target_toggles);
        peipal_ble_send_back(String("AUTH:VERIFY:PROGRESS:") + s_verify.current_toggles + "/" + s_verify.target_toggles);

        if (s_verify.current_toggles >= s_verify.target_toggles) {
            if (cur_caps != s_verify.initial_caps) {
                delay(120);
                peipal_tap_key(MOD_NONE, 0x39); // 自动复原 CapsLock 灯
            }

            if (s_verify.kind == AUTH_VERIFY_SETUP) {
                memset(&s_auth_cfg, 0, sizeof(s_auth_cfg));
                s_auth_cfg.initialized = true;
                s_auth_cfg.lock_enabled = true;
                strncpy(s_auth_cfg.pin_salt, s_verify.pending_salt.c_str(), sizeof(s_auth_cfg.pin_salt) - 1);
                strncpy(s_auth_cfg.pin_hash, s_verify.pending_pin_hash.c_str(), sizeof(s_auth_cfg.pin_hash) - 1);
                String dev_key = "";
                upsert_auth_device(s_verify.pending_client_id, s_verify.pending_label, dev_key);
                s_session_authed = true;
                s_session_nonce = generate_random_hex(8);
                save_auth_to_nvs();
                cancel_verify();
                peipal_ble_send_back(String("AUTH:OK:SETUP:") + dev_key);
                Serial.println("[Auth] 物理主权认证通过，设备锁已开启并注册首台设备");
            } else if (s_verify.kind == AUTH_VERIFY_RESET) {
                wipe_auth_in_nvs("CapsLock 8次物理重置");
                peipal_ble_send_back("AUTH:OK:WIPE");
            }
        }
    }
}

static bool split_colon_parts(const String &body, String *out, int max_parts, int &count) {
    count = 0;
    int start = 0;
    while (start <= body.length() && count < max_parts) {
        int colon = body.indexOf(':', start);
        if (colon == -1) {
            out[count++] = body.substring(start);
            break;
        }
        out[count++] = body.substring(start, colon);
        start = colon + 1;
    }
    return count > 0;
}

bool peipal_auth_handle_command(const String &token) {
    String upper = token;
    upper.toUpperCase();

    if (upper == "{AUTH?}") {
        char resp[192];
        snprintf(resp, sizeof(resp),
                 "AUTH:STATUS:lock=%d,init=%d,authed=%d,id=%s,salt=%s,nonce=%s,count=%d,max=%d",
                 s_auth_cfg.lock_enabled ? 1 : 0,
                 s_auth_cfg.initialized ? 1 : 0,
                 peipal_auth_is_session_authorized() ? 1 : 0,
                 peipal_get_chip_id_hex().c_str(),
                 s_auth_cfg.initialized ? s_auth_cfg.pin_salt : "",
                 s_session_nonce.c_str(),
                 auth_device_count(),
                 AUTH_MAX_DEVICES);
        peipal_ble_send_back(String(resp));
        return true;
    }

    if (upper == "{AUTH:CANCEL}") {
        if (s_verify.kind != AUTH_VERIFY_NONE) {
            cancel_verify();
            peipal_ble_send_back("AUTH:OK:CANCEL");
        }
        return true;
    }

    if (!upper.startsWith("{AUTH:") || !upper.endsWith("}")) return false;
    String body = token.substring(6, token.length() - 1);
    String parts[6];
    int n = 0;
    split_colon_parts(body, parts, 6, n);
    if (n < 1) return false;

    String action = parts[0];
    action.toUpperCase();

    const PeiPalHal *hal = peipal_hid_hal();

    if (action == "SETUP_START") {
        if (s_auth_cfg.initialized) { peipal_ble_send_back("AUTH:ERR:ALREADY_INIT"); return true; }
        if (n < 4) { peipal_ble_send_back("AUTH:ERR:BAD_ARGS"); return true; }
        String salt = parts[1];
        String pin_hash = parts[2];
        String client_id = parts[3];
        String label = (n >= 5) ? sanitize_device_label(parts[4]) : String("Device");
        salt.toLowerCase();
        pin_hash.toLowerCase();
        if (!is_valid_hex_str(salt, 16) || !is_valid_hex_str(pin_hash, 64) || !is_valid_client_id(client_id)) {
            peipal_ble_send_back("AUTH:ERR:BAD_ARGS");
            return true;
        }
        bool num = false, init_caps = false;
        bool has_led = (hal && hal->read_host_leds) ? hal->read_host_leds(num, init_caps) : false;
        if (!has_led && (!hal || !hal->async_host_led_events)) {
            peipal_ble_send_back("AUTH:ERR:NO_HOST_LED");
            return true;
        }
        cancel_verify();
        s_verify.kind = AUTH_VERIFY_SETUP;
        s_verify.target_toggles = AUTH_SETUP_TOGGLES;
        s_verify.current_toggles = 0;
        s_verify.has_baseline = has_led;
        s_verify.initial_caps = init_caps;
        s_verify.last_caps = init_caps;
        s_verify.started_ms = millis();
        s_verify.timeout_ms = AUTH_SETUP_TIMEOUT_MS;
        s_verify.last_toggle_ms = 0;
        s_verify.last_poll_ms = 0;
        s_verify.pending_salt = salt;
        s_verify.pending_pin_hash = pin_hash;
        s_verify.pending_client_id = client_id;
        s_verify.pending_label = label;
        peipal_ble_send_back(String("AUTH:VERIFY:START:") + AUTH_SETUP_TOGGLES);
        Serial.printf("[Auth] 进入开锁物理确认：请连按 %u 下电脑键盘 CapsLock\n", AUTH_SETUP_TOGGLES);
        return true;
    }

    if (action == "LOGIN") {
        if (n < 3) { peipal_ble_send_back("AUTH:ERR:BAD_ARGS"); return true; }
        String client_id = parts[1];
        String proof = parts[2];
        for (int i = 0; i < AUTH_MAX_DEVICES; i++) {
            if (s_auth_cfg.devices[i].used && String(s_auth_cfg.devices[i].client_id) == client_id) {
                String expected = sha256_hex(String(s_auth_cfg.devices[i].key_hex) + ":" + s_session_nonce);
                if (constant_time_eq_hex(proof, expected)) {
                    s_session_authed = true;
                    s_session_nonce = generate_random_hex(8);
                    peipal_auth_sync_fast_flags(false);
                    peipal_ble_send_back("AUTH:OK:LOGIN");
                    Serial.printf("[Auth] 已注册设备自动解锁成功: %s (%s)\n",
                                  s_auth_cfg.devices[i].label, s_auth_cfg.devices[i].client_id);
                    return true;
                }
            }
        }
        peipal_ble_send_back("AUTH:ERR:INVALID_KEY");
        return true;
    }

    if (action == "REG") {
        if (n < 3) { peipal_ble_send_back("AUTH:ERR:BAD_ARGS"); return true; }
        String client_id = parts[1];
        String proof = parts[2];
        String label = (n >= 4) ? sanitize_device_label(parts[3]) : String("Device");
        if (!is_valid_client_id(client_id)) { peipal_ble_send_back("AUTH:ERR:BAD_ARGS"); return true; }
        if (!verify_admin_pin_proof(proof)) return true;

        String dev_key = "";
        if (upsert_auth_device(client_id, label, dev_key) < 0) {
            peipal_ble_send_back("AUTH:ERR:FULL");
            return true;
        }
        s_session_authed = true;
        s_session_nonce = generate_random_hex(8);
        save_auth_to_nvs();
        peipal_ble_send_back(String("AUTH:OK:REG:") + dev_key);
        Serial.printf("[Auth] 新设备注册并解锁成功: %s (%s)\n", label.c_str(), client_id.c_str());
        return true;
    }

    if (action == "RESET_START") {
        uint32_t now = millis();
        if (s_last_reset_req_ms != 0 && (now - s_last_reset_req_ms < AUTH_RESET_COOLDOWN_MS)) {
            uint32_t remain = (AUTH_RESET_COOLDOWN_MS - (now - s_last_reset_req_ms) + 999) / 1000;
            peipal_ble_send_back(String("AUTH:ERR:COOLDOWN:") + remain);
            return true;
        }
        bool num = false, init_caps = false;
        bool has_led = (hal && hal->read_host_leds) ? hal->read_host_leds(num, init_caps) : false;
        if (!has_led && (!hal || !hal->async_host_led_events)) {
            peipal_ble_send_back("AUTH:ERR:NO_HOST_LED");
            return true;
        }
        s_last_reset_req_ms = now;
        cancel_verify();
        s_verify.kind = AUTH_VERIFY_RESET;
        s_verify.target_toggles = AUTH_RESET_TOGGLES;
        s_verify.current_toggles = 0;
        s_verify.has_baseline = has_led;
        s_verify.initial_caps = init_caps;
        s_verify.last_caps = init_caps;
        s_verify.started_ms = now;
        s_verify.timeout_ms = AUTH_RESET_TIMEOUT_MS;
        s_verify.last_toggle_ms = 0;
        s_verify.last_poll_ms = 0;
        peipal_ble_send_back(String("AUTH:VERIFY:START:") + AUTH_RESET_TOGGLES);
        Serial.printf("[Auth] 进入忘记密码物理重置：请 15 秒内连按 %u 下电脑键盘 CapsLock\n", AUTH_RESET_TOGGLES);
        return true;
    }

    if (!peipal_auth_is_session_authorized()) {
        peipal_ble_send_back("AUTH:REQUIRED");
        return true;
    }

    if (action == "DISABLE") {
        if (n < 2) { peipal_ble_send_back("AUTH:ERR:BAD_ARGS"); return true; }
        if (!verify_admin_pin_proof(parts[1])) return true;
        s_auth_cfg.lock_enabled = false;
        s_session_authed = true;
        s_session_nonce = generate_random_hex(8);
        save_auth_to_nvs();
        peipal_ble_send_back("AUTH:OK:DISABLE");
        return true;
    }

    if (action == "ENABLE") {
        if (n < 2) { peipal_ble_send_back("AUTH:ERR:BAD_ARGS"); return true; }
        if (!verify_admin_pin_proof(parts[1])) return true;
        s_auth_cfg.lock_enabled = true;
        s_session_authed = true;
        s_session_nonce = generate_random_hex(8);
        save_auth_to_nvs();
        peipal_ble_send_back("AUTH:OK:ENABLE");
        return true;
    }

    if (action == "WIPE") {
        if (n < 2) { peipal_ble_send_back("AUTH:ERR:BAD_ARGS"); return true; }
        if (!verify_admin_pin_proof(parts[1])) return true;
        wipe_auth_in_nvs("App 密码校验重置");
        peipal_ble_send_back("AUTH:OK:WIPE");
        return true;
    }

    if (action == "LIST") {
        for (int i = 0; i < AUTH_MAX_DEVICES; i++) {
            if (s_auth_cfg.devices[i].used) {
                peipal_ble_send_back(String("AUTH:DEV:") + s_auth_cfg.devices[i].client_id + ":" + s_auth_cfg.devices[i].label);
            }
        }
        peipal_ble_send_back("AUTH:LIST:END");
        return true;
    }

    if (action == "DEL") {
        if (n < 3) { peipal_ble_send_back("AUTH:ERR:BAD_ARGS"); return true; }
        if (!verify_admin_pin_proof(parts[2])) return true;
        String target_id = parts[1];
        bool removed = false;
        for (int i = 0; i < AUTH_MAX_DEVICES; i++) {
            if (s_auth_cfg.devices[i].used && String(s_auth_cfg.devices[i].client_id) == target_id) {
                memset(&s_auth_cfg.devices[i], 0, sizeof(AuthDeviceSlot));
                removed = true;
                break;
            }
        }
        s_session_nonce = generate_random_hex(8);
        if (removed) {
            save_auth_to_nvs();
            peipal_ble_send_back(String("AUTH:OK:DEL:") + target_id);
        } else {
            peipal_ble_send_back("AUTH:ERR:NOT_FOUND");
        }
        return true;
    }

    if (action == "PASSWD") {
        if (n < 4) { peipal_ble_send_back("AUTH:ERR:BAD_ARGS"); return true; }
        String old_proof = parts[1];
        String new_salt = parts[2];
        String new_hash = parts[3];
        new_salt.toLowerCase();
        new_hash.toLowerCase();
        if (!is_valid_hex_str(new_salt, 16) || !is_valid_hex_str(new_hash, 64)) {
            peipal_ble_send_back("AUTH:ERR:BAD_ARGS");
            return true;
        }
        if (!verify_admin_pin_proof(old_proof)) return true;
        strncpy(s_auth_cfg.pin_salt, new_salt.c_str(), sizeof(s_auth_cfg.pin_salt) - 1);
        strncpy(s_auth_cfg.pin_hash, new_hash.c_str(), sizeof(s_auth_cfg.pin_hash) - 1);
        s_session_nonce = generate_random_hex(8);
        save_auth_to_nvs();
        peipal_ble_send_back("AUTH:OK:PASSWD");
        return true;
    }

    peipal_ble_send_back("AUTH:ERR:UNKNOWN");
    return true;
}

void peipal_auth_process_boot_button(int boot_pin) {
    if (boot_pin < 0) return;
    static bool pressing = false;
    static bool triggered = false;
    static uint32_t press_start_ms = 0;

    bool low = (digitalRead(boot_pin) == LOW);
    if (low) {
        if (!pressing) {
            pressing = true;
            triggered = false;
            press_start_ms = millis();
        } else if (!triggered && (millis() - press_start_ms >= BOOT_RESET_HOLD_MS)) {
            triggered = true;
            wipe_auth_in_nvs("BOOT 按键长按 5 秒");
            peipal_ble_send_back("AUTH:OK:WIPE");
        }
    } else {
        pressing = false;
        triggered = false;
    }
}

void peipal_auth_process_serial_console() {
    static String line = "";
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\r' || c == '\n') {
            line.trim();
            if (line.length() > 0) {
                String upper = line;
                upper.toUpperCase();
                if (upper == "UNLOCK_RESET") {
                    wipe_auth_in_nvs("USB 串口 UNLOCK_RESET");
                    peipal_ble_send_back("AUTH:OK:WIPE");
                } else if (upper == "AUTH_STATUS") {
                    Serial.printf("[Auth] init=%d lock=%d authed=%d devices=%d/%d\n",
                                  s_auth_cfg.initialized ? 1 : 0,
                                  s_auth_cfg.lock_enabled ? 1 : 0,
                                  peipal_auth_is_session_authorized() ? 1 : 0,
                                  auth_device_count(), AUTH_MAX_DEVICES);
                }
            }
            line = "";
        } else if (line.length() < 64) {
            line += c;
        }
    }
}
