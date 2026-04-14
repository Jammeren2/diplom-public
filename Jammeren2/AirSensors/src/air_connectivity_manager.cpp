#include "air_connectivity_manager.h"

namespace {

constexpr char kConfigPortalSsid[] = "AirSensors-Setup";
constexpr uint32_t kWifiReconnectTimeoutMs = 15000;
constexpr uint32_t kMqttReconnectIntervalMs = 5000;

}  // namespace

AirConnectivityManager *AirConnectivityManager::s_instance = nullptr;

AirConnectivityManager::AirConnectivityManager()
    : m_mqttClient(m_tlsClient),
      m_mqttHostParameter("mqtt_host", "MQTT host", m_portalMqttHost, kMqttHostLength),
      m_mqttPortParameter("mqtt_port", "MQTT port", m_portalMqttPort, sizeof(m_portalMqttPort)),
      m_mqttUserParameter("mqtt_user", "MQTT user", m_portalMqttUser, kMqttUserLength),
      m_mqttPasswordParameter("mqtt_pass", "MQTT password", m_portalMqttPassword, kMqttPasswordLength,
                              "type='password'") {}

void AirConnectivityManager::begin(AirDeviceConfig &config, ConnectivityEvents &events) {
  m_config = &config;
  m_events = &events;
  s_instance = this;

  m_mqttClient.setCallback(AirConnectivityManager::mqttCallback);

  if (m_config->mqttHost[0] == '\0' || WiFi.SSID().length() == 0) {
    startWifiPortal();
  } else {
    beginWifiConnectAttempt();
  }
}

void AirConnectivityManager::loop() {
  handleWifi();
  handleMqtt();
}

bool AirConnectivityManager::isWifiWaiting() const {
  return m_wifiPortalActive || !m_wifiConnected;
}

bool AirConnectivityManager::isMqttConnected() {
  return m_mqttClient.connected();
}

int AirConnectivityManager::wifiRssi() const {
  return WiFi.RSSI();
}

void AirConnectivityManager::refreshSubscriptions() {
  if (!m_mqttClient.connected()) {
    return;
  }

  subscribeRegistrationTopics();
  subscribeSetupTopics();
}

bool AirConnectivityManager::publishDocument(const char *topic, JsonDocument &document) {
  if (!m_mqttClient.connected()) {
    return false;
  }

  char payload[kPayloadLength];
  const size_t length = serializeJson(document, payload, sizeof(payload));
  if (length == 0 || length >= sizeof(payload)) {
    return false;
  }

  return m_mqttClient.publish(topic, payload);
}

void AirConnectivityManager::portalConfigCallback() {
  if (s_instance) {
    s_instance->m_portalConfigDirty = true;
  }
}

void AirConnectivityManager::mqttCallback(char *topic, byte *payload, unsigned int length) {
  if (s_instance) {
    s_instance->handleMqttMessage(topic, payload, length);
  }
}

void AirConnectivityManager::attachPortalParametersIfNeeded() {
  if (m_portalParametersAttached) {
    return;
  }

  m_wifiManager.setConfigPortalBlocking(false);
  m_wifiManager.setSaveConfigCallback(AirConnectivityManager::portalConfigCallback);
  m_wifiManager.setSaveParamsCallback(AirConnectivityManager::portalConfigCallback);
  m_wifiManager.setBreakAfterConfig(true);
  m_wifiManager.addParameter(&m_mqttHostParameter);
  m_wifiManager.addParameter(&m_mqttPortParameter);
  m_wifiManager.addParameter(&m_mqttUserParameter);
  m_wifiManager.addParameter(&m_mqttPasswordParameter);
  m_portalParametersAttached = true;
}

void AirConnectivityManager::syncPortalBuffersFromConfig() {
  copyCString(m_portalMqttHost, m_config->mqttHost);
  snprintf(m_portalMqttPort, sizeof(m_portalMqttPort), "%u", m_config->mqttPort);
  copyCString(m_portalMqttUser, m_config->mqttUser);
  copyCString(m_portalMqttPassword, m_config->mqttPassword);
}

void AirConnectivityManager::applyPortalBuffersToConfig() {
  copyCString(m_config->mqttHost, m_portalMqttHost);
  copyCString(m_config->mqttUser, m_portalMqttUser);
  copyCString(m_config->mqttPassword, m_portalMqttPassword);
  m_config->mqttPort = static_cast<uint16_t>(atoi(m_portalMqttPort));
  sanitizeConfig(*m_config);
}

void AirConnectivityManager::startWifiPortal() {
  attachPortalParametersIfNeeded();
  syncPortalBuffersFromConfig();
  m_portalConfigDirty = false;
  m_portalShouldCloseOnConnect = false;
  m_wifiPortalActive = true;
  Serial.println(F("Starting WiFiManager portal"));
  m_wifiManager.startConfigPortal(kConfigPortalSsid);
}

void AirConnectivityManager::beginWifiConnectAttempt() {
  const String hostname = String("air-") + String(shortDeviceId(), HEX);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(hostname.c_str());
  WiFi.begin();
  m_wifiAttemptStartedAtMs = millis();
  m_wifiConnected = false;
  Serial.println(F("Attempting Wi-Fi connection"));
}

void AirConnectivityManager::onWifiConnected() {
  m_wifiConnected = true;
  m_wifiAttemptStartedAtMs = 0;
  Serial.print(F("Wi-Fi connected: "));
  Serial.println(WiFi.localIP());
}

void AirConnectivityManager::onWifiDisconnected() {
  if (!m_wifiConnected) {
    return;
  }

  m_wifiConnected = false;
  m_wifiAttemptStartedAtMs = 0;
  m_mqttClient.disconnect();
  Serial.println(F("Wi-Fi disconnected"));
}

void AirConnectivityManager::handleWifi() {
  if (m_wifiPortalActive) {
    m_wifiManager.process();

    if (m_portalConfigDirty) {
      applyPortalBuffersToConfig();
      m_events->onPortalConfigUpdated();
      m_portalConfigDirty = false;
      m_portalShouldCloseOnConnect = true;
    }

    if (m_portalShouldCloseOnConnect && WiFi.status() == WL_CONNECTED) {
      m_wifiManager.stopConfigPortal();
      m_wifiPortalActive = false;
      m_portalShouldCloseOnConnect = false;
      onWifiConnected();
    }
    return;
  }

  if (WiFi.status() == WL_CONNECTED) {
    if (!m_wifiConnected) {
      onWifiConnected();
    }
    return;
  }

  onWifiDisconnected();

  if (m_config->mqttHost[0] == '\0' || WiFi.SSID().length() == 0) {
    startWifiPortal();
    return;
  }

  if (m_wifiAttemptStartedAtMs == 0) {
    beginWifiConnectAttempt();
    return;
  }

  if (millis() - m_wifiAttemptStartedAtMs >= kWifiReconnectTimeoutMs) {
    startWifiPortal();
  }
}

void AirConnectivityManager::handleMqtt() {
  if (WiFi.status() != WL_CONNECTED) {
    if (m_mqttClient.connected()) {
      m_mqttClient.disconnect();
    }
    return;
  }

  if (!m_mqttClient.connected()) {
    if (millis() - m_lastMqttConnectAttemptAtMs >= kMqttReconnectIntervalMs) {
      m_lastMqttConnectAttemptAtMs = millis();
      connectMqtt();
    }
    return;
  }

  m_mqttClient.loop();
}

bool AirConnectivityManager::connectMqtt() {
  if (m_config->mqttHost[0] == '\0') {
    return false;
  }

  m_tlsClient.setInsecure();
  m_mqttClient.setServer(m_config->mqttHost, m_config->mqttPort);
  m_mqttClient.setBufferSize(kPayloadLength);
  m_mqttClient.setKeepAlive(20);
  m_mqttClient.setSocketTimeout(10);

  char clientId[48];
  snprintf(clientId, sizeof(clientId), "air-%08lX", static_cast<unsigned long>(shortDeviceId()));

  bool connected = false;
  if (m_config->mqttUser[0] != '\0') {
    connected = m_mqttClient.connect(clientId, m_config->mqttUser, m_config->mqttPassword);
  } else {
    connected = m_mqttClient.connect(clientId);
  }

  if (!connected) {
    return false;
  }

  subscribeRegistrationTopics();
  subscribeSetupTopics();
  Serial.println(F("MQTT connected"));
  return true;
}

void AirConnectivityManager::subscribeRegistrationTopics() {
  m_mqttClient.subscribe("device/register/#");
  m_mqttClient.subscribe("server/register/#");
}

void AirConnectivityManager::subscribeSetupTopics() {
  if (m_config->uuid[0] == '\0') {
    return;
  }

  char topic[kTopicLength];
  snprintf(topic, sizeof(topic), "device/%s/setup", m_config->uuid);
  m_mqttClient.subscribe(topic);

  snprintf(topic, sizeof(topic), "server/%s/config", m_config->uuid);
  m_mqttClient.subscribe(topic);

  snprintf(topic, sizeof(topic), "server/%s/command", m_config->uuid);
  m_mqttClient.subscribe(topic);
}

void AirConnectivityManager::handleMqttMessage(char *topic, byte *payload, unsigned int length) {
  StaticJsonDocument<768> document;
  const DeserializationError error = deserializeJson(document, payload, length);
  if (error) {
    return;
  }

  const JsonObjectConst root = document.as<JsonObjectConst>();
  const char *message = root["message"] | "";

  if (m_config->uuid[0] == '\0') {
    m_events->onRegistrationMessage(root);
    return;
  }

  if (strstr(topic, "/setup") != nullptr || strstr(topic, "/config") != nullptr ||
      equalsIgnoreCase(message, "setup") || equalsIgnoreCase(message, "SetUp")) {
    m_events->onSetupMessage(root);
  }
}

uint32_t AirConnectivityManager::shortDeviceId() const {
  return static_cast<uint32_t>(ESP.getEfuseMac() & 0xFFFFFFFFULL);
}
