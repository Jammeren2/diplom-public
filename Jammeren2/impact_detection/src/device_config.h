#pragma once

#include <Arduino.h>

constexpr size_t kMqttHostLength = 64;
constexpr size_t kMqttUserLength = 32;
constexpr size_t kMqttPasswordLength = 64;
constexpr size_t kUuidLength = 40;
constexpr size_t kTopicLength = 128;
constexpr size_t kPayloadLength = 512;

struct DeviceConfig {
  char mqttHost[kMqttHostLength] = "";
  uint16_t mqttPort = 8883;
  char mqttUser[kMqttUserLength] = "";
  char mqttPassword[kMqttPasswordLength] = "";
  char uuid[kUuidLength] = "";
  uint16_t imuFreqHz = 100;
  float lightThresholdG = 1.25f;
  float strongThresholdG = 3.0f;
  bool buzzerEnabled = true;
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
void sanitizeConfig(DeviceConfig &config);

class DeviceConfigStore {
 public:
  void loadDefaults(DeviceConfig &config) const;
  bool load(DeviceConfig &config);
  bool save(const DeviceConfig &config);

 private:
  bool ensureFsReady();

  bool m_fsReady = false;
};
