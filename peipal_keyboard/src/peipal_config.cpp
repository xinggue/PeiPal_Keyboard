#include "peipal_config.h"
#include "peipal_ble.h"

#include <Preferences.h>
#if __has_include(<esp_mac.h>)
#include <esp_mac.h>
#else
#include <esp_system.h>
#endif
#include <math.h>

static const TimingConfig DEFAULT_TIMING = {
    20.0f,  // tap_press_ms
    20.0f,  // tap_release_ms
    20.0f,  // shift_press_ms
    20.0f,  // shift_release_ms
    2.0f,   // alt_hold_ms
    2.0f,   // alt_digit_press
    2.0f,   // alt_digit_release
    2.0f,   // alt_release_ms
    20.0f,  // enter_press_ms
    20.0f,  // enter_release_ms
    20.0f,  // tab_press_ms
    20.0f,  // tab_release_ms
    20.0f,  // ascii_gap_ms
    2.0f,   // cjk_gap_ms
    1.0f,   // numlock_auto
    1.0f,   // alt_ascii
    1.0f,   // fence_auto
    0.0f,   // shake_auto
    15.0f,  // check_interval
    INPUT_MODE_WIN_GBK
};

TimingConfig g_timing = DEFAULT_TIMING;
String g_current_ble_name = "";

static Preferences s_prefs;

bool is_windows_alt_input_mode() {
    return g_timing.input_mode == INPUT_MODE_WIN_GBK ||
           g_timing.input_mode == INPUT_MODE_WIN_UNICODE_DEC ||
           g_timing.input_mode == INPUT_MODE_WIN_UNICODE_HEX;
}

bool is_windows_mspy_v_mode() {
    return g_timing.input_mode == INPUT_MODE_WIN_MSPY_VUC ||
           g_timing.input_mode == INPUT_MODE_WIN_MSPY_VGB;
}

String peipal_get_chip_id_hex() {
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_BT);
    char buf[16];
    snprintf(buf, sizeof(buf), "%02X%02X%02X", mac[3], mac[4], mac[5]);
    return String(buf);
}

String peipal_get_default_ble_name() {
    return String(BLE_DEFAULT_DEVICE_PREFIX) + "_" + peipal_get_chip_id_hex();
}

bool peipal_is_valid_ble_name(const String &name) {
    if (name.length() == 0 || name.length() > BLE_NAME_MAX_BYTES) return false;
    for (size_t i = 0; i < name.length(); i++) {
        char ch = name[i];
        if (ch == '{' || ch == '}' || ch == '\r' || ch == '\n') return false;
    }
    return true;
}

static float clamp_val(float v, float min_v, float max_v, float def_v) {
    if (isnan(v) || isinf(v)) return def_v;
    if (v < min_v) return min_v;
    if (v > max_v) return max_v;
    return v;
}

void peipal_clamp_timing(TimingConfig &t) {
    t.tap_press_ms      = clamp_val(t.tap_press_ms, 0.0f, 2000.0f, DEFAULT_TIMING.tap_press_ms);
    t.tap_release_ms    = clamp_val(t.tap_release_ms, 0.0f, 2000.0f, DEFAULT_TIMING.tap_release_ms);
    t.shift_press_ms    = clamp_val(t.shift_press_ms, 0.0f, 2000.0f, DEFAULT_TIMING.shift_press_ms);
    t.shift_release_ms  = clamp_val(t.shift_release_ms, 0.0f, 2000.0f, DEFAULT_TIMING.shift_release_ms);
    t.alt_hold_ms       = clamp_val(t.alt_hold_ms, 0.0f, 2000.0f, DEFAULT_TIMING.alt_hold_ms);
    t.alt_digit_press   = clamp_val(t.alt_digit_press, 0.0f, 2000.0f, DEFAULT_TIMING.alt_digit_press);
    t.alt_digit_release = clamp_val(t.alt_digit_release, 0.0f, 2000.0f, DEFAULT_TIMING.alt_digit_release);
    t.alt_release_ms    = clamp_val(t.alt_release_ms, 0.0f, 2000.0f, DEFAULT_TIMING.alt_release_ms);
    t.enter_press_ms    = clamp_val(t.enter_press_ms, 0.0f, 2000.0f, DEFAULT_TIMING.enter_press_ms);
    t.enter_release_ms  = clamp_val(t.enter_release_ms, 0.0f, 2000.0f, DEFAULT_TIMING.enter_release_ms);
    t.tab_press_ms      = clamp_val(t.tab_press_ms, 0.0f, 2000.0f, DEFAULT_TIMING.tab_press_ms);
    t.tab_release_ms    = clamp_val(t.tab_release_ms, 0.0f, 2000.0f, DEFAULT_TIMING.tab_release_ms);
    t.ascii_gap_ms      = clamp_val(t.ascii_gap_ms, 0.0f, 2000.0f, DEFAULT_TIMING.ascii_gap_ms);
    t.cjk_gap_ms        = clamp_val(t.cjk_gap_ms, 0.0f, 2000.0f, DEFAULT_TIMING.cjk_gap_ms);
    t.numlock_auto      = (t.numlock_auto >= 0.5f) ? 1.0f : 0.0f;
    t.alt_ascii         = (t.alt_ascii >= 0.5f) ? 1.0f : 0.0f;
    t.fence_auto        = (t.fence_auto >= 0.5f) ? 1.0f : 0.0f;
    t.shake_auto        = (t.shake_auto >= 0.5f) ? 1.0f : 0.0f;
    t.check_interval    = clamp_val(t.check_interval, 0.0f, 500.0f, DEFAULT_TIMING.check_interval);
    if (t.input_mode < 0 || t.input_mode > INPUT_MODE_MAX) {
        t.input_mode = INPUT_MODE_WIN_GBK;
    }
}

String peipal_describe_timing() {
    char buf[480];
    snprintf(buf, sizeof(buf),
        "tap_press_ms=%.1f tap_release_ms=%.1f shift_press_ms=%.1f shift_release_ms=%.1f "
        "alt_hold_ms=%.1f alt_digit_press=%.1f alt_digit_release=%.1f alt_release_ms=%.1f "
        "enter_press_ms=%.1f enter_release_ms=%.1f tab_press_ms=%.1f tab_release_ms=%.1f "
        "ascii_gap_ms=%.1f cjk_gap_ms=%.1f numlock_auto=%.0f alt_ascii=%.0f "
        "fence_auto=%.0f shake_auto=%.0f check_interval=%.0f input_mode=%d",
        g_timing.tap_press_ms, g_timing.tap_release_ms, g_timing.shift_press_ms, g_timing.shift_release_ms,
        g_timing.alt_hold_ms, g_timing.alt_digit_press, g_timing.alt_digit_release, g_timing.alt_release_ms,
        g_timing.enter_press_ms, g_timing.enter_release_ms, g_timing.tab_press_ms, g_timing.tab_release_ms,
        g_timing.ascii_gap_ms, g_timing.cjk_gap_ms, g_timing.numlock_auto, g_timing.alt_ascii,
        g_timing.fence_auto, g_timing.shake_auto, g_timing.check_interval, g_timing.input_mode);
    return String(buf);
}

void peipal_load_timing_from_nvs() {
    s_prefs.begin("timing", true);
    g_timing.tap_press_ms      = s_prefs.getFloat("tap_press", DEFAULT_TIMING.tap_press_ms);
    g_timing.tap_release_ms    = s_prefs.getFloat("tap_rel", DEFAULT_TIMING.tap_release_ms);
    g_timing.shift_press_ms    = s_prefs.getFloat("shift_press", DEFAULT_TIMING.shift_press_ms);
    g_timing.shift_release_ms  = s_prefs.getFloat("shift_rel", DEFAULT_TIMING.shift_release_ms);
    g_timing.alt_hold_ms       = s_prefs.getFloat("alt_hold", DEFAULT_TIMING.alt_hold_ms);
    g_timing.alt_digit_press   = s_prefs.getFloat("alt_d_press", DEFAULT_TIMING.alt_digit_press);
    g_timing.alt_digit_release = s_prefs.getFloat("alt_d_rel", DEFAULT_TIMING.alt_digit_release);
    g_timing.alt_release_ms    = s_prefs.getFloat("alt_rel", DEFAULT_TIMING.alt_release_ms);
    g_timing.enter_press_ms    = s_prefs.getFloat("enter_press", DEFAULT_TIMING.enter_press_ms);
    g_timing.enter_release_ms  = s_prefs.getFloat("enter_rel", DEFAULT_TIMING.enter_release_ms);
    g_timing.tab_press_ms      = s_prefs.getFloat("tab_press", DEFAULT_TIMING.tab_press_ms);
    g_timing.tab_release_ms    = s_prefs.getFloat("tab_rel", DEFAULT_TIMING.tab_release_ms);
    g_timing.ascii_gap_ms      = s_prefs.getFloat("ascii_gap", DEFAULT_TIMING.ascii_gap_ms);
    g_timing.cjk_gap_ms        = s_prefs.getFloat("cjk_gap", DEFAULT_TIMING.cjk_gap_ms);
    g_timing.numlock_auto      = s_prefs.getFloat("numlock_auto", DEFAULT_TIMING.numlock_auto);
    g_timing.alt_ascii         = s_prefs.getFloat("alt_ascii", DEFAULT_TIMING.alt_ascii);
    g_timing.fence_auto        = s_prefs.getFloat("fence_auto", DEFAULT_TIMING.fence_auto);
    g_timing.shake_auto        = s_prefs.getFloat("shake_auto", DEFAULT_TIMING.shake_auto);
    g_timing.check_interval    = s_prefs.getFloat("check_int", DEFAULT_TIMING.check_interval);
    g_timing.input_mode        = s_prefs.getInt("input_mode", DEFAULT_TIMING.input_mode);
    s_prefs.end();

    peipal_clamp_timing(g_timing);
}

void peipal_save_timing_to_nvs() {
    s_prefs.begin("timing", false);
    s_prefs.putFloat("tap_press", g_timing.tap_press_ms);
    s_prefs.putFloat("tap_rel", g_timing.tap_release_ms);
    s_prefs.putFloat("shift_press", g_timing.shift_press_ms);
    s_prefs.putFloat("shift_rel", g_timing.shift_release_ms);
    s_prefs.putFloat("alt_hold", g_timing.alt_hold_ms);
    s_prefs.putFloat("alt_d_press", g_timing.alt_digit_press);
    s_prefs.putFloat("alt_d_rel", g_timing.alt_digit_release);
    s_prefs.putFloat("alt_rel", g_timing.alt_release_ms);
    s_prefs.putFloat("enter_press", g_timing.enter_press_ms);
    s_prefs.putFloat("enter_rel", g_timing.enter_release_ms);
    s_prefs.putFloat("tab_press", g_timing.tab_press_ms);
    s_prefs.putFloat("tab_rel", g_timing.tab_release_ms);
    s_prefs.putFloat("ascii_gap", g_timing.ascii_gap_ms);
    s_prefs.putFloat("cjk_gap", g_timing.cjk_gap_ms);
    s_prefs.putFloat("numlock_auto", g_timing.numlock_auto);
    s_prefs.putFloat("alt_ascii", g_timing.alt_ascii);
    s_prefs.putFloat("fence_auto", g_timing.fence_auto);
    s_prefs.putFloat("shake_auto", g_timing.shake_auto);
    s_prefs.putFloat("check_int", g_timing.check_interval);
    s_prefs.putInt("input_mode", g_timing.input_mode);
    s_prefs.end();
}

void peipal_load_ble_name_from_nvs() {
    s_prefs.begin("device_cfg", true);
    String saved = s_prefs.getString("name", "");
    s_prefs.end();

    if (peipal_is_valid_ble_name(saved)) {
        g_current_ble_name = saved;
    } else {
        g_current_ble_name = peipal_get_default_ble_name();
    }
}

bool peipal_save_ble_name_to_nvs(const String &newName) {
    s_prefs.begin("device_cfg", false);
    size_t written = s_prefs.putString("name", newName);
    s_prefs.end();
    if (written == 0) return false;
    g_current_ble_name = newName;
    return true;
}

void peipal_reset_ble_name_in_nvs() {
    s_prefs.begin("device_cfg", false);
    s_prefs.remove("name");
    s_prefs.end();
    g_current_ble_name = peipal_get_default_ble_name();
}

bool peipal_handle_name_command(const String &token) {
    String upper = token;
    upper.toUpperCase();

    if (upper == "{NAME?}") {
        peipal_ble_send_back(String("NAME:") + g_current_ble_name);
        return true;
    }
    if (upper == "{NAMERESET}") {
        peipal_reset_ble_name_in_nvs();
        peipal_ble_send_back(String("NAME:RESET:") + g_current_ble_name);
        return true;
    }
    if (upper.startsWith("{NAME:") && upper.endsWith("}")) {
        String newName = token.substring(6, token.length() - 1);
        newName.trim();
        if (!peipal_is_valid_ble_name(newName)) {
            peipal_ble_send_back("NAME:ERR:INVALID_LENGTH");
            return true;
        }
        if (peipal_save_ble_name_to_nvs(newName)) {
            peipal_ble_send_back(String("NAME:OK:") + newName);
            Serial.printf("蓝牙名称已更新并写入 NVS: \"%s\" (重新上电后生效)\n", newName.c_str());
        } else {
            peipal_ble_send_back("NAME:ERR:NVS_FAIL");
        }
        return true;
    }
    return false;
}

bool peipal_handle_cfg_command(const String &raw_token) {
    String token = raw_token;
    token.trim();
    String upper = token;
    upper.toUpperCase();

    if (upper == "{CFG?}") {
        peipal_ble_send_back(String("CFG:") + peipal_describe_timing());
        return true;
    }
    if (upper == "{CFGSAVE}") {
        peipal_clamp_timing(g_timing);
        peipal_save_timing_to_nvs();
        peipal_ble_send_back("CFG:SAVED");
        return true;
    }
    if (upper == "{CFGRESET}") {
        g_timing = DEFAULT_TIMING;
        peipal_clamp_timing(g_timing);
        peipal_save_timing_to_nvs();
        peipal_ble_send_back("CFG:RESET");
        return true;
    }

    if (!upper.startsWith("{CFG:") || !upper.endsWith("}")) return false;
    String body = token.substring(token.indexOf(':') + 1, token.length() - 1);
    body.trim();
    int start = 0;
    int updated = 0;

    while (start < body.length()) {
        int space = body.indexOf(' ', start);
        if (space == -1) space = body.length();
        String pair = body.substring(start, space);
        pair.trim();
        start = space + 1;
        if (pair.isEmpty()) continue;

        int eq = pair.indexOf('=');
        if (eq == -1) continue;
        String k = pair.substring(0, eq);
        k.trim();
        k.toLowerCase();
        float v = pair.substring(eq + 1).toFloat();

        if (k == "tap_press_ms")          { g_timing.tap_press_ms = v; updated++; }
        else if (k == "tap_release_ms")   { g_timing.tap_release_ms = v; updated++; }
        else if (k == "shift_press_ms")   { g_timing.shift_press_ms = v; updated++; }
        else if (k == "shift_release_ms") { g_timing.shift_release_ms = v; updated++; }
        else if (k == "alt_hold_ms")      { g_timing.alt_hold_ms = v; updated++; }
        else if (k == "alt_digit_press")  { g_timing.alt_digit_press = v; updated++; }
        else if (k == "alt_digit_release"){ g_timing.alt_digit_release = v; updated++; }
        else if (k == "alt_release_ms")   { g_timing.alt_release_ms = v; updated++; }
        else if (k == "enter_press_ms")   { g_timing.enter_press_ms = v; updated++; }
        else if (k == "enter_release_ms") { g_timing.enter_release_ms = v; updated++; }
        else if (k == "tab_press_ms")     { g_timing.tab_press_ms = v; updated++; }
        else if (k == "tab_release_ms")   { g_timing.tab_release_ms = v; updated++; }
        else if (k == "ascii_gap_ms")     { g_timing.ascii_gap_ms = v; updated++; }
        else if (k == "cjk_gap_ms")       { g_timing.cjk_gap_ms = v; updated++; }
        else if (k == "key_press_ms") {
            g_timing.tap_press_ms = v;
            g_timing.shift_press_ms = v;
            g_timing.enter_press_ms = v;
            g_timing.tab_press_ms = v;
            updated++;
        } else if (k == "key_gap_ms") {
            g_timing.tap_release_ms = v;
            g_timing.shift_release_ms = v;
            g_timing.enter_release_ms = v;
            g_timing.tab_release_ms = v;
            updated++;
        }
        else if (k == "numlock_auto")     { g_timing.numlock_auto = v; updated++; }
        else if (k == "alt_ascii")        { g_timing.alt_ascii = v; updated++; }
        else if (k == "fence_auto")       { g_timing.fence_auto = v; updated++; }
        else if (k == "shake_auto")       { g_timing.shake_auto = v; updated++; }
        else if (k == "check_interval")   { g_timing.check_interval = v; updated++; }
        else if (k == "input_mode")       { g_timing.input_mode = (int)(v + 0.5f); updated++; }
    }

    peipal_clamp_timing(g_timing);
    peipal_ble_send_back(String("CFG:OK:") + updated);
    return true;
}
