#pragma once

#include <Arduino.h>

#include <ArduinoJson.h>

#include "air_device_config.h"
#include "air_transport_events.h"

class AirSerialDebugBridge {
 public:
  void begin(AirDeviceConfig &config, ConnectivityEvents &events);
  void loop();

  bool isWifiWaiting() const;
  bool isMqttConnected();
  int wifiRssi() const;

  void refreshSubscriptions();
  bool publishDocument(const char *topic, JsonDocument &document);

 private:
  void handleIncomingLine(const String &line);

  AirDeviceConfig *m_config = nullptr;
  ConnectivityEvents *m_events = nullptr;
  String m_buffer;
};

