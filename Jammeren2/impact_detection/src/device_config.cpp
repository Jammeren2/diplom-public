#include "device_config.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

namespace {

constexpr char kConfigPath[] = "/config.json";
constexpr char kDefaultApiBaseUrl[] = "https://diplom.example.com/api/v1";
constexpr char kLegacyHttpApiBaseUrl[] = "http://diplom.example.com/api/v1";
constexpr uint16_t kMinimumResponsiveImuFreqHz = 400;
constexpr float kMaximumResponsiveLightThresholdG = 0.75f;
constexpr float kMaximumResponsiveStrongThresholdG = 2.5f;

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

void normalizeApiBaseUrl(char *value, size_t capacity) {
  if (!value || capacity == 0) {
    return;
  }

  if (value[0] == '\0') {
    strncpy(value, kDefaultApiBaseUrl, capacity - 1);
    value[capacity - 1] = '\0';
  } else if (strcmp(value, kLegacyHttpApiBaseUrl) == 0) {
    strncpy(value, kDefaultApiBaseUrl, capacity - 1);
    value[capacity - 1] = '\0';
  }

  const size_t length = strlen(value);
  if (length > 1 && value[length - 1] == '/') {
    value[length - 1] = '\0';
  }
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
  normalizeApiBaseUrl(config.apiBaseUrl, sizeof(config.apiBaseUrl));
  // Fall back to the pre-provisioned identity if no UUID / hardware hash is set (fresh
  // device, or a stale config file that stored empty values).
  if (config.uuid[0] == '\0') {
    copyCString(config.uuid, kDefaultUuid);
  }
  if (config.registeredHardwareHash[0] == '\0') {
    copyCString(config.registeredHardwareHash, kDeviceHardwareHash);
  }
  config.imuFreqHz = nearestSupportedImuFrequency(config.imuFreqHz == 0 ? kDefaultImuFreqHz : config.imuFreqHz);
  if (config.imuFreqHz < kMinimumResponsiveImuFreqHz) {
    config.imuFreqHz = kMinimumResponsiveImuFreqHz;
  }
  config.lightThresholdG = clampf(config.lightThresholdG, 0.2f, kMaximumResponsiveLightThresholdG);
  config.strongThresholdG = clampf(config.strongThresholdG, 0.3f, kMaximumResponsiveStrongThresholdG);

  if (config.strongThresholdG <= config.lightThresholdG) {
    config.strongThresholdG = config.lightThresholdG + 0.5f;
  }
}

void DeviceConfigStore::loadDefaults(DeviceConfig &config) const {
  config = DeviceConfig{};
  sanitizeConfig(config);
}

bool DeviceConfigStore::ensureFsReady() {
  if (!m_fsReady) {
    // formatOnFail=true: on first boot the ESP32 LittleFS partition is unformatted,
    // so format it once instead of failing every save/load.
    m_fsReady = LittleFS.begin(true);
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

  copyCString(config.apiBaseUrl, document["api_base_url"] | kDefaultApiBaseUrl);
  copyCString(config.uuid, document["uuid"] | kDefaultUuid);
  copyCString(config.registeredHardwareHash, document["registered_hardware_hash"] | kDeviceHardwareHash);
  config.imuFreqHz = document["imu_freq"] | kDefaultImuFreqHz;
  config.lightThresholdG = document["light_threshold_g"] | kDefaultLightThresholdG;
  config.strongThresholdG = document["strong_threshold_g"] | kDefaultStrongThresholdG;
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
  document["api_base_url"] = normalized.apiBaseUrl;
  document["uuid"] = normalized.uuid;
  document["registered_hardware_hash"] = normalized.registeredHardwareHash;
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
