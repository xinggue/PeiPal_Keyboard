#pragma once

#include <Arduino.h>

void peipal_qr_init(HardwareSerial *serial, int rx_pin, int tx_pin, uint32_t baudrate);
void peipal_qr_process();
String peipal_qr_take_buffer();
