#pragma once

#include <Arduino.h>

constexpr uint8_t kAirI2cSdaPin = 8;
constexpr uint8_t kAirI2cSclPin = 9;
constexpr uint8_t kAirBmeAddressPrimary = 0x76;
constexpr uint8_t kAirBmeAddressSecondary = 0x77;

constexpr int8_t kBatteryAdcPin = 5;
constexpr float kBatteryDividerRatio = 2.0f;
constexpr float kBatteryEmptyVoltage = 3.30f;
constexpr float kBatteryFullVoltage = 4.20f;

constexpr size_t kMaxMqSensors = 5;

struct MqChannelConfig {
  const char *label;
  int8_t analogPin;
  bool enabledByDefault;
};

// Adjust these pins if your ESP32-C3 board routes ADC channels differently.
constexpr MqChannelConfig kMqChannels[kMaxMqSensors] = {
    {"MQ-1", 0, true},
    {"MQ-2", 1, true},
    {"MQ-3", 2, true},
    {"MQ-4", 3, true},
    {"MQ-5", 4, true},
};

