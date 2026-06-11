#pragma once

#include <Arduino.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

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

// ImpactApp runs as two FreeRTOS tasks on the ESP32-C3:
//
//   * the real-time task owns the IMU (I2C) and the FeedbackController (NeoPixel +
//     LEDC buzzer). It polls, detects impacts and drives the feedback every ~1 ms.
//   * the network task owns the transport (Wi-Fi + HTTP/TLS) and the backend
//     protocol (registration, auth, heartbeat, impact upload, config poll).
//
// The real-time task has the higher priority, so even when the network task blocks
// for seconds inside an HTTP/TLS request the buzzer and LED keep responding. The two
// tasks communicate through a small mutex-guarded shared state plus a handful of
// 32-bit scalars that are atomic to read/write on the RISC-V core.
class ImpactApp : public ConnectivityEvents {
 public:
  void setup();
  void loop();

  void onPortalConfigUpdated() override;
  void onRegistrationMessage(JsonObjectConst root) override;
  void onSetupMessage(JsonObjectConst root) override;

 private:
  // Scalar subset of DeviceConfig the real-time task needs every iteration. Copied
  // out under the mutex so it never reads a half-updated DeviceConfig.
  struct RealtimeConfig {
    uint16_t imuFreqHz = kDefaultImuFreqHz;
    float lightThresholdG = kDefaultLightThresholdG;
    float strongThresholdG = kDefaultStrongThresholdG;
    bool buzzerEnabled = true;
  };

  static void realtimeTaskTrampoline(void *arg);
  static void networkTaskTrampoline(void *arg);
  void realtimeTask();
  void networkTask();
  void realtimeStep();
  void networkStep();
  void syncRealtimeConfig();

  void fatalErrorLoop(const __FlashStringHelper *message);
  void scanWifiNetworks();
  void logBackendResolution();
  void pollImu();
  void handleProtocol();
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
  static uint32_t chipId();

  DeviceConfig m_config;
  DeviceConfigStore m_configStore;
  FeedbackController m_feedback;
  ImuMonitor m_imu;
  ActiveTransport m_connectivity;

  SemaphoreHandle_t m_stateMutex = nullptr;
  TaskHandle_t m_realtimeTaskHandle = nullptr;
  TaskHandle_t m_networkTaskHandle = nullptr;

  RealtimeConfig m_rt;  // owned by the real-time task (refreshed via syncRealtimeConfig)

  // Cross-task scalars. 32-bit aligned -> atomic read/write on the C3, so they need
  // no mutex; `volatile` just stops the compiler from caching them in a register.
  volatile float m_lastAccelMagnitudeG = 0.0f;
  volatile float m_lastTemperatureC = 0.0f;
  volatile uint32_t m_lastMotionAtMs = 0;
  volatile bool m_wifiWaiting = false;
  volatile bool m_freqDirty = false;
  volatile bool m_pendingImpactQueued = false;

  // Heartbeat written at the top of every networkStep(). The real-time task (which
  // never blocks on the network) reboots the chip if this stops advancing, so a
  // network stall on a hostile Wi-Fi can never freeze the device permanently.
  volatile uint32_t m_lastNetworkProgressMs = 0;

  float m_lastBatteryVoltage = 0.0f;  // network task only

  // Pending impact, guarded by m_stateMutex. m_pendingSeq bumps on every content
  // change so the network task can tell whether a newer impact superseded the one it
  // just uploaded before clearing it.
  uint32_t m_pendingSeq = 0;
  uint32_t m_pendingImpactAtMs = 0;
  float m_pendingImpactAccelG = 0.0f;
  ImpactLevel m_pendingImpactLevel = ImpactLevel::None;

  // Network-task-owned timers.
  uint32_t m_lastHeartbeatAtMs = 0;
  uint32_t m_lastRegisterAtMs = 0;
  uint32_t m_lastAuthAtMs = 0;
  uint32_t m_lastImpactPublishAtMs = 0;
  uint32_t m_lastImpactSendAttemptAtMs = 0;
  uint32_t m_lastConfigPollAtMs = 0;
  uint32_t m_lastStatusLogAtMs = 0;
  uint32_t m_accessTokenExpiresAtMs = 0;
  bool m_debugRegistrationPublished = false;
  bool m_backendResolveLogged = false;
};
