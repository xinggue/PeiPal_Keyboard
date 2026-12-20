#include "peipal_hid_engine.h"
#include "peipal_config.h"
#include "peipal_gbk.h"

struct KeyMap {
    uint8_t key;
    bool shift;
};

static const PeiPalHal *s_hal = nullptr;
static uint8_t s_current_mouse_btn = MOUSE_BTN_NONE;

volatile uint32_t g_abort_gen = 0;
volatile uint32_t g_seen_gen = 0;

// 小键盘数字 0-9 键码 (USB HID Usage Page 0x07)
static const uint8_t KEYPAD_NUMS[10] = {
    0x62, 0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F, 0x60, 0x61
};

void peipal_hid_bind_hal(const PeiPalHal *hal) {
    s_hal = hal;
    s_current_mouse_btn = MOUSE_BTN_NONE;
}

const PeiPalHal *peipal_hid_hal() {
    return s_hal;
}

static inline void send_key_frame(uint8_t mod, uint8_t k1 = 0, uint8_t k2 = 0, uint8_t k3 = 0,
                                  uint8_t k4 = 0, uint8_t k5 = 0, uint8_t k6 = 0) {
    if (s_hal && s_hal->send_key_report) {
        s_hal->send_key_report(mod, k1, k2, k3, k4, k5, k6);
    }
}

static inline void send_mouse_frame(uint8_t btn, int8_t dx = 0, int8_t dy = 0, int8_t wheel = 0) {
    s_current_mouse_btn = btn;
    if (s_hal && s_hal->send_mouse_rel) {
        s_hal->send_mouse_rel(btn, dx, dy, wheel);
    }
}

void peipal_hid_release_all() {
    send_key_frame(MOD_NONE);
    s_current_mouse_btn = MOUSE_BTN_NONE;
    if (s_hal && s_hal->release_all_mouse) {
        s_hal->release_all_mouse();
    } else if (s_hal && s_hal->send_mouse_rel) {
        s_hal->send_mouse_rel(MOUSE_BTN_NONE, 0, 0, 0);
    }
}

bool peipal_delay_abortable(float ms) {
    if (ms <= 0.0f) return true;
    uint32_t total_us = (uint32_t)(ms * 1000.0f);
    uint32_t elapsed = 0;
    while (elapsed < total_us) {
        if (g_seen_gen != g_abort_gen) return false;
        uint32_t step = (total_us - elapsed > 5000) ? 5000 : (total_us - elapsed);
        if (step >= 1000) {
            delay(step / 1000);
            delayMicroseconds(step % 1000);
        } else {
            delayMicroseconds(step);
        }
        elapsed += step;
    }
    return (g_seen_gen == g_abort_gen);
}

// ==============================================================================
// 基础单键与修饰键敲击
// ==============================================================================
bool peipal_tap_key(uint8_t mod, uint8_t key) {
    if (g_seen_gen != g_abort_gen) return false;
    send_key_frame(mod, key);
    if (!peipal_delay_abortable(g_timing.tap_press_ms)) {
        send_key_frame(MOD_NONE);
        return false;
    }
    send_key_frame(MOD_NONE);
    return peipal_delay_abortable(g_timing.tap_release_ms);
}

static bool tap_fast_key(uint8_t mod, uint8_t key, float press_ms, float gap_ms) {
    if (g_seen_gen != g_abort_gen) return false;
    send_key_frame(mod, key);
    if (!peipal_delay_abortable(press_ms)) {
        send_key_frame(MOD_NONE);
        return false;
    }
    send_key_frame(MOD_NONE);
    return peipal_delay_abortable(gap_ms);
}

static bool tap_enter_key() {
    if (g_seen_gen != g_abort_gen) return false;
    send_key_frame(MOD_NONE, 0x28);
    if (!peipal_delay_abortable(g_timing.enter_press_ms)) {
        send_key_frame(MOD_NONE);
        return false;
    }
    send_key_frame(MOD_NONE);
    return peipal_delay_abortable(g_timing.enter_release_ms);
}

static bool tap_tab_key() {
    if (g_seen_gen != g_abort_gen) return false;
    send_key_frame(MOD_NONE, 0x2B);
    if (!peipal_delay_abortable(g_timing.tab_press_ms)) {
        send_key_frame(MOD_NONE);
        return false;
    }
    send_key_frame(MOD_NONE);
    return peipal_delay_abortable(g_timing.tab_release_ms);
}

static bool tap_shift_key(uint8_t key) {
    if (g_seen_gen != g_abort_gen) return false;
    send_key_frame(MOD_SHIFT);
    if (!peipal_delay_abortable(g_timing.shift_press_ms)) {
        send_key_frame(MOD_NONE);
        return false;
    }
    send_key_frame(MOD_SHIFT, key);
    if (!peipal_delay_abortable(g_timing.tap_press_ms)) {
        send_key_frame(MOD_NONE);
        return false;
    }
    send_key_frame(MOD_SHIFT);
    if (!peipal_delay_abortable(g_timing.shift_release_ms)) {
        send_key_frame(MOD_NONE);
        return false;
    }
    send_key_frame(MOD_NONE);
    return peipal_delay_abortable(g_timing.tap_release_ms);
}

// ==============================================================================
// 键盘指示灯闭环自愈与长文本防粘滞自检
// ==============================================================================
bool peipal_ensure_keyboard_state() {
    if (!s_hal || !s_hal->read_host_leds) return false;
    for (int i = 0; i < 4; i++) {
        bool num = false, caps = false;
        if (!s_hal->read_host_leds(num, caps)) {
            return false;
        }
        if (num && !caps) return true;
        if (!num) {
            peipal_tap_key(MOD_NONE, 0x53); // NumLock
            peipal_delay_abortable(30.0f);
        }
        if (caps) {
            peipal_tap_key(MOD_NONE, 0x39); // CapsLock
            peipal_delay_abortable(30.0f);
        }
    }
    return true;
}

bool peipal_ensure_capslock_off() {
    if (!s_hal || !s_hal->read_host_leds) return false;
    for (int i = 0; i < 4; i++) {
        bool num = false, caps = false;
        if (!s_hal->read_host_leds(num, caps)) return false;
        if (!caps) return true;
        peipal_tap_key(MOD_NONE, 0x39); // 熄灭 CapsLock，防止大写 VUC/VGB 失效
        peipal_delay_abortable(30.0f);
    }
    return true;
}

void peipal_execute_safe_health_check() {
    if (g_seen_gen != g_abort_gen) return;

    // 1. 防粘滞硬重置释放栅栏
    if (g_timing.fence_auto >= 0.5f) {
        send_key_frame(MOD_NONE);
        peipal_delay_abortable(15.0f);
    }

    // 2. 静默探针：仅 Windows Alt 模式下扶正 NumLock；微软拼音 V 模式下确保 CapsLock 关
    if (s_hal && s_hal->read_host_leds && g_timing.numlock_auto >= 0.5f) {
        bool num = false, caps = false;
        if (s_hal->read_host_leds(num, caps)) {
            if (is_windows_alt_input_mode() && !num) {
                peipal_tap_key(MOD_NONE, 0x53);
                peipal_delay_abortable(20.0f);
            } else if (is_windows_mspy_v_mode() && caps) {
                peipal_tap_key(MOD_NONE, 0x39);
                peipal_delay_abortable(20.0f);
            }
        }
    }

    // 3. 闭环翻转握手 (默认关闭)
    if (g_timing.shake_auto >= 0.5f && s_hal && s_hal->read_host_leds) {
        bool num = false, caps = false;
        if (s_hal->read_host_leds(num, caps)) {
            peipal_tap_key(MOD_NONE, 0x39);
            peipal_delay_abortable(15.0f);
            peipal_tap_key(MOD_NONE, 0x39);
            peipal_delay_abortable(15.0f);
        }
    }
}

// ==============================================================================
// 8 种免驱 USB-HID 多编码输入底层实现
// ==============================================================================
static uint8_t get_hex_main_keycode(uint8_t nibble) {
    if (nibble == 0) return 0x27;
    if (nibble <= 9) return (uint8_t)(0x1E + (nibble - 1));
    if (nibble <= 15) return (uint8_t)(0x04 + (nibble - 10));
    return 0;
}

static bool send_alt_code(uint16_t number) {
    if (g_seen_gen != g_abort_gen) return false;
    char digits[6];
    snprintf(digits, sizeof(digits), "%05u", (unsigned)number);

    send_key_frame(MOD_ALT);
    if (!peipal_delay_abortable(g_timing.alt_hold_ms)) {
        send_key_frame(MOD_NONE);
        return false;
    }

    for (int i = 0; i < 5; i++) {
        if (g_seen_gen != g_abort_gen) {
            send_key_frame(MOD_NONE);
            return false;
        }
        uint8_t key = KEYPAD_NUMS[digits[i] - '0'];
        send_key_frame(MOD_ALT, key);
        if (!peipal_delay_abortable(g_timing.alt_digit_press)) {
            send_key_frame(MOD_NONE);
            return false;
        }
        send_key_frame(MOD_ALT);
        float wait_ms = (i == 4) ? g_timing.alt_release_ms : g_timing.alt_digit_release;
        if (!peipal_delay_abortable(wait_ms)) {
            send_key_frame(MOD_NONE);
            return false;
        }
    }

    send_key_frame(MOD_NONE);
    return peipal_delay_abortable(g_timing.alt_release_ms);
}

static bool send_win_unicode_hex(uint32_t codepoint) {
    if (g_seen_gen != g_abort_gen || codepoint > 0xFFFF) return false;
    uint8_t nibbles[4] = {
        (uint8_t)((codepoint >> 12) & 0x0F),
        (uint8_t)((codepoint >> 8) & 0x0F),
        (uint8_t)((codepoint >> 4) & 0x0F),
        (uint8_t)(codepoint & 0x0F)
    };

    float hold_ms  = g_timing.alt_hold_ms;
    float press_ms = g_timing.alt_digit_press;
    float rel_ms   = g_timing.alt_digit_release;
    float end_ms   = g_timing.alt_release_ms;

    send_key_frame(MOD_ALT);
    if (!peipal_delay_abortable(hold_ms)) { send_key_frame(MOD_NONE); return false; }

    // 小键盘 '+' (0x57)
    send_key_frame(MOD_ALT, 0x57);
    if (!peipal_delay_abortable(press_ms)) { send_key_frame(MOD_NONE); return false; }
    send_key_frame(MOD_ALT);
    if (!peipal_delay_abortable(rel_ms)) { send_key_frame(MOD_NONE); return false; }

    for (int i = 0; i < 4; i++) {
        if (g_seen_gen != g_abort_gen) { send_key_frame(MOD_NONE); return false; }
        uint8_t n = nibbles[i];
        uint8_t key = (n <= 9) ? KEYPAD_NUMS[n] : (uint8_t)(0x04 + (n - 10));
        send_key_frame(MOD_ALT, key);
        if (!peipal_delay_abortable(press_ms)) { send_key_frame(MOD_NONE); return false; }
        send_key_frame(MOD_ALT);
        if (!peipal_delay_abortable(i == 3 ? end_ms : rel_ms)) { send_key_frame(MOD_NONE); return false; }
    }

    send_key_frame(MOD_NONE);
    return peipal_delay_abortable(end_ms);
}

static bool send_linux_unicode_hex(uint32_t codepoint) {
    if (g_seen_gen != g_abort_gen || codepoint > 0x10FFFF) return false;
    char hex[8];
    if (codepoint > 0xFFFF) snprintf(hex, sizeof(hex), "%x", (unsigned)codepoint);
    else snprintf(hex, sizeof(hex), "%04x", (unsigned)codepoint);

    float hold_ms  = g_timing.alt_hold_ms;
    float press_ms = g_timing.alt_digit_press;
    float rel_ms   = g_timing.alt_digit_release;
    float end_ms   = g_timing.alt_release_ms;

    if (!tap_fast_key(MOD_CTRL | MOD_SHIFT, 0x18, press_ms, hold_ms)) return false;

    for (size_t i = 0; hex[i] != '\0'; i++) {
        char ch = hex[i];
        uint8_t nibble = (ch >= '0' && ch <= '9') ? (uint8_t)(ch - '0') : (uint8_t)(10 + (ch - 'a'));
        if (!tap_fast_key(MOD_NONE, get_hex_main_keycode(nibble), press_ms, rel_ms)) return false;
    }

    return tap_fast_key(MOD_NONE, 0x2C, press_ms, end_ms); // Space 提交
}

static bool send_macos_unicode_hex(uint32_t codepoint) {
    if (g_seen_gen != g_abort_gen || codepoint > 0x10FFFF) return false;
    uint8_t nibbles[8];
    int count = 4;

    if (codepoint <= 0xFFFF) {
        nibbles[0] = (uint8_t)((codepoint >> 12) & 0x0F);
        nibbles[1] = (uint8_t)((codepoint >> 8) & 0x0F);
        nibbles[2] = (uint8_t)((codepoint >> 4) & 0x0F);
        nibbles[3] = (uint8_t)(codepoint & 0x0F);
    } else {
        uint32_t u = codepoint - 0x10000;
        uint16_t hi = (uint16_t)(0xD800 | (u >> 10));
        uint16_t lo = (uint16_t)(0xDC00 | (u & 0x3FF));
        nibbles[0] = (uint8_t)((hi >> 12) & 0x0F);
        nibbles[1] = (uint8_t)((hi >> 8) & 0x0F);
        nibbles[2] = (uint8_t)((hi >> 4) & 0x0F);
        nibbles[3] = (uint8_t)(hi & 0x0F);
        nibbles[4] = (uint8_t)((lo >> 12) & 0x0F);
        nibbles[5] = (uint8_t)((lo >> 8) & 0x0F);
        nibbles[6] = (uint8_t)((lo >> 4) & 0x0F);
        nibbles[7] = (uint8_t)(lo & 0x0F);
        count = 8;
    }

    float hold_ms  = g_timing.alt_hold_ms;
    float press_ms = g_timing.alt_digit_press;
    float rel_ms   = g_timing.alt_digit_release;
    float end_ms   = g_timing.alt_release_ms;

    send_key_frame(MOD_ALT);
    if (!peipal_delay_abortable(hold_ms)) { send_key_frame(MOD_NONE); return false; }

    for (int i = 0; i < count; i++) {
        if (g_seen_gen != g_abort_gen) { send_key_frame(MOD_NONE); return false; }
        uint8_t key = get_hex_main_keycode(nibbles[i]);
        send_key_frame(MOD_ALT, key);
        if (!peipal_delay_abortable(press_ms)) { send_key_frame(MOD_NONE); return false; }
        send_key_frame(MOD_ALT);
        if (!peipal_delay_abortable(i == count - 1 ? end_ms : rel_ms)) { send_key_frame(MOD_NONE); return false; }
    }

    send_key_frame(MOD_NONE);
    return peipal_delay_abortable(end_ms);
}

// 微软拼音 V 模式公共发送器：prefix ("vuc" 或 "vgb") + 小写十六进制 + Space 上屏
static bool send_win_mspy_v_sequence(const uint8_t prefix_keys[3], const char *hex) {
    if (g_seen_gen != g_abort_gen) return false;
    float press_ms = g_timing.alt_digit_press;
    float rel_ms   = g_timing.alt_digit_release;
    float hold_ms  = g_timing.alt_hold_ms;
    float end_ms   = g_timing.alt_release_ms;

    // 1. 依次敲前缀 (v u c 或 v g b)
    for (int i = 0; i < 3; i++) {
        if (!tap_fast_key(MOD_NONE, prefix_keys[i], press_ms, rel_ms)) return false;
    }

    // 2. 依次敲十六进制内码
    for (size_t i = 0; hex[i] != '\0'; i++) {
        char ch = hex[i];
        uint8_t nibble = (ch >= '0' && ch <= '9') ? (uint8_t)(ch - '0') : (uint8_t)(10 + (ch - 'a'));
        float gap = (hex[i + 1] == '\0') ? hold_ms : rel_ms;
        if (!tap_fast_key(MOD_NONE, get_hex_main_keycode(nibble), press_ms, gap)) return false;
    }

    // 3. Space (0x2C) 确认第 1 候选上屏
    return tap_fast_key(MOD_NONE, 0x2C, press_ms, end_ms);
}

// 模式 6: 微软拼音 V 模式 vuc (Unicode 十六进制，完全绕过 Alt+小键盘乱码)
static bool send_win_mspy_vuc(uint32_t codepoint) {
    if (codepoint > 0x10FFFF) return false;
    static const uint8_t PREFIX_VUC[3] = { 0x19, 0x18, 0x06 }; // 'v', 'u', 'c'
    char hex[8];
    if (codepoint > 0xFFFF) snprintf(hex, sizeof(hex), "%x", (unsigned)codepoint);
    else snprintf(hex, sizeof(hex), "%04x", (unsigned)codepoint);
    return send_win_mspy_v_sequence(PREFIX_VUC, hex);
}

// 模式 7: 微软拼音 V 模式 vgb (GBK 十六进制，缺字无缝回退至 vuc)
static bool send_win_mspy_vgb(uint32_t codepoint) {
    uint16_t gbk = peipal_get_gbk_code(codepoint);
    if (gbk > 0) {
        static const uint8_t PREFIX_VGB[3] = { 0x19, 0x0A, 0x05 }; // 'v', 'g', 'b'
        char hex[8];
        snprintf(hex, sizeof(hex), "%04x", (unsigned)gbk);
        return send_win_mspy_v_sequence(PREFIX_VGB, hex);
    }
    return send_win_mspy_vuc(codepoint);
}

// ==============================================================================
// ASCII 与功能键映射表
// ==============================================================================
static KeyMap get_ascii_keymap(char c) {
    if (c >= 'a' && c <= 'z') return { (uint8_t)(0x04 + (c - 'a')), false };
    if (c >= 'A' && c <= 'Z') return { (uint8_t)(0x04 + (c - 'A')), true };
    if (c >= '1' && c <= '9') return { (uint8_t)(0x1E + (c - '1')), false };
    if (c == '0') return { 0x27, false };
    if (c == ' ') return { 0x2C, false };

    switch (c) {
        case '!': return { 0x1E, true };
        case '@': return { 0x1F, true };
        case '#': return { 0x20, true };
        case '$': return { 0x21, true };
        case '%': return { 0x22, true };
        case '^': return { 0x23, true };
        case '&': return { 0x24, true };
        case '*': return { 0x25, true };
        case '(': return { 0x26, true };
        case ')': return { 0x27, true };
        case '-': return { 0x2D, false };
        case '_': return { 0x2D, true };
        case '=': return { 0x2E, false };
        case '+': return { 0x2E, true };
        case '[': return { 0x2F, false };
        case '{': return { 0x2F, true };
        case ']': return { 0x30, false };
        case '}': return { 0x30, true };
        case '\\': return { 0x31, false };
        case '|': return { 0x31, true };
        case ';': return { 0x33, false };
        case ':': return { 0x33, true };
        case '\'': return { 0x34, false };
        case '"': return { 0x34, true };
        case '`': return { 0x35, false };
        case '~': return { 0x35, true };
        case ',': return { 0x36, false };
        case '<': return { 0x36, true };
        case '.': return { 0x37, false };
        case '>': return { 0x37, true };
        case '/': return { 0x38, false };
        case '?': return { 0x38, true };
        default:  return { 0, false };
    }
}

static uint8_t get_single_keycode(const String &name) {
    if (name == "BS" || name == "BACKSPACE") return 0x2A;
    if (name == "TAB") return 0x2B;
    if (name == "ENTER" || name == "RETURN") return 0x28;
    if (name == "ESC" || name == "ESCAPE") return 0x29;
    if (name == "DEL" || name == "DELETE") return 0x4C;
    if (name == "SPACE") return 0x2C;
    if (name == "INSERT" || name == "INS") return 0x49;
    if (name == "UP") return 0x52;
    if (name == "DOWN") return 0x51;
    if (name == "LEFT") return 0x50;
    if (name == "RIGHT") return 0x4F;
    if (name == "PAGEUP" || name == "PGUP") return 0x4B;
    if (name == "PAGEDOWN" || name == "PGDN") return 0x4E;
    if (name == "HOME") return 0x4A;
    if (name == "END") return 0x4D;
    if (name == "NUMLOCK" || name == "NUM") return 0x53;
    if (name == "CAPSLOCK" || name == "CAPS") return 0x39;
    if (name == "SCROLLLOCK" || name == "SCROLL") return 0x47;
    if (name == "PRTSC" || name == "PRINT") return 0x46;
    if (name == "PAUSE") return 0x48;

    if (name.startsWith("F") && name.length() <= 3) {
        int fNum = name.substring(1).toInt();
        if (fNum >= 1 && fNum <= 12) return (uint8_t)(0x3A + (fNum - 1));
    }

    if (name.length() == 1) {
        char ch = name[0];
        if (ch >= 'A' && ch <= 'Z') return (uint8_t)(0x04 + (ch - 'A'));
        if (ch >= 'a' && ch <= 'z') return (uint8_t)(0x04 + (ch - 'a'));
        if (ch >= '1' && ch <= '9') return (uint8_t)(0x1E + (ch - '1'));
        if (ch == '0') return 0x27;
    }
    return 0;
}

bool peipal_try_execute_key_or_combo(const String &token) {
    if (!token.startsWith("{") || !token.endsWith("}")) return false;
    String raw = token.substring(1, token.length() - 1);
    raw.trim();
    raw.toUpperCase();
    if (raw.isEmpty()) return false;

    if (raw.startsWith("DONE") || raw.startsWith("CFG") || raw.startsWith("NAME") ||
        raw.startsWith("AUTH") || raw.startsWith("DELAY") ||
        raw.startsWith("CLICK") || raw.startsWith("LCLICK") || raw.startsWith("RCLICK") ||
        raw.startsWith("MCLICK") || raw.startsWith("DBLCLICK") || raw.startsWith("DOUBLE") ||
        raw.startsWith("SCROLL") || raw.startsWith("WHEEL") || raw.startsWith("MOVE") ||
        raw.startsWith("MOUSE") || raw.startsWith("LDOWN") || raw.startsWith("LUP") ||
        raw.startsWith("RDOWN") || raw.startsWith("RUP") || raw.startsWith("MDOWN") ||
        raw.startsWith("MUP") || raw.startsWith("CORNER") || raw.startsWith("RESET_MOUSE")) {
        return false;
    }

    uint8_t mod = MOD_NONE;
    uint8_t key = 0;

    int start = 0;
    while (start < raw.length()) {
        int plusIdx = raw.indexOf('+', start);
        if (plusIdx == -1) plusIdx = raw.length();
        String part = raw.substring(start, plusIdx);
        part.trim();
        start = plusIdx + 1;

        if (part == "CTRL" || part == "LCTRL" || part == "RCTRL") mod |= MOD_CTRL;
        else if (part == "ALT" || part == "LALT" || part == "RALT") mod |= MOD_ALT;
        else if (part == "SHIFT" || part == "LSHIFT" || part == "RSHIFT") mod |= MOD_SHIFT;
        else if (part == "WIN" || part == "CMD" || part == "META") mod |= MOD_WIN;
        else {
            uint8_t kc = get_single_keycode(part);
            if (kc != 0) key = kc;
        }
    }

    if (mod != MOD_NONE || key != 0) {
        if (mod == MOD_NONE && key == 0x28) return tap_enter_key();
        if (mod == MOD_NONE && key == 0x2B) return tap_tab_key();
        peipal_tap_key(mod, key);
        return true;
    }
    return false;
}

// ==============================================================================
// 鼠标动作执行引擎
// ==============================================================================
static bool tap_mouse_button(uint8_t btn) {
    if (g_seen_gen != g_abort_gen) return false;
    send_mouse_frame(btn, 0, 0, 0);
    if (!peipal_delay_abortable(g_timing.tap_press_ms)) {
        send_mouse_frame(MOUSE_BTN_NONE, 0, 0, 0);
        return false;
    }
    send_mouse_frame(MOUSE_BTN_NONE, 0, 0, 0);
    return peipal_delay_abortable(g_timing.tap_release_ms);
}

static bool tap_mouse_double_click(uint8_t btn) {
    if (!tap_mouse_button(btn)) return false;
    if (!peipal_delay_abortable(60.0f)) return false;
    return tap_mouse_button(btn);
}

static bool move_mouse_rel(int8_t x, int8_t y, int8_t wheel = 0) {
    if (g_seen_gen != g_abort_gen) return false;
    send_mouse_frame(s_current_mouse_btn, x, y, wheel);
    return peipal_delay_abortable(g_timing.tap_release_ms);
}

static bool reset_mouse_to_corner(uint8_t corner = 0) {
    int8_t step_x = (corner == 1 || corner == 3) ? 120 : -120;
    int8_t step_y = (corner == 2 || corner == 3) ? 120 : -120;
    for (int k = 0; k < 35; k++) {
        if (g_seen_gen != g_abort_gen) return false;
        send_mouse_frame(s_current_mouse_btn, step_x, step_y, 0);
        if (!peipal_delay_abortable(4.0f)) return false;
    }
    return peipal_delay_abortable(15.0f);
}

static bool move_mouse_large(int dx, int dy) {
    if (g_seen_gen != g_abort_gen) return false;
    while (dx != 0 || dy != 0) {
        if (g_seen_gen != g_abort_gen) return false;
        int step_x = constrain(dx, -100, 100);
        int step_y = constrain(dy, -100, 100);
        dx -= step_x;
        dy -= step_y;
        send_mouse_frame(s_current_mouse_btn, (int8_t)step_x, (int8_t)step_y, 0);
        if (dx != 0 || dy != 0) {
            if (!peipal_delay_abortable(4.0f)) return false;
        }
    }
    return peipal_delay_abortable(g_timing.tap_release_ms);
}

bool peipal_try_execute_mouse_action(const String &token) {
    if (!token.startsWith("{") || !token.endsWith("}")) return false;
    String raw = token.substring(1, token.length() - 1);
    raw.trim();
    String upper = raw;
    upper.toUpperCase();
    if (upper.isEmpty()) return false;

    if (upper == "CLICK" || upper == "LCLICK" || upper == "LEFT_CLICK" || upper == "MOUSE_LEFT")
        return tap_mouse_button(MOUSE_BTN_LEFT);
    if (upper == "RCLICK" || upper == "RIGHT_CLICK" || upper == "MOUSE_RIGHT")
        return tap_mouse_button(MOUSE_BTN_RIGHT);
    if (upper == "MCLICK" || upper == "MID_CLICK" || upper == "MIDDLE_CLICK" || upper == "MOUSE_MIDDLE")
        return tap_mouse_button(MOUSE_BTN_MIDDLE);
    if (upper == "DBLCLICK" || upper == "DOUBLE_CLICK" || upper == "DOUBLECLICK" || upper == "LDBLCLICK")
        return tap_mouse_double_click(MOUSE_BTN_LEFT);

    if (upper == "LDOWN" || upper == "LEFT_DOWN" || upper == "CLICK_DOWN") {
        send_mouse_frame(s_current_mouse_btn | MOUSE_BTN_LEFT, 0, 0, 0);
        return peipal_delay_abortable(g_timing.tap_press_ms);
    }
    if (upper == "RDOWN" || upper == "RIGHT_DOWN") {
        send_mouse_frame(s_current_mouse_btn | MOUSE_BTN_RIGHT, 0, 0, 0);
        return peipal_delay_abortable(g_timing.tap_press_ms);
    }
    if (upper == "MDOWN" || upper == "MID_DOWN" || upper == "MIDDLE_DOWN") {
        send_mouse_frame(s_current_mouse_btn | MOUSE_BTN_MIDDLE, 0, 0, 0);
        return peipal_delay_abortable(g_timing.tap_press_ms);
    }
    if (upper == "LUP" || upper == "LEFT_UP" || upper == "CLICK_UP") {
        send_mouse_frame(s_current_mouse_btn & ~MOUSE_BTN_LEFT, 0, 0, 0);
        return peipal_delay_abortable(g_timing.tap_release_ms);
    }
    if (upper == "RUP" || upper == "RIGHT_UP") {
        send_mouse_frame(s_current_mouse_btn & ~MOUSE_BTN_RIGHT, 0, 0, 0);
        return peipal_delay_abortable(g_timing.tap_release_ms);
    }
    if (upper == "MUP" || upper == "MID_UP" || upper == "MIDDLE_UP") {
        send_mouse_frame(s_current_mouse_btn & ~MOUSE_BTN_MIDDLE, 0, 0, 0);
        return peipal_delay_abortable(g_timing.tap_release_ms);
    }
    if (upper == "MOUSE_UP") {
        send_mouse_frame(MOUSE_BTN_NONE, 0, 0, 0);
        return peipal_delay_abortable(g_timing.tap_release_ms);
    }

    if (upper.startsWith("SCROLL:") || upper.startsWith("WHEEL:")) {
        int val = constrain(upper.substring(upper.indexOf(':') + 1).toInt(), -127, 127);
        if (val != 0) move_mouse_rel(0, 0, (int8_t)val);
        return true;
    }

    if (upper == "RESET_MOUSE" || upper == "CORNER:TL" || upper == "CORNER:TOP_LEFT" || upper == "CORNER_TL")
        return reset_mouse_to_corner(0);
    if (upper == "CORNER:TR" || upper == "CORNER:TOP_RIGHT" || upper == "CORNER_TR")
        return reset_mouse_to_corner(1);
    if (upper == "CORNER:BL" || upper == "CORNER:BOTTOM_LEFT" || upper == "CORNER_BL")
        return reset_mouse_to_corner(2);
    if (upper == "CORNER:BR" || upper == "CORNER:BOTTOM_RIGHT" || upper == "CORNER_BR")
        return reset_mouse_to_corner(3);

    if (upper.startsWith("MOVE:") || upper.startsWith("MOUSE_MOVE:")) {
        String params = upper.substring(upper.indexOf(':') + 1);
        int comma = params.indexOf(',');
        if (comma != -1) {
            return move_mouse_large(params.substring(0, comma).toInt(), params.substring(comma + 1).toInt());
        }
    }
    if (upper.startsWith("MOVE_TO:")) {
        String params = upper.substring(upper.indexOf(':') + 1);
        int comma = params.indexOf(',');
        if (comma != -1) {
            if (!reset_mouse_to_corner(0)) return false;
            return move_mouse_large(params.substring(0, comma).toInt(), params.substring(comma + 1).toInt());
        }
    }
    if (upper.startsWith("CLICK_AT:")) {
        String params = upper.substring(upper.indexOf(':') + 1);
        int comma = params.indexOf(',');
        if (comma != -1) {
            if (!reset_mouse_to_corner(0)) return false;
            if (!move_mouse_large(params.substring(0, comma).toInt(), params.substring(comma + 1).toInt())) return false;
            return tap_mouse_button(MOUSE_BTN_LEFT);
        }
    }
    if (upper.startsWith("RCLICK_AT:")) {
        String params = upper.substring(upper.indexOf(':') + 1);
        int comma = params.indexOf(',');
        if (comma != -1) {
            if (!reset_mouse_to_corner(0)) return false;
            if (!move_mouse_large(params.substring(0, comma).toInt(), params.substring(comma + 1).toInt())) return false;
            return tap_mouse_button(MOUSE_BTN_RIGHT);
        }
    }
    if (upper.startsWith("DBLCLICK_AT:")) {
        String params = upper.substring(upper.indexOf(':') + 1);
        int comma = params.indexOf(',');
        if (comma != -1) {
            if (!reset_mouse_to_corner(0)) return false;
            if (!move_mouse_large(params.substring(0, comma).toInt(), params.substring(comma + 1).toInt())) return false;
            return tap_mouse_double_click(MOUSE_BTN_LEFT);
        }
    }
    if (upper.startsWith("CLICK_TR:")) {
        String params = upper.substring(upper.indexOf(':') + 1);
        int comma = params.indexOf(',');
        if (comma != -1) {
            if (!reset_mouse_to_corner(1)) return false;
            if (!move_mouse_large(params.substring(0, comma).toInt(), params.substring(comma + 1).toInt())) return false;
            return tap_mouse_button(MOUSE_BTN_LEFT);
        }
    }
    return false;
}

// ==============================================================================
// 统一单字符分发引擎 (8 种编码模式)
// ==============================================================================
void peipal_type_single_char(uint32_t codepoint) {
    if (g_seen_gen != g_abort_gen) return;

    if (codepoint == 0x0A || codepoint == 0x0D) {
        tap_enter_key();
        return;
    }
    if (codepoint == 0x09) {
        tap_tab_key();
        return;
    }

    // 1. Windows Alt 模式 (0/1/2) 且开启防输入法：ASCII 走 Alt 码
    if (is_windows_alt_input_mode() && g_timing.alt_ascii >= 0.5f &&
        codepoint >= 0x20 && codepoint <= 0x7E) {
        send_alt_code((uint16_t)codepoint);
        if (g_timing.ascii_gap_ms > 0.0f) peipal_delay_abortable(g_timing.ascii_gap_ms);
        return;
    }

    // 2. 微软拼音 V 模式 (6/7) 且开启防输入法：英文字母与符号走 vuc (完全不依赖 Alt 码)，数字与空格直出
    if (is_windows_mspy_v_mode() && g_timing.alt_ascii >= 0.5f &&
        codepoint >= 0x21 && codepoint <= 0x7E &&
        !(codepoint >= '0' && codepoint <= '9')) {
        send_win_mspy_vuc(codepoint);
        if (g_timing.ascii_gap_ms > 0.0f) peipal_delay_abortable(g_timing.ascii_gap_ms);
        return;
    }

    // 3. 常规 ASCII 物理按键
    if (codepoint < 0x80) {
        KeyMap km = get_ascii_keymap((char)codepoint);
        if (km.key != 0) {
            if (km.shift) tap_shift_key(km.key);
            else peipal_tap_key(MOD_NONE, km.key);
            if (g_timing.ascii_gap_ms > 0.0f) peipal_delay_abortable(g_timing.ascii_gap_ms);
        }
        return;
    }

    // 4. 按编码模式分发非 ASCII 字符
    switch (g_timing.input_mode) {
        case INPUT_MODE_ASCII_ONLY:
            Serial.printf("纯英文模式跳过非 ASCII 字符: U+%04X\n", (unsigned)codepoint);
            return;

        case INPUT_MODE_WIN_UNICODE_DEC:
            if (codepoint <= 0xFFFF) {
                send_alt_code((uint16_t)codepoint);
                if (g_timing.cjk_gap_ms > 0.0f) peipal_delay_abortable(g_timing.cjk_gap_ms);
                return;
            }
            Serial.printf("Windows Unicode 十进制跳过超 BMP 字符: U+%04X\n", (unsigned)codepoint);
            return;

        case INPUT_MODE_WIN_UNICODE_HEX:
            if (codepoint <= 0xFFFF) {
                send_win_unicode_hex(codepoint);
                if (g_timing.cjk_gap_ms > 0.0f) peipal_delay_abortable(g_timing.cjk_gap_ms);
                return;
            }
            Serial.printf("Windows Unicode 十六进制跳过超 BMP 字符: U+%04X\n", (unsigned)codepoint);
            return;

        case INPUT_MODE_LINUX_UNICODE:
            send_linux_unicode_hex(codepoint);
            if (g_timing.cjk_gap_ms > 0.0f) peipal_delay_abortable(g_timing.cjk_gap_ms);
            return;

        case INPUT_MODE_MACOS_UNICODE:
            send_macos_unicode_hex(codepoint);
            if (g_timing.cjk_gap_ms > 0.0f) peipal_delay_abortable(g_timing.cjk_gap_ms);
            return;

        case INPUT_MODE_WIN_MSPY_VUC:
            send_win_mspy_vuc(codepoint);
            if (g_timing.cjk_gap_ms > 0.0f) peipal_delay_abortable(g_timing.cjk_gap_ms);
            return;

        case INPUT_MODE_WIN_MSPY_VGB:
            send_win_mspy_vgb(codepoint);
            if (g_timing.cjk_gap_ms > 0.0f) peipal_delay_abortable(g_timing.cjk_gap_ms);
            return;

        case INPUT_MODE_WIN_GBK:
        default: {
            uint16_t gbk = peipal_get_gbk_code(codepoint);
            if (gbk > 0) {
                send_alt_code(gbk);
                if (g_timing.cjk_gap_ms > 0.0f) peipal_delay_abortable(g_timing.cjk_gap_ms);
                return;
            }
            if (codepoint == 0x00B2) {
                peipal_type_single_char('^');
                peipal_type_single_char('2');
                return;
            }
            if (codepoint == 0x00B3) {
                peipal_type_single_char('^');
                peipal_type_single_char('3');
                return;
            }
            Serial.printf("跳过未识别字符: U+%04X\n", (unsigned)codepoint);
            return;
        }
    }
}
