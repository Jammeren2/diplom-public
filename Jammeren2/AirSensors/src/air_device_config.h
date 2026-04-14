#pragma once

#include <Arduino.h>

#include "air_hardware_profile.h"

constexpr size_t kMqttHostLength = 64;
constexpr size_t kMqttUserLength = 32;
constexpr size_t kMqttPasswordLength = 64;
constexpr size_t kUuidLength = 40;
constexpr size_t kTopicLength = 128;
constexpr size_t kPayloadLength = 1536;

struct AirDeviceConfig {
  char mqttHost[kMqttHostLength] = "";
  uint16_t mqttPort = 8883;
  char mqttUser[kMqttUserLength] = "";
  char mqttPassword[kMqttPasswordLength] = "";
  char uuid[kUuidLength] = "";
  uint32_t sampleIntervalMs = 2000;
  uint32_t publishIntervalMs = 5000;
  uint32_t statusIntervalMs = 10000;
  uint8_t mqEnabledMask = 0x1F;
  float batteryDividerRatio = kBatteryDividerRatio;
  float batteryEmptyVoltage = kBatteryEmptyVoltage;
  float batteryFullVoltage = kBatteryFullVoltage;
};

template <size_t N>
inline void copyCString(char (&destination)[N], const char *source) {
  if (!source) {
    destination[0] = '\0';
    return;
  }

  strncpy(destination, source, N - 1);
  destination[N - 1] = '\0';
}

bool equalsIgnoreCase(const char *left, const char *right);
void sanitizeConfig(AirDeviceConfig &config);

class AirDeviceConfigStore {
 public:
  void loadDefaults(AirDeviceConfig &config) const;
  bool load(AirDeviceConfig &config);
  bool save(const AirDeviceConfig &config);

 private:
  bool ensureFsReady();

  bool m_fsReady = false;
};

