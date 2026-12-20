#pragma once

#include <Arduino.h>

// 初始化 GBK 字库（优先 LittleFS /gbk_data.bin，未找到则自动降级内置表）
void peipal_init_gbk_data();

// Unicode 码点转 GBK 双字节内码（未命中返回 0）
uint16_t peipal_get_gbk_code(uint32_t codepoint);
