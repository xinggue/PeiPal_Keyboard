#include "peipal_gbk.h"
#include "gbk_data.h"

#include <LittleFS.h>

static const uint8_t *s_gbk_data_ptr = nullptr;
static size_t s_gbk_data_len = 0;
static uint8_t *s_gbk_fs_buf = nullptr;

void peipal_init_gbk_data() {
    if (LittleFS.begin(true)) {
        if (LittleFS.exists("/gbk_data.bin")) {
            File f = LittleFS.open("/gbk_data.bin", "r");
            if (f) {
                size_t sz = f.size();
                s_gbk_fs_buf = (uint8_t *)malloc(sz);
                if (s_gbk_fs_buf && f.read(s_gbk_fs_buf, sz) == sz) {
                    s_gbk_data_ptr = s_gbk_fs_buf;
                    s_gbk_data_len = sz;
                    Serial.printf("GBK 数据从 LittleFS 加载成功: %u 字节\n", (unsigned)sz);
                    f.close();
                    return;
                }
                f.close();
                if (s_gbk_fs_buf) {
                    free(s_gbk_fs_buf);
                    s_gbk_fs_buf = nullptr;
                }
            }
        }
    }
    s_gbk_data_ptr = GBK_DATA_BUILTIN;
    s_gbk_data_len = GBK_DATA_BUILTIN_LEN;
    Serial.printf("GBK 数据使用内置 flash 数组: %u 字节\n", (unsigned)s_gbk_data_len);
}

struct SpecialGbkEntry {
    uint32_t unicode;
    uint16_t gbk;
};

static const SpecialGbkEntry SPECIAL_GBK_MAP[] PROGMEM = {
    // 1. 常用拉丁扩展与度量 (U+00A0..02FF)
    { 0x00B0, 0xA1E3 }, // °
    { 0x00B1, 0xA1C0 }, // ±
    { 0x00B7, 0xA1A4 }, // ·
    { 0x00D7, 0xA1C1 }, // ×
    { 0x00F7, 0xA1C2 }, // ÷
    { 0x00A7, 0xA1EC }, // §
    { 0x00A4, 0xA1E8 }, // ¤

    // 2. 常用符号、引号与单位 (U+2000..21FF)
    { 0x2014, 0xA1AA }, // —
    { 0x2018, 0xA1AE }, // ‘
    { 0x2019, 0xA1AF }, // ’
    { 0x201C, 0xA1B0 }, // “
    { 0x201D, 0xA1B1 }, // ”
    { 0x2026, 0xA1AD }, // …
    { 0x2030, 0xA1EB }, // ‰
    { 0x2103, 0xA1E6 }, // ℃
    { 0x2116, 0xA1ED }, // №

    // 3. 罗马数字 I ~ XII (U+2160..216B)
    { 0x2160, 0xA2F1 }, { 0x2161, 0xA2F2 }, { 0x2162, 0xA2F3 }, { 0x2163, 0xA2F4 },
    { 0x2164, 0xA2F5 }, { 0x2165, 0xA2F6 }, { 0x2166, 0xA2F7 }, { 0x2167, 0xA2F8 },
    { 0x2168, 0xA2F9 }, { 0x2169, 0xA2FA }, { 0x216A, 0xA2FB }, { 0x216B, 0xA2FC },

    // 4. 数学与逻辑运算符 (U+2200..22FF)
    { 0x221A, 0xA1CC }, // √
    { 0x2234, 0xA1E0 }, // ∴
    { 0x2235, 0xA1DF }, // ∵
    { 0x2248, 0xA1D6 }, // ≈
    { 0x2260, 0xA1D9 }, // ≠
    { 0x2264, 0xA1DC }, // ≤
    { 0x2265, 0xA1DD }, // ≥
    { 0x221E, 0xA1DE }, // ∞

    // 5. 带圈数字 ① ~ ⑩ (U+2460..2469)
    { 0x2460, 0xA2D9 }, { 0x2461, 0xA2DA }, { 0x2462, 0xA2DB }, { 0x2463, 0xA2DC },
    { 0x2464, 0xA2DD }, { 0x2465, 0xA2DE }, { 0x2466, 0xA2DF }, { 0x2467, 0xA2E0 },
    { 0x2468, 0xA2E1 }, { 0x2469, 0xA2E2 },

    // 6. 箭头与杂项符号 (U+2190..26FF)
    { 0x2190, 0xA1FB }, { 0x2191, 0xA1FC }, { 0x2192, 0xA1FA }, { 0x2193, 0xA1FD },
    { 0x25C6, 0xA1F4 }, { 0x25C7, 0xA1F3 }, { 0x25A0, 0xA1F6 }, { 0x25A1, 0xA1F5 },
    { 0x25B2, 0xA1F8 }, { 0x25B3, 0xA1F7 }, { 0x25BC, 0xA88B }, { 0x25BD, 0xA88C },
    { 0x25CE, 0xA1F2 }, { 0x25CF, 0xA1F1 }, { 0x25CB, 0xA1F0 }, { 0x2605, 0xA1EF },
    { 0x2606, 0xA1EE }, { 0x2640, 0xA1E2 }, { 0x2642, 0xA1E1 },

    // 7. 希腊字母
    { 0x0391, 0xA6A1 }, { 0x0392, 0xA6A2 }, { 0x0393, 0xA6A3 }, { 0x0394, 0xA6A4 },
    { 0x0395, 0xA6A5 }, { 0x0396, 0xA6A6 }, { 0x0397, 0xA6A7 }, { 0x0398, 0xA6A8 },
    { 0x0399, 0xA6A9 }, { 0x039A, 0xA6AA }, { 0x039B, 0xA6AB }, { 0x039C, 0xA6AC },
    { 0x039D, 0xA6AD }, { 0x039E, 0xA6AE }, { 0x039F, 0xA6AF }, { 0x03A0, 0xA6B0 },
    { 0x03A1, 0xA6B1 }, { 0x03A3, 0xA6B2 }, { 0x03A4, 0xA6B3 }, { 0x03A5, 0xA6B4 },
    { 0x03A6, 0xA6B5 }, { 0x03A7, 0xA6B6 }, { 0x03A8, 0xA6B7 }, { 0x03A9, 0xA6B8 },
    { 0x03B1, 0xA6C1 }, { 0x03B2, 0xA6C2 }, { 0x03B3, 0xA6C3 }, { 0x03B4, 0xA6C4 },
    { 0x03B5, 0xA6C5 }, { 0x03B6, 0xA6C6 }, { 0x03B7, 0xA6C7 }, { 0x03B8, 0xA6C8 },
    { 0x03B9, 0xA6C9 }, { 0x03BA, 0xA6CA }, { 0x03BB, 0xA6CB }, { 0x03BC, 0xA6CC },
    { 0x03BD, 0xA6CD }, { 0x03BE, 0xA6CE }, { 0x03BF, 0xA6CF }, { 0x03C0, 0xA6D0 },
    { 0x03C1, 0xA6D1 }, { 0x03C3, 0xA6D2 }, { 0x03C4, 0xA6D3 }, { 0x03C5, 0xA6D4 },
    { 0x03C6, 0xA6D5 }, { 0x03C7, 0xA6D6 }, { 0x03C8, 0xA6D7 }, { 0x03C9, 0xA6D8 },
    { 0x00B5, 0xA6CC }, { 0x2126, 0xA6B8 },
};

static uint16_t get_special_gbk(uint32_t codepoint) {
    size_t count = sizeof(SPECIAL_GBK_MAP) / sizeof(SpecialGbkEntry);
    for (size_t i = 0; i < count; i++) {
        if (SPECIAL_GBK_MAP[i].unicode == codepoint) {
            return SPECIAL_GBK_MAP[i].gbk;
        }
    }
    return 0;
}

uint16_t peipal_get_gbk_code(uint32_t codepoint) {
    uint16_t special = get_special_gbk(codepoint);
    if (special > 0) return special;

    if (!s_gbk_data_ptr) return 0;
    size_t idx = 0;

    const uint32_t Z1_START = 0x4E00, Z1_COUNT = 20992;
    const uint32_t Z2_START = 0x3000, Z2_COUNT = 64;
    const size_t ZONE_OFFSET = (Z1_COUNT + Z2_COUNT) * 2;

    if (codepoint >= Z1_START && codepoint < Z1_START + Z1_COUNT) {
        idx = (codepoint - Z1_START) * 2;
    } else if (codepoint >= Z2_START && codepoint < Z2_START + Z2_COUNT) {
        idx = Z1_COUNT * 2 + (codepoint - Z2_START) * 2;
    } else if (codepoint >= 0xFF00 && codepoint < 0xFFF0) {
        idx = ZONE_OFFSET + (codepoint - 0xFF00) * 2;
    } else {
        return 0;
    }

    if (idx + 1 >= s_gbk_data_len) return 0;
    return (uint16_t)s_gbk_data_ptr[idx] | ((uint16_t)s_gbk_data_ptr[idx + 1] << 8);
}
