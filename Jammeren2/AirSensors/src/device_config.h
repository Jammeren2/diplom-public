#pragma once

#include <Arduino.h>

struct DeviceConfig {
  String apiBaseUrl = "https://diplom.example.com/api/v1";
  String wifiSsid;
  String wifiPassword;
  String deviceUuid;
  String accessToken;
  String registeredHardwareHash;

  uint32_t accessTokenExpiresInSec = 0;
  uint32_t accessTokenIssuedAtMs = 0;

  uint32_t sampleIntervalMs = 2000;
  uint32_t publishIntervalMs = 5000;
  uint32_t statusIntervalMs = 10000;
  uint32_t configRefreshIntervalMs = 60000;
  uint8_t mqEnabledMask = 0;

  float batteryDividerRatio = 2.0f;
  float batteryEmptyVoltage = 3.3f;
  float batteryFullVoltage = 4.2f;

  bool buzzerEnabled = false;
  // CO2 buzzer alarm: mirrors the dashboard keys alert_co2_enabled / alert_co2_weak.
  bool co2AlarmEnabled = true;
  uint16_t co2AlarmPpm = 1500;
  bool deviceClaimed = false;
};

void sanitizeConfig(DeviceConfig &config);
uint32_t calculateCrc32(const uint8_t *data, size_t length);
String deviceHardwareIdentity();
String computeHardwareHash(const String &deviceType);
String computeLegacyHardwareHash(const String &ssid, size_t passwordLength);
bool hasWifiCredentials(const DeviceConfig &config);
bool hasFreshAccessToken(const DeviceConfig &config, uint32_t nowMs);

class DeviceConfigStore {
 public:
  bool load(DeviceConfig &config);
  bool save(const DeviceConfig &config);
};
