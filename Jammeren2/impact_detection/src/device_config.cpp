#include "device_config.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

namespace {

constexpr char kConfigPath[] = "/config.json";

float clampf(float value, float minValue, float maxValue) {
  if (value < minValue) {
    return minValue;
  }
  if (value > maxValue) {
    return maxValue;
  }
  return value;
}

uint16_t nearestSupportedImuFrequency(uint16_t requestedHz) {
  constexpr uint16_t kSupportedFrequencies[] = {1, 3, 6, 12, 25, 50, 100, 200, 400, 800};
  uint16_t bestHz = kSupportedFrequencies[0];
  uint16_t bestDistance = static_cast<uint16_t>(abs(static_cast<int>(requestedHz) - static_cast<int>(bestHz)));

  for (const uint16_t frequency : kSupportedFrequencies) {
    const uint16_t distance = static_cast<uint16_t>(abs(static_cast<int>(requestedHz) - static_cast<int>(frequency)));
    if (distance < bestDistance) {
      bestHz = frequency;
      bestDistance = distance;
    }
  }

  return bestHz;
}

}  // namespace

bool equalsIgnoreCase(const char *left, const char *right) {
  if (!left || !right) {
    return false;
  }

  while (*left && *right) {
    if (tolower(static_cast<unsigned char>(*left)) != tolower(static_cast<unsigned char>(*right))) {
      return false;
    }
    ++left;
    ++right;
  }

  return *left == '\0' && *right == '\0';
}

void sanitizeConfig(DeviceConfig &config) {
  config.imuFreqHz = nearestSupportedImuFrequency(config.imuFreqHz == 0 ? 100 : config.imuFreqHz);
  config.lightThresholdG = clampf(config.lightThresholdG, 0.2f, 12.0f);
  config.strongThresholdG = clampf(config.strongThresholdG, 0.3f, 16.0f);

  if (config.strongThresholdG <= config.lightThresholdG) {
    config.strongThresholdG = config.lightThresholdG + 0.5f;
  }

  if (config.mqttPort == 0) {
    config.mqttPort = 8883;
  }
}

void DeviceConfigStore::loadDefaults(DeviceConfig &config) const {
  config = DeviceConfig{};
  sanitizeConfig(config);
}

bool DeviceConfigStore::ensureFsReady() {
  if (!m_fsReady) {
    m_fsReady = LittleFS.begin();
  }
  return m_fsReady;
}

bool DeviceConfigStore::load(DeviceConfig &config) {
  loadDefaults(config);

  if (!ensureFsReady() || !LittleFS.exists(kConfigPath)) {
    return false;
  }

  File file = LittleFS.open(kConfigPath, "r");
  if (!file) {
    return false;
  }

  StaticJsonDocument<512> document;
  const DeserializationError error = deserializeJson(document, file);
  file.close();

  if (error) {
    return false;
  }

  copyCString(config.mqttHost, document["mqtt_host"] | "");
  config.mqttPort = document["mqtt_port"] | 8883;
  copyCString(config.mqttUser, document["mqtt_user"] | "");
  copyCString(config.mqttPassword, document["mqtt_password"] | "");
  copyCString(config.uuid, document["uuid"] | "");
  config.imuFreqHz = document["imu_freq"] | 100;
  config.lightThresholdG = document["light_threshold_g"] | 1.25f;
  config.strongThresholdG = document["strong_threshold_g"] | 3.0f;
  config.buzzerEnabled = document["buzzer_enabled"] | true;

  sanitizeConfig(config);
  return true;
}

bool DeviceConfigStore::save(const DeviceConfig &config) {
  if (!ensureFsReady()) {
    return false;
  }

  DeviceConfig normalized = config;
  sanitizeConfig(normalized);

  StaticJsonDocument<512> document;
  document["mqtt_host"] = normalized.mqttHost;
  document["mqtt_port"] = normalized.mqttPort;
  document["mqtt_user"] = normalized.mqttUser;
  document["mqtt_password"] = normalized.mqttPassword;
  document["uuid"] = normalized.uuid;
  document["imu_freq"] = normalized.imuFreqHz;
  document["light_threshold_g"] = normalized.lightThresholdG;
  document["strong_threshold_g"] = normalized.strongThresholdG;
  document["buzzer_enabled"] = normalized.buzzerEnabled;

  File file = LittleFS.open(kConfigPath, "w");
  if (!file) {
    return false;
  }

  const bool serialized = serializeJson(document, file) > 0;
  file.close();
  return serialized;
}
