#pragma once

#include <Adafruit_BME280.h>
#include <Arduino.h>

#include "backend_client.h"
#include "connectivity_manager.h"
#include "device_config.h"

class AirSensorApp {
 public:
  void setup();
  void loop();

 private:
  enum class State {
    Boot,
    WifiConnect,
    SoftApFallback,
    BackendAuth,
    NormalRun,
  };

  void updateStateMachine(uint32_t nowMs);
  void handleConnectivityEvents(uint32_t nowMs);
  void handleWifiConnectBeep(uint32_t nowMs);
  bool ensureBackendSession(uint32_t nowMs);
  void refreshRemoteConfig(uint32_t nowMs, bool force);
  void sampleEnvironment(uint32_t nowMs);
  void publishTelemetry(uint32_t nowMs);
  void updateBatteryTelemetry();
  void updateBuzzer(uint32_t nowMs);
  void startBuzzerTone();
  void stopBuzzerTone();
  void applyAlarmLogic(uint32_t nowMs);
  void updatePortalStatus(uint32_t nowMs);
  void printStatus(uint32_t nowMs);
  void printConfigToSerial() const;
  void enterTimedSleep(const char *reason);
  void clearAccessToken();
  bool initBmeIfNeeded(uint32_t nowMs);
  void logI2cScan();
  uint8_t readI2cRegister(uint8_t address, uint8_t reg);
  bool isSwitchActive() const;
  bool isBuzzerMutedBySwitch() const;
  bool isBuzzerOutputEnabled() const;
  bool shouldEnterSleepFromSwitch() const;
  uint64_t sleepDurationUs() const;
  const char *stateLabel() const;

  DeviceConfig m_config;
  DeviceConfigStore m_configStore;
  ConnectivityManager m_connectivity;
  BackendClient m_backend;
  Adafruit_BME280 m_bme;

  AirSample m_lastSample;
  State m_state = State::Boot;

  uint32_t m_lastSampleAtMs = 0;
  uint32_t m_lastPublishAtMs = 0;
  uint32_t m_lastStatusAtMs = 0;
  uint32_t m_lastConfigRefreshAtMs = 0;
  uint32_t m_lastRegisterAttemptAtMs = 0;
  uint32_t m_lastAuthAttemptAtMs = 0;
  uint32_t m_lastStatusLogAtMs = 0;
  uint32_t m_lastBmeInitAttemptAtMs = 0;
  uint32_t m_lastAlarmAtMs = 0;
  uint32_t m_buzzerUntilAtMs = 0;
  uint32_t m_forceBuzzerUntilAtMs = 0;

  bool m_envSensorOk = false;
  bool m_hasBatteryTelemetry = false;
  bool m_forceConfigRefresh = true;
  bool m_buzzerToneActive = false;
  bool m_wasStationConnected = false;
  float m_lastBatteryVoltage = NAN;
  int m_lastBatteryPercent = -1;
};
