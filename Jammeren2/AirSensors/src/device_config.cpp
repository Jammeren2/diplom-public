#include "device_config.h"

#include <Preferences.h>

namespace {

constexpr char kPreferencesNamespace[] = "airsensor";
constexpr char kDefaultApiBaseUrl[] = "https://diplom.example.com/api/v1";

uint32_t clampInterval(uint32_t value, uint32_t fallback) {
  constexpr uint32_t kMinIntervalMs = 100;
  constexpr uint32_t kMaxIntervalMs = 600000;

  if (value < kMinIntervalMs || value > kMaxIntervalMs) {
    return fallback;
  }
  return value;
}

float clampFloat(float value, float minValue, float maxValue, float fallback) {
  if (isnan(value) || value < minValue || value > maxValue) {
    return fallback;
  }
  return value;
}

void trimTrailingSlash(String &value) {
  value.trim();
  while (value.length() > 1 && value.endsWith("/")) {
    value.remove(value.length() - 1);
  }
}

}  // namespace

void sanitizeConfig(DeviceConfig &config) {
  config.apiBaseUrl = config.apiBaseUrl.length() > 0 ? config.apiBaseUrl : String(kDefaultApiBaseUrl);
  trimTrailingSlash(config.apiBaseUrl);

  config.wifiSsid.trim();
  config.wifiPassword.trim();
  config.deviceUuid.trim();
  config.accessToken.trim();
  config.registeredHardwareHash.trim();
  config.switchAction.trim();

  config.sampleIntervalMs = clampInterval(config.sampleIntervalMs, 2000);
  config.publishIntervalMs = clampInterval(config.publishIntervalMs, 5000);
  config.statusIntervalMs = clampInterval(config.statusIntervalMs, 10000);
  config.configRefreshIntervalMs = clampInterval(config.configRefreshIntervalMs, 60000);

  if (config.publishIntervalMs < config.sampleIntervalMs) {
    config.publishIntervalMs = config.sampleIntervalMs;
  }
  if (config.statusIntervalMs < config.publishIntervalMs) {
    config.statusIntervalMs = config.publishIntervalMs;
  }
  if (config.configRefreshIntervalMs < config.publishIntervalMs) {
    config.configRefreshIntervalMs = config.publishIntervalMs;
  }

  config.batteryDividerRatio = clampFloat(config.batteryDividerRatio, 0.1f, 20.0f, 2.0f);
  config.batteryEmptyVoltage = clampFloat(config.batteryEmptyVoltage, 2.0f, 4.5f, 3.3f);
  config.batteryFullVoltage = clampFloat(config.batteryFullVoltage, 2.5f, 5.5f, 4.2f);
  if (config.batteryFullVoltage <= config.batteryEmptyVoltage) {
    config.batteryFullVoltage = config.batteryEmptyVoltage + 0.5f;
  }

  config.switchAction.toLowerCase();
  if (config.switchAction == "deep_sleep") {
    config.switchAction = "sleep";
  }

  if (config.switchAction != "sleep" && config.switchAction != "mute_buzzer" && config.switchAction != "none") {
    config.switchAction = "none";
  }
}

uint32_t calculateCrc32(const uint8_t *data, size_t length) {
  uint32_t crc = 0xFFFFFFFFUL;

  for (size_t index = 0; index < length; ++index) {
    crc ^= data[index];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      const uint32_t mask = -(crc & 1U);
      crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
    }
  }

  return ~crc;
}

String computeHardwareHash(const String &ssid, size_t passwordLength) {
  const String seed = ssid + String(passwordLength);
  return String(calculateCrc32(reinterpret_cast<const uint8_t *>(seed.c_str()), seed.length()));
}

bool hasWifiCredentials(const DeviceConfig &config) {
  return config.wifiSsid.length() > 0;
}

bool hasFreshAccessToken(const DeviceConfig &config, uint32_t nowMs) {
  if (config.accessToken.isEmpty() || config.accessTokenIssuedAtMs == 0 || config.accessTokenExpiresInSec == 0) {
    return false;
  }

  const uint32_t expiresAtMs = config.accessTokenIssuedAtMs + (config.accessTokenExpiresInSec * 1000UL);
  constexpr uint32_t kRefreshSkewMs = 30000;
  return expiresAtMs > nowMs + kRefreshSkewMs;
}

bool DeviceConfigStore::load(DeviceConfig &config) {
  config = DeviceConfig{};

  Preferences preferences;
  if (!preferences.begin(kPreferencesNamespace, true)) {
    sanitizeConfig(config);
    return false;
  }

  config.apiBaseUrl = preferences.getString("api_url", kDefaultApiBaseUrl);
  config.wifiSsid = preferences.getString("wifi_ssid", "");
  config.wifiPassword = preferences.getString("wifi_pass", "");
  config.deviceUuid = preferences.getString("device_uuid", "");
  config.accessToken = preferences.getString("access_tok", "");
  config.registeredHardwareHash = preferences.getString("hw_hash", "");

  config.accessTokenExpiresInSec = preferences.getULong("tok_ttl", 0);
  config.sampleIntervalMs = preferences.getULong("sample_ms", 2000);
  config.publishIntervalMs = preferences.getULong("publ_ms", 5000);
  config.statusIntervalMs = preferences.getULong("status_ms", 10000);
  config.configRefreshIntervalMs = preferences.getULong("cfg_ms", 60000);
  config.mqEnabledMask = static_cast<uint8_t>(preferences.getUChar("mq_mask", 0));

  config.batteryDividerRatio = preferences.getFloat("batt_div", 2.0f);
  config.batteryEmptyVoltage = preferences.getFloat("batt_empty", 3.3f);
  config.batteryFullVoltage = preferences.getFloat("batt_full", 4.2f);
  config.buzzerEnabled = preferences.getBool("buzz_en", false);
  config.deviceClaimed = preferences.getBool("claimed", false);
  config.switchAction = preferences.getString("sw_action", "none");

  preferences.end();

  config.accessTokenIssuedAtMs = 0;
  sanitizeConfig(config);
  return true;
}

bool DeviceConfigStore::save(const DeviceConfig &config) {
  DeviceConfig normalized = config;
  sanitizeConfig(normalized);

  Preferences preferences;
  if (!preferences.begin(kPreferencesNamespace, false)) {
    return false;
  }

  preferences.putString("api_url", normalized.apiBaseUrl);
  preferences.putString("wifi_ssid", normalized.wifiSsid);
  preferences.putString("wifi_pass", normalized.wifiPassword);
  preferences.putString("device_uuid", normalized.deviceUuid);
  preferences.putString("access_tok", normalized.accessToken);
  preferences.putString("hw_hash", normalized.registeredHardwareHash);

  preferences.putULong("tok_ttl", normalized.accessTokenExpiresInSec);
  preferences.putULong("sample_ms", normalized.sampleIntervalMs);
  preferences.putULong("publ_ms", normalized.publishIntervalMs);
  preferences.putULong("status_ms", normalized.statusIntervalMs);
  preferences.putULong("cfg_ms", normalized.configRefreshIntervalMs);
  preferences.putUChar("mq_mask", normalized.mqEnabledMask);

  preferences.putFloat("batt_div", normalized.batteryDividerRatio);
  preferences.putFloat("batt_empty", normalized.batteryEmptyVoltage);
  preferences.putFloat("batt_full", normalized.batteryFullVoltage);
  preferences.putBool("buzz_en", normalized.buzzerEnabled);
  preferences.putBool("claimed", normalized.deviceClaimed);
  preferences.putString("sw_action", normalized.switchAction);

  preferences.end();
  return true;
}
