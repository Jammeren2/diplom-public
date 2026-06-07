#pragma once

#include <Arduino.h>

#include "device_config.h"
#include "feedback_controller.h"
#include "imu_monitor.h"
#include "transport_events.h"

#if defined(IMPACT_DEBUG_SERIAL) && IMPACT_DEBUG_SERIAL
#include "serial_debug_bridge.h"
using ActiveTransport = SerialDebugBridge;
#else
#include "connectivity_manager.h"
using ActiveTransport = ConnectivityManager;
#endif

class ImpactApp : public ConnectivityEvents {
 public:
  void setup();
  void loop();

  void onPortalConfigUpdated() override;
  void onRegistrationMessage(JsonObjectConst root) override;
  void onSetupMessage(JsonObjectConst root) override;

 private:
  void fatalErrorLoop(const __FlashStringHelper *message);
  void pollImu();
  void handleProtocol();
  void updateConnectivityStatus();
  void publishRegistration();
  void authenticateDevice();
  void publishHeartbeat();
  void queueImpactEvent(ImpactLevel level, float accelMagnitudeG);
  void publishPendingImpactEvent();
  void pollRemoteSetup();
  void printStatus();
  bool hasFreshAccessToken() const;
  bool shouldDeferBackgroundTraffic() const;
  void scheduleBackgroundAfterAuth();
  void setAccessToken(const char *token, uint32_t expiresInSec);
  void clearAccessToken();
  float readBatteryVoltage() const;
  String hardwareIdentity() const;
  String currentRegistrationHash() const;
  String legacyRegistrationHash() const;
  uint32_t calculateCrc32(const uint8_t *data, size_t length) const;

  DeviceConfig m_config;
  DeviceConfigStore m_configStore;
  FeedbackController m_feedback;
  ImuMonitor m_imu;
  ActiveTransport m_connectivity;

  float m_lastAccelMagnitudeG = 0.0f;
  float m_lastTemperatureC = 0.0f;
  float m_lastBatteryVoltage = 0.0f;

  uint32_t m_lastHeartbeatAtMs = 0;
  uint32_t m_lastRegisterAtMs = 0;
  uint32_t m_lastAuthAtMs = 0;
  uint32_t m_lastImpactPublishAtMs = 0;
  uint32_t m_lastImpactSendAttemptAtMs = 0;
  uint32_t m_lastConfigPollAtMs = 0;
  uint32_t m_lastStatusLogAtMs = 0;
  uint32_t m_lastMotionAtMs = 0;
  uint32_t m_pendingImpactAtMs = 0;
  uint32_t m_accessTokenExpiresAtMs = 0;
  float m_pendingImpactAccelG = 0.0f;
  ImpactLevel m_pendingImpactLevel = ImpactLevel::None;
  bool m_pendingImpactQueued = false;
  bool m_debugRegistrationPublished = false;
};
