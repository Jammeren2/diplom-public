#pragma once

#include <Adafruit_BME280.h>
#include <Adafruit_SCD30.h>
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
  void applyCo2AlarmLogic(uint32_t nowMs);
  void startCo2AlarmPattern(uint32_t nowMs);
  bool updateCo2AlarmPattern(uint32_t nowMs);
  void updatePortalStatus(uint32_t nowMs);
  void printStatus(uint32_t nowMs);
  void printConfigToSerial() const;
  void clearAccessToken();
  bool initBmeIfNeeded(uint32_t nowMs);
  bool initScd30IfNeeded(uint32_t nowMs);
  void logI2cScan();
  uint8_t readI2cRegister(uint8_t address, uint8_t reg);
  bool isBuzzerOutputEnabled() const;
  bool hasCompleteSample() const;
  const char *stateLabel() const;

  DeviceConfig m_config;
  DeviceConfigStore m_configStore;
  ConnectivityManager m_connectivity;
  BackendClient m_backend;
  Adafruit_BME280 m_bme;
  Adafruit_SCD30 m_scd30;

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
  uint32_t m_lastScd30InitAttemptAtMs = 0;
  uint32_t m_forceBuzzerUntilAtMs = 0;
  uint32_t m_lastCo2AlarmAtMs = 0;
  uint32_t m_co2PatternStepStartedAtMs = 0;
  size_t m_co2PatternIndex = 0;
  bool m_co2PatternActive = false;

  bool m_bmeSensorOk = false;
  bool m_scd30SensorOk = false;
  bool m_measurementReady = false;
  bool m_hasBatteryTelemetry = false;
  bool m_forceConfigRefresh = true;
  bool m_buzzerToneActive = false;
  bool m_wasStationConnected = false;
  float m_lastBatteryVoltage = NAN;
  int m_lastBatteryPercent = -1;
};
