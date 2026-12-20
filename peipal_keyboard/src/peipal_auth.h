#pragma once

#include <Arduino.h>

#define AUTH_MAX_DEVICES 8

extern volatile bool g_auth_lock_enabled_fast;
extern volatile bool g_auth_rx_allow_stop;

void peipal_auth_load_from_nvs();
void peipal_auth_reset_session();
void peipal_auth_sync_fast_flags(bool transition_pending);
bool peipal_auth_is_session_authorized();
void peipal_auth_notify_required_throttled();
void peipal_auth_print_summary();

bool peipal_auth_handle_command(const String &token);
void peipal_auth_process_verify();
void peipal_auth_process_boot_button(int boot_pin);
void peipal_auth_process_serial_console();
