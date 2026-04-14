#include "air_device_config.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

namespace {

constexpr char kConfigPath[] = "/config.json";

template <typename T>
T clampValue(T value, T minValue, T maxValue) {
  if (value < minValue) {
    return minValue;
  }
  if (value > maxValue) {
    return maxValue;
  }
  return value;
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

void sanitizeConfig(AirDeviceConfig &config) {
  config.sampleIntervalMs = clampValue<uint32_t>(config.sampleIntervalMs, 500U, 60000U);
  config.publishIntervalMs = clampValue<uint32_t>(config.publishIntervalMs, config.sampleIntervalMs, 300000U);
  config.statusIntervalMs = clampValue<uint32_t>(config.statusIntervalMs, config.publishIntervalMs, 300000U);
  config.mqEnabledMask &= static_cast<uint8_t>((1U << kMaxMqSensors) - 1U);
  config.batteryDividerRatio = clampValue<float>(config.batteryDividerRatio, 1.0f, 5.0f);
  config.batteryEmptyVoltage = clampValue<float>(config.batteryEmptyVoltage, 2.8f, 4.0f);
  config.batteryFullVoltage = clampValue<float>(config.batteryFullVoltage, 3.6f, 4.4f);

  if (config.batteryFullVoltage <= config.batteryEmptyVoltage) {
    config.batteryFullVoltage = config.batteryEmptyVoltage + 0.5f;
  }

  if (config.mqttPort == 0) {
    config.mqttPort = 8883;
  }
}

void AirDeviceConfigStore::loadDefaults(AirDeviceConfig &config) const {
  config = AirDeviceConfig{};
  sanitizeConfig(config);
}

bool AirDeviceConfigStore::ensureFsReady() {
  if (!m_fsReady) {
    m_fsReady = LittleFS.begin(true);
  }
  return m_fsReady;
}

bool AirDeviceConfigStore::load(AirDeviceConfig &config) {
  loadDefaults(config);

  if (!ensureFsReady() || !LittleFS.exists(kConfigPath)) {
    return false;
  }

  File file = LittleFS.open(kConfigPath, "r");
  if (!file) {
    return false;
  }

  StaticJsonDocument<768> document;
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
  config.sampleIntervalMs = document["sample_interval_ms"] | 2000UL;
  config.publishIntervalMs = document["publish_interval_ms"] | 5000UL;
  config.statusIntervalMs = document["status_interval_ms"] | 10000UL;
  config.mqEnabledMask = document["mq_enabled_mask"] | 0x1FU;
  config.batteryDividerRatio = document["battery_divider_ratio"] | kBatteryDividerRatio;
  config.batteryEmptyVoltage = document["battery_empty_voltage"] | kBatteryEmptyVoltage;
  config.batteryFullVoltage = document["battery_full_voltage"] | kBatteryFullVoltage;

  sanitizeConfig(config);
  return true;
}

bool AirDeviceConfigStore::save(const AirDeviceConfig &config) {
  if (!ensureFsReady()) {
    return false;
  }

  AirDeviceConfig normalized = config;
  sanitizeConfig(normalized);

  StaticJsonDocument<768> document;
  document["mqtt_host"] = normalized.mqttHost;
  document["mqtt_port"] = normalized.mqttPort;
  document["mqtt_user"] = normalized.mqttUser;
  document["mqtt_password"] = normalized.mqttPassword;
  document["uuid"] = normalized.uuid;
  document["sample_interval_ms"] = normalized.sampleIntervalMs;
  document["publish_interval_ms"] = normalized.publishIntervalMs;
  document["status_interval_ms"] = normalized.statusIntervalMs;
  document["mq_enabled_mask"] = normalized.mqEnabledMask;
  document["battery_divider_ratio"] = normalized.batteryDividerRatio;
  document["battery_empty_voltage"] = normalized.batteryEmptyVoltage;
  document["battery_full_voltage"] = normalized.batteryFullVoltage;

  File file = LittleFS.open(kConfigPath, "w");
  if (!file) {
    return false;
  }

  const bool serialized = serializeJson(document, file) > 0;
  file.close();
  return serialized;
}

