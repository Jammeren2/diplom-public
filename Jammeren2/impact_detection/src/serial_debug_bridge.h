#pragma once

#include <Arduino.h>

#include <ArduinoJson.h>

#include "device_config.h"
#include "transport_events.h"

class SerialDebugBridge {
 public:
  void begin(DeviceConfig &config, ConnectivityEvents &events);
  void loop();

  bool isWifiWaiting() const;
  bool isMqttConnected();
  int wifiRssi() const;

  void refreshSubscriptions();
  bool publishDocument(const char *topic, JsonDocument &document);

 private:
  void handleIncomingLine(const String &line);

  DeviceConfig *m_config = nullptr;
  ConnectivityEvents *m_events = nullptr;
  String m_buffer;
};
