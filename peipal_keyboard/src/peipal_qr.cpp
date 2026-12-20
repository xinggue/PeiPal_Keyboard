#include "peipal_qr.h"

#define QR_SILENCE_TIMEOUT_MS  100
#define QR_DEDUP_INTERVAL_MS   1500
#define QR_SESSION_TIMEOUT_MS  30000
#define MAX_QR_PARTS           32

struct QrMultiPartSession {
    bool active;
    String id;
    int total_parts;
    int received_count;
    uint32_t last_time;
    String parts[MAX_QR_PARTS];
    bool part_received[MAX_QR_PARTS];
};

static HardwareSerial *s_qr_serial = nullptr;
static String s_qr_rx_raw = "";
static String s_qr_ready_buf = "";
static uint32_t s_last_qr_byte_time = 0;
static String s_last_scanned_code = "";
static uint32_t s_last_scanned_time = 0;
static QrMultiPartSession s_qr_session = { false, "", 0, 0, 0 };

static void reset_qr_session(const char *reason) {
    if (s_qr_session.active) {
        Serial.printf("[Multi-QR Reset] 会话重置并清空缓存 (原因: %s, 原ID: %s, 已收: %d/%d)\n",
                      reason, s_qr_session.id.c_str(), s_qr_session.received_count, s_qr_session.total_parts);
    }
    s_qr_session.active = false;
    s_qr_session.id = "";
    s_qr_session.total_parts = 0;
    s_qr_session.received_count = 0;
    s_qr_session.last_time = 0;
    for (int p = 0; p < MAX_QR_PARTS; p++) {
        s_qr_session.parts[p] = "";
        s_qr_session.part_received[p] = false;
    }
}

void peipal_qr_init(HardwareSerial *serial, int rx_pin, int tx_pin, uint32_t baudrate) {
    s_qr_serial = serial;
    if (!s_qr_serial) return;
    s_qr_serial->begin(baudrate, SERIAL_8N1, rx_pin, tx_pin);
    Serial.printf("扫码模块串口初始化完成 (RX: GPIO%d, 波特率: %u)\n", rx_pin, (unsigned)baudrate);
}

String peipal_qr_take_buffer() {
    if (s_qr_ready_buf.length() == 0) return "";
    String out = s_qr_ready_buf;
    s_qr_ready_buf = "";
    return out;
}

void peipal_qr_process() {
    if (!s_qr_serial) return;

    if (s_qr_session.active && (millis() - s_qr_session.last_time > QR_SESSION_TIMEOUT_MS)) {
        reset_qr_session("30秒无操作超时");
    }

    while (s_qr_serial->available()) {
        char b = (char)s_qr_serial->read();
        if (b != '\r' && b != '\n') {
            s_qr_rx_raw += b;
        }
        s_last_qr_byte_time = millis();
    }

    if (s_qr_rx_raw.length() > 0 && (millis() - s_last_qr_byte_time >= QR_SILENCE_TIMEOUT_MS)) {
        uint32_t now = millis();
        bool is_duplicate = (s_qr_rx_raw == s_last_scanned_code);
        bool cooldown_active = (now - s_last_scanned_time < QR_DEDUP_INTERVAL_MS);

        if (is_duplicate && cooldown_active) {
            s_qr_rx_raw = "";
            return;
        }

        s_last_scanned_code = s_qr_rx_raw;
        s_last_scanned_time = now;

        bool is_seq_packet = false;
        String seq_id = "";
        int seq_m = 0, seq_n = 0;
        String payload = "";

        if (s_qr_rx_raw.startsWith("<<SEQ:")) {
            int end_tag = s_qr_rx_raw.indexOf(">>");
            if (end_tag != -1) {
                String meta = s_qr_rx_raw.substring(6, end_tag);
                int colon = meta.indexOf(':');
                int slash = meta.indexOf('/');
                if (colon != -1 && slash != -1 && slash > colon) {
                    seq_id = meta.substring(0, colon);
                    seq_id.trim();
                    seq_m = meta.substring(colon + 1, slash).toInt();
                    seq_n = meta.substring(slash + 1).toInt();
                    payload = s_qr_rx_raw.substring(end_tag + 2);

                    if (seq_id.length() > 0 && seq_m >= 1 && seq_n >= 1 &&
                        seq_m <= seq_n && seq_n <= MAX_QR_PARTS) {
                        is_seq_packet = true;
                    }
                }
            }
        }

        if (!is_seq_packet) {
            if (s_qr_session.active) reset_qr_session("收到非分包普通条码");
            s_qr_ready_buf += s_qr_rx_raw;
            Serial.printf("[QR] 普通单码入队 (%d 字节)\n", (int)s_qr_rx_raw.length());
            s_qr_rx_raw = "";
            return;
        }

        if (s_qr_session.active && s_qr_session.id != seq_id) {
            reset_qr_session("新任务ID到达");
        }
        if (!s_qr_session.active) {
            s_qr_session.active = true;
            s_qr_session.id = seq_id;
            s_qr_session.total_parts = seq_n;
            s_qr_session.received_count = 0;
            for (int p = 0; p < MAX_QR_PARTS; p++) {
                s_qr_session.parts[p] = "";
                s_qr_session.part_received[p] = false;
            }
        }

        s_qr_session.last_time = now;
        int slot = seq_m - 1;
        if (!s_qr_session.part_received[slot]) {
            s_qr_session.part_received[slot] = true;
            s_qr_session.received_count++;
        }
        s_qr_session.parts[slot] = payload;

        if (s_qr_session.received_count == s_qr_session.total_parts) {
            String full_text = "";
            for (int p = 0; p < s_qr_session.total_parts; p++) {
                full_text += s_qr_session.parts[p];
            }
            s_qr_ready_buf += full_text;
            Serial.printf("[Multi-QR] %d/%d 集齐入队 (%d 字节)\n",
                          s_qr_session.total_parts, s_qr_session.total_parts, (int)full_text.length());
            reset_qr_session("完成拼装入队");
        }

        s_qr_rx_raw = "";
    }
}
