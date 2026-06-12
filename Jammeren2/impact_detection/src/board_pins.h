#pragma once

#include <Arduino.h>

// Pin map for the ESP32-C3 Super Mini.
//
// Notes on ESP32-C3 GPIO usage:
//  - GPIO6/GPIO7 are used by the reference ICM-45686 wiring (SDA/SCL).
//  - GPIO0..GPIO4 are ADC1 channels, so the battery sense pin must live there.
//  - GPIO2/GPIO8/GPIO9 are strapping pins and GPIO8 is the on-board LED; avoid them
//    for outputs that must be quiet at boot.
//  - GPIO18/GPIO19 are the USB D-/D+ lines (native CDC) and GPIO20/GPIO21 are UART0.
constexpr uint8_t kPinI2cSda = 6;   // ICM-45686 SDA
constexpr uint8_t kPinI2cScl = 7;   // ICM-45686 SCL
constexpr uint8_t kPinNeoPixel = 3; // WS2812 strip data-in
constexpr uint8_t kPinBuzzer = 4;   // passive buzzer (driven by LEDC PWM)
constexpr uint8_t kPinBattery = 1;  // battery divider -> ADC1_CH1 (GPIO3 is now the strip)

// LEDC (hardware PWM) channel dedicated to the buzzer. The tone keeps sounding in
// hardware independently of the CPU, so the buzzer never stutters while the network
// task is blocked inside an HTTP/TLS request.
constexpr uint8_t kBuzzerLedcChannel = 0;
