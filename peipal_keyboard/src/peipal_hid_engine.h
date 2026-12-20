#pragma once

#include <Arduino.h>
#include "PeiPalCore.h"

#define MOUSE_BTN_NONE   0x00
#define MOUSE_BTN_LEFT   0x01
#define MOUSE_BTN_RIGHT  0x02
#define MOUSE_BTN_MIDDLE 0x04

extern volatile uint32_t g_abort_gen;
extern volatile uint32_t g_seen_gen;

void peipal_hid_bind_hal(const PeiPalHal *hal);
const PeiPalHal *peipal_hid_hal();

bool peipal_delay_abortable(float ms);
void peipal_hid_release_all();
bool peipal_tap_key(uint8_t mod, uint8_t key);
bool peipal_ensure_keyboard_state();
bool peipal_ensure_capslock_off();
void peipal_execute_safe_health_check();

bool peipal_try_execute_key_or_combo(const String &token);
bool peipal_try_execute_mouse_action(const String &token);
void peipal_type_single_char(uint32_t codepoint);
