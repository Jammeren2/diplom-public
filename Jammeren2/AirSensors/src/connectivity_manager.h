#pragma once

#include <Arduino.h>
#include <WebServer.h>

#include "device_config.h"

struct PortalStatusSnapshot {
  String appState;
  String backendError;
  String deviceUuid;
  bool bme280Ok = false;
  bool scd30Ok = false;
  bool measurementReady = false;
  bool accessTokenPresent = false;
  bool buzzerEnabled = false;
  bool co2AlarmEnabled = true;
  uint16_t co2AlarmPpm = 1500;
  bool hasBattery = false;
  float batteryVoltage = NAN;
  int batteryPercent = -1;
  uint32_t uptimeMs = 0;
};

class ConnectivityManager {
 public:
  enum class State {
    Idle,
    Connecting,
    Connected,
    SoftApFallback,
  };

  void begin(DeviceConfig &config);
  void loop(uint32_t nowMs);
  void setPortalStatus(const PortalStatusSnapshot &status);

  bool isStationConnected() const;
  bool isFallbackMode() const;
  bool isAccessPointActive() const;
  bool isSetupWindowOpen(uint32_t nowMs) const;
  bool consumeConfigChanged();
  bool consumeReconnectRequested();

  int rssi() const;
  IPAddress stationIp() const;
  IPAddress accessPointIp() const;
  String stationSsid() const;
  String accessPointSsid() const;
  const char *stateLabel() const;

 private:
  enum class WifiPhase { Default, Stored };

  void ensureSetupPortal();
  void stopSetupPortal();
  void startDefaultConnection(uint32_t nowMs);
  void startStationConnection(uint32_t nowMs);
  void driveStationConnection(uint32_t nowMs);
  void restartStationConnection(uint32_t nowMs);
  void handleRoot();
  void handleStatus();
  void handleWifiUpdate();
  void handleReconnect();
  String buildStatusJson(uint32_t nowMs) const;
  String buildHtmlPage(uint32_t nowMs) const;
  String escapeHtml(const String &value) const;

  DeviceConfig *m_config = nullptr;
  WebServer m_server{80};
  PortalStatusSnapshot m_portalStatus;
  String m_accessPointSsid;

  uint32_t m_setupWindowStartedAtMs = 0;
  uint32_t m_lastConnectAttemptAtMs = 0;
  size_t m_defaultNetworkIndex = 0;
  bool m_serverActive = false;
  bool m_accessPointActive = false;
  bool m_routesRegistered = false;
  bool m_stationConnected = false;
  bool m_configChanged = false;
  bool m_reconnectRequested = false;
  State m_state = State::Idle;
  WifiPhase m_wifiPhase = WifiPhase::Default;
};
