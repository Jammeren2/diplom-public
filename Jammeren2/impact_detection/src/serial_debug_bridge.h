#pragma once

#include <Arduino.h>

#include <ArduinoJson.h>

#include "device_config.h"
#include "impact_types.h"
#include "transport_events.h"

class SerialDebugBridge {
 public:
  void begin(DeviceConfig &config, ConnectivityEvents &events);
  void loop();

  // Заглушка: в debug-режиме статус не используется
  void setStatus(const ImpactStatusSnapshot &) {}

  bool isWifiWaiting() const;
  bool isApiReady() const;
  int wifiRssi() const;
  int lastStatusCode() const;

  bool getJson(const char *path, JsonDocument &response);
  bool postJson(const char *path, JsonDocument &request, JsonDocument *response = nullptr);

 private:
  void handleIncomingLine(const String &line);

  DeviceConfig *m_config = nullptr;
  ConnectivityEvents *m_events = nullptr;
  String m_buffer;
};
