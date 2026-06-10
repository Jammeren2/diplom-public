#pragma once

#include <Arduino.h>

#include <ArduinoJson.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WiFi.h>
#include <WiFiClientSecureBearSSL.h>
#include <WiFiManager.h>

#include "device_config.h"
#include "transport_events.h"

class ConnectivityManager {
 public:
  ConnectivityManager();

  void begin(DeviceConfig &config, ConnectivityEvents &events);
  void loop();

  bool isWifiWaiting() const;
  bool isApiReady() const;
  int wifiRssi() const;
  int lastStatusCode() const;

  bool getJson(const char *path, JsonDocument &response);
  bool postJson(const char *path, JsonDocument &request, JsonDocument *response = nullptr);

 private:
  static void portalConfigCallback();

  void attachPortalParametersIfNeeded();
  void syncPortalBuffersFromConfig();
  void applyPortalBuffersToConfig();
  void startWifiPortal();
  void beginWifiConnectAttempt();
  void onWifiConnected();
  void onWifiDisconnected();
  void handleWifi();
  bool requestJson(const char *method, const char *path, JsonDocument *request, JsonDocument *response);
  bool buildUrl(const char *path, String &url) const;

  static ConnectivityManager *s_instance;

  DeviceConfig *m_config = nullptr;
  ConnectivityEvents *m_events = nullptr;

  WiFiClient m_plainClient;
  BearSSL::WiFiClientSecure m_tlsClient;
  BearSSL::Session m_tlsSession;
  WiFiManager m_wifiManager;

  char m_portalApiBaseUrl[kApiBaseUrlLength] = "";
  WiFiManagerParameter m_apiBaseUrlParameter;

  uint32_t m_wifiAttemptStartedAtMs = 0;
  int m_lastStatusCode = 0;

  bool m_wifiPortalActive = false;
  bool m_wifiConnected = false;
  bool m_portalConfigDirty = false;
  bool m_portalParametersAttached = false;
  bool m_portalShouldCloseOnConnect = false;
};
