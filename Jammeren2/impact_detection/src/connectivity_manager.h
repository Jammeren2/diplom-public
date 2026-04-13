#pragma once

#include <Arduino.h>

#include <ArduinoJson.h>
#include <ESP8266WiFi.h>
#include <PubSubClient.h>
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
  bool isMqttConnected();
  int wifiRssi() const;

  void refreshSubscriptions();
  bool publishDocument(const char *topic, JsonDocument &document);

 private:
  static void portalConfigCallback();
  static void mqttCallback(char *topic, byte *payload, unsigned int length);

  void attachPortalParametersIfNeeded();
  void syncPortalBuffersFromConfig();
  void applyPortalBuffersToConfig();
  void startWifiPortal();
  void beginWifiConnectAttempt();
  void onWifiConnected();
  void onWifiDisconnected();
  void handleWifi();
  void handleMqtt();
  bool connectMqtt();
  void subscribeRegistrationTopics();
  void subscribeSetupTopics();
  void handleMqttMessage(char *topic, byte *payload, unsigned int length);

  static ConnectivityManager *s_instance;

  DeviceConfig *m_config = nullptr;
  ConnectivityEvents *m_events = nullptr;

  BearSSL::WiFiClientSecure m_tlsClient;
  PubSubClient m_mqttClient;
  WiFiManager m_wifiManager;

  char m_portalMqttHost[kMqttHostLength] = "";
  char m_portalMqttPort[8] = "8883";
  char m_portalMqttUser[kMqttUserLength] = "";
  char m_portalMqttPassword[kMqttPasswordLength] = "";

  WiFiManagerParameter m_mqttHostParameter;
  WiFiManagerParameter m_mqttPortParameter;
  WiFiManagerParameter m_mqttUserParameter;
  WiFiManagerParameter m_mqttPasswordParameter;

  uint32_t m_lastMqttConnectAttemptAtMs = 0;
  uint32_t m_wifiAttemptStartedAtMs = 0;

  bool m_wifiPortalActive = false;
  bool m_wifiConnected = false;
  bool m_portalConfigDirty = false;
  bool m_portalParametersAttached = false;
  bool m_portalShouldCloseOnConnect = false;
};
