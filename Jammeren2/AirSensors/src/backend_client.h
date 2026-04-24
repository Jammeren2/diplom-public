#pragma once

#include <Arduino.h>

#include "device_config.h"

struct AirSample {
  bool envOk = false;
  float temperatureC = NAN;
  float humidityPct = NAN;
  float pressureHpa = NAN;
  int co2Ppm = -1;
  bool batteryOk = false;
  float batteryVoltage = NAN;
  int batteryPercent = -1;
  int rssi = 0;
};

struct StatusSnapshot {
  bool envSensorOk = false;
  bool bme280Ok = false;
  bool scd30Ok = false;
  bool measurementReady = false;
  bool hasBattery = false;
  float batteryVoltage = NAN;
  int batteryPercent = -1;
  int rssi = 0;
  uint32_t uptimeMs = 0;
  uint32_t sampleIntervalMs = 0;
  uint32_t publishIntervalMs = 0;
  uint32_t statusIntervalMs = 0;
  uint8_t mqEnabledMask = 0;
  bool buzzerEnabled = false;
};

class BackendClient {
 public:
  bool registerDevice(DeviceConfig &config);
  bool authenticate(DeviceConfig &config);
  bool fetchRemoteConfig(DeviceConfig &config);
  bool publishAirData(const DeviceConfig &config, const AirSample &sample);
  bool publishAirStatus(const DeviceConfig &config, const StatusSnapshot &status);

  int lastStatusCode() const;
  const String &lastError() const;

 private:
  bool postJson(const String &url, const String *bearerToken, const String &payload, String &responseBody);
  bool getJson(const String &url, const String *bearerToken, String &responseBody);
  void setToken(DeviceConfig &config, const String &token, uint32_t expiresInSec);
  void clearToken(DeviceConfig &config);

  int m_lastStatusCode = 0;
  String m_lastError;
};
