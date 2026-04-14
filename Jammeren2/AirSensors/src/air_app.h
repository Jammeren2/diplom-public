#pragma once

#include <Arduino.h>

#include "air_device_config.h"
#include "air_station.h"
#include "air_transport_events.h"

#if defined(AIR_DEBUG_SERIAL) && AIR_DEBUG_SERIAL
#include "air_serial_debug_bridge.h"
using ActiveTransport = AirSerialDebugBridge;
#else
#include "air_connectivity_manager.h"
using ActiveTransport = AirConnectivityManager;
#endif

class AirApp : public ConnectivityEvents {
 public:
  void setup();
  void loop();

  void onPortalConfigUpdated() override;
  void onRegistrationMessage(JsonObjectConst root) override;
  void onSetupMessage(JsonObjectConst root) override;

 private:
  void handleProtocol();
  void publishRegistration();
  void publishData();
  void publishStatus();
  void printStatus();
  bool isMqEnabled(size_t index) const;
  uint8_t activeMqCount() const;
  uint32_t currentRegistrationHash() const;
  uint32_t calculateCrc32(const uint8_t *data, size_t length) const;
  uint32_t shortDeviceId() const;

  AirDeviceConfig m_config;
  AirDeviceConfigStore m_configStore;
  AirStation m_station;
  ActiveTransport m_connectivity;

  uint32_t m_lastRegisterAtMs = 0;
  uint32_t m_lastDataPublishAtMs = 0;
  uint32_t m_lastStatusPublishAtMs = 0;
  uint32_t m_lastStatusLogAtMs = 0;
  bool m_debugRegistrationPublished = false;
};

